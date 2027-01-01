// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// MuteAd OBS Studio plugin entry point.

#include "filter-service.hpp"
#include "mutead-source.hpp"
#include "settings-dialog.hpp"
#include "webview-runtime.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")

namespace {

void OnToolsSettingsClicked(void *)
{
	mutead::OpenSettingsDialog();
}

void OnToolsWebView2GuideClicked(void *)
{
	mutead::ShowWebView2MissingGuide();
}

} // namespace

bool obs_module_load(void)
{
	if (!mutead::WebViewRuntime::Instance().Start()) {
		// Keep the module loaded with a friendly guide menu item instead of a hard failure.
		blog(LOG_WARNING, "[MuteAd] %s", obs_module_text("MuteAd.WebView2.Missing.Log"));
		obs_frontend_add_tools_menu_item(obs_module_text("MuteAd.Tools.WebView2Guide"),
						 OnToolsWebView2GuideClicked, nullptr);
		return true;
	}

	mutead::FilterService::Instance().Start();
	// When the background worker refreshes the cached crackle userscript, re-apply page
	// scripts to all open sessions (and ExecuteScript on the current document).
	mutead::FilterService::Instance().SetUserscriptUpdatedCallback(
		[] { mutead::WebViewRuntime::Instance().RefreshAllFilters(); });
	obs_register_source(mutead::MuteAdSourceInfo());
	obs_frontend_add_tools_menu_item(obs_module_text("MuteAd.Tools.Settings"), OnToolsSettingsClicked, nullptr);
	blog(LOG_INFO, "[MuteAd] 플러그인 로드 완료 (WebView2 %s, ABI v%u)",
	     mutead::WebViewRuntime::Instance().BrowserVersion().c_str(), mutead::AbiVersion());
	return true;
}

void obs_module_unload(void)
{
	// Stop the WebView2 UI thread first so it can no longer call into the filter engine,
	// then stop the filter download worker.
	mutead::WebViewRuntime::Instance().Stop();
	mutead::FilterService::Instance().Shutdown();
	mutead::FilterService::Instance().SetUserscriptUpdatedCallback(nullptr);
	blog(LOG_INFO, "[MuteAd] 플러그인 언로드 완료");
}
