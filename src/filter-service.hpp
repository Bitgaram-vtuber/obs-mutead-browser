// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Process-wide filter configuration, cache and background updater.

#pragma once

#include "filter-ffi.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mutead {

struct StoreFilter {
	std::string key;
	std::string name;
	std::string description;
	std::string kind = "filter"; // "filter" | "script"
	std::vector<std::string> urls;
	std::string installed_url;
	bool enabled = true;
};

struct GlobalFilterSettings {
	std::string variant = "unified"; // "unified" (default) | "standard" | "classic"
	bool block_ads = true;
	bool variant_enabled = true;
	bool easylist = true;
	bool easyprivacy = true;
	bool badware = false;
	bool popup_block = true;
	bool cosmetic = true;
	bool crackle_enabled = true;
	std::vector<std::string> custom_urls;
	std::vector<std::string> disabled_custom_urls;
	std::vector<StoreFilter> store_filters;
	std::vector<std::string> custom_rules;
	std::vector<std::string> whitelist;
	std::string last_update; // "YYYY-MM-DD HH:MM:SS" (local time) or empty
	bool last_update_failed = false;
	bool check_updates_on_startup = true;
	int64_t last_update_check = 0; // Unix epoch seconds of last GitHub release check attempt
	std::string latest_release_version; // stripped tag, e.g. "1.2.2"
	std::string latest_release_url; // GitHub release html_url
	std::string last_seen_version; // plugin version last launched (post-update log)
};

struct CachedUpdateInfo {
	bool has_update = false;
	std::string version;
	std::string url;
};

// Single shared instance owning the global Rust engine handle, cached filter texts and the
// background download worker (WinHTTP). All methods are thread-safe.
class FilterService {
public:
	static FilterService &Instance();

	void Start();
	void Shutdown();

	FilterFfi &ffi() { return ffi_; }

	GlobalFilterSettings Settings() const;
	void ApplySettings(const GlobalFilterSettings &settings);
	void UpdateNow();
	std::string LastUpdateText() const;
	// Friendly one-line status for the settings dialog ("Last update: ..." or a friendly
	// failure hint when the last refresh failed).
	std::string LastUpdateSummary() const;

	// Settings / cache folder path (empty when unavailable). Also used by the settings dialog.
	std::string ConfigDir() const;

	// Small HTTPS GET helper reusing the WinHTTP download path (used by the settings dialog's
	// background update check with a short timeout and GitHub User-Agent).
	bool HttpGetSmall(const std::string &url, const std::string &user_agent, int timeout_ms, size_t max_bytes,
			  std::string &out) const;

	// Lightweight blocked-request statistics (memory aggregated, one small JSON on exit).
	void RecordBlockedRequest(const std::string &url);
	std::string BlockStatsJson() const;
	void ClearBlockStats();
	void SaveBlockStats() const;

	// Combined page-injection script for `url`: filter scriptlet (if any) followed by any
	// cached userscript whose ==UserScript== @match rules cover `url` (e.g. crackle).
	std::string PageScriptForUrl(const std::string &url) const;
	// Called on the filter worker thread after the cached userscript has been refreshed.
	void SetUserscriptUpdatedCallback(std::function<void()> callback);

	// Store filter install/download (background worker). Progress is exposed as JSON
	// `{busy, ok, key, message, serial}` and polled by the settings dialog.
	void RequestInstallStoreFilter(const StoreFilter &entry);
	std::string StoreInstallStatusJson() const;
	// Removes a list's engine text and local cache file (used when deleting a filter).
	void ForgetList(const std::string &url);

	// Refreshes the official filter store indexes (24h cache) on the worker thread.
	void RequestCatalogRefresh();
	uint64_t CatalogSerial() const;
	std::string CatalogCacheJson() const;

	// Quiet GitHub Releases update check (cached in filter-settings.json, at most once/24h).
	CachedUpdateInfo GetCachedUpdateInfo() const;
	bool IsUpdateCheckRunning() const;
	void ScheduleStartupUpdateCheck();
	void SetCheckForUpdatesOnStartup(bool enabled);
	void SetUpdateAvailableCallback(std::function<void(bool)> callback);

	// Runs one refresh synchronously on the calling thread. Exposed for tests/diagnostics.
	void RefreshNow(bool force);

private:
	FilterService() = default;
	~FilterService();
	FilterService(const FilterService &) = delete;
	FilterService &operator=(const FilterService &) = delete;

	void LoadSettingsLocked();
	void SaveSettingsLocked() const;
	bool PushConfigToEngine(const GlobalFilterSettings &settings);
	void WorkerLoop();
	void NotifyWorker(bool force);
	GlobalFilterSettings Sanitize(const GlobalFilterSettings &raw) const;

	std::string ConfigPath() const;
	std::string StatsFilePath() const;
	bool EnsureConfigDirectory() const;
	void LogConfigDirFailureOnce(const std::string &dir) const;
	std::wstring CachePath(const std::string &key) const;
	bool LoadCacheIntoEngine(const std::string &key);
	void WriteCache(const std::string &key, const std::string &text) const;
	std::wstring EngineCachePath(const std::string &key) const;
	bool TryRestoreEngineCache(const std::string &key);
	void SaveEngineCache(const std::string &key) const;
	void RemoveOtherEngineCaches(const std::wstring &keep_path) const;
	std::string UserscriptCachePath() const;
	void LoadUserscriptCache();
	void RefreshUserscript(bool force);
	std::string UserscriptScriptForUrl(const std::string &url) const;
	std::string CatalogCachePath() const;
	void RefreshCatalog(bool force);
	void ProcessStoreInstall();
	void HandleStartupUpdateState();
	void ProcessUpdateCheck(bool from_startup);
	void LogFriendlyUpdateOnce(const CachedUpdateInfo &info);
	void NotifyUpdateAvailable(bool available);
	std::vector<std::string> EffectiveCustomUrls(const GlobalFilterSettings &settings) const;

	struct RetryEntry {
		std::chrono::steady_clock::time_point next_attempt{};
		int attempt = 0;
	};

	FilterFfi ffi_;
	mutable std::mutex settings_m_;
	GlobalFilterSettings settings_;
	mutable std::mutex engine_m_;
	std::mutex wake_m_;
	std::condition_variable wake_cv_;
	bool wake_flag_ = false;
	bool wake_force_ = false;
	bool wake_catalog_ = false;
	bool wake_install_ = false;
	bool wake_schedule_ = false;
	bool startup_update_scheduled_ = false;
	std::chrono::steady_clock::time_point startup_update_due_{};
	bool stop_flag_ = false;
	bool started_ = false;
	std::atomic<bool> cache_save_pending_{false};
	std::thread worker_;
	std::vector<BuiltinFilterList> builtins_;
	mutable bool config_dir_failure_logged_ = false;
	mutable std::mutex userscript_m_;
	std::string userscript_script_;
	std::string userscript_name_;
	std::string userscript_version_;
	bool userscript_failure_logged_ = false;
	mutable std::mutex userscript_cb_m_;
	std::function<void()> userscript_updated_cb_;
	mutable std::mutex store_m_;
	bool store_install_pending_ = false;
	StoreFilter pending_store_;
	bool store_install_busy_ = false;
	bool store_install_ok_ = false;
	std::string store_install_key_;
	std::string store_install_message_;
	uint64_t store_install_serial_ = 0;
	std::atomic<uint64_t> catalog_serial_{0};
	std::atomic<bool> update_check_running_{false};
	std::mutex update_log_m_;
	bool update_log_emitted_ = false;
	std::mutex update_cb_m_;
	std::function<void(bool)> update_available_cb_;

	// Transient download failures (HTTP 429 / 5xx / network / empty response) retry with
	// 15s -> 30s -> 60s -> 120s exponential backoff instead of waiting for the 6h refresh.
	mutable std::mutex retry_m_;
	std::map<std::string, RetryEntry> retry_;
	void ClearRetry(const std::string &key);
	uint32_t ScheduleRetry(const std::string &key);
	std::chrono::steady_clock::time_point NextRetryDeadline() const;
};

} // namespace mutead
