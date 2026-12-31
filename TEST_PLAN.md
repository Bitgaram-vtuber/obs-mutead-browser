# MuteAd Test Plan (Windows x64 / Intel Iris Xe)

This checklist covers automated checks (run in CI on every push) and real-machine
verification on Windows with OBS Studio 33.x. The reference machine is an Intel
Core i5-1340P with 16 GB RAM and Intel Iris Xe graphics, OBS Studio 33.x in portable mode.

## 0. Automated checks (CI, `.github/workflows/build-windows.yml`)

| # | Check | Pass criteria |
|---|---|---|
| A1 | `cargo test --workspace --locked` | All `mutead-filter-core` and `mutead-filter-ffi` tests pass. |
| A2 | cbindgen header freshness | Generated header equals `crates/mutead-filter-ffi/include/mutead_filter.h`. |
| A3 | OBS SDK configure/build/install (33.0.3) | `libobs` and `obs-frontend-api` build; Development component installs. |
| A4 | MuteAd configure/build | `mutead.dll` is produced with the Rust staticlib linked. |
| A5 | Artifact packaging | `MuteAd-windows-x64.zip` contains `obs-studio/plugins/mutead/mutead.dll`, `bin/64bit/mutead.dll`, `data/locale/en-US.ini`, `data/locale/ko-KR.ini`. |
| A6 | Source audit | `grep -ri "List-KR"` returns no matches in code/docs (except this exclusion note); no `unsafe` in `mutead-filter-core`; no GPL headers copied from OBS sources. |

## 1. Prerequisites on the test machine

- [ ] Windows 10 22H2 or Windows 11, x64, latest updates.
- [ ] Intel Iris Xe graphics driver up to date (check `dxdiag` → Display, and Intel Driver & Support Assistant).
- [ ] Microsoft Edge WebView2 Evergreen Runtime installed (check `Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}' -Name pv`). Record version: `________`.
- [ ] OBS Studio 33.x installed in portable mode (`obs-studio\bin\64bit\obs64.exe`).
- [ ] `MuteAd-windows-x64.zip` extracted into the OBS folder so that `obs-studio\plugins\mutead\mutead.dll` and `obs-studio\plugins\mutead\data\locale\*.ini` exist.
- [ ] Clean previous state: delete `%LocalAppData%\MuteAd` (WebView2 user data, filter cache, settings) before the first run.
- [ ] GPU capture/recording driver: ensure OBS is set to use the Iris Xe adapter (GPU preference "Power saving" or system default) and confirm no hybrid-GPU surprises.

## 2. Plugin load and locale

| # | Step | Expected |
|---|---|---|
| 2.1 | Start OBS with Korean UI, open Help → Log Files → View Current Log. | Log contains `[MuteAd] WebView2 Runtime <version> 사용` and `[MuteAd] 플러그인 로드 완료 (WebView2 <version>, ABI v...)`. No errors. |
| 2.2 | Add source via `+` → source list. | Korean name `MuteAd 브라우저 (광고 차단)` appears (English UI: `MuteAd Browser (Ad-Block)`). |
| 2.3 | Double-click the source. | Properties dialog shows URL, Width/Height, FPS limit, Transparent background, Custom CSS, Block ads, Sleep mode, Interact window button, Reload button, Blocked requests stats, Filter group (variant dropdown, EasyList, EasyPrivacy, Badware, popups, cosmetic, custom URLs/rules/whitelist, Update now, status/last update), and at the bottom the single checkbox `독립 오디오 사용 (별도 볼륨 조절)` / `Use isolated audio (separate volume)` (default OFF). No duplicate-audio warning text is shown. |
| 2.4 | Add two MuteAd sources to different scenes and switch scenes. | Both work independently; log shows a single WebView2 environment created (single-flight). |
| 2.5 | Rename/unload test: close the source and reopen properties. | No crash; source recreates cleanly. |

## 3. Rendering, transparency, and WGC capture

Use a test page with transparent background (e.g., a local HTML page with `body { background: transparent; }` and colored text) at 1280×720, 30 fps.

| # | Step | Expected |
|---|---|---|
| 3.1 | Add a static page (`https://example.com`) with Transparent background OFF. | Page is visible in the OBS preview within ~2–3 s; scrolling/animation on the page updates smoothly. |
| 3.2 | Switch to the transparent test page with Transparent background ON. | Background is transparent in preview and in a recording/stream (layer below shows through); text remains crisp. |
| 3.3 | Record 15 s at 1080p60 while animating a page (e.g., a CSS animation). | Preview is smooth; no black/white frame flashes; no missing frame during the first 2 s after adding the source. |
| 3.4 | Resize the source (Width/Height) while visible. | Content scales/relayouts; no stale frames or GPU hang; preview recovers within a frame or two. |
| 3.5 | Confirm capture path is WGC + DirectComposition, not GDI. | The page remains visible when the OBS window is minimized and also renders correctly when another window overlaps the host window; Task Manager shows GPU 3D usage consistent with OBS only (no extra desktop duplication). |
| 3.6 | Move OBS window between the laptop panel and an external display (different DPI, e.g., 125% vs 100%). | Content keeps correct sharpness/size; no blurry upscale from a stale DPI. `RasterizationScale` remains 1.0 and bounds follow the source size. |
| 3.7 | Idle page (no animation) with Stats window → FPS/dropped frames. | OBS render time for the source drops near zero when idle (dirty-frame skip) and GPU usage is low while idle. Compare with an animated page to verify capture still updates. |
| 3.8 | Set FPS limit to 10, then 60. | Capture cadence throttles accordingly (measure with PresentMon or visual smoothness). |

## 4. Sleep modes (optimization ③)

Setup: scene A contains source S; scene B is empty. Use a page that increments a JS counter every second and displays it, plus a WebSocket test page (e.g., `wss://echo.websocket.events` or a local WS server), and an auto-playing audio/video test page (e.g., a local muted-loop-off audio element that plays on load via `--autoplay-policy=no-user-gesture-required`).

| # | Step | Expected |
|---|---|---|
| 4.1 | Sleep mode = Auto. Show scene A (visible), then switch to scene B (hidden) for 10 s, then back to A. | Page is not refreshed on return: the JS counter continues from where it stopped (or stale by at most the suspended time), never resets to 0. Log (Debug) shows `절전(TrySuspend) 완료` and `절전 해제(Resume)`. |
| 4.2 | While hidden (4.1), cut the network briefly, then return to A. | Because the page was truly suspended (no `TrySuspend` while hidden with audio/WS — see below), verify that Auto without audio/WS uses `TrySuspend` (log) and WebView2 task manager shows low CPU for the page. |
| 4.3 | Sleep mode = Auto, page playing audio, hide the source for 15 s. | Log shows capture paused + `메모리 절약(MemoryUsageTargetLevel Low)`; **no** `TrySuspend`; audio keeps playing through the OBS mixer (audio meter moves). On show, log shows `Memory 절약 해제(... Normal)` and capture resumes without refresh. |
| 4.4 | Sleep mode = Auto, WebSocket/EventSource page (no audio), hide for 15 s. | Log shows capture paused + `MemoryUsageTargetLevel Low`; **no** `TrySuspend`; WS messages keep flowing (counter/heartbeat in page continues). On show/interact window open, `Normal` is restored and capture resumes without refresh. |
| 4.8 | Auto mode: hide a static page (TrySuspend) → make it play audio while hidden → show → hide again. | Transitions are separate ticks: `Resume` then `Low` (never both in one transition), and `Normal` then `TrySuspend` (never mixed). No crash/deadlock. |
| 4.5 | Sleep mode = Always, audio playing, hide. | `TrySuspend` is attempted despite audio; on show, `Resume()` without refresh. |
| 4.6 | Sleep mode = Off. Hide and show. | No suspend/resume logs; page keeps running. |
| 4.7 | Rapidly toggle scenes A/B 10 times in 2 s. | No crash, no deadlock, page still rendering; log does not show suspend/release errors. |

## 5. Ad blocking, filters, and extension features

| # | Step | Expected |
|---|---|---|
| 5.1 | First run with network available; wait 5–10 s after OBS start (or press "Update filters now"). | Filter status shows a recent "Last filter update" time; `%LocalAppData%\MuteAd\filter-cache\` contains text files for the enabled lists; `filter-settings.json` exists. |
| 5.2 | Open a page with known ads/trackers (e.g., a Korean news page) with Block ads ON. | Ads are blocked at the network level (DevTools → Network shows `(blocked:other)` / HTTP 403 response from MuteAd for ad requests); "Blocked requests" count increases; page layout is intact. No anti-adblock JS hacks are added by MuteAd. |
| 5.3 | Toggle Block ads OFF, reload page. | Ad requests are no longer blocked; count stops increasing. Toggle back ON: blocking resumes on next requests. |
| 5.4 | Switch variant Standard → Unified → Classic. | Only one `filterslists-KO` list is active at a time; switching triggers a config rebuild (log) and the newly selected list is downloaded if not cached. |
| 5.5 | Toggle EasyList / EasyPrivacy / Badware and verify each updates cache and blocking. | Toggling persists across OBS restart (`filter-settings.json`). |
| 5.6 | Add a custom filter rule (e.g., `||example.com/ads.js`) and a custom list URL. | Rule blocks matching request after save/rebuild; custom URL is downloaded and cached. Remove them → blocking stops. |
| 5.7 | Add site to whitelist (e.g., `example.com`), open that page. | No requests blocked on that page and count does not increase for it; other sites still blocked. |
| 5.8 | Popup toggle ON: page calls `window.open()`. | Popup is blocked (no new window/controller). Toggle OFF: popup behaviour follows WebView2 default policy (no crash). |
| 5.9 | Cosmetic CSS ON: open a page with common ad selectors. | Ad containers are hidden via injected CSS; toggle OFF → elements reappear after reload. No page script is injected other than CSS + read-only realtime counter hook. |
| 5.10 | Disconnect network, delete `%LocalAppData%\MuteAd\filter-cache`, restart OBS, open an ad test page. | Offline fallback rules load (log); doubleclick/ads domains still blocked; status shows appropriate "failed/offline" state without hanging or crashing. |
| 5.11 | Simulate slow/invalid custom URL (e.g., `https://10.255.255.1/block.txt`). | Update completes within timeouts (≈20 s worst case) and logs a warning; UI remains responsive; existing engine snapshot is preserved. |
| 5.12 | Custom CSS in source properties (`body { filter: hue-rotate(90deg); }`). | Style applies after page load and on reload; does not leak to other sources. |
| 5.13 | Reload button. | Page reloads in place (count resets, visible quickly), no source re-creation. |
| 5.14 | Restart OBS after lists are cached; then corrupt `%LocalAppData%\MuteAd\filter-cache\engine-*.bin` (truncate half) and restart again; then change a custom rule and restart. | Normal restart logs `바이너리 캐시 복원 완료` with a short restore time; corrupt cache logs fallback and rebuilds from `.txt`; changing a rule creates a new key/file and stale `engine-*.bin` is removed. |

## 6. Audio mixer integration

| # | Step | Expected |
|---|---|---|
| 6.1 | Add a source with an auto-playing audio page (Web Audio or `<audio autoplay>`), enable "Control audio via OBS" / check mixer. | MuteAd source appears in the OBS Audio Mixer; meter shows the page audio; monitor/record captures it with the video in sync (within a few tens of ms). |
| 6.2 | Mute audio in page (set volume 0) or pause audio. | Level drops to silence; no stuck noise/DC. |
| 6.3 | Remove the source while audio is playing. | No crash, no hang on source removal; WASAPI thread joins cleanly. |
| 6.4 | Add two MuteAd sources to pages in the shared environment; play audio in one, then in the other. | Only one representative source outputs audio (no doubled/echoed sound); the source actually playing audio is auto-selected via `IsDocumentPlayingAudioChanged` and ownership moves to it. Log shows one `오디오 출력 소스 활성화 (PID=...)` per shared browser PID. |
| 6.6 | Enable "독립 오디오 사용 (별도 볼륨 조절)" on source B only. | Source B recreates its controller in a separate `WebView2-isolated-<profile>` environment with its own browser/Audio Service PID; two OBS mixer entries appear and their volume sliders are independent. Source A stays in the shared environment. Disabling the checkbox returns B to the shared environment; no crash. |
| 6.5 | Restart source by toggling Block ads ON/OFF or reloading page while audio running. | Audio resumes; no permanent silence or multiplied/overlapping audio streams on a single source. |

## 7. Recovery and robustness

| # | Step | Expected |
|---|---|---|
| 7.1 | Kill the WebView2 browser process in Task Manager (or use a test page that triggers `chrome://crash` equivalent via `window.location = 'about:crash'` if supported; otherwise end the `msedgewebview2.exe` browser process). | `ProcessFailed` is logged; MuteAd performs a bounded automatic recovery (recreate controller); source recovers or logs a clear error after 3 attempts in 60 s; OBS does not crash. |
| 7.2 | Remove the source during recovery. | Clean teardown, no crash. |
| 7.3 | Rapidly add/remove 5 sources in 10 s. | No deadlock; UI thread responsive; OBS clean log. |
| 7.4 | Shut down OBS while 3 sources are active (one suspended, one playing audio). | Clean exit within ~5 s; log shows `[MuteAd] 플러그인 언로드 완료`; no crash dialog; no orphan `msedgewebview2.exe` processes after exit (check Task Manager). |
| 7.5 | Test with WebView2 Runtime uninstalled (or on a clean VM without Evergreen Runtime). | OBS starts normally; log shows the friendly WebView2-missing message; MuteAd source is absent; no crash. |
| 7.6 | Malformed URL in source (`not a url`, `javascript:alert(1)`, `file:///C:/Windows/System32/calc.exe`). | Rejected or normalized safely (http/https only for navigation); no crash; log explains. |

## 8. Performance / resource measurements (i5-1340P + Iris Xe)

Take measurements with OBS 1080p60, one MuteAd source at 1280×720@30 unless stated.

| # | Metric | How to measure | Target / record |
|---|---|---|---|
| 8.1 | Idle CPU of WebView2 processes (static page, hidden vs visible). | Task Manager → Details → `msedgewebview2.exe` (browser + renderer). | Hidden Auto with no audio/WS: near 0% CPU. Record: visible `___%`, hidden `___%`. |
| 8.2 | Idle GPU usage with OBS only. | Task Manager → Performance → GPU (3D). | Record: static page `___%`, animated page `___%`. |
| 8.3 | OBS dropped frames during 5 min stream/record with animation. | OBS Stats window (`Frames missed due to rendering lag` / `Skipped frames due to encoding lag`). | 0% rendering lag; 0 skipped. Record: `___`. |
| 8.4 | Memory footprint. | Task Manager → `msedgewebview2.exe` working set + OBS private bytes, 1 vs 3 sources. | Record: 1 source `___ MB`, 3 sources `___ MB`. |
| 8.5 | Source add time to first frame. | Log timestamps / visual. | First frame within ~2–3 s after source creation. |
| 8.6 | Suspend/resume wake latency. | Toggle scenes; time until page visible. | ≤ 300 ms perceived; no white flash / refresh. |
| 8.7 | Audio sync. | Record a page that flashes and beeps together; inspect A/V sync in a frame-accurate editor. | Within 1 frame at 60 fps (±16 ms) or better; record: `___ ms`. |
| 8.8 | Filter parse vs binary cache restore time (real logs: `필터 목록 파싱(.txt)으로 엔진 빌드 완료` vs `바이너리 캐시 복원 완료`). | Read OBS log after cold start (no binary cache) and warm start. | Local Linux x86_64 release benchmark (3 lists, ~150k rules): `.txt` parse median 80.1 ms (min 73.8 ms) vs binary restore median 6.1 ms (min 6.1 ms), snapshot 7,085,336 bytes (~13× faster). Record Windows numbers: parse `___ ms`, restore `___ ms`. |
| 8.9 | DLL size before/after final optimization. | Compare `mutead.dll` size in previous vs new artifact. | Before: 3,417,600 bytes (run 52873272307). After: record from latest artifact (`___ bytes`). |

## 9. Sign-off checklist

- [ ] Section 2–7 passed (list any deviations with OBS log excerpts).
- [ ] Section 8 numbers recorded.
- [ ] `%LocalAppData%\MuteAd\WebView2` and `filter-cache` cleaned up after testing (optional).
- [ ] Tester / date / OBS version / WebView2 version / GPU driver version recorded:

```
Tester:          ______________________
Date:            ______________________
OBS version:     ______________________
WebView2 ver.:   ______________________
GPU driver:      ______________________
Result:          PASS / PASS WITH NOTES / FAIL
Notes:
```
