# MuteAd Architecture

MuteAd is a native OBS Studio 33.x browser source plugin for Windows x64 that renders web
pages through the system **Microsoft Edge WebView2 Evergreen Runtime** (no bundled
Chromium) and blocks ads and trackers at the network layer.

```
OBS (graphics thread)             UI thread (STA, process-wide)          WGC worker thread
┌─────────────────────┐   Post   ┌─────────────────────────────┐  frame  ┌────────────────┐
│ MuteAdSource        │ ───────▶ │ WebViewRuntime::Impl        │ ──────▶ │ WgcCapture     │
│  - tick/render      │          │  single UI WndProc + queue  │         │  FrameArrived   │
│  - gs_texture_open_shared ◀──── │  single WebView2 Environment│         │  CopyResource   │
│  - obs_source_output_audio ◀──┐ │  per-source CompositionCtrl │         │  3 shared slots │
└─────────────────────┘         │ │  DComp visual / host HWND   │         └────────────────┘
                                │ │  WebResourceRequested ──────┼──▶ FilterService (global)
                                │ └─────────────────────────────┘     ──▶ FilterFfi ──▶ Rust
                                │ WASAPI process-loopback thread
```

## 1. Module and source registration

- `src/plugin-main.cpp` declares the module exactly once (`OBS_DECLARE_MODULE()`) and uses
  `OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")`.
- `obs_module_load()` probes WebView2 first. If the Evergreen Runtime is missing, it logs a
  friendly message and returns `false` without crashing; OBS simply skips the module.
- Otherwise the source is registered with `obs_register_source()` and
  `obs_source_info.id = "mutead_browser_source"`. The `obs_source_info` lives as a
  function-local `static` for the lifetime of the module.
- Display names come from `data/locale/ko-KR.ini` and `data/locale/en-US.ini`:
  `MuteAd 브라우저 (광고 차단)` / `MuteAd Browser (Ad-Block)`.
- `obs_module_unload()` stops the WebView2 runtime thread first, then the filter download
  worker, so no callback can race with a destroyed engine.

## 2. Process-wide WebView2 architecture (optimization ①)

- One `WebViewRuntime` singleton owns:
  - a dedicated STA UI thread with a message-only task window (`WM_APP+0x41` task queue,
    `WM_APP+0x42` quit) that pumps all WebView2 callbacks;
  - one `ICoreWebView2Environment` created lazily with **single-flight** semantics: concurrent
    session creations wait on the same in-flight creation instead of creating a second
    environment;
  - per-source sessions (host HWND, `ICoreWebView2CompositionController`, controller,
    composition controller, DirectComposition device/target/visual, event tokens).
- `UserDataFolder` is `%LocalAppData%\MuteAd\WebView2`. Browser switches disable first-run,
  background networking, translation, sync, browser extensions, notifications, auto-update
  popups and automatic DevTools.
- Host windows are `WS_POPUP` + `WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP`,
  parked off-screen and shown with `SW_SHOWNOACTIVATE`. Only the composition controller is
  captured; no `PrintWindow`/BitBlt/GDI screen capture is used anywhere.
- `DefaultBackgroundColor` is set to fully transparent (alpha = 0) when the source's
  transparent background option is on.

## 3. Rendering and capture pipeline

1. `CreateCoreWebView2CompositionController` renders the page into a DirectComposition
   visual on the host window.
2. `WgcCapture` creates a `Windows.Graphics.Capture` item for that window, a free-threaded
   D3D11 device, and three `D3D11_RESOURCE_MISC_SHARED` RGBA textures (slots).
3. On `FrameArrived` (throttled to the source's FPS limit) the worker copies the captured
   surface into the next slot with `CopyResource` and flushes, then publishes the slot
   index and an atomic sequence number.
4. The OBS graphics thread opens each slot as an OBS texture once
   (`gs_texture_open_shared`) and draws the latest slot with `gs_draw_sprite` inside a
   pushed blend state (`gs_blend_state_push/pop`).
5. **Dirty-frame optimization (④):** if the sequence number has not changed since the last
   draw, the graphics thread skips drawing/copying entirely, so idle pages cost no GPU
   bandwidth. Resizing replaces slots atomically; the old slots are released only when the
   graphics thread no longer holds them.

## 4. Smart auto-suspend (optimization ③)

Sleep mode is a per-source property: `auto` (default), `always` (Always full sleep) and
`off` (Never sleep).

| State | Mode `auto` | Mode `always` | Mode `off` |
|---|---|---|---|
| Source visible in output or preview | active | active | active |
| Hidden, page playing audio | **awake**, capture running | capture paused + `TrySuspend()` | active |
| Hidden, WebSocket/EventSource active | capture paused, **no `TrySuspend()`** | capture paused + `TrySuspend()` | active |
| Hidden, otherwise | capture paused + `TrySuspend()` | capture paused + `TrySuspend()` | active |

- Audio state is read from `ICoreWebView2_8::get_IsDocumentPlayingAudio` and its change
  event.
- Realtime-connection detection uses a tiny read-only counting hook registered with
  `AddScriptToExecuteOnDocumentCreated`. It wraps `WebSocket`/`EventSource` constructors
  only to count open instances and reports changes via `PostWebMessageAsJson`; the C++ side
  receives them in `WebMessageReceived` as typed JSON (`mutead:realtime`). The hook never
  modifies page data, network traffic or media.
- Waking always uses `Resume()` + `put_IsVisible(TRUE)` + capture re-enable; MuteAd never
  refreshes or restarts the page to wake it. If a source becomes visible while
  `TrySuspend()` is in flight, the completion callback re-evaluates and resumes
  immediately.

## 5. Network-layer ad blocking and the Rust engine (optimization ②)

- **Security model:** no `AddHostObjectToScript` is used. The only host/page channel is
  `WebMessageReceived` / `PostWebMessageAsJson` carrying typed JSON messages. Navigation,
  popups and permissions are handled explicitly; the automatic popup path is blocked via
  `NewWindowRequested` when the popup-block toggle is on.
- **Blocking point:** `WebResourceRequested` (filter `*`) is the only place requests are
  blocked. Matching sub-requests are answered with a synthetic `CreateWebResourceResponse`
  (HTTP 403, empty body) with `put_Handled(TRUE)`. No JavaScript fallback is used to fight
  ads and no media playback is manipulated.
- `ProcessFailed` is handled with a bounded automatic recovery: at most 3 recoveries per
  60 seconds window; beyond that the session logs and stays idle instead of looping.
- **Rust workspace:**
  - `crates/mutead-filter-core`: pure safe Rust (`#![forbid(unsafe_code)]` conceptually,
    zero `unsafe`), owns config parsing/validation, whitelist, list catalogue, embedded
    scripts and the `adblock`-based engine.
  - `crates/mutead-filter-ffi`: the only crate containing `unsafe`; exports a thin
    `extern "C"` ABI with the `mutead_` symbol prefix and an opaque `*mut MuteAdEngine`
    token plus `#[repr(C)] MuteAdStatus`. Every entry point wraps its body in
    `std::panic::catch_unwind(AssertUnwindSafe(..))` and converts a panic into an error
    status (workspace keeps `panic = "unwind"`). Strings and statuses owned by Rust are
    released only through `mutead_string_free()` / `mutead_status_free()`.
  - The C header is generated by cbindgen (`usize_is_size_t = true`, enum variants prefixed
    with the enum name); CI fails if the committed header differs from cbindgen output.
- **Global engine sharing:** the Rust side holds a single process-wide engine whose
  configuration snapshot is an immutable `Arc` swapped atomically (`ArcSwap`). All OBS
  sources share it; per-source ad-block on/off is a cheap check on the C++ side.
- **FilterSettings service:** `FilterService` (a process-wide singleton) owns the shared
  engine, persists `%LocalAppData%\MuteAd\filter-settings.json`, caches each downloaded
  list under `%LocalAppData%\MuteAd\filter-cache\` and refreshes them on a background
  thread with WinHTTP (8 s connect / 12 s receive timeout, 16 MiB cap, HTTP 200 only,
  6-hour interval, plus one refresh shortly after startup and manual "Update filters
  now"). When nothing is cached, the self-authored offline fallback rules are used.

### Built-in filter lists

| Key | Name | Default |
|---|---|---|
| `filterslists-ko-standard` | filterslists-KO Standard | ON |
| `filterslists-ko-unified` | filterslists-KO Unified | OFF (mutually exclusive with Standard/Classic) |
| `filterslists-ko-classic` | filterslists-KO Classic | OFF |
| `easylist` | EasyList | ON |
| `easyprivacy` | EasyPrivacy | ON |
| `ublock-badware` | uBlock Filters / Badware | OFF |

List texts are never committed or bundled; URLs live in `crates/mutead-filter-core/src/lists.rs`
and are documented in `THIRD_PARTY_NOTICES.md`.

## 6. Audio mixer integration

`AudioCapture` runs on its own MTA thread. It activates a WASAPI process-loopback capture
stream (`ActivateAudioInterfaceAsync` with `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`,
`PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE`) for the WebView2 browser process ID
reported by `ICoreWebView2Environment8::GetProcessInfos`. The 48 kHz / stereo / 16-bit
PCM stream is converted to planar float and sent to `obs_source_output_audio()` with
monotonic timestamps. Because all sources share one browser process, multiple active
MuteAd sources can receive the same browser audio; mute extra duplicate sources in the
OBS mixer if needed.

## 7. Teardown order

Shutdown follows the safe reverse order:

```
WgcCapture::DetachAndReleaseDevice()   (drop WGC frame pool / session while device alive)
        │
        ▼
controller / composition controller / DirectComposition visual & target
        │
        ▼
per-session environment reference, then process-wide environment on runtime stop
        │
        ▼
WgcCapture::Stop()                     (final worker join, slot release)
```

For a source: audio capture is stopped first so no audio callback can touch the source,
then the WebView session is destroyed synchronously on the UI thread (8 s timeout guard),
then the capture object is released.

## 8. Build system and packaging

- CMake (Windows, x64, C++20, MSVC `/utf-8 /permissive-`) finds `OBS::libobs` from an
  installed OBS SDK prefix (`find_package(libobs REQUIRED)`), downloads the WebView2
  NuGet package with `EXPECTED_HASH` verification into `<build>/_deps`, and builds the
  Rust static library (`cargo build --release --locked -p mutead-filter-ffi --target
  x86_64-pc-windows-msvc`) through a custom command.
- Module output is `mutead.dll` (`PREFIX ""`). Install rules place it in `bin/64bit` and
  locales in `data/locale`.
- GitHub Actions (`.github/workflows/build-windows.yml`) runs Rust tests and the cbindgen
  header check, builds `libobs` + `obs-frontend-api` from OBS Studio 33.0.3 (deps cached; 33.0.3 is the minimum API target so the
  module loads on both OBS 33.0.x and 33.1.x),
  builds MuteAd, and packages `MuteAd-windows-x64.zip` for OBS 33's portable plugin layout:

```
MuteAd-windows-x64.zip
└── obs-studio/
    └── plugins/
        └── mutead/
            ├── mutead.dll              ← loaded by OBS 33 portable plugin loader
            ├── bin/64bit/mutead.dll    ← classic layout, same binary
            ├── data/locale/en-US.ini
            ├── data/locale/ko-KR.ini
            ├── LICENSE
            ├── THIRD_PARTY_NOTICES.md
            └── README.md
```

## 9. Threading summary

| Thread | Owns | Never touches |
|---|---|---|
| OBS graphics thread | OBS textures, `gs_draw_sprite`, `obs_source_output_audio` (called from audio thread) | WebView2, DComp, WASAPI |
| WebView2 UI thread (STA) | Environment, controllers, DComp, host HWNDs, `WebResourceRequested`, sleep state | OBS graph APIs |
| WGC worker (`FrameArrived`, free-threaded) | D3D11 capture device, frame pool, `CopyResource` into shared slots | WebView2, OBS |
| WASAPI audio thread (MTA) | `IAudioClient`, loopback capture, `obs_source_output_audio` | WebView2 UI objects |
| Filter updater (WinHTTP) | settings file, cache files, shared Rust engine rebuild | WebView2, OBS |

Cross-thread hand-offs use `PostTask` (UI thread), atomics + sequence numbers (capture
slots), and `ArcSwap` (filter snapshot).
