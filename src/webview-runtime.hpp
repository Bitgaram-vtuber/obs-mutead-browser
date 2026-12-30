// SPDX-License-Identifier: 0BSD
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
#include <string>

namespace mutead {

enum class SleepMode { Auto = 0, Always = 1, Off = 2 };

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

// Lock-free status shared between a WebView2 session and its OBS source.
struct SessionShared {
	std::atomic<uint64_t> blocked_requests{0};
	std::atomic<int> ws_connections{0};
	std::atomic<int> es_connections{0};
	std::atomic<bool> audio_playing{false};
	std::atomic<bool> page_loaded{false};
	std::atomic<bool> suspended{false};
	std::atomic<bool> capture_active{true};
	std::atomic<uint32_t> recoveries{0};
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
	// PID of the shared WebView2 browser process (0 until known). Used for WASAPI loopback.
	uint32_t BrowserProcessId() const;

	uint64_t NextSessionId();

	// All methods below are safe to call from any thread. They marshal to the UI thread.
	// `session_id` is allocated by the caller via NextSessionId() so it can be used
	// immediately for follow-up calls; tasks on the UI thread execute in posting order.
	void CreateSession(uint64_t session_id, uint32_t width, uint32_t height, uint32_t fps_limit,
			   const std::string &url, const std::shared_ptr<SessionShared> &shared,
			   WindowReadyCallback on_window_ready);
	// Tears the session down on the UI thread and waits until teardown has completed.
	void DestroySession(uint64_t session_id);

	void SetUrl(uint64_t session_id, const std::string &url);
	void Reload(uint64_t session_id);
	void SetSize(uint64_t session_id, uint32_t width, uint32_t height);
	void SetFpsLimit(uint64_t session_id, uint32_t fps_limit);
	void SetStreamVisible(uint64_t session_id, bool visible);
	void SetSleepMode(uint64_t session_id, SleepMode mode);
	void SetTransparent(uint64_t session_id, bool transparent);
	void SetBlockAds(uint64_t session_id, bool block_ads);
	void SetCustomCss(uint64_t session_id, const std::string &custom_css);
	void RefreshCosmetic(uint64_t session_id);
	void ReloadAll();

private:
	struct Impl;
	explicit WebViewRuntime(std::unique_ptr<Impl> impl);
	~WebViewRuntime();
	WebViewRuntime(const WebViewRuntime &) = delete;
	WebViewRuntime &operator=(const WebViewRuntime &) = delete;

	std::unique_ptr<Impl> impl_;
};

} // namespace mutead
