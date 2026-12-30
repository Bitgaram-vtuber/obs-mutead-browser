//! Shared immutable-snapshot filter engine.

use std::collections::BTreeMap;
use std::fmt;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};

use adblock::lists::{FilterSet, ParseOptions};
use adblock::request::Request;
use adblock::Engine;
use arc_swap::ArcSwap;
use serde::Serialize;

use crate::config::{FilterConfig, MAX_LIST_KEY_LEN, MAX_LIST_TEXT_BYTES};
use crate::lists::{build_custom_rules_block, selected_builtin_keys, variant_list};
use crate::scripts::{build_cosmetic_script, FALLBACK_RULES};
use crate::whitelist::{host_from_url, is_host_whitelisted, is_url_whitelisted};

/// Core error type.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum CoreError {
    /// A mutex was poisoned by an earlier panic.
    LockPoisoned,
    /// List key is empty or too long.
    InvalidListKey,
    /// List text is too large.
    ListTooLarge,
    /// Raw JavaScript injection is intentionally unsupported by this API.
    Unsupported,
}

impl fmt::Display for CoreError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            CoreError::LockPoisoned => write!(f, "internal lock poisoned"),
            CoreError::InvalidListKey => write!(f, "invalid list key"),
            CoreError::ListTooLarge => write!(f, "filter list text exceeds size limit"),
            CoreError::Unsupported => write!(f, "unsupported operation"),
        }
    }
}

impl std::error::Error for CoreError {}

/// Result of a single network request evaluation.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct MatchOutcome {
    /// Request should be blocked.
    pub blocked: bool,
    /// An `important` rule matched (exceptions do not apply).
    pub important: bool,
}

/// Immutable snapshot containing the compiled engine and its configuration.
pub struct EngineBundle {
    engine: Engine,
    config: FilterConfig,
    active_lists: Vec<String>,
    generation: u64,
}

impl EngineBundle {
    /// Configuration this snapshot was built from.
    pub fn config(&self) -> &FilterConfig {
        &self.config
    }

    /// List keys that were actually compiled into this snapshot.
    pub fn active_lists(&self) -> &[String] {
        &self.active_lists
    }

    /// Monotonic snapshot generation.
    pub fn generation(&self) -> u64 {
        self.generation
    }
}

fn build_engine(config: &FilterConfig, texts: &BTreeMap<String, String>) -> (Engine, Vec<String>) {
    let mut set = FilterSet::new(false);
    let mut active: Vec<String> = Vec::new();

    if config.block_ads {
        for key in selected_builtin_keys(config) {
            if let Some(text) = texts.get(key) {
                if !text.trim().is_empty() {
                    set.add_filter_list(text.clone(), ParseOptions::default());
                    active.push(key.to_string());
                }
            }
        }
        for url in &config.custom_urls {
            if let Some(text) = texts.get(url) {
                if !text.trim().is_empty() {
                    set.add_filter_list(text.clone(), ParseOptions::default());
                    active.push(url.clone());
                }
            }
        }
        let custom_block = build_custom_rules_block(&config.custom_rules);
        if !custom_block.is_empty() {
            set.add_filter_list(custom_block, ParseOptions::default());
            active.push("custom-rules".to_string());
        }
        set.add_filter_list(FALLBACK_RULES.to_string(), ParseOptions::default());
        active.push("mutead-fallback".to_string());
    }

    let engine = Engine::new_with_filter_set(set);
    (engine, active)
}

#[derive(Serialize)]
struct StatsView<'a> {
    generation: u64,
    config: &'a FilterConfig,
    loaded_lists: Vec<String>,
    active_lists: &'a [String],
    fallback_included: bool,
    variant_list: &'static str,
    variant_url: &'static str,
}

/// Process-wide shared engine with atomically replaced immutable snapshots.
pub struct SharedEngine {
    current: ArcSwap<EngineBundle>,
    lists: Mutex<BTreeMap<String, String>>,
    config: Mutex<FilterConfig>,
    rebuild_lock: Mutex<()>,
    generation: AtomicU64,
}

impl Default for SharedEngine {
    fn default() -> Self {
        Self::new()
    }
}

impl SharedEngine {
    /// Creates a shared engine pre-loaded with the default configuration and the
    /// self-authored offline fallback rules.
    pub fn new() -> Self {
        let config = FilterConfig::default();
        let texts = BTreeMap::new();
        let (engine, active_lists) = build_engine(&config, &texts);
        let bundle = EngineBundle {
            engine,
            config,
            active_lists,
            generation: 0,
        };
        Self {
            current: ArcSwap::from_pointee(bundle),
            lists: Mutex::new(texts),
            config: Mutex::new(FilterConfig::default()),
            rebuild_lock: Mutex::new(()),
            generation: AtomicU64::new(0),
        }
    }

    /// Stores a normalized configuration and immediately rebuilds the snapshot.
    pub fn configure(&self, config: FilterConfig) -> Result<u64, CoreError> {
        let sanitized = config.sanitized();
        {
            let mut guard = self.config.lock().map_err(|_| CoreError::LockPoisoned)?;
            *guard = sanitized;
        }
        self.rebuild()
    }

    /// Stores downloaded (or cached) list text under `key` without rebuilding yet.
    pub fn set_list_text(&self, key: &str, text: &str) -> Result<(), CoreError> {
        let key = key.trim();
        if key.is_empty() || key.len() > MAX_LIST_KEY_LEN {
            return Err(CoreError::InvalidListKey);
        }
        if text.len() > MAX_LIST_TEXT_BYTES {
            return Err(CoreError::ListTooLarge);
        }
        let mut guard = self.lists.lock().map_err(|_| CoreError::LockPoisoned)?;
        guard.insert(key.to_string(), text.to_string());
        Ok(())
    }

    /// Removes a stored list text.
    pub fn clear_list_text(&self, key: &str) -> Result<bool, CoreError> {
        let key = key.trim();
        if key.is_empty() || key.len() > MAX_LIST_KEY_LEN {
            return Err(CoreError::InvalidListKey);
        }
        let mut guard = self.lists.lock().map_err(|_| CoreError::LockPoisoned)?;
        Ok(guard.remove(key).is_some())
    }

    /// Returns true when list text is cached for `key`.
    pub fn has_list_text(&self, key: &str) -> bool {
        self.lists
            .lock()
            .map(|guard| guard.contains_key(key))
            .unwrap_or(false)
    }

    /// Compiles a new snapshot from the stored configuration and list texts and swaps it in
    /// atomically. Readers never observe a partially built engine.
    pub fn rebuild(&self) -> Result<u64, CoreError> {
        let _rebuild_guard = self.rebuild_lock.lock().map_err(|_| CoreError::LockPoisoned)?;
        let config = self.config.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        let texts = self.lists.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        let (engine, active_lists) = build_engine(&config, &texts);
        let generation = self.generation.fetch_add(1, Ordering::SeqCst) + 1;
        let bundle = EngineBundle {
            engine,
            config,
            active_lists,
            generation,
        };
        self.current.store(Arc::new(bundle));
        Ok(generation)
    }

    /// Returns the current immutable snapshot.
    pub fn snapshot(&self) -> Arc<EngineBundle> {
        self.current.load_full()
    }

    /// Returns the current snapshot generation.
    pub fn generation(&self) -> u64 {
        self.snapshot().generation()
    }

    /// Evaluates one network request at the network layer.
    pub fn check_request(
        &self,
        url: &str,
        source_url: &str,
        resource_type: &str,
        method: &str,
    ) -> MatchOutcome {
        let bundle = self.snapshot();
        let config = &bundle.config;
        if !config.block_ads {
            return MatchOutcome::default();
        }
        if !config.whitelist.is_empty() {
            if is_url_whitelisted(source_url, &config.whitelist) {
                return MatchOutcome::default();
            }
            if resource_type.eq_ignore_ascii_case("document")
                && is_url_whitelisted(url, &config.whitelist)
            {
                return MatchOutcome::default();
            }
        }
        let method = if method.trim().is_empty() { "GET" } else { method };
        let resource_type = if resource_type.trim().is_empty() {
            "other"
        } else {
            resource_type.trim()
        };
        let source = if source_url.trim().is_empty() {
            url
        } else {
            source_url
        };
        let request = match Request::new(url, source, resource_type, method) {
            Ok(request) => request,
            Err(_) => return MatchOutcome::default(),
        };
        let result = bundle.engine.check_network_request(&request);
        MatchOutcome {
            blocked: result.should_block(),
            important: result.important,
        }
    }

    /// Returns true when the URL host (or a parent domain) is whitelisted.
    pub fn is_whitelisted(&self, url: &str) -> bool {
        let bundle = self.snapshot();
        is_url_whitelisted(url, &bundle.config.whitelist)
    }

    /// Returns true when the host of `url` matches a whitelist entry.
    pub fn is_host_whitelisted(&self, host: &str) -> bool {
        let bundle = self.snapshot();
        is_host_whitelisted(host, &bundle.config.whitelist)
    }

    /// Popup blocking decision for `NewWindowRequested`.
    pub fn should_block_popup(
        &self,
        opener_url: &str,
        target_url: &str,
        user_initiated: bool,
    ) -> bool {
        let bundle = self.snapshot();
        let config = &bundle.config;
        if !config.block_ads || !config.popup_block {
            return false;
        }
        if is_url_whitelisted(opener_url, &config.whitelist)
            || is_url_whitelisted(target_url, &config.whitelist)
        {
            return false;
        }
        if !user_initiated {
            // Unsolicited popups (typically ad scripts) are always blocked when enabled.
            return true;
        }
        let source = if opener_url.trim().is_empty() {
            target_url
        } else {
            opener_url
        };
        // First check dedicated `$popup` rules, then fall back to regular document rules so
        // that broad domain rules (e.g. `||doubleclick.net^`) also cover popups.
        for resource_type in ["popup", "document"] {
            let request = match Request::new(target_url, source, resource_type, "GET") {
                Ok(request) => request,
                Err(_) => return false,
            };
            let result = bundle.engine.check_network_request(&request);
            if result.should_block() {
                return true;
            }
        }
        false
    }

    /// Builds the minimal cosmetic CSS injection script for `url`, or `None` when disabled,
    /// whitelisted, or no selectors match.
    pub fn cosmetic_script(&self, url: &str) -> Option<String> {
        let bundle = self.snapshot();
        let config = &bundle.config;
        if !config.block_ads || !config.cosmetic {
            return None;
        }
        if is_url_whitelisted(url, &config.whitelist) {
            return None;
        }
        if host_from_url(url).is_none() {
            return None;
        }
        let resources = bundle.engine.url_cosmetic_resources(url);
        let mut selectors: Vec<String> = resources
            .hide_selectors
            .into_iter()
            .map(|selector| selector.trim().to_string())
            .filter(|selector| !selector.is_empty() && !selector.contains('\n') && !selector.contains('\r'))
            .collect();
        selectors.sort();
        selectors.dedup();
        if selectors.is_empty() {
            return None;
        }
        let mut css = String::new();
        for selector in selectors {
            css.push_str(&selector);
            css.push_str(" { display: none !important; }\n");
        }
        Some(build_cosmetic_script(&css))
    }

    /// Serializes engine status as JSON for OBS property display.
    pub fn stats_json(&self) -> String {
        let bundle = self.snapshot();
        let loaded_lists: Vec<String> = self
            .lists
            .lock()
            .map(|guard| guard.keys().cloned().collect())
            .unwrap_or_default();
        let variant = variant_list(bundle.config.variant);
        let view = StatsView {
            generation: bundle.generation,
            config: &bundle.config,
            loaded_lists,
            active_lists: &bundle.active_lists,
            fallback_included: bundle.config.block_ads,
            variant_list: variant.name,
            variant_url: variant.url,
        };
        serde_json::to_string(&view).unwrap_or_else(|_| "{}".to_string())
    }
}
