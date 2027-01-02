# MuteAd Architecture

> Related docs: [ARCHITECTURE.md](ARCHITECTURE.md) · [README.en.md](README.en.md) · [README.md](README.md) · [LICENSING.md](LICENSING.md) · [TEST_PLAN.md](TEST_PLAN.md) · [CHANGELOG.md](CHANGELOG.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

MuteAd is a **native OBS Studio 33.x browser source plugin** for Windows x64. Instead of bundling Chromium, it embeds the system **Microsoft Edge WebView2 Evergreen Runtime**, blocks ads and trackers at the **network layer** (`WebResourceRequested`) plus minimal cosmetic CSS, and handles CJK/Korean IME input with a dual-track design (**Track A**: OBS native Interact compatibility + **Track B**: native Win32 IME popup window).

---

## High-Level Overview

```text
[OBS Graphics Thread]
  MuteAdSource — tick / render → gs_texture_open_shared (3 WGC shared slots) → gs_draw_sprite
                ← obs_source_output_audio (WASAPI process loopback thread, MTA)
        │ PostTask(WM_APP+0x41) / atomics + sequence
        ▼
[WebView2 UI Thread (STA, 1 per process)]
  WebViewRuntime::Impl — single UI WndProc + task queue

  Environment Map (key = audio profile, single-flight creation)
    ├─ "" (shared default, logged as `shared`) — %LocalAppData%\MuteAd\WebView2
    │    → multiple sources share 1 browser process · 1 memory footprint · 1 login session
    └─ "<profile>" (optional, per source with Isolated Audio ON)
         — %LocalAppData%\MuteAd\WebView2-isolated-<profile>
         → separate browser/Audio Service process · dedicated OBS mixer slider · separate login

  Per session (source): off-hidden-safe (primary monitor 0,0) host HWND + DirectComposition visual +
                        ICoreWebView2CompositionController
  Track A: OBS native Interact input (mouse_* · key_click · focus) → CDP / SendMouseInput
  Track B: Native Win32 popup window (Korean/CJK IME)
           — re-parents the same controller via put_ParentWindow (no recreate / no reload)
  WebResourceRequested → FilterService (global) → FilterFfi → Rust (ArcSwap snapshot)
        │ FrameArrived (free-threaded)
        ▼
[WGC Worker Thread (per session)]
  WgcCapture — Windows.Graphics.Capture item + D3D11 device + 3 shared slots
  1 GPU CopyResource → publishes sequence + generation ← OBS opens via gs_texture_open_shared
```

---

## 1. Module & Source Registration

- `src/plugin-main.cpp` declares the module once (`OBS_DECLARE_MODULE()`) with `OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")`.
- `obs_module_load()` probes for WebView2 Evergreen Runtime first. If missing, it logs a friendly message and returns `false` so OBS skips the module without crashing.
- It registers `obs_source_info.id = "mutead_browser_source"` (`OBS_ICON_TYPE_BROWSER`) with Track A callbacks (`mouse_click`, `mouse_move`, `mouse_wheel`, `focus`, `key_click`).
- Localized display names come from `data/locale/en-US.ini` and `data/locale/ko-KR.ini`: `MuteAd Browser (Ad-Block)` / `MuteAd 브라우저 (광고 차단)`.
- `obs_module_unload()` stops the **WebView2 runtime thread before** stopping the filter download worker so no callback races a destroyed engine.

## 2. Process-Global WebView2 Environment Map

A single `WebViewRuntime` singleton owns:

- **Dedicated STA UI thread** with a message-only task window (`WM_APP+0x41` work queue, `WM_APP+0x42` shutdown) so WebView2 COM objects never cross apartment boundaries.
- **Environment map keyed by audio profile**:
  - `""` (`shared`): `%LocalAppData%\MuteAd\WebView2` — one shared process, one login state across all default sources.
  - `"<profile>"` (isolated audio): `%LocalAppData%\MuteAd\WebView2-isolated-<profile>` — separate browser/audio process when a source needs an independent OBS mixer slider.

## 3. Rendering & Capture Pipeline

- Each session attaches an `ICoreWebView2CompositionController` to a DirectComposition visual.
- `Windows.Graphics.Capture` (`CreateFromVisual`) captures frames on a per-session worker thread into a 3-slot D3D11 shared texture ring buffer with atomic `sequence` + `generation` counters.
- OBS opens the latest slot on its graphics thread via `gs_texture_open_shared` and draws it with `gs_draw_sprite`.
- On popup minimize (`SIZE_MINIMIZED` / `IsIconic`), resize updates are ignored so WebView2/WGC never collapses to a `1×1` frame.

## 4. Interaction & CJK IME — Track A + Track B

- **Track A (OBS native Interact)**: forwards mouse, wheel, focus, and key events through CDP / `SendMouseInput`.
- **Track B (Native Win32 popup window)**: re-parents the exact same controller HWND with `put_ParentWindow` for zero-reload full Korean/Japanese/Chinese IME composition, plus `F5` / `Ctrl+R` reload and `Alt+←` / `Alt+→` (or mouse side buttons) history navigation.

## 5. Smart Sleep When Hidden

- **`Auto` (default)**: keeps active audio, WebSocket, or EventSource pages alive at low memory target while pausing capture; suspends idle pages with `TrySuspend()` and resumes cleanly via `Resume()` without reloading.
- **`Always Sleep`**: suspends immediately when hidden for minimal CPU/RAM usage.
- **`Never Sleep`**: runs normally while hidden.

## 6. Network-Layer Ad Blocking & Rust Engine

- One global `FilterService` owns the compiled **`brave/adblock-rust`** engine (`crates/mutead-filter-core`) exposed over a C ABI (`crates/mutead-filter-ffi`, header generated by `cbindgen`).
- Engine updates swap atomically using **`ArcSwap`** — zero lock contention on `WebResourceRequested`.
- Precompiled binary engine snapshots (`engine-*.bin`) are cached under `%LocalAppData%\MuteAd\filter-cache\` for fast warm startup (~9 ms measured on OBS 33.0.3 Windows; ~6.1 ms Linux release benchmark).
- Default built-in runtime lists (not bundled in release archives): `filterslists-KO Unified`, `EasyList`, `EasyPrivacy` (plus optional `uBlock Filters / Badware`).

## 7. Audio Mixer Routing & Echo Prevention

- **Default shared mode**: detects the active audible source and routes one representative WASAPI process loopback feed to OBS to avoid duplicate echo.
- **Isolated audio mode**: spins up a dedicated WebView2 profile/Audio Service process so a source gets its own OBS volume slider.

## 8. Shutdown Order

1. Stop OBS source rendering/callbacks and detach active popups.
2. Stop the dedicated WebView2 STA UI thread cleanly (`WM_APP+0x42`).
3. Stop filter download/update background workers and flush settings/stats JSON.

## 9. Build System, Packaging & Install Paths

- **Rust FFI**: `cargo test` builds and verifies `mutead-filter-core` and `mutead-filter-ffi`; `cbindgen` emits `mutead_filter.h`.
- **Windows x64 CI**: GitHub Actions compiles the C++20/Qt 6 OBS plugin (`obs-studio` 33.x headers, WebView2 NuGet SDK fetched at configure time) and packages:
  - `MuteAd-windows-x64-setup.exe` (Inno Setup installer)
  - `MuteAd-windows-x64.zip` (portable archive)
  - `Uninstall-MuteAd.bat` (guided EN/KO uninstaller for portable installs)
- **Install path (`OBS 34.0+` ready)**: `C:\ProgramData\obs-studio\plugins\mutead\` (with `mutead.dll` at root and `bin\64bit\mutead.dll` for legacy layout compatibility).

## 10. Threading Summary

| Thread | Apartment | Responsibility |
| :--- | :--- | :--- |
| OBS Graphics Thread | — | `tick` / `render`, `gs_texture_open_shared`, `gs_draw_sprite` |
| WebView2 UI Thread (1/process) | STA | All WebView2 COM calls, `WebResourceRequested`, popup re-parenting |
| WGC Worker Thread (1/session) | Free-threaded | `FrameArrived` → GPU `CopyResource` → shared ring publish |
| WASAPI Loopback Thread | MTA | Process loopback capture → `obs_source_output_audio` |
| Filter Worker Thread | — | Async list downloads, catalog cache, `ArcSwap` snapshot swap |

## 11. Additions in v1.1.x – v1.2.0

- **Dual License (`BlueOak-1.0.0 OR GPL-2.0-or-later`)**: adopted as an `OR` dual license to accurately comply with `libobs` (`GPL-2.0+`) when distributing compiled plugin binaries. See [LICENSING.md](LICENSING.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **Serverless Filter Store Catalog**: fetches public `uBlock Origin assets.json` (fallback: `uAssetsCDN`) and `AdGuard filters.json` directly at runtime with no backend server or GitHub Actions, caching at `%AppData%\obs-studio\plugin_config\mutead\catalog-cache.json`.
- **Lightweight `@match` Userscript Loader (`crackle`)**: `crates/mutead-filter-core/src/userscript.rs` parses `@match` metadata and injects `FilteringDev/crackle` (`MPL-2.0`) via `AddScriptToExecuteOnDocumentCreated`. Runs only on `chzzk.naver.com` with zero impact on other sites.
- **Quiet Update Notification Banner (`v1.2.0`)**: checks the latest GitHub Release tag once when opening Settings using the existing `WinHttpOpen` path and displays a dismissible dark-theme banner — no automatic download or self-modification.
- **Settings Separation & Browser Data Clear**: user config/stats live under `%AppData%\obs-studio\plugin_config\mutead\` (`filter-settings.json`, `filter-stats.json`, `catalog-cache.json`), separate from `%LocalAppData%\MuteAd\` (`filter-cache\`, `WebView2\`). Clearing logins/cookies calls `ICoreWebView2Profile2::ClearBrowsingDataAll` when a WebView2 source is active, or deletes the unlocked `%LocalAppData%\MuteAd\WebView2\` folder directly when zero sources exist.
## 12. Additions in v1.2.1 – v1.2.3

- **Live `Properties` Window URL Refresh (`v1.2.1`)**: When the active page URL changes (for example via the `Interact` window), MuteAd calls `obs_source_update_properties` so an already-open OBS `Properties` panel updates immediately without closing and reopening it.
- **Quiet Daily Update Check, 4 Indicators, Post-Update Log & `Open translations folder` (`v1.2.2`)**: Checks the latest GitHub Release tag once per day (~5 seconds after OBS startup, no pop-up dialogs, toggleable on/off). When a newer release exists, it surfaces in 4 places: the OBS log (once per session), `Tools → MuteAd Settings... (Update available)`, a single line in the source `Properties` panel, and the Settings banner. Comparing `last_seen_version` logs a one-line confirmation after updating, and the `Open translations folder` button under `Advanced` opens the `.ini` locale directory directly.
- **Single-Source DLL & Installer Version Sync (`v1.2.3`)**: `CMakeLists.txt` accepts `-DMUTEAD_PLUGIN_VERSION` (strips any leading `v`, falls back to `PROJECT_VERSION`) and injects it into `MUTEAD_VERSION`. `.github/workflows/build-windows.yml` resolves one version before configuring CMake, passes it to both CMake (DLL) and Inno Setup (installer), and verifies `build\CMakeCache.txt` right before running ISCC so DLL and installer versions cannot drift apart. `ParseSemver` and `IsNewerVersion` in `src/filter-service.cpp` compare integer tuples so `v1.2.10 > v1.2.2` evaluates correctly.
- **Automated Releases**: `v*` tag pushes trigger the Release job, and `chore(deps)` merges trigger the Auto-release job to attach the `.exe`, `.zip`, and `.bat` artifacts automatically.
