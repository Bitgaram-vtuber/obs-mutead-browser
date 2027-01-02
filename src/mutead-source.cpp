// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "mutead-source.hpp"

#include "audio-capture.hpp"
#include "filter-service.hpp"
#include "settings-dialog.hpp"
#include "util.hpp"
#include "webview-runtime.hpp"
#include "wgc-capture.hpp"

#include <obs-module.h>
#include <obs.h>
#include <graphics/graphics.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace mutead {
namespace {

constexpr const char *kSourceId = "mutead_browser_source";
constexpr const char *kDefaultUrl = "https://obsproject.com/browser-source";
constexpr uint32_t kMinWidth = 64;
constexpr uint32_t kMaxWidth = 7680;
constexpr uint32_t kMinHeight = 64;
constexpr uint32_t kMaxHeight = 4320;
constexpr uint32_t kMinFps = 1;
constexpr uint32_t kMaxFps = 60;
constexpr uint32_t kMaxCssBytes = 64 * 1024;

constexpr const char *kKeyUrl = "url";
constexpr const char *kKeyWidth = "width";
constexpr const char *kKeyHeight = "height";
constexpr const char *kKeyFps = "fps_limit";
constexpr const char *kKeyTransparent = "transparent";
constexpr const char *kKeyCustomCss = "custom_css";
constexpr const char *kKeyBlockAds = "block_ads";
constexpr const char *kKeySleepMode = "sleep_mode";
constexpr const char *kKeyIsolatedAudio = "isolated_audio";
constexpr const char *kKeyAudioProfile = "audio_profile";
constexpr const char *kKeyReload = "mutead_reload";
constexpr const char *kKeyReloadNoCache = "mutead_reload_no_cache";
constexpr const char *kKeyInteractOpen = "mutead_interact_open";
constexpr const char *kKeyOpenSettings = "mutead_open_settings";
constexpr const char *kKeyStatsInfo = "mutead_stats_info";
constexpr const char *kKeyLastUpdateInfo = "mutead_filter_last_update";
constexpr const char *kKeyCurrentUrlInfo = "mutead_current_url";
constexpr const char *kKeySaveCurrentUrl = "mutead_save_current_url";
constexpr const char *kKeyRevertCurrentUrl = "mutead_revert_current_url";
constexpr const char *kKeyInternalVolume = "internal_volume";
constexpr const char *kKeyUpdateInfo = "mutead_update_info";

// Coalesces live URL changes (SPA/navigation) into at most one pending OBS UI task that
// refreshes the open Properties view. SourceDestroy clears `source` under the same mutex
// before deleting the source, so a queued refresh can never touch freed memory.
struct SourceUrlNotify {
	std::mutex mutex;
	obs_source_t *source = nullptr;
	bool pending = false;
};

struct UrlPropertiesRefreshTask {
	std::shared_ptr<SourceUrlNotify> notify;
};

void RunUrlPropertiesRefreshTask(void *param)
{
	std::unique_ptr<UrlPropertiesRefreshTask> task(static_cast<UrlPropertiesRefreshTask *>(param));
	const std::shared_ptr<SourceUrlNotify> notify = std::move(task->notify);
	std::lock_guard<std::mutex> lock(notify->mutex);
	if (notify->source)
		obs_source_update_properties(notify->source);
	notify->pending = false;
}

void ScheduleUrlPropertiesRefresh(const std::shared_ptr<SourceUrlNotify> &notify)
{
	if (!notify)
		return;
	{
		std::lock_guard<std::mutex> lock(notify->mutex);
		if (!notify->source || notify->pending)
			return;
		notify->pending = true;
	}
	auto *task = new (std::nothrow) UrlPropertiesRefreshTask{notify};
	if (!task) {
		std::lock_guard<std::mutex> lock(notify->mutex);
		notify->pending = false;
		return;
	}
	obs_queue_task(OBS_TASK_UI, RunUrlPropertiesRefreshTask, task, false);
}

// Holds the WGC capture object handed over by the WebView2 UI thread. Shared with the
// callback so a late callback can never touch freed source memory.
struct CaptureSlot {
	std::mutex mutex;
	std::shared_ptr<WgcCapture> capture;
};

struct MuteAdSource {
	obs_source_t *source = nullptr;

	uint64_t session_id = 0;
	std::shared_ptr<SessionShared> shared;
	std::shared_ptr<CaptureSlot> slot;
	std::shared_ptr<SourceUrlNotify> url_notify;

	// Settings, guarded by settings_m.
	std::mutex settings_m;
	uint32_t width = 1280;
	uint32_t height = 720;
	uint32_t fps_limit = 30;
	std::string url = kDefaultUrl;
	std::string custom_css;
	bool transparent = true;
	bool block_ads = true;
	SleepMode sleep_mode = SleepMode::Auto;
	bool isolated_audio = false;
	int internal_volume = 100;
	std::string audio_profile;
	bool stream_active = true;
	bool stream_showing = true;
	bool stream_visible = true;

	// OBS graphics thread only. One OBS shared texture is opened per WGC ring slot and
	// reused for every frame that slot publishes (no per-frame open/destroy).
	gs_texture_t *textures[WgcCapture::kSlotCount] = {};
	HANDLE texture_handles[WgcCapture::kSlotCount] = {};
	const WgcCapture *texture_owner = nullptr;
	uint64_t texture_generation = 0;
	uint32_t draw_slot = 0;
	bool has_drawing_slot = false;

	// CPU fallback path (used only when the legacy shared HANDLE cannot be opened by OBS).
	gs_texture_t *fallback_texture = nullptr;
	uint32_t fallback_width = 0;
	uint32_t fallback_height = 0;
	bool has_fallback_frame = false;
	std::vector<uint8_t> cpu_frame;
	bool cpu_fallback_requested = false;
	bool warn_null_handle_logged = false;
	bool warn_wide_handle_logged = false;
	bool warn_open_failed_logged = false;
	bool first_texture_open_logged = false;
	bool first_draw_logged = false;
	bool fallback_logged = false;
	bool logged_first_tick = false;
	bool logged_no_capture = false;
	bool logged_first_acquire = false;
	bool logged_first_reset = false;
	bool logged_first_render_call = false;
	bool logged_no_texture_render = false;
	bool logged_capture_connected = false;
	bool logged_no_frames_warning = false;
	bool saw_frame_event = false;
	uint64_t capture_connected_ms = 0;

	// Video-thread / audio state.
	AudioCapture audio;
	uint32_t audio_pid = 0;
	uint64_t last_audio_attempt_ms = 0;
	uint64_t last_blocked_logged = 0;
	uint32_t browser_pid_logged = 0;
};

// Profile ids become part of the isolated WebView2 user-data folder name, so only a small
// safe character set is accepted (anything else is replaced by a fresh random id).
std::string SanitizeProfileId(const std::string &raw)
{
	const std::string trimmed = TrimCopy(raw);
	if (trimmed.empty() || trimmed.size() > 64)
		return {};
	for (unsigned char c : trimmed) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
				c == '_';
		if (!ok)
			return {};
	}
	return trimmed;
}

std::string StatsText(MuteAdSource *data)
{
	uint64_t blocked = 0;
	if (data && data->shared)
		blocked = data->shared->blocked_requests.load(std::memory_order_relaxed);
	char buffer[256];
	snprintf(buffer, sizeof(buffer), "%s: %llu", obs_module_text("MuteAdSource.Stats.Blocked"),
		 static_cast<unsigned long long>(blocked));
	return buffer;
}

std::string NormalizeComparableUrl(std::string url)
{
	url = TrimCopy(url);
	const size_t scheme = url.find("://");
	if (scheme != std::string::npos) {
		const size_t host_end = url.find('/', scheme + 3);
		const size_t authority_end = host_end == std::string::npos ? url.size() : host_end;
		for (size_t i = 0; i < authority_end; ++i) {
			unsigned char c = static_cast<unsigned char>(url[i]);
			if (c >= 'A' && c <= 'Z')
				url[i] = static_cast<char>(c - 'A' + 'a');
		}
	}
	while (url.size() > 1 && url.back() == '/')
		url.pop_back();
	return url;
}

std::string CompactUrlForDisplay(const std::string &url)
{
	std::string compact = TrimCopy(url);
	if (compact.rfind("https://", 0) == 0)
		compact.erase(0, 8);
	else if (compact.rfind("http://", 0) == 0)
		compact.erase(0, 7);
	if (compact.rfind("www.", 0) == 0)
		compact.erase(0, 4);
	while (compact.size() > 1 && compact.back() == '/')
		compact.pop_back();
	return compact;
}

std::string ElideMiddleUtf8(const std::string &text, size_t max_bytes)
{
	if (text.size() <= max_bytes)
		return text;
	if (max_bytes < 8)
		return text.substr(0, max_bytes);
	const size_t keep = max_bytes - 3;
	size_t head = keep / 2;
	while (head > 0 && (static_cast<unsigned char>(text[head]) & 0xC0) == 0x80)
		--head;
	size_t tail_start = text.size() - (keep - (keep / 2));
	while (tail_start < text.size() && (static_cast<unsigned char>(text[tail_start]) & 0xC0) == 0x80)
		++tail_start;
	return text.substr(0, head) + "..." + text.substr(tail_start);
}

bool ShouldShowUrlActions(MuteAdSource *data)
{
	if (!data || !data->shared)
		return false;
	std::string current = TrimCopy(data->shared->GetCurrentUrl());
	if (current.empty())
		return false;
	std::string saved;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		saved = TrimCopy(data->url);
	}
	if (saved.empty())
		saved = kDefaultUrl;
	return NormalizeComparableUrl(current) != NormalizeComparableUrl(saved);
}

void SetInfoDescriptions(obs_properties_t *props, MuteAdSource *data)
{
	if (!props)
		return;
	if (obs_property_t *info = obs_properties_get(props, kKeyStatsInfo))
		obs_property_set_description(info, StatsText(data).c_str());
	if (obs_property_t *info = obs_properties_get(props, kKeyLastUpdateInfo))
		obs_property_set_description(info, FilterService::Instance().LastUpdateSummary().c_str());
	if (obs_property_t *info = obs_properties_get(props, kKeyUpdateInfo)) {
		const CachedUpdateInfo update = FilterService::Instance().GetCachedUpdateInfo();
		if (update.has_update && !update.version.empty()) {
			const char *raw_pattern = obs_module_text("MuteAdSource.UpdateAvailable");
			std::string text = raw_pattern ? raw_pattern : "";
			const size_t pos = text.find("%1");
			if (pos != std::string::npos)
				text.replace(pos, 2, update.version);
			obs_property_set_description(info, text.c_str());
			obs_property_set_visible(info, true);
		} else {
			obs_property_set_description(info, "");
			obs_property_set_visible(info, false);
		}
	}
	const bool show_url_actions = ShouldShowUrlActions(data);
	if (obs_property_t *info = obs_properties_get(props, kKeyCurrentUrlInfo)) {
		const std::string current =
			(data && data->shared) ? TrimCopy(data->shared->GetCurrentUrl()) : std::string();
		if (current.empty()) {
			obs_property_set_description(info, obs_module_text("MuteAdSource.CurrentUrl"));
			obs_property_set_long_description(info, "");
			obs_property_set_visible(info, false);
		} else {
			// OBS renders OBS_TEXT_INFO as description (left form label) + long description
			// (right-side value). Keep the left label short so the whole property form stays
			// compact, and show the shortened current URL once on the right.
			const std::string shown = ElideMiddleUtf8(CompactUrlForDisplay(current), 64);
			obs_property_set_description(info, obs_module_text("MuteAdSource.CurrentUrl"));
			obs_property_set_long_description(info, shown.c_str());
			obs_property_set_visible(info, true);
		}
	}
	if (obs_property_t *save = obs_properties_get(props, kKeySaveCurrentUrl))
		obs_property_set_visible(save, show_url_actions);
	if (obs_property_t *back = obs_properties_get(props, kKeyRevertCurrentUrl))
		obs_property_set_visible(back, show_url_actions);
}

void UpdateVisibility(MuteAdSource *data)
{
	bool active = false;
	bool showing = false;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		active = data->stream_active;
		showing = data->stream_showing;
		data->stream_visible = active && showing;
	}
	if (data->session_id)
		WebViewRuntime::Instance().SetSourceState(data->session_id, active, showing);
}

void ApplySettings(MuteAdSource *data, obs_data_t *settings, bool initial)
{
	std::string url = TrimCopy(obs_data_get_string(settings, kKeyUrl));
	if (url.empty())
		url = kDefaultUrl;

	const long long raw_width = obs_data_get_int(settings, kKeyWidth);
	const long long raw_height = obs_data_get_int(settings, kKeyHeight);
	const long long raw_fps = obs_data_get_int(settings, kKeyFps);
	const uint32_t width = static_cast<uint32_t>(
		std::clamp<long long>(raw_width <= 0 ? 1280 : raw_width, kMinWidth, kMaxWidth));
	const uint32_t height = static_cast<uint32_t>(
		std::clamp<long long>(raw_height <= 0 ? 720 : raw_height, kMinHeight, kMaxHeight));
	const uint32_t fps = static_cast<uint32_t>(std::clamp<long long>(raw_fps <= 0 ? 30 : raw_fps, kMinFps, kMaxFps));

	std::string css = obs_data_get_string(settings, kKeyCustomCss);
	if (css.size() > kMaxCssBytes)
		css.resize(kMaxCssBytes);
	const bool transparent = obs_data_get_bool(settings, kKeyTransparent);
	// Per-source master switch for ad blocking (restored from the classic properties UI).
	const bool block_ads = obs_data_get_bool(settings, kKeyBlockAds);
	const SleepMode sleep_mode = ParseSleepMode(obs_data_get_string(settings, kKeySleepMode));
	const bool isolated_audio = obs_data_get_bool(settings, kKeyIsolatedAudio);
	const int internal_volume =
		std::clamp<int>(static_cast<int>(obs_data_get_int(settings, kKeyInternalVolume)), 0, 100);
	const std::string raw_profile = SanitizeProfileId(obs_data_get_string(settings, kKeyAudioProfile));
	std::string audio_profile = raw_profile;

	bool url_changed = false;
	bool size_changed = false;
	bool fps_changed = false;
	bool css_changed = false;
	bool isolated_changed = false;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		if (audio_profile.empty())
			audio_profile = data->audio_profile.empty() ? NewProfileId() : data->audio_profile;
		url_changed = data->url != url;
		size_changed = data->width != width || data->height != height;
		fps_changed = data->fps_limit != fps;
		css_changed = data->custom_css != css;
		isolated_changed = data->isolated_audio != isolated_audio || data->audio_profile != audio_profile;
		data->url = url;
		data->width = width;
		data->height = height;
		data->fps_limit = fps;
		data->custom_css = css;
		data->transparent = transparent;
		data->block_ads = block_ads;
		data->sleep_mode = sleep_mode;
		data->isolated_audio = isolated_audio;
		data->internal_volume = internal_volume;
		data->audio_profile = audio_profile;
	}
	if (raw_profile.empty() && settings)
		obs_data_set_string(settings, kKeyAudioProfile, audio_profile.c_str());

	WebViewRuntime &runtime = WebViewRuntime::Instance();
	if (initial) {
		// Queued before the following setters on the WebView2 UI thread.
		const uint64_t id = data->session_id;
		std::shared_ptr<CaptureSlot> slot = data->slot;
		runtime.CreateSession(id, width, height, fps, url, data->shared, isolated_audio, audio_profile,
				      [slot, id](uint64_t session_id, HWND, std::shared_ptr<WgcCapture> capture) {
					      const bool matched = session_id == id;
					      const bool capture_valid = capture != nullptr;
					      Log(LOG_INFO,
						  "MuteAd: on_window_ready 호출 (session_id=%llu, id=%llu, matched=%d, capture_valid=%d)",
						  static_cast<unsigned long long>(session_id),
						  static_cast<unsigned long long>(id), matched ? 1 : 0,
						  capture_valid ? 1 : 0);
					      if (!slot || !matched)
						      return;
					      bool assigned = false;
					      {
						      std::lock_guard<std::mutex> lock(slot->mutex);
						      slot->capture = std::move(capture);
						      assigned = slot->capture != nullptr;
					      }
					      Log(LOG_INFO,
						  "MuteAd: on_window_ready slot->capture 대입 완료 (session_id=%llu, capture_valid=%d)",
						  static_cast<unsigned long long>(session_id), assigned ? 1 : 0);
				      });
		runtime.SetTransparent(id, transparent);
		runtime.SetBlockAds(id, block_ads);
		runtime.SetSleepMode(id, sleep_mode);
		runtime.SetInternalVolume(id, internal_volume);
		if (!css.empty())
			runtime.SetCustomCss(id, css);
	} else if (isolated_changed) {
		// Switching between the shared and an isolated environment recreates the controller;
		// re-apply every setting to the fresh session afterwards.
		const uint64_t id = data->session_id;
		runtime.SetIsolatedAudio(id, isolated_audio, audio_profile);
		if (url_changed)
			runtime.SetUrl(id, url);
		runtime.SetSize(id, width, height);
		runtime.SetFpsLimit(id, fps);
		runtime.SetCustomCss(id, css);
		runtime.SetTransparent(id, transparent);
		runtime.SetBlockAds(id, block_ads);
		runtime.SetSleepMode(id, sleep_mode);
		runtime.SetInternalVolume(id, internal_volume);
	} else {
		if (url_changed)
			runtime.SetUrl(data->session_id, url);
		if (size_changed)
			runtime.SetSize(data->session_id, width, height);
		if (fps_changed)
			runtime.SetFpsLimit(data->session_id, fps);
		if (css_changed)
			runtime.SetCustomCss(data->session_id, css);
		runtime.SetTransparent(data->session_id, transparent);
		runtime.SetBlockAds(data->session_id, block_ads);
		runtime.SetSleepMode(data->session_id, sleep_mode);
		runtime.SetInternalVolume(data->session_id, internal_volume);
	}
}

void *SourceCreate(obs_data_t *settings, obs_source_t *source)
{
	if (!WebViewRuntime::Instance().Available()) {
		Log(LOG_ERROR, "%s", obs_module_text("MuteAd.WebView2.Missing.Log"));
		return nullptr;
	}
	MuteAdSource *data = new (std::nothrow) MuteAdSource();
	if (!data) {
		Log(LOG_ERROR, "MuteAd 소스 메모리 할당 실패");
		return nullptr;
	}
	data->source = source;
	data->shared = std::make_shared<SessionShared>();
	data->slot = std::make_shared<CaptureSlot>();
	data->url_notify = std::make_shared<SourceUrlNotify>();
	data->url_notify->source = source;
	data->shared->SetUrlChangedCallback(
		[notify = data->url_notify] { ScheduleUrlPropertiesRefresh(notify); });
	data->session_id = WebViewRuntime::Instance().NextSessionId();
	if (settings)
		ApplySettings(data, settings, true);
	return data;
}

void SourceDestroy(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;

	// Detach URL-change notifications before teardown can emit more of them.
	if (data->shared)
		data->shared->SetUrlChangedCallback(nullptr);
	if (data->url_notify) {
		std::lock_guard<std::mutex> lock(data->url_notify->mutex);
		data->url_notify->source = nullptr;
	}

	// Stop audio first so no callback can reach `data` after this point.
	data->audio.Stop();

	std::shared_ptr<WgcCapture> capture;
	{
		std::lock_guard<std::mutex> lock(data->slot->mutex);
		capture = data->slot->capture;
	}
	// Tear the session down on the WebView2 UI thread (detaches D3D/WGC first) and wait.
	WebViewRuntime::Instance().DestroySession(data->session_id);
	{
		std::lock_guard<std::mutex> lock(data->slot->mutex);
		data->slot->capture.reset();
	}

	if (capture && data->has_drawing_slot)
		capture->ReleaseDrawing(data->draw_slot);

	obs_enter_graphics();
	for (uint32_t i = 0; i < WgcCapture::kSlotCount; ++i) {
		if (data->textures[i]) {
			gs_texture_destroy(data->textures[i]);
			data->textures[i] = nullptr;
		}
		data->texture_handles[i] = nullptr;
	}
	if (data->fallback_texture) {
		gs_texture_destroy(data->fallback_texture);
		data->fallback_texture = nullptr;
	}
	obs_leave_graphics();
	data->texture_owner = nullptr;
	data->texture_generation = 0;
	data->has_drawing_slot = false;
	data->has_fallback_frame = false;
	capture.reset();
	delete data;
}

uint32_t SourceGetWidth(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return 0;
	std::lock_guard<std::mutex> lock(data->settings_m);
	return data->width;
}

uint32_t SourceGetHeight(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return 0;
	std::lock_guard<std::mutex> lock(data->settings_m);
	return data->height;
}

void SourceUpdate(void *ptr, obs_data_t *settings)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (data && settings) {
		ApplySettings(data, settings, false);
		if (data->source)
			obs_source_update_properties(data->source);
	}
}

void SourceActivate(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		data->stream_active = true;
	}
	UpdateVisibility(data);
}

void SourceDeactivate(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		data->stream_active = false;
	}
	UpdateVisibility(data);
}

void SourceShow(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		data->stream_showing = true;
	}
	UpdateVisibility(data);
}

void SourceHide(void *ptr)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		data->stream_showing = false;
	}
	UpdateVisibility(data);
}

void SourceVideoTick(void *ptr, float seconds)
{
	(void)seconds;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;

	// Pick up a new WGC frame. OBS opens each shared texture slot once and reuses it across
	// frames; nothing is copied or re-opened when the producer published no new frame.
	std::shared_ptr<WgcCapture> capture;
	{
		std::lock_guard<std::mutex> lock(data->slot->mutex);
		capture = data->slot->capture;
	}
	if (!data->logged_first_tick) {
		data->logged_first_tick = true;
		Log(LOG_INFO, "MuteAd: SourceVideoTick 첫 실행 (capture=%s)", capture ? "연결됨" : "없음");
	}
	if (!capture) {
		if (!data->logged_no_capture) {
			data->logged_no_capture = true;
			Log(LOG_WARNING, "MuteAd: WGC capture 객체가 아직 소스에 연결되지 않았습니다");
		}
	} else {
		if (!data->logged_capture_connected) {
			data->logged_capture_connected = true;
			data->capture_connected_ms = GetTickCount64();
			const WgcCapture::Diagnostics diag = capture->DebugState();
			Log(LOG_INFO,
			    "MuteAd: SourceVideoTick capture 연결 완료 (seq=%llu, pub=%llu, gen=%llu, observed=%llu, visual=%d, running=%d)",
			    static_cast<unsigned long long>(diag.sequence),
			    static_cast<unsigned long long>(diag.published),
			    static_cast<unsigned long long>(diag.generation),
			    static_cast<unsigned long long>(diag.observed_sequence), diag.visual_mode ? 1 : 0,
			    diag.running ? 1 : 0);
		}
		capture->CheckTransparencyWarning();
		uint32_t slot = 0;
		uint64_t sequence = 0;
		uint64_t generation = 0;
		const WgcCapture::AcquireResult result = capture->AcquireLatest(slot, sequence, generation);
		if (result != WgcCapture::AcquireResult::NoChange)
			data->saw_frame_event = true;
		if (result == WgcCapture::AcquireResult::NewFrame && !data->logged_first_acquire) {
			data->logged_first_acquire = true;
			Log(LOG_INFO, "MuteAd: 첫 프레임 acquire (slot=%u, seq=%llu, gen=%llu)", slot,
			    static_cast<unsigned long long>(sequence), static_cast<unsigned long long>(generation));
		} else if (result == WgcCapture::AcquireResult::Reset && !data->logged_first_reset) {
			data->logged_first_reset = true;
			Log(LOG_INFO, "MuteAd: WGC publication Reset 수신 (gen=%llu) — 캐시 텍스처를 정리합니다",
			    static_cast<unsigned long long>(generation));
		}
		if (!data->saw_frame_event && !data->logged_no_frames_warning &&
		    GetTickCount64() - data->capture_connected_ms >= 2000) {
			data->logged_no_frames_warning = true;
			const WgcCapture::Diagnostics diag = capture->DebugState();
			Log(LOG_WARNING,
			    "MuteAd: 2초 동안 NewFrame/Reset 없음 (capture_valid=%d, running=%d, seq=%llu, observed_seq=%llu, pub=%llu, gen=%llu, visual=%d)",
			    diag.valid ? 1 : 0, diag.running ? 1 : 0,
			    static_cast<unsigned long long>(diag.sequence),
			    static_cast<unsigned long long>(diag.observed_sequence),
			    static_cast<unsigned long long>(diag.published),
			    static_cast<unsigned long long>(diag.generation), diag.visual_mode ? 1 : 0);
		}
		auto drop_cached_textures = [&]() {
			if (data->has_drawing_slot)
				capture->ReleaseDrawing(data->draw_slot);
			obs_enter_graphics();
			for (uint32_t i = 0; i < WgcCapture::kSlotCount; ++i) {
				if (data->textures[i]) {
					gs_texture_destroy(data->textures[i]);
					data->textures[i] = nullptr;
				}
				data->texture_handles[i] = nullptr;
			}
			obs_leave_graphics();
			data->has_drawing_slot = false;
			data->has_fallback_frame = false;
		};
		auto enable_cpu_fallback = [&]() {
			capture->EnableCpuFallback();
			data->cpu_fallback_requested = true;
			if (!data->fallback_logged) {
				data->fallback_logged = true;
				drop_cached_textures();
				Log(LOG_INFO,
				    "MuteAd: WGC 공유 텍스처를 열 수 없어 CPU staging → gs_texture_set_image fallback을 사용합니다");
			}
		};
		if (result == WgcCapture::AcquireResult::Reset) {
			// Producer invalidated the published frame (resize / stop / start): stop drawing
			// the old texture immediately so no stale frame lingers, then acknowledge.
			drop_cached_textures();
			data->texture_owner = capture.get();
			data->texture_generation = generation;
			capture->AcknowledgeGeneration(generation);
		} else if (result == WgcCapture::AcquireResult::NewFrame && slot < WgcCapture::kSlotCount) {
			HANDLE shared_handle = capture->SlotSharedHandle(slot);
			// gs_texture_open_shared() takes a 32-bit legacy D3D11_RESOURCE_MISC_SHARED
			// shared HANDLE (not an NT handle); OBS's public API does not accept arbitrary
			// NT handles, so keep the legacy handle and reject anything wider than 32 bits.
			bool need_fallback = false;
			if (!shared_handle) {
				if (!data->warn_null_handle_logged) {
					data->warn_null_handle_logged = true;
					Log(LOG_WARNING,
					    "MuteAd: WGC 공유 핸들이 비어 있습니다 (slot=%u, generation=%llu)",
					    slot, static_cast<unsigned long long>(generation));
				}
				need_fallback = true;
			} else if (reinterpret_cast<uintptr_t>(shared_handle) > 0xFFFFFFFFull) {
				if (!data->warn_wide_handle_logged) {
					data->warn_wide_handle_logged = true;
					Log(LOG_WARNING,
					    "MuteAd: WGC 공유 핸들이 32비트 범위를 넘습니다 (0x%llX) — fallback 사용",
					    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(shared_handle)));
				}
				need_fallback = true;
			} else {
				if (data->texture_owner != capture.get() ||
				    data->texture_generation != generation) {
					// New capture object or new WGC slot generation (resize / restart):
					// release every OBS wrapper from the previous generation first.
					drop_cached_textures();
					data->texture_owner = capture.get();
					data->texture_generation = generation;
				}
				if (data->textures[slot] && data->texture_handles[slot] != shared_handle) {
					obs_enter_graphics();
					gs_texture_destroy(data->textures[slot]);
					data->textures[slot] = nullptr;
					obs_leave_graphics();
				}
				if (!data->textures[slot]) {
					obs_enter_graphics();
					gs_texture_t *opened = gs_texture_open_shared(
						static_cast<uint32_t>(reinterpret_cast<uintptr_t>(shared_handle)));
					obs_leave_graphics();
					if (opened) {
						data->textures[slot] = opened;
						data->texture_handles[slot] = shared_handle;
					} else if (!data->warn_open_failed_logged) {
						data->warn_open_failed_logged = true;
						Log(LOG_WARNING,
						    "MuteAd: gs_texture_open_shared 실패 (slot=%u, handle=0x%08X) — fallback 사용",
						    slot, static_cast<uint32_t>(
							      reinterpret_cast<uintptr_t>(shared_handle)));
					}
				}
				if (data->textures[slot]) {
					const uint32_t old_slot = data->draw_slot;
					const bool had_old = data->has_drawing_slot;
					data->draw_slot = slot;
					data->has_drawing_slot = true;
					if (had_old && old_slot != slot)
						capture->ReleaseDrawing(old_slot);
					capture->CommitDrawing(slot);
					// All old-generation OBS textures are gone and the new one is ready;
					// the producer may now release retired slot textures safely.
					capture->AcknowledgeGeneration(generation);
					data->has_fallback_frame = false;
					if (data->cpu_fallback_requested) {
						data->cpu_fallback_requested = false;
						capture->DisableCpuFallback();
					}
					if (!data->first_texture_open_logged) {
						data->first_texture_open_logged = true;
						Log(LOG_INFO,
						    "MuteAd: 첫 공유 텍스처 열기 성공 (slot=%u, handle=0x%08X, %ux%u)",
						    slot, static_cast<uint32_t>(
							      reinterpret_cast<uintptr_t>(shared_handle)),
						    data->width, data->height);
					}
				} else {
					need_fallback = true;
				}
			}
			if (need_fallback)
				enable_cpu_fallback();
		}

		// CPU fallback: upload the latest staging readback into an OBS dynamic texture and
		// draw it with the same shader path when the shared texture path is unavailable.
		if (data->cpu_fallback_requested) {
			uint32_t frame_w = 0;
			uint32_t frame_h = 0;
			uint64_t cpu_seq = 0;
			if (capture->AcquireLatestCpuFrame(data->cpu_frame, frame_w, frame_h, cpu_seq) &&
			    frame_w > 0 && frame_h > 0) {
				obs_enter_graphics();
				if (!data->fallback_texture || data->fallback_width != frame_w ||
				    data->fallback_height != frame_h) {
					if (data->fallback_texture)
						gs_texture_destroy(data->fallback_texture);
					data->fallback_texture =
						gs_texture_create(frame_w, frame_h, GS_BGRA, 1, nullptr, GS_DYNAMIC);
					data->fallback_width = frame_w;
					data->fallback_height = frame_h;
				}
				if (data->fallback_texture) {
					gs_texture_set_image(data->fallback_texture, data->cpu_frame.data(),
							     frame_w * 4, false);
					data->has_fallback_frame = true;
					if (!data->fallback_logged) {
						data->fallback_logged = true;
						Log(LOG_INFO,
						    "MuteAd: CPU staging → gs_texture_set_image fallback 프레임 준비 완료 (%ux%u)",
						    frame_w, frame_h);
					}
				}
				obs_leave_graphics();
			}
		}
	}

	// Blocked-request counter/log summary.
	if (data->shared) {
		const uint64_t blocked = data->shared->blocked_requests.load(std::memory_order_relaxed);
		if (blocked > data->last_blocked_logged) {
			if (data->last_blocked_logged == 0 || blocked / 100 != data->last_blocked_logged / 100) {
				Log(LOG_INFO, "MuteAd: 광고/추적 요청 %llu건 차단됨",
				    static_cast<unsigned long long>(blocked));
			}
			data->last_blocked_logged = blocked;
		}
	}

	// Audio output arbitration: within one WebView2 environment exactly one source (the
	// elected leader: a source actually playing audio, else the first source) captures the
	// browser process loopback. Duplicate sources never start WASAPI capture at all, and
	// isolated-audio sources capture their own environment's browser PID.
	if (data->shared) {
		const bool should_output = data->shared->audio_output_enabled.load(std::memory_order_acquire);
		const uint32_t browser_pid = data->shared->browser_pid.load(std::memory_order_acquire);
		if (!should_output) {
			if (data->audio.IsRunning()) {
				data->audio.Stop();
				data->audio_pid = 0;
			}
		} else if (browser_pid != 0) {
			if (browser_pid != data->browser_pid_logged) {
				data->browser_pid_logged = browser_pid;
				Log(LOG_INFO, "MuteAd: 오디오 출력 소스 활성화 (PID=%u)", browser_pid);
			}
			if (data->audio.IsRunning() && data->audio_pid != browser_pid) {
				data->audio.Stop();
				data->audio_pid = 0;
			}
			if (!data->audio.IsRunning()) {
				const uint64_t now = GetTickCount64();
				if (data->last_audio_attempt_ms == 0 || now - data->last_audio_attempt_ms >= 5000) {
					data->last_audio_attempt_ms = now;
					data->audio_pid = browser_pid;
					obs_source_t *source = data->source;
					data->audio.Start(browser_pid, [source](const float *left, const float *right,
										uint32_t frames,
										uint64_t timestamp_ns) {
						if (!source || frames == 0)
							return;
						struct obs_source_audio out{};
						out.data[0] = reinterpret_cast<const uint8_t *>(left);
						out.data[1] = reinterpret_cast<const uint8_t *>(right);
						out.frames = frames;
						out.speakers = SPEAKERS_STEREO;
						out.format = AUDIO_FORMAT_FLOAT_PLANAR;
						out.samples_per_sec = AudioCapture::kSampleRate;
						out.timestamp = timestamp_ns;
						obs_source_output_audio(source, &out);
					});
				}
			}
		}
	}
}

void SourceMouseClick(void *ptr, const obs_mouse_event *event, int32_t type, bool mouse_up, uint32_t click_count)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id || !event)
		return;
	WebViewRuntime::Instance().SendMouseClick(data->session_id, event->x, event->y, event->modifiers, type,
						  mouse_up, click_count);
}

void SourceMouseMove(void *ptr, const obs_mouse_event *event, bool mouse_leave)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id || !event)
		return;
	WebViewRuntime::Instance().SendMouseMove(data->session_id, event->x, event->y, event->modifiers,
						 mouse_leave);
}

void SourceMouseWheel(void *ptr, const obs_mouse_event *event, int32_t x_delta, int32_t y_delta)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id || !event)
		return;
	WebViewRuntime::Instance().SendMouseWheel(data->session_id, event->x, event->y, event->modifiers, x_delta,
						  y_delta);
}

void SourceKeyClick(void *ptr, const obs_key_event *event, bool key_up)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id || !event)
		return;
	KeyInput key;
	key.modifiers = event->modifiers;
	key.text = event->text ? event->text : "";
	key.native_modifiers = event->native_modifiers;
	key.native_scancode = event->native_scancode;
	key.native_vkey = event->native_vkey;
	WebViewRuntime::Instance().SendKey(data->session_id, key, key_up);
}

void SourceFocus(void *ptr, bool focus)
{
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id)
		return;
	WebViewRuntime::Instance().SendFocus(data->session_id, focus);
}

void SourceVideoRender(void *ptr, gs_effect_t *effect)
{
	(void)effect;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data)
		return;
	if (!data->logged_first_render_call) {
		data->logged_first_render_call = true;
		Log(LOG_INFO, "MuteAd: SourceVideoRender 첫 호출");
	}
	gs_texture_t *texture = nullptr;
	bool use_fallback = false;
	if (data->has_drawing_slot && data->textures[data->draw_slot]) {
		texture = data->textures[data->draw_slot];
	} else if (data->has_fallback_frame && data->fallback_texture) {
		texture = data->fallback_texture;
		use_fallback = true;
	}
	if (!texture) {
		if (!data->logged_no_texture_render) {
			data->logged_no_texture_render = true;
			Log(LOG_WARNING,
			    "MuteAd: 그릴 텍스처 없음 (shared=%d, fallback=%d, draw_slot=%u)",
			    data->has_drawing_slot ? 1 : 0, data->has_fallback_frame ? 1 : 0, data->draw_slot);
		}
		return;
	}
	uint32_t draw_width = 0;
	uint32_t draw_height = 0;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		draw_width = data->width;
		draw_height = data->height;
	}
	if (!data->first_draw_logged) {
		data->first_draw_logged = true;
		Log(LOG_INFO, "MuteAd: 첫 프레임 그리기 (%s, %ux%u)",
		    use_fallback ? "cpu-fallback" : "shared-texture", draw_width, draw_height);
	}
	gs_effect_t *default_effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	if (!default_effect)
		return;
	gs_eparam_t *image = gs_effect_get_param_by_name(default_effect, "image");
	if (!image)
		return;
	gs_effect_set_texture(image, texture);
	// WGC/DirectComposition output is premultiplied alpha; blend accordingly so transparent
	// backgrounds composite correctly in OBS. Draw at the configured source size so a resized
	// native interact popup (captured at its own client size) still fills the OBS source.
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	while (gs_effect_loop(default_effect, "Draw"))
		gs_draw_sprite(texture, 0, draw_width, draw_height);
	gs_blend_state_pop();
}

bool OnReloadClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)props;
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (data && data->session_id)
		WebViewRuntime::Instance().Reload(data->session_id);
	return false;
}

bool OnReloadNoCacheClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)props;
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (data && data->session_id)
		WebViewRuntime::Instance().ReloadIgnoringCache(data->session_id);
	return false;
}

bool OnSaveCurrentUrlClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->source || !data->shared)
		return false;
	const std::string current = TrimCopy(data->shared->GetCurrentUrl());
	if (current.empty())
		return false;
	obs_data_t *settings = obs_source_get_settings(data->source);
	if (!settings)
		return false;
	// Adopt the already-loaded page: update the saved URL first so the normal settings
	// update path does not treat this as a URL navigation change.
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		data->url = current;
	}
	obs_data_set_string(settings, kKeyUrl, current.c_str());
	obs_source_update(data->source, settings);
	obs_data_release(settings);
	if (data->session_id)
		WebViewRuntime::Instance().SetDesiredUrl(data->session_id, current);
	SetInfoDescriptions(props, data);
	Log(LOG_INFO, "MuteAd: 현재 주소를 소스 URL로 저장했습니다");
	return true;
}

bool OnReturnToSavedUrlClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (!data || !data->session_id)
		return false;
	std::string saved;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		saved = TrimCopy(data->url);
	}
	if (saved.empty())
		saved = kDefaultUrl;
	WebViewRuntime::Instance().SetUrl(data->session_id, saved);
	if (data->shared)
		data->shared->SetCurrentUrl(saved);
	SetInfoDescriptions(props, data);
	Log(LOG_INFO, "MuteAd: 저장된 소스 URL로 돌아갑니다");
	return true;
}

bool OnInteractOpenClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)props;
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (data && data->session_id)
		WebViewRuntime::Instance().ToggleInteractWindow(data->session_id);
	return false;
}

bool OnOpenSettingsClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)props;
	(void)property;
	(void)ptr;
	OpenSettingsDialog();
	return false;
}

void SourceGetDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, kKeyUrl, kDefaultUrl);
	obs_data_set_default_int(settings, kKeyWidth, 1280);
	obs_data_set_default_int(settings, kKeyHeight, 720);
	obs_data_set_default_int(settings, kKeyFps, 30);
	obs_data_set_default_bool(settings, kKeyTransparent, true);
	obs_data_set_default_string(settings, kKeyCustomCss, "");
	obs_data_set_default_bool(settings, kKeyBlockAds, true);
	obs_data_set_default_string(settings, kKeySleepMode, "auto");
	obs_data_set_default_bool(settings, kKeyIsolatedAudio, false);
	obs_data_set_default_int(settings, kKeyInternalVolume, 100);
	obs_data_set_default_string(settings, kKeyAudioProfile, NewProfileId().c_str());
}

obs_properties_t *SourceGetProperties(void *ptr, void *type_data)
{
	(void)type_data;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	obs_properties_t *props = obs_properties_create();

	obs_properties_add_text(props, kKeyUrl, obs_module_text("MuteAdSource.Url"), OBS_TEXT_DEFAULT);
	obs_property_t *current_url = obs_properties_add_text(props, kKeyCurrentUrlInfo, "", OBS_TEXT_INFO);
	obs_property_text_set_info_type(current_url, OBS_TEXT_INFO_NORMAL);
	obs_properties_add_button2(props, kKeySaveCurrentUrl, obs_module_text("MuteAdSource.SaveCurrentUrl"),
				   OnSaveCurrentUrlClicked, data);
	obs_properties_add_button2(props, kKeyRevertCurrentUrl,
				   obs_module_text("MuteAdSource.ReturnToSavedUrl"),
				   OnReturnToSavedUrlClicked, data);
	obs_properties_add_int(props, kKeyWidth, obs_module_text("MuteAdSource.Width"), kMinWidth, kMaxWidth, 1);
	obs_properties_add_int(props, kKeyHeight, obs_module_text("MuteAdSource.Height"), kMinHeight, kMaxHeight, 1);
	obs_properties_add_int(props, kKeyFps, obs_module_text("MuteAdSource.Fps"), kMinFps, kMaxFps, 1);
	obs_properties_add_bool(props, kKeyTransparent, obs_module_text("MuteAdSource.Transparent"));
	obs_properties_add_text(props, kKeyCustomCss, obs_module_text("MuteAdSource.CustomCss"), OBS_TEXT_MULTILINE);
	obs_properties_add_bool(props, kKeyBlockAds, obs_module_text("MuteAdSource.BlockAds"));
	// Optional isolated audio (single checkbox): own WebView2 environment/Audio Service PID.
	obs_properties_add_bool(props, kKeyIsolatedAudio, obs_module_text("MuteAdSource.IsolatedAudio"));
	obs_properties_add_int_slider(props, kKeyInternalVolume, obs_module_text("MuteAdSource.InternalVolume"), 0, 100,
				      1);

	obs_property_t *sleep = obs_properties_add_list(props, kKeySleepMode, obs_module_text("MuteAdSource.SleepMode"),
							OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Auto"), "auto");
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Always"), "always");
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Off"), "off");

	obs_property_t *info = obs_properties_add_text(props, kKeyStatsInfo, "", OBS_TEXT_INFO);
	obs_property_text_set_info_type(info, OBS_TEXT_INFO_NORMAL);
	obs_property_t *last_update = obs_properties_add_text(
		props, kKeyLastUpdateInfo, obs_module_text("MuteAdSource.Stats.LastUpdate"), OBS_TEXT_INFO);
	obs_property_text_set_info_type(last_update, OBS_TEXT_INFO_NORMAL);

	obs_properties_add_button2(props, kKeyReload, obs_module_text("MuteAdSource.Reload"), OnReloadClicked, data);
	obs_property_t *reload_no_cache = obs_properties_add_button2(
		props, kKeyReloadNoCache, obs_module_text("MuteAdSource.ReloadNoCache"), OnReloadNoCacheClicked, data);
	obs_property_set_long_description(reload_no_cache, obs_module_text("MuteAdSource.ReloadNoCache.Tooltip"));
	obs_properties_add_button2(props, kKeyInteractOpen, obs_module_text("MuteAdSource.InteractOpen"),
				   OnInteractOpenClicked, data);
	obs_properties_add_button2(props, kKeyOpenSettings, obs_module_text("MuteAdSource.OpenSettings"),
				   OnOpenSettingsClicked, data);
	obs_property_t *update_info = obs_properties_add_text(props, kKeyUpdateInfo, "", OBS_TEXT_INFO);
	obs_property_text_set_info_type(update_info, OBS_TEXT_INFO_NORMAL);

	SetInfoDescriptions(props, data);
	return props;
}

obs_source_info g_source_info;

} // namespace

const obs_source_info *MuteAdSourceInfo()
{
	static bool initialized = false;
	if (!initialized) {
		initialized = true;
		g_source_info.id = kSourceId;
		g_source_info.type = OBS_SOURCE_TYPE_INPUT;
		g_source_info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_CUSTOM_DRAW |
					     OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_INTERACTION;
		g_source_info.get_name = [](void *) -> const char * { return obs_module_text("MuteAdSource.Name"); };
		g_source_info.create = SourceCreate;
		g_source_info.destroy = SourceDestroy;
		g_source_info.get_width = SourceGetWidth;
		g_source_info.get_height = SourceGetHeight;
		g_source_info.get_defaults2 = [](void *, obs_data_t *settings) { SourceGetDefaults(settings); };
		g_source_info.get_properties2 = SourceGetProperties;
		g_source_info.update = SourceUpdate;
		g_source_info.activate = SourceActivate;
		g_source_info.deactivate = SourceDeactivate;
		g_source_info.show = SourceShow;
		g_source_info.hide = SourceHide;
		g_source_info.video_tick = SourceVideoTick;
		g_source_info.video_render = SourceVideoRender;
		g_source_info.mouse_click = SourceMouseClick;
		g_source_info.mouse_move = SourceMouseMove;
		g_source_info.mouse_wheel = SourceMouseWheel;
		g_source_info.focus = SourceFocus;
		g_source_info.key_click = SourceKeyClick;
		g_source_info.icon_type = OBS_ICON_TYPE_BROWSER;
	}
	return &g_source_info;
}

} // namespace mutead
