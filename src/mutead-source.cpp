// SPDX-License-Identifier: BlueOak-1.0.0

#include "mutead-source.hpp"

#include "audio-capture.hpp"
#include "filter-service.hpp"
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
constexpr const char *kDefaultUrl = "https://chzzk.naver.com/";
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
constexpr const char *kKeyVariant = "filter_variant";
constexpr const char *kKeyEasyList = "filter_easylist";
constexpr const char *kKeyEasyPrivacy = "filter_easyprivacy";
constexpr const char *kKeyBadware = "filter_badware";
constexpr const char *kKeyPopupBlock = "filter_popup_block";
constexpr const char *kKeyCosmetic = "filter_cosmetic";
constexpr const char *kKeyCustomUrls = "filter_custom_urls";
constexpr const char *kKeyCustomRules = "filter_custom_rules";
constexpr const char *kKeyWhitelist = "filter_whitelist";
constexpr const char *kKeyIsolatedAudio = "isolated_audio";
constexpr const char *kKeyAudioProfile = "audio_profile";
constexpr const char *kKeyReload = "mutead_reload";
constexpr const char *kKeyInteractOpen = "mutead_interact_open";
constexpr const char *kKeyUpdateFilters = "mutead_update_filters";
constexpr const char *kKeyStatsInfo = "mutead_stats_info";
constexpr const char *kKeyLastUpdateInfo = "mutead_filter_last_update";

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

	// Video-thread / audio state.
	AudioCapture audio;
	uint32_t audio_pid = 0;
	uint64_t last_audio_attempt_ms = 0;
	uint64_t last_blocked_logged = 0;
	uint32_t browser_pid_logged = 0;
};

bool IsValidVariant(const std::string &value)
{
	return value == "standard" || value == "unified" || value == "classic";
}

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

std::vector<std::string> ReadStringList(obs_data_t *settings, const char *key)
{
	std::vector<std::string> out;
	obs_data_array_t *array = obs_data_get_array(settings, key);
	if (!array)
		return out;
	const size_t count = obs_data_array_count(array);
	for (size_t i = 0; i < count; ++i) {
		obs_data_t *item = obs_data_array_item(array, i);
		if (!item)
			continue;
		const char *value = obs_data_get_string(item, "value");
		if (value && *value)
			out.emplace_back(value);
		obs_data_release(item);
	}
	obs_data_array_release(array);
	return out;
}

void WriteStringList(obs_data_t *settings, const char *key, const std::vector<std::string> &values)
{
	obs_data_array_t *array = obs_data_array_create();
	for (const auto &value : values) {
		obs_data_t *item = obs_data_create();
		obs_data_set_string(item, "value", value.c_str());
		obs_data_array_push_back(array, item);
		obs_data_release(item);
	}
	obs_data_set_array(settings, key, array);
	obs_data_array_release(array);
}

bool FilterSettingsEqual(const GlobalFilterSettings &a, const GlobalFilterSettings &b)
{
	return a.variant == b.variant && a.easylist == b.easylist && a.easyprivacy == b.easyprivacy &&
	       a.badware == b.badware && a.popup_block == b.popup_block && a.cosmetic == b.cosmetic &&
	       a.custom_urls == b.custom_urls && a.custom_rules == b.custom_rules && a.whitelist == b.whitelist;
}

std::string StatsText(MuteAdSource *data)
{
	uint64_t blocked = 0;
	if (data && data->shared)
		blocked = data->shared->blocked_requests.load(std::memory_order_relaxed);
	char buffer[512];
	snprintf(buffer, sizeof(buffer), "%s: %llu\n%s: %s", obs_module_text("MuteAdSource.Stats.Blocked"),
		 static_cast<unsigned long long>(blocked), obs_module_text("MuteAdSource.Stats.LastUpdate"),
		 FilterService::Instance().LastUpdateText().c_str());
	return buffer;
}

void SetInfoDescriptions(obs_properties_t *props, MuteAdSource *data)
{
	if (!props)
		return;
	if (obs_property_t *info = obs_properties_get(props, kKeyStatsInfo))
		obs_property_set_description(info, StatsText(data).c_str());
	if (obs_property_t *info = obs_properties_get(props, kKeyLastUpdateInfo))
		obs_property_set_description(info, FilterService::Instance().LastUpdateText().c_str());
}

void UpdateVisibility(MuteAdSource *data)
{
	bool visible = false;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		visible = data->stream_active && data->stream_showing;
		if (data->stream_visible == visible)
			return;
		data->stream_visible = visible;
	}
	if (data->session_id)
		WebViewRuntime::Instance().SetStreamVisible(data->session_id, visible);
}

void ApplyFilterSettings(MuteAdSource *data, obs_data_t *settings)
{
	GlobalFilterSettings current = FilterService::Instance().Settings();
	GlobalFilterSettings next = current;

	const char *variant = obs_data_get_string(settings, kKeyVariant);
	if (variant && IsValidVariant(variant))
		next.variant = variant;
	next.easylist = obs_data_get_bool(settings, kKeyEasyList);
	next.easyprivacy = obs_data_get_bool(settings, kKeyEasyPrivacy);
	next.badware = obs_data_get_bool(settings, kKeyBadware);
	next.popup_block = obs_data_get_bool(settings, kKeyPopupBlock);
	next.cosmetic = obs_data_get_bool(settings, kKeyCosmetic);
	next.custom_urls = ReadStringList(settings, kKeyCustomUrls);
	next.custom_rules = ReadStringList(settings, kKeyCustomRules);
	next.whitelist = ReadStringList(settings, kKeyWhitelist);

	if (!FilterSettingsEqual(current, next)) {
		FilterService::Instance().ApplySettings(next);
		if (data->session_id)
			WebViewRuntime::Instance().RefreshCosmetic(data->session_id);
	}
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
	const bool block_ads = obs_data_get_bool(settings, kKeyBlockAds);
	const SleepMode sleep_mode = ParseSleepMode(obs_data_get_string(settings, kKeySleepMode));
	const bool isolated_audio = obs_data_get_bool(settings, kKeyIsolatedAudio);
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
					      if (!slot || session_id != id)
						      return;
					      std::lock_guard<std::mutex> lock(slot->mutex);
					      slot->capture = std::move(capture);
				      });
		runtime.SetTransparent(id, transparent);
		runtime.SetBlockAds(id, block_ads);
		runtime.SetSleepMode(id, sleep_mode);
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
	}

	ApplyFilterSettings(data, settings);
}

void *SourceCreate(obs_data_t *settings, obs_source_t *source)
{
	if (!WebViewRuntime::Instance().Available()) {
		Log(LOG_ERROR, "MuteAd 소스를 만들 수 없습니다: WebView2 Runtime을 사용할 수 없습니다");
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
	obs_leave_graphics();
	data->texture_owner = nullptr;
	data->texture_generation = 0;
	data->has_drawing_slot = false;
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
	if (data && settings)
		ApplySettings(data, settings, false);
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
	if (capture) {
		uint32_t slot = 0;
		uint64_t sequence = 0;
		uint64_t generation = 0;
		const WgcCapture::AcquireResult result = capture->AcquireLatest(slot, sequence, generation);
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
			if (shared_handle && reinterpret_cast<uintptr_t>(shared_handle) <= 0xFFFFFFFFull) {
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
				}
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
	if (!data || !data->has_drawing_slot)
		return;
	gs_texture_t *texture = data->textures[data->draw_slot];
	if (!texture)
		return;
	uint32_t draw_width = 0;
	uint32_t draw_height = 0;
	{
		std::lock_guard<std::mutex> lock(data->settings_m);
		draw_width = data->width;
		draw_height = data->height;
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

bool OnInteractOpenClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)props;
	(void)property;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	if (data && data->session_id)
		WebViewRuntime::Instance().ToggleInteractWindow(data->session_id);
	return false;
}

bool OnUpdateFiltersClicked(obs_properties_t *props, obs_property_t *property, void *ptr)
{
	(void)property;
	FilterService::Instance().UpdateNow();
	SetInfoDescriptions(props, static_cast<MuteAdSource *>(ptr));
	return true;
}

void SourceGetDefaults(obs_data_t *settings)
{
	const GlobalFilterSettings filter = FilterService::Instance().Settings();
	obs_data_set_default_string(settings, kKeyUrl, kDefaultUrl);
	obs_data_set_default_int(settings, kKeyWidth, 1280);
	obs_data_set_default_int(settings, kKeyHeight, 720);
	obs_data_set_default_int(settings, kKeyFps, 30);
	obs_data_set_default_bool(settings, kKeyTransparent, true);
	obs_data_set_default_string(settings, kKeyCustomCss, "");
	obs_data_set_default_bool(settings, kKeyBlockAds, true);
	obs_data_set_default_string(settings, kKeySleepMode, "auto");
	obs_data_set_default_bool(settings, kKeyIsolatedAudio, false);
	obs_data_set_default_string(settings, kKeyAudioProfile, NewProfileId().c_str());
	obs_data_set_default_string(settings, kKeyVariant,
				    IsValidVariant(filter.variant) ? filter.variant.c_str() : "unified");
	obs_data_set_default_bool(settings, kKeyEasyList, filter.easylist);
	obs_data_set_default_bool(settings, kKeyEasyPrivacy, filter.easyprivacy);
	obs_data_set_default_bool(settings, kKeyBadware, filter.badware);
	obs_data_set_default_bool(settings, kKeyPopupBlock, filter.popup_block);
	obs_data_set_default_bool(settings, kKeyCosmetic, filter.cosmetic);
	if (!filter.custom_urls.empty())
		WriteStringList(settings, kKeyCustomUrls, filter.custom_urls);
	if (!filter.custom_rules.empty())
		WriteStringList(settings, kKeyCustomRules, filter.custom_rules);
	if (!filter.whitelist.empty())
		WriteStringList(settings, kKeyWhitelist, filter.whitelist);
}

obs_properties_t *SourceGetProperties(void *ptr, void *type_data)
{
	(void)type_data;
	MuteAdSource *data = static_cast<MuteAdSource *>(ptr);
	obs_properties_t *props = obs_properties_create();

	obs_property_t *info = obs_properties_add_text(props, kKeyStatsInfo, "", OBS_TEXT_INFO);
	obs_property_text_set_info_type(info, OBS_TEXT_INFO_NORMAL);

	obs_properties_add_text(props, kKeyUrl, obs_module_text("MuteAdSource.Url"), OBS_TEXT_DEFAULT);
	obs_properties_add_int(props, kKeyWidth, obs_module_text("MuteAdSource.Width"), kMinWidth, kMaxWidth, 1);
	obs_properties_add_int(props, kKeyHeight, obs_module_text("MuteAdSource.Height"), kMinHeight, kMaxHeight, 1);
	obs_properties_add_int(props, kKeyFps, obs_module_text("MuteAdSource.Fps"), kMinFps, kMaxFps, 1);
	obs_properties_add_bool(props, kKeyTransparent, obs_module_text("MuteAdSource.Transparent"));
	obs_properties_add_text(props, kKeyCustomCss, obs_module_text("MuteAdSource.CustomCss"), OBS_TEXT_MULTILINE);
	obs_properties_add_bool(props, kKeyBlockAds, obs_module_text("MuteAdSource.BlockAds"));

	obs_property_t *sleep = obs_properties_add_list(props, kKeySleepMode, obs_module_text("MuteAdSource.SleepMode"),
							OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Auto"), "auto");
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Always"), "always");
	obs_property_list_add_string(sleep, obs_module_text("MuteAdSource.SleepMode.Off"), "off");

	obs_properties_add_button2(props, kKeyInteractOpen, obs_module_text("MuteAdSource.InteractOpen"),
				   OnInteractOpenClicked, data);
	obs_properties_add_button2(props, kKeyReload, obs_module_text("MuteAdSource.Reload"), OnReloadClicked, data);

	obs_properties_t *filter_props = obs_properties_create();
	// The group owns its own property list; add the filter controls there.
	obs_property_t *variant = obs_properties_add_list(filter_props, kKeyVariant,
							  obs_module_text("MuteAdSource.Filter.Variant"),
							  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(variant, obs_module_text("MuteAdSource.Filter.Variant.Unified"), "unified");
	obs_property_list_add_string(variant, obs_module_text("MuteAdSource.Filter.Variant.Standard"), "standard");
	obs_property_list_add_string(variant, obs_module_text("MuteAdSource.Filter.Variant.Classic"), "classic");
	obs_properties_add_bool(filter_props, kKeyEasyList, obs_module_text("MuteAdSource.Filter.EasyList"));
	obs_properties_add_bool(filter_props, kKeyEasyPrivacy, obs_module_text("MuteAdSource.Filter.EasyPrivacy"));
	obs_properties_add_bool(filter_props, kKeyBadware, obs_module_text("MuteAdSource.Filter.Badware"));
	obs_properties_add_bool(filter_props, kKeyPopupBlock, obs_module_text("MuteAdSource.Filter.PopupBlock"));
	obs_properties_add_bool(filter_props, kKeyCosmetic, obs_module_text("MuteAdSource.Filter.Cosmetic"));
	obs_properties_add_editable_list(filter_props, kKeyCustomUrls, obs_module_text("MuteAdSource.Filter.CustomUrls"),
					 OBS_EDITABLE_LIST_TYPE_STRINGS, nullptr, nullptr);
	obs_properties_add_editable_list(filter_props, kKeyCustomRules, obs_module_text("MuteAdSource.Filter.CustomRules"),
					 OBS_EDITABLE_LIST_TYPE_STRINGS, nullptr, nullptr);
	obs_properties_add_editable_list(filter_props, kKeyWhitelist, obs_module_text("MuteAdSource.Filter.Whitelist"),
					 OBS_EDITABLE_LIST_TYPE_STRINGS, nullptr, nullptr);
	obs_properties_add_button2(filter_props, kKeyUpdateFilters, obs_module_text("MuteAdSource.Filter.UpdateNow"),
				   OnUpdateFiltersClicked, data);

	obs_properties_add_group(props, "filter_group", obs_module_text("MuteAdSource.Filter.Group"), OBS_GROUP_NORMAL,
				 filter_props);

	obs_property_t *last_update = obs_properties_add_text(
		props, kKeyLastUpdateInfo, obs_module_text("MuteAdSource.Filter.LastUpdate"), OBS_TEXT_INFO);
	obs_property_text_set_info_type(last_update, OBS_TEXT_INFO_NORMAL);

	// Advanced (bottom): the only audio option. Off = shared environment (one memory set and
	// one shared login); On = isolated environment with its own Audio Service PID/mixer bar.
	obs_properties_add_bool(props, kKeyIsolatedAudio, obs_module_text("MuteAdSource.IsolatedAudio"));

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
