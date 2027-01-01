//! Host and per-site whitelist helpers.

/// Extracts the raw hostname slice from an absolute URL (no allocation).
///
/// The returned slice keeps the original casing and excludes userinfo, port and
/// trailing dots.
pub(crate) fn host_slice_from_url(url: &str) -> Option<&str> {
    let trimmed = url.trim();
    let scheme_end = trimmed.find("://")?;
    let scheme = &trimmed[..scheme_end];
    if !scheme.eq_ignore_ascii_case("http") && !scheme.eq_ignore_ascii_case("https") {
        // Still allow other hierarchical schemes (e.g. about:blank has no ://).
        if scheme.is_empty() {
            return None;
        }
    }
    let rest = &trimmed[scheme_end + 3..];
    let authority_end = rest
        .find(|c| c == '/' || c == '?' || c == '#')
        .unwrap_or(rest.len());
    let authority = &rest[..authority_end];
    // Strip userinfo.
    let host_port = match authority.rfind('@') {
        Some(idx) => &authority[idx + 1..],
        None => authority,
    };
    let host = if let Some(stripped) = host_port.strip_prefix('[') {
        // IPv6 literal: keep the brackets.
        let close = stripped.find(']')?;
        &host_port[..close + 2]
    } else {
        match host_port.rfind(':') {
            Some(idx) if host_port[idx + 1..].bytes().all(|b| b.is_ascii_digit()) => {
                &host_port[..idx]
            }
            _ => host_port,
        }
    };
    let host = host.trim_end_matches('.');
    if host.is_empty() {
        None
    } else {
        Some(host)
    }
}

/// Extracts the lower-cased hostname from an absolute URL, without port or userinfo.
pub fn host_from_url(url: &str) -> Option<String> {
    host_slice_from_url(url).map(|host| host.to_ascii_lowercase())
}

/// Normalizes a user supplied whitelist entry into a bare lower-case domain.
///
/// Accepts bare domains, `.example.com`, `*.example.com`, and full URLs.
pub fn normalize_domain_entry(raw: &str) -> Option<String> {
    let mut entry = raw.trim().to_ascii_lowercase();
    if entry.is_empty() || entry.len() > 253 {
        return None;
    }
    if let Some(idx) = entry.find("://") {
        entry = entry[idx + 3..].to_string();
    }
    if let Some(idx) = entry.find(|c| c == '/' || c == '?' || c == '#') {
        entry.truncate(idx);
    }
    if let Some(idx) = entry.rfind('@') {
        entry = entry[idx + 1..].to_string();
    }
    if !entry.starts_with('[') {
        if let Some(idx) = entry.rfind(':') {
            if entry[idx + 1..].chars().all(|c| c.is_ascii_digit()) && idx > 0 {
                entry.truncate(idx);
            }
        }
    }
    loop {
        if let Some(rest) = entry.strip_prefix("*.") {
            entry = rest.to_string();
        } else if let Some(rest) = entry.strip_prefix('.') {
            entry = rest.to_string();
        } else {
            break;
        }
    }
    entry = entry.trim_end_matches('.').to_string();
    // Pasting a full URL such as https://www.youtube.com/watch?v=... should store the
    // bare registrable-looking domain `youtube.com` (subdomain matching already covers www).
    if let Some(rest) = entry.strip_prefix("www.") {
        if !rest.is_empty() {
            entry = rest.to_string();
        }
    }
    if entry.is_empty() || entry.len() > 253 {
        return None;
    }
    let allowed = entry
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || matches!(c, '-' | '.' | '_' | ':'));
    if !allowed || entry.contains("..") {
        return None;
    }
    if !entry.contains('.') && entry != "localhost" {
        return None;
    }
    if entry.starts_with('.') || entry.starts_with('-') || entry.starts_with(':') {
        return None;
    }
    Some(entry)
}

/// Returns true when `host` equals an entry or is a subdomain of an entry.
///
/// Matching is ASCII case-insensitive and allocation-free so it can run on every
/// `WebResourceRequested` callback.
pub fn is_host_whitelisted(host: &str, whitelist: &[String]) -> bool {
    let host = host.trim_end_matches('.');
    if host.is_empty() {
        return false;
    }
    let host_len = host.len();
    for entry in whitelist {
        let entry = entry.as_str();
        if entry.is_empty() || entry.len() > host_len {
            continue;
        }
        if host.eq_ignore_ascii_case(entry) {
            return true;
        }
        if host_len > entry.len() + 1
            && host.as_bytes()[host_len - entry.len() - 1] == b'.'
            && host[host_len - entry.len()..].eq_ignore_ascii_case(entry)
        {
            return true;
        }
    }
    false
}

/// Returns true when the URL's host is whitelisted.
pub fn is_url_whitelisted(url: &str, whitelist: &[String]) -> bool {
    if whitelist.is_empty() {
        return false;
    }
    match host_slice_from_url(url) {
        Some(host) => is_host_whitelisted(host, whitelist),
        None => false,
    }
}
