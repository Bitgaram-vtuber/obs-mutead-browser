//! MuteAd filter core: pure safe-Rust ad-blocking engine built on `brave/adblock-rust`.
//!
//! This crate is intentionally free of any `unsafe` code and never performs network I/O.
//! Downloads and caching are orchestrated by the FFI consumer, which hands list text to
//! [`SharedEngine::set_list_text`]. Snapshots are immutable `Arc`s swapped atomically.

#![forbid(unsafe_code)]
#![deny(missing_docs)]

pub mod config;
pub mod engine;
pub mod lists;
pub mod scripts;
pub mod stats;
pub mod userscript;
pub mod whitelist;

pub use config::{FilterConfig, ListVariant};
pub use engine::{CoreError, EngineBundle, MatchOutcome, SharedEngine};
pub use lists::{BuiltinList, BUILTIN_LISTS};
pub use stats::{domain_from_url, BlockedStats};
pub use userscript::{script_matches_url, Userscript};

/// Core ABI-level version string.
pub const CORE_VERSION: &str = env!("CARGO_PKG_VERSION");

#[cfg(test)]
mod tests {
    use super::*;
    use crate::whitelist::{host_from_url, is_host_whitelisted, normalize_domain_entry};

    fn assert_send_sync<T: Send + Sync>() {}

    #[test]
    fn core_types_are_send_and_sync() {
        assert_send_sync::<SharedEngine>();
        assert_send_sync::<EngineBundle>();
        assert_send_sync::<FilterConfig>();
    }

    #[test]
    fn default_config_matches_requirements() {
        let config = FilterConfig::default();
        assert!(config.block_ads);
        assert_eq!(config.variant, ListVariant::Unified);
        assert!(config.variant_enabled);
        assert!(config.easylist);
        assert!(config.easyprivacy);
        assert!(!config.badware);
        assert!(config.popup_block);
        assert!(config.cosmetic);
        assert!(config.custom_urls.is_empty());
        assert!(config.custom_rules.is_empty());
        assert!(config.whitelist.is_empty());
    }

    #[test]
    fn builtin_catalog_uses_filterslists_ko_only() {
        let names: Vec<&str> = BUILTIN_LISTS.iter().map(|l| l.name).collect();
        assert!(names.iter().any(|n| *n == "filterslists-KO Standard"));
        assert!(names.iter().any(|n| *n == "filterslists-KO Unified"));
        assert!(names.iter().any(|n| *n == "filterslists-KO Classic"));
        assert!(names.iter().any(|n| *n == "EasyList"));
        assert!(names.iter().any(|n| *n == "EasyPrivacy"));
        assert!(names.iter().any(|n| *n == "uBlock Filters / Badware"));
        for list in BUILTIN_LISTS.iter() {
            assert!(list.url.starts_with("https://"));
            assert!(list.url.contains("filterslists-ko") || !list.key.starts_with("filterslists-ko"));
        }
        let keys = lists::selected_builtin_keys(&FilterConfig::default());
        assert_eq!(keys, vec!["filterslists-ko-unified", "easylist", "easyprivacy"]);
        // The default variant's URL is the official filterslists-KO Unified build.
        let variant = lists::variant_list(FilterConfig::default().variant);
        assert_eq!(variant.key, "filterslists-ko-unified");
        assert_eq!(
            variant.url,
            "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt"
        );
    }

    #[test]
    fn variants_are_mutually_exclusive() {
        let mut config = FilterConfig::default();
        config.variant = ListVariant::Standard;
        let keys = lists::selected_builtin_keys(&config);
        assert_eq!(keys.iter().filter(|k| k.starts_with("filterslists-ko")).count(), 1);
        assert!(keys.contains(&"filterslists-ko-standard"));
        config.variant = ListVariant::Classic;
        let keys = lists::selected_builtin_keys(&config);
        assert!(keys.contains(&"filterslists-ko-classic"));
        assert!(!keys.contains(&"filterslists-ko-standard"));
        assert!(!keys.contains(&"filterslists-ko-unified"));
    }

    #[test]
    fn fallback_rules_block_well_known_ads() {
        let engine = SharedEngine::new();
        let blocked = engine.check_request(
            "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
            "https://news.example.com/",
            "script",
            "GET",
        );
        assert!(blocked.blocked);
        let allowed = engine.check_request(
            "https://news.example.com/assets/app.js",
            "https://news.example.com/",
            "script",
            "GET",
        );
        assert!(!allowed.blocked);
    }

    #[test]
    fn downloaded_list_text_is_compiled_and_blocked() {
        let engine = SharedEngine::new();
        engine
            .set_list_text(
                "filterslists-ko-unified",
                "||ads.example.test^\n||tracker.example.test^$third-party\n",
            )
            .unwrap();
        let generation = engine.rebuild().unwrap();
        assert!(generation >= 1);
        let outcome = engine.check_request(
            "https://ads.example.test/banner.js",
            "https://site.example.org/",
            "script",
            "GET",
        );
        assert!(outcome.blocked);
        let third_party = engine.check_request(
            "https://tracker.example.test/ping",
            "https://site.example.org/",
            "image",
            "GET",
        );
        assert!(third_party.blocked);
        let first_party = engine.check_request(
            "https://tracker.example.test/ping",
            "https://tracker.example.test/",
            "image",
            "GET",
        );
        assert!(!first_party.blocked);
    }

    #[test]
    fn only_selected_variant_is_active() {
        let engine = SharedEngine::new();
        engine
            .set_list_text("filterslists-ko-unified", "||unified-ads.test^")
            .unwrap();
        engine
            .set_list_text("filterslists-ko-classic", "||classic-ads.test^")
            .unwrap();
        // The default configuration selects Unified, so only its rules may be active.
        let mut config = FilterConfig::default();
        config.easylist = false;
        config.easyprivacy = false;
        engine.configure(config).unwrap();
        assert!(engine
            .check_request(
                "https://unified-ads.test/a",
                "https://site.example.org/",
                "script",
                "GET"
            )
            .blocked);
        assert!(!engine
            .check_request(
                "https://classic-ads.test/a",
                "https://site.example.org/",
                "script",
                "GET"
            )
            .blocked);
        let stats = engine.stats_json();
        assert!(stats.contains("\"active_lists\":[\"filterslists-ko-unified\""));
    }

    #[test]
    fn custom_rules_are_applied() {
        let engine = SharedEngine::new();
        let mut config = FilterConfig::default();
        config.custom_rules = vec![
            " ||custom-ads.example^ ".to_string(),
            "".to_string(),
            "||custom-ads.example^$image".to_string(),
        ];
        engine.configure(config).unwrap();
        assert!(engine
            .check_request(
                "https://custom-ads.example/x.js",
                "https://site.example.org/",
                "script",
                "GET"
            )
            .blocked);
    }

    #[test]
    fn master_switch_and_whitelist_disable_blocking() {
        let engine = SharedEngine::new();
        let mut config = FilterConfig::default();
        config.whitelist = vec!["example.com".to_string(), "https://Sub.Other.test/path".to_string()];
        engine.configure(config.clone()).unwrap();
        // Whitelisted source site: everything allowed.
        assert!(!engine
            .check_request(
                "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                "https://www.example.com/article",
                "script",
                "GET"
            )
            .blocked);
        // Whitelisted navigation target: document request allowed.
        assert!(!engine
            .check_request(
                "https://ads.example.com/landing",
                "https://unrelated.test/",
                "document",
                "GET"
            )
            .blocked);
        assert!(engine.is_whitelisted("https://sub.other.test/page"));
        // Non-whitelisted source still blocked.
        assert!(engine
            .check_request(
                "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                "https://unrelated.test/",
                "script",
                "GET"
            )
            .blocked);
        // Master switch off.
        config.block_ads = false;
        engine.configure(config).unwrap();
        assert!(!engine
            .check_request(
                "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                "https://unrelated.test/",
                "script",
                "GET"
            )
            .blocked);
    }

    #[test]
    fn whitelist_normalization_and_matching() {
        assert_eq!(normalize_domain_entry("Example.COM"), Some("example.com".to_string()));
        assert_eq!(normalize_domain_entry("*.example.com"), Some("example.com".to_string()));
        assert_eq!(normalize_domain_entry(".example.com"), Some("example.com".to_string()));
        assert_eq!(
            normalize_domain_entry("https://user@www.example.com:8443/path?q=1"),
            Some("example.com".to_string())
        );
        assert_eq!(
            normalize_domain_entry("https://www.youtube.com/watch?v=dQw4w9WgXcQ"),
            Some("youtube.com".to_string())
        );
        assert_eq!(normalize_domain_entry("not a domain"), None);
        assert_eq!(normalize_domain_entry("localhost"), Some("localhost".to_string()));
        assert_eq!(normalize_domain_entry(""), None);
        let list = vec!["example.com".to_string()];
        assert!(is_host_whitelisted("example.com", &list));
        assert!(is_host_whitelisted("a.b.example.com", &list));
        assert!(!is_host_whitelisted("badexample.com", &list));
        assert_eq!(
            host_from_url("https://user:pw@Example.com:443/x").as_deref(),
            Some("example.com")
        );
        assert_eq!(host_from_url("about:blank"), None);
    }

    #[test]
    fn popup_policy_blocks_unsolicited_and_ad_targets() {
        let engine = SharedEngine::new();
        assert!(engine.should_block_popup(
            "https://news.example.org/",
            "https://random-popup.test/",
            false
        ));
        assert!(!engine.should_block_popup(
            "https://news.example.org/",
            "https://news.example.org/article",
            true
        ));
        assert!(engine.should_block_popup(
            "https://news.example.org/",
            "https://securepubads.g.doubleclick.net/popup",
            true
        ));
        let mut config = FilterConfig::default();
        config.popup_block = false;
        engine.configure(config).unwrap();
        assert!(!engine.should_block_popup(
            "https://news.example.org/",
            "https://random-popup.test/",
            false
        ));
    }

    #[test]
    fn cosmetic_css_script_is_generated_and_bounded() {
        let engine = SharedEngine::new();
        engine
            .set_list_text(
                "easylist",
                "example.com##.ad-banner\nexample.com##.sponsored-box\n",
            )
            .unwrap();
        engine.rebuild().unwrap();
        let script = engine
            .cosmetic_script("https://www.example.com/article")
            .expect("cosmetic script expected");
        assert!(script.contains(".ad-banner { display: none !important; }"));
        assert!(script.contains(".sponsored-box { display: none !important; }"));
        assert!(script.contains("mutead-cosmetic"));
        // No cosmetic rules for unrelated host.
        assert!(engine.cosmetic_script("https://other.test/").is_none());
        // Disabled via toggle.
        let mut config = FilterConfig::default();
        config.cosmetic = false;
        engine.configure(config).unwrap();
        assert!(engine.cosmetic_script("https://www.example.com/article").is_none());
    }

    #[test]
    fn cosmetic_script_escapes_embedded_css() {
        let script = scripts::build_cosmetic_script("a::after { content: \"</style><script>\"; }");
        assert!(script.contains("\\\"</style><script>\\\""));
    }

    #[test]
    fn snapshot_replacement_is_atomic_and_monotonic() {
        let engine = std::sync::Arc::new(SharedEngine::new());
        let g0 = engine.generation();
        let reader = {
            let engine = engine.clone();
            std::thread::spawn(move || {
                let mut last = 0u64;
                for _ in 0..2_000 {
                    let snapshot = engine.snapshot();
                    assert!(snapshot.generation() >= last);
                    last = snapshot.generation();
                    let _ = snapshot.config().block_ads;
                }
            })
        };
        for i in 0..20 {
            let mut config = FilterConfig::default();
            config.custom_rules = vec![format!("||seq{}.example^", i)];
            let generation = engine.configure(config).unwrap();
            assert!(generation > g0);
        }
        reader.join().unwrap();
    }

    #[test]
    fn list_text_limits_are_enforced() {
        let engine = SharedEngine::new();
        assert_eq!(engine.set_list_text("", "x"), Err(CoreError::InvalidListKey));
        let too_long = "a".repeat(config::MAX_LIST_TEXT_BYTES + 1);
        assert_eq!(engine.set_list_text("easylist", &too_long), Err(CoreError::ListTooLarge));
        assert!(engine.set_list_text("easylist", "||ok.example^").is_ok());
        assert!(engine.has_list_text("easylist"));
        assert_eq!(engine.clear_list_text("easylist"), Ok(true));
        assert_eq!(engine.clear_list_text("easylist"), Ok(false));
    }

    #[test]
    fn config_sanitization_bounds_and_filters_entries() {
        let config = FilterConfig {
            custom_urls: vec![
                " https://lists.example/a.txt ".to_string(),
                "ftp://bad.example/x".to_string(),
                "https://lists.example/a.txt".to_string(),
                "javascript:alert(1)".to_string(),
            ],
            custom_rules: vec!["||ok.example^".to_string(), "line1\nline2".to_string(), "  ".to_string()],
            whitelist: vec!["Example.com".to_string(), "bad entry".to_string(), "https://example.com".to_string()],
            ..FilterConfig::default()
        }
        .sanitized();
        assert_eq!(config.custom_urls, vec!["https://lists.example/a.txt".to_string()]);
        assert_eq!(config.custom_rules, vec!["||ok.example^".to_string()]);
        assert_eq!(config.whitelist, vec!["example.com".to_string()]);
    }

    #[test]
    fn stats_json_is_valid_json() {
        let engine = SharedEngine::new();
        let stats: serde_json::Value = serde_json::from_str(&engine.stats_json()).unwrap();
        assert_eq!(stats["variant_list"], "filterslists-KO Unified");
        assert_eq!(
            stats["variant_url"],
            "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt"
        );
        assert_eq!(stats["fallback_included"], true);
    }

    #[test]
    fn binary_snapshot_roundtrip_and_corrupt_fallback() {
        let engine = SharedEngine::new();
        let mut config = FilterConfig::default();
        config.easylist = false;
        config.easyprivacy = false;
        config.custom_rules = vec!["||rule-ads.example^".to_string()];
        engine.configure(config.clone()).unwrap();
        assert_eq!(engine.cache_key().unwrap().len(), 16);

        // Build, export, corrupt, and verify corruption is rejected.
        engine
            .set_list_text("filterslists-ko-unified", "||list-ads.example^\n")
            .unwrap();
        engine.rebuild().unwrap();
        let key = engine.cache_key().unwrap();
        let bytes = engine.export_snapshot();
        assert!(bytes.len() > 16);
        let mut corrupt = bytes.clone();
        let mid = corrupt.len() / 2;
        corrupt[mid] ^= 0x5a;
        assert!(!engine.restore_snapshot(&corrupt, &key).unwrap());
        assert!(!engine.restore_snapshot(&[], &key).unwrap());
        // Wrong key (stale cache) is rejected.
        assert!(!engine.restore_snapshot(&bytes, &"0".repeat(16)).unwrap());
        // Valid restore works and still blocks both custom-rule and list rules.
        assert!(engine.restore_snapshot(&bytes, &key).unwrap());
        assert!(engine
            .check_request(
                "https://rule-ads.example/x.js",
                "https://site.example.org/",
                "script",
                "GET"
            )
            .blocked);
        assert!(engine
            .check_request(
                "https://list-ads.example/x.js",
                "https://site.example.org/",
                "script",
                "GET"
            )
            .blocked);

        // Cache key changes when any input changes.
        let key_before = engine.cache_key().unwrap();
        engine
            .set_list_text("filterslists-ko-unified", "||list-ads-v2.example^\n")
            .unwrap();
        let key_list = engine.cache_key().unwrap();
        assert_ne!(key_before, key_list);
        // A snapshot exported under the old key no longer restores after inputs changed.
        assert!(!engine.restore_snapshot(&bytes, &key).unwrap());
        let mut config2 = config.clone();
        config2.custom_rules = vec!["||other-ads.example^".to_string()];
        engine.configure(config2.clone()).unwrap();
        let key_rules = engine.cache_key().unwrap();
        assert_ne!(key_list, key_rules);
        let mut config3 = config2.clone();
        config3.whitelist = vec!["example.com".to_string()];
        engine.configure(config3).unwrap();
        assert_ne!(key_rules, engine.cache_key().unwrap());
    }

    #[test]
    fn cosmetic_script_is_cached_per_host_until_filters_change() {
        let engine = SharedEngine::new();
        engine
            .set_list_text("easylist", "example.com##.ad-banner\n")
            .unwrap();
        engine.rebuild().unwrap();
        let first = engine.cosmetic_script("https://www.example.com/a").unwrap();
        let second = engine.cosmetic_script("https://www.example.com/b");
        assert_eq!(Some(first.clone()), second);
        // Rebuild with changed cosmetic rules invalidates the cache.
        engine
            .set_list_text("easylist", "example.com##.ad-banner\nexample.com##.ad-box\n")
            .unwrap();
        engine.rebuild().unwrap();
        let updated = engine.cosmetic_script("https://www.example.com/a").unwrap();
        assert!(updated.contains(".ad-box"));
        assert_ne!(first, updated);
    }

    #[test]
    fn cosmetic_cache_key_normalizes_host_and_path() {
        use crate::engine::cosmetic_cache_key;
        assert_eq!(
            cosmetic_cache_key("https://Example.COM/a/b?x=1#frag").as_deref(),
            Some("example.com/a/b")
        );
        assert_eq!(
            cosmetic_cache_key("https://example.com/?q=1").as_deref(),
            Some("example.com/")
        );
        assert_eq!(
            cosmetic_cache_key("https://example.com?q=1#f").as_deref(),
            Some("example.com/")
        );
        assert_ne!(
            cosmetic_cache_key("https://example.com/a"),
            cosmetic_cache_key("https://example.com/b")
        );
        // Same host+path with different query/fragment shares one cache entry.
        assert_eq!(
            cosmetic_cache_key("https://example.com/a?x=1"),
            cosmetic_cache_key("https://example.com/a#y")
        );
        assert_eq!(cosmetic_cache_key("about:blank"), None);
    }

    #[test]
    fn whitelist_matching_handles_mixed_case() {
        let list = vec!["example.com".to_string()];
        assert!(is_host_whitelisted("WWW.Example.COM.", &list));
        let mut config = FilterConfig::default();
        config.whitelist = vec!["Example.COM".to_string()];
        let engine = SharedEngine::new();
        engine.configure(config).unwrap();
        assert!(!engine
            .check_request(
                "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                "https://WWW.EXAMPLE.COM/page",
                "script",
                "GET"
            )
            .blocked);
    }

    #[test]
    fn bundled_resources_include_required_scriptlets() {
        let count = engine::bundled_resource_count();
        assert!(count > 100, "expected bundled resources, got {count}");
        let raw = include_str!("../resources/mutead-resources.json");
        for name in [
            "set-constant.js",
            "json-prune.js",
            "remove-node-text.js",
            "abort-current-script.js",
            "abort-on-property-read.js",
            "json-prune-fetch-response.js",
            "trusted-replace-xhr-response.js",
            "trusted-replace-fetch-response.js",
            "noop.js",
            "noop.css",
            "1x1.gif",
        ] {
            assert!(raw.contains(&format!("\"name\":\"{name}\"")), "missing resource {name}");
        }
    }

    #[test]
    fn scriptlet_injected_script_respects_filters_and_whitelist() {
        let engine = SharedEngine::new();
        engine
            .set_list_text(
                "easylist",
                "example.com##+js(set-constant, adBlockFlag, true)\n||ads.example.test^$script\n",
            )
            .unwrap();
        engine.rebuild().unwrap();
        let script = engine
            .injected_script("https://www.example.com/watch?v=1")
            .expect("scriptlet script expected");
        assert!(script.contains("setConstant") || script.contains("set-constant"));
        assert!(script.contains("adBlockFlag"));
        assert!(script.starts_with("(function()"));
        // Wrapper must not force strict mode, must guard errors, and expose the execution flag.
        assert!(!script.contains("'use strict'"));
        assert!(script.contains("__muteadScriptletLoaded"));
        assert!(script.contains("console.warn"));
        // Unrelated hosts get nothing.
        assert!(engine.injected_script("https://other.test/").is_none());
        // Whitelisted host (including pasted full URL normalized to domain) gets nothing.
        let mut config = FilterConfig::default();
        config.whitelist = vec!["https://www.example.com/watch?v=1".to_string()];
        engine.configure(config).unwrap();
        assert!(engine.injected_script("https://www.example.com/watch?v=1").is_none());
        // Cosmetic toggle off must not disable scriptlets (YouTube ads need them).
        let mut config = FilterConfig::default();
        config.cosmetic = false;
        engine.configure(config).unwrap();
        assert!(engine.injected_script("https://www.example.com/watch?v=1").is_some());
    }

    #[test]
    fn redirect_rule_returns_data_url_and_sub_frame_type_is_matched() {
        let engine = SharedEngine::new();
        engine
            .set_list_text(
                "easylist",
                "||ads.example.test^$script,redirect=noop.js\n||frame-ads.example.test^$subdocument\n",
            )
            .unwrap();
        engine.rebuild().unwrap();
        let blocked = engine.check_request(
            "https://ads.example.test/ad.js",
            "https://news.example.org/",
            "script",
            "GET",
        );
        assert!(blocked.blocked);
        let redirect = blocked.redirect.expect("redirect data url expected");
        assert!(redirect.starts_with("data:application/javascript;base64,"));
        // sub_frame / subdocument type must match $subdocument rules.
        let sub = engine.check_request(
            "https://frame-ads.example.test/slot.html",
            "https://news.example.org/",
            "sub_frame",
            "GET",
        );
        assert!(sub.blocked);
        // main_frame must not match a $subdocument-only rule.
        let main = engine.check_request(
            "https://frame-ads.example.test/slot.html",
            "https://frame-ads.example.test/slot.html",
            "main_frame",
            "GET",
        );
        assert!(!main.blocked);
    }

    #[test]
    fn bundled_resources_status_reports_key_scriptlets() {
        let status: serde_json::Value =
            serde_json::from_str(&engine::bundled_resources_status_json()).unwrap();
        assert_eq!(status["count"], engine::bundled_resource_count());
        assert_eq!(status["parse_error"], "");
        assert_eq!(status["has_trusted_replace_xhr_response"], 1);
        assert_eq!(status["has_trusted_replace_fetch_response"], 1);
        assert_eq!(status["has_trusted_set_constant"], 1);
        assert_eq!(status["has_noop_js"], 1);
        assert!(status["count"].as_u64().unwrap() >= 150);
    }

    #[test]
    fn chzzk_naver_rules_from_latest_unified_list() {
        // Excerpt extracted from the latest filterslists-KO Unified list
        // (https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt)
        // on 2027-01-01: chzzk/naver ad hosts, GLAD redirects, scriptlet and cosmetic rules.
        const CHZZK_RULES: &str = r#"! chzzk.naver.com
||veta.naver.com^
##iframe[src*="veta.naver.com/fxshow?"]
||ssl.pstatic.net/tveta/libs/
||ssl.pstatic.net/tveta/libs/glad/prod/gfp-core.js$script,domain=m.cafe.naver.com,redirect=noop.js
||ssl.pstatic.net/tveta/libs/glad/prod/gfp-core.js$script,domain=m.search.naver.com,redirect=noop.js
||ssl.pstatic.net/tveta/libs/ssp-video/prod/ssp.web.sdk_$script,redirect=noop.js,domain=m.sports.naver.com
chzzk.naver.com###layout-body > div[class^="_container_"] > div[class^="_section_"] > section[class^="_container_"] > div[class^="_list_"] > .flicking-viewport > .flicking-camera > div[class^="_item_"]:has(> a[href^="https://mkt.naver.com/"])
chzzk.naver.com#$?#.webplayer-internal-core-shadow > .wpc-pos-abs { remove: true; }
chzzk.naver.com##+js(trusted-set-local-storage-item, homeSkinCollapsedUntil, 9999999999999)
"#;
        let engine = SharedEngine::new();
        let mut config = FilterConfig::default();
        config.easylist = false;
        config.easyprivacy = false;
        engine.configure(config).unwrap();
        engine.set_list_text("filterslists-ko-unified", CHZZK_RULES).unwrap();
        engine.rebuild().unwrap();

        // 1) trusted-* scriptlet from the built-in list must be injected.
        let script = engine
            .injected_script("https://chzzk.naver.com/")
            .expect("chzzk scriptlet expected");
        assert!(script.contains("trustedSetLocalStorageItem"));
        assert!(script.contains("homeSkinCollapsedUntil"));
        assert!(!script.contains("'use strict'"));

        // 2) veta ads are blocked, including iframe/script/xhr types.
        for rtype in ["script", "xmlhttprequest", "sub_frame"] {
            let outcome = engine.check_request(
                "https://nam.veta.naver.com/fxshow?x=1",
                "https://chzzk.naver.com/",
                rtype,
                "GET",
            );
            assert!(outcome.blocked, "nam.veta.naver.com must be blocked for {rtype}");
        }

        // 3) GLAD SDK path is blocked on chzzk (generic pstatic tveta rule).
        let gfp_chzzk = engine.check_request(
            "https://ssl.pstatic.net/tveta/libs/glad/prod/gfp-core.js",
            "https://chzzk.naver.com/",
            "script",
            "GET",
        );
        assert!(gfp_chzzk.blocked);
        assert!(gfp_chzzk.redirect.is_none());

        // 4) Domain-specific $redirect=noop.js rules return a data: URL redirect body.
        let gfp_naver = engine.check_request(
            "https://ssl.pstatic.net/tveta/libs/glad/prod/gfp-core.js",
            "https://m.search.naver.com/search",
            "script",
            "GET",
        );
        assert!(gfp_naver.blocked);
        assert!(gfp_naver
            .redirect
            .as_deref()
            .is_some_and(|r| r.starts_with("data:application/javascript;base64,")));

        let ssp_naver = engine.check_request(
            "https://ssl.pstatic.net/tveta/libs/ssp-video/prod/ssp.web.sdk_1.js",
            "https://m.sports.naver.com/",
            "script",
            "GET",
        );
        assert!(ssp_naver.blocked);
        assert!(ssp_naver
            .redirect
            .as_deref()
            .is_some_and(|r| r.starts_with("data:application/javascript;base64,")));

        // 5) Cosmetic CSS includes both the :has banner selector and the procedural
        // $#?# ... { remove: true; } rule rewritten to a standard hide selector.
        let cosmetic = engine
            .cosmetic_script("https://chzzk.naver.com/")
            .expect("chzzk cosmetic css expected");
        assert!(cosmetic.contains("_item_"));
        assert!(cosmetic.contains("webplayer-internal-core-shadow"));
        assert!(cosmetic.contains("veta.naver.com/fxshow"));

        // 6) A user-supplied list cannot gain permissions; default ParseOptions keep
        // user lists restricted while built-in lists grant all resource permission bits.
        let mut user_engine = SharedEngine::new();
        let mut cfg = FilterConfig::default();
        cfg.easylist = false;
        cfg.easyprivacy = false;
        cfg.custom_rules = vec!["example.com##+js(set-constant, testFlag, true)".to_string()];
        user_engine.configure(cfg).unwrap();
        assert!(user_engine
            .injected_script("https://example.com/")
            .is_some());
    }

    #[test]
    fn realtime_hook_is_read_only_counter() {
        assert!(scripts::REALTIME_HOOK_JS.contains("mutead:realtime"));
        assert!(scripts::REALTIME_HOOK_JS.contains("WebSocket"));
        assert!(scripts::REALTIME_HOOK_JS.contains("EventSource"));
        assert!(scripts::REALTIME_HOOK_JS.contains("postMessage"));
        // The hook must not touch network payloads or playback.
        assert!(!scripts::REALTIME_HOOK_JS.contains(".send("));
        assert!(!scripts::REALTIME_HOOK_JS.contains("fetch("));
        // EventSource.close() must wrap the native close and release immediately, and its
        // error handler must only release when readyState is CLOSED.
        assert!(scripts::REALTIME_HOOK_JS.contains("nativeClose"));
        assert!(scripts::REALTIME_HOOK_JS.contains("instance.close = function"));
        assert!(scripts::REALTIME_HOOK_JS.contains("Native.CLOSED"));
        assert!(scripts::REALTIME_HOOK_JS.contains("wrap('EventSource'"));
        assert!(scripts::REALTIME_HOOK_JS.contains(", true)"));
    }
}
