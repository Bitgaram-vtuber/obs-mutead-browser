//! Built-in filter list catalogue (runtime downloaded, never bundled).

use crate::config::{FilterConfig, ListVariant};
use serde::Serialize;

/// Metadata for a built-in filter list source.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub struct BuiltinList {
    /// Stable cache key (also used by the FFI list text map).
    pub key: &'static str,
    /// Human readable name.
    pub name: &'static str,
    /// Runtime download URL.
    pub url: &'static str,
    /// Variant this list belongs to, if it is one of the mutually exclusive variants.
    pub variant: Option<ListVariant>,
}

/// The six built-in lists shipped as runtime downloads.
pub static BUILTIN_LISTS: [BuiltinList; 6] = [
    BuiltinList {
        key: "filterslists-ko-standard",
        name: "filterslists-KO Standard",
        url: "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt",
        variant: Some(ListVariant::Standard),
    },
    BuiltinList {
        key: "filterslists-ko-unified",
        name: "filterslists-KO Unified",
        url: "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt",
        variant: Some(ListVariant::Unified),
    },
    BuiltinList {
        key: "filterslists-ko-classic",
        name: "filterslists-KO Classic",
        url: "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt",
        variant: Some(ListVariant::Classic),
    },
    BuiltinList {
        key: "easylist",
        name: "EasyList",
        url: "https://easylist.to/easylist/easylist.txt",
        variant: None,
    },
    BuiltinList {
        key: "easyprivacy",
        name: "EasyPrivacy",
        url: "https://easylist.to/easylist/easyprivacy.txt",
        variant: None,
    },
    BuiltinList {
        key: "ublock-badware",
        name: "uBlock Filters / Badware",
        url: "https://ublockorigin.github.io/uAssets/filters/badware.txt",
        variant: None,
    },
];

/// Returns the built-in list key for a variant.
pub fn variant_key(variant: ListVariant) -> &'static str {
    match variant {
        ListVariant::Standard => "filterslists-ko-standard",
        ListVariant::Unified => "filterslists-ko-unified",
        ListVariant::Classic => "filterslists-ko-classic",
    }
}

/// Returns the built-in list selected for the configured variant.
pub fn variant_list(variant: ListVariant) -> &'static BuiltinList {
    let key = variant_key(variant);
    BUILTIN_LISTS
        .iter()
        .find(|list| list.key == key)
        .unwrap_or(&BUILTIN_LISTS[0])
}

/// Built-in list keys enabled by the configuration (variant is mutually exclusive).
pub fn selected_builtin_keys(config: &FilterConfig) -> Vec<&'static str> {
    let mut keys = Vec::new();
    if config.variant_enabled {
        keys.push(variant_key(config.variant));
    }
    if config.easylist {
        keys.push("easylist");
    }
    if config.easyprivacy {
        keys.push("easyprivacy");
    }
    if config.badware {
        keys.push("ublock-badware");
    }
    keys
}

/// All keys that the downloader should refresh for a configuration.
pub fn keys_to_refresh(config: &FilterConfig) -> Vec<String> {
    let mut keys: Vec<String> = Vec::new();
    if config.variant_enabled {
        keys.push(variant_key(config.variant).to_string());
    }
    if config.easylist {
        keys.push("easylist".to_string());
    }
    if config.easyprivacy {
        keys.push("easyprivacy".to_string());
    }
    if config.badware {
        keys.push("ublock-badware".to_string());
    }
    for url in &config.custom_urls {
        keys.push(url.clone());
    }
    keys
}

/// Builds the custom rule block that is appended as its own list source.
pub fn build_custom_rules_block(custom_rules: &[String]) -> String {
    let mut block = String::new();
    for rule in custom_rules {
        let rule = rule.trim();
        if rule.is_empty() || rule.contains('\n') || rule.contains('\r') {
            continue;
        }
        block.push_str(rule);
        block.push('\n');
    }
    block
}
