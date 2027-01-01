//! Shared immutable-snapshot filter engine.

use std::collections::{BTreeMap, HashMap};
use std::fmt;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, OnceLock};

use adblock::lists::{FilterFormat, FilterSet, ParseOptions, RuleTypes};
use adblock::request::Request;
use adblock::resources::{PermissionMask, Resource};
use adblock::Engine;
use arc_swap::ArcSwap;
use serde::Serialize;

use crate::config::{FilterConfig, MAX_LIST_KEY_LEN, MAX_LIST_TEXT_BYTES};
use crate::lists::{build_custom_rules_block, selected_builtin_keys, variant_list};
use crate::scripts::{build_cosmetic_script, build_injected_script, FALLBACK_RULES};
use crate::whitelist::{host_slice_from_url, is_host_whitelisted, is_url_whitelisted};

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
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct MatchOutcome {
    /// Request should be blocked.
    pub blocked: bool,
    /// An `important` rule matched (exceptions do not apply).
    pub important: bool,
    /// When set, the request should be answered with this `data:` URL body (from a
    /// `$redirect=` / `$redirect-rule` resource such as `noop.js`) instead of a 403.
    pub redirect: Option<String>,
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

const ENGINE_CACHE_FORMAT: &str = "mutead-engine-cache-v2";
const MAX_COSMETIC_CACHE_ENTRIES: usize = 128;
const MAX_SCRIPTLET_CACHE_ENTRIES: usize = 128;

/// uBlock Origin / adblock-rust compatible scriptlet and `$redirect` resources bundled
/// offline (subset of brave/adblock-rust `data/brave/brave-resources.json`, MPL-2.0).
const BUNDLED_RESOURCES_JSON: &str = include_str!("../resources/mutead-resources.json");

struct BundledResources {
    resources: Vec<Resource>,
    parse_error: Option<String>,
}

fn bundled_data() -> &'static BundledResources {
    static DATA: OnceLock<BundledResources> = OnceLock::new();
    DATA.get_or_init(|| match serde_json::from_str::<Vec<Resource>>(BUNDLED_RESOURCES_JSON) {
        Ok(resources) => BundledResources {
            resources,
            parse_error: None,
        },
        Err(error) => {
            let message = error.to_string();
            eprintln!("MuteAd: bundled scriptlet resources JSON parse error: {message}");
            BundledResources {
                resources: Vec::new(),
                parse_error: Some(message),
            }
        }
    })
}

fn bundled_resources() -> &'static [Resource] {
    &bundled_data().resources
}

/// Number of bundled scriptlet/redirect resources available to the engine.
pub fn bundled_resource_count() -> usize {
    bundled_resources().len()
}

/// Status of the bundled resources for startup logging: counts, JSON parse error (if any)
/// and presence of key scriptlet/redirect resources.
pub fn bundled_resources_status_json() -> String {
    let resources = bundled_resources();
    let has = |name: &str| resources.iter().any(|resource| resource.name == name);
    serde_json::json!({
        "count": resources.len(),
        "parse_error": bundled_data().parse_error.clone().unwrap_or_default(),
        "has_trusted_replace_xhr_response": has("trusted-replace-xhr-response.js") as u8,
        "has_trusted_replace_fetch_response": has("trusted-replace-fetch-response.js") as u8,
        "has_trusted_set_constant": has("trusted-set-constant.js") as u8,
        "has_noop_js": has("noop.js") as u8,
    })
    .to_string()
}

/// Built-in lists are curated by this project (filterslists-KO, EasyList, EasyPrivacy,
/// uBlock Badware, offline fallback). They are allowed all scriptlet permission bits so
/// `trusted-*` scriptlets are not filtered out. User-supplied lists/rules use the default
/// (zero) permission mask below.
fn trusted_parse_options() -> ParseOptions {
    ParseOptions {
        format: FilterFormat::Standard,
        rule_types: RuleTypes::All,
        permissions: PermissionMask::from_bits(0xFF),
    }
}

/// User-supplied filter URLs and custom rules get no privileged scriptlet permissions.
fn user_parse_options() -> ParseOptions {
    ParseOptions::default()
}

/// adblock-rust 0.14 does not parse uBO `#$?#selector { remove: true; }` procedural cosmetic
/// rules (they are silently dropped). Rewrite simple remove-style rules to standard
/// `##selector` hide rules so pages like chzzk.naver.com still hide those elements.
fn normalize_procedural_remove_rules(text: &str) -> String {
    if !text.contains("#$?#") {
        return text.to_string();
    }
    let mut out = String::with_capacity(text.len() + 64);
    for line in text.lines() {
        if let Some(idx) = line.find("#$?#") {
            let after = &line[idx + 4..];
            if let Some(open) = after.rfind('{') {
                let action = after[open + 1..].trim().trim_end_matches('}').trim();
                let selector = after[..open].trim();
                if action.starts_with("remove")
                    && !selector.is_empty()
                    && !selector.contains(":matches-css")
                    && !selector.contains(":matches-path")
                    && !selector.contains(":remove")
                {
                    out.push_str(&line[..idx]);
                    out.push_str("##");
                    out.push_str(selector);
                    out.push('\n');
                    continue;
                }
            }
        }
        out.push_str(line);
        out.push('\n');
    }
    out
}

fn add_list(set: &mut FilterSet, text: &str, options: ParseOptions) {
    let normalized = normalize_procedural_remove_rules(text);
    set.add_filter_list(normalized, options);
}

fn with_resources(mut engine: Engine) -> Engine {
    engine.use_resources(bundled_resources().iter().cloned());
    engine
}

/// Computes the list keys that are actually compiled into a snapshot.
fn active_lists_for(config: &FilterConfig, texts: &BTreeMap<String, String>) -> Vec<String> {
    let mut active: Vec<String> = Vec::new();
    if config.block_ads {
        for key in selected_builtin_keys(config) {
            if texts.get(key).is_some_and(|text| !text.trim().is_empty()) {
                active.push(key.to_string());
            }
        }
        for url in &config.custom_urls {
            if texts.get(url).is_some_and(|text| !text.trim().is_empty()) {
                active.push(url.clone());
            }
        }
        if !build_custom_rules_block(&config.custom_rules).is_empty() {
            active.push("custom-rules".to_string());
        }
        active.push("mutead-fallback".to_string());
    }
    active
}

fn build_engine(config: &FilterConfig, texts: &BTreeMap<String, String>) -> (Engine, Vec<String>) {
    let mut set = FilterSet::new(false);
    let mut active: Vec<String> = Vec::new();

    if config.block_ads {
        for key in selected_builtin_keys(config) {
            if let Some(text) = texts.get(key) {
                if !text.trim().is_empty() {
                    add_list(&mut set, text, trusted_parse_options());
                    active.push(key.to_string());
                }
            }
        }
        for url in &config.custom_urls {
            if let Some(text) = texts.get(url) {
                if !text.trim().is_empty() {
                    add_list(&mut set, text, user_parse_options());
                    active.push(url.clone());
                }
            }
        }
        let custom_block = build_custom_rules_block(&config.custom_rules);
        if !custom_block.is_empty() {
            add_list(&mut set, &custom_block, user_parse_options());
            active.push("custom-rules".to_string());
        }
        add_list(&mut set, FALLBACK_RULES, trusted_parse_options());
        active.push("mutead-fallback".to_string());
    }

    let engine = with_resources(Engine::new_with_filter_set(set));
    (engine, active)
}

fn fnv1a_update(mut hash: u64, bytes: &[u8]) -> u64 {
    for &byte in bytes {
        hash ^= u64::from(byte);
        hash = hash.wrapping_mul(1099511628211);
    }
    hash
}

fn fnv1a(bytes: &[u8]) -> u64 {
    fnv1a_update(14695981039346656037, bytes)
}

/// Fingerprint of everything that affects the compiled engine: core version, config,
/// custom rules/URLs, whitelist and the content of every stored list text.
fn compute_cache_key(config: &FilterConfig, texts: &BTreeMap<String, String>) -> String {
    let mut hash = 14695981039346656037u64;
    hash = fnv1a_update(hash, ENGINE_CACHE_FORMAT.as_bytes());
    hash = fnv1a_update(hash, crate::CORE_VERSION.as_bytes());
    // Built-in list URLs and the bundled fallback rules also invalidate the cache so a
    // changed list source or fallback ruleset always triggers a fresh parse.
    for list in crate::BUILTIN_LISTS.iter() {
        hash = fnv1a_update(hash, list.key.as_bytes());
        hash = fnv1a_update(hash, list.url.as_bytes());
    }
    hash = fnv1a_update(hash, FALLBACK_RULES.as_bytes());
    if let Ok(config_json) = serde_json::to_string(config) {
        hash = fnv1a_update(hash, &config_json.into_bytes());
    }
    for (key, text) in texts {
        hash = fnv1a_update(hash, &(key.len() as u64).to_le_bytes());
        hash = fnv1a_update(hash, key.as_bytes());
        hash = fnv1a_update(hash, &(text.len() as u64).to_le_bytes());
        hash = fnv1a_update(hash, &fnv1a(text.as_bytes()).to_le_bytes());
    }
    format!("{hash:016x}")
}

struct CosmeticCache {
    generation: u64,
    entries: HashMap<String, Option<String>>,
}

struct ScriptletCache {
    generation: u64,
    entries: HashMap<String, Option<String>>,
}

/// Normalized cosmetic cache key: lower-case host + path with query/fragment removed.
/// Path-specific cosmetic exceptions/rules must never leak between different paths.
pub(crate) fn cosmetic_cache_key(url: &str) -> Option<String> {
    let host = host_slice_from_url(url)?.to_ascii_lowercase();
    let trimmed = url.trim();
    let scheme_end = trimmed.find("://")?;
    let rest = &trimmed[scheme_end + 3..];
    let authority_end = rest
        .find(|c| c == '/' || c == '?' || c == '#')
        .unwrap_or(rest.len());
    let after = &rest[authority_end..];
    let path_end = after.find(|c| c == '?' || c == '#').unwrap_or(after.len());
    let path = &after[..path_end];
    let path = if path.is_empty() { "/" } else { path };
    Some(format!("{host}{path}"))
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
    cosmetic_cache: Mutex<CosmeticCache>,
    scriptlet_cache: Mutex<ScriptletCache>,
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
            cosmetic_cache: Mutex::new(CosmeticCache {
                generation: 0,
                entries: HashMap::new(),
            }),
            scriptlet_cache: Mutex::new(ScriptletCache {
                generation: 0,
                entries: HashMap::new(),
            }),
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

    /// Returns a stable fingerprint of the current configuration, custom rules and
    /// cached list texts. It changes whenever the compiled engine would change.
    pub fn cache_key(&self) -> Result<String, CoreError> {
        let config = self.config.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        let texts = self.lists.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        Ok(compute_cache_key(&config, &texts))
    }

    /// Serializes the current compiled engine snapshot (adblock-rust binary format).
    pub fn export_snapshot(&self) -> Vec<u8> {
        self.snapshot().engine.serialize()
    }

    /// Restores a previously exported engine snapshot when `expected_key` matches the
    /// current configuration/texts. Returns `Ok(false)` when the key does not match or the
    /// bytes are corrupt/truncated (caller should fall back to `rebuild()`).
    pub fn restore_snapshot(&self, bytes: &[u8], expected_key: &str) -> Result<bool, CoreError> {
        let _rebuild_guard = self.rebuild_lock.lock().map_err(|_| CoreError::LockPoisoned)?;
        let config = self.config.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        let texts = self.lists.lock().map_err(|_| CoreError::LockPoisoned)?.clone();
        if compute_cache_key(&config, &texts) != expected_key {
            return Ok(false);
        }
        if bytes.is_empty() {
            return Ok(false);
        }
        let mut engine = Engine::new_with_filter_set(FilterSet::new(false));
        if engine.deserialize(bytes).is_err() {
            return Ok(false);
        }
        engine.use_resources(bundled_resources().iter().cloned());
        let active_lists = active_lists_for(&config, &texts);
        let generation = self.generation.fetch_add(1, Ordering::SeqCst) + 1;
        let bundle = EngineBundle {
            engine,
            config,
            active_lists,
            generation,
        };
        self.current.store(Arc::new(bundle));
        Ok(true)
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
            if matches!(
                resource_type.to_ascii_lowercase().as_str(),
                "document" | "main_frame" | "sub_frame" | "subdocument"
            ) && is_url_whitelisted(url, &config.whitelist)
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
        let blocked = result.should_block();
        let redirect = if blocked { result.redirect } else { None };
        MatchOutcome {
            blocked,
            important: result.important,
            redirect,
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
        let Some(cache_key) = cosmetic_cache_key(url) else {
            return None;
        };
        // Per-(host, path) cache stamped with the snapshot generation so repeated calls for
        // the same page never re-run selector generation until the filters change, while
        // path-specific cosmetic results stay isolated between paths on the same host.
        {
            if let Ok(mut cache) = self.cosmetic_cache.lock() {
                if cache.generation != bundle.generation {
                    cache.entries.clear();
                    cache.generation = bundle.generation;
                }
                if let Some(cached) = cache.entries.get(&cache_key) {
                    return cached.clone();
                }
            }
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
        let script = if selectors.is_empty() {
            None
        } else {
            let mut css = String::new();
            for selector in selectors {
                css.push_str(&selector);
                css.push_str(" { display: none !important; }\n");
            }
            Some(build_cosmetic_script(&css))
        };
        if let Ok(mut cache) = self.cosmetic_cache.lock() {
            if cache.generation != bundle.generation {
                cache.entries.clear();
                cache.generation = bundle.generation;
            }
            if cache.entries.len() >= MAX_COSMETIC_CACHE_ENTRIES {
                cache.entries.clear();
            }
            cache.entries.insert(cache_key, script.clone());
        }
        script
    }

    /// Builds the scriptlet (`##+js(...)`) injection script for `url`, or `None` when
    /// disabled, whitelisted, or no scriptlet matches. Results are cached per URL and
    /// snapshot generation.
    pub fn injected_script(&self, url: &str) -> Option<String> {
        let bundle = self.snapshot();
        let config = &bundle.config;
        if !config.block_ads {
            return None;
        }
        if is_url_whitelisted(url, &config.whitelist) {
            return None;
        }
        let cache_key = url.trim();
        if cache_key.is_empty() {
            return None;
        }
        {
            if let Ok(mut cache) = self.scriptlet_cache.lock() {
                if cache.generation != bundle.generation {
                    cache.entries.clear();
                    cache.generation = bundle.generation;
                }
                if let Some(cached) = cache.entries.get(cache_key) {
                    return cached.clone();
                }
            }
        }
        let resources = bundle.engine.url_cosmetic_resources(url);
        let raw = resources.injected_script.trim();
        let script = if raw.is_empty() {
            None
        } else {
            Some(build_injected_script(raw))
        };
        if let Ok(mut cache) = self.scriptlet_cache.lock() {
            if cache.generation != bundle.generation {
                cache.entries.clear();
                cache.generation = bundle.generation;
            }
            if cache.entries.len() >= MAX_SCRIPTLET_CACHE_ENTRIES {
                cache.entries.clear();
            }
            cache.entries.insert(cache_key.to_string(), script.clone());
        }
        script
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
