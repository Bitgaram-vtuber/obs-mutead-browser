// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// MuteAd OBS Studio plugin entry point.

#include "filter-service.hpp"
#include "mutead-source.hpp"
#include "settings-dialog.hpp"
#include "webview-runtime.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>

#include <QAction>
#include <QByteArray>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstring>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")

namespace {

std::atomic<QAction *> g_tools_settings_action{nullptr};
std::atomic<bool> g_update_available{false};

QString ToolsMenuLabel(bool available)
{
	const char *key = available ? "MuteAd.Tools.Settings.UpdateAvailable" : "MuteAd.Tools.Settings";
	return QString::fromUtf8(obs_module_text(key));
}

bool RefreshMuteAdSourceProperties(void *, obs_source_t *source)
{
	if (source) {
		const char *id = obs_source_get_id(source);
		if (id && std::strcmp(id, "mutead_browser_source") == 0)
			obs_source_update_properties(source);
	}
	return true;
}

void OnUpdateStateTask(void *)
{
	QAction *action = g_tools_settings_action.load(std::memory_order_acquire);
	if (!action)
		return;
	const bool available = g_update_available.load(std::memory_order_acquire);
	action->setText(ToolsMenuLabel(available));
	obs_enum_sources(RefreshMuteAdSourceProperties, nullptr);
}

void OnUpdateAvailableFromWorker(bool available)
{
	g_update_available.store(available, std::memory_order_release);
	if (!g_tools_settings_action.load(std::memory_order_acquire))
		return;
	obs_queue_task(OBS_TASK_UI, OnUpdateStateTask, nullptr, false);
}

void OnFrontendEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		mutead::FilterService::Instance().ScheduleStartupUpdateCheck();
}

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
	const bool initial_update = mutead::FilterService::Instance().GetCachedUpdateInfo().has_update;
	g_update_available.store(initial_update, std::memory_order_release);
	const QByteArray initial_label = ToolsMenuLabel(initial_update).toUtf8();
	if (QAction *action = static_cast<QAction *>(
		    obs_frontend_add_tools_menu_qaction(initial_label.constData()))) {
		action->setMenuRole(QAction::NoRole);
		QObject::connect(action, &QAction::triggered, action,
				 [](bool) { mutead::OpenSettingsDialog(); });
		g_tools_settings_action.store(action, std::memory_order_release);
		mutead::FilterService::Instance().SetUpdateAvailableCallback(OnUpdateAvailableFromWorker);
	} else {
		obs_frontend_add_tools_menu_item(obs_module_text("MuteAd.Tools.Settings"),
						 OnToolsSettingsClicked, nullptr);
	}
	obs_frontend_add_event_callback(OnFrontendEvent, nullptr);
	blog(LOG_INFO, "[MuteAd] 플러그인 로드 완료 (WebView2 %s, ABI v%u)",
	     mutead::WebViewRuntime::Instance().BrowserVersion().c_str(), mutead::AbiVersion());
	return true;
}

void obs_module_unload(void)
{
	// Clear the Tools menu/update callbacks before any Qt widget is destroyed.
	obs_frontend_remove_event_callback(OnFrontendEvent, nullptr);
	mutead::FilterService::Instance().SetUpdateAvailableCallback(nullptr);
	g_tools_settings_action.store(nullptr, std::memory_order_release);
	// Stop the WebView2 UI thread first so it can no longer call into the filter engine,
	// then stop the filter download worker.
	mutead::WebViewRuntime::Instance().Stop();
	mutead::FilterService::Instance().Shutdown();
	mutead::FilterService::Instance().SetUserscriptUpdatedCallback(nullptr);
	blog(LOG_INFO, "[MuteAd] 플러그인 언로드 완료");
}
