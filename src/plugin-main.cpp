// SPDX-License-Identifier: BlueOak-1.0.0
// MuteAd OBS Studio plugin entry point.

#include "filter-service.hpp"
#include "mutead-source.hpp"
#include "webview-runtime.hpp"

#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")

bool obs_module_load(void)
{
	if (!mutead::WebViewRuntime::Instance().Start()) {
		blog(LOG_WARNING,
		     "[MuteAd] Microsoft Edge WebView2 Runtime을 찾을 수 없어 플러그인을 비활성화합니다. "
		     "WebView2 Evergreen Runtime을 설치한 뒤 OBS를 다시 시작하세요.");
		return false;
	}

	mutead::FilterService::Instance().Start();
	obs_register_source(mutead::MuteAdSourceInfo());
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
	blog(LOG_INFO, "[MuteAd] 플러그인 언로드 완료");
}
