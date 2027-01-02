// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "webview-runtime.hpp"

#include "filter-service.hpp"

#include <dispatcherqueue.h>
#include <imm.h>
#include <windows.ui.composition.interop.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <windowsx.h>
#include <wrl.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/implements.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.UI.Composition.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <atomic>
#include <map>
#include <new>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace mutead {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace wuc = winrt::Windows::UI::Composition;
namespace wucd = winrt::Windows::UI::Composition::Desktop;

enum : UINT {
	WM_MUTEAD_TASK = WM_APP + 0x41,
	WM_MUTEAD_QUIT = WM_APP + 0x42,
	WM_MUTEAD_FOCUS_DELEGATE = WM_APP + 0x43,
	WM_MUTEAD_POPUP_CLOSE_NOW = WM_APP + 0x44,
};

constexpr wchar_t kHostWindowClass[] = L"MuteAdHostWindow";
constexpr wchar_t kTaskWindowClass[] = L"MuteAdTaskWindow";
constexpr wchar_t kInteractWindowClass[] = L"MuteAdInteractWindow";
constexpr UINT_PTR kDeferredMouseTimerId = 1;
constexpr UINT kDeferredMouseDelayMs = 80;
constexpr UINT_PTR kInteractionTimerId = 2;
constexpr UINT_PTR kPopupCloseTimerId = 3;
constexpr UINT_PTR kScriptletNavTimerId = 4;
constexpr UINT kScriptletNavTimeoutMs = 2000;
constexpr UINT kPopupCloseFallbackMs = 400;
constexpr uint64_t kBackspaceClickGuardMs = 150;
constexpr uint32_t kMaxRecoveriesPerWindow = 3;
constexpr uint64_t kRecoveryWindowMs = 60000;
constexpr uint64_t kInteractionWakeHoldMs = 8000;

// Browser switches: no first-run/background/sync/extension/translation/notification traffic,
// media may autoplay without a user gesture (required for OBS browser sources), and Edge's
// own popup blocker is disabled because MuteAd decides popups itself.
// Additional conservative background/memory savers (none affect login, media playback,
// transparency, input or IME): no crash reporter, no domain reliability / client-side
// phishing lookups, no component background pages, no hyperlink auditing pings, and no
// background apps after the last window closes.
constexpr wchar_t kBrowserArguments[] =
	L"--disable-features=msWebOOUI,msPdfOOUI,msSmartScreenProtection,Translate,msEdgeTranslate,"
	L"msEdgeSidebarV2,msEdgeCollections,msEdgeShoppingAssistant,msEdgeIdentityFRE,msUndersideButton "
	L"--disable-background-networking --disable-component-update --disable-sync --disable-extensions "
	L"--disable-default-apps --no-first-run --disable-notifications --disable-popup-blocking "
	L"--autoplay-policy=no-user-gesture-required --disable-breakpad --disable-domain-reliability "
	L"--disable-client-side-phishing-detection --disable-component-extensions-with-background-pages "
	L"--no-pings --disable-background-mode";

bool DeleteDirectoryTree(const std::wstring &path)
{
	DWORD attrs = GetFileAttributesW(path.c_str());
	if (attrs == INVALID_FILE_ATTRIBUTES)
		return true;
	if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
		SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
		return DeleteFileW(path.c_str()) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
	}
	std::wstring pattern = path + L"\\*";
	WIN32_FIND_DATAW entry{};
	HANDLE find = FindFirstFileW(pattern.c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE) {
		const DWORD error = GetLastError();
		if (error == ERROR_FILE_NOT_FOUND)
			return RemoveDirectoryW(path.c_str()) != 0 || GetLastError() == ERROR_PATH_NOT_FOUND;
		return false;
	}
	bool ok = true;
	do {
		if (wcscmp(entry.cFileName, L".") == 0 || wcscmp(entry.cFileName, L"..") == 0)
			continue;
		const std::wstring child = path + L"\\" + entry.cFileName;
		if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (!DeleteDirectoryTree(child))
				ok = false;
		} else {
			SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
			if (!DeleteFileW(child.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
				ok = false;
		}
	} while (FindNextFileW(find, &entry));
	FindClose(find);
	if (!ok)
		return false;
	return RemoveDirectoryW(path.c_str()) != 0 || GetLastError() == ERROR_PATH_NOT_FOUND;
}

bool DeleteWebView2UserDataFolders()
{
	bool ok = DeleteDirectoryTree(LocalAppDataMuteAd(L"WebView2"));
	const std::wstring parent = LocalAppDataMuteAd(L"");
	if (!parent.empty()) {
		WIN32_FIND_DATAW entry{};
		HANDLE find = FindFirstFileW((parent + L"\\WebView2-isolated-*").c_str(), &entry);
		if (find != INVALID_HANDLE_VALUE) {
			do {
				if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
					const std::wstring child = parent + L"\\" + entry.cFileName;
					if (!DeleteDirectoryTree(child))
						ok = false;
				}
			} while (FindNextFileW(find, &entry));
			FindClose(find);
		}
	}
	return ok;
}

bool StartsWithNoCase(const std::string &text, const char *prefix)
{
	const size_t length = strlen(prefix);
	if (text.size() < length)
		return false;
	for (size_t i = 0; i < length; ++i) {
		const unsigned char a = static_cast<unsigned char>(text[i]);
		const unsigned char b = static_cast<unsigned char>(prefix[i]);
		const unsigned char la = (a >= 'A' && a <= 'Z') ? static_cast<unsigned char>(a + 32) : a;
		const unsigned char lb = (b >= 'A' && b <= 'Z') ? static_cast<unsigned char>(b + 32) : b;
		if (la != lb)
			return false;
	}
	return true;
}

bool IsHttpLikeUrl(const std::string &url)
{
	return StartsWithNoCase(url, "http://") || StartsWithNoCase(url, "https://");
}

bool StartsWithNoCaseWide(const wchar_t *text, const wchar_t *lowercase_prefix)
{
	if (!text || !lowercase_prefix)
		return false;
	for (size_t i = 0; lowercase_prefix[i]; ++i) {
		wchar_t c = text[i];
		if (!c)
			return false;
		if (c >= L'A' && c <= L'Z')
			c = static_cast<wchar_t>(c - L'A' + L'a');
		if (c != lowercase_prefix[i])
			return false;
	}
	return true;
}

// Scheme check directly on the UTF-16 URI so non-network resources never allocate UTF-8.
bool IsNetworkUrlWide(const wchar_t *url)
{
	return StartsWithNoCaseWide(url, L"http://") || StartsWithNoCaseWide(url, L"https://") ||
	       StartsWithNoCaseWide(url, L"ws://") || StartsWithNoCaseWide(url, L"wss://");
}

bool WideEqualsAscii(const wchar_t *text, const char *ascii)
{
	if (!text || !ascii)
		return false;
	for (size_t i = 0; ascii[i]; ++i) {
		if (text[i] != static_cast<wchar_t>(static_cast<unsigned char>(ascii[i])))
			return false;
	}
	return text[strlen(ascii)] == L'\0';
}

bool IsNavigableUrl(const std::string &url)
{
	return IsHttpLikeUrl(url) || StartsWithNoCase(url, "file://") || StartsWithNoCase(url, "about:blank");
}

// Host windows must be at least the physical pixel size of the source. With per-monitor DPI
// scaling (125%/150%) a smaller window would make WGC frames smaller than the target size,
// so scale by the window/system DPI and never shrink below the requested pixel count.
uint32_t PhysicalWindowSize(HWND hwnd, uint32_t pixels)
{
	UINT dpi = 0;
	if (hwnd)
		dpi = GetDpiForWindow(hwnd);
	if (dpi == 0)
		dpi = GetDpiForSystem();
	if (dpi == 0)
		dpi = 96;
	if (dpi <= 96)
		return pixels;
	const uint64_t scaled = (static_cast<uint64_t>(pixels) * dpi + 95) / 96;
	return static_cast<uint32_t>(std::min<uint64_t>(scaled, 0x7fffffffu));
}

// Must match the request-type strings recognized by adblock-rust's Request::new
// (main_frame, sub_frame, stylesheet, script, image, font, xmlhttprequest, media,
// websocket, ping, csp_report, object, other).
const char *ResourceTypeForContext(COREWEBVIEW2_WEB_RESOURCE_CONTEXT context, bool main_frame_document)
{
	switch (context) {
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT:
		return main_frame_document ? "main_frame" : "sub_frame";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_STYLESHEET:
		return "stylesheet";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE:
		return "image";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_MEDIA:
		return "media";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FONT:
		return "font";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_SCRIPT:
		return "script";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_XML_HTTP_REQUEST:
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FETCH:
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_EVENT_SOURCE:
		return "xmlhttprequest";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_WEBSOCKET:
		return "websocket";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_PING:
		return "ping";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_CSP_VIOLATION_REPORT:
		return "csp_report";
	default:
		return "other";
	}
}

std::string UrlWithoutFragmentOrQuery(const std::string &url)
{
	std::string out = url;
	const size_t hash = out.find('#');
	if (hash != std::string::npos)
		out.resize(hash);
	return out;
}

bool IsSameDocumentUrl(const std::string &a, const std::string &b)
{
	if (a.empty() || b.empty())
		return false;
	return _stricmp(UrlWithoutFragmentOrQuery(a).c_str(), UrlWithoutFragmentOrQuery(b).c_str()) == 0;
}

std::string HostFromUrlForLog(const std::string &url)
{
	const size_t scheme = url.find("://");
	if (scheme == std::string::npos)
		return "(none)";
	size_t start = scheme + 3;
	const size_t at = url.find('@', start);
	if (at != std::string::npos && at < url.find_first_of("/?#", start))
		start = at + 1;
	size_t end = url.find_first_of("/?#", start);
	if (end == std::string::npos)
		end = url.size();
	std::string host = url.substr(start, end - start);
	const size_t colon = host.rfind(':');
	if (colon != std::string::npos && host.find(']') == std::string::npos)
		host.resize(colon);
	return host.empty() ? "(none)" : host;
}

int Base64Value(char c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;
	if (c >= '0' && c <= '9')
		return c - '0' + 52;
	if (c == '+')
		return 62;
	if (c == '/')
		return 63;
	return -1;
}

bool Base64Decode(const std::string &input, std::string &out)
{
	out.clear();
	out.reserve((input.size() * 3) / 4);
	uint32_t acc = 0;
	int bits = 0;
	for (char c : input) {
		if (c == '=' || c == ' ' || c == '\r' || c == '\n' || c == '\t')
			continue;
		const int value = Base64Value(c);
		if (value < 0)
			return false;
		acc = (acc << 6) | static_cast<uint32_t>(value);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out.push_back(static_cast<char>((acc >> bits) & 0xFF));
		}
	}
	return true;
}

bool IsNaverChzzkAdDiagnosticUrl(const std::string &url)
{
	std::string lower = url;
	for (char &c : lower)
		c = static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
	static const char *const kAdKeywords[] = {
		"veta", "gfp", "glad", "/vas", "vas_", "adfit", "pagead", "doubleclick", "googlesyndication",
		"/ads/", "ads.", "banner", "preroll", "midroll", "vast", "vmap",
	};
	for (const char *keyword : kAdKeywords) {
		if (lower.find(keyword) != std::string::npos)
			return true;
	}
	const bool naver = lower.find("chzzk.naver.com") != std::string::npos ||
			   lower.find("naver.com") != std::string::npos;
	if (naver) {
		static const char *const kNaverAdKeywords[] = {"/ad", "ad_", "_ad", "advert"};
		for (const char *keyword : kNaverAdKeywords) {
			if (lower.find(keyword) != std::string::npos)
				return true;
		}
	}
	return false;
}

std::string HostPathSummary(const std::string &url)
{
	const size_t end = url.find_first_of("?#");
	std::string clean = end == std::string::npos ? url : url.substr(0, end);
	const size_t scheme = clean.find("://");
	if (scheme != std::string::npos) {
		const size_t host_start = scheme + 3;
		const size_t path = clean.find('/', host_start);
		clean = path == std::string::npos ? clean.substr(host_start)
						  : clean.substr(host_start, path - host_start) + clean.substr(path);
	}
	if (clean.size() > 110)
		clean.resize(110);
	return clean;
}

bool IsNoop200BlockableType(const char *type)
{
	if (!type)
		return false;
	return strcmp(type, "script") == 0 || strcmp(type, "stylesheet") == 0 || strcmp(type, "image") == 0 ||
	       strcmp(type, "xmlhttprequest") == 0 || strcmp(type, "ping") == 0 || strcmp(type, "other") == 0;
}

std::string NoopContentTypeFor(const char *type)
{
	if (!type)
		return "text/plain";
	if (strcmp(type, "script") == 0)
		return "application/javascript";
	if (strcmp(type, "stylesheet") == 0)
		return "text/css";
	if (strcmp(type, "image") == 0)
		return "image/gif";
	return "text/plain";
}

// Parses an adblock-rust redirect data URL (`data:<mime>;base64,<payload>`).
bool ParseDataUrl(const std::string &data_url, std::string &mime, std::string &body)
{
	if (data_url.rfind("data:", 0) != 0)
		return false;
	const size_t comma = data_url.find(',');
	if (comma == std::string::npos)
		return false;
	const std::string meta = data_url.substr(5, comma - 5);
	const bool is_base64 = meta.size() >= 7 && meta.compare(meta.size() - 7, 7, ";base64") == 0;
	mime = is_base64 ? meta.substr(0, meta.size() - 7) : meta;
	const size_t semi = mime.find(';');
	if (semi != std::string::npos)
		mime.resize(semi);
	if (mime.empty())
		mime = "text/plain";
	const std::string payload = data_url.substr(comma + 1);
	if (is_base64)
		return Base64Decode(payload, body);
	body = payload;
	return true;
}

std::wstring NavigableUrlOrBlank(const std::string &url)
{
	const std::string trimmed = TrimCopy(url);
	if (trimmed.empty())
		return L"about:blank";
	if (!IsNavigableUrl(trimmed)) {
		Log(LOG_WARNING, "지원하지 않는 URL 형식입니다(http/https/file만 허용): %s", trimmed.c_str());
		return L"about:blank";
	}
	return Utf8ToWide(trimmed);
}

struct PendingMouseEvent {
	int32_t x = 0;
	int32_t y = 0;
	uint32_t modifiers = 0;
	int32_t type = 0;
	bool mouse_up = false;
	uint32_t click_count = 0;
};

// Every WebView2 event registration is tracked so CloseController()/teardown can remove
// the handlers before the COM interfaces are released.
enum class EventKind : uint8_t {
	WebResourceRequested,
	NewWindowRequested,
	PermissionRequested,
	ProcessFailed,
	WebMessageReceived,
	NavigationStarting,
	NavigationCompleted,
	SourceChanged,
	HistoryChanged,
	DOMContentLoaded,
	IsDocumentPlayingAudioChanged,
};

struct EventTokenEntry {
	EventKind kind = EventKind::WebResourceRequested;
	EventRegistrationToken token{};
};

struct Session {
	uint64_t id = 0;
	std::shared_ptr<SessionShared> shared;
	std::shared_ptr<WgcCapture> capture;
	WebViewRuntime::WindowReadyCallback on_window_ready;

	// Host window (owned by the UI thread).
	HWND host_window = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t fps_limit = 30;

	// Track A/B interaction state (UI thread only).
	HWND popup_hwnd = nullptr;
	uint32_t popup_client_w = 0;
	uint32_t popup_client_h = 0;
	bool popup_active = false;
	bool popup_ready = false;
	uint64_t interaction_wake_until = 0;
	uint64_t last_backspace_tick = 0;
	std::vector<KeyInput> pressed_keys;
	bool mouse_left_down = false;
	bool mouse_middle_down = false;
	bool mouse_right_down = false;
	std::vector<PendingMouseEvent> pending_mouse;
	POINT last_mouse_point{0, 0};
	bool has_last_mouse_point = false;

	// Audio isolation / environment grouping. Empty `env_key` is the shared environment;
	// isolated sources get their own environment keyed by their persisted profile id.
	std::wstring env_key;
	bool isolated_audio = false;
	std::string audio_profile;
	uint64_t audio_playing_since = 0;

	// Cosmetic / custom CSS injection cache for the current document (avoids duplicate
	// ExecuteScript calls on DOMContentLoaded + NavigationCompleted + refresh).
	std::string cosmetic_url;
	uint64_t cosmetic_generation = UINT64_MAX;
	std::string cosmetic_script;
	std::string cosmetic_sent;
	std::string custom_css_sent;

	// Scriptlet (`##+js(...)`) injection state (document-created script registration).
	std::string scriptlet_url;
	std::string scriptlet_script;
	std::wstring scriptlet_script_id;
	uint64_t scriptlet_seq = 0;
	bool pending_initial_navigation = false;
	bool pending_navigation_reload = false;
	bool pending_navigation_ignore_cache = false;
	bool scriptlet_exec_check_sent = false;

	// Internal page media volume multiplier (0..100%). Registered as a document-created
	// userscript that multiplies HTMLMediaElement volume without reloading the page.
	int internal_volume = 100;
	std::wstring volume_script_id;
	uint64_t volume_seq = 0;

	// Desired/current state.
	std::string desired_url;
	std::string current_url;
	std::string custom_css;
	bool transparent = false;
	bool block_ads = true;
	bool stream_visible = true;
	bool stream_active = true;
	bool stream_showing = true;
	double rasterization_scale = 1.0;
	bool mouse_tracking = false;
	int last_sleep_target = -1;
	int last_sleep_visible = -1;
	int last_sleep_active = -1;
	int last_sleep_showing = -1;
	int last_sleep_mode = -1;
	SleepMode sleep_mode = SleepMode::Auto;

	// WebView2 / Windows.UI.Composition objects (visual tree is captured directly via
	// GraphicsCaptureItem::CreateFromVisual and passed to put_RootVisualTarget).
	ComPtr<ICoreWebView2Environment> env_ref;
	wuc::Compositor compositor{nullptr};
	wucd::DesktopWindowTarget dcomp_target{nullptr};
	wucd::DesktopWindowTarget popup_target{nullptr};
	wuc::ContainerVisual root_visual{nullptr};
	ComPtr<ICoreWebView2CompositionController> composition;
	ComPtr<ICoreWebView2Controller> controller;
	ComPtr<ICoreWebView2Controller2> controller2;
	ComPtr<ICoreWebView2> webview;
	ComPtr<ICoreWebView2_2> webview2;
	ComPtr<ICoreWebView2_3> webview3;
	ComPtr<ICoreWebView2_8> webview8;
	ComPtr<ICoreWebView2_19> webview19;
	ComPtr<ICoreWebView2_22> webview22;
	std::vector<EventTokenEntry> event_tokens;

	bool controller_ready = false;
	bool suspending = false;
	bool low_memory = false;

	// Recovery budget (per session, 3 attempts per 60 seconds).
	uint64_t recovery_window_start = 0;
	uint32_t recovery_attempts = 0;
	bool recovery_exhausted = false;
};

struct CdpKeyInfo {
	std::string key;
	std::string code;
	std::string text;
	int vk = 0;
	int location = 0;
	bool keypad = false;
};

bool HasNonAscii(const std::string &text)
{
	for (unsigned char c : text) {
		if (c >= 0x80)
			return true;
	}
	return false;
}

bool IsPrintableAsciiSingle(const std::string &text)
{
	return text.size() == 1 && static_cast<unsigned char>(text[0]) >= 0x20 &&
	       static_cast<unsigned char>(text[0]) < 0x7f;
}

int CdpModifiers(uint32_t modifiers)
{
	int result = 0;
	if (modifiers & interact_mod::kAlt)
		result |= 1;
	if (modifiers & interact_mod::kControl)
		result |= 2;
	if (modifiers & interact_mod::kCommand)
		result |= 4;
	if (modifiers & interact_mod::kShift)
		result |= 8;
	return result;
}

CdpKeyInfo DescribeKey(const KeyInput &input)
{
	CdpKeyInfo info;
	const uint32_t mods = input.modifiers;
	const bool ctrl_or_alt = (mods & (interact_mod::kControl | interact_mod::kAlt)) != 0;
	const bool printable = IsPrintableAsciiSingle(input.text);
	uint32_t vk = input.native_vkey & 0xFFu;
	const char ch = printable ? input.text[0] : '\0';

	if (vk == 0 && printable) {
		if (ch >= 'a' && ch <= 'z')
			vk = static_cast<uint32_t>('A' + (ch - 'a'));
		else if (ch >= 'A' && ch <= 'Z')
			vk = static_cast<uint32_t>(ch);
		else if (ch >= '0' && ch <= '9')
			vk = static_cast<uint32_t>(ch);
		else {
			static const char *chars = "`-=[]\\;',./";
			static const uint32_t keys[] = {0xC0, 0xBD, 0xBB, 0xDB, 0xDD, 0xDC, 0xBA, 0xDE, 0xBC, 0xBE, 0xBF};
			for (size_t i = 0; chars[i]; ++i) {
				if (ch == chars[i]) {
					vk = keys[i];
					break;
				}
			}
		}
		if (vk == 0 && ch == ' ')
			vk = 0x20;
	}
	info.vk = static_cast<int>(vk);

	if (vk >= 'A' && vk <= 'Z') {
		const char base = static_cast<char>('a' + (vk - 'A'));
		const char upper = static_cast<char>('A' + (vk - 'A'));
		info.code = std::string("Key") + upper;
		if (printable)
			info.key.assign(1, ch);
		else
			info.key.assign(1, (mods & interact_mod::kShift) ? upper : base);
		if (!ctrl_or_alt && !printable)
			info.text = (mods & interact_mod::kShift) ? std::string(1, upper) : std::string(1, base);
	} else if (vk >= '0' && vk <= '9') {
		const char digit = static_cast<char>('0' + (vk - '0'));
		info.code = std::string("Digit") + digit;
		info.key.assign(1, printable ? ch : digit);
		if (!ctrl_or_alt)
			info.text.assign(1, printable ? ch : digit);
	} else if (vk >= 0x60 && vk <= 0x69) {
		const char digit = static_cast<char>('0' + (vk - 0x60));
		info.code = std::string("Numpad") + digit;
		info.key.assign(1, digit);
		info.location = 3;
		info.keypad = true;
		if (!ctrl_or_alt)
			info.text.assign(1, digit);
	} else {
		switch (vk) {
		case 0x0D:
			info.key = "Enter";
			info.code = "Enter";
			if (!ctrl_or_alt)
				info.text = "\r";
			break;
		case 0x08:
			info.key = "Backspace";
			info.code = "Backspace";
			break;
		case 0x09:
			info.key = "Tab";
			info.code = "Tab";
			break;
		case 0x1B:
			info.key = "Escape";
			info.code = "Escape";
			break;
		case 0x20:
			info.key = " ";
			info.code = "Space";
			if (!ctrl_or_alt)
				info.text = " ";
			break;
		case 0x21:
			info.key = "PageUp";
			info.code = "PageUp";
			break;
		case 0x22:
			info.key = "PageDown";
			info.code = "PageDown";
			break;
		case 0x23:
			info.key = "End";
			info.code = "End";
			break;
		case 0x24:
			info.key = "Home";
			info.code = "Home";
			break;
		case 0x25:
			info.key = "ArrowLeft";
			info.code = "ArrowLeft";
			break;
		case 0x26:
			info.key = "ArrowUp";
			info.code = "ArrowUp";
			break;
		case 0x27:
			info.key = "ArrowRight";
			info.code = "ArrowRight";
			break;
		case 0x28:
			info.key = "ArrowDown";
			info.code = "ArrowDown";
			break;
		case 0x2D:
			info.key = "Insert";
			info.code = "Insert";
			break;
		case 0x2E:
			info.key = "Delete";
			info.code = "Delete";
			break;
		case 0x10:
			info.key = "Shift";
			info.code = "ShiftLeft";
			info.location = 1;
			break;
		case 0x11:
			info.key = "Control";
			info.code = "ControlLeft";
			info.location = 1;
			break;
		case 0x12:
			info.key = "Alt";
			info.code = "AltLeft";
			info.location = 1;
			break;
		case 0x5B:
			info.key = "Meta";
			info.code = "MetaLeft";
			info.location = 1;
			break;
		case 0x5C:
			info.key = "Meta";
			info.code = "MetaRight";
			info.location = 2;
			break;
		default: {
			if (vk >= 0x70 && vk <= 0x7B) {
				const int fn = static_cast<int>(vk - 0x70) + 1;
				info.key = "F" + std::to_string(fn);
				info.code = info.key;
				break;
			}
			struct OemKey {
				uint32_t vk;
				const char *key;
				const char *code;
			};
			static const OemKey oem[] = {
				{0xBA, ";", "Semicolon"}, {0xBB, "=", "Equal"},     {0xBC, ",", "Comma"},
				{0xBD, "-", "Minus"},     {0xBE, ".", "Period"},     {0xBF, "/", "Slash"},
				{0xC0, "`", "Backquote"}, {0xDB, "[", "BracketLeft"}, {0xDC, "\\", "Backslash"},
				{0xDD, "]", "BracketRight"}, {0xDE, "'", "Quote"},
			};
			bool matched = false;
			for (const auto &entry : oem) {
				if (entry.vk == vk) {
					info.code = entry.code;
					info.key = printable ? std::string(1, ch) : std::string(entry.key);
					if (!ctrl_or_alt)
						info.text = printable ? input.text : std::string(entry.key);
					matched = true;
					break;
				}
			}
			if (!matched) {
				if (printable) {
					info.key = input.text;
					info.code = "Unidentified";
					if (!ctrl_or_alt)
						info.text = input.text;
					if (info.vk == 0)
						info.vk = static_cast<int>(static_cast<unsigned char>(ch));
				} else {
					info.key = "Unidentified";
					info.code = "Unidentified";
				}
			}
			break;
		}
		}
	}

	if (ctrl_or_alt)
		info.text.clear();
	return info;
}

std::wstring BuildCdpKeyParams(const KeyInput &input, bool key_up, bool auto_repeat)
{
	const CdpKeyInfo info = DescribeKey(input);
	const bool has_text = !key_up && !info.text.empty();
	const char *type = key_up ? "keyUp" : (has_text ? "keyDown" : "rawKeyDown");
	std::wstring json = L"{\"type\":\"";
	json += Utf8ToWide(type);
	json += L"\",\"modifiers\":";
	json += std::to_wstring(CdpModifiers(input.modifiers));
	json += L",\"key\":\"";
	json += JsonEscapeWide(Utf8ToWide(info.key));
	json += L"\",\"code\":\"";
	json += JsonEscapeWide(Utf8ToWide(info.code));
	json += L"\",\"windowsVirtualKeyCode\":";
	json += std::to_wstring(info.vk);
	json += L",\"nativeVirtualKeyCode\":";
	json += std::to_wstring(info.vk);
	if (info.location != 0) {
		json += L",\"location\":";
		json += std::to_wstring(info.location);
	}
	if (info.keypad)
		json += L",\"isKeypad\":true";
	if (auto_repeat)
		json += L",\"autoRepeat\":true";
	if (has_text) {
		const std::wstring escaped = JsonEscapeWide(Utf8ToWide(info.text));
		json += L",\"text\":\"";
		json += escaped;
		json += L"\",\"unmodifiedText\":\"";
		json += escaped;
		json += L"\"";
	}
	json += L"}";
	return json;
}

} // namespace

struct WebViewRuntime::Impl {
	std::thread thread;
	HANDLE ready_event = nullptr;
	std::atomic<bool> started{false};
	std::atomic<bool> available{false};
	std::wstring browser_version;
	std::atomic<uint64_t> next_session_id{1};

	// One CoreWebView2Environment per environment key ("" = shared default profile,
	// otherwise an isolated per-source profile). Owned by the UI thread.
	struct EnvSlot {
		std::wstring key;
		std::wstring user_data_folder;
		ComPtr<ICoreWebView2Environment> environment;
		bool creating = false;
		uint32_t generation = 0;
		std::vector<uint64_t> waiters;
		uint64_t recovery_window_start = 0;
		uint32_t recovery_attempts = 0;
		uint64_t audio_owner = 0;
	};

	// Written by ThreadMain before `started` is published; read by other threads afterwards.
	HWND message_window = nullptr;

	struct HostContext {
		Impl *impl = nullptr;
		uint64_t session_id = 0;
	};
	struct PopupContext {
		Impl *impl = nullptr;
		uint64_t session_id = 0;
	};

	// UI thread only.
	bool com_initialized = false;
	winrt::Windows::System::DispatcherQueueController dispatcher_controller{nullptr};
	std::wstring user_data_folder;
	std::wstring realtime_hook_js;
	std::map<std::wstring, std::unique_ptr<EnvSlot>> envs;
	std::map<uint64_t, std::unique_ptr<Session>> sessions;
	int ad_diag_logs = 0;

	static LRESULT CALLBACK TaskWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_MUTEAD_TASK) {
			auto *task = reinterpret_cast<std::function<void()> *>(lparam);
			if (task) {
				(*task)();
				delete task;
			}
			return 0;
		}
		if (message == WM_MUTEAD_QUIT) {
			PostQuitMessage(0);
			return 0;
		}
		return DefWindowProcW(hwnd, message, wparam, lparam);
	}

	void ThreadMain();
	void StopThread();

	bool PostTask(std::function<void()> fn);

	Session *FindSession(uint64_t id)
	{
		auto it = sessions.find(id);
		return it == sessions.end() ? nullptr : it->second.get();
	}

	void CreateSessionUI(uint64_t id, uint32_t width, uint32_t height, uint32_t fps_limit, const std::string &url,
			     const std::shared_ptr<SessionShared> &shared, bool isolated_audio,
			     const std::string &audio_profile,
			     WebViewRuntime::WindowReadyCallback on_window_ready);
	void TeardownSession(Session &session);
	EnvSlot &GetEnv(const std::wstring &key);
	EnvSlot *FindEnv(const std::wstring &key);
	std::wstring EnvKeyFor(const std::string &profile) const;
	void EnsureEnvironment(uint64_t id);
	void BeginControllerCreation(uint64_t id);
	void RecomputeAudioOwners();
	void RecomputeAudioOwner(EnvSlot &slot);
	void CleanupUnusedEnvironments();
	void RestartSessionOnEnvironment(uint64_t id);
	void OnControllerCreated(uint64_t id, HRESULT result, ICoreWebView2CompositionController *composition);
	void CloseController(Session *session);
	void ApplySettings(Session *session);
	void ApplyBackgroundColor(Session *session);
	void RegisterEventHandlers(Session *session);
	void RemoveEventHandlers(Session *session);
	void OnWebResourceRequested(uint64_t id, ICoreWebView2WebResourceRequestedEventArgs *args);
	void OnNewWindowRequested(uint64_t id, ICoreWebView2NewWindowRequestedEventArgs *args);
	void OnProcessFailed(uint64_t id, ICoreWebView2ProcessFailedEventArgs *args);
	void RecoverSession(uint64_t id, COREWEBVIEW2_PROCESS_FAILED_KIND kind);
	void OnWebMessageReceived(uint64_t id, ICoreWebView2WebMessageReceivedEventArgs *args);
	void OnAudioPlayingChanged(uint64_t id);
	void OnNavigationStarting(uint64_t id, ICoreWebView2NavigationStartingEventArgs *args);
	void OnNavigationCompleted(uint64_t id, ICoreWebView2NavigationCompletedEventArgs *args);
	void OnSourceChanged(uint64_t id);
	void ApplyVolumeScript(Session *session);
	void InjectPageCss(uint64_t id, bool force = false);
	void UpdateScriptletForUrl(Session *session, const std::string &url, bool force = false);
	void RemoveScriptletScript(Session *session);
	void BeginInitialNavigationWithScriptlet(Session *session, const std::string &url, const std::string &script,
						 bool reload = false, bool ignore_cache = false);
	void CompletePendingNavigation(Session *session, uint64_t seq, const char *reason);
	void ReloadSession(Session *session, bool ignore_cache = false);
	void ReloadWebView(Session *session, bool ignore_cache);
	void VerifyScriptletExecution(Session *session);
	bool HandlePopupShortcut(const MSG &msg);
	void EvaluateSleep(Session *session);
	void ResetRecovery(Session *session);
	void UpdateBrowserProcessId();
	void ClearBrowsingDataUI(std::function<void(BrowsingDataClearResult)> callback);

	// Track A / Track B helpers (UI thread only).
	static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
	static LRESULT CALLBACK InteractWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
	void TouchInteraction(Session *session);
	void ArmWakeTimer(Session *session);
	POINT ToClientPoint(Session *session, int32_t x, int32_t y) const;
	uint32_t MouseVirtualKeys(Session *session, uint32_t modifiers, bool include_obs_buttons) const;
	void SendMouseClickNow(Session *session, const PendingMouseEvent &event);
	void FlushDeferredMouse(Session *session);
	void ReleaseInputs(Session *session, bool dispatch_key_up);
	void SendCdp(Session *session, const wchar_t *method, const std::wstring &json);
	void DispatchKeyDown(Session *session, const KeyInput &key, bool repeat);
	void DispatchKeyUp(Session *session, const KeyInput &key);
	void SendSafeCompositionEnd(Session *session, bool close_after);
	void OpenInteractWindow(Session *session);
	void RequestCloseInteractWindow(Session *session, bool close_after);
	void CloseInteractWindow(Session *session);
	void OnPopupResize(Session *session, bool force);
	void OnPopupFocusGained(Session *session);
	void OnPopupFocusLost(Session *session, HWND next_focus);
	void RestoreHostSurface(Session *session);
	void DestroyPopupWindowOnly(Session *session);
	void ApplyControllerHost(Session *session);
};

bool WebViewRuntime::Impl::PostTask(std::function<void()> fn)
{
	if (!started.load(std::memory_order_acquire))
		return false;
	HWND window = message_window;
	if (!window)
		return false;
	auto *task = new (std::nothrow) std::function<void()>(std::move(fn));
	if (!task)
		return false;
	if (!PostMessageW(window, WM_MUTEAD_TASK, 0, reinterpret_cast<LPARAM>(task))) {
		delete task;
		return false;
	}
	return true;
}

LRESULT CALLBACK WebViewRuntime::Impl::HostWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	HostContext *ctx = reinterpret_cast<HostContext *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	if (message == WM_NCCREATE) {
		auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
		ctx = static_cast<HostContext *>(cs ? cs->lpCreateParams : nullptr);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
	} else if (message == WM_NCDESTROY) {
		delete ctx;
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
		return DefWindowProcW(hwnd, message, wparam, lparam);
	}
	if (ctx && ctx->impl) {
		Session *session = ctx->impl->FindSession(ctx->session_id);
		if (session && message == WM_TIMER) {
			if (wparam == kDeferredMouseTimerId) {
				KillTimer(hwnd, kDeferredMouseTimerId);
				ctx->impl->FlushDeferredMouse(session);
				return 0;
			}
			if (wparam == kInteractionTimerId) {
				KillTimer(hwnd, kInteractionTimerId);
				const uint64_t now = GetTickCount64();
				if (session->interaction_wake_until <= now)
					session->interaction_wake_until = 0;
				ctx->impl->EvaluateSleep(session);
				ctx->impl->ArmWakeTimer(session);
				return 0;
			}
			if (wparam == kScriptletNavTimerId) {
				KillTimer(hwnd, kScriptletNavTimerId);
				if (session->pending_initial_navigation)
					ctx->impl->CompletePendingNavigation(session, session->scriptlet_seq, "timeout");
				return 0;
			}
		}
	}
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

LRESULT CALLBACK WebViewRuntime::Impl::InteractWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	PopupContext *ctx = reinterpret_cast<PopupContext *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	if (message == WM_NCCREATE) {
		auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
		ctx = static_cast<PopupContext *>(cs ? cs->lpCreateParams : nullptr);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
	} else if (message == WM_NCDESTROY) {
		delete ctx;
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
		return DefWindowProcW(hwnd, message, wparam, lparam);
	}

	Impl *impl = ctx ? ctx->impl : nullptr;
	Session *session = impl ? impl->FindSession(ctx->session_id) : nullptr;

	switch (message) {
	case WM_ERASEBKGND:
		return 1;
	case WM_GETMINMAXINFO: {
		auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
		if (info) {
			info->ptMinTrackSize.x = 240;
			info->ptMinTrackSize.y = 160;
		}
		return 0;
	}
	case WM_MOUSEMOVE:
	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
	case WM_LBUTTONDBLCLK:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK:
	case WM_MBUTTONDOWN:
	case WM_MBUTTONUP:
	case WM_MBUTTONDBLCLK:
	case WM_XBUTTONDOWN:
	case WM_XBUTTONUP:
	case WM_XBUTTONDBLCLK:
	case WM_MOUSEWHEEL:
	case WM_MOUSEHWHEEL:
	case WM_MOUSELEAVE: {
		if (!session || !session->popup_active || session->popup_hwnd != hwnd || !session->composition)
			return 0;
		auto popup_point = [&](LPARAM lp, bool screen_coords) -> POINT {
			POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
			if (screen_coords)
				ScreenToClient(hwnd, &pt);
			// RasterizationScale correction: our controller uses RasterizationScale 1.0,
			// but divide by the current scale so a future non-1.0 scale still maps client
			// pixels into WebView2 input coordinates correctly.
			const double scale = session->rasterization_scale > 0.0 ? session->rasterization_scale : 1.0;
			if (scale != 1.0) {
				pt.x = static_cast<LONG>(std::lround(static_cast<double>(pt.x) / scale));
				pt.y = static_cast<LONG>(std::lround(static_cast<double>(pt.y) / scale));
			}
			RECT client{};
			GetClientRect(hwnd, &client);
			const LONG max_x = std::max<LONG>(
				0, static_cast<LONG>(std::floor(static_cast<double>(client.right) / scale)) - 1);
			const LONG max_y = std::max<LONG>(
				0, static_cast<LONG>(std::floor(static_cast<double>(client.bottom) / scale)) - 1);
			pt.x = std::clamp<LONG>(pt.x, 0, max_x);
			pt.y = std::clamp<LONG>(pt.y, 0, max_y);
			return pt;
		};
		auto popup_modifiers = [&]() -> uint32_t {
			uint32_t mods = 0;
			if (GetKeyState(VK_SHIFT) & 0x8000)
				mods |= interact_mod::kShift;
			if (GetKeyState(VK_CONTROL) & 0x8000)
				mods |= interact_mod::kControl;
			if (GetKeyState(VK_MENU) & 0x8000)
				mods |= interact_mod::kAlt;
			return mods;
		};
		auto send_mouse = [&](COREWEBVIEW2_MOUSE_EVENT_KIND kind, POINT pt, UINT32 data) {
			impl->TouchInteraction(session);
			const uint32_t keys = impl->MouseVirtualKeys(session, popup_modifiers(), false);
			session->composition->SendMouseInput(
				kind, static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys), data, pt);
			session->last_mouse_point = pt;
			session->has_last_mouse_point = true;
		};
		auto any_button_down = [&]() {
			return session->mouse_left_down || session->mouse_middle_down || session->mouse_right_down;
		};

		switch (message) {
		case WM_MOUSEMOVE: {
			const POINT pt = popup_point(lparam, false);
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE, pt, 0);
			if (!session->mouse_tracking) {
				TRACKMOUSEEVENT tme{};
				tme.cbSize = sizeof(tme);
				tme.dwFlags = TME_LEAVE;
				tme.hwndTrack = hwnd;
				if (TrackMouseEvent(&tme))
					session->mouse_tracking = true;
			}
			return 0;
		}
		case WM_MOUSELEAVE: {
			session->mouse_tracking = false;
			const POINT pt = session->has_last_mouse_point ? session->last_mouse_point : POINT{0, 0};
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE, pt, 0);
			return 0;
		}
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
			SetFocus(hwnd);
			SetCapture(hwnd);
			session->mouse_left_down = true;
			send_mouse(message == WM_LBUTTONDBLCLK ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK
							       : COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN,
				   popup_point(lparam, false), 0);
			return 0;
		case WM_LBUTTONUP:
			session->mouse_left_down = false;
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP, popup_point(lparam, false), 0);
			if (!any_button_down())
				ReleaseCapture();
			return 0;
		case WM_RBUTTONDOWN:
		case WM_RBUTTONDBLCLK:
			SetFocus(hwnd);
			SetCapture(hwnd);
			session->mouse_right_down = true;
			send_mouse(message == WM_RBUTTONDBLCLK
					   ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK
					   : COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN,
				   popup_point(lparam, false), 0);
			return 0;
		case WM_RBUTTONUP:
			session->mouse_right_down = false;
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP, popup_point(lparam, false), 0);
			if (!any_button_down())
				ReleaseCapture();
			return 0;
		case WM_MBUTTONDOWN:
		case WM_MBUTTONDBLCLK:
			SetFocus(hwnd);
			SetCapture(hwnd);
			session->mouse_middle_down = true;
			send_mouse(message == WM_MBUTTONDBLCLK
					   ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK
					   : COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN,
				   popup_point(lparam, false), 0);
			return 0;
		case WM_MBUTTONUP:
			session->mouse_middle_down = false;
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP, popup_point(lparam, false), 0);
			if (!any_button_down())
				ReleaseCapture();
			return 0;
		case WM_XBUTTONDOWN:
		case WM_XBUTTONDBLCLK:
			SetFocus(hwnd);
			SetCapture(hwnd);
			send_mouse(message == WM_XBUTTONDBLCLK ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOUBLE_CLICK
							       : COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN,
				   popup_point(lparam, false), 0);
			return 0;
		case WM_XBUTTONUP:
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP, popup_point(lparam, false), 0);
			if (!any_button_down())
				ReleaseCapture();
			return 0;
		case WM_MOUSEWHEEL:
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL, popup_point(lparam, true),
				   static_cast<UINT32>(GET_WHEEL_DELTA_WPARAM(wparam)));
			return 0;
		case WM_MOUSEHWHEEL:
			send_mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL, popup_point(lparam, true),
				   static_cast<UINT32>(GET_WHEEL_DELTA_WPARAM(wparam)));
			return 0;
		default:
			break;
		}
		return 0;
	}
	case WM_SETFOCUS:
		// Never call MoveFocus synchronously from WM_SETFOCUS: WebView2 may still be in the
		// middle of its own focus handling. Defer one message-loop tick and re-check focus.
		PostMessageW(hwnd, WM_MUTEAD_FOCUS_DELEGATE, 0, 0);
		return 0;
	case WM_MUTEAD_FOCUS_DELEGATE:
		if (session && session->popup_active && session->popup_hwnd == hwnd && GetFocus() == hwnd)
			impl->OnPopupFocusGained(session);
		return 0;
	case WM_KILLFOCUS:
		if (session && session->popup_active && session->popup_hwnd == hwnd)
			impl->OnPopupFocusLost(session, reinterpret_cast<HWND>(wparam));
		return 0;
	case WM_SIZE:
		if (session && session->popup_active && session->popup_hwnd == hwnd) {
			// A minimized popup reports a 1x1 client rect; ignore it so WGC/OBS never
			// receive a 1x1 frame. Restoring forces a clean resize back to the real size.
			if (wparam == SIZE_MINIMIZED)
				return 0;
			impl->OnPopupResize(session, wparam == SIZE_RESTORED);
		}
		return 0;
	case WM_EXITSIZEMOVE:
		if (session && session->popup_active && session->popup_hwnd == hwnd)
			impl->OnPopupResize(session, true);
		return 0;
	case WM_CLOSE:
		if (session && session->popup_active && session->popup_hwnd == hwnd) {
			impl->RequestCloseInteractWindow(session, true);
			return 0;
		}
		break;
	case WM_TIMER:
		if (wparam == kPopupCloseTimerId) {
			KillTimer(hwnd, kPopupCloseTimerId);
			if (session && session->popup_active && session->popup_hwnd == hwnd)
				impl->CloseInteractWindow(session);
			else if (IsWindow(hwnd))
				DestroyWindow(hwnd);
			return 0;
		}
		break;
	case WM_MUTEAD_POPUP_CLOSE_NOW:
		KillTimer(hwnd, kPopupCloseTimerId);
		if (session && session->popup_active && session->popup_hwnd == hwnd)
			impl->CloseInteractWindow(session);
		else if (IsWindow(hwnd))
			DestroyWindow(hwnd);
		return 0;
	case WM_DESTROY:
		if (session && session->popup_hwnd == hwnd) {
			// Unexpected destruction (for example system shutdown): restore the offscreen host
			// surface on the next UI tick instead of leaving the controller parented to a dead HWND.
			session->popup_hwnd = nullptr;
			session->popup_active = false;
			session->popup_ready = false;
			const uint64_t id = ctx->session_id;
			impl->PostTask([impl, id] {
				Session *current = impl->FindSession(id);
				if (!current)
					return;
				impl->RestoreHostSurface(current);
				impl->TouchInteraction(current);
			});
		}
		return 0;
	default:
		break;
	}
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

bool WebViewRuntime::Impl::HandlePopupShortcut(const MSG &msg)
{
	// Track B interact window shortcuts: F5 / Ctrl+R reload the current page while the
	// native popup (and any child WebView2 window) has focus.
	if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN)
		return false;
	const bool is_f5 = msg.wParam == VK_F5;
	const bool is_ctrl_r = msg.wParam == 'R' && (GetKeyState(VK_CONTROL) & 0x8000) != 0;
	if (!is_f5 && !is_ctrl_r)
		return false;
	for (auto &entry : sessions) {
		Session *session = entry.second.get();
		if (!session || !session->popup_active || !session->popup_hwnd || !IsWindow(session->popup_hwnd))
			continue;
		if (msg.hwnd != session->popup_hwnd && !IsChild(session->popup_hwnd, msg.hwnd))
			continue;
		if (session->webview) {
			ReloadSession(session);
			Log(LOG_DEBUG, "MuteAd: 상호작용 창 단축키 새로고침 (%s)", is_f5 ? "F5" : "Ctrl+R");
		}
		return true;
	}
	return false;
}

void WebViewRuntime::Impl::ThreadMain()
{
	// STA: WebView2 controllers and the composition controller require an STA with a pump.
	com_initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
	// Windows.UI.Composition / GraphicsCaptureItem::CreateFromVisual need a DispatcherQueue
	// on this UI thread (also used by the WGC visual capture path).
	try {
		if (!winrt::Windows::System::DispatcherQueue::GetForCurrentThread()) {
			DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
			winrt::check_hresult(CreateDispatcherQueueController(
				options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController **>(
						 winrt::put_abi(dispatcher_controller))));
		}
	} catch (const winrt::hresult_error &e) {
		Log(LOG_WARNING, "MuteAd: DispatcherQueue 생성 실패 (%s)", HrString(e.code().value).c_str());
	}

	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW host_class{};
	host_class.cbSize = sizeof(host_class);
	host_class.lpfnWndProc = HostWndProc;
	host_class.hInstance = instance;
	host_class.lpszClassName = kHostWindowClass;
	RegisterClassExW(&host_class);

	WNDCLASSEXW interact_class{};
	interact_class.cbSize = sizeof(interact_class);
	interact_class.style = CS_HREDRAW | CS_VREDRAW;
	interact_class.lpfnWndProc = InteractWndProc;
	interact_class.hInstance = instance;
	interact_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	interact_class.lpszClassName = kInteractWindowClass;
	RegisterClassExW(&interact_class);

	WNDCLASSEXW task_class{};
	task_class.cbSize = sizeof(task_class);
	task_class.lpfnWndProc = TaskWndProc;
	task_class.hInstance = instance;
	task_class.lpszClassName = kTaskWindowClass;
	RegisterClassExW(&task_class);

	message_window = CreateWindowExW(0, kTaskWindowClass, L"MuteAd", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance,
					 nullptr);
	if (ready_event)
		SetEvent(ready_event);

	MSG msg{};
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		if (HandlePopupShortcut(msg))
			continue;
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	// WM_QUIT: tear down any session that was not explicitly destroyed.
	for (auto &entry : sessions)
		TeardownSession(*entry.second);
	sessions.clear();
	envs.clear();
	if (message_window) {
		DestroyWindow(message_window);
		message_window = nullptr;
	}
	dispatcher_controller = nullptr;
	if (com_initialized) {
		CoUninitialize();
		com_initialized = false;
	}
}

void WebViewRuntime::Impl::CreateSessionUI(uint64_t id, uint32_t width, uint32_t height, uint32_t fps_limit,
					   const std::string &url, const std::shared_ptr<SessionShared> &shared,
					   bool isolated_audio, const std::string &audio_profile,
					   WebViewRuntime::WindowReadyCallback on_window_ready)
{
	auto session = std::make_unique<Session>();
	session->id = id;
	session->shared = shared;
	session->on_window_ready = std::move(on_window_ready);
	session->width = std::max<uint32_t>(16, width);
	session->height = std::max<uint32_t>(16, height);
	session->fps_limit = fps_limit == 0 ? 60 : fps_limit;
	session->desired_url = url;
	if (session->shared)
		session->shared->SetCurrentUrl(url);
	session->custom_css.clear();
	session->stream_visible = true;
	session->isolated_audio = isolated_audio;
	session->audio_profile = audio_profile;
	session->env_key = isolated_audio ? EnvKeyFor(audio_profile) : std::wstring();

	// Host window: kept on the primary monitor at (0, 0) so DWM treats it as a visible,
	// composited window and WGC receives frames. It is hidden from the taskbar/Alt-Tab,
	// never activated, click-through (WS_EX_TRANSPARENT) and kept at the bottom of the
	// z-order (HWND_BOTTOM). It is always drawn fully opaque (no WS_EX_LAYERED / LWA_ALPHA):
	// a layered alpha of 1/255 made WGC capture a transparent/black window on Windows 11 /
	// Intel Iris Xe. Off-screen (-32000) and WS_EX_NOREDIRECTIONBITMAP are also avoided
	// because they produced black WGC frames.
	const DWORD ex_style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
	const int initial_w = static_cast<int>(PhysicalWindowSize(nullptr, session->width));
	const int initial_h = static_cast<int>(PhysicalWindowSize(nullptr, session->height));
	auto *host_ctx = new (std::nothrow) HostContext{this, id};
	if (!host_ctx)
		return;
	HWND host = CreateWindowExW(ex_style, kHostWindowClass, L"MuteAd", WS_POPUP, 0, 0, initial_w, initial_h,
				    nullptr, nullptr, GetModuleHandleW(nullptr), host_ctx);
	if (!host) {
		delete host_ctx;
		Log(LOG_ERROR, "MuteAd: 호스트 창 생성 실패 (%lu)", GetLastError());
		return;
	}
	session->host_window = host;
	const int physical_w = static_cast<int>(PhysicalWindowSize(host, session->width));
	const int physical_h = static_cast<int>(PhysicalWindowSize(host, session->height));
	SetWindowPos(host, HWND_BOTTOM, 0, 0, physical_w, physical_h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
	{
		RECT host_rect{};
		GetWindowRect(host, &host_rect);
		Log(LOG_INFO,
		    "MuteAd: 호스트 창 준비 (style=0x%08lX, exstyle=0x%08lX, pos=(%ld,%ld), size=%ldx%ld, alpha=255)",
		    static_cast<unsigned long>(GetWindowLongPtrW(host, GWL_STYLE)),
		    static_cast<unsigned long>(GetWindowLongPtrW(host, GWL_EXSTYLE)), host_rect.left, host_rect.top,
		    host_rect.right - host_rect.left, host_rect.bottom - host_rect.top);
	}

	// Windows.UI.Composition visual tree: the WebView2 CompositionController renders into
	// this container visual, and WGC captures the visual directly (CreateFromVisual), so
	// frames do not depend on host-window z-order or occlusion.
	try {
		session->compositor = wuc::Compositor();
		auto interop =
			session->compositor.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>();
		winrt::check_hresult(interop->CreateDesktopWindowTarget(
			host, FALSE,
			reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget **>(
				winrt::put_abi(session->dcomp_target))));
		session->root_visual = session->compositor.CreateContainerVisual();
		session->root_visual.Size(winrt::Windows::Foundation::Numerics::float2{
			static_cast<float>(session->width), static_cast<float>(session->height)});
		session->dcomp_target.Root(session->root_visual);
	} catch (const winrt::hresult_error &e) {
		Log(LOG_ERROR, "MuteAd: Windows.UI.Composition 초기화 실패 (%s)",
		    HrString(e.code().value).c_str());
		DestroyWindow(host);
		return;
	}

	// Preferred WGC path: capture the composition visual directly. Fall back to classic
	// window capture only if CreateFromVisual is unavailable/fails.
	session->capture = std::make_shared<WgcCapture>(fps_limit);
	bool capture_started = false;
	if (session->root_visual) {
		capture_started = session->capture->StartFromVisual(
			winrt::get_abi(session->root_visual), session->width, session->height);
		if (!capture_started)
			Log(LOG_WARNING, "MuteAd: WGC visual 캡처 시작 실패 — window 캡처로 대체합니다");
	}
	if (!capture_started && !session->capture->Start(host, session->width, session->height)) {
		Log(LOG_WARNING, "MuteAd: WGC 캡처 시작 실패 — 소스가 비어 있게 표시됩니다");
	}

	std::shared_ptr<WgcCapture> capture = session->capture;
	const uint64_t session_id = id;
	sessions[id] = std::move(session);

	// Call the callback stored on the session (the local parameter was moved into the
	// session above, so calling the moved-from local function would silently skip it and
	// leave slot->capture empty forever).
	Session *created = FindSession(id);
	if (created && created->on_window_ready)
		created->on_window_ready(session_id, host, capture);

	EnsureEnvironment(id);
}

void WebViewRuntime::Impl::TeardownSession(Session &session)
{
	// Required safe teardown order:
	//   (1) COM / D3D11 device  -> (2) Environment -> (3) Controller / Composition
	//   -> (4) WGC session / frame pool.
	// Step (1) is handled by the WGC object: it detaches frame delivery and releases the
	// D3D11 device/context/slot references it owns; the frame pool keeps its own device
	// reference alive until step (4), so the WebView2 objects can still be released in
	// between without touching a dead device.
	session.shared->capture_active.store(false);
	session.shared->audio_output_enabled.store(false);
	if (session.capture)
		session.capture->DetachAndReleaseDevice();

	// (2) Environment reference held by this session.
	session.env_ref.Reset();

	// Popup window (if any) must be gone before the controller is closed or the session erased.
	DestroyPopupWindowOnly(&session);
	KillTimer(session.host_window, kDeferredMouseTimerId);
	KillTimer(session.host_window, kInteractionTimerId);
	KillTimer(session.host_window, kScriptletNavTimerId);
	session.pending_initial_navigation = false;
	session.pending_navigation_reload = false;
	session.pending_navigation_ignore_cache = false;
	session.pending_mouse.clear();
	session.pressed_keys.clear();

	// (3) Controller / Composition.
	session.controller_ready = false;
	session.suspending = false;
	RemoveScriptletScript(&session);
	++session.scriptlet_seq;
	session.volume_script_id.clear();
	++session.volume_seq;
	RemoveEventHandlers(&session);
	if (session.composition)
		session.composition->put_RootVisualTarget(nullptr);
	if (session.controller)
		session.controller->Close();
	session.webview22.Reset();
	session.webview19.Reset();
	session.webview8.Reset();
	session.webview3.Reset();
	session.webview2.Reset();
	session.webview.Reset();
	session.controller2.Reset();
	session.controller.Reset();
	session.composition.Reset();
	session.popup_target = nullptr;
	session.root_visual = nullptr;
	session.dcomp_target = nullptr;
	session.compositor = nullptr;

	// (4) WGC session / frame pool (+ remaining WinRT references), then the host window.
	if (session.capture)
		session.capture->Stop();
	if (session.host_window) {
		DestroyWindow(session.host_window);
		session.host_window = nullptr;
	}
}

WebViewRuntime::Impl::EnvSlot &WebViewRuntime::Impl::GetEnv(const std::wstring &key)
{
	auto it = envs.find(key);
	if (it != envs.end())
		return *it->second;
	auto slot = std::make_unique<EnvSlot>();
	slot->key = key;
	slot->user_data_folder =
		key.empty() ? user_data_folder : user_data_folder + L"-isolated-" + key;
	EnvSlot &ref = *slot;
	envs[key] = std::move(slot);
	return ref;
}

WebViewRuntime::Impl::EnvSlot *WebViewRuntime::Impl::FindEnv(const std::wstring &key)
{
	auto it = envs.find(key);
	return it == envs.end() ? nullptr : it->second.get();
}

std::wstring WebViewRuntime::Impl::EnvKeyFor(const std::string &profile) const
{
	if (profile.empty())
		return L"default";
	return Utf8ToWide(profile);
}

void WebViewRuntime::Impl::EnsureEnvironment(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session)
		return;
	EnvSlot &slot = GetEnv(session->env_key);
	if (slot.environment) {
		BeginControllerCreation(id);
		return;
	}
	if (std::find(slot.waiters.begin(), slot.waiters.end(), id) == slot.waiters.end())
		slot.waiters.push_back(id);
	if (slot.creating)
		return;
	slot.creating = true;
	const uint32_t generation = ++slot.generation;
	const std::wstring key = slot.key;
	const std::wstring folder = slot.user_data_folder;
	if (!EnsureDirectory(folder))
		Log(LOG_WARNING, "MuteAd: WebView2 사용자 데이터 폴더를 만들지 못했습니다: %s",
		    WideToUtf8(folder).c_str());
	if (!key.empty())
		Log(LOG_INFO, "MuteAd: 독립 오디오 WebView2 환경 생성 (profile=%s)", WideToUtf8(key).c_str());

	ComPtr<CoreWebView2EnvironmentOptions> options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
	if (options) {
		options->put_AdditionalBrowserArguments(kBrowserArguments);
		options->put_AllowSingleSignOnUsingOSPrimaryAccount(FALSE);
		ComPtr<ICoreWebView2EnvironmentOptions6> options6;
		if (SUCCEEDED(options.As(&options6)))
			options6->put_AreBrowserExtensionsEnabled(FALSE);
	}

	auto handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
		[this, key, generation](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
			EnvSlot *current = FindEnv(key);
			if (!current || generation != current->generation)
				return S_OK; // stale completion after a browser-process recovery
			current->creating = false;
			if (FAILED(result) || !env) {
				Log(LOG_ERROR, "MuteAd: WebView2 환경 생성 실패 (%s)", HrString(result).c_str());
				current->waiters.clear();
				return S_OK;
			}
			current->environment = env;
			current->recovery_attempts = 0;
			current->recovery_window_start = 0;
			Log(LOG_INFO, "MuteAd: WebView2 환경 준비 완료 (profile=%s)",
			    key.empty() ? "shared" : WideToUtf8(key).c_str());
			std::vector<uint64_t> waiters;
			waiters.swap(current->waiters);
			for (uint64_t waiter : waiters) {
				if (FindSession(waiter))
					BeginControllerCreation(waiter);
			}
			return S_OK;
		});
	const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, folder.c_str(), options.Get(),
								    handler.Get());
	if (FAILED(hr)) {
		Log(LOG_ERROR, "MuteAd: CreateCoreWebView2EnvironmentWithOptions 실패 (%s)", HrString(hr).c_str());
		EnvSlot *current = FindEnv(key);
		if (current) {
			current->creating = false;
			current->waiters.clear();
		}
	}
}

void WebViewRuntime::Impl::BeginControllerCreation(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session || !session->host_window)
		return;
	if (session->composition)
		return;
	EnvSlot *slot = FindEnv(session->env_key);
	if (!slot || !slot->environment)
		return;
	ComPtr<ICoreWebView2Environment3> environment3;
	if (FAILED(slot->environment.As(&environment3)) || !environment3) {
		Log(LOG_ERROR, "MuteAd: ICoreWebView2Environment3를 사용할 수 없습니다 (WebView2 Runtime 업데이트 필요)");
		return;
	}
	// Keep a per-session environment reference so teardown can release it in the required order.
	session->env_ref = slot->environment;

	auto handler = Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
		[this, id](HRESULT result, ICoreWebView2CompositionController *composition) -> HRESULT {
			OnControllerCreated(id, result, composition);
			return S_OK;
		});
	const HRESULT hr =
		environment3->CreateCoreWebView2CompositionController(session->host_window, handler.Get());
	if (FAILED(hr))
		Log(LOG_ERROR, "MuteAd: CreateCoreWebView2CompositionController 호출 실패 (%s)", HrString(hr).c_str());
}

void WebViewRuntime::Impl::OnControllerCreated(uint64_t id, HRESULT result,
					      ICoreWebView2CompositionController *composition)
{
	Session *session = FindSession(id);
	if (!session)
		return;
	if (FAILED(result) || !composition) {
		Log(LOG_ERROR, "MuteAd: WebView2 컨트롤러 생성 실패 (%s)", HrString(result).c_str());
		session->env_ref.Reset();
		return;
	}
	session->composition = composition;
	session->composition.As(&session->controller);
	session->controller.As(&session->controller2);
	if (!session->controller || !session->controller2) {
		Log(LOG_ERROR, "MuteAd: ICoreWebView2Controller2를 얻지 못했습니다");
		CloseController(session);
		return;
	}

	session->controller_ready = false;
	session->suspending = false;
	session->controller->put_IsVisible(session->stream_visible ? TRUE : FALSE);
	RECT bounds{0, 0, static_cast<LONG>(session->width), static_cast<LONG>(session->height)};
	session->controller->put_Bounds(bounds);
	ComPtr<ICoreWebView2Controller3> controller3;
	if (SUCCEEDED(session->controller.As(&controller3)) && controller3) {
		controller3->put_RasterizationScale(1.0);
		session->rasterization_scale = 1.0;
		controller3->put_ShouldDetectMonitorScaleChanges(FALSE);
	}
	ApplyBackgroundColor(session);

	const HRESULT visual_hr =
		session->root_visual ? session->composition->put_RootVisualTarget(winrt::get_unknown(session->root_visual))
				     : E_POINTER;
	if (FAILED(visual_hr))
		Log(LOG_WARNING, "MuteAd: 루트 비주얼 연결 실패 (%s)", HrString(visual_hr).c_str());
	ApplyControllerHost(session);

	HRESULT hr = session->controller->get_CoreWebView2(session->webview.GetAddressOf());
	if (FAILED(hr) || !session->webview) {
		Log(LOG_ERROR, "MuteAd: ICoreWebView2를 얻지 못했습니다 (%s)", HrString(hr).c_str());
		CloseController(session);
		return;
	}
	session->webview.As(&session->webview3);
	session->webview.As(&session->webview8);
	session->webview.As(&session->webview19);
	session->webview.As(&session->webview22);

	ApplySettings(session);
	RegisterEventHandlers(session);
	UpdateBrowserProcessId();
	session->controller_ready = true;
	session->shared->page_loaded.store(false);
	RecomputeAudioOwners();
	// Register the page's scriptlets BEFORE the first Navigate and wait for WebView2's
	// AddScriptToExecuteOnDocumentCreated completion (with a short timeout fallback) so the
	// scriptlet always runs before any page script on the initial document.
	ApplyVolumeScript(session);
	const std::string initial_script = FilterService::Instance().PageScriptForUrl(session->desired_url);
	if (initial_script.empty()) {
		UpdateScriptletForUrl(session, session->desired_url, true);
		session->webview->Navigate(NavigableUrlOrBlank(session->desired_url).c_str());
	} else {
		BeginInitialNavigationWithScriptlet(session, session->desired_url, initial_script);
	}
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::CloseController(Session *session)
{
	session->controller_ready = false;
	session->suspending = false;
	session->pressed_keys.clear();
	session->pending_mouse.clear();
	session->mouse_left_down = false;
	session->mouse_middle_down = false;
	session->mouse_right_down = false;
	RemoveScriptletScript(session);
	++session->scriptlet_seq;
	RemoveEventHandlers(session);
	if (session->composition)
		session->composition->put_RootVisualTarget(nullptr);
	if (session->controller)
		session->controller->Close();
	session->webview22.Reset();
	session->webview19.Reset();
	session->webview8.Reset();
	session->webview3.Reset();
	session->webview2.Reset();
	session->webview.Reset();
	session->controller2.Reset();
	session->controller.Reset();
	session->composition.Reset();
	session->env_ref.Reset();
	session->low_memory = false;
	session->suspending = false;
	session->cosmetic_url.clear();
	session->cosmetic_generation = UINT64_MAX;
	session->cosmetic_script.clear();
	session->cosmetic_sent.clear();
	session->custom_css_sent.clear();
	session->scriptlet_url.clear();
	session->scriptlet_script.clear();
	session->scriptlet_script_id.clear();
	session->volume_script_id.clear();
	++session->volume_seq;
	session->pending_initial_navigation = false;
	session->pending_navigation_reload = false;
	session->pending_navigation_ignore_cache = false;
	session->scriptlet_exec_check_sent = false;
	if (session->shared) {
		session->shared->page_loaded.store(false);
		session->shared->audio_playing.store(false);
		session->shared->audio_output_enabled.store(false);
		session->shared->ws_connections.store(0);
		session->shared->es_connections.store(0);
		session->shared->suspended.store(false);
	}
}

void WebViewRuntime::Impl::ApplyBackgroundColor(Session *session)
{
	if (!session->controller2)
		return;
	COREWEBVIEW2_COLOR color{};
	color.A = session->transparent ? 0 : 255;
	color.R = 255;
	color.G = 255;
	color.B = 255;
	session->controller2->put_DefaultBackgroundColor(color);
}

void WebViewRuntime::Impl::ApplySettings(Session *session)
{
	ComPtr<ICoreWebView2Settings> settings;
	if (FAILED(session->webview->get_Settings(settings.GetAddressOf())) || !settings)
		return;

	// Security/privacy baseline: no host objects, typed web messages only, no context menus,
	// no DevTools, no status bar/zoom/error pages/dialogs, no accelerator keys, autofill,
	// password save, pinch/swipe navigation, SmartScreen reputation checks or non-client UI.
	settings->put_AreHostObjectsAllowed(FALSE);
	settings->put_IsWebMessageEnabled(TRUE);
	settings->put_AreDefaultContextMenusEnabled(FALSE);
	settings->put_AreDevToolsEnabled(FALSE);
	settings->put_IsStatusBarEnabled(FALSE);
	settings->put_IsZoomControlEnabled(FALSE);
	settings->put_IsBuiltInErrorPageEnabled(FALSE);
	settings->put_AreDefaultScriptDialogsEnabled(FALSE);

	ComPtr<ICoreWebView2Settings3> settings3;
	if (SUCCEEDED(settings.As(&settings3)))
		settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
	ComPtr<ICoreWebView2Settings4> settings4;
	if (SUCCEEDED(settings.As(&settings4))) {
		settings4->put_IsPasswordAutosaveEnabled(FALSE);
		settings4->put_IsGeneralAutofillEnabled(FALSE);
	}
	ComPtr<ICoreWebView2Settings5> settings5;
	if (SUCCEEDED(settings.As(&settings5)))
		settings5->put_IsPinchZoomEnabled(FALSE);
	ComPtr<ICoreWebView2Settings6> settings6;
	if (SUCCEEDED(settings.As(&settings6)))
		settings6->put_IsSwipeNavigationEnabled(FALSE);
	ComPtr<ICoreWebView2Settings8> settings8;
	if (SUCCEEDED(settings.As(&settings8)))
		settings8->put_IsReputationCheckingRequired(FALSE);
	ComPtr<ICoreWebView2Settings9> settings9;
	if (SUCCEEDED(settings.As(&settings9)))
		settings9->put_IsNonClientRegionSupportEnabled(FALSE);
}

void WebViewRuntime::Impl::RegisterEventHandlers(Session *session)
{
	ICoreWebView2 *webview = session->webview.Get();
	if (!webview)
		return;
	const uint64_t id = session->id;
	session->event_tokens.clear();
	auto remember = [session](EventKind kind, EventRegistrationToken token) {
		session->event_tokens.push_back(EventTokenEntry{kind, token});
	};

	// Network-stage ad blocking only (WebResourceRequested), never page-script rewriting.
	// Prefer request source kinds (document + shared worker + service worker) when supported
	// so ads fetched through Service Workers are intercepted too.
	if (!session->webview22)
		session->webview.As(&session->webview22);
	bool source_kinds_ok = false;
	if (session->webview22) {
		const HRESULT filter_hr = session->webview22->AddWebResourceRequestedFilterWithRequestSourceKinds(
			L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL,
			COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL);
		source_kinds_ok = SUCCEEDED(filter_hr);
		if (!source_kinds_ok)
			Log(LOG_DEBUG, "MuteAd: 요청 소스 종류 필터 등록 실패 (%s), 기본 필터로 대체", HrString(filter_hr).c_str());
	}
	if (!source_kinds_ok)
		webview->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_WebResourceRequested(
			    Callback<ICoreWebView2WebResourceRequestedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args)
					    -> HRESULT {
					    OnWebResourceRequested(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::WebResourceRequested, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_NewWindowRequested(
			    Callback<ICoreWebView2NewWindowRequestedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args)
					    -> HRESULT {
					    OnNewWindowRequested(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::NewWindowRequested, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_PermissionRequested(
			    Callback<ICoreWebView2PermissionRequestedEventHandler>(
				    [](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args)
					    -> HRESULT {
					    if (args)
						    args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::PermissionRequested, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_ProcessFailed(
			    Callback<ICoreWebView2ProcessFailedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args)
					    -> HRESULT {
					    OnProcessFailed(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::ProcessFailed, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_WebMessageReceived(
			    Callback<ICoreWebView2WebMessageReceivedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args)
					    -> HRESULT {
					    OnWebMessageReceived(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::WebMessageReceived, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_NavigationStarting(
			    Callback<ICoreWebView2NavigationStartingEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args)
					    -> HRESULT {
					    OnNavigationStarting(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::NavigationStarting, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_NavigationCompleted(
			    Callback<ICoreWebView2NavigationCompletedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args)
					    -> HRESULT {
					    OnNavigationCompleted(id, args);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::NavigationCompleted, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_SourceChanged(
			    Callback<ICoreWebView2SourceChangedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *) -> HRESULT {
					    OnSourceChanged(id);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::SourceChanged, token);
	}
	{
		EventRegistrationToken token{};
		if (SUCCEEDED(webview->add_HistoryChanged(
			    Callback<ICoreWebView2HistoryChangedEventHandler>(
				    [this, id](ICoreWebView2 *, IUnknown *) -> HRESULT {
					    OnSourceChanged(id);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::HistoryChanged, token);
	}

	ComPtr<ICoreWebView2_2> webview2;
	if (SUCCEEDED(webview->QueryInterface(IID_PPV_ARGS(webview2.GetAddressOf()))) && webview2) {
		session->webview2 = webview2;
		EventRegistrationToken token{};
		if (SUCCEEDED(webview2->add_DOMContentLoaded(
			    Callback<ICoreWebView2DOMContentLoadedEventHandler>(
				    [this, id](ICoreWebView2 *, ICoreWebView2DOMContentLoadedEventArgs *) -> HRESULT {
					    InjectPageCss(id);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::DOMContentLoaded, token);
	}

	if (session->webview8) {
		EventRegistrationToken token{};
		if (SUCCEEDED(session->webview8->add_IsDocumentPlayingAudioChanged(
			    Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
				    [this, id](ICoreWebView2 *, IUnknown *) -> HRESULT {
					    OnAudioPlayingChanged(id);
					    return S_OK;
				    })
				    .Get(),
			    &token)))
			remember(EventKind::IsDocumentPlayingAudioChanged, token);
	}

	// Read-only realtime counter hook, injected before any page script runs.
	if (!realtime_hook_js.empty()) {
		webview->AddScriptToExecuteOnDocumentCreated(
			realtime_hook_js.c_str(),
			Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
				[](HRESULT result, LPCWSTR) -> HRESULT {
					if (FAILED(result))
						Log(LOG_DEBUG, "MuteAd: 실시간 카운터 훅 주입 실패 (%s)",
						    HrString(result).c_str());
					return S_OK;
				})
				.Get());
	}
}

void WebViewRuntime::Impl::RemoveEventHandlers(Session *session)
{
	if (!session)
		return;
	// Remove in reverse registration order before the controller/interfaces are released.
	for (auto it = session->event_tokens.rbegin(); it != session->event_tokens.rend(); ++it) {
		const EventRegistrationToken token = it->token;
		switch (it->kind) {
		case EventKind::WebResourceRequested:
			if (session->webview)
				session->webview->remove_WebResourceRequested(token);
			break;
		case EventKind::NewWindowRequested:
			if (session->webview)
				session->webview->remove_NewWindowRequested(token);
			break;
		case EventKind::PermissionRequested:
			if (session->webview)
				session->webview->remove_PermissionRequested(token);
			break;
		case EventKind::ProcessFailed:
			if (session->webview)
				session->webview->remove_ProcessFailed(token);
			break;
		case EventKind::WebMessageReceived:
			if (session->webview)
				session->webview->remove_WebMessageReceived(token);
			break;
		case EventKind::NavigationStarting:
			if (session->webview)
				session->webview->remove_NavigationStarting(token);
			break;
		case EventKind::NavigationCompleted:
			if (session->webview)
				session->webview->remove_NavigationCompleted(token);
			break;
		case EventKind::SourceChanged:
			if (session->webview)
				session->webview->remove_SourceChanged(token);
			break;
		case EventKind::HistoryChanged:
			if (session->webview)
				session->webview->remove_HistoryChanged(token);
			break;
		case EventKind::DOMContentLoaded:
			if (session->webview2)
				session->webview2->remove_DOMContentLoaded(token);
			break;
		case EventKind::IsDocumentPlayingAudioChanged:
			if (session->webview8)
				session->webview8->remove_IsDocumentPlayingAudioChanged(token);
			break;
		}
	}
	session->event_tokens.clear();
}

void WebViewRuntime::Impl::OnWebResourceRequested(uint64_t id, ICoreWebView2WebResourceRequestedEventArgs *args)
{
	// Fully synchronous: no deferral, no await, returns immediately for allowed requests.
	Session *session = FindSession(id);
	if (!session || !args || !session->block_ads || !session->env_ref)
		return;

	ComPtr<ICoreWebView2WebResourceRequest> request;
	if (FAILED(args->get_Request(request.GetAddressOf())) || !request)
		return;
	CoTaskString uri;
	if (FAILED(request->get_Uri(&uri.value)) || !uri.value)
		return;
	if (!IsNetworkUrlWide(uri.value))
		return;
	std::string url = WideToUtf8(uri.value);
	if (url.empty())
		return;

	COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_OTHER;
	args->get_ResourceContext(&context);
	// Distinguish the top-level document (main_frame) from iframe documents (sub_frame) so
	// $document and $subdocument rules are applied accurately.
	const bool main_frame_document =
		context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT &&
		(IsSameDocumentUrl(url, session->current_url) || IsSameDocumentUrl(url, session->desired_url));
	const char *type = ResourceTypeForContext(context, main_frame_document);

	// Avoid allocating a UTF-8 method string for the overwhelmingly common GET case.
	std::string method_holder;
	const char *method_text = "GET";
	CoTaskString method;
	if (SUCCEEDED(request->get_Method(&method.value)) && method.value && !WideEqualsAscii(method.value, "GET")) {
		method_holder = WideToUtf8(method.value);
		if (!method_holder.empty())
			method_text = method_holder.c_str();
	}

	// Origin/source URL: main-frame navigations are their own source. For subresources,
	// iframe documents and Service Worker requests, prefer the real Referer header when it
	// is present and HTTP(S) (improves third-party detection for iframes/frames), and fall
	// back to the top-level document URL. Referer can be omitted by page referrer policy,
	// so it is an optional enhancement rather than a requirement; the fast synchronous path
	// is preserved.
	std::string source_url = main_frame_document ? url : session->current_url;
	if (!main_frame_document) {
		ComPtr<ICoreWebView2HttpRequestHeaders> headers;
		if (SUCCEEDED(request->get_Headers(headers.GetAddressOf())) && headers) {
			CoTaskString referer;
			if (SUCCEEDED(headers->GetHeader(L"Referer", &referer.value)) && referer.value) {
				const std::string candidate = WideToUtf8(referer.value);
				if (IsHttpLikeUrl(candidate))
					source_url = candidate;
			}
		}
	}

	FilterService &service = FilterService::Instance();
	const RequestDecision decision = service.ffi().CheckRequest(url, source_url, type, method_text);
	const bool naver_chzzk_page = url.find("chzzk.naver.com") != std::string::npos ||
				      url.find("naver.com") != std::string::npos;
	const bool diagnostic = IsNaverChzzkAdDiagnosticUrl(url) || (decision.blocked && naver_chzzk_page);
	if (!decision.blocked) {
		if (diagnostic && ad_diag_logs < 30) {
			++ad_diag_logs;
			Log(LOG_INFO, "MuteAd: [naver-ad-diag] %s %s [%s] source=%s -> pass", method_text,
			    HostPathSummary(url).c_str(), type, HostFromUrlForLog(source_url).c_str());
		}
		return;
	}

	auto make_stream = [](const std::string &body) -> IStream * {
		IStream *stream = SHCreateMemStream(body.empty() ? nullptr : reinterpret_cast<const BYTE *>(body.data()),
						    static_cast<UINT>(body.size()));
		if (!stream) {
			HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, body.empty() ? 1 : body.size());
			if (memory) {
				if (!body.empty()) {
					if (void *ptr = GlobalLock(memory)) {
						memcpy(ptr, body.data(), body.size());
						GlobalUnlock(memory);
					}
				}
				CreateStreamOnHGlobal(memory, TRUE, &stream);
			}
		}
		return stream;
	};
	auto put_200_response = [&](const std::string &mime, const std::string &body) -> bool {
		IStream *stream = make_stream(body);
		if (!stream)
			return false;
		const std::wstring headers =
			L"Content-Type: " + Utf8ToWide(mime) +
			L"\r\nAccess-Control-Allow-Origin: *\r\n"
			L"Cross-Origin-Resource-Policy: cross-origin\r\nCache-Control: no-store\r\n";
		ComPtr<ICoreWebView2WebResourceResponse> created;
		const HRESULT hr = session->env_ref->CreateWebResourceResponse(stream, 200, L"OK", headers.c_str(),
										created.GetAddressOf());
		stream->Release();
		if (SUCCEEDED(hr) && created) {
			args->put_Response(created.Get());
			return true;
		}
		return false;
	};

	ComPtr<ICoreWebView2WebResourceResponse> response;
	const char *mode = "block403";
	bool responded = false;
	if (!decision.redirect.empty()) {
		// adblock-rust resolved a $redirect/$redirect-rule resource to a data: URL (empty JS,
		// empty CSS, 1x1 GIF, ...). Return it as a 200 OK response instead of a 403 so
		// anti-adblock scripts see a plausible resource and retry loops are reduced.
		std::string mime;
		std::string body;
		if (ParseDataUrl(decision.redirect, mime, body) && put_200_response(mime, body)) {
			responded = true;
			mode = "redirect200";
		} else {
			Log(LOG_DEBUG, "MuteAd: redirect 리소스 해석 실패, 다른 응답으로 대체");
		}
	}
	if (!responded && IsNoop200BlockableType(type)) {
		// No $redirect resource matched: answer non-document ad requests with a harmless
		// 200 no-op body (empty JS/CSS, 1x1 GIF for images, empty text for XHR/ping) instead
		// of an easily detected 403. Top-level documents still receive 403.
		std::string body;
		if (strcmp(type, "image") == 0)
			Base64Decode("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7", body);
		if (put_200_response(NoopContentTypeFor(type), body)) {
			responded = true;
			mode = "noop200";
		}
	}
	if (!responded) {
		const HRESULT hr = session->env_ref->CreateWebResourceResponse(
			nullptr, 403, L"Blocked by MuteAd", L"Content-Type: text/plain\r\n", response.GetAddressOf());
		if (SUCCEEDED(hr) && response)
			args->put_Response(response.Get());
	}

	if (diagnostic && ad_diag_logs < 30) {
		++ad_diag_logs;
		Log(LOG_INFO, "MuteAd: [naver-ad-diag] %s %s [%s] source=%s -> %s", method_text,
		    HostPathSummary(url).c_str(), type, HostFromUrlForLog(source_url).c_str(), mode);
	}

	const uint64_t count = session->shared->blocked_requests.fetch_add(1, std::memory_order_relaxed) + 1;
	service.RecordBlockedRequest(url);
	// Formatting a log line on every blocked request costs more than the match itself; only
	// log the first few requests and periodic summaries.
	if (count <= 5 || count % 100 == 0)
		Log(LOG_DEBUG, "MuteAd: 차단 #%llu [%s,%s] %s", static_cast<unsigned long long>(count), type, mode,
		    url.c_str());
}

void WebViewRuntime::Impl::OnNewWindowRequested(uint64_t id, ICoreWebView2NewWindowRequestedEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args)
		return;

	CoTaskString uri;
	args->get_Uri(&uri.value);
	const std::string target = uri.value ? WideToUtf8(uri.value) : std::string();
	BOOL user_initiated = FALSE;
	args->get_IsUserInitiated(&user_initiated);

	// An in-app popup window is never created inside the OBS source. Requests that survive
	// the filter decision are handed to the user's default browser when they were triggered
	// by a user gesture; scripted popups are dropped.
	bool blocked = true;
	if (IsHttpLikeUrl(target)) {
		if (session->block_ads) {
			blocked = FilterService::Instance().ffi().ShouldBlockPopup(session->current_url, target,
										  user_initiated != FALSE);
		} else {
			blocked = user_initiated == FALSE;
		}
		if (!blocked && user_initiated == FALSE)
			blocked = true;
	}
	if (!blocked && uri.value)
		ShellExecuteW(nullptr, L"open", uri.value, nullptr, nullptr, SW_SHOWNORMAL);
	args->put_Handled(TRUE);
}

void WebViewRuntime::Impl::OnProcessFailed(uint64_t id, ICoreWebView2ProcessFailedEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args)
		return;
	COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;
	args->get_ProcessFailedKind(&kind);
	Log(LOG_WARNING, "MuteAd: WebView2 프로세스 실패 (kind=%d)", static_cast<int>(kind));
	if (session->recovery_exhausted) {
		Log(LOG_ERROR, "MuteAd: 자동 복구 한도에 도달해 추가 복구를 중단합니다. 새로고침을 시도하세요.");
		return;
	}
	// Never destroy/recreate controllers from inside a WebView2 event handler; defer.
	PostTask([this, id, kind] { RecoverSession(id, kind); });
}

void WebViewRuntime::Impl::ResetRecovery(Session *session)
{
	session->recovery_exhausted = false;
	session->recovery_attempts = 0;
	session->recovery_window_start = 0;
}

void WebViewRuntime::Impl::UpdateBrowserProcessId()
{
	// Each environment has its own browser process; store the PID on every session so
	// WASAPI process-loopback capture follows the right Audio Service instance.
	for (auto &entry : sessions) {
		Session *session = entry.second.get();
		if (!session || !session->webview || !session->shared)
			continue;
		UINT32 pid = 0;
		if (SUCCEEDED(session->webview->get_BrowserProcessId(&pid)) && pid != 0) {
			const uint32_t previous =
				session->shared->browser_pid.exchange(pid, std::memory_order_acq_rel);
			if (previous != pid) {
				Log(LOG_INFO, "MuteAd: WebView2 브라우저 프로세스 PID=%u (profile=%s)", pid,
				    session->env_key.empty() ? "shared" : WideToUtf8(session->env_key).c_str());
			}
		}
	}
}

void WebViewRuntime::Impl::RecomputeAudioOwner(EnvSlot &slot)
{
	// Exactly one source per WebView2 environment outputs audio. The current owner is
	// sticky while it is still playing audio (a brief notification sound from another
	// source must not steal the output). Only when the owner stops playing, closes or
	// disappears do we pick another playing source (most recent start first) or fall back
	// to the lowest active session id so audio is ready as soon as any page starts playing.
	uint64_t owner = 0;
	uint64_t owner_since = 0;
	uint64_t fallback = 0;
	bool keep_owner = false;
	for (auto &entry : sessions) {
		Session *session = entry.second.get();
		if (!session || !session->shared || session->env_key != slot.key || !session->controller_ready)
			continue;
		if (fallback == 0 || session->id < fallback)
			fallback = session->id;
		if (session->id == slot.audio_owner &&
		    session->shared->audio_playing.load(std::memory_order_relaxed)) {
			keep_owner = true;
		}
		if (!keep_owner && session->shared->audio_playing.load(std::memory_order_relaxed)) {
			if (owner == 0 || session->audio_playing_since > owner_since) {
				owner = session->id;
				owner_since = session->audio_playing_since;
			}
		}
	}
	if (keep_owner)
		owner = slot.audio_owner;
	else if (owner == 0)
		owner = fallback;
	if (owner != slot.audio_owner) {
		slot.audio_owner = owner;
		if (owner != 0) {
			Log(LOG_DEBUG, "MuteAd: 오디오 대표 소스 자동 선택 (session=%llu, profile=%s)",
			    static_cast<unsigned long long>(owner),
			    slot.key.empty() ? "shared" : WideToUtf8(slot.key).c_str());
		}
	}
	for (auto &entry : sessions) {
		Session *session = entry.second.get();
		if (!session || !session->shared || session->env_key != slot.key)
			continue;
		session->shared->audio_output_enabled.store(session->id == owner, std::memory_order_release);
	}
}

void WebViewRuntime::Impl::RecomputeAudioOwners()
{
	for (auto &entry : envs)
		RecomputeAudioOwner(*entry.second);
}

void WebViewRuntime::Impl::CleanupUnusedEnvironments()
{
	for (auto it = envs.begin(); it != envs.end();) {
		EnvSlot &slot = *it->second;
		if (slot.key.empty()) {
			++it; // the shared default environment stays alive for the process lifetime
			continue;
		}
		bool in_use = false;
		for (const auto &entry : sessions) {
			if (entry.second && entry.second->env_key == slot.key) {
				in_use = true;
				break;
			}
		}
		if (in_use) {
			++it;
			continue;
		}
		// Invalidate pending callbacks and release the environment so the isolated browser
		// process can exit. The profile folder is kept so logins persist.
		++slot.generation;
		slot.environment.Reset();
		slot.creating = false;
		slot.waiters.clear();
		slot.audio_owner = 0;
		it = envs.erase(it);
	}
}

void WebViewRuntime::Impl::RecoverSession(uint64_t id, COREWEBVIEW2_PROCESS_FAILED_KIND kind)
{
	Session *session = FindSession(id);
	if (!session || !session->controller)
		return;
	const uint64_t now = GetTickCount64();

	if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
		// A browser process belongs to one environment: rebuild only that environment and
		// its controllers, bounded to 3 recoveries per 60 seconds.
		EnvSlot *slot = FindEnv(session->env_key);
		if (!slot)
			return;
		if (slot->recovery_window_start == 0 || now - slot->recovery_window_start > kRecoveryWindowMs) {
			slot->recovery_window_start = now;
			slot->recovery_attempts = 0;
		}
		if (slot->recovery_attempts >= kMaxRecoveriesPerWindow) {
			Log(LOG_ERROR, "MuteAd: 브라우저 프로세스 복구 상한(3회/60초) 도달 — 자동 복구를 중단합니다.");
			return;
		}
		++slot->recovery_attempts;
		session->shared->recoveries.fetch_add(1);

		const std::wstring env_key = session->env_key;
		std::vector<uint64_t> ids;
		ids.reserve(sessions.size());
		for (const auto &entry : sessions) {
			Session *target = entry.second.get();
			if (target && target->env_key == env_key)
				ids.push_back(entry.first);
		}

		// Invalidate any in-flight environment creation from the dead browser process.
		++slot->generation;
		slot->environment.Reset();
		slot->creating = false;
		slot->waiters.clear();
		for (uint64_t other : ids) {
			Session *target = FindSession(other);
			if (!target)
				continue;
			CloseController(target);
			EnsureEnvironment(other);
		}
		RecomputeAudioOwners();
		return;
	}

	// Renderer / utility / GPU process failures: the browser process is still alive, so a
	// plain reload of the affected WebView recovers it without losing the page URL.
	if (session->recovery_window_start == 0 || now - session->recovery_window_start > kRecoveryWindowMs) {
		session->recovery_window_start = now;
		session->recovery_attempts = 0;
	}
	if (session->recovery_attempts >= kMaxRecoveriesPerWindow) {
		session->recovery_exhausted = true;
		Log(LOG_ERROR, "MuteAd: 렌더러 복구 상한(3회/60초) 도달 — 자동 복구를 중단합니다.");
		return;
	}
	++session->recovery_attempts;
	session->shared->recoveries.fetch_add(1);
	Log(LOG_WARNING, "MuteAd: WebView2 자동 복구 %u/3 — 페이지를 새로고침합니다", session->recovery_attempts);
	if (session->webview)
		session->webview->Reload();
}

void WebViewRuntime::Impl::OnWebMessageReceived(uint64_t id, ICoreWebView2WebMessageReceivedEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args)
		return;
	CoTaskString text;
	if (FAILED(args->TryGetWebMessageAsString(&text.value)) || !text.value)
		return;
	int ws = 0;
	int es = 0;
	if (!ParseRealtimeMessage(WideToUtf8(text.value), ws, es))
		return; // Typed protocol only: ignore anything that is not `mutead:realtime`.
	session->shared->ws_connections.store(ws);
	session->shared->es_connections.store(es);
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::OnAudioPlayingChanged(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session || !session->webview8)
		return;
	BOOL playing = FALSE;
	if (SUCCEEDED(session->webview8->get_IsDocumentPlayingAudio(&playing))) {
		const bool now_playing = playing != FALSE;
		const bool was_playing = session->shared->audio_playing.exchange(now_playing, std::memory_order_acq_rel);
		if (now_playing) {
			if (!was_playing)
				session->audio_playing_since = GetTickCount64();
		} else {
			session->audio_playing_since = 0;
		}
		RecomputeAudioOwners();
		EvaluateSleep(session);
	}
}

void WebViewRuntime::Impl::OnNavigationStarting(uint64_t id, ICoreWebView2NavigationStartingEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args)
		return;
	CoTaskString uri;
	if (SUCCEEDED(args->get_Uri(&uri.value)) && uri.value)
		session->current_url = WideToUtf8(uri.value);
	else
		session->current_url.clear();
	if (session->shared)
		session->shared->SetCurrentUrl(session->current_url);
	session->shared->page_loaded.store(false);
	session->shared->ws_connections.store(0);
	session->shared->es_connections.store(0);
	session->shared->audio_playing.store(false);
	session->audio_playing_since = 0;
	session->cosmetic_url.clear();
	session->cosmetic_generation = UINT64_MAX;
	session->cosmetic_script.clear();
	session->cosmetic_sent.clear();
	session->custom_css_sent.clear();
	session->scriptlet_exec_check_sent = false;
	UpdateScriptletForUrl(session, session->current_url);
	RecomputeAudioOwners();
}

void WebViewRuntime::Impl::OnNavigationCompleted(uint64_t id, ICoreWebView2NavigationCompletedEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args)
		return;
	BOOL success = FALSE;
	args->get_IsSuccess(&success);
	session->shared->page_loaded.store(success != FALSE);
	if (success)
		ResetRecovery(session);
	if (session->shared)
		session->shared->SetCurrentUrl(session->current_url);
	UpdateScriptletForUrl(session, session->current_url);
	InjectPageCss(id);
	VerifyScriptletExecution(session);
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::OnSourceChanged(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session || !session->webview)
		return;
	CoTaskString uri;
	if (SUCCEEDED(session->webview->get_Source(&uri.value)) && uri.value) {
		session->current_url = WideToUtf8(uri.value);
		if (session->shared)
			session->shared->SetCurrentUrl(session->current_url);
	}
}

void WebViewRuntime::Impl::ApplyVolumeScript(Session *session)
{
	if (!session || !session->webview)
		return;
	const int percent = std::max(0, std::min(100, session->internal_volume));
	char factor[32];
	snprintf(factor, sizeof(factor), "%.4f", static_cast<double>(percent) / 100.0);
	std::wstring script = L"(function(){window.__muteadVolume = ";
	script += Utf8ToWide(std::string(factor));
	script += LR"(;
if (!window.__muteadVolumeHookInstalled) {
  try { Object.defineProperty(window, '__muteadVolumeHookInstalled', { value: true, enumerable: false, configurable: false, writable: false }); } catch (e) { try { window.__muteadVolumeHookInstalled = true; } catch (e2) {} }
  var desc = null;
  try { desc = Object.getOwnPropertyDescriptor(HTMLMediaElement.prototype, 'volume'); } catch (e) {}
  var baseVolumes = new WeakMap();
  function currentFactor() { var f = window.__muteadVolume; return (typeof f === 'number' && isFinite(f)) ? Math.max(0, Math.min(1, f)) : 1; }
  function applyElement(el) {
    try {
      var base = baseVolumes.has(el) ? baseVolumes.get(el) : 1;
      var value = Math.max(0, Math.min(1, base * currentFactor()));
      if (desc && desc.set) { desc.set.call(el, value); } else { el.volume = value; }
    } catch (e) {}
  }
  if (desc && desc.get && desc.set) {
    try {
      Object.defineProperty(HTMLMediaElement.prototype, 'volume', {
        configurable: true,
        enumerable: desc.enumerable,
        get: function () { try { return baseVolumes.has(this) ? baseVolumes.get(this) : desc.get.call(this); } catch (e) { return 1; } },
        set: function (v) {
          try {
            var n = Number(v);
            if (!isFinite(n)) { return; }
            n = Math.max(0, Math.min(1, n));
            baseVolumes.set(this, n);
            desc.set.call(this, Math.max(0, Math.min(1, n * currentFactor())));
          } catch (e) {}
        }
      });
    } catch (e) {}
  }
  window.__muteadApplyVolume = function () {
    try {
      var list = document.querySelectorAll('video,audio');
      for (var i = 0; i < list.length; i++) { applyElement(list[i]); }
    } catch (e) {}
  };
  try {
    var observer = new MutationObserver(function (mutations) {
      for (var m = 0; m < mutations.length; m++) {
        var added = mutations[m].addedNodes || [];
        for (var i = 0; i < added.length; i++) {
          var node = added[i];
          if (!node || node.nodeType !== 1) { continue; }
          if (node.tagName === 'VIDEO' || node.tagName === 'AUDIO') { applyElement(node); }
          if (node.querySelectorAll) {
            var nested = node.querySelectorAll('video,audio');
            for (var j = 0; j < nested.length; j++) { applyElement(nested[j]); }
          }
        }
      }
    });
    observer.observe(document.documentElement || document, { childList: true, subtree: true });
  } catch (e) {}
  document.addEventListener('play', function (e) { if (e.target && (e.target.tagName === 'VIDEO' || e.target.tagName === 'AUDIO')) { applyElement(e.target); } }, true);
  document.addEventListener('loadedmetadata', function (e) { if (e.target && (e.target.tagName === 'VIDEO' || e.target.tagName === 'AUDIO')) { applyElement(e.target); } }, true);
}
try { if (window.__muteadApplyVolume) { window.__muteadApplyVolume(); } } catch (e) {}
})();)";
	const uint64_t id = session->id;
	const uint64_t seq = ++session->volume_seq;
	const std::wstring previous_id = session->volume_script_id;
	session->volume_script_id.clear();
	if (!previous_id.empty())
		session->webview->RemoveScriptToExecuteOnDocumentCreated(previous_id.c_str());
	auto handler = Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
		[this, id, seq](HRESULT result, LPCWSTR script_id) -> HRESULT {
			Session *current = FindSession(id);
			if (!current || !current->webview)
				return S_OK;
			if (FAILED(result) || !script_id || !*script_id)
				return S_OK;
			if (seq != current->volume_seq) {
				current->webview->RemoveScriptToExecuteOnDocumentCreated(script_id);
				return S_OK;
			}
			current->volume_script_id = script_id;
			return S_OK;
		});
	const HRESULT hr = session->webview->AddScriptToExecuteOnDocumentCreated(script.c_str(), handler.Get());
	if (FAILED(hr))
		return;
	auto ignore = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
		[](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });
	session->webview->ExecuteScript(script.c_str(), ignore.Get());
}

void WebViewRuntime::Impl::RemoveScriptletScript(Session *session)
{
	if (!session)
		return;
	const std::wstring script_id = session->scriptlet_script_id;
	session->scriptlet_script_id.clear();
	if (!script_id.empty() && session->webview)
		session->webview->RemoveScriptToExecuteOnDocumentCreated(script_id.c_str());
}

void WebViewRuntime::Impl::CompletePendingNavigation(Session *session, uint64_t seq, const char *reason)
{
	if (!session || !session->pending_initial_navigation || seq != session->scriptlet_seq)
		return;
	const bool reload = session->pending_navigation_reload;
	const bool ignore_cache = session->pending_navigation_ignore_cache;
	session->pending_initial_navigation = false;
	session->pending_navigation_reload = false;
	session->pending_navigation_ignore_cache = false;
	if (session->host_window)
		KillTimer(session->host_window, kScriptletNavTimerId);
	Log(LOG_INFO, "MuteAd: 스크립틀릿 준비 후 %s 시작 (%s, host=%s, scriptlet=%zu bytes)",
	    reload ? (ignore_cache ? "Reload(no-cache)" : "Reload") : "Navigate", reason,
	    HostFromUrlForLog(reload && !session->scriptlet_url.empty() ? session->scriptlet_url : session->desired_url)
		.c_str(),
	    session->scriptlet_script.size());
	if (session->webview) {
		if (reload)
			ReloadWebView(session, ignore_cache);
		else
			session->webview->Navigate(NavigableUrlOrBlank(session->desired_url).c_str());
	}
}

void WebViewRuntime::Impl::BeginInitialNavigationWithScriptlet(Session *session, const std::string &url,
							      const std::string &script, bool reload, bool ignore_cache)
{
	if (!session || !session->webview)
		return;
	++session->scriptlet_seq;
	session->scriptlet_url = url;
	session->scriptlet_script = script;
	session->scriptlet_exec_check_sent = false;
	RemoveScriptletScript(session);
	session->pending_initial_navigation = true;
	session->pending_navigation_reload = reload;
	session->pending_navigation_ignore_cache = reload && ignore_cache;
	const uint64_t id = session->id;
	const uint64_t seq = session->scriptlet_seq;
	if (session->host_window)
		SetTimer(session->host_window, kScriptletNavTimerId, kScriptletNavTimeoutMs, nullptr);
	const std::wstring wide_script = Utf8ToWide(script);
	auto handler = Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
		[this, id, seq](HRESULT result, LPCWSTR script_id) -> HRESULT {
			Session *current = FindSession(id);
			if (!current || !current->webview)
				return S_OK;
			if (FAILED(result) || !script_id || !*script_id) {
				Log(LOG_WARNING, "MuteAd: 초기 scriptlet 선등록 실패 (%s) — Navigate를 계속 진행합니다",
				    HrString(result).c_str());
				CompletePendingNavigation(current, seq, "scriptlet-failed");
				return S_OK;
			}
			if (seq != current->scriptlet_seq) {
				current->webview->RemoveScriptToExecuteOnDocumentCreated(script_id);
				return S_OK;
			}
			if (!current->scriptlet_script_id.empty())
				current->webview->RemoveScriptToExecuteOnDocumentCreated(
					current->scriptlet_script_id.c_str());
			current->scriptlet_script_id = script_id;
			Log(LOG_INFO, "MuteAd: 초기 scriptlet 선등록 완료 (host=%s, %zu bytes, script_id=%s)",
			    HostFromUrlForLog(current->scriptlet_url).c_str(), current->scriptlet_script.size(),
			    WideToUtf8(script_id).c_str());
			CompletePendingNavigation(current, seq, "ready");
			return S_OK;
		});
	const HRESULT hr = session->webview->AddScriptToExecuteOnDocumentCreated(wide_script.c_str(), handler.Get());
	if (FAILED(hr)) {
		Log(LOG_WARNING, "MuteAd: 초기 scriptlet 등록 호출 실패 (%s) — Navigate를 계속 진행합니다",
		    HrString(hr).c_str());
		CompletePendingNavigation(session, seq, "call-failed");
	}
}

void WebViewRuntime::Impl::ReloadWebView(Session *session, bool ignore_cache)
{
	if (!session || !session->webview)
		return;
	if (!ignore_cache) {
		session->webview->Reload();
		return;
	}
	// Bypass the HTTP cache for this reload only (DevTools Page.reload ignoreCache=true).
	// Any failure falls back to the plain WebView2 reload so the button always refreshes.
	const uint64_t id = session->id;
	auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
		[this, id](HRESULT result, LPCWSTR) -> HRESULT {
			if (SUCCEEDED(result))
				return S_OK;
			Log(LOG_DEBUG, "MuteAd: Page.reload(ignoreCache) 실패 (%s) — 일반 새로고침으로 대체합니다",
			    HrString(result).c_str());
			Session *current = FindSession(id);
			if (current && current->webview)
				current->webview->Reload();
			return S_OK;
		});
	const HRESULT hr = session->webview->CallDevToolsProtocolMethod(
		L"Page.reload", L"{\"ignoreCache\":true}", done.Get());
	if (FAILED(hr)) {
		Log(LOG_DEBUG, "MuteAd: CallDevToolsProtocolMethod(Page.reload) 실패 (%s) — 일반 새로고침으로 대체합니다",
		    HrString(hr).c_str());
		Session *current = FindSession(id);
		if (current && current->webview)
			current->webview->Reload();
	}
}

void WebViewRuntime::Impl::ReloadSession(Session *session, bool ignore_cache)
{
	if (!session || !session->webview)
		return;
	ResetRecovery(session);
	const std::string url = session->current_url.empty() ? session->desired_url : session->current_url;
	const std::string script = FilterService::Instance().PageScriptForUrl(url);
	// Same URL + same page script with an already-registered script id: reload immediately
	// without removing/re-adding the document-created scriptlet.
	if (url == session->scriptlet_url && script == session->scriptlet_script &&
	    (script.empty() || !session->scriptlet_script_id.empty())) {
		ReloadWebView(session, ignore_cache);
		return;
	}
	if (script.empty()) {
		UpdateScriptletForUrl(session, url, true);
		ReloadWebView(session, ignore_cache);
		return;
	}
	// Script changed (for example crackle finished downloading): wait for the new
	// registration to complete before the reload starts.
	BeginInitialNavigationWithScriptlet(session, url, script, true, ignore_cache);
}

void WebViewRuntime::Impl::VerifyScriptletExecution(Session *session)
{
	if (!session || !session->webview || session->scriptlet_script.empty() ||
	    session->scriptlet_exec_check_sent)
		return;
	session->scriptlet_exec_check_sent = true;
	const uint64_t id = session->id;
	const std::string host = HostFromUrlForLog(session->scriptlet_url);
	auto handler = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
		[this, id, host](HRESULT result, LPCWSTR json) -> HRESULT {
			if (!FindSession(id))
				return S_OK;
			std::string value = (SUCCEEDED(result) && json) ? WideToUtf8(json) : std::string("error");
			if (value.size() > 40)
				value.resize(40);
			Log(LOG_INFO, "MuteAd: scriptlet 실행 확인 (host=%s, loaded=%s)", host.c_str(), value.c_str());
			return S_OK;
		});
	session->webview->ExecuteScript(
		L"(function(){try{return String(window.__muteadScriptletLoaded||0)+'/'+String(window.__muteadUserscriptLoaded||0);}catch(e){return 'err';}})();",
		handler.Get());
}

void WebViewRuntime::Impl::UpdateScriptletForUrl(Session *session, const std::string &url, bool force)
{
	if (!session || !session->webview)
		return;
	if (url.empty() || !IsHttpLikeUrl(url)) {
		if (!session->scriptlet_script_id.empty() || !session->scriptlet_script.empty()) {
			++session->scriptlet_seq;
			RemoveScriptletScript(session);
			session->scriptlet_url.clear();
			session->scriptlet_script.clear();
		}
		return;
	}
	const std::string script = FilterService::Instance().PageScriptForUrl(url);
	// Skip re-registration when nothing changed. The initial navigation is gated on this
	// registration (see BeginInitialNavigationWithScriptlet), and host changes are handled
	// from NavigationStarting with the new URL.
	if (!force && url == session->scriptlet_url && script == session->scriptlet_script)
		return;
	++session->scriptlet_seq;
	session->scriptlet_url = url;
	session->scriptlet_script = script;
	session->scriptlet_exec_check_sent = false;
	// Remove the previous document-created registration first so an old host's scriptlet
	// cannot run on the new document.
	RemoveScriptletScript(session);
	if (script.empty())
		return;
	const uint64_t id = session->id;
	const uint64_t seq = session->scriptlet_seq;
	const std::wstring wide_script = Utf8ToWide(script);
	auto handler = Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
		[this, id, seq](HRESULT result, LPCWSTR script_id) -> HRESULT {
			Session *current = FindSession(id);
			if (!current || !current->webview)
				return S_OK;
			if (FAILED(result) || !script_id || !*script_id) {
				if (FAILED(result))
					Log(LOG_WARNING, "MuteAd: scriptlet 등록 실패 (%s)", HrString(result).c_str());
				return S_OK;
			}
			if (seq != current->scriptlet_seq) {
				current->webview->RemoveScriptToExecuteOnDocumentCreated(script_id);
				return S_OK;
			}
			if (!current->scriptlet_script_id.empty())
				current->webview->RemoveScriptToExecuteOnDocumentCreated(current->scriptlet_script_id.c_str());
			current->scriptlet_script_id = script_id;
			Log(LOG_INFO, "MuteAd: scriptlet 주입 등록 (host=%s, %zu bytes)",
			    HostFromUrlForLog(current->scriptlet_url).c_str(), current->scriptlet_script.size());
			return S_OK;
		});
	const HRESULT hr = session->webview->AddScriptToExecuteOnDocumentCreated(wide_script.c_str(), handler.Get());
	if (FAILED(hr))
		Log(LOG_WARNING, "MuteAd: scriptlet 등록 호출 실패 (%s)", HrString(hr).c_str());
}

void WebViewRuntime::Impl::InjectPageCss(uint64_t id, bool force)
{
	Session *session = FindSession(id);
	if (!session || !session->webview)
		return;

	auto ignore = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
		[](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });

	// Cosmetic CSS: compute only when the URL or filter generation changed, and inject only
	// when the resulting script differs from what is already in this document.
	const uint64_t generation = FilterService::Instance().ffi().Generation();
	if (force || session->cosmetic_url != session->current_url ||
	    session->cosmetic_generation != generation) {
		session->cosmetic_url = session->current_url;
		session->cosmetic_generation = generation;
		session->cosmetic_script = FilterService::Instance().ffi().CosmeticScript(session->current_url);
	}
	if (session->cosmetic_script != session->cosmetic_sent) {
		if (!session->cosmetic_script.empty()) {
			const std::wstring script = Utf8ToWide(session->cosmetic_script);
			session->webview->ExecuteScript(script.c_str(), ignore.Get());
		} else if (!session->cosmetic_sent.empty()) {
			session->webview->ExecuteScript(
				L"(function(){try{var e=document.getElementById('mutead-cosmetic');if(e){e.remove();}}catch(x){}})();",
				ignore.Get());
		}
		session->cosmetic_sent = session->cosmetic_script;
	}

	// User custom CSS from the source properties, also deduplicated per document.
	if (session->custom_css != session->custom_css_sent) {
		if (!session->custom_css.empty()) {
			std::wstring script =
				L"(function(){try{var e=document.getElementById('mutead-custom-css');if(!e){e=document.createElement('style');"
				L"e.id='mutead-custom-css';var h=document.head||document.documentElement;if(h){h.appendChild(e);}}"
				L"if(e){e.textContent=\"";
			script += JsonEscapeWide(Utf8ToWide(session->custom_css));
			script += L"\";}}catch(x){}})();";
			session->webview->ExecuteScript(script.c_str(), ignore.Get());
		} else if (!session->custom_css_sent.empty()) {
			session->webview->ExecuteScript(
				L"(function(){try{var e=document.getElementById('mutead-custom-css');if(e){e.remove();}}catch(x){}})();",
				ignore.Get());
		}
		session->custom_css_sent = session->custom_css;
	}
}

void WebViewRuntime::Impl::EvaluateSleep(Session *session)
{
	if (!session->controller)
		return;

	enum class SleepTarget { Awake, LowMemory, Suspend };
	const uint64_t now = GetTickCount64();
	const bool interacting =
		session->popup_active || (session->interaction_wake_until != 0 && session->interaction_wake_until > now);
	const bool hidden = !session->stream_visible;
	SleepTarget target = SleepTarget::Awake;

	// A source that is currently shown (and active) must stay Awake regardless of sleep_mode
	// so the canvas/audio never fade out while the user is not using the interact window.
	if (session->stream_showing && session->stream_active) {
		target = SleepTarget::Awake;
	} else if (interacting) {
		// Any OBS Interact input or an open native interact window wakes the session
		// immediately and keeps both WebView2 and WGC capture alive until the hold expires.
		target = SleepTarget::Awake;
	} else if (hidden) {
		switch (session->sleep_mode) {
		case SleepMode::Always:
			// Always full sleep when hidden, regardless of audio or realtime connections.
			target = SleepTarget::Suspend;
			break;
		case SleepMode::Off:
			target = SleepTarget::Awake;
			break;
		case SleepMode::Auto: {
			const bool audio = session->shared->audio_playing.load(std::memory_order_relaxed);
			const bool realtime = session->shared->ws_connections.load(std::memory_order_relaxed) > 0 ||
					      session->shared->es_connections.load(std::memory_order_relaxed) > 0;
			if (audio || realtime) {
				// TrySuspend would freeze playback/live connections, so keep the page
				// running and only lower its memory target level (ICoreWebView2_19).
				// Runtimes without ICoreWebView2_19 keep the old awake fallback.
				target = session->webview19 ? SleepTarget::LowMemory : SleepTarget::Awake;
			} else {
				target = SleepTarget::Suspend;
			}
			break;
		}
		}
	}

	const char *target_name =
		target == SleepTarget::Awake ? "awake" : (target == SleepTarget::LowMemory ? "low_memory" : "suspend");
	const int visible_i = session->stream_visible ? 1 : 0;
	const int active_i = session->stream_active ? 1 : 0;
	const int showing_i = session->stream_showing ? 1 : 0;
	const int mode_i = static_cast<int>(session->sleep_mode);
	if (session->last_sleep_target != static_cast<int>(target) || session->last_sleep_visible != visible_i ||
	    session->last_sleep_active != active_i || session->last_sleep_showing != showing_i ||
	    session->last_sleep_mode != mode_i) {
		session->last_sleep_target = static_cast<int>(target);
		session->last_sleep_visible = visible_i;
		session->last_sleep_active = active_i;
		session->last_sleep_showing = showing_i;
		session->last_sleep_mode = mode_i;
		Log(LOG_INFO,
		    "MuteAd: 절전 상태 (visible=%d, active=%d, showing=%d, sleep_mode=%s, target=%s)",
		    visible_i, active_i, showing_i, SleepModeKey(session->sleep_mode), target_name);
	}

	const bool pause_capture = target != SleepTarget::Awake;
	if (session->capture)
		session->capture->SetEnabled(!pause_capture);
	session->shared->capture_active.store(!pause_capture);

	auto set_memory_level = [&](bool low) {
		if (!session->webview19)
			return;
		session->webview19->put_MemoryUsageTargetLevel(
			low ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
	};

	if (target == SleepTarget::Awake) {
		if (session->shared->suspended.load(std::memory_order_acquire)) {
			if (session->webview3)
				session->webview3->Resume();
			session->shared->suspended.store(false, std::memory_order_release);
			Log(LOG_DEBUG, "MuteAd: WebView2 절전 해제(Resume)");
		}
		if (session->low_memory) {
			set_memory_level(false);
			session->low_memory = false;
			Log(LOG_DEBUG, "MuteAd: WebView2 메모리 절약 해제(MemoryUsageTargetLevel Normal)");
		}
		session->controller->put_IsVisible(TRUE);
		session->suspending = false;
		return;
	}

	if (target == SleepTarget::LowMemory) {
		// Never mix Resume/TrySuspend with the memory target level in the same transition:
		// a suspended session is resumed first and the low-memory state is applied on the
		// next UI tick.
		if (session->shared->suspended.load(std::memory_order_acquire)) {
			if (session->webview3)
				session->webview3->Resume();
			session->shared->suspended.store(false, std::memory_order_release);
			Log(LOG_DEBUG, "MuteAd: WebView2 절전 해제(Resume) — 다음 틱에 메모리 절약 적용");
			const uint64_t id = session->id;
			PostTask([this, id] {
				Session *current = FindSession(id);
				if (current)
					EvaluateSleep(current);
			});
			return;
		}
		if (session->suspending)
			return; // TrySuspend is in flight; its completion re-evaluates.
		session->controller->put_IsVisible(TRUE);
		if (session->webview19 && !session->low_memory) {
			set_memory_level(true);
			session->low_memory = true;
			Log(LOG_DEBUG, "MuteAd: WebView2 메모리 절약(MemoryUsageTargetLevel Low)");
		}
		return;
	}

	// target == Suspend. A low-memory session is first restored to Normal in this
	// transition and TrySuspend runs on the following UI tick.
	if (session->low_memory) {
		set_memory_level(false);
		session->low_memory = false;
		const uint64_t id = session->id;
		PostTask([this, id] {
			Session *current = FindSession(id);
			if (current)
				EvaluateSleep(current);
		});
		return;
	}

	// Full sleep: hide the WebView from composition, then TrySuspend. On wake the page is
	// resumed with Resume() and capture restarts — never by refreshing the page.
	session->controller->put_IsVisible(FALSE);
	if (!session->shared->suspended.load(std::memory_order_acquire) && !session->suspending &&
	    session->webview3) {
		session->suspending = true;
		const uint64_t id = session->id;
		session->webview3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>(
						      [this, id](HRESULT result, BOOL is_successful) -> HRESULT {
							      Session *current = FindSession(id);
							      if (current) {
								      current->suspending = false;
								      const bool ok =
									      SUCCEEDED(result) && is_successful != FALSE;
								      current->shared->suspended.store(ok);
								      if (ok) {
									      Log(LOG_DEBUG,
										  "MuteAd: WebView2 절전(TrySuspend) 완료");
									      // The source may have become visible while the
									      // suspension was in flight; re-evaluate so the
									      // page is resumed immediately in that case.
									      EvaluateSleep(current);
								      }
							      }
							      return S_OK;
						      })
						      .Get());
	}
}

void WebViewRuntime::Impl::TouchInteraction(Session *session)
{
	if (!session)
		return;
	session->interaction_wake_until = GetTickCount64() + kInteractionWakeHoldMs;
	EvaluateSleep(session);
	ArmWakeTimer(session);
}

void WebViewRuntime::Impl::ArmWakeTimer(Session *session)
{
	if (!session || !session->host_window)
		return;
	const uint64_t now = GetTickCount64();
	if (session->interaction_wake_until > now) {
		uint64_t remaining = session->interaction_wake_until - now;
		if (remaining > 0x7fffffffu)
			remaining = 0x7fffffffu;
		SetTimer(session->host_window, kInteractionTimerId, static_cast<UINT>(std::max<uint64_t>(1, remaining)),
			 nullptr);
	} else {
		KillTimer(session->host_window, kInteractionTimerId);
	}
}

POINT WebViewRuntime::Impl::ToClientPoint(Session *session, int32_t x, int32_t y) const
{
	uint32_t src_w = std::max<uint32_t>(1, session->width);
	uint32_t src_h = std::max<uint32_t>(1, session->height);
	uint32_t dst_w = src_w;
	uint32_t dst_h = src_h;
	if (session->popup_active && session->popup_hwnd && session->popup_client_w > 0 &&
	    session->popup_client_h > 0) {
		dst_w = session->popup_client_w;
		dst_h = session->popup_client_h;
	}
	int64_t cx = std::clamp<int64_t>(x, 0, static_cast<int64_t>(src_w) - 1);
	int64_t cy = std::clamp<int64_t>(y, 0, static_cast<int64_t>(src_h) - 1);
	POINT point{};
	point.x = static_cast<LONG>(std::clamp<int64_t>((cx * dst_w + src_w / 2) / src_w, 0,
							static_cast<int64_t>(dst_w) - 1));
	point.y = static_cast<LONG>(std::clamp<int64_t>((cy * dst_h + src_h / 2) / src_h, 0,
							static_cast<int64_t>(dst_h) - 1));
	return point;
}

uint32_t WebViewRuntime::Impl::MouseVirtualKeys(Session *session, uint32_t modifiers,
						bool include_obs_buttons) const
{
	uint32_t keys = 0;
	if (modifiers & interact_mod::kShift)
		keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
	if (modifiers & interact_mod::kControl)
		keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;
	if (session->mouse_left_down || (include_obs_buttons && (modifiers & interact_mod::kMouseLeft)))
		keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON;
	if (session->mouse_middle_down || (include_obs_buttons && (modifiers & interact_mod::kMouseMiddle)))
		keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_MIDDLE_BUTTON;
	if (session->mouse_right_down || (include_obs_buttons && (modifiers & interact_mod::kMouseRight)))
		keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON;
	return keys;
}

void WebViewRuntime::Impl::SendMouseClickNow(Session *session, const PendingMouseEvent &event)
{
	if (!session || !session->composition)
		return;
	COREWEBVIEW2_MOUSE_EVENT_KIND kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
	switch (event.type) {
	case kMouseLeftButton:
		if (event.mouse_up) {
			session->mouse_left_down = false;
			kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP;
		} else {
			session->mouse_left_down = true;
			kind = event.click_count >= 2 ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK
						      : COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN;
		}
		break;
	case kMouseMiddleButton:
		if (event.mouse_up) {
			session->mouse_middle_down = false;
			kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP;
		} else {
			session->mouse_middle_down = true;
			kind = event.click_count >= 2 ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK
						      : COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN;
		}
		break;
	case kMouseRightButton:
		if (event.mouse_up) {
			session->mouse_right_down = false;
			kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP;
		} else {
			session->mouse_right_down = true;
			kind = event.click_count >= 2 ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK
						      : COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN;
		}
		break;
	default:
		return;
	}
	const POINT point = ToClientPoint(session, event.x, event.y);
	const uint32_t keys = MouseVirtualKeys(session, event.modifiers, false);
	session->composition->SendMouseInput(kind, static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys), 0,
					     point);
	session->last_mouse_point = point;
	session->has_last_mouse_point = true;
}

void WebViewRuntime::Impl::FlushDeferredMouse(Session *session)
{
	if (!session)
		return;
	std::vector<PendingMouseEvent> pending;
	pending.swap(session->pending_mouse);
	for (const PendingMouseEvent &event : pending)
		SendMouseClickNow(session, event);
}

void WebViewRuntime::Impl::ReleaseInputs(Session *session, bool dispatch_key_up)
{
	if (!session)
		return;
	if (session->host_window)
		KillTimer(session->host_window, kDeferredMouseTimerId);
	session->pending_mouse.clear();
	if (dispatch_key_up && session->webview) {
		for (const KeyInput &key : session->pressed_keys) {
			if (HasNonAscii(key.text))
				continue;
			SendCdp(session, L"Input.dispatchKeyEvent", BuildCdpKeyParams(key, true, false));
		}
	}
	session->pressed_keys.clear();
	if (session->composition) {
		const POINT point = session->has_last_mouse_point ? session->last_mouse_point : POINT{0, 0};
		auto release = [&](bool &down, COREWEBVIEW2_MOUSE_EVENT_KIND kind) {
			if (!down)
				return;
			down = false;
			const uint32_t keys = MouseVirtualKeys(session, 0, false);
			session->composition->SendMouseInput(
				kind, static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys), 0, point);
		};
		release(session->mouse_left_down, COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP);
		release(session->mouse_middle_down, COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP);
		release(session->mouse_right_down, COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP);
	}
}

void WebViewRuntime::Impl::SendCdp(Session *session, const wchar_t *method, const std::wstring &json)
{
	if (!session || !session->webview || !method)
		return;
	auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
		[](HRESULT result, LPCWSTR) -> HRESULT {
			if (FAILED(result))
				Log(LOG_DEBUG, "MuteAd: CDP 호출 실패 (%s)", HrString(result).c_str());
			return S_OK;
		});
	const HRESULT hr = session->webview->CallDevToolsProtocolMethod(method, json.c_str(), done.Get());
	if (FAILED(hr))
		Log(LOG_DEBUG, "MuteAd: CallDevToolsProtocolMethod(%s) 실패 (%s)", WideToUtf8(method).c_str(),
		    HrString(hr).c_str());
}

void WebViewRuntime::Impl::DispatchKeyDown(Session *session, const KeyInput &key, bool repeat)
{
	if (!session || !session->webview)
		return;
	if (HasNonAscii(key.text)) {
		const std::wstring json = L"{\"text\":\"" + JsonEscapeWide(Utf8ToWide(key.text)) + L"\"}";
		SendCdp(session, L"Input.insertText", json);
		return;
	}
	SendCdp(session, L"Input.dispatchKeyEvent", BuildCdpKeyParams(key, false, repeat));
}

void WebViewRuntime::Impl::DispatchKeyUp(Session *session, const KeyInput &key)
{
	if (!session || !session->webview)
		return;
	if (HasNonAscii(key.text))
		return;
	SendCdp(session, L"Input.dispatchKeyEvent", BuildCdpKeyParams(key, true, false));
}

void WebViewRuntime::Impl::SendSafeCompositionEnd(Session *session, bool close_after)
{
	if (!session)
		return;
	if (!session->webview) {
		if (close_after && session->popup_active && session->popup_hwnd && IsWindow(session->popup_hwnd))
			PostMessageW(session->popup_hwnd, WM_MUTEAD_POPUP_CLOSE_NOW, 0, 0);
		return;
	}
	// Escape cancels an in-flight IME composition, then blur commits/tears down the editing
	// host before the native window is hidden or loses focus (WebView2 #5475).
	KeyInput escape;
	escape.native_vkey = 0x1B;
	SendCdp(session, L"Input.dispatchKeyEvent", BuildCdpKeyParams(escape, false, false));
	SendCdp(session, L"Input.dispatchKeyEvent", BuildCdpKeyParams(escape, true, false));
	const uint64_t id = session->id;
	auto done = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
		[this, id, close_after](HRESULT, LPCWSTR) -> HRESULT {
			if (close_after) {
				Session *current = FindSession(id);
				if (current && current->popup_active && current->popup_hwnd &&
				    IsWindow(current->popup_hwnd))
					PostMessageW(current->popup_hwnd, WM_MUTEAD_POPUP_CLOSE_NOW, 0, 0);
			}
			return S_OK;
		});
	const HRESULT hr = session->webview->ExecuteScript(
		L"(function(){try{var e=document.activeElement;if(e&&typeof e.blur==='function'){e.blur();}}catch(x){}})();",
		done.Get());
	if (FAILED(hr) && close_after && session->popup_active && session->popup_hwnd &&
	    IsWindow(session->popup_hwnd))
		PostMessageW(session->popup_hwnd, WM_MUTEAD_POPUP_CLOSE_NOW, 0, 0);
}

void WebViewRuntime::Impl::ApplyControllerHost(Session *session)
{
	if (!session || !session->controller)
		return;
	const bool popup = session->popup_active && session->popup_hwnd && IsWindow(session->popup_hwnd);
	HWND parent = popup ? session->popup_hwnd : session->host_window;
	if (!parent)
		return;
	RECT bounds{0, 0, static_cast<LONG>(session->width), static_cast<LONG>(session->height)};
	if (popup) {
		RECT client{};
		GetClientRect(parent, &client);
		const LONG cw = std::max<LONG>(1, client.right - client.left);
		const LONG ch = std::max<LONG>(1, client.bottom - client.top);
		bounds = RECT{0, 0, cw, ch};
		session->popup_client_w = static_cast<uint32_t>(cw);
		session->popup_client_h = static_cast<uint32_t>(ch);
	}
	const uint32_t visual_w = popup ? session->popup_client_w : session->width;
	const uint32_t visual_h = popup ? session->popup_client_h : session->height;
	if (session->root_visual) {
		session->root_visual.Size(winrt::Windows::Foundation::Numerics::float2{
			static_cast<float>(visual_w), static_cast<float>(visual_h)});
	}
	session->controller->put_ParentWindow(parent);
	session->controller->put_Bounds(bounds);
	session->controller->NotifyParentWindowPositionChanged();
}

void WebViewRuntime::Impl::OpenInteractWindow(Session *session)
{
	if (!session)
		return;
	if (session->popup_hwnd && IsWindow(session->popup_hwnd)) {
		ShowWindow(session->popup_hwnd, SW_SHOWNORMAL);
		SetForegroundWindow(session->popup_hwnd);
		SetFocus(session->popup_hwnd);
		TouchInteraction(session);
		return;
	}

	// Wake a sleeping session before reparenting/capturing the popup.
	session->interaction_wake_until = GetTickCount64() + kInteractionWakeHoldMs;
	EvaluateSleep(session);
	ArmWakeTimer(session);

	const DWORD style = WS_OVERLAPPEDWINDOW;
	RECT rc{0, 0, static_cast<LONG>(std::max<uint32_t>(16, session->width)),
		static_cast<LONG>(std::max<uint32_t>(16, session->height))};
	AdjustWindowRectEx(&rc, style, FALSE, 0);
	auto *ctx = new (std::nothrow) PopupContext{this, session->id};
	if (!ctx)
		return;
	const std::wstring title = Utf8ToWide(obs_module_text("MuteAd.InteractWindowTitle"));
	HWND popup = CreateWindowExW(0, kInteractWindowClass, title.empty() ? L"MuteAd Interact" : title.c_str(), style,
				     CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr,
				     GetModuleHandleW(nullptr), ctx);
	if (!popup) {
		delete ctx;
		Log(LOG_ERROR, "MuteAd: 상호작용 창 생성 실패 (%lu)", GetLastError());
		return;
	}

	session->popup_hwnd = popup;
	session->popup_active = true;
	session->popup_ready = false;
	RECT client{};
	GetClientRect(popup, &client);
	session->popup_client_w = static_cast<uint32_t>(std::max<LONG>(1, client.right - client.left));
	session->popup_client_h = static_cast<uint32_t>(std::max<LONG>(1, client.bottom - client.top));

	// Move the shared Windows.UI.Composition visual tree from the host window target to the
	// popup target before the window becomes visible so the first presented frame is WebView2.
	// The visual capture item stays attached to root_visual across the move.
	if (session->compositor && session->dcomp_target && session->root_visual) {
		try {
			wucd::DesktopWindowTarget popup_target{nullptr};
			auto interop = session->compositor.as<
				ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>();
			winrt::check_hresult(interop->CreateDesktopWindowTarget(
				popup, FALSE,
				reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget **>(
					winrt::put_abi(popup_target))));
			session->dcomp_target.Root(nullptr);
			popup_target.Root(session->root_visual);
			session->popup_target = popup_target;
		} catch (const winrt::hresult_error &e) {
			try {
				session->dcomp_target.Root(session->root_visual);
			} catch (...) {
			}
			Log(LOG_WARNING, "MuteAd: 팝업 composition 연결 실패 (%s)",
			    HrString(e.code().value).c_str());
		}
	}

	ApplyControllerHost(session);
	if (session->controller)
		session->controller->put_IsVisible(TRUE);

	ShowWindow(popup, SW_SHOWNORMAL);
	UpdateWindow(popup);

	if (session->capture) {
		if (session->capture->IsVisualMode()) {
			// Visual capture follows the composition visual regardless of the window target;
			// only resize the frame pool/slots if the popup client size differs.
			if (session->capture->Width() != session->popup_client_w ||
			    session->capture->Height() != session->popup_client_h)
				session->capture->Resize(session->popup_client_w, session->popup_client_h);
		} else {
			session->capture->Stop();
			if (!session->capture->Start(popup, session->popup_client_w, session->popup_client_h))
				Log(LOG_WARNING, "MuteAd: 팝업 WGC 캡처 시작 실패");
		}
	}
	session->popup_ready = true;

	// Waking the session here also resumes a suspended WebView and re-enables WGC capture.
	TouchInteraction(session);
	SetForegroundWindow(popup);
	SetFocus(popup);
}

void WebViewRuntime::Impl::OnPopupResize(Session *session, bool force)
{
	if (!session || !session->popup_active || !session->popup_ready || !session->popup_hwnd)
		return;
	if (IsIconic(session->popup_hwnd))
		return;
	RECT client{};
	if (!GetClientRect(session->popup_hwnd, &client))
		return;
	const LONG cw = client.right - client.left;
	const LONG ch = client.bottom - client.top;
	if (cw <= 0 || ch <= 0)
		return;
	const uint32_t w = static_cast<uint32_t>(cw);
	const uint32_t h = static_cast<uint32_t>(ch);
	const bool changed = w != session->popup_client_w || h != session->popup_client_h;
	if (!changed && !force)
		return;
	session->popup_client_w = w;
	session->popup_client_h = h;
	if (session->root_visual) {
		session->root_visual.Size(winrt::Windows::Foundation::Numerics::float2{
			static_cast<float>(w), static_cast<float>(h)});
	}
	if (session->controller) {
		const RECT bounds{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
		session->controller->put_Bounds(bounds);
		session->controller->NotifyParentWindowPositionChanged();
	}
	if (changed && session->capture)
		session->capture->Resize(w, h);
}

void WebViewRuntime::Impl::OnPopupFocusGained(Session *session)
{
	if (!session || !session->popup_active)
		return;
	if (session->controller)
		session->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
	TouchInteraction(session);
}

void WebViewRuntime::Impl::OnPopupFocusLost(Session *session, HWND next_focus)
{
	if (!session)
		return;
	if (next_focus && session->popup_hwnd &&
	    (next_focus == session->popup_hwnd || IsChild(session->popup_hwnd, next_focus)))
		return;
	ReleaseInputs(session, true);
	SendSafeCompositionEnd(session, false);
}

void WebViewRuntime::Impl::RestoreHostSurface(Session *session)
{
	if (!session)
		return;
	if (session->controller && session->host_window) {
		session->controller->put_ParentWindow(session->host_window);
		const RECT bounds{0, 0, static_cast<LONG>(session->width), static_cast<LONG>(session->height)};
		session->controller->put_Bounds(bounds);
		session->controller->NotifyParentWindowPositionChanged();
	}
	if (session->root_visual) {
		session->root_visual.Size(winrt::Windows::Foundation::Numerics::float2{
			static_cast<float>(session->width), static_cast<float>(session->height)});
	}
	if (session->compositor && session->dcomp_target && session->root_visual) {
		try {
			if (session->popup_target)
				session->popup_target.Root(nullptr);
			session->popup_target = nullptr;
			session->dcomp_target.Root(session->root_visual);
		} catch (const winrt::hresult_error &e) {
			session->popup_target = nullptr;
			Log(LOG_WARNING, "MuteAd: 호스트 composition 복귀 실패 (%s)",
			    HrString(e.code().value).c_str());
		}
	} else {
		session->popup_target = nullptr;
	}
	if (session->capture && session->host_window) {
		if (session->capture->IsVisualMode()) {
			if (session->capture->Width() != session->width ||
			    session->capture->Height() != session->height)
				session->capture->Resize(session->width, session->height);
		} else {
			session->capture->Stop();
			if (!session->capture->Start(session->host_window, session->width, session->height))
				Log(LOG_WARNING, "MuteAd: 호스트 WGC 캡처 복귀 실패");
		}
	}
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::DestroyPopupWindowOnly(Session *session)
{
	if (!session)
		return;
	session->popup_active = false;
	session->popup_ready = false;
	HWND popup = session->popup_hwnd;
	session->popup_hwnd = nullptr;
	session->popup_client_w = 0;
	session->popup_client_h = 0;
	if (session->popup_target) {
		try {
			session->popup_target.Root(nullptr);
		} catch (...) {
		}
		session->popup_target = nullptr;
	}
	if (popup && IsWindow(popup))
		DestroyWindow(popup);
}

void WebViewRuntime::Impl::RequestCloseInteractWindow(Session *session, bool close_after)
{
	if (!session || !session->popup_active || !session->popup_hwnd)
		return;
	ReleaseInputs(session, true);
	session->interaction_wake_until = GetTickCount64() + kInteractionWakeHoldMs;
	if (close_after && session->popup_hwnd && IsWindow(session->popup_hwnd))
		SetTimer(session->popup_hwnd, kPopupCloseTimerId, kPopupCloseFallbackMs, nullptr);
	SendSafeCompositionEnd(session, close_after);
}

void WebViewRuntime::Impl::CloseInteractWindow(Session *session)
{
	if (!session)
		return;
	session->interaction_wake_until = GetTickCount64() + kInteractionWakeHoldMs;
	session->popup_active = false;
	session->popup_ready = false;
	ReleaseInputs(session, true);
	HWND popup = session->popup_hwnd;
	if (popup && IsWindow(popup))
		KillTimer(popup, kPopupCloseTimerId);
	session->popup_hwnd = nullptr;
	session->popup_client_w = 0;
	session->popup_client_h = 0;
	RestoreHostSurface(session);
	if (popup && IsWindow(popup))
		DestroyWindow(popup);
	session->last_backspace_tick = 0;
	session->has_last_mouse_point = false;
	session->interaction_wake_until = GetTickCount64() + kInteractionWakeHoldMs;
	ArmWakeTimer(session);
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::ClearBrowsingDataUI(std::function<void(BrowsingDataClearResult)> callback)
{
	size_t active_sessions = 0;
	std::set<ICoreWebView2Profile *> seen_profiles;
	std::vector<ComPtr<ICoreWebView2Profile2>> profiles;
	for (auto &entry : sessions) {
		Session *session = entry.second.get();
		if (!session || !session->webview)
			continue;
		++active_sessions;
		ComPtr<ICoreWebView2_13> webview13;
		if (FAILED(session->webview.As(&webview13)) || !webview13)
			continue;
		ComPtr<ICoreWebView2Profile> profile;
		if (FAILED(webview13->get_Profile(&profile)) || !profile)
			continue;
		ComPtr<ICoreWebView2Profile2> profile2;
		if (FAILED(profile.As(&profile2)) || !profile2)
			continue;
		if (!seen_profiles.insert(profile.Get()).second)
			continue;
		profiles.push_back(profile2);
	}
	if (active_sessions == 0) {
		auto completion = std::make_shared<std::function<void(BrowsingDataClearResult)>>(std::move(callback));
		std::thread([completion] {
			const bool ok = DeleteWebView2UserDataFolders();
			if (completion && *completion) {
				(*completion)(ok ? BrowsingDataClearResult::Cleared
						 : BrowsingDataClearResult::Failed);
			}
		}).detach();
		return;
	}
	if (profiles.empty()) {
		if (callback)
			callback(BrowsingDataClearResult::Failed);
		return;
	}
	auto remaining = std::make_shared<size_t>(profiles.size());
	auto success = std::make_shared<std::atomic<bool>>(true);
	auto keep_alive = std::make_shared<std::vector<ComPtr<ICoreWebView2Profile2>>>(std::move(profiles));
	auto completion = std::make_shared<std::function<void(BrowsingDataClearResult)>>(std::move(callback));
	auto deliver = [success, completion]() {
		if (completion && *completion)
			(*completion)(success->load() ? BrowsingDataClearResult::Cleared
						      : BrowsingDataClearResult::Failed);
	};
	for (const auto &profile : *keep_alive) {
		auto handler = Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
			[keep_alive, remaining, success, deliver](HRESULT error_code) -> HRESULT {
				if (FAILED(error_code))
					success->store(false);
				if (--(*remaining) == 0)
					deliver();
				return S_OK;
			});
		const HRESULT hr = profile->ClearBrowsingDataAll(handler.Get());
		if (FAILED(hr)) {
			success->store(false);
			if (--(*remaining) == 0)
				deliver();
		}
	}
}

WebViewRuntime &WebViewRuntime::Instance()
{
	static WebViewRuntime instance(std::make_unique<Impl>());
	return instance;
}

WebViewRuntime::WebViewRuntime(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

WebViewRuntime::~WebViewRuntime()
{
	Stop();
}

bool WebViewRuntime::Start()
{
	if (impl_->started.load(std::memory_order_acquire))
		return impl_->available.load(std::memory_order_acquire);

	// Never crash when the Evergreen runtime is missing: probe first and report a friendly log.
	LPWSTR version = nullptr;
	const HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &version);
	if (FAILED(hr) || !version || !*version) {
		if (version)
		CoTaskMemFree(version);
		impl_->available.store(false, std::memory_order_release);
		Log(LOG_WARNING,
		    "Microsoft Edge WebView2 Runtime이 설치되어 있지 않아 MuteAd 브라우저 소스를 사용할 수 없습니다. "
		    "https://developer.microsoft.com/microsoft-edge/webview2/ 에서 Evergreen Runtime을 설치한 뒤 OBS를 다시 시작하세요. "
		    "(WebView2 Runtime is not installed; the MuteAd browser source is disabled.)");
		return false;
	}
	impl_->browser_version = version;
	CoTaskMemFree(version);

	impl_->user_data_folder = LocalAppDataMuteAd(L"WebView2");
	if (!EnsureDirectory(impl_->user_data_folder))
		Log(LOG_WARNING, "MuteAd: WebView2 사용자 데이터 폴더를 만들지 못했습니다: %s",
		    WideToUtf8(impl_->user_data_folder).c_str());
	impl_->realtime_hook_js = Utf8ToWide(RealtimeHookScript());

	impl_->available.store(true, std::memory_order_release);
	impl_->ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	impl_->thread = std::thread([this] { impl_->ThreadMain(); });
	if (impl_->ready_event)
		WaitForSingleObject(impl_->ready_event, 5000);
	impl_->started.store(true, std::memory_order_release);
	Log(LOG_INFO, "MuteAd: WebView2 Runtime %s 사용 (user data: %s)", WideToUtf8(impl_->browser_version).c_str(),
	    WideToUtf8(impl_->user_data_folder).c_str());
	return true;
}

void WebViewRuntime::Stop()
{
	if (!impl_ || !impl_->started.load(std::memory_order_acquire))
		return;
	impl_->started.store(false, std::memory_order_release);
	HWND window = impl_->message_window;
	if (window)
		PostMessageW(window, WM_MUTEAD_QUIT, 0, 0);
	if (impl_->thread.joinable())
		impl_->thread.join();
	impl_->message_window = nullptr;
	if (impl_->ready_event) {
		CloseHandle(impl_->ready_event);
		impl_->ready_event = nullptr;
	}
	impl_->available.store(false, std::memory_order_release);
}

bool WebViewRuntime::Available() const
{
	return impl_->available.load(std::memory_order_acquire) && impl_->started.load(std::memory_order_acquire);
}

std::string WebViewRuntime::BrowserVersion() const
{
	return WideToUtf8(impl_->browser_version);
}

uint64_t WebViewRuntime::NextSessionId()
{
	return impl_->next_session_id.fetch_add(1, std::memory_order_relaxed);
}

void WebViewRuntime::CreateSession(uint64_t session_id, uint32_t width, uint32_t height, uint32_t fps_limit,
				   const std::string &url, const std::shared_ptr<SessionShared> &shared,
				   bool isolated_audio, const std::string &audio_profile,
				   WindowReadyCallback on_window_ready)
{
	if (!shared || !Available())
		return;
	impl_->PostTask([this, session_id, width, height, fps_limit, url, shared, isolated_audio, audio_profile,
			 ready = std::move(on_window_ready)]() mutable {
		impl_->CreateSessionUI(session_id, width, height, fps_limit, url, shared, isolated_audio, audio_profile,
				       std::move(ready));
	});
}

void WebViewRuntime::Impl::RestartSessionOnEnvironment(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session)
		return;
	const uint32_t width = session->width;
	const uint32_t height = session->height;
	const uint32_t fps_limit = session->fps_limit;
	const std::string url = session->desired_url;
	const bool isolated = session->isolated_audio;
	const std::string profile = session->audio_profile;
	std::shared_ptr<SessionShared> shared = session->shared;
	WebViewRuntime::WindowReadyCallback callback = session->on_window_ready;

	TeardownSession(*session);
	sessions.erase(id);
	for (auto &entry : envs) {
		auto &waiters = entry.second->waiters;
		waiters.erase(std::remove(waiters.begin(), waiters.end(), id), waiters.end());
	}
	RecomputeAudioOwners();
	CreateSessionUI(id, width, height, fps_limit, url, shared, isolated, profile, std::move(callback));
	CleanupUnusedEnvironments();
}

void WebViewRuntime::SetIsolatedAudio(uint64_t session_id, bool isolated, const std::string &audio_profile)
{
	impl_->PostTask([this, session_id, isolated, audio_profile] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		const std::wstring env_key = isolated ? impl_->EnvKeyFor(audio_profile) : std::wstring();
		if (session->isolated_audio == isolated && session->audio_profile == audio_profile &&
		    session->env_key == env_key)
			return;
		session->isolated_audio = isolated;
		session->audio_profile = audio_profile;
		session->env_key = env_key;
		impl_->RestartSessionOnEnvironment(session_id);
	});
}

void WebViewRuntime::DestroySession(uint64_t session_id)
{
	struct Completion {
		HANDLE event = nullptr;
		~Completion()
		{
			if (event)
				CloseHandle(event);
		}
	};
	auto completion = std::make_shared<Completion>();
	completion->event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!completion->event) {
		Log(LOG_WARNING, "MuteAd: 세션 종료 이벤트 생성 실패");
		return;
	}
	const bool posted = impl_->PostTask([this, session_id, completion] {
		auto it = impl_->sessions.find(session_id);
		if (it != impl_->sessions.end()) {
			impl_->TeardownSession(*it->second);
			impl_->sessions.erase(it);
		}
		for (auto &entry : impl_->envs) {
			auto &waiters = entry.second->waiters;
			waiters.erase(std::remove(waiters.begin(), waiters.end(), session_id), waiters.end());
		}
		impl_->RecomputeAudioOwners();
		impl_->CleanupUnusedEnvironments();
		if (completion->event)
			SetEvent(completion->event);
	});
	// The event handle is owned by `completion` and closed by its destructor once both the
	// caller and the UI-thread task have released it, so a timeout can never race with
	// SetEvent() on a closed handle.
	if (posted && WaitForSingleObject(completion->event, 8000) != WAIT_OBJECT_0) {
		Log(LOG_WARNING, "MuteAd: 세션 종료 대기 시간 초과 (id=%llu)",
		    static_cast<unsigned long long>(session_id));
	}
}

void WebViewRuntime::SetUrl(uint64_t session_id, const std::string &url)
{
	impl_->PostTask([this, session_id, url] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		const std::string from = !session->current_url.empty() ? session->current_url : session->desired_url;
		session->desired_url = url;
		impl_->ResetRecovery(session);
		Log(LOG_INFO, "MuteAd: SetUrl 이동 시작 (%s -> %s)", from.c_str(), url.c_str());
		if (!session->webview)
			return;
		const std::string script = FilterService::Instance().PageScriptForUrl(url);
		if (script.empty()) {
			impl_->UpdateScriptletForUrl(session, url, true);
			session->webview->Navigate(NavigableUrlOrBlank(url).c_str());
		} else {
			impl_->BeginInitialNavigationWithScriptlet(session, url, script);
		}
	});
}

void WebViewRuntime::SetDesiredUrl(uint64_t session_id, const std::string &url)
{
	impl_->PostTask([this, session_id, url] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->desired_url = url;
	});
}

void WebViewRuntime::SetInternalVolume(uint64_t session_id, int volume_percent)
{
	impl_->PostTask([this, session_id, volume_percent] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		const int clamped = std::max(0, std::min(100, volume_percent));
		const bool changed = session->internal_volume != clamped;
		session->internal_volume = clamped;
		if (changed)
			impl_->ApplyVolumeScript(session);
	});
}

void WebViewRuntime::Reload(uint64_t session_id)
{
	impl_->PostTask([this, session_id] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		impl_->ReloadSession(session);
	});
}

void WebViewRuntime::ReloadIgnoringCache(uint64_t session_id)
{
	impl_->PostTask([this, session_id] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		impl_->ReloadSession(session, true);
	});
}

void WebViewRuntime::SetSize(uint64_t session_id, uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
		return;
	impl_->PostTask([this, session_id, width, height] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->width = width;
		session->height = height;
		if (session->host_window) {
			SetWindowPos(session->host_window, HWND_BOTTOM, 0, 0,
				     static_cast<int>(PhysicalWindowSize(session->host_window, width)),
				     static_cast<int>(PhysicalWindowSize(session->host_window, height)),
				     SWP_NOACTIVATE | SWP_SHOWWINDOW);
		}
		if (session->popup_active && session->popup_hwnd) {
			// The popup keeps its own client size; OBS render stretches the captured popup to
			// the configured source dimensions.
			return;
		}
		if (session->root_visual) {
			session->root_visual.Size(winrt::Windows::Foundation::Numerics::float2{
				static_cast<float>(width), static_cast<float>(height)});
		}
		if (session->controller) {
			RECT bounds{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
			session->controller->put_Bounds(bounds);
		}
		if (session->capture)
			session->capture->Resize(width, height);
	});
}

void WebViewRuntime::SetFpsLimit(uint64_t session_id, uint32_t fps_limit)
{
	impl_->PostTask([this, session_id, fps_limit] {
		Session *session = impl_->FindSession(session_id);
		if (session && session->capture)
			session->capture->SetFpsLimit(fps_limit);
	});
}

void WebViewRuntime::SetStreamVisible(uint64_t session_id, bool visible)
{
	impl_->PostTask([this, session_id, visible] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->stream_visible = visible;
		if (visible)
			impl_->ResetRecovery(session);
		impl_->EvaluateSleep(session);
	});
}

void WebViewRuntime::SetSourceState(uint64_t session_id, bool active, bool showing)
{
	impl_->PostTask([this, session_id, active, showing] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->stream_active = active;
		session->stream_showing = showing;
		session->stream_visible = active && showing;
		if (session->stream_visible)
			impl_->ResetRecovery(session);
		impl_->EvaluateSleep(session);
	});
}

void WebViewRuntime::SetSleepMode(uint64_t session_id, SleepMode mode)
{
	impl_->PostTask([this, session_id, mode] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->sleep_mode = mode;
		impl_->EvaluateSleep(session);
	});
}

void WebViewRuntime::SetTransparent(uint64_t session_id, bool transparent)
{
	impl_->PostTask([this, session_id, transparent] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		session->transparent = transparent;
		impl_->ApplyBackgroundColor(session);
	});
}

void WebViewRuntime::SetBlockAds(uint64_t session_id, bool block_ads)
{
	impl_->PostTask([this, session_id, block_ads] {
		Session *session = impl_->FindSession(session_id);
		if (session)
			session->block_ads = block_ads;
	});
}

void WebViewRuntime::SetCustomCss(uint64_t session_id, const std::string &custom_css)
{
	impl_->PostTask([this, session_id, custom_css] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		const bool changed = session->custom_css != custom_css;
		session->custom_css = custom_css;
		if (changed)
			impl_->InjectPageCss(session_id, false);
	});
}

void WebViewRuntime::RefreshCosmetic(uint64_t session_id)
{
	impl_->PostTask([this, session_id] { impl_->InjectPageCss(session_id, true); });
}

void WebViewRuntime::RefreshAllFilters()
{
	impl_->PostTask([this] {
		auto ignore = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
			[](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });
		for (auto &entry : impl_->sessions) {
			Session *session = entry.second.get();
			if (!session)
				continue;
			impl_->InjectPageCss(session->id, true);
			if (!session->webview)
				continue;
			impl_->UpdateScriptletForUrl(
				session, session->current_url.empty() ? session->desired_url : session->current_url, true);
			// Apply the freshly computed scriptlet to the already-open document too (the
			// DocumentCreated registration covers the next navigation).
			if (!session->scriptlet_script.empty()) {
				const std::wstring script = Utf8ToWide(session->scriptlet_script);
				session->webview->ExecuteScript(script.c_str(), ignore.Get());
			}
		}
	});
}

void WebViewRuntime::ReloadAll()
{
	impl_->PostTask([this] {
		for (auto &entry : impl_->sessions) {
			if (entry.second)
				impl_->ReloadSession(entry.second.get());
		}
	});
}

void WebViewRuntime::SendMouseClick(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, int32_t type,
				    bool mouse_up, uint32_t click_count)
{
	impl_->PostTask([this, session_id, x, y, modifiers, type, mouse_up, click_count] {
		Session *session = impl_->FindSession(session_id);
		if (!session || !session->composition)
			return;
		impl_->TouchInteraction(session);
		PendingMouseEvent event{x, y, modifiers, type, mouse_up, click_count};
		const uint64_t now = GetTickCount64();
		if (!mouse_up && session->last_backspace_tick != 0 &&
		    now - session->last_backspace_tick <= kBackspaceClickGuardMs) {
			// WebView2 #5808/#5809: clicking immediately after deleting an IME composition
			// with Backspace could race TSF state. Defer that click by a short grace period.
			session->pending_mouse.push_back(event);
			if (session->host_window)
				SetTimer(session->host_window, kDeferredMouseTimerId, kDeferredMouseDelayMs, nullptr);
			return;
		}
		if (!session->pending_mouse.empty()) {
			session->pending_mouse.push_back(event);
			return;
		}
		impl_->SendMouseClickNow(session, event);
	});
}

void WebViewRuntime::SendMouseMove(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, bool mouse_leave)
{
	impl_->PostTask([this, session_id, x, y, modifiers, mouse_leave] {
		Session *session = impl_->FindSession(session_id);
		if (!session || !session->composition)
			return;
		impl_->TouchInteraction(session);
		const POINT point = impl_->ToClientPoint(session, x, y);
		const uint32_t keys = impl_->MouseVirtualKeys(session, modifiers, true);
		const auto virtual_keys = static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys);
		if (mouse_leave) {
			const POINT leave_point =
				session->has_last_mouse_point ? session->last_mouse_point : point;
			session->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE, virtual_keys, 0,
							     leave_point);
			return;
		}
		session->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE, virtual_keys, 0, point);
		session->last_mouse_point = point;
		session->has_last_mouse_point = true;
	});
}

void WebViewRuntime::SendMouseWheel(uint64_t session_id, int32_t x, int32_t y, uint32_t modifiers, int32_t x_delta,
				    int32_t y_delta)
{
	impl_->PostTask([this, session_id, x, y, modifiers, x_delta, y_delta] {
		Session *session = impl_->FindSession(session_id);
		if (!session || !session->composition)
			return;
		if (x_delta == 0 && y_delta == 0)
			return;
		impl_->TouchInteraction(session);
		const POINT point = impl_->ToClientPoint(session, x, y);
		const uint32_t keys = impl_->MouseVirtualKeys(session, modifiers, true);
		const auto virtual_keys = static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys);
		if (y_delta != 0) {
			session->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL, virtual_keys,
							     static_cast<UINT32>(y_delta), point);
		}
		if (x_delta != 0) {
			session->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL,
							     virtual_keys, static_cast<UINT32>(x_delta), point);
		}
		session->last_mouse_point = point;
		session->has_last_mouse_point = true;
	});
}

void WebViewRuntime::SendKey(uint64_t session_id, const KeyInput &key, bool key_up)
{
	impl_->PostTask([this, session_id, key, key_up] {
		Session *session = impl_->FindSession(session_id);
		if (!session || !session->webview)
			return;
		impl_->TouchInteraction(session);
		const uint32_t vk = key.native_vkey & 0xFFu;
		if (vk == 0x08)
			session->last_backspace_tick = GetTickCount64();
		if (!key_up) {
			bool repeat = false;
			// Non-ASCII text (e.g. Korean IME commits) is delivered via Input.insertText and
			// ignored on key_up, so it must never be tracked in pressed_keys.
			if (!HasNonAscii(key.text)) {
				for (const KeyInput &pressed : session->pressed_keys) {
					if ((vk != 0 && (pressed.native_vkey & 0xFFu) == vk) ||
					    (vk == 0 && !key.text.empty() && pressed.text == key.text)) {
						repeat = true;
						break;
					}
				}
				if (!repeat)
					session->pressed_keys.push_back(key);
			}
			impl_->DispatchKeyDown(session, key, repeat);
			return;
		}
		KeyInput release = key;
		for (auto it = session->pressed_keys.begin(); it != session->pressed_keys.end(); ++it) {
			const bool match = vk != 0 && (((*it).native_vkey & 0xFFu) == vk);
			const bool text_match = vk == 0 && !key.text.empty() && it->text == key.text;
			const bool fallback = it + 1 == session->pressed_keys.end() && vk == 0 && key.text.empty();
			if (match || text_match || fallback) {
				release = *it;
				session->pressed_keys.erase(it);
				break;
			}
		}
		impl_->DispatchKeyUp(session, release);
	});
}

void WebViewRuntime::SendFocus(uint64_t session_id, bool focus)
{
	impl_->PostTask([this, session_id, focus] {
		Session *session = impl_->FindSession(session_id);
		if (!session || !session->controller)
			return;
		if (focus) {
			impl_->TouchInteraction(session);
			session->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
		} else {
			impl_->ReleaseInputs(session, true);
		}
	});
}

void WebViewRuntime::ToggleInteractWindow(uint64_t session_id)
{
	impl_->PostTask([this, session_id] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		if (session->popup_active && session->popup_hwnd)
			impl_->RequestCloseInteractWindow(session, true);
		else
			impl_->OpenInteractWindow(session);
	});
}

void WebViewRuntime::ClearBrowsingData(std::function<void(BrowsingDataClearResult result)> callback)
{
	auto completion = std::make_shared<std::function<void(BrowsingDataClearResult)>>(std::move(callback));
	if (!Available()) {
		std::thread([completion] {
			const bool ok = DeleteWebView2UserDataFolders();
			if (completion && *completion) {
				(*completion)(ok ? BrowsingDataClearResult::Cleared
						 : BrowsingDataClearResult::Failed);
			}
		}).detach();
		return;
	}
	const bool posted = impl_->PostTask([this, completion] { impl_->ClearBrowsingDataUI(*completion); });
	if (!posted) {
		std::thread([completion] {
			const bool ok = DeleteWebView2UserDataFolders();
			if (completion && *completion) {
				(*completion)(ok ? BrowsingDataClearResult::Cleared
						 : BrowsingDataClearResult::Failed);
			}
		}).detach();
	}
}

} // namespace mutead
