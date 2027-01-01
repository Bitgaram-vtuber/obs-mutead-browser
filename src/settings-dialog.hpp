// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Global MuteAd settings dialog (Tools -> MuteAd Settings...) and friendly WebView2 guide.

#pragma once

#include <functional>

namespace mutead {

// Registers a UI-thread callback used to reflect an available update in the Tools menu.
void SetToolsMenuUpdateHint(std::function<void(bool available)> callback);

// Opens the global MuteAd filter/stats settings dialog (modal, OBS main window parent).
void OpenSettingsDialog();

// Shows the friendly "WebView2 Runtime is not installed" guide with a button that opens the
// official Microsoft download page.
void ShowWebView2MissingGuide();

} // namespace mutead
