// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Process-wide WebView2 (Evergreen runtime) coordinator.
//
// One STA UI thread owns the shared CoreWebView2Environment (single-flight creation) and
// every session's host window, DComp visual tree, CompositionController and WebView2 event
// handlers. Other threads (OBS source threads) only enqueue tasks via PostMessage, so no
// WebView2 object is ever touched across apartments. Per-session status that OBS reads on
// its graphics/video threads lives in atomics inside SessionShared.

#pragma once

#include "util.hpp"
#include "wgc-capture.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace mutead {

enum class SleepMode { Auto = 0, Always = 1, Off = 2 };

enum class BrowsingDataClearResult { Cleared = 0, NoActiveSource = 1, Failed = 2 };

inline SleepMode ParseSleepMode(const std::string &value)
{
	if (value == "always")
		return SleepMode::Always;
	if (value == "off")
		return SleepMode::Off;
	return SleepMode::Auto;
}

inline const char *SleepModeKey(SleepMode mode)
{
	switch (mode) {
	case SleepMode::Always:
		return "always";
	case SleepMode::Off:
		return "off";
	default:
		return "auto";
	}
}

// OBS interaction modifier bit layout (see libobs/obs-interaction.h). MuteAd keeps these
// values locally so the WebView2 runtime does not depend on OBS headers beyond obs-module.
namespace interact_mod {
constexpr uint32_t kCaps = 1u << 0;
constexpr uint32_t kShift = 1u << 1;
constexpr uint32_t kControl = 1u << 2;
constexpr uint32_t kAlt = 1u << 3;
constexpr uint32_t kMouseLeft = 1u << 4;
constexpr uint32_t kMouseMiddle = 1u << 5;
constexpr uint32_t kMouseRight = 1u << 6;
constexpr uint32_t kCommand = 1u << 7;
constexpr uint32_t kNumLock = 1u << 8;
constexpr uint32_t kIsKeyPad = 1u << 9;
constexpr uint32_t kIsLeft = 1u << 10;
constexpr uint32_t kIsRight = 1u << 11;
} // namespace interact_mod

constexpr int32_t kMouseLeftButton = 0;
constexpr int32_t kMouseMiddleButton = 1;
constexpr int32_t kMouseRightButton = 2;

struct KeyInput {
	uint32_t modifiers = 0;
	std::string text;
	uint32_t native_modifiers = 0;
	uint32_t native_scancode = 0;
	uint32_t native_vkey = 0;
};

// Lock-free status shared between a WebView2 session and its OBS source.
struct SessionShared {
	std::atomic<uint64_t> blocked_requests{0};
	std::atomic<int> ws_connections{0};
	std::atomic<int> es_connections{0};
	std::atomic<bool> audio_playing{false};
	// Browser process ID of this session's WebView2 environment (isolated audio sources have
	// their own environment/browser process and therefore their own PID).
	std::atomic<uint32_t> browser_pid{0};
	// True only for the single elected audio output source per environment. Duplicate
	// sources in the same shared environment stay silent and skip WASAPI capture entirely.
	std::atomic<bool> audio_output_enabled{false};
	std::atomic<bool> page_loaded{false};
	std::atomic<bool> suspended{false};
	std::atomic<bool> capture_active{true};
	std::atomic<uint32_t> recoveries{0};

	// Last real page URL reported by WebView2 SourceChanged/HistoryChanged (SPA-safe).
	// Read by the OBS source properties on the main thread.
	void SetUrlChangedCallback(std::function<void()> callback)
	{
		std::lock_guard<std::mutex> lock(current_url_m);
		url_changed_callback = std::move(callback);
	}
	void SetCurrentUrl(const std::string &url)
	{
		std::function<void()> callback;
		{
			std::lock_guard<std::mutex> lock(current_url_m);
			if (current_url == url)
				return;
			current_url = url;
			callback = url_changed_callback;
		}
		if (callback)
			callback();
	}
	std::string GetCurrentUrl() const
	{
		std::lock_guard<std::mutex> lock(current_url_m);
		return current_url;
	}
	mutable std::mutex current_url_m;
	std::string current_url;
	std::function<void()> url_changed_callback;
};

class WebViewRuntime {
public:
	using WindowReadyCallback =
		std::function<void(uint64_t session_id, HWND host_window, std::shared_ptr<WgcCapture> capture)>;

	static WebViewRuntime &Instance();

	// Probes the installed Evergreen WebView2 Runtime and starts the UI thread.
	// Returns false (without crashing) when the runtime is not installed.
	bool Start();
	void Stop();
	bool Available() const;
	std::string BrowserVersion() const;

	uint64_t NextSessionId();

	// All methods below are safe to call from any thread. They marshal to the UI thread.
	// `session_id` is allocated by the caller via NextSessionId() so it can be used
	// immediately for follow-up calls; tasks on the UI thread execute in posting order.
	// `isolated_audio` sources use their own UserDataFolder / CoreWebView2Environment (own
	// browser process, Audio Service PID and mixer volume); `audio_profile` is a stable
	// per-source profile id persisted in the source settings (ignored when not isolated).
	void CreateSession(uint64_t session_id, uint32_t width, uint32_t height, uint32_t fps_limit,
			   const std::string &url, const std::shared_ptr<SessionShared> &shared,
			   bool isolated_audio, const std::string &audio_profile,
			   WindowReadyCallback on_window_ready);
	// Tears the session down on the UI thread and waits until teardown has completed.
	void DestroySession(uint64_t session_id);

	void SetUrl(uint64_t session_id, const std::string &url);
	// Updates desired URL without navigating (used when saving the current page URL).
	void SetDesiredUrl(uint64_t session_id, const std::string &url);
	void Reload(uint64_t session_id);
	// Reloads the active page while bypassing the HTTP cache (Page.reload ignoreCache=true),
	// falling back to a normal reload when the DevTools protocol call fails.
	void ReloadIgnoringCache(uint64_t session_id);
	void SetSize(uint64_t session_id, uint32_t width, uint32_t height);
	void SetFpsLimit(uint64_t session_id, uint32_t fps_limit);
	void SetStreamVisible(uint64_t session_id, bool visible);
	// Reports the OBS source activate/show state (active = scene output/preview active,
	// showing = source item shown) so sleep evaluation/logging has full visibility state.
	void SetSourceState(uint64_t session_id, bool active, bool showing);
	void SetSleepMode(uint64_t session_id, SleepMode mode);
	void SetTransparent(uint64_t session_id, bool transparent);
	void SetBlockAds(uint64_t session_id, bool block_ads);
	void SetCustomCss(uint64_t session_id, const std::string &custom_css);
	// Multiplies page media volumes by percent/100 (0 disabled, 100 default = no change).
	void SetInternalVolume(uint64_t session_id, int volume_percent);
	// Switches the source between the shared environment and an isolated audio environment.
	// Recreates the WebView2 controller on the new environment when the mode changes.
	void SetIsolatedAudio(uint64_t session_id, bool isolated, const std::string &audio_profile);
	void RefreshCosmetic(uint64_t session_id);
	// Re-applies global filter changes (cosmetic CSS + scriptlets) to every open session.
	void RefreshAllFilters();
	void ReloadAll();

	// Track A (OBS Interact window) input. Coordinates are source pixels; modifiers use
	// the OBS `INTERACT_*` bits.
	void SendMouseClick(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, int32_t type, bool mouse_up,
			    uint32_t click_count);
	void SendMouseMove(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, bool mouse_leave);
	void SendMouseWheel(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, int32_t x_delta,
			    int32_t y_delta);
	void SendKey(uint64_t session_id, const KeyInput &key, bool key_up);
	void SendFocus(uint64_t session_id, bool focus);

	// Track B (native Win32 IME popup window). Toggles open/close on the UI thread; wakes a
	// sleeping WebView2 session immediately when opening. Safe to call from any thread.
	void ToggleInteractWindow(uint64_t session_id);

	// Clears all WebView2 browsing data (logins/cookies/cache) for active sessions via
	// ICoreWebView2Profile2::ClearBrowsingDataAll, or removes the unlocked
	// %LOCALAPPDATA%\MuteAd\WebView2 folder when no WebView2 source is active. Never
	// touches filter settings/cache.
	void ClearBrowsingData(std::function<void(BrowsingDataClearResult result)> callback);

private:
	struct Impl;
	explicit WebViewRuntime(std::unique_ptr<Impl> impl);
	~WebViewRuntime();
	WebViewRuntime(const WebViewRuntime &) = delete;
	WebViewRuntime &operator=(const WebViewRuntime &) = delete;

	std::unique_ptr<Impl> impl_;
};

} // namespace mutead
