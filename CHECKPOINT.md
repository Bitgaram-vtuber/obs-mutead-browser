# MuteAd Progress Checkpoint

- Status: **M7 implementado — CI 검증 대기** (1차 상호작용 트랙 A+B·한글 IME는 run 52954978256에서 green; 2단계 자동 오디오·캐시·최적화 구현 완료)
- Repository: `Bitgaram-vtuber/obs-mutead-browser` (private)
- Last updated: 2026-12-31
- Final build run: https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52873272307 (commit `f35d363`)
- Artifact: `MuteAd-windows-x64.zip` (GitHub artifact id `18292500409`, 2,866,306 bytes), containing
  `MuteAd-windows-x64.zip` (sha256 `1c30b338da4a07b0cab00e46cec8bce69750744d48395b03cad2afef87f9a2c9`)
  with `obs-studio/plugins/mutead/mutead.dll` (3,417,600 bytes; sha256
  `9cbf096abcab8830c10c8729c611546e829e2b2cc38f7f668a82b8dfa74f1060`), identical
  `bin/64bit/mutead.dll`, `data/locale/en-US.ini`, `data/locale/ko-KR.ini`, `LICENSE`,
  `README.md`, `THIRD_PARTY_NOTICES.md`.

## Milestones

- [x] M1 — Rust workspace: `mutead-filter-core` (safe Rust, 0 `unsafe`) + `mutead-filter-ffi`
      (`extern "C"`, `catch_unwind`, opaque engine, `repr(C)` status, cbindgen header).
      20 unit tests pass locally (`cargo test --workspace`).
- [x] M2 — OBS plugin skeleton: `plugin-main.cpp` (single `OBS_DECLARE_MODULE()`, static
      `obs_source_info`, id `mutead_browser_source`, ko-KR/en-US locale), source properties.
- [x] M3 — WebView2 runtime: process-wide STA UI thread, single-flight environment,
      CompositionController + DirectComposition, transparent background, secure
      WebMessage-based channel, `WebResourceRequested` network blocking, popup blocking,
      `ProcessFailed` bounded recovery, smart auto-suspend with read-only realtime counter hook.
- [x] M4 — Rendering/capture/audio: WGC + D3D11 shared-texture pipeline with dirty-frame skip,
      WASAPI process-loopback audio, safe teardown order. Security/leak audit performed on
      source (no stubs/TODOs).
- [x] M5 — Filter service: 6 built-in runtime-downloaded lists, cache, WinHTTP updater,
      custom URLs/rules, whitelist, offline fallback, round-robin settings persistence.
- [x] M6 (local part) — `CMakeLists.txt` (WebView2 NuGet fetch with SHA256, Cargo custom
      command, OBS SDK `find_package(libobs)`), docs (README ko/en, LICENSE 0BSD,
      THIRD_PARTY_NOTICES, ARCHITECTURE, TEST_PLAN), `.github/workflows/build-windows.yml`.
- [x] M6 (CI) — GitHub Actions Windows build green on commit `f35d363`
      (run https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52873272307):
      Rust tests + cbindgen header check passed, OBS 33.0.3 SDK + plugin built, packaged, and
      uploaded as `MuteAd-windows-x64.zip`; zip layout and DLL contents verified.
- [x] Real-machine OBS load test on `DESKTOP-4LJB0EC` (Intel Iris Xe, Windows, WebView2
      159.0.4402.78, installed OBS Studio 33.0.3): plugin built against the 33.0.3 SDK loads
      via `OBS_PLUGINS_PATH` and logs WebView2 detection, source registration (ABI v1, Rust
      engine init) and plugin load complete. Full interactive rendering/audio/sleep checklist
      in `TEST_PLAN.md` remains for manual GUI verification.

## M7 — Audio automation + final optimization (2026-12-31)

Implemented on top of `e7cc42f` (Track A+B + Korean IME baseline, CI run `52954978256` green):

1. **Audio auto-management & isolated audio**
   - `WebViewRuntime` now keeps an environment map keyed by audio profile: `""` = shared
     default (`WebView2`, one memory set + one login), each isolated source = its own
     `CoreWebView2Environment` (`WebView2-isolated-<profile>`, profile id persisted per
     source) with its own browser/Audio Service PID and OBS mixer volume.
   - Per-environment audio owner is elected on `ICoreWebView2_8::IsDocumentPlayingAudioChanged`
     (a source actually playing audio wins, most recent start first; otherwise lowest active
     session id). Only the owner sets `audio_output_enabled` and starts WASAPI process
     loopback; all other sources in the shared environment skip duplicate capture.
   - Single checkbox at the bottom of properties: ko `"독립 오디오 사용 (별도 볼륨 조절)"`,
     en `"Use isolated audio (separate volume)"`. Toggling recreates the controller on the
     selected environment. No password saving/auto-login, no warning popups; old "mute
     duplicate sources" guidance removed from docs/locale.
   - Per-session browser PID stored in `SessionShared`; browser-process recovery is scoped
     per environment (isolated browser crash does not reset the shared environment).
2. **Filter engine binary cache** — Rust core `cache_key` / `export_snapshot` /
   `restore_snapshot` (adblock-rust `Engine::serialize` / `deserialize` with built-in
   checksum), FFI `mutead_engine_cache_key` / `mutead_engine_export_snapshot` /
   `mutead_engine_restore_snapshot` / `mutead_buffer_free`, header regenerated; `FilterService`
   stores `filter-cache\engine-<key>.bin`, validates key + payload on startup, falls back to
   `.txt` rebuild on missing/stale/corrupt cache, removes stale `engine-*.bin`.
3. **`WebResourceRequested` sync lightweight path** — scheme check on UTF-16 before UTF-8
   allocation, `GET` fast path without method conversion, throttled debug logging, no
   deferral; Rust whitelist matching is allocation-free and case-insensitive.
4. **Cosmetic/custom CSS dedup** — Rust per-host cosmetic cache stamped with snapshot
   generation; session caches script per URL+generation and remembers what is already in the
   document (DOMContentLoaded + NavigationCompleted + refresh do not re-inject).
5. **WGC → OBS GPU path** — OBS opens each WGC ring-slot shared texture once and reuses it
   (previously re-opened/destroyed every frame); one GPU `CopyResource`, zero CPU copies;
   WGC frame-pool surfaces are not shareable so true zero-copy is not possible via public WGC
   API (documented factually).
6. **Precision sleep** — `ICoreWebView2_19::put_MemoryUsageTargetLevel(Low)` for hidden
   audio/realtime sources in Auto (capture paused, scripts/connections alive), manual
   `Normal` restore on show/interact; `TrySuspend`/`Resume` for other hidden sources; state
   transitions never mix the two mechanisms in one tick (deferred via next UI task).
7. **Safe args + release optimization** — added `--disable-breakpad`,
   `--disable-domain-reliability`, `--disable-client-side-phishing-detection`,
   `--disable-component-extensions-with-background-pages`, `--no-pings`,
   `--disable-background-mode`; Rust release `opt-level=3`, thin LTO, codegen-units=1, strip
   debuginfo; MSVC Release `/Oi /Ot /Gw /Gy` + `/GL` `/LTCG` (CMake IPO) + `/OPT:REF /OPT:ICF`.

### Measurements (before/after)

- **Filter parse vs binary cache restore** — local Linux x86_64 release benchmark of
  `mutead-filter-core` with the 3 default lists (`filterslists-KO Standard` 238,868 B,
  `EasyList` 2,285,897 B, `EasyPrivacy` 1,537,567 B, ~150,366 lines, 5 runs):
  - `.txt` parse/rebuild median **80.1 ms** (min 73.8 ms) — before: always this path.
  - binary snapshot restore median **6.1 ms** (min 6.1 ms), snapshot size **7,085,336 bytes**
    (~13× faster cold start).
  - serialize median 1.4 ms. `cargo test --workspace --locked`: 24/24 pass (21 core + 3 FFI),
    including cache roundtrip, corruption fallback, stale key rejection, cache-key
    sensitivity, cosmetic cache.
- **mutead.dll size (before):** 3,417,600 bytes (artifact from run `52873272307`).
- **mutead.dll size (after):** pending CI artifact verification.

## CI log

- Run 1 (`52861325443`, commit `05b4eee`): failed with 0 jobs — job-level `env` used
  `runner.workspace`, which GitHub rejects at workflow validation time. Moved path setup into
  a step deriving `obs` from `github.workspace`; `actionlint` reports no errors.
- Run 2 (`52862683068`, commit `fd4c993`): workflow file accepted (`Build Windows`), but the
  `windows-2022` job stayed queued; switched runners to `windows-2025`.
- Local Windows hardware verification (MSVC 19.51 / VS 18 BuildTools, OBS 33.1.0 SDK built
  from source, WebView2 SDK 1.0.4443.33): `mutead.dll` compiles and links cleanly after fixes
  (header namespace for `MuteAdSourceInfo`, audio activation/`os_gettime_ns` includes, removed
  non-existent WGC `IsEnabled`, implemented `UpdateBrowserProcessId`, linked `ntdll` for Rust
  std, WebView2 `.nupkg` extraction path fallback in `CMakeLists.txt`). Exports verified:
  `obs_module_load/unload/ver`; depends on `obs.dll` + system DLLs only (no WebView2Loader).
  `cargo test --workspace --locked` on Windows MSVC: 20/20 passed. `cmake --install` staging
  layout verified (`bin/64bit/mutead.dll`, `data/locale/*.ini`).
- Run 3 (`52866440665`, commit `b25c947`, `windows-2025`):
  - `Rust tests & FFI header check`: success (tests + cbindgen header in sync).
  - `Build OBS plugin`: failed at OBS configure — `-G "Visual Studio 17 2022"` not found on the
    runner image. Removed the hardcoded generator so CMake picks the latest installed Visual
    Studio.
- Run 4 (`52869139413`, commit `d54bd42`, https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52869139413):
  - `Rust tests & FFI header check`: success.
  - `Build OBS plugin (Windows x64)`: success. Artifact `MuteAd-windows-x64` (2,865,657 bytes)
    contains `MuteAd-windows-x64.zip` (sha256 `e56dfd4871ff0ed42150851eb02d3843dd3fb06d6b006e191d07508936821eec`)
    with `obs-studio/plugins/mutead/mutead.dll` (3,417,600 bytes), `bin/64bit/mutead.dll`,
    `data/locale/en-US.ini`, `data/locale/ko-KR.ini`, `LICENSE`, `README.md`,
    `THIRD_PARTY_NOTICES.md`.
- Real-machine OBS load test (installed OBS Studio 33.0.3 at `C:\Program Files\obs-studio`,
  WebView2 Runtime 159.0.4402.78): the run-4 binary built against the OBS 33.1.0 SDK was
  rejected by OBS 33.0.3 with `Module '...mutead.dll' compiled with newer libobs 33.1`
  (OBS masks the patch version and rejects only a higher major.minor). Switched the CI SDK
  target to OBS Studio **33.0.3** (tarball sha256
  `b0eff217a972e1dd9951ce24d66595c723dde847461b16de07eb33d75ec34659`; same deps
  `2026-10-23`), rebuilt locally against the 33.0.3 SDK, and verified side-loading via
  `OBS_PLUGINS_PATH` in OBS 33.0.3: log shows `[MuteAd] ... WebView2 Runtime 159.0.4402.78`,
  source registration ABI v1 + Rust engine init, and plugin load complete. The module built
  against 33.0.3 also loads on 33.1.x since its API version is not higher. Docs updated
  (README ko/en install instructions for portable vs installed OBS + `OBS_PLUGINS_PATH`,
  ARCHITECTURE/TEST_PLAN version references). Run 5 pending.
- Run 5 (`52873272307`, commit `f35d363`, https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52873272307):
  - `Rust tests & FFI header check`: success.
  - `Build OBS plugin (Windows x64)`: success (OBS 33.0.3 SDK built on runner; plugin built
    and packaged). Artifact `MuteAd-windows-x64.zip` (2,866,306 bytes) verified: inner
    `MuteAd-windows-x64.zip` lists the OBS 33 layout above; both DLL paths are identical.

## Next

1. Optional: push a `v*` tag (e.g. `v0.1.0`) to auto-publish a GitHub Release.
2. Manual GUI verification of `TEST_PLAN.md` sections 2–8 on real hardware (rendering,
   transparency, sleep modes, filters, audio mixer) — plugin load is already verified.
