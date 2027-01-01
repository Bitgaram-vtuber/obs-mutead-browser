// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "filter-ffi.hpp"

#include "util.hpp"

#include "mutead_filter.h"

namespace mutead {

namespace {

std::string TakeOwnedString(char *ptr)
{
	if (!ptr)
		return {};
	std::string value(ptr);
	mutead_string_free(ptr);
	return value;
}

std::string TakeStatus(MuteAdStatus &status, bool *ok)
{
	std::string message;
	if (status.message) {
		message = status.message;
	}
	if (ok)
		*ok = (status.code == 0);
	mutead_status_free(&status);
	return message;
}

} // namespace

FilterFfi::FilterFfi()
{
	engine_ = mutead_engine_create();
}

FilterFfi::~FilterFfi()
{
	if (engine_) {
		mutead_engine_destroy(engine_);
		engine_ = nullptr;
	}
}

bool FilterFfi::Configure(const std::string &config_json, std::string *message)
{
	if (!engine_)
		return false;
	MuteAdStatus status = mutead_engine_configure(engine_, config_json.c_str());
	bool ok = false;
	std::string msg = TakeStatus(status, &ok);
	if (message)
		*message = msg;
	return ok;
}

bool FilterFfi::SetListText(const std::string &key, const std::string &text, std::string *message)
{
	if (!engine_)
		return false;
	MuteAdStatus status = mutead_engine_set_list_text(engine_, key.c_str(), text.c_str());
	bool ok = false;
	std::string msg = TakeStatus(status, &ok);
	if (message)
		*message = msg;
	return ok;
}

bool FilterFfi::ClearListText(const std::string &key, std::string *message)
{
	if (!engine_)
		return false;
	MuteAdStatus status = mutead_engine_clear_list_text(engine_, key.c_str());
	bool ok = false;
	std::string msg = TakeStatus(status, &ok);
	if (message)
		*message = msg;
	return ok;
}

bool FilterFfi::Rebuild(std::string *message)
{
	if (!engine_)
		return false;
	MuteAdStatus status = mutead_engine_rebuild(engine_);
	bool ok = false;
	std::string msg = TakeStatus(status, &ok);
	if (message)
		*message = msg;
	return ok;
}

RequestDecision FilterFfi::CheckRequest(const std::string &url, const std::string &source_url,
					const char *resource_type, const char *method) const
{
	RequestDecision decision;
	if (!engine_)
		return decision;
	const char *type = resource_type ? resource_type : "other";
	const char *verb = (method && *method) ? method : "GET";
	char *redirect = nullptr;
	MuteAdMatch match = mutead_engine_check_request_ex(engine_, url.c_str(), source_url.c_str(), type, verb,
							   &redirect);
	decision.blocked = match.blocked != 0;
	decision.important = match.important != 0;
	if (redirect) {
		decision.redirect.assign(redirect);
		mutead_string_free(redirect);
	}
	return decision;
}

bool FilterFfi::ShouldBlockPopup(const std::string &opener_url, const std::string &target_url,
				 bool user_initiated) const
{
	if (!engine_)
		return false;
	return mutead_engine_should_block_popup(engine_, opener_url.c_str(), target_url.c_str(),
						user_initiated ? 1 : 0) != 0;
}

std::string FilterFfi::CosmeticScript(const std::string &url) const
{
	if (!engine_)
		return {};
	return TakeOwnedString(mutead_engine_cosmetic_script(engine_, url.c_str()));
}

std::string FilterFfi::InjectedScript(const std::string &url) const
{
	if (!engine_)
		return {};
	return TakeOwnedString(mutead_engine_injected_script(engine_, url.c_str()));
}

std::string FilterFfi::StatsJson() const
{
	if (!engine_)
		return "{}";
	return TakeOwnedString(mutead_engine_stats_json(engine_));
}

uint64_t FilterFfi::Generation() const
{
	if (!engine_)
		return 0;
	return mutead_engine_generation(engine_);
}

std::string FilterFfi::CacheKey() const
{
	if (!engine_)
		return {};
	return TakeOwnedString(mutead_engine_cache_key(engine_));
}

bool FilterFfi::ExportSnapshot(std::string &out) const
{
	out.clear();
	if (!engine_)
		return false;
	uint8_t *data = nullptr;
	size_t len = 0;
	MuteAdStatus status = mutead_engine_export_snapshot(engine_, &data, &len);
	bool ok = false;
	TakeStatus(status, &ok);
	if (!ok || !data || len == 0) {
		if (data)
			mutead_buffer_free(data, len);
		return false;
	}
	out.assign(reinterpret_cast<const char *>(data), len);
	mutead_buffer_free(data, len);
	return true;
}

bool FilterFfi::RestoreSnapshot(const std::string &data, const std::string &expected_key) const
{
	if (!engine_ || data.empty() || expected_key.empty())
		return false;
	MuteAdStatus status = mutead_engine_restore_snapshot(
		engine_, reinterpret_cast<const uint8_t *>(data.data()), data.size(), expected_key.c_str());
	bool ok = false;
	TakeStatus(status, &ok);
	return ok;
}

void FilterFfi::RecordBlocked(const std::string &url, const std::string &today) const
{
	if (!engine_ || url.empty() || today.empty())
		return;
	mutead_stats_record(url.c_str(), today.c_str());
}

void FilterFfi::ClearBlockStats(const std::string &today) const
{
	if (!engine_)
		return;
	mutead_stats_clear(today.c_str());
}

std::string FilterFfi::BlockStatsJson() const
{
	if (!engine_)
		return "{}";
	return TakeOwnedString(mutead_stats_json());
}

void FilterFfi::RestoreBlockStats(const std::string &json, const std::string &today) const
{
	if (!engine_)
		return;
	mutead_stats_restore_json(json.c_str(), today.c_str());
}

std::string NormalizeDomainEntry(const std::string &raw)
{
	if (raw.empty())
		return {};
	return TakeOwnedString(mutead_normalize_domain(raw.c_str()));
}

std::string ResourcesStatusJson()
{
	return TakeOwnedString(mutead_resources_status_json());
}

bool UserscriptMatches(const std::string &raw, const std::string &url)
{
	if (raw.empty() || url.empty())
		return false;
	return mutead_userscript_matches(raw.c_str(), url.c_str()) != 0;
}

std::string UserscriptInfoJson(const std::string &raw)
{
	return TakeOwnedString(mutead_userscript_info_json(raw.c_str()));
}

uint32_t AbiVersion()
{
	return mutead_abi_version();
}

std::string RealtimeHookScript()
{
	return TakeOwnedString(mutead_realtime_hook_script());
}

std::vector<BuiltinFilterList> LoadBuiltinLists()
{
	std::vector<BuiltinFilterList> result;
	std::string json = TakeOwnedString(mutead_builtin_lists_json());
	// The FFI emits a flat JSON array of small objects. Split them on "},{"
	size_t pos = 0;
	while (pos < json.size()) {
		size_t open = json.find('{', pos);
		if (open == std::string::npos)
			break;
		size_t close = json.find('}', open);
		if (close == std::string::npos)
			break;
		std::string object = json.substr(open, close - open + 1);
		BuiltinFilterList item;
		ExtractJsonStringField(object, "key", item.key);
		ExtractJsonStringField(object, "name", item.name);
		ExtractJsonStringField(object, "url", item.url);
		ExtractJsonStringField(object, "variant", item.variant);
		if (!item.key.empty() && !item.url.empty())
			result.push_back(std::move(item));
		pos = close + 1;
	}
	return result;
}

} // namespace mutead
