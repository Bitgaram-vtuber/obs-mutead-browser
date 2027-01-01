//! Configuration model for the MuteAd filter core.

use serde::{Deserialize, Serialize};

/// Maximum number of custom filter list URLs accepted.
pub const MAX_CUSTOM_URLS: usize = 32;
/// Maximum number of custom rules accepted.
pub const MAX_CUSTOM_RULES: usize = 5_000;
/// Maximum length of a single custom rule (bytes).
pub const MAX_CUSTOM_RULE_LEN: usize = 512;
/// Maximum number of whitelist entries accepted.
pub const MAX_WHITELIST: usize = 500;
/// Maximum size of one downloaded filter list accepted (bytes).
pub const MAX_LIST_TEXT_BYTES: usize = 16 * 1024 * 1024;
/// Maximum length of a list key (bytes).
pub const MAX_LIST_KEY_LEN: usize = 2_048;

/// Mutually exclusive `filterslists-KO` variant.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, Default)]
#[serde(rename_all = "lowercase")]
pub enum ListVariant {
    /// Standard variant (Korean-language sites only).
    Standard,
    /// Unified variant: Standard plus major global sites such as YouTube. Default.
    #[default]
    Unified,
    /// Classic variant.
    Classic,
}

/// Full filter engine configuration shared by every MuteAd source.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct FilterConfig {
    /// Master ad-blocking switch.
    pub block_ads: bool,
    /// Selected `filterslists-KO` variant (mutually exclusive).
    pub variant: ListVariant,
    /// Enable the selected `filterslists-KO` variant.
    pub variant_enabled: bool,
    /// Enable EasyList.
    pub easylist: bool,
    /// Enable EasyPrivacy.
    pub easyprivacy: bool,
    /// Enable uBlock Filters / Badware.
    pub badware: bool,
    /// User supplied extra filter list URLs.
    pub custom_urls: Vec<String>,
    /// User supplied custom filter rules.
    pub custom_rules: Vec<String>,
    /// Per-site whitelist (domains, subdomains included).
    pub whitelist: Vec<String>,
    /// Block unsolicited popup windows.
    pub popup_block: bool,
    /// Inject minimal cosmetic CSS.
    pub cosmetic: bool,
}

impl Default for FilterConfig {
    fn default() -> Self {
        Self {
            block_ads: true,
            variant: ListVariant::Unified,
            variant_enabled: true,
            easylist: true,
            easyprivacy: true,
            badware: false,
            custom_urls: Vec::new(),
            custom_rules: Vec::new(),
            whitelist: Vec::new(),
            popup_block: true,
            cosmetic: true,
        }
    }
}

fn is_valid_custom_url(url: &str) -> bool {
    let lower = url.to_ascii_lowercase();
    (lower.starts_with("https://") || lower.starts_with("http://")) && url.len() <= 2_048
}

impl FilterConfig {
    /// Returns a normalized copy with bounded lists and trimmed entries.
    pub fn sanitized(mut self) -> Self {
        let mut urls: Vec<String> = Vec::new();
        for raw in self.custom_urls.drain(..) {
            let url = raw.trim().to_string();
            if url.is_empty() || !is_valid_custom_url(&url) {
                continue;
            }
            if !urls.iter().any(|existing| existing == &url) {
                urls.push(url);
            }
            if urls.len() >= MAX_CUSTOM_URLS {
                break;
            }
        }
        self.custom_urls = urls;

        let mut rules: Vec<String> = Vec::new();
        for raw in self.custom_rules.drain(..) {
            let mut rule = raw.trim().to_string();
            if rule.is_empty() {
                continue;
            }
            if rule.len() > MAX_CUSTOM_RULE_LEN {
                // Truncate on a UTF-8 boundary.
                let mut end = MAX_CUSTOM_RULE_LEN;
                while end > 0 && !rule.is_char_boundary(end) {
                    end -= 1;
                }
                rule.truncate(end);
            }
            // Reject embedded newlines: each list entry is exactly one rule.
            if rule.contains('\n') || rule.contains('\r') {
                continue;
            }
            rules.push(rule);
            if rules.len() >= MAX_CUSTOM_RULES {
                break;
            }
        }
        self.custom_rules = rules;

        let mut whitelist: Vec<String> = Vec::new();
        for raw in self.whitelist.drain(..) {
            if let Some(entry) = crate::whitelist::normalize_domain_entry(&raw) {
                if !whitelist.iter().any(|existing| existing == &entry) {
                    whitelist.push(entry);
                }
            }
            if whitelist.len() >= MAX_WHITELIST {
                break;
            }
        }
        self.whitelist = whitelist;

        self
    }
}
