// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Global MuteAd settings dialog (Tools -> MuteAd Settings...) and friendly WebView2 guide.

#pragma once

namespace mutead {

// Opens the global MuteAd filter/stats settings dialog (modal, OBS main window parent).
void OpenSettingsDialog();

// Shows the friendly "WebView2 Runtime is not installed" guide with a button that opens the
// official Microsoft download page.
void ShowWebView2MissingGuide();

} // namespace mutead
