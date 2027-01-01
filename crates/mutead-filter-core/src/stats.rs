//! Lightweight in-memory ad-block statistics (cumulative/today counters + TOP 10 domains).

use serde_json::{json, Value};
use std::collections::BTreeMap;

use crate::whitelist::host_slice_from_url;

const MULTI_PART_SUFFIXES: &[&str] = &[
    "co.kr", "or.kr", "ne.kr", "go.kr", "ac.kr", "re.kr", "pe.kr", "kr", "co.jp", "ne.jp", "or.jp",
    "co.uk", "org.uk", "ac.uk", "com.au", "net.au", "org.au", "com.br", "com.cn", "com.tw",
    "com.vn", "co.id", "co.in", "com.mx", "com.tr", "com.sg", "com.my", "com.ph",
];

/// Extracts a compact registrable-looking domain from a URL or host (lower-case, no `www.`).
///
/// Examples: `https://securepubads.g.doubleclick.net/x` -> `doubleclick.net`,
/// `https://www.youtube.com/watch?v=1` -> `youtube.com`, `https://a.b.co.kr/x` -> `b.co.kr`.
pub fn domain_from_url(input: &str) -> Option<String> {
    let trimmed = input.trim();
    if trimmed.is_empty() {
        return None;
    }
    let host = match host_slice_from_url(trimmed) {
        Some(host) => host,
        None => trimmed.trim_end_matches('.'),
    };
    let host = host
        .split(':')
        .next()
        .unwrap_or(host)
        .trim_end_matches('.')
        .to_ascii_lowercase();
    let host = host.strip_prefix("www.").unwrap_or(&host);
    if host.is_empty() || host.parse::<std::net::IpAddr>().is_ok() {
        return Some(host.to_string()).filter(|h| !h.is_empty());
    }
    let labels: Vec<&str> = host.split('.').filter(|label| !label.is_empty()).collect();
    if labels.len() <= 2 {
        return Some(host.to_string());
    }
    let last_two = format!("{}.{}", labels[labels.len() - 2], labels[labels.len() - 1]);
    let keep = if MULTI_PART_SUFFIXES.contains(&last_two.as_str()) {
        3
    } else {
        2
    };
    let start = labels.len().saturating_sub(keep);
    Some(labels[start..].join("."))
}

/// Memory-only statistics state. `today` is rolled over whenever the caller supplies a new
/// local date string (`YYYY-MM-DD`).
#[derive(Debug, Default, Clone)]
pub struct BlockedStats {
    total: u64,
    today: u64,
    date: String,
    domains: BTreeMap<String, u64>,
}

impl BlockedStats {
    /// Records one blocked (or redirected) request for `url` on local date `today`.
    pub fn record(&mut self, url: &str, today: &str) {
        self.roll_date(today);
        self.total = self.total.saturating_add(1);
        self.today = self.today.saturating_add(1);
        if let Some(domain) = domain_from_url(url) {
            let entry = self.domains.entry(domain).or_insert(0);
            *entry = entry.saturating_add(1);
        }
    }

    /// Clears counters and domain aggregation for a fresh start at `today`.
    pub fn clear(&mut self, today: &str) {
        self.total = 0;
        self.today = 0;
        self.date = today.to_string();
        self.domains.clear();
    }

    /// Cumulative blocked count.
    pub fn total(&self) -> u64 {
        self.total
    }

    /// Blocked count for the current local date.
    pub fn today(&self) -> u64 {
        self.today
    }

    /// Top `limit` domains ordered by count descending (then domain ascending).
    pub fn top_domains(&self, limit: usize) -> Vec<(String, u64)> {
        let mut items: Vec<(String, u64)> =
            self.domains.iter().map(|(k, v)| (k.clone(), *v)).collect();
        items.sort_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.cmp(&b.0)));
        items.truncate(limit);
        items
    }

    fn roll_date(&mut self, today: &str) {
        if self.date != today {
            self.date = today.to_string();
            self.today = 0;
        }
    }

    /// Serializes the lightweight JSON document (only TOP 10 domains are stored on disk).
    pub fn to_json(&self) -> String {
        let top: Vec<Value> = self
            .top_domains(10)
            .into_iter()
            .map(|(domain, count)| json!([domain, count]))
            .collect();
        json!({
            "total": self.total,
            "today": self.today,
            "date": self.date,
            "top": top,
        })
        .to_string()
    }

    /// Restores a stats JSON document saved earlier. Invalid fields are ignored safely.
    pub fn from_json(raw: &str, today: &str) -> Self {
        let mut stats = BlockedStats::default();
        stats.date = today.to_string();
        let Ok(value) = serde_json::from_str::<Value>(raw) else {
            return stats;
        };
        stats.total = value.get("total").and_then(Value::as_u64).unwrap_or(0);
        let saved_date = value.get("date").and_then(Value::as_str).unwrap_or("");
        if saved_date == today {
            stats.today = value.get("today").and_then(Value::as_u64).unwrap_or(0);
        }
        if let Some(top) = value.get("top").and_then(Value::as_array) {
            for item in top {
                let Some(pair) = item.as_array() else { continue };
                let (Some(domain), Some(count)) = (
                    pair.first().and_then(Value::as_str),
                    pair.get(1).and_then(Value::as_u64),
                ) else {
                    continue;
                };
                if domain.is_empty() || count == 0 {
                    continue;
                }
                stats.domains.insert(domain.to_string(), count);
            }
        }
        stats
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn domain_extraction_handles_urls_and_hosts() {
        assert_eq!(
            domain_from_url("https://securepubads.g.doubleclick.net/tag/js/gpt.js").as_deref(),
            Some("doubleclick.net")
        );
        assert_eq!(
            domain_from_url("https://www.youtube.com/watch?v=dQw4w9WgXcQ").as_deref(),
            Some("youtube.com")
        );
        assert_eq!(
            domain_from_url("https://news.naver.com/main/read").as_deref(),
            Some("naver.com")
        );
        assert_eq!(domain_from_url("https://a.b.co.kr/x").as_deref(), Some("b.co.kr"));
        assert_eq!(domain_from_url("ads.example.com").as_deref(), Some("example.com"));
        assert_eq!(domain_from_url("https://127.0.0.1:8080/x").as_deref(), Some("127.0.0.1"));
        assert_eq!(domain_from_url(""), None);
    }

    #[test]
    fn top_domains_limited_to_ten_sorted_by_count() {
        let mut stats = BlockedStats::default();
        let counts = [
            (1u64, 5u64),
            (2, 4),
            (3, 5),
            (4, 3),
            (5, 2),
            (6, 2),
            (7, 2),
            (8, 2),
            (9, 1),
            (10, 1),
            (11, 1),
            (12, 1),
        ];
        for (i, count) in counts {
            for _ in 0..count {
                stats.record(&format!("https://ad{}.example/x.js", i), "2027-01-01");
            }
        }
        let top = stats.top_domains(10);
        assert_eq!(top.len(), 10);
        assert_eq!(top[0], ("ad1.example".to_string(), 5));
        assert_eq!(top[1], ("ad3.example".to_string(), 5));
        assert_eq!(top[2], ("ad2.example".to_string(), 4));
        assert_eq!(top[3], ("ad4.example".to_string(), 3));
        assert_eq!(top[4], ("ad5.example".to_string(), 2));
        assert_eq!(top[7], ("ad8.example".to_string(), 2));
        // Four domains have count 1; only two fit into the top 10 (lexicographic tie-break).
        assert_eq!(top[8], ("ad10.example".to_string(), 1));
        assert_eq!(top[9], ("ad11.example".to_string(), 1));
        assert_eq!(stats.total(), 29);
        assert_eq!(stats.today(), 29);
    }

    #[test]
    fn today_rolls_over_and_json_roundtrips_top10() {
        let mut stats = BlockedStats::default();
        for i in 1..=12u64 {
            stats.record(&format!("https://site{}.example/ad.js", i), "2027-01-01");
        }
        stats.record("https://site12.example/ad2.js", "2027-01-01");
        assert_eq!(stats.total(), 13);
        assert_eq!(stats.today(), 13);
        let json = stats.to_json();
        let parsed: Value = serde_json::from_str(&json).unwrap();
        assert_eq!(parsed["total"], 13);
        assert_eq!(parsed["today"], 13);
        assert_eq!(parsed["top"].as_array().unwrap().len(), 10);
        assert_eq!(parsed["top"][0][0], "site12.example");
        assert_eq!(parsed["top"][0][1], 2);

        // Restoring on the same day keeps today's count; next day resets today only.
        let mut restored = BlockedStats::from_json(&json, "2027-01-01");
        assert_eq!(restored.total(), 13);
        assert_eq!(restored.today(), 13);
        restored.record("https://new.example/ad.js", "2027-01-02");
        assert_eq!(restored.total(), 14);
        assert_eq!(restored.today(), 1);
        assert_eq!(BlockedStats::from_json("not json", "2027-01-02").total(), 0);

        restored.clear("2027-01-02");
        assert_eq!(restored.total(), 0);
        assert_eq!(restored.today(), 0);
        assert!(restored.top_domains(10).is_empty());
    }
}
