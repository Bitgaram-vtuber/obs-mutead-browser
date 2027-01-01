// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Registers the "MuteAd 브라우저 (광고 차단)" OBS source (id: mutead_browser_source).

#pragma once

struct obs_source_info;

namespace mutead {
const obs_source_info *MuteAdSourceInfo();
}
