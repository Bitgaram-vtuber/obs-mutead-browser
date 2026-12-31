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
  - an environment map keyed by audio profile (`""` = shared default) with **single-flight**
    creation per key: concurrent session creations wait on the same in-flight environment.
    The shared default environment (`%LocalAppData%\MuteAd\WebView2`) holds every source
    with "Use isolated audio" OFF, so those sources share one browser process, one memory
    set and one login session. Each ON source has a stable random `audio_profile` persisted in
    its source settings and its own environment (`WebView2-isolated-<profile>`), giving it a
    separate browser/Audio Service process, independent OBS mixer volume bar and its own
    login (no password saving/auto-login is implemented). When the last source of an
    isolated profile is destroyed or switched back, that environment is released so its
    browser process can exit; the profile folder is kept.
  - per-source sessions (host HWND, `ICoreWebView2CompositionController`, controller,
    composition controller, DirectComposition device/target/visual, event tokens).
- Browser switches disable first-run, background networking, translation, sync, browser
  extensions, notifications, auto-update popups and automatic DevTools. Conservative
  background/memory savers added in the final optimization pass (checklist: none affect
  login, media playback, transparency, input or IME):
  - `--disable-breakpad` (no crash uploads), `--disable-domain-reliability`,
    `--disable-client-side-phishing-detection`, `--disable-component-extensions-with-background-pages`,
    `--no-pings` (no hyperlink auditing), `--disable-background-mode`.
  - Kept existing safe switches (`--autoplay-policy=no-user-gesture-required`,
    `--disable-background-networking`, `--disable-features=msWebOOUI,...`). Flags that could
    throttle timers/rendering of visible or audio-playing pages were intentionally not added.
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
3. On `FrameArrived` (throttled to the source's FPS limit) the free-threaded worker gets the
   WGC frame surface as an `ID3D11Texture2D` and performs a single GPU-side
   `CopyResource`/`CopySubresourceRegion` into the next slot (never the latest/drawing
   slot), then `Flush()`es and publishes the slot index + atomic sequence number. No CPU
   readback or CPU memory copy exists anywhere in the pipeline.
4. The OBS graphics thread caches one OBS shared texture per WGC slot
   (`gs_texture_open_shared`) and reuses it across frames; it reopens a slot only when the
   capture object, slot-set generation or shared handle changes (session recreation /
   resize), and draws the latest slot with `gs_draw_sprite` inside a pushed
   premultiplied-alpha blend state. The publication carries a slot-set generation; on
   `Resize()`/`Stop()`/`Start()` the producer invalidates the publication (`published = 0`,
   generation++, sequence++), the consumer receives `AcquireResult::Reset`, stops drawing
   and destroys its cached OBS textures immediately (no stale frame during popup
   restore/resize), then calls `AcknowledgeGeneration(new_generation)`. Retired slot sets
   are kept alive by WGC in a retired queue and released only after that acknowledgement,
   so `Resize()` never releases a shared texture while the OBS graphics thread may still be
   drawing it. `gs_texture_open_shared` receives the legacy 32-bit
   `D3D11_RESOURCE_MISC_SHARED` shared HANDLE (guarded to <= 32 bits); OBS's API does not
   accept arbitrary NT handles.
5. **Dirty-frame optimization (④):** if the sequence number has not changed since the last
   draw, the graphics thread skips drawing entirely, so idle pages cost no GPU bandwidth.
   Resizing replaces slots atomically; the old slots are released only when the graphics
   thread no longer holds them.
6. **Zero-copy reality check:** WGC's frame-pool surfaces are owned by the capture session
   and are not shareable cross-device handles, so a true zero-copy handoff to OBS is not
   available through the public WGC API. The implemented path is the lowest-copy one:
   DirectComposition GPU composition → WGC GPU surface → one GPU `CopyResource` into a
   shared D3D11 slot → OBS opens the shared handle directly. The final pass removed the
   previous per-frame `gs_texture_open_shared`/destroy churn (now once per slot) and kept
   frame-pool depth at 2 to bound latency.

## 4. Smart auto-suspend + precision memory levels (optimization ③/⑥)

Sleep mode is a per-source property: `auto` (default), `always` (Always full sleep) and
`off` (Never sleep). `EvaluateSleep` resolves one target state per session:

| State | Mode `auto` | Mode `always` | Mode `off` |
|---|---|---|---|
| Visible, or interact window open / Track A focus hold | awake | awake | awake |
| Hidden, page playing audio or WebSocket/EventSource active | capture paused + `MemoryUsageTargetLevel(Low)` (awake fallback if runtime < 19) | capture paused + `TrySuspend()` | awake |
| Hidden, otherwise | capture paused + `TrySuspend()` | capture paused + `TrySuspend()` | awake |

- Audio state is read from `ICoreWebView2_8::get_IsDocumentPlayingAudio` and its change
  event.
- Realtime-connection detection uses a tiny read-only counting hook registered with
  `AddScriptToExecuteOnDocumentCreated`. It wraps `WebSocket`/`EventSource` constructors
  only to count open instances and reports changes via `PostWebMessageAsJson`; the C++ side
  receives them in `WebMessageReceived` as typed JSON (`mutead:realtime`). The hook never
  modifies page data, network traffic or media.
- **Memory target level (`ICoreWebView2_19::put_MemoryUsageTargetLevel`):** hidden
  audio/realtime sources keep their scripts and network connections alive while lowering
  memory usage (`LOW`). Showing the source, any OBS Interact input, or opening the Track B
  popup window immediately restores `NORMAL` (manually, not relying on WebView2 defaults)
  and re-enables WGC capture.
- **No mixed transitions:** the low-memory state and the `TrySuspend`/`Resume` state are
  never changed in the same transition. Leaving `Low` for `TrySuspend` first sets `NORMAL`
  and defers `TrySuspend` to the next UI tick; leaving `Suspend` for `Low` first calls
  `Resume()`, then applies `LOW` on the next tick. Waking from `TrySuspend` always uses
  `Resume()` + `put_IsVisible(TRUE)` + capture re-enable; MuteAd never refreshes or
  restarts the page to wake it. If a source becomes visible while `TrySuspend()` is in
  flight, the completion callback re-evaluates and resumes immediately.

## 5. Network-layer ad blocking and the Rust engine (optimization ②)

- **Security model:** no `AddHostObjectToScript` is used. The only host/page channel is
  `WebMessageReceived` / `PostWebMessageAsJson` carrying typed JSON messages. Navigation,
  popups and permissions are handled explicitly; the automatic popup path is blocked via
  `NewWindowRequested` when the popup-block toggle is on.
- **Blocking point:** `WebResourceRequested` (filter `*`) is the only place requests are
  blocked. Matching sub-requests are answered with a synthetic `CreateWebResourceResponse`
  (HTTP 403, empty body) with `put_Handled(TRUE)`. No JavaScript fallback is used to fight
  ads and no media playback is manipulated.
- **Synchronous lightweight path (optimization ③):** the handler never takes a deferral. It
  rejects non-network schemes on the UTF-16 URI before any UTF-8 allocation, avoids
  converting the method for the common `GET` case, passes the session URL without copies,
  and throttles per-request debug formatting. In Rust, whitelist matching is
  allocation-free and ASCII case-insensitive (`host_slice_from_url`), and read-only `ArcSwap`
  snapshots are loaded lock-free; no mutex is held during request evaluation.
- **Cosmetic/custom CSS dedup (optimization ④):** `InjectPageCss` caches the cosmetic script
  per URL + engine generation and remembers what script is already present in the current
  document, so `DOMContentLoaded`, `NavigationCompleted` and refresh callbacks do not inject
  the same CSS twice; removing custom CSS injects a removal script. The Rust core also
  caches cosmetic scripts per normalized `(host, path)` (lower-case host, query/fragment
  removed, bounded 128 entries) stamped with the snapshot generation, so repeated queries
  for the same page never rerun selector generation until the filters change and
  path-specific results cannot leak between paths on one host.
- **Iframe origin limitation:** `WebResourceRequested` evaluates subresources, including
  cross-origin iframe subresources, against `session->current_url` (the top-level document)
  as the source URL. The request `Referer` header is intentionally not trusted for iframe
  origin derivation: pages can omit/alter it via referrer policy, it is frequently absent,
  and reading it through `ICoreWebView2HttpRequestHeaders` would add COM/UTF-8 work to every
  synchronous request on the UI thread. Document/iframe navigations whose target URL is
  whitelisted are still allowed by the Rust `document` check. This is a known first-party
  attribution limitation, chosen to keep the fast path allocation-light and deterministic.
- **Event handler lifetime:** every `add_*` registration token is stored on the session and
  removed in reverse order in `CloseController()` / `TeardownSession()` (with COM pointer
  checks) before the WebView2 interfaces are released.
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
- **Engine binary cache (optimization ②):** after a rebuild, `SharedEngine::export_snapshot`
  serializes the compiled adblock-rust engine (`Engine::serialize`) and `FilterService`
  writes it to `filter-cache\engine-<cache_key>.bin` (stale `engine-*.bin` files removed).
  On startup it computes the cache key (FNV-1a 64 with length prefixes over cache format,
  core version, built-in list URLs, fallback rules, full config JSON including custom
  URLs/rules/whitelist, and key+length+hash of every stored list text; SHA-256 was not
  adopted because the workspace has no `sha2` crate in `Cargo.lock` and adding a new
  dependency was not justified for a local cache key), tries `mutead_engine_restore_snapshot` first
  and only falls back to `Engine::new_with_filter_set` `.txt` parsing when the file is
  missing, stale, truncated or corrupt (adblock-rust header/checksum validation rejects
  corruption). The `.txt` list cache remains the source of truth for fallback. Parse and
  restore durations are logged (`mutead: 필터 엔진 바이너리 캐시 복원 완료 (...)`) and
  measured values are recorded in CHECKPOINT.md. `ApplySettings()` also saves the binary
  cache immediately after `Configure()` rebuilds the engine, so filter option/custom
  rule/whitelist changes do not force `.txt` reparsing on the next OBS start.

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

## 6. Audio mixer integration and automatic duplicate prevention

- **One output source per environment (sticky owner):** the UI thread maintains an audio
  owner for each `CoreWebView2Environment` (`EnvSlot::audio_owner`). On
  `IsDocumentPlayingAudioChanged`, navigation, controller creation/destruction and session
  teardown it recomputes the owner. The existing owner is **sticky while it is still
  playing audio**, so a brief notification sound from another source cannot steal the
  output. Only when the owner stops playing, closes or disappears does another playing
  source (most recently started playback first) take over, or else the lowest active
  session id in that environment becomes the fallback so audio is ready as soon as any page
  starts playing. Only the owner gets `shared->audio_output_enabled = true`; every other
  source in the same environment skips WASAPI capture entirely (and stops an existing
  capture if ownership moves). This means the shared environment never produces
  duplicate/echoed audio, with no user action or warning popups.
- **Isolated audio:** sources with the single bottom checkbox enabled live in their own
  environment with their own browser process, so each has its own Audio Service PID, OBS
  mixer entry and volume slider. Default (OFF) sources share one environment, one memory
  set and one login.
- **Capture:** `AudioCapture` runs on its own MTA thread. It activates a WASAPI
  process-loopback capture stream (`ActivateAudioInterfaceAsync` with
  `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`,
  `PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE`) for the browser process ID reported
  by `get_BrowserProcessId` and stored per session in `SessionShared::browser_pid`. The
  48 kHz / stereo / 16-bit PCM stream is converted to planar float and sent to
  `obs_source_output_audio()` with monotonic timestamps. Each packet's timestamp is compared
  with `os_gettime_ns() - duration` and resynchronized when more than 100 ms off, preventing
  permanent A/V drift after pauses or underruns. If the browser PID changes after a
  `ProcessFailed` recovery, capture restarts on the new PID.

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
- **Release optimization (optimization ⑦):** Rust `[profile.release]` uses `opt-level = 3`,
  `lto = "thin"`, `codegen-units = 1`, `panic = "unwind"` (required for FFI `catch_unwind`),
  `strip = "debuginfo"`. MSVC Release adds `/Oi /Ot /Gw /Gy`, CMake
  `INTERPROCEDURAL_OPTIMIZATION_RELEASE` (`/GL` + `/LTCG`) and `/OPT:REF /OPT:ICF`; `/utf-8
  /permissive- /EHsc /W3 /MP` stay for correctness. No fast-math or behavior-changing flags
  are used.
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
| WASAPI audio thread (MTA) | `IAudioClient`, loopback capture for the elected owner source, `obs_source_output_audio` | WebView2 UI objects |
| Filter updater (WinHTTP) | settings file, cache files, shared Rust engine rebuild | WebView2, OBS |

Cross-thread hand-offs use `PostTask` (UI thread), atomics + sequence numbers (capture
slots), and `ArcSwap` (filter snapshot).
