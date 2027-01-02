// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "filter-service.hpp"

#include "util.hpp"

#include <obs-data.h>
#include <util/platform.h>

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <set>

#include <winhttp.h>

#ifndef MUTEAD_VERSION
#define MUTEAD_VERSION "1.2.2"
#endif

namespace mutead {

namespace {

constexpr const char *kLatestReleaseApiUrl =
	"https://api.github.com/repos/Bitgaram-vtuber/obs-mutead-browser/releases/latest";
constexpr const char *kReleasesLatestUrl =
	"https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest";
constexpr int64_t kUpdateCheckIntervalSeconds = 24 * 3600;

constexpr size_t kMaxListBytes = 16 * 1024 * 1024;
constexpr size_t kMaxCustomUrls = 32;
constexpr size_t kMaxCustomRules = 5000;
constexpr size_t kMaxWhitelist = 500;
constexpr auto kRefreshInterval = std::chrono::hours(6);
constexpr int64_t kStaleAfterSeconds = 6 * 3600;
constexpr size_t kMaxEngineCacheBytes = 256 * 1024 * 1024;
constexpr const char *kCrackleUserscriptUrl =
	"https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js";
constexpr size_t kMaxUserscriptBytes = 1024 * 1024;
constexpr int64_t kCatalogStaleSeconds = 24 * 3600;
constexpr size_t kMaxCatalogCacheBytes = 8 * 1024 * 1024;
constexpr const char *kUBlockIndexUrl =
	"https://raw.githubusercontent.com/gorhill/uBlock/master/assets/assets.json";
constexpr const char *kUBlockIndexFallbackUrl =
	"https://ublockorigin.github.io/uAssetsCDN/ublock/assets.json";
constexpr const char *kAdGuardIndexUrl =
	"https://filters.adtidy.org/extension/ublock/filters.json";

struct WinHttpHandle {
	HINTERNET handle = nullptr;
	WinHttpHandle() = default;
	explicit WinHttpHandle(HINTERNET h) : handle(h) {}
	WinHttpHandle(const WinHttpHandle &) = delete;
	WinHttpHandle &operator=(const WinHttpHandle &) = delete;
	~WinHttpHandle()
	{
		if (handle)
			WinHttpCloseHandle(handle);
	}
	explicit operator bool() const { return handle != nullptr; }
};

// Returns the age of the cache file in seconds, or -1 when it does not exist.
int64_t CacheAgeSeconds(const std::wstring &path)
{
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
		return -1;
	if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		return -1;
	FILETIME now{};
	GetSystemTimeAsFileTime(&now);
	ULARGE_INTEGER now_value{};
	now_value.LowPart = now.dwLowDateTime;
	now_value.HighPart = now.dwHighDateTime;
	ULARGE_INTEGER file_value{};
	file_value.LowPart = data.ftLastWriteTime.dwLowDateTime;
	file_value.HighPart = data.ftLastWriteTime.dwHighDateTime;
	if (now_value.QuadPart <= file_value.QuadPart)
		return 0;
	const uint64_t diff_100ns = now_value.QuadPart - file_value.QuadPart;
	return static_cast<int64_t>(diff_100ns / 10000000ull);
}

// Downloads `url` over HTTP(S) with strict timeouts and a hard size cap.
bool HttpDownload(const std::wstring &url, std::string &out, std::wstring &error, bool &retryable,
		  const std::string &user_agent = std::string(), int timeout_ms = 0,
		  size_t max_bytes = kMaxListBytes)
{
	out.clear();
	retryable = false;
	URL_COMPONENTS uc{};
	uc.dwStructSize = sizeof(uc);
	wchar_t host[256] = {};
	wchar_t path[8192] = {};
	wchar_t extra[2048] = {};
	uc.lpszHostName = host;
	uc.dwHostNameLength = ARRAYSIZE(host);
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = ARRAYSIZE(path);
	uc.lpszExtraInfo = extra;
	uc.dwExtraInfoLength = ARRAYSIZE(extra);
	if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
		error = L"URL을 해석할 수 없습니다";
		return false;
	}
	if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
		error = L"지원하지 않는 URL 스킴입니다";
		return false;
	}

	const std::wstring wide_agent =
		user_agent.empty() ? std::wstring(L"MuteAd/0.1 (OBS Studio browser source)") : Utf8ToWide(user_agent);
	WinHttpHandle session(WinHttpOpen(wide_agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
					  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session.handle) {
		session.handle = WinHttpOpen(wide_agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
					     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	}
	if (!session) {
		error = L"네트워크 세션을 만들 수 없습니다";
		retryable = true;
		return false;
	}
	if (timeout_ms > 0)
		WinHttpSetTimeouts(session.handle, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
	else
		WinHttpSetTimeouts(session.handle, 8000, 8000, 12000, 12000);

	WinHttpHandle connect(WinHttpConnect(session.handle, host, uc.nPort, 0));
	if (!connect) {
		error = L"서버에 연결할 수 없습니다";
		retryable = true;
		return false;
	}

	std::wstring target(path, uc.dwUrlPathLength);
	if (target.empty())
		target = L"/";
	if (uc.dwExtraInfoLength > 0)
		target.append(extra, uc.dwExtraInfoLength);

	DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	WinHttpHandle request(WinHttpOpenRequest(connect.handle, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER,
						 WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
	if (!request) {
		error = L"요청을 만들 수 없습니다";
		retryable = true;
		return false;
	}
	const wchar_t *headers = L"Accept: text/plain, */*\r\nCache-Control: no-cache\r\n";
	WinHttpAddRequestHeaders(request.handle, headers, static_cast<DWORD>(-1),
				 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

	if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
	    !WinHttpReceiveResponse(request.handle, nullptr)) {
		error = L"네트워크 요청에 실패했습니다 (오프라인 상태일 수 있습니다)";
		retryable = true;
		return false;
	}

	DWORD status = 0;
	DWORD status_size = sizeof(status);
	if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				 WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX) ||
	    status != 200) {
		error = L"HTTP 상태 코드 " + std::to_wstring(status);
		// Rate limiting (429), request timeout (408), and server-side 5xx are transient;
		// other HTTP statuses (403/404/...) are treated as permanent until the next refresh.
		retryable = status == 408 || status == 425 || status == 429 || (status >= 500 && status <= 599);
		return false;
	}

	char buffer[16384];
	for (;;) {
		DWORD available = 0;
		if (!WinHttpQueryDataAvailable(request.handle, &available))
			break;
		if (available == 0)
			break;
		DWORD want = std::min<DWORD>(available, static_cast<DWORD>(sizeof(buffer)));
		DWORD read = 0;
		if (!WinHttpReadData(request.handle, buffer, want, &read) || read == 0)
			break;
		if (out.size() + read > max_bytes) {
			error = L"응답이 최대 크기를 초과했습니다";
			out.clear();
			return false;
		}
		out.append(buffer, read);
	}
	if (out.empty()) {
		error = L"빈 응답을 받았습니다 (일시적인 서버 오류일 수 있습니다)";
		retryable = true;
		return false;
	}
	return true;
}

const char *KeyForVariant(const std::string &variant)
{
	if (variant == "standard")
		return "filterslists-ko-standard";
	if (variant == "classic")
		return "filterslists-ko-classic";
	// Unified is the default variant.
	return "filterslists-ko-unified";
}

bool IsBuiltinSelected(const BuiltinFilterList &list, const GlobalFilterSettings &settings)
{
	if (!list.variant.empty())
		return list.variant == settings.variant;
	if (list.key == "easylist")
		return settings.easylist;
	if (list.key == "easyprivacy")
		return settings.easyprivacy;
	if (list.key == "ublock-badware")
		return settings.badware;
	return false;
}

std::string StoreField(const std::string &text)
{
	std::string out;
	out.reserve(text.size());
	for (char c : text) {
		if (c == '\t' || c == '\r' || c == '\n')
			out += ' ';
		else
			out += c;
	}
	return TrimCopy(out);
}

std::vector<std::string> SplitOn(const std::string &text, char separator)
{
	std::vector<std::string> parts;
	size_t start = 0;
	while (start <= text.size()) {
		const size_t end = text.find(separator, start);
		parts.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	return parts;
}

bool IsValidHttpUrl(const std::string &url)
{
	if (url.empty() || url.size() > 2048)
		return false;
	std::string lower = url;
	std::transform(lower.begin(), lower.end(), lower.begin(),
		       [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
	return lower.rfind("https://", 0) == 0 || lower.rfind("http://", 0) == 0;
}

int64_t NowUnixSeconds()
{
	return std::chrono::duration_cast<std::chrono::seconds>(
		       std::chrono::system_clock::now().time_since_epoch())
		.count();
}

void ReplaceAll(std::string &text, const std::string &needle, const std::string &value)
{
	if (needle.empty())
		return;
	size_t pos = 0;
	while ((pos = text.find(needle, pos)) != std::string::npos) {
		text.replace(pos, needle.size(), value);
		pos += value.size();
	}
}

std::string StripVersionPrefix(std::string version)
{
	version = TrimCopy(version);
	if (!version.empty() && (version[0] == 'v' || version[0] == 'V'))
		version.erase(0, 1);
	return version;
}

bool ParseSemver(const std::string &text, int &major, int &minor, int &patch)
{
	const std::string value = StripVersionPrefix(text);
	int numbers[3] = {0, 0, 0};
	size_t pos = 0;
	for (int part = 0; part < 3; ++part) {
		if (pos >= value.size() || value[pos] < '0' || value[pos] > '9')
			return false;
		int number = 0;
		while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9') {
			number = number * 10 + (value[pos] - '0');
			if (number > 1000000)
				return false;
			++pos;
		}
		numbers[part] = number;
		if (part < 2) {
			if (pos >= value.size() || value[pos] != '.')
				return false;
			++pos;
		}
	}
	major = numbers[0];
	minor = numbers[1];
	patch = numbers[2];
	return true;
}

bool IsNewerVersion(const std::string &candidate, const std::string &current)
{
	int cmajor = 0, cminor = 0, cpatch = 0;
	int nmajor = 0, nminor = 0, npatch = 0;
	if (!ParseSemver(candidate, cmajor, cminor, cpatch) || !ParseSemver(current, nmajor, nminor, npatch))
		return false;
	if (cmajor != nmajor)
		return cmajor > nmajor;
	if (cminor != nminor)
		return cminor > nminor;
	return cpatch > npatch;
}

} // namespace

FilterService &FilterService::Instance()
{
	static FilterService instance;
	return instance;
}

FilterService::~FilterService()
{
	if (worker_.joinable()) {
		{
			std::lock_guard<std::mutex> lock(wake_m_);
			stop_flag_ = true;
		}
		wake_cv_.notify_all();
		worker_.join();
	}
}

std::string FilterService::ConfigPath() const
{
	char *path = obs_module_config_path("filter-settings.json");
	if (!path)
		return {};
	std::string result(path);
	bfree(path);
	return result;
}

std::string FilterService::ConfigDir() const
{
	char *dir = obs_module_config_path("");
	if (dir) {
		std::string result(dir);
		bfree(dir);
		while (result.size() > 1 && (result.back() == '/' || result.back() == '\\'))
			result.pop_back();
		if (!result.empty())
			return result;
	}
	// Fallback: derive the parent directory from the full config path.
	const std::string full = ConfigPath();
	const size_t slash = full.find_last_of("/\\");
	if (slash == std::string::npos || slash == 0)
		return {};
	return full.substr(0, slash);
}

bool FilterService::HttpGetSmall(const std::string &url, const std::string &user_agent, int timeout_ms,
				 size_t max_bytes, std::string &out) const
{
	if (!IsValidHttpUrl(url) || max_bytes == 0)
		return false;
	std::wstring error;
	bool retryable = false;
	return HttpDownload(Utf8ToWide(url), out, error, retryable, user_agent, timeout_ms, max_bytes);
}

void FilterService::LogConfigDirFailureOnce(const std::string &dir) const
{
	if (config_dir_failure_logged_)
		return;
	config_dir_failure_logged_ = true;
	Log(LOG_WARNING, "필터 설정 디렉터리를 만들지 못했습니다: %s",
	    dir.empty() ? "(경로 확인 실패)" : dir.c_str());
}

bool FilterService::EnsureConfigDirectory() const
{
	const std::string dir = ConfigDir();
	if (dir.empty()) {
		LogConfigDirFailureOnce(dir);
		return false;
	}
	// os_mkdirs creates intermediate directories recursively; verify with Win32 instead of
	// relying on its return convention so an already-existing folder is always accepted.
	os_mkdirs(dir.c_str());
	const DWORD attrs = GetFileAttributesA(dir.c_str());
	if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
		LogConfigDirFailureOnce(dir);
		return false;
	}
	return true;
}

std::wstring FilterService::CachePath(const std::string &key) const
{
	std::wstring dir = LocalAppDataMuteAd(L"filter-cache");
	if (dir.empty())
		return {};
	return dir + L"\\" + Utf8ToWide(Fnv1aHex(key)) + L".txt";
}

void FilterService::LoadSettingsLocked()
{
	settings_ = GlobalFilterSettings{};
	const std::string path = ConfigPath();
	if (path.empty())
		return;
	obs_data_t *data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		return;

	obs_data_set_default_string(data, "variant", "unified");
	obs_data_set_default_bool(data, "block_ads", true);
	obs_data_set_default_bool(data, "variant_enabled", true);
	obs_data_set_default_bool(data, "easylist", true);
	obs_data_set_default_bool(data, "easyprivacy", true);
	obs_data_set_default_bool(data, "badware", false);
	obs_data_set_default_bool(data, "popup_block", true);
	obs_data_set_default_bool(data, "cosmetic", true);
	obs_data_set_default_bool(data, "crackle_enabled", true);
	obs_data_set_default_string(data, "last_update", "");
	obs_data_set_default_bool(data, "last_update_failed", false);
	obs_data_set_default_bool(data, "check_updates_on_startup", true);
	obs_data_set_default_int(data, "last_update_check", 0);
	obs_data_set_default_string(data, "latest_release_version", "");
	obs_data_set_default_string(data, "latest_release_url", "");
	obs_data_set_default_string(data, "last_seen_version", "");
	obs_data_set_default_string(data, "custom_urls", "");
	obs_data_set_default_string(data, "disabled_custom_urls", "");
	obs_data_set_default_string(data, "store_filters", "");
	obs_data_set_default_string(data, "custom_rules", "");
	obs_data_set_default_string(data, "whitelist", "");

	GlobalFilterSettings raw;
	raw.variant = obs_data_get_string(data, "variant");
	raw.block_ads = obs_data_get_bool(data, "block_ads");
	raw.variant_enabled = obs_data_get_bool(data, "variant_enabled");
	raw.easylist = obs_data_get_bool(data, "easylist");
	raw.easyprivacy = obs_data_get_bool(data, "easyprivacy");
	raw.badware = obs_data_get_bool(data, "badware");
	raw.popup_block = obs_data_get_bool(data, "popup_block");
	raw.cosmetic = obs_data_get_bool(data, "cosmetic");
	raw.crackle_enabled = obs_data_get_bool(data, "crackle_enabled");
	raw.last_update = obs_data_get_string(data, "last_update");
	raw.last_update_failed = obs_data_get_bool(data, "last_update_failed");
	raw.check_updates_on_startup = obs_data_get_bool(data, "check_updates_on_startup");
	raw.last_update_check = obs_data_get_int(data, "last_update_check");
	raw.latest_release_version = obs_data_get_string(data, "latest_release_version");
	raw.latest_release_url = obs_data_get_string(data, "latest_release_url");
	raw.last_seen_version = obs_data_get_string(data, "last_seen_version");
	raw.custom_urls = SplitLines(obs_data_get_string(data, "custom_urls"));
	raw.disabled_custom_urls = SplitLines(obs_data_get_string(data, "disabled_custom_urls"));
	for (const std::string &line : SplitOn(obs_data_get_string(data, "store_filters"), '\n')) {
		if (line.empty())
			continue;
		const auto parts = SplitOn(line, '\t');
		if (parts.size() < 7)
			continue;
		StoreFilter entry;
		entry.enabled = TrimCopy(parts[0]) != "0";
		entry.key = TrimCopy(parts[1]);
		entry.kind = TrimCopy(parts[2]);
		entry.name = TrimCopy(parts[3]);
		entry.description = TrimCopy(parts[4]);
		entry.installed_url = TrimCopy(parts[5]);
		for (const std::string &url : SplitOn(parts[6], '|')) {
			const std::string trimmed = TrimCopy(url);
			if (!trimmed.empty())
				entry.urls.push_back(trimmed);
		}
		raw.store_filters.push_back(std::move(entry));
	}
	raw.custom_rules = SplitLines(obs_data_get_string(data, "custom_rules"));
	raw.whitelist = SplitLines(obs_data_get_string(data, "whitelist"));
	obs_data_release(data);
	settings_ = Sanitize(raw);
}

void FilterService::SaveSettingsLocked() const
{
	const std::string path = ConfigPath();
	if (path.empty())
		return;
	if (!EnsureConfigDirectory())
		return;
	obs_data_t *data = obs_data_create();
	obs_data_set_string(data, "variant", settings_.variant.c_str());
	obs_data_set_bool(data, "block_ads", settings_.block_ads);
	obs_data_set_bool(data, "variant_enabled", settings_.variant_enabled);
	obs_data_set_bool(data, "easylist", settings_.easylist);
	obs_data_set_bool(data, "easyprivacy", settings_.easyprivacy);
	obs_data_set_bool(data, "badware", settings_.badware);
	obs_data_set_bool(data, "popup_block", settings_.popup_block);
	obs_data_set_bool(data, "cosmetic", settings_.cosmetic);
	obs_data_set_bool(data, "crackle_enabled", settings_.crackle_enabled);
	obs_data_set_string(data, "last_update", settings_.last_update.c_str());
	obs_data_set_bool(data, "last_update_failed", settings_.last_update_failed);
	obs_data_set_bool(data, "check_updates_on_startup", settings_.check_updates_on_startup);
	obs_data_set_int(data, "last_update_check", settings_.last_update_check);
	obs_data_set_string(data, "latest_release_version", settings_.latest_release_version.c_str());
	obs_data_set_string(data, "latest_release_url", settings_.latest_release_url.c_str());
	obs_data_set_string(data, "last_seen_version", settings_.last_seen_version.c_str());
	obs_data_set_string(data, "custom_urls", JoinLines(settings_.custom_urls).c_str());
	obs_data_set_string(data, "disabled_custom_urls", JoinLines(settings_.disabled_custom_urls).c_str());
	std::string store_lines;
	for (const auto &entry : settings_.store_filters) {
		store_lines += entry.enabled ? "1\t" : "0\t";
		store_lines += StoreField(entry.key) + "\t";
		store_lines += StoreField(entry.kind) + "\t";
		store_lines += StoreField(entry.name) + "\t";
		store_lines += StoreField(entry.description) + "\t";
		store_lines += StoreField(entry.installed_url) + "\t";
		for (size_t i = 0; i < entry.urls.size(); ++i) {
			if (i)
				store_lines += "|";
			store_lines += StoreField(entry.urls[i]);
		}
		store_lines += "\n";
	}
	obs_data_set_string(data, "store_filters", store_lines.c_str());
	obs_data_set_string(data, "custom_rules", JoinLines(settings_.custom_rules).c_str());
	obs_data_set_string(data, "whitelist", JoinLines(settings_.whitelist).c_str());
	if (!obs_data_save_json_safe(data, path.c_str(), "tmp", "bak"))
		Log(LOG_WARNING, "필터 설정 파일을 저장하지 못했습니다");
	obs_data_release(data);
}

GlobalFilterSettings FilterService::Sanitize(const GlobalFilterSettings &raw) const
{
	GlobalFilterSettings out = raw;
	if (out.variant != "standard" && out.variant != "unified" && out.variant != "classic")
		out.variant = "unified";
	if (out.last_update_check < 0)
		out.last_update_check = 0;
	out.latest_release_version = StripVersionPrefix(out.latest_release_version);
	if (out.latest_release_version.size() > 64)
		out.latest_release_version.clear();
	out.latest_release_url = TrimCopy(out.latest_release_url);
	if (!IsValidHttpUrl(out.latest_release_url))
		out.latest_release_url.clear();
	out.last_seen_version = TrimCopy(out.last_seen_version);
	if (out.last_seen_version.size() > 64)
		out.last_seen_version.clear();

	std::vector<std::string> urls;
	for (const auto &item : raw.custom_urls) {
		std::string url = TrimCopy(item);
		if (!IsValidHttpUrl(url))
			continue;
		if (std::find(urls.begin(), urls.end(), url) == urls.end())
			urls.push_back(url);
		if (urls.size() >= kMaxCustomUrls)
			break;
	}
	out.custom_urls = std::move(urls);
	std::vector<std::string> disabled;
	for (const auto &item : raw.disabled_custom_urls) {
		const std::string url = TrimCopy(item);
		if (std::find(out.custom_urls.begin(), out.custom_urls.end(), url) != out.custom_urls.end() &&
		    std::find(disabled.begin(), disabled.end(), url) == disabled.end())
			disabled.push_back(url);
	}
	out.disabled_custom_urls = std::move(disabled);

	std::vector<StoreFilter> store;
	std::set<std::string> store_keys;
	for (const auto &raw_entry : raw.store_filters) {
		StoreFilter entry;
		entry.key = TrimCopy(raw_entry.key);
		entry.name = TrimCopy(raw_entry.name);
		entry.description = TrimCopy(raw_entry.description);
		entry.kind = raw_entry.kind == "script" ? "script" : "filter";
		entry.enabled = raw_entry.enabled;
		entry.installed_url = TrimCopy(raw_entry.installed_url);
		for (const auto &raw_url : raw_entry.urls) {
			const std::string url = TrimCopy(raw_url);
			if (!IsValidHttpUrl(url))
				continue;
			if (std::find(entry.urls.begin(), entry.urls.end(), url) == entry.urls.end())
				entry.urls.push_back(url);
			if (entry.urls.size() >= 6)
				break;
		}
		if (entry.key.empty() || entry.name.empty() || entry.urls.empty())
			continue;
		if (entry.installed_url.empty() || !IsValidHttpUrl(entry.installed_url))
			entry.installed_url = entry.urls.front();
		if (!store_keys.insert(entry.key).second)
			continue;
		store.push_back(std::move(entry));
		if (store.size() >= 64)
			break;
	}
	out.store_filters = std::move(store);

	std::vector<std::string> rules;
	for (const auto &item : raw.custom_rules) {
		std::string rule = TrimCopy(item);
		if (rule.empty() || rule.size() > 512)
			continue;
		rules.push_back(rule);
		if (rules.size() >= kMaxCustomRules)
			break;
	}
	out.custom_rules = std::move(rules);

	std::vector<std::string> wl;
	std::set<std::string> seen;
	for (const auto &item : raw.whitelist) {
		// Accept full URLs pasted by the user (https://www.youtube.com/watch?v=...) and
		// store only the normalized domain (youtube.com).
		const std::string entry = NormalizeDomainEntry(item);
		if (entry.empty() || entry.size() > 253)
			continue;
		if (seen.insert(entry).second)
			wl.push_back(entry);
		if (wl.size() >= kMaxWhitelist)
			break;
	}
	out.whitelist = std::move(wl);
	return out;
}

std::vector<std::string> FilterService::EffectiveCustomUrls(const GlobalFilterSettings &settings) const
{
	std::vector<std::string> urls;
	auto add = [&urls](const std::string &url) {
		if (!IsValidHttpUrl(url))
			return;
		if (std::find(urls.begin(), urls.end(), url) == urls.end())
			urls.push_back(url);
	};
	for (const auto &url : settings.custom_urls) {
		if (std::find(settings.disabled_custom_urls.begin(), settings.disabled_custom_urls.end(), url) ==
		    settings.disabled_custom_urls.end())
			add(url);
	}
	for (const auto &entry : settings.store_filters) {
		if (!entry.enabled)
			continue;
		add(entry.installed_url.empty() ? (entry.urls.empty() ? std::string() : entry.urls.front())
					       : entry.installed_url);
	}
	return urls;
}

bool FilterService::PushConfigToEngine(const GlobalFilterSettings &s)
{
	std::string json = "{";
	json += std::string("\"block_ads\":") + (s.block_ads ? "true" : "false");
	json += ",\"variant\":\"" + JsonEscape(s.variant) + "\"";
	json += std::string(",\"variant_enabled\":") + (s.variant_enabled ? "true" : "false");
	json += std::string(",\"easylist\":") + (s.easylist ? "true" : "false");
	json += std::string(",\"easyprivacy\":") + (s.easyprivacy ? "true" : "false");
	json += std::string(",\"badware\":") + (s.badware ? "true" : "false");
	json += ",\"custom_urls\":[";
	const std::vector<std::string> custom_urls = EffectiveCustomUrls(s);
	for (size_t i = 0; i < custom_urls.size(); ++i) {
		if (i)
			json += ",";
		json += "\"" + JsonEscape(custom_urls[i]) + "\"";
	}
	json += "],\"custom_rules\":[";
	for (size_t i = 0; i < s.custom_rules.size(); ++i) {
		if (i)
			json += ",";
		json += "\"" + JsonEscape(s.custom_rules[i]) + "\"";
	}
	json += "],\"whitelist\":[";
	for (size_t i = 0; i < s.whitelist.size(); ++i) {
		if (i)
			json += ",";
		json += "\"" + JsonEscape(s.whitelist[i]) + "\"";
	}
	json += "]";
	json += std::string(",\"popup_block\":") + (s.popup_block ? "true" : "false");
	json += std::string(",\"cosmetic\":") + (s.cosmetic ? "true" : "false");
	json += "}";

	std::lock_guard<std::mutex> lock(engine_m_);
	std::string message;
	bool ok = ffi_.Configure(json, &message);
	if (!ok)
		Log(LOG_ERROR, "필터 엔진 설정 적용 실패: %s", message.c_str());
	return ok;
}

bool FilterService::LoadCacheIntoEngine(const std::string &key)
{
	const std::wstring path = CachePath(key);
	if (path.empty())
		return false;
	std::string text;
	if (!ReadTextFile(path, text, kMaxListBytes) || text.empty())
		return false;
	std::lock_guard<std::mutex> lock(engine_m_);
	std::string message;
	if (!ffi_.SetListText(key, text, &message)) {
		Log(LOG_WARNING, "캐시 목록 '%s'을(를) 엔진에 적재하지 못했습니다: %s", key.c_str(), message.c_str());
		return false;
	}
	return true;
}

void FilterService::WriteCache(const std::string &key, const std::string &text) const
{
	std::wstring dir = LocalAppDataMuteAd(L"filter-cache");
	const std::wstring path = CachePath(key);
	if (dir.empty() || path.empty()) {
		Log(LOG_WARNING, "필터 캐시 경로를 확인할 수 없어 캐시를 쓰지 못했습니다: %s", key.c_str());
		return;
	}
	if (!EnsureDirectory(dir)) {
		Log(LOG_WARNING, "필터 캐시 디렉터리를 만들지 못했습니다");
		return;
	}
	if (!WriteTextFile(path, text))
		Log(LOG_WARNING, "필터 캐시 파일을 쓰지 못했습니다: %s", key.c_str());
}

std::wstring FilterService::EngineCachePath(const std::string &key) const
{
	std::wstring dir = LocalAppDataMuteAd(L"filter-cache");
	if (dir.empty() || key.empty())
		return {};
	return dir + L"\\engine-" + Utf8ToWide(key) + L".bin";
}

void FilterService::RemoveOtherEngineCaches(const std::wstring &keep_path) const
{
	std::wstring dir = LocalAppDataMuteAd(L"filter-cache");
	if (dir.empty() || keep_path.empty())
		return;
	WIN32_FIND_DATAW data{};
	HANDLE find = FindFirstFileW((dir + L"\\engine-*.bin").c_str(), &data);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do {
		const std::wstring full = dir + L"\\" + data.cFileName;
		if (full != keep_path)
			DeleteFileW(full.c_str());
	} while (FindNextFileW(find, &data));
	FindClose(find);
}

bool FilterService::TryRestoreEngineCache(const std::string &key)
{
	if (key.empty())
		return false;
	const std::wstring path = EngineCachePath(key);
	if (path.empty())
		return false;
	std::string bytes;
	if (!ReadTextFile(path, bytes, kMaxEngineCacheBytes) || bytes.empty())
		return false;
	const auto start = std::chrono::steady_clock::now();
	std::lock_guard<std::mutex> lock(engine_m_);
	const bool ok = ffi_.RestoreSnapshot(bytes, key);
	const auto elapsed_ms =
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	if (ok) {
		Log(LOG_INFO, "MuteAd: 필터 엔진 바이너리 캐시 복원 완료 (%lld ms, %zu bytes)",
		    static_cast<long long>(elapsed_ms), bytes.size());
		return true;
	}
	Log(LOG_WARNING, "MuteAd: 필터 엔진 바이너리 캐시가 손상되었거나 오래되어 .txt 재파싱으로 전환합니다");
	DeleteFileW(path.c_str());
	return false;
}

void FilterService::SaveEngineCache(const std::string &key) const
{
	if (key.empty())
		return;
	std::wstring dir = LocalAppDataMuteAd(L"filter-cache");
	const std::wstring path = EngineCachePath(key);
	if (dir.empty() || path.empty()) {
		Log(LOG_WARNING, "필터 캐시 경로를 확인할 수 없어 엔진 캐시를 저장하지 못했습니다");
		return;
	}
	if (!EnsureDirectory(dir)) {
		Log(LOG_WARNING, "필터 캐시 디렉터리를 만들지 못했습니다");
		return;
	}
	std::string bytes;
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		if (!ffi_.ExportSnapshot(bytes)) {
			Log(LOG_WARNING, "필터 엔진 스냅샷 직렬화 실패");
			return;
		}
	}
	const auto start = std::chrono::steady_clock::now();
	if (!WriteTextFile(path, bytes)) {
		Log(LOG_WARNING, "필터 엔진 바이너리 캐시를 쓰지 못했습니다");
		return;
	}
	RemoveOtherEngineCaches(path);
	const auto elapsed_ms =
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Log(LOG_INFO, "MuteAd: 필터 엔진 바이너리 캐시 저장 완료 (%lld ms, %zu bytes)",
	    static_cast<long long>(elapsed_ms), bytes.size());
}

std::string FilterService::StatsFilePath() const
{
	const std::string dir = ConfigDir();
	if (dir.empty())
		return {};
	return dir + "\\filter-stats.json";
}

std::string FilterService::UserscriptCachePath() const
{
	const std::string dir = ConfigDir();
	if (dir.empty())
		return {};
	return dir + "\\crackle.user.js";
}

void FilterService::LoadUserscriptCache()
{
	const std::string path = UserscriptCachePath();
	if (path.empty())
		return;
	std::string text;
	if (!ReadTextFile(Utf8ToWide(path), text, kMaxUserscriptBytes) || text.empty())
		return;
	const std::string info = UserscriptInfoJson(text);
	std::string parse_error;
	std::string name;
	std::string version;
	ExtractJsonStringField(info, "parse_error", parse_error);
	ExtractJsonStringField(info, "name", name);
	ExtractJsonStringField(info, "version", version);
	if (!parse_error.empty()) {
		Log(LOG_WARNING, "MuteAd: crackle 사용자 스크립트 캐시 헤더가 올바르지 않습니다: %s", parse_error.c_str());
		return;
	}
	{
		std::lock_guard<std::mutex> lock(userscript_m_);
		userscript_script_ = text;
		userscript_name_ = name;
		userscript_version_ = version;
	}
	Log(LOG_INFO, "MuteAd: crackle 사용자 스크립트 캐시 로드 (%s v%s, %zu bytes)", name.c_str(),
	    version.c_str(), text.size());
}

void FilterService::RefreshUserscript(bool force)
{
	const GlobalFilterSettings settings = Settings();
	if (!settings.crackle_enabled)
		return;
	const std::string path = UserscriptCachePath();
	if (path.empty())
		return;
	const std::wstring wide_path = Utf8ToWide(path);
	const int64_t age = CacheAgeSeconds(wide_path);
	if (!force && age >= 0 && age < kStaleAfterSeconds)
		return;
	std::string text;
	std::wstring error;
	bool retryable = false;
	if (!HttpDownload(Utf8ToWide(kCrackleUserscriptUrl), text, error, retryable) || text.empty()) {
		if (!userscript_failure_logged_) {
			userscript_failure_logged_ = true;
			Log(LOG_WARNING,
			    "MuteAd: crackle 사용자 스크립트 다운로드 실패 — 기존 필터 엔진은 그대로 동작합니다 (%s)",
			    WideToUtf8(error).c_str());
		}
		return;
	}
	if (text.size() > kMaxUserscriptBytes) {
		Log(LOG_WARNING, "MuteAd: crackle 사용자 스크립트가 최대 크기를 초과했습니다");
		return;
	}
	const std::string info = UserscriptInfoJson(text);
	std::string parse_error;
	std::string name;
	std::string version;
	ExtractJsonStringField(info, "parse_error", parse_error);
	ExtractJsonStringField(info, "name", name);
	ExtractJsonStringField(info, "version", version);
	if (!parse_error.empty()) {
		if (!userscript_failure_logged_) {
			userscript_failure_logged_ = true;
			Log(LOG_WARNING, "MuteAd: crackle 사용자 스크립트 헤더 검증 실패: %s", parse_error.c_str());
		}
		return;
	}
	if (!EnsureConfigDirectory())
		return;
	if (!WriteTextFile(wide_path, text)) {
		Log(LOG_WARNING, "MuteAd: crackle 사용자 스크립트 캐시 파일을 저장하지 못했습니다");
		return;
	}
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(userscript_m_);
		changed = userscript_script_ != text;
		userscript_script_ = text;
		userscript_name_ = name;
		userscript_version_ = version;
	}
	userscript_failure_logged_ = false;
	Log(LOG_INFO, "MuteAd: crackle 사용자 스크립트 캐시 저장 (%s v%s, %zu bytes)", name.c_str(),
	    version.c_str(), text.size());
	if (changed) {
		std::function<void()> callback;
		{
			std::lock_guard<std::mutex> lock(userscript_cb_m_);
			callback = userscript_updated_cb_;
		}
		if (callback)
			callback();
	}
}

std::string FilterService::UserscriptScriptForUrl(const std::string &url) const
{
	std::string script;
	{
		std::lock_guard<std::mutex> lock(userscript_m_);
		script = userscript_script_;
	}
	if (script.empty() || url.empty())
		return {};
	return UserscriptMatches(script, url) ? script : std::string();
}

std::string FilterService::PageScriptForUrl(const std::string &url) const
{
	std::string script = ffi_.InjectedScript(url);
	bool enabled = false;
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		enabled = settings_.crackle_enabled;
	}
	if (!enabled)
		return script;
	const std::string userscript = UserscriptScriptForUrl(url);
	if (userscript.empty())
		return script;
	if (!script.empty())
		script += "\n";
	script += "try { window.__muteadUserscriptLoaded = (window.__muteadUserscriptLoaded || 0) + 1; } catch (e) {}\n";
	script += userscript;
	return script;
}

void FilterService::SetUserscriptUpdatedCallback(std::function<void()> callback)
{
	std::lock_guard<std::mutex> lock(userscript_cb_m_);
	userscript_updated_cb_ = std::move(callback);
}

std::string FilterService::CatalogCachePath() const
{
	const std::string dir = ConfigDir();
	if (dir.empty())
		return {};
	return dir + "\\catalog-cache.json";
}

std::string FilterService::CatalogCacheJson() const
{
	const std::string path = CatalogCachePath();
	if (path.empty())
		return {};
	std::string text;
	if (!ReadTextFile(Utf8ToWide(path), text, kMaxCatalogCacheBytes))
		return {};
	return text;
}

uint64_t FilterService::CatalogSerial() const
{
	return catalog_serial_.load(std::memory_order_acquire);
}

void FilterService::RequestCatalogRefresh()
{
	{
		std::lock_guard<std::mutex> lock(wake_m_);
		wake_catalog_ = true;
	}
	wake_cv_.notify_all();
}

void FilterService::RefreshCatalog(bool force)
{
	const std::string path = CatalogCachePath();
	if (path.empty())
		return;
	const std::wstring wide_path = Utf8ToWide(path);
	const int64_t age = CacheAgeSeconds(wide_path);
	if (!force && age >= 0 && age < kCatalogStaleSeconds)
		return;
	auto fetch = [](std::initializer_list<const char *> urls, std::string &out) {
		for (const char *url : urls) {
			std::string text;
			std::wstring error;
			bool retryable = false;
			if (HttpDownload(Utf8ToWide(url), text, error, retryable) && !text.empty()) {
				out = std::move(text);
				return true;
			}
		}
		return false;
	};
	std::string uasset;
	std::string adguard;
	const bool got_uasset = fetch({kUBlockIndexUrl, kUBlockIndexFallbackUrl}, uasset);
	const bool got_adguard = fetch({kAdGuardIndexUrl}, adguard);
	if (!got_uasset || !got_adguard) {
		Log(LOG_WARNING, "MuteAd: 필터 스토어 인덱스를 불러오지 못했습니다 — 내장 프리셋과 기존 캐시를 사용합니다");
		catalog_serial_.fetch_add(1, std::memory_order_acq_rel);
		return;
	}
	if (!EnsureConfigDirectory())
		return;
	const auto now = std::chrono::duration_cast<std::chrono::seconds>(
				 std::chrono::system_clock::now().time_since_epoch())
				 .count();
	std::string merged = "{\"fetched_at\":" + std::to_string(now);
	merged += ",\"uasset\":\"" + JsonEscape(uasset) + "\"";
	merged += ",\"adguard\":\"" + JsonEscape(adguard) + "\"}";
	if (WriteTextFile(wide_path, merged))
		catalog_serial_.fetch_add(1, std::memory_order_acq_rel);
}

void FilterService::RequestInstallStoreFilter(const StoreFilter &entry)
{
	{
		std::lock_guard<std::mutex> lock(store_m_);
		pending_store_ = entry;
		pending_store_.enabled = true;
		pending_store_.installed_url.clear();
		store_install_pending_ = true;
		store_install_busy_ = true;
		store_install_key_ = entry.key;
		store_install_message_.clear();
		++store_install_serial_;
	}
	{
		std::lock_guard<std::mutex> lock(wake_m_);
		wake_install_ = true;
	}
	wake_cv_.notify_all();
}

std::string FilterService::StoreInstallStatusJson() const
{
	std::lock_guard<std::mutex> lock(store_m_);
	std::string json = "{";
	json += std::string("\"busy\":") + (store_install_busy_ ? "true" : "false");
	json += std::string(",\"ok\":") + (store_install_ok_ ? "true" : "false");
	json += ",\"key\":\"" + JsonEscape(store_install_key_) + "\"";
	json += ",\"message\":\"" + JsonEscape(store_install_message_) + "\"";
	json += ",\"serial\":" + std::to_string(store_install_serial_) + "}";
	return json;
}

void FilterService::ForgetList(const std::string &url)
{
	if (url.empty())
		return;
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		ffi_.ClearListText(url);
	}
	const std::wstring path = CachePath(url);
	if (!path.empty())
		DeleteFileW(path.c_str());
	ClearRetry(url);
}

void FilterService::ProcessStoreInstall()
{
	StoreFilter entry;
	{
		std::lock_guard<std::mutex> lock(store_m_);
		if (!store_install_pending_)
			return;
		store_install_pending_ = false;
		entry = pending_store_;
	}
	auto finish = [this](bool ok, const std::string &key, const std::string &message) {
		{
			std::lock_guard<std::mutex> lock(store_m_);
			store_install_busy_ = false;
			store_install_ok_ = ok;
			store_install_key_ = key;
			store_install_message_ = message;
			++store_install_serial_;
		}
		if (ok) {
			std::function<void()> callback;
			{
				std::lock_guard<std::mutex> lock(userscript_cb_m_);
				callback = userscript_updated_cb_;
			}
			if (callback)
				callback();
		}
	};
	if (entry.key.empty() || entry.urls.empty()) {
		finish(false, entry.key, "invalid");
		return;
	}
	std::string chosen;
	std::string text;
	std::wstring last_error;
	for (const auto &url : entry.urls) {
		if (!IsValidHttpUrl(url))
			continue;
		std::string downloaded;
		std::wstring error;
		bool retryable = false;
		if (HttpDownload(Utf8ToWide(url), downloaded, error, retryable) && !downloaded.empty() &&
		    downloaded.size() <= kMaxListBytes) {
			chosen = url;
			text = std::move(downloaded);
			break;
		}
		last_error = error;
	}
	if (chosen.empty() || text.empty()) {
		Log(LOG_WARNING, "MuteAd: 필터 스토어 항목 '%s' 다운로드 실패 — 기존 캐시를 유지합니다 (%s)",
		    entry.name.c_str(), WideToUtf8(last_error).c_str());
		finish(false, entry.key, "unavailable");
		return;
	}
	if (!EnsureConfigDirectory()) {
		finish(false, entry.key, "unavailable");
		return;
	}
	WriteCache(chosen, text);
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		std::string message;
		if (!ffi_.SetListText(chosen, text, &message)) {
			Log(LOG_WARNING, "MuteAd: 필터 스토어 항목 '%s' 엔진 적재 실패: %s", entry.name.c_str(),
			    message.c_str());
			finish(false, entry.key, "unavailable");
			return;
		}
	}
	GlobalFilterSettings updated = Settings();
	bool found = false;
	for (auto &existing : updated.store_filters) {
		if (existing.key == entry.key) {
			const std::string keep_installed = existing.installed_url;
			existing = entry;
			existing.installed_url = chosen;
			existing.enabled = true;
			if (existing.name.empty())
				existing.name = entry.name;
			(void)keep_installed;
			found = true;
			break;
		}
	}
	if (!found) {
		entry.installed_url = chosen;
		entry.enabled = true;
		updated.store_filters.push_back(entry);
	}
	std::string cache_key;
	bool configured = false;
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		updated.last_update = settings_.last_update;
		updated.last_update_failed = settings_.last_update_failed;
		updated.last_update_check = settings_.last_update_check;
		updated.latest_release_version = settings_.latest_release_version;
		updated.latest_release_url = settings_.latest_release_url;
		updated.last_seen_version = settings_.last_seen_version;
		settings_ = Sanitize(updated);
		SaveSettingsLocked();
		updated = settings_;
	}
	configured = PushConfigToEngine(updated);
	if (configured) {
		std::lock_guard<std::mutex> lock(engine_m_);
		cache_key = ffi_.CacheKey();
	}
	if (configured && !cache_key.empty())
		SaveEngineCache(cache_key);
	Log(LOG_INFO, "MuteAd: 필터 스토어 항목 설치 완료 (%s, %zu bytes)", entry.name.c_str(), text.size());
	finish(true, entry.key, "installed");
}

CachedUpdateInfo FilterService::GetCachedUpdateInfo() const
{
	CachedUpdateInfo info;
	std::lock_guard<std::mutex> lock(settings_m_);
	const std::string version = StripVersionPrefix(settings_.latest_release_version);
	if (!version.empty() && IsNewerVersion(version, MUTEAD_VERSION)) {
		info.has_update = true;
		info.version = version;
		info.url = IsValidHttpUrl(settings_.latest_release_url) ? settings_.latest_release_url
								      : std::string(kReleasesLatestUrl);
	}
	return info;
}

bool FilterService::IsUpdateCheckRunning() const
{
	return update_check_running_.load(std::memory_order_acquire);
}

void FilterService::SetUpdateAvailableCallback(std::function<void(bool)> callback)
{
	std::lock_guard<std::mutex> lock(update_cb_m_);
	update_available_cb_ = std::move(callback);
}

void FilterService::SetCheckForUpdatesOnStartup(bool enabled)
{
	std::lock_guard<std::mutex> lock(settings_m_);
	if (settings_.check_updates_on_startup == enabled)
		return;
	settings_.check_updates_on_startup = enabled;
	SaveSettingsLocked();
}

void FilterService::ScheduleStartupUpdateCheck()
{
	{
		std::lock_guard<std::mutex> lock(wake_m_);
		startup_update_due_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		startup_update_scheduled_ = true;
		wake_schedule_ = true;
	}
	wake_cv_.notify_all();
}

void FilterService::LogFriendlyUpdateOnce(const CachedUpdateInfo &info)
{
	if (!info.has_update || info.version.empty() || info.url.empty())
		return;
	{
		std::lock_guard<std::mutex> lock(update_log_m_);
		if (update_log_emitted_)
			return;
		update_log_emitted_ = true;
	}
	const char *raw_pattern = obs_module_text("MuteAd.Update.LogNotice");
	std::string text = raw_pattern ? raw_pattern : "";
	ReplaceAll(text, "%1", info.version);
	ReplaceAll(text, "%2", MUTEAD_VERSION);
	ReplaceAll(text, "%3", info.url);
	blog(LOG_INFO, "%s", text.c_str());
}

void FilterService::NotifyUpdateAvailable(bool available)
{
	std::function<void(bool)> callback;
	{
		std::lock_guard<std::mutex> lock(update_cb_m_);
		callback = update_available_cb_;
	}
	if (callback)
		callback(available);
}

void FilterService::HandleStartupUpdateState()
{
	bool log_post_update = false;
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		bool changed = false;
		if (settings_.last_seen_version.empty()) {
			settings_.last_seen_version = MUTEAD_VERSION;
			changed = true;
		} else if (settings_.last_seen_version != MUTEAD_VERSION) {
			log_post_update = true;
			settings_.last_seen_version = MUTEAD_VERSION;
			changed = true;
		}
		if (changed)
			SaveSettingsLocked();
	}
	if (log_post_update) {
		const char *raw_pattern = obs_module_text("MuteAd.Update.PostUpdateLog");
		std::string text = raw_pattern ? raw_pattern : "";
		ReplaceAll(text, "%1", MUTEAD_VERSION);
		ReplaceAll(text, "%2", kReleasesLatestUrl);
		blog(LOG_INFO, "%s", text.c_str());
	}
	LogFriendlyUpdateOnce(GetCachedUpdateInfo());
}

void FilterService::ProcessUpdateCheck(bool from_startup)
{
	if (from_startup) {
		bool enabled = true;
		{
			std::lock_guard<std::mutex> lock(settings_m_);
			enabled = settings_.check_updates_on_startup;
		}
		if (!enabled) {
			const CachedUpdateInfo info = GetCachedUpdateInfo();
			LogFriendlyUpdateOnce(info);
			NotifyUpdateAvailable(info.has_update);
			return;
		}
	}
	bool due = false;
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		const int64_t now = NowUnixSeconds();
		const int64_t last = settings_.last_update_check;
		due = last <= 0 || now < last || (now - last) >= kUpdateCheckIntervalSeconds;
	}
	if (!due) {
		const CachedUpdateInfo info = GetCachedUpdateInfo();
		LogFriendlyUpdateOnce(info);
		NotifyUpdateAvailable(info.has_update);
		return;
	}

	update_check_running_.store(true, std::memory_order_release);
	std::string body;
	const std::string user_agent = std::string("MuteAd/") + MUTEAD_VERSION;
	const bool ok = HttpGetSmall(kLatestReleaseApiUrl, user_agent, 3000, 512 * 1024, body);
	std::string new_version;
	std::string new_url;
	if (ok && !body.empty()) {
		std::string tag_name;
		std::string html_url;
		if (ExtractJsonStringField(body, "tag_name", tag_name) &&
		    ExtractJsonStringField(body, "html_url", html_url)) {
			tag_name = StripVersionPrefix(tag_name);
			html_url = TrimCopy(html_url);
			int maj = 0, min = 0, pat = 0;
			if (ParseSemver(tag_name, maj, min, pat) && IsValidHttpUrl(html_url)) {
				new_version = tag_name;
				new_url = html_url;
			}
		}
	}
	const int64_t now = NowUnixSeconds();
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		settings_.last_update_check = now;
		if (!new_version.empty())
			settings_.latest_release_version = new_version;
		if (!new_url.empty())
			settings_.latest_release_url = new_url;
		settings_ = Sanitize(settings_);
		SaveSettingsLocked();
	}
	update_check_running_.store(false, std::memory_order_release);

	const CachedUpdateInfo info = GetCachedUpdateInfo();
	if (info.has_update) {
		LogFriendlyUpdateOnce(info);
	} else if (!ok) {
		blog(LOG_DEBUG, "[MuteAd] Update check skipped or failed (offline/rate-limited).");
	} else {
		blog(LOG_DEBUG, "[MuteAd] Update check: up to date (v%s).", MUTEAD_VERSION);
	}
	NotifyUpdateAvailable(info.has_update);
}

void FilterService::Start()
{
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		if (started_)
			return;
		started_ = true;
		LoadSettingsLocked();
	}
	{
		std::lock_guard<std::mutex> lock(update_log_m_);
		update_log_emitted_ = false;
	}
	HandleStartupUpdateState();
	LoadUserscriptCache();
	// Restore the lightweight statistics JSON (ignore missing/corrupt files).
	{
		const std::string stats_path = StatsFilePath();
		std::string stats_json;
		const std::string today = NowDateString();
		if (!stats_path.empty())
			ReadTextFile(Utf8ToWide(stats_path), stats_json, 64 * 1024);
		ffi_.RestoreBlockStats(stats_json, today);
	}
	builtins_ = LoadBuiltinLists();
	if (builtins_.empty()) {
		Log(LOG_ERROR, "내장 필터 목록 카탈로그를 불러오지 못했습니다");
	}

	{
		const std::string status = ResourcesStatusJson();
		std::string parse_error;
		ExtractJsonStringField(status, "parse_error", parse_error);
		int count = 0;
		int has_xhr = 0;
		int has_fetch = 0;
		int has_set_constant = 0;
		int has_noop = 0;
		ExtractJsonIntField(status, "count", count);
		ExtractJsonIntField(status, "has_trusted_replace_xhr_response", has_xhr);
		ExtractJsonIntField(status, "has_trusted_replace_fetch_response", has_fetch);
		ExtractJsonIntField(status, "has_trusted_set_constant", has_set_constant);
		ExtractJsonIntField(status, "has_noop_js", has_noop);
		if (!parse_error.empty())
			Log(LOG_WARNING, "MuteAd: 내장 scriptlet 리소스 JSON 파싱 오류: %s", parse_error.c_str());
		Log(LOG_INFO,
		    "MuteAd: 내장 scriptlet 리소스 %d개 로드 (trusted-replace-xhr-response=%d, trusted-replace-fetch-response=%d, trusted-set-constant=%d, noop.js=%d)",
		    count, has_xhr, has_fetch, has_set_constant, has_noop);
	}
	Log(LOG_INFO, "MuteAd 필터 엔진 ABI v%u, Rust 코어 초기화", AbiVersion());

	// Load every cached built-in list regardless of the current selection so switching
	// variants never needs a network round-trip when a cache exists.
	for (const auto &list : builtins_)
		LoadCacheIntoEngine(list.key);
	GlobalFilterSettings snapshot;
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		snapshot = settings_;
	}
	for (const auto &url : snapshot.custom_urls)
		LoadCacheIntoEngine(url);
	for (const auto &entry : snapshot.store_filters) {
		if (!entry.installed_url.empty())
			LoadCacheIntoEngine(entry.installed_url);
	}

	PushConfigToEngine(snapshot);
	std::string cache_key;
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		cache_key = ffi_.CacheKey();
	}
	if (!TryRestoreEngineCache(cache_key)) {
		const auto parse_start = std::chrono::steady_clock::now();
		bool rebuilt = false;
		{
			std::lock_guard<std::mutex> lock(engine_m_);
			std::string message;
			rebuilt = ffi_.Rebuild(&message);
			if (!rebuilt)
				Log(LOG_ERROR, "필터 엔진 스냅샷 빌드 실패: %s", message.c_str());
			else
				cache_key = ffi_.CacheKey();
		}
		const auto parse_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
					      std::chrono::steady_clock::now() - parse_start)
					      .count();
		if (rebuilt) {
			Log(LOG_INFO, "MuteAd: 필터 목록 파싱(.txt)으로 엔진 빌드 완료 (%lld ms)",
			    static_cast<long long>(parse_ms));
			SaveEngineCache(cache_key);
		}
	}

	worker_ = std::thread([this] { WorkerLoop(); });
}

void FilterService::Shutdown()
{
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		if (!started_)
			return;
		started_ = false;
	}
	{
		std::lock_guard<std::mutex> lock(wake_m_);
		stop_flag_ = true;
	}
	wake_cv_.notify_all();
	if (worker_.joinable())
		worker_.join();
	SaveBlockStats();
}

GlobalFilterSettings FilterService::Settings() const
{
	std::lock_guard<std::mutex> lock(settings_m_);
	return settings_;
}

std::string FilterService::LastUpdateText() const
{
	std::lock_guard<std::mutex> lock(settings_m_);
	if (settings_.last_update.empty())
		return obs_module_text("Filter.LastUpdateNever");
	return settings_.last_update;
}

std::string FilterService::LastUpdateSummary() const
{
	std::lock_guard<std::mutex> lock(settings_m_);
	if (settings_.last_update_failed)
		return obs_module_text("Filter.UpdateFailed");
	if (settings_.last_update.empty())
		return obs_module_text("Filter.LastUpdateNever");
	return std::string(obs_module_text("Filter.LastUpdatePrefix")) + " " + settings_.last_update;
}

void FilterService::RecordBlockedRequest(const std::string &url)
{
	if (url.empty())
		return;
	std::lock_guard<std::mutex> lock(engine_m_);
	ffi_.RecordBlocked(url, NowDateString());
}

std::string FilterService::BlockStatsJson() const
{
	std::lock_guard<std::mutex> lock(engine_m_);
	return ffi_.BlockStatsJson();
}

void FilterService::ClearBlockStats()
{
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		ffi_.ClearBlockStats(NowDateString());
	}
	SaveBlockStats();
}

void FilterService::SaveBlockStats() const
{
	const std::string path = StatsFilePath();
	if (path.empty())
		return;
	if (!EnsureConfigDirectory())
		return;
	std::string json;
	{
		std::lock_guard<std::mutex> lock(engine_m_);
		json = ffi_.BlockStatsJson();
	}
	if (!WriteTextFile(Utf8ToWide(path), json))
		Log(LOG_WARNING, "MuteAd: 차단 통계 파일을 저장하지 못했습니다: %s", path.c_str());
}

void FilterService::ApplySettings(const GlobalFilterSettings &raw)
{
	GlobalFilterSettings sanitized = Sanitize(raw);
	{
		std::lock_guard<std::mutex> lock(settings_m_);
		sanitized.last_update = settings_.last_update;
		sanitized.last_update_failed = settings_.last_update_failed;
		sanitized.last_update_check = settings_.last_update_check;
		sanitized.latest_release_version = settings_.latest_release_version;
		sanitized.latest_release_url = settings_.latest_release_url;
		sanitized.last_seen_version = settings_.last_seen_version;
		settings_ = sanitized;
		SaveSettingsLocked();
	}
	if (PushConfigToEngine(sanitized)) {
		// Configure() already rebuilt the engine snapshot; hand the binary cache export/write
		// to the filter worker thread so the OBS UI thread does not perform file I/O.
		bool worker_running = false;
		{
			std::lock_guard<std::mutex> lock(settings_m_);
			worker_running = started_;
		}
		if (worker_running) {
			cache_save_pending_.store(true, std::memory_order_release);
		} else {
			std::string cache_key;
			{
				std::lock_guard<std::mutex> lock(engine_m_);
				cache_key = ffi_.CacheKey();
			}
			SaveEngineCache(cache_key);
		}
	}
	NotifyWorker(false);
}

void FilterService::UpdateNow()
{
	NotifyWorker(true);
}

void FilterService::NotifyWorker(bool force)
{
	{
		std::lock_guard<std::mutex> lock(wake_m_);
		wake_flag_ = true;
		wake_force_ = wake_force_ || force;
	}
	wake_cv_.notify_all();
}

void FilterService::ClearRetry(const std::string &key)
{
	std::lock_guard<std::mutex> lock(retry_m_);
	retry_.erase(key);
}

uint32_t FilterService::ScheduleRetry(const std::string &key)
{
	std::lock_guard<std::mutex> lock(retry_m_);
	RetryEntry &entry = retry_[key];
	entry.attempt += 1;
	// 15s -> 30s -> 60s -> 120s, capped at 120s.
	static constexpr int kDelaysSeconds[] = {15, 30, 60, 120};
	constexpr int kDelayCount = static_cast<int>(sizeof(kDelaysSeconds) / sizeof(kDelaysSeconds[0]));
	const int index = std::min<int>(entry.attempt - 1, kDelayCount - 1);
	const uint32_t delay = static_cast<uint32_t>(kDelaysSeconds[index]);
	entry.next_attempt = std::chrono::steady_clock::now() + std::chrono::seconds(delay);
	return delay;
}

std::chrono::steady_clock::time_point FilterService::NextRetryDeadline() const
{
	const auto now = std::chrono::steady_clock::now();
	auto next = now + kRefreshInterval;
	std::lock_guard<std::mutex> lock(retry_m_);
	for (const auto &entry : retry_) {
		if (entry.second.next_attempt < next)
			next = entry.second.next_attempt;
	}
	if (next < now)
		next = now;
	return next;
}

void FilterService::WorkerLoop()
{
	// Initial background refresh shortly after start (does not block OBS startup).
	bool initial = true;
	for (;;) {
		bool force = false;
		bool do_refresh = false;
		bool do_catalog = false;
		bool do_install = false;
		bool do_update = false;
		{
			std::unique_lock<std::mutex> lock(wake_m_);
			auto ready = [this] {
				return stop_flag_ || wake_flag_ || wake_catalog_ || wake_install_ ||
				       wake_schedule_;
			};
			if (initial) {
				wake_cv_.wait_for(lock, std::chrono::seconds(2), ready);
				initial = false;
				if (stop_flag_)
					return;
				do_refresh = true;
				force = wake_force_;
				wake_force_ = false;
				wake_flag_ = false;
			} else {
				auto deadline = NextRetryDeadline();
				if (startup_update_scheduled_ && startup_update_due_ < deadline)
					deadline = startup_update_due_;
				wake_cv_.wait_until(lock, deadline, ready);
				if (stop_flag_)
					break;
				do_refresh = wake_flag_;
				force = wake_force_;
				wake_force_ = false;
				wake_flag_ = false;
			}
			do_catalog = wake_catalog_;
			do_install = wake_install_;
			wake_catalog_ = false;
			wake_install_ = false;
			wake_schedule_ = false;
			if (startup_update_scheduled_ && startup_update_due_ <= std::chrono::steady_clock::now()) {
				startup_update_scheduled_ = false;
				do_update = true;
			}
		}
		if (do_install)
			ProcessStoreInstall();
		if (do_catalog)
			RefreshCatalog(false);
		if (do_update)
			ProcessUpdateCheck(true);
		if (do_refresh)
			RefreshNow(force);
	}
}

void FilterService::RefreshNow(bool force)
{
	RefreshUserscript(force);
	// Persist a binary cache requested by ApplySettings() on this worker thread.
	if (cache_save_pending_.exchange(false, std::memory_order_acq_rel)) {
		std::string pending_key;
		{
			std::lock_guard<std::mutex> lock(engine_m_);
			pending_key = ffi_.CacheKey();
		}
		SaveEngineCache(pending_key);
	}
	const GlobalFilterSettings settings = Settings();
	if (builtins_.empty()) {
		builtins_ = LoadBuiltinLists();
	}

	struct Target {
		std::string key;
		std::string url;
	};
	std::vector<Target> targets;
	for (const auto &list : builtins_) {
		if (IsBuiltinSelected(list, settings))
			targets.push_back({list.key, list.url});
	}
	for (const auto &url : EffectiveCustomUrls(settings))
		targets.push_back({url, url});

	// Drop retry state for lists that are no longer selected so they cannot keep the
	// worker waking up for nothing.
	{
		std::set<std::string> active_keys;
		for (const auto &target : targets)
			active_keys.insert(target.key);
		std::lock_guard<std::mutex> lock(retry_m_);
		for (auto it = retry_.begin(); it != retry_.end();) {
			if (active_keys.find(it->first) == active_keys.end())
				it = retry_.erase(it);
			else
				++it;
		}
	}

	int refreshed = 0;
	int skipped = 0;
	int failed = 0;
	for (const auto &target : targets) {
		{
			std::lock_guard<std::mutex> lock(wake_m_);
			if (stop_flag_)
				break;
		}
		const auto now = std::chrono::steady_clock::now();
		bool retry_pending = false;
		bool retry_due = false;
		{
			std::lock_guard<std::mutex> lock(retry_m_);
			auto it = retry_.find(target.key);
			if (it != retry_.end()) {
				retry_pending = true;
				retry_due = it->second.next_attempt <= now;
			}
		}
		const int64_t age = CacheAgeSeconds(CachePath(target.key));
		if (!force) {
			if (retry_pending && !retry_due) {
				++skipped;
				continue;
			}
			// A target waiting on a retry must be attempted even if an older cache exists.
			if (!retry_pending && age >= 0 && age < kStaleAfterSeconds) {
				++skipped;
				continue;
			}
		}

		std::string text;
		std::wstring error;
		bool retryable = false;
		Log(LOG_INFO, "필터 목록 다운로드 중: %s", target.url.c_str());
		if (!HttpDownload(Utf8ToWide(target.url), text, error, retryable)) {
			++failed;
			if (retryable) {
				const UINT delay = ScheduleRetry(target.key);
				Log(LOG_WARNING, "필터 목록 다운로드 실패 (%s): %s — %u초 후 재시도",
				    target.url.c_str(), WideToUtf8(error).c_str(), delay);
			} else {
				ClearRetry(target.key);
				Log(LOG_WARNING, "필터 목록 다운로드 실패 (%s): %s", target.url.c_str(),
				    WideToUtf8(error).c_str());
			}
			continue;
		}
		{
			std::lock_guard<std::mutex> lock(engine_m_);
			std::string message;
			if (!ffi_.SetListText(target.key, text, &message)) {
				++failed;
				ClearRetry(target.key);
				Log(LOG_WARNING, "필터 목록 '%s' 엔진 적재 실패: %s", target.url.c_str(),
				    message.c_str());
				continue;
			}
		}
		WriteCache(target.key, text);
		ClearRetry(target.key);
		++refreshed;
	}

	if (failed > 0) {
		std::lock_guard<std::mutex> lock(settings_m_);
		if (!settings_.last_update_failed) {
			settings_.last_update_failed = true;
			SaveSettingsLocked();
		}
	}
	if (refreshed > 0) {
		bool rebuilt = false;
		std::string cache_key;
		{
			const auto parse_start = std::chrono::steady_clock::now();
			std::lock_guard<std::mutex> lock(engine_m_);
			std::string message;
			rebuilt = ffi_.Rebuild(&message);
			if (!rebuilt) {
				Log(LOG_ERROR, "필터 엔진 재빌드 실패: %s", message.c_str());
			} else {
				cache_key = ffi_.CacheKey();
				const auto parse_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
							      std::chrono::steady_clock::now() - parse_start)
							      .count();
				Log(LOG_INFO, "MuteAd: 갱신된 필터 목록 파싱(.txt) 완료 (%lld ms)",
				    static_cast<long long>(parse_ms));
			}
		}
		if (rebuilt)
			SaveEngineCache(cache_key);
		const std::string stamp = NowTimestamp();
		{
			std::lock_guard<std::mutex> lock2(settings_m_);
			settings_.last_update = stamp;
			settings_.last_update_failed = failed > 0;
			SaveSettingsLocked();
		}
	}
	Log(LOG_INFO, "필터 목록 갱신 완료: 성공 %d, 실패 %d (엔진 세대 %llu)", refreshed, failed,
	    static_cast<unsigned long long>(ffi_.Generation()));
}

} // namespace mutead
