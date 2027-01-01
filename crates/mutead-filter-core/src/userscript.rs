//! Lightweight UserScript header parsing and `@match` URL matching.
//!
//! Used by MuteAd's offline-cached userscript loader (for example FilteringDev/crackle)
//! and designed to be reusable for a future catalog of userscripts.

/// Parsed UserScript metadata and body.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Userscript {
    /// `@name` value (or empty when omitted).
    pub name: String,
    /// `@version` value (or empty when omitted).
    pub version: String,
    /// `@match` patterns in declaration order.
    pub matches: Vec<String>,
    /// Full original script text (including its metadata comment header).
    pub script: String,
}

fn directive_value<'a>(line: &'a str, key: &str) -> Option<&'a str> {
    let body = line.trim().trim_start_matches('/').trim();
    let rest = body.strip_prefix(key)?;
    if !rest.is_empty() && !rest.starts_with(char::is_whitespace) {
        return None;
    }
    Some(rest.trim())
}

impl Userscript {
    /// Parses a UserScript (`// ==UserScript== ... // ==/UserScript==`). Returns `None` when
    /// the header is missing or has no `@match` rules.
    pub fn parse(raw: &str) -> Option<Self> {
        if raw.trim().is_empty() {
            return None;
        }
        let mut in_header = false;
        let mut found_header = false;
        let mut name = String::new();
        let mut version = String::new();
        let mut matches = Vec::new();
        for line in raw.lines() {
            let trimmed = line.trim();
            if trimmed.contains("==UserScript==") {
                in_header = true;
                found_header = true;
                continue;
            }
            if trimmed.contains("==/UserScript==") {
                break;
            }
            if !in_header {
                continue;
            }
            if let Some(value) = directive_value(trimmed, "@name") {
                if name.is_empty() && !value.is_empty() {
                    name = value.to_string();
                }
            } else if let Some(value) = directive_value(trimmed, "@version") {
                if version.is_empty() && !value.is_empty() {
                    version = value.to_string();
                }
            } else if let Some(value) = directive_value(trimmed, "@match") {
                if !value.is_empty() {
                    matches.push(value.to_string());
                }
            }
        }
        if !found_header || matches.is_empty() {
            return None;
        }
        Some(Userscript {
            name,
            version,
            matches,
            script: raw.to_string(),
        })
    }

    /// True when `url` matches any `@match` pattern of this userscript.
    pub fn matches_url(&self, url: &str) -> bool {
        self.matches.iter().any(|pattern| match_pattern(pattern, url))
    }
}

struct ParsedUrl<'a> {
    scheme: &'a str,
    host: &'a str,
    path_and_query: String,
}

fn parse_url(url: &str) -> Option<ParsedUrl<'_>> {
    let trimmed = url.trim();
    let scheme_end = trimmed.find("://")?;
    let scheme = &trimmed[..scheme_end];
    let rest = &trimmed[scheme_end + 3..];
    let authority_end = rest.find(|c| c == '/' || c == '?' || c == '#').unwrap_or(rest.len());
    let authority = &rest[..authority_end];
    let host_port = match authority.rfind('@') {
        Some(idx) => &authority[idx + 1..],
        None => authority,
    };
    let host = if let Some(stripped) = host_port.strip_prefix('[') {
        let close = stripped.find(']')?;
        &host_port[..close + 2]
    } else {
        match host_port.rfind(':') {
            Some(idx) if host_port[idx + 1..].bytes().all(|b| b.is_ascii_digit()) => &host_port[..idx],
            _ => host_port,
        }
    };
    if host.is_empty() {
        return None;
    }
    let after = &rest[authority_end..];
    let without_fragment = match after.find('#') {
        Some(idx) => &after[..idx],
        None => after,
    };
    let path_and_query = if without_fragment.is_empty() {
        "/".to_string()
    } else if without_fragment.starts_with('?') {
        format!("/{without_fragment}")
    } else {
        without_fragment.to_string()
    };
    Some(ParsedUrl {
        scheme,
        host,
        path_and_query,
    })
}

fn wildcard_match(pattern: &str, text: &str) -> bool {
    let p = pattern.as_bytes();
    let t = text.as_bytes();
    let (mut pi, mut ti) = (0usize, 0usize);
    let (mut star, mut mark) = (None, 0usize);
    while ti < t.len() {
        if pi < p.len() && p[pi] == t[ti] {
            pi += 1;
            ti += 1;
        } else if pi < p.len() && p[pi] == b'*' {
            star = Some(pi);
            mark = ti;
            pi += 1;
        } else if let Some(star_idx) = star {
            pi = star_idx + 1;
            mark += 1;
            ti = mark;
        } else {
            return false;
        }
    }
    while pi < p.len() && p[pi] == b'*' {
        pi += 1;
    }
    pi == p.len()
}

/// Matches a Chromium/Tampermonkey-style `@match` pattern (`scheme://host/path`) against a
/// URL. `*` is allowed in the scheme, host and path; `*.example.com` also matches the bare
/// domain and its subdomains.
pub fn match_pattern(pattern: &str, url: &str) -> bool {
    let pattern = pattern.trim();
    let Some(scheme_end) = pattern.find("://") else {
        return false;
    };
    let pattern_scheme = &pattern[..scheme_end];
    let rest = &pattern[scheme_end + 3..];
    let host_end = rest.find('/').unwrap_or(rest.len());
    let pattern_host = &rest[..host_end];
    let pattern_path = if host_end < rest.len() { &rest[host_end..] } else { "/" };
    let Some(parsed) = parse_url(url) else {
        return false;
    };
    let scheme_ok = if pattern_scheme == "*" {
        parsed.scheme.eq_ignore_ascii_case("http") || parsed.scheme.eq_ignore_ascii_case("https")
    } else {
        pattern_scheme.eq_ignore_ascii_case(parsed.scheme)
    };
    if !scheme_ok {
        return false;
    }
    let host_lower = parsed.host.to_ascii_lowercase();
    let pattern_host_lower = pattern_host.to_ascii_lowercase();
    let host_ok = if let Some(base) = pattern_host_lower.strip_prefix("*.") {
        host_lower == base || host_lower.ends_with(&format!(".{base}"))
    } else if pattern_host_lower == "*" {
        true
    } else {
        wildcard_match(&pattern_host_lower, &host_lower)
    };
    if !host_ok {
        return false;
    }
    wildcard_match(pattern_path, &parsed.path_and_query)
}

/// Parses `raw` and returns true when its `@match` rules cover `url`.
pub fn script_matches_url(raw: &str, url: &str) -> bool {
    Userscript::parse(raw).is_some_and(|userscript| userscript.matches_url(url))
}

/// Returns a small JSON status document describing the parsed userscript header, or an
/// empty `parse_error` when valid. Used for one-line startup logs.
pub fn userscript_info_json(raw: &str) -> String {
    match Userscript::parse(raw) {
        Some(userscript) => serde_json::json!({
            "name": userscript.name,
            "version": userscript.version,
            "matches": userscript.matches,
            "bytes": userscript.script.len(),
            "parse_error": "",
        })
        .to_string(),
        None => serde_json::json!({
            "name": "",
            "version": "",
            "matches": [],
            "bytes": raw.len(),
            "parse_error": "missing ==UserScript== header or @match rules",
        })
        .to_string(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const CRACKLE_HEADER: &str = r#"// ==UserScript==
// @name         crackle
// @namespace    https://github.com/FilteringDev/crackle
// @license      MPL-2.0
// @version      2.3.1
// @match      *://chzzk.naver.com/*
// @match      *://*.chzzk.naver.com/*
// ==/UserScript==
(() => { window.__test = 1; })();
"#;

    #[test]
    fn parses_crackle_header_and_matches_chzzk_hosts() {
        let script = Userscript::parse(CRACKLE_HEADER).expect("valid userscript");
        assert_eq!(script.name, "crackle");
        assert_eq!(script.version, "2.3.1");
        assert_eq!(script.matches.len(), 2);
        assert!(script.matches_url("https://chzzk.naver.com/"));
        assert!(script.matches_url("https://chzzk.naver.com/live/123?x=1"));
        assert!(script.matches_url("http://chzzk.naver.com/"));
        assert!(script.matches_url("https://www.chzzk.naver.com/live"));
        assert!(script.matches_url("https://live.chzzk.naver.com/x"));
        assert!(!script.matches_url("https://naver.com/"));
        assert!(!script.matches_url("https://evilchzzk.naver.com/"));
        assert!(!script.matches_url("https://chzzk.naver.com.evil.test/"));
        assert!(!script.matches_url("ftp://chzzk.naver.com/"));
    }

    #[test]
    fn rejects_missing_header_or_matches_and_reports_info() {
        assert!(Userscript::parse("console.log('no header')").is_none());
        assert!(Userscript::parse("// ==UserScript==\n// @name x\n// ==/UserScript==\n").is_none());
        let info: serde_json::Value = serde_json::from_str(&userscript_info_json(CRACKLE_HEADER)).unwrap();
        assert_eq!(info["name"], "crackle");
        assert_eq!(info["version"], "2.3.1");
        assert_eq!(info["matches"].as_array().unwrap().len(), 2);
        assert_eq!(info["parse_error"], "");
        assert!(script_matches_url(CRACKLE_HEADER, "https://chzzk.naver.com/live/1"));
        assert!(!script_matches_url(CRACKLE_HEADER, "https://example.com/"));
    }
}
