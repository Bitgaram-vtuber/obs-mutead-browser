// SPDX-License-Identifier: 0BSD

#include "webview-runtime.hpp"

#include "filter-service.hpp"

#include <dcomp.h>
#include <shellapi.h>
#include <wrl.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/implements.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace mutead {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

enum : UINT {
	WM_MUTEAD_TASK = WM_APP + 0x41,
	WM_MUTEAD_QUIT = WM_APP + 0x42,
};

constexpr wchar_t kHostWindowClass[] = L"MuteAdHostWindow";
constexpr wchar_t kTaskWindowClass[] = L"MuteAdTaskWindow";
constexpr uint32_t kMaxRecoveriesPerWindow = 3;
constexpr uint64_t kRecoveryWindowMs = 60000;

// Browser switches: no first-run/background/sync/extension/translation/notification traffic,
// media may autoplay without a user gesture (required for OBS browser sources), and Edge's
// own popup blocker is disabled because MuteAd decides popups itself.
constexpr wchar_t kBrowserArguments[] =
	L"--disable-features=msWebOOUI,msPdfOOUI,msSmartScreenProtection,Translate,msEdgeTranslate,"
	L"msEdgeSidebarV2,msEdgeCollections,msEdgeShoppingAssistant,msEdgeIdentityFRE,msUndersideButton "
	L"--disable-background-networking --disable-component-update --disable-sync --disable-extensions "
	L"--disable-default-apps --no-first-run --disable-notifications --disable-popup-blocking "
	L"--autoplay-policy=no-user-gesture-required";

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

bool IsNetworkUrl(const std::string &url)
{
	return IsHttpLikeUrl(url) || StartsWithNoCase(url, "ws://") || StartsWithNoCase(url, "wss://");
}

bool IsNavigableUrl(const std::string &url)
{
	return IsHttpLikeUrl(url) || StartsWithNoCase(url, "file://") || StartsWithNoCase(url, "about:blank");
}

const char *ResourceTypeForContext(COREWEBVIEW2_WEB_RESOURCE_CONTEXT context)
{
	switch (context) {
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT:
		return "document";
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
		return "xmlhttprequest";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FETCH:
		return "xhr";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_EVENT_SOURCE:
		return "xhr";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_WEBSOCKET:
		return "websocket";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_PING:
		return "ping";
	case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_CSP_VIOLATION_REPORT:
		return "csp_report";
	default:
		return "object";
	}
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

struct Session {
	uint64_t id = 0;
	std::shared_ptr<SessionShared> shared;
	std::shared_ptr<WgcCapture> capture;
	WebViewRuntime::WindowReadyCallback on_window_ready;

	// Host window (owned by the UI thread).
	HWND host_window = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;

	// Desired/current state.
	std::string desired_url;
	std::string current_url;
	std::string custom_css;
	bool transparent = false;
	bool block_ads = true;
	bool stream_visible = true;
	SleepMode sleep_mode = SleepMode::Auto;

	// WebView2 / DirectComposition objects.
	ComPtr<ICoreWebView2Environment> env_ref;
	ComPtr<IDCompositionDevice> dcomp;
	ComPtr<IDCompositionTarget> dcomp_target;
	ComPtr<IDCompositionVisual> root_visual;
	ComPtr<ICoreWebView2CompositionController> composition;
	ComPtr<ICoreWebView2Controller> controller;
	ComPtr<ICoreWebView2Controller2> controller2;
	ComPtr<ICoreWebView2> webview;
	ComPtr<ICoreWebView2_3> webview3;
	ComPtr<ICoreWebView2_8> webview8;

	bool controller_ready = false;
	bool suspending = false;

	// Recovery budget (per session, 3 attempts per 60 seconds).
	uint64_t recovery_window_start = 0;
	uint32_t recovery_attempts = 0;
	bool recovery_exhausted = false;
};

} // namespace

struct WebViewRuntime::Impl {
	std::thread thread;
	HANDLE ready_event = nullptr;
	std::atomic<bool> started{false};
	std::atomic<bool> available{false};
	std::wstring browser_version;
	std::atomic<uint64_t> next_session_id{1};
	std::atomic<uint32_t> browser_pid{0};

	// Written by ThreadMain before `started` is published; read by other threads afterwards.
	HWND message_window = nullptr;

	// UI thread only.
	bool com_initialized = false;
	std::wstring user_data_folder;
	std::wstring realtime_hook_js;
	ComPtr<ICoreWebView2Environment> environment;
	bool environment_creating = false;
	uint32_t env_generation = 0;
	std::vector<uint64_t> env_waiters;
	std::map<uint64_t, std::unique_ptr<Session>> sessions;
	uint64_t browser_recovery_window_start = 0;
	uint32_t browser_recovery_attempts = 0;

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
			     const std::shared_ptr<SessionShared> &shared,
			     WebViewRuntime::WindowReadyCallback on_window_ready);
	void TeardownSession(Session &session);
	void EnsureEnvironment(uint64_t id);
	void BeginControllerCreation(uint64_t id);
	void OnControllerCreated(uint64_t id, HRESULT result, ICoreWebView2CompositionController *composition);
	void CloseController(Session *session);
	void ApplySettings(Session *session);
	void ApplyBackgroundColor(Session *session);
	void RegisterEventHandlers(Session *session);
	void OnWebResourceRequested(uint64_t id, ICoreWebView2WebResourceRequestedEventArgs *args);
	void OnNewWindowRequested(uint64_t id, ICoreWebView2NewWindowRequestedEventArgs *args);
	void OnProcessFailed(uint64_t id, ICoreWebView2ProcessFailedEventArgs *args);
	void RecoverSession(uint64_t id, COREWEBVIEW2_PROCESS_FAILED_KIND kind);
	void OnWebMessageReceived(uint64_t id, ICoreWebView2WebMessageReceivedEventArgs *args);
	void OnAudioPlayingChanged(uint64_t id);
	void OnNavigationStarting(uint64_t id, ICoreWebView2NavigationStartingEventArgs *args);
	void OnNavigationCompleted(uint64_t id, ICoreWebView2NavigationCompletedEventArgs *args);
	void InjectPageCss(uint64_t id);
	void EvaluateSleep(Session *session);
	void ResetRecovery(Session *session);
	void UpdateBrowserProcessId();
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

void WebViewRuntime::Impl::ThreadMain()
{
	// STA: WebView2 controllers and the composition controller require an STA with a pump.
	com_initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));

	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW host_class{};
	host_class.cbSize = sizeof(host_class);
	host_class.lpfnWndProc = DefWindowProcW;
	host_class.hInstance = instance;
	host_class.lpszClassName = kHostWindowClass;
	RegisterClassExW(&host_class);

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
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	// WM_QUIT: tear down any session that was not explicitly destroyed.
	for (auto &entry : sessions)
		TeardownSession(*entry.second);
	sessions.clear();
	env_waiters.clear();
	environment.Reset();
	environment_creating = false;
	if (message_window) {
		DestroyWindow(message_window);
		message_window = nullptr;
	}
	if (com_initialized) {
		CoUninitialize();
		com_initialized = false;
	}
}

void WebViewRuntime::Impl::CreateSessionUI(uint64_t id, uint32_t width, uint32_t height, uint32_t fps_limit,
					   const std::string &url, const std::shared_ptr<SessionShared> &shared,
					   WebViewRuntime::WindowReadyCallback on_window_ready)
{
	auto session = std::make_unique<Session>();
	session->id = id;
	session->shared = shared;
	session->on_window_ready = std::move(on_window_ready);
	session->width = std::max<uint32_t>(16, width);
	session->height = std::max<uint32_t>(16, height);
	session->desired_url = url;
	session->custom_css.clear();
	session->stream_visible = true;

	// Host window: hidden from the taskbar/Alt-Tab, never activated, no redirection bitmap
	// (content is presented purely through DirectComposition), and parked off-screen.
	const DWORD ex_style = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP;
	HWND host = CreateWindowExW(ex_style, kHostWindowClass, L"MuteAd", WS_POPUP, -32000, -32000,
				    static_cast<int>(session->width), static_cast<int>(session->height), nullptr, nullptr,
				    GetModuleHandleW(nullptr), nullptr);
	if (!host) {
		Log(LOG_ERROR, "MuteAd: 호스트 창 생성 실패 (%lu)", GetLastError());
		return;
	}
	session->host_window = host;
	ShowWindow(host, SW_SHOWNOACTIVATE);

	// DirectComposition visual tree: the WebView2 CompositionController renders into it.
	HRESULT hr = DCompositionCreateDevice(nullptr, IID_PPV_ARGS(session->dcomp.GetAddressOf()));
	if (SUCCEEDED(hr))
		hr = session->dcomp->CreateTargetForHwnd(host, TRUE, session->dcomp_target.GetAddressOf());
	if (SUCCEEDED(hr))
		hr = session->dcomp->CreateVisual(session->root_visual.GetAddressOf());
	if (SUCCEEDED(hr))
		hr = session->dcomp_target->SetRoot(session->root_visual.Get());
	if (SUCCEEDED(hr))
		hr = session->dcomp->Commit();
	if (FAILED(hr)) {
		Log(LOG_ERROR, "MuteAd: DirectComposition 초기화 실패 (%s)", HrString(hr).c_str());
		DestroyWindow(host);
		return;
	}

	// WGC window capture of the composed host window.
	session->capture = std::make_shared<WgcCapture>(fps_limit);
	if (!session->capture->Start(host, session->width, session->height)) {
		Log(LOG_WARNING, "MuteAd: WGC 캡처 시작 실패 — 소스가 비어 있게 표시됩니다");
	}

	std::shared_ptr<WgcCapture> capture = session->capture;
	const uint64_t session_id = id;
	sessions[id] = std::move(session);

	if (on_window_ready)
		on_window_ready(session_id, host, capture);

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
	if (session.capture)
		session.capture->DetachAndReleaseDevice();

	// (2) Environment reference held by this session.
	session.env_ref.Reset();

	// (3) Controller / Composition.
	session.controller_ready = false;
	session.suspending = false;
	if (session.composition)
		session.composition->put_RootVisualTarget(nullptr);
	if (session.controller)
		session.controller->Close();
	session.webview8.Reset();
	session.webview3.Reset();
	session.webview.Reset();
	session.controller2.Reset();
	session.controller.Reset();
	session.composition.Reset();
	session.root_visual.Reset();
	session.dcomp_target.Reset();
	session.dcomp.Reset();

	// (4) WGC session / frame pool (+ remaining WinRT references), then the host window.
	if (session.capture)
		session.capture->Stop();
	if (session.host_window) {
		DestroyWindow(session.host_window);
		session.host_window = nullptr;
	}
}

void WebViewRuntime::Impl::EnsureEnvironment(uint64_t id)
{
	if (!FindSession(id))
		return;
	if (environment) {
		BeginControllerCreation(id);
		return;
	}
	if (std::find(env_waiters.begin(), env_waiters.end(), id) == env_waiters.end())
		env_waiters.push_back(id);
	if (environment_creating)
		return;
	environment_creating = true;
	const uint32_t generation = ++env_generation;

	ComPtr<CoreWebView2EnvironmentOptions> options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
	if (options) {
		options->put_AdditionalBrowserArguments(kBrowserArguments);
		options->put_AllowSingleSignOnUsingOSPrimaryAccount(FALSE);
		ComPtr<ICoreWebView2EnvironmentOptions6> options6;
		if (SUCCEEDED(options.As(&options6)))
			options6->put_AreBrowserExtensionsEnabled(FALSE);
	}

	auto handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
		[this, generation](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
			if (generation != env_generation)
				return S_OK; // stale completion after a browser-process recovery
			environment_creating = false;
			if (FAILED(result) || !env) {
				Log(LOG_ERROR, "MuteAd: WebView2 환경 생성 실패 (%s)", HrString(result).c_str());
				env_waiters.clear();
				return S_OK;
			}
			environment = env;
			environment_creating = false;
			UpdateBrowserProcessId();
			std::vector<uint64_t> waiters;
			waiters.swap(env_waiters);
			for (uint64_t waiter : waiters) {
				if (FindSession(waiter))
					BeginControllerCreation(waiter);
			}
			return S_OK;
		});
	const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, user_data_folder.c_str(), options.Get(),
								    handler.Get());
	if (FAILED(hr)) {
		Log(LOG_ERROR, "MuteAd: CreateCoreWebView2EnvironmentWithOptions 실패 (%s)", HrString(hr).c_str());
		environment_creating = false;
		env_waiters.clear();
	}
}

void WebViewRuntime::Impl::BeginControllerCreation(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session || !environment || !session->host_window)
		return;
	if (session->composition)
		return;
	ComPtr<ICoreWebView2Environment3> environment3;
	if (FAILED(environment.As(&environment3)) || !environment3) {
		Log(LOG_ERROR, "MuteAd: ICoreWebView2Environment3를 사용할 수 없습니다 (WebView2 Runtime 업데이트 필요)");
		return;
	}
	// Keep a per-session environment reference so teardown can release it in the required order.
	session->env_ref = environment;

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
		controller3->put_ShouldDetectMonitorScaleChanges(FALSE);
	}
	ApplyBackgroundColor(session);

	const HRESULT visual_hr = session->composition->put_RootVisualTarget(session->root_visual.Get());
	if (FAILED(visual_hr))
		Log(LOG_WARNING, "MuteAd: 루트 비주얼 연결 실패 (%s)", HrString(visual_hr).c_str());
	session->dcomp->Commit();

	HRESULT hr = session->controller->get_CoreWebView2(session->webview.GetAddressOf());
	if (FAILED(hr) || !session->webview) {
		Log(LOG_ERROR, "MuteAd: ICoreWebView2를 얻지 못했습니다 (%s)", HrString(hr).c_str());
		CloseController(session);
		return;
	}
	session->webview.As(&session->webview3);
	session->webview.As(&session->webview8);

	ApplySettings(session);
	RegisterEventHandlers(session);
	UpdateBrowserProcessId();
	session->controller_ready = true;
	session->shared->page_loaded.store(false);

	session->webview->Navigate(NavigableUrlOrBlank(session->desired_url).c_str());
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::CloseController(Session *session)
{
	session->controller_ready = false;
	session->suspending = false;
	if (session->composition)
		session->composition->put_RootVisualTarget(nullptr);
	if (session->controller)
		session->controller->Close();
	session->webview8.Reset();
	session->webview3.Reset();
	session->webview.Reset();
	session->controller2.Reset();
	session->controller.Reset();
	session->composition.Reset();
	session->env_ref.Reset();
	if (session->shared) {
		session->shared->page_loaded.store(false);
		session->shared->audio_playing.store(false);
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
	const uint64_t id = session->id;
	EventRegistrationToken token{};

	// Network-stage ad blocking only (WebResourceRequested), never page-script rewriting.
	webview->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
	webview->add_WebResourceRequested(
		Callback<ICoreWebView2WebResourceRequestedEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
				OnWebResourceRequested(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_NewWindowRequested(
		Callback<ICoreWebView2NewWindowRequestedEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
				OnNewWindowRequested(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_PermissionRequested(
		Callback<ICoreWebView2PermissionRequestedEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) -> HRESULT {
				if (args)
					args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_ProcessFailed(
		Callback<ICoreWebView2ProcessFailedEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args) -> HRESULT {
				OnProcessFailed(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_WebMessageReceived(
		Callback<ICoreWebView2WebMessageReceivedEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
				OnWebMessageReceived(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_NavigationStarting(
		Callback<ICoreWebView2NavigationStartingEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
				OnNavigationStarting(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	webview->add_NavigationCompleted(
		Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[this, id](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
				OnNavigationCompleted(id, args);
				return S_OK;
			})
			.Get(),
		&token);

	ComPtr<ICoreWebView2_2> webview2;
	if (SUCCEEDED(webview->QueryInterface(IID_PPV_ARGS(webview2.GetAddressOf())))) {
		webview2->add_DOMContentLoaded(
			Callback<ICoreWebView2DOMContentLoadedEventHandler>(
				[this, id](ICoreWebView2 *, ICoreWebView2DOMContentLoadedEventArgs *) -> HRESULT {
					InjectPageCss(id);
					return S_OK;
				})
				.Get(),
			&token);
	}

	if (session->webview8) {
		session->webview8->add_IsDocumentPlayingAudioChanged(
			Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
				[this, id](ICoreWebView2 *, IUnknown *) -> HRESULT {
					OnAudioPlayingChanged(id);
					return S_OK;
				})
				.Get(),
			&token);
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

void WebViewRuntime::Impl::OnWebResourceRequested(uint64_t id, ICoreWebView2WebResourceRequestedEventArgs *args)
{
	Session *session = FindSession(id);
	if (!session || !args || !session->block_ads || !environment)
		return;

	ComPtr<ICoreWebView2WebResourceRequest> request;
	if (FAILED(args->get_Request(request.GetAddressOf())) || !request)
		return;
	CoTaskString uri;
	if (FAILED(request->get_Uri(&uri.value)) || !uri.value)
		return;
	const std::string url = WideToUtf8(uri.value);
	if (!IsNetworkUrl(url))
		return;

	COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_OTHER;
	args->get_ResourceContext(&context);
	const char *type = ResourceTypeForContext(context);

	CoTaskString method;
	if (FAILED(request->get_Method(&method.value)) || !method.value) {
		if (method.value) {
			CoTaskMemFree(method.value);
			method.value = nullptr;
		}
	}
	const std::string method_text = method.value ? WideToUtf8(method.value) : std::string("GET");

	if (!FilterService::Instance().ffi().CheckRequest(url, session->current_url, type, method_text.c_str()))
		return;

	ComPtr<ICoreWebView2WebResourceResponse> response;
	const HRESULT hr = environment->CreateWebResourceResponse(nullptr, 403, L"Blocked by MuteAd",
								   L"Content-Type: text/plain\r\n", response.GetAddressOf());
	if (SUCCEEDED(hr) && response)
		args->put_Response(response.Get());

	const uint64_t count = session->shared->blocked_requests.fetch_add(1) + 1;
	Log(LOG_DEBUG, "MuteAd: 차단 #%llu [%s] %s", static_cast<unsigned long long>(count), type, url.c_str());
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
	// Every session shares the single WebView2 browser process, so any live webview can
	// report its pid. Used by WASAPI process-loopback capture for the OBS audio mixer.
	for (const auto &entry : sessions) {
		const auto &session = entry.second;
		if (!session || !session->webview)
			continue;
		UINT32 pid = 0;
		if (SUCCEEDED(session->webview->get_BrowserProcessId(&pid)) && pid != 0) {
			if (browser_pid.exchange(pid, std::memory_order_acq_rel) != pid)
				Log(LOG_INFO, "MuteAd: WebView2 브라우저 프로세스 PID=%u", pid);
			return;
		}
	}
}

void WebViewRuntime::Impl::RecoverSession(uint64_t id, COREWEBVIEW2_PROCESS_FAILED_KIND kind)
{
	Session *session = FindSession(id);
	if (!session || !session->controller)
		return;
	const uint64_t now = GetTickCount64();

	if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
		// The browser process is shared by every session: rebuild the environment and all
		// controllers together, bounded to 3 recoveries per 60 seconds.
		if (browser_recovery_window_start == 0 || now - browser_recovery_window_start > kRecoveryWindowMs) {
			browser_recovery_window_start = now;
			browser_recovery_attempts = 0;
		}
		if (browser_recovery_attempts >= kMaxRecoveriesPerWindow) {
			Log(LOG_ERROR, "MuteAd: 브라우저 프로세스 복구 상한(3회/60초) 도달 — 자동 복구를 중단합니다.");
			return;
		}
		++browser_recovery_attempts;
		session->shared->recoveries.fetch_add(1);

		std::vector<uint64_t> ids;
		ids.reserve(sessions.size());
		for (const auto &entry : sessions)
			ids.push_back(entry.first);

		// Invalidate any in-flight environment creation from the dead browser process.
		++env_generation;
		environment.Reset();
		environment_creating = false;
		env_waiters.clear();
		for (uint64_t other : ids) {
			Session *target = FindSession(other);
			if (!target)
				continue;
			CloseController(target);
			EnsureEnvironment(other);
		}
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
		session->shared->audio_playing.store(playing != FALSE);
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
	session->shared->page_loaded.store(false);
	session->shared->ws_connections.store(0);
	session->shared->es_connections.store(0);
	session->shared->audio_playing.store(false);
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
	InjectPageCss(id);
	EvaluateSleep(session);
}

void WebViewRuntime::Impl::InjectPageCss(uint64_t id)
{
	Session *session = FindSession(id);
	if (!session || !session->webview)
		return;

	auto ignore = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
		[](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });

	// Minimal cosmetic CSS (selector hiding) computed by the Rust core for this URL.
	const std::string cosmetic = FilterService::Instance().ffi().CosmeticScript(session->current_url);
	if (!cosmetic.empty()) {
		const std::wstring script = Utf8ToWide(cosmetic);
		session->webview->ExecuteScript(script.c_str(), ignore.Get());
	}

	// User custom CSS from the source properties.
	if (!session->custom_css.empty()) {
		std::wstring script =
			L"(function(){try{var e=document.getElementById('mutead-custom-css');if(!e){e=document.createElement('style');"
			L"e.id='mutead-custom-css';var h=document.head||document.documentElement;if(h){h.appendChild(e);}}"
			L"if(e){e.textContent=\"";
		script += JsonEscapeWide(Utf8ToWide(session->custom_css));
		script += L"\";}}catch(x){}})();";
		session->webview->ExecuteScript(script.c_str(), ignore.Get());
	}
}

void WebViewRuntime::Impl::EvaluateSleep(Session *session)
{
	if (!session->controller)
		return;

	const bool hidden = !session->stream_visible;
	bool full_suspend = false;
	bool pause_capture = false;

	if (hidden) {
		switch (session->sleep_mode) {
		case SleepMode::Always:
			// Always full sleep when hidden, regardless of audio or realtime connections.
			full_suspend = true;
			pause_capture = true;
			break;
		case SleepMode::Off:
			break;
		case SleepMode::Auto: {
			const bool audio = session->shared->audio_playing.load();
			const bool realtime = session->shared->ws_connections.load() > 0 ||
					      session->shared->es_connections.load() > 0;
			if (audio) {
				// Never sleep while the page is playing audio.
				full_suspend = false;
				pause_capture = false;
			} else if (realtime) {
				// WebSocket/EventSource page: stop WGC capture only, skip TrySuspend,
				// keep the page visible and running without refreshing.
				full_suspend = false;
				pause_capture = true;
			} else {
				full_suspend = true;
				pause_capture = true;
			}
			break;
		}
		}
	}

	if (session->capture)
		session->capture->SetEnabled(!pause_capture);
	session->shared->capture_active.store(!pause_capture);

	if (!full_suspend) {
		if (session->shared->suspended.load()) {
			if (session->webview3)
				session->webview3->Resume();
			session->shared->suspended.store(false);
			Log(LOG_DEBUG, "MuteAd: WebView2 절전 해제(Resume)");
		}
		session->controller->put_IsVisible(TRUE);
		session->suspending = false;
		return;
	}

	// Full sleep: hide the WebView from composition, then TrySuspend. On wake the page is
	// resumed with Resume() and capture restarts — never by refreshing the page.
	session->controller->put_IsVisible(FALSE);
	if (!session->shared->suspended.load() && !session->suspending && session->webview3) {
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

uint32_t WebViewRuntime::BrowserProcessId() const
{
	return impl_->browser_pid.load(std::memory_order_acquire);
}

uint64_t WebViewRuntime::NextSessionId()
{
	return impl_->next_session_id.fetch_add(1, std::memory_order_relaxed);
}

void WebViewRuntime::CreateSession(uint64_t session_id, uint32_t width, uint32_t height, uint32_t fps_limit,
				   const std::string &url, const std::shared_ptr<SessionShared> &shared,
				   WindowReadyCallback on_window_ready)
{
	if (!shared || !Available())
		return;
	impl_->PostTask([this, session_id, width, height, fps_limit, url, shared,
			 ready = std::move(on_window_ready)]() mutable {
		impl_->CreateSessionUI(session_id, width, height, fps_limit, url, shared, std::move(ready));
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
		impl_->env_waiters.erase(
			std::remove(impl_->env_waiters.begin(), impl_->env_waiters.end(), session_id),
			impl_->env_waiters.end());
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
		session->desired_url = url;
		impl_->ResetRecovery(session);
		if (session->webview)
			session->webview->Navigate(NavigableUrlOrBlank(url).c_str());
	});
}

void WebViewRuntime::Reload(uint64_t session_id)
{
	impl_->PostTask([this, session_id] {
		Session *session = impl_->FindSession(session_id);
		if (!session)
			return;
		impl_->ResetRecovery(session);
		if (session->webview)
			session->webview->Reload();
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
			SetWindowPos(session->host_window, nullptr, -32000, -32000, static_cast<int>(width),
				     static_cast<int>(height), SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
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
			impl_->InjectPageCss(session_id);
	});
}

void WebViewRuntime::RefreshCosmetic(uint64_t session_id)
{
	impl_->PostTask([this, session_id] { impl_->InjectPageCss(session_id); });
}

void WebViewRuntime::ReloadAll()
{
	impl_->PostTask([this] {
		for (auto &entry : impl_->sessions) {
			if (entry.second && entry.second->webview)
				entry.second->webview->Reload();
		}
	});
}

} // namespace mutead
