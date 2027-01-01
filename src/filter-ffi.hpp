// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Thin C++ wrapper around the Rust `mutead-filter-ffi` C ABI.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct MuteAdEngine;

namespace mutead {

struct BuiltinFilterList {
	std::string key;
	std::string name;
	std::string url;
	std::string variant; // "standard" | "unified" | "classic" | ""
};

struct RequestDecision {
	bool blocked = false;
	bool important = false;
	// `data:<mime>;base64,...` URL from a `$redirect=` / `$redirect-rule` match, or empty.
	std::string redirect;
};

// Owns one opaque MuteAdEngine token. All tokens share the process-wide Rust engine whose
// configuration snapshot is an immutable Arc swapped atomically. Not copyable.
class FilterFfi {
public:
	FilterFfi();
	~FilterFfi();
	FilterFfi(const FilterFfi &) = delete;
	FilterFfi &operator=(const FilterFfi &) = delete;

	bool valid() const { return engine_ != nullptr; }

	bool Configure(const std::string &config_json, std::string *message = nullptr);
	bool SetListText(const std::string &key, const std::string &text, std::string *message = nullptr);
	bool ClearListText(const std::string &key, std::string *message = nullptr);
	bool Rebuild(std::string *message = nullptr);

	RequestDecision CheckRequest(const std::string &url, const std::string &source_url, const char *resource_type,
				     const char *method) const;
	bool ShouldBlockPopup(const std::string &opener_url, const std::string &target_url, bool user_initiated) const;
	std::string CosmeticScript(const std::string &url) const;
	std::string InjectedScript(const std::string &url) const;
	std::string StatsJson() const;
	void RecordBlocked(const std::string &url, const std::string &today) const;
	void ClearBlockStats(const std::string &today) const;
	std::string BlockStatsJson() const;
	void RestoreBlockStats(const std::string &json, const std::string &today) const;
	uint64_t Generation() const;
	std::string CacheKey() const;
	bool ExportSnapshot(std::string &out) const;
	bool RestoreSnapshot(const std::string &data, const std::string &expected_key) const;

private:
	MuteAdEngine *engine_ = nullptr;
};

std::vector<BuiltinFilterList> LoadBuiltinLists();
std::string RealtimeHookScript();
std::string NormalizeDomainEntry(const std::string &raw);
std::string ResourcesStatusJson();
bool UserscriptMatches(const std::string &raw, const std::string &url);
std::string UserscriptInfoJson(const std::string &raw);
uint32_t AbiVersion();

} // namespace mutead
