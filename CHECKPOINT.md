# MuteAd Progress Checkpoint

- Status: IN_PROGRESS (M1–M6 implemented, pushed; CI run 3: Rust tests green, OBS configure fixed, run 4 pending)
- Repository: `Bitgaram-vtuber/obs-mutead-browser` (private)
- Last updated: 2026-12-30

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
- [ ] M6 (CI) — Push to GitHub, get GitHub Actions Windows build green, verify Rust tests +
      `MuteAd-windows-x64.zip` artifact.
- [ ] Real-machine verification on `DESKTOP-4LJB0EC` (Intel Iris Xe) per `TEST_PLAN.md` —
      deferred: machine currently offline and lacks CMake/Ninja.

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
    Studio; run 4 pending.

## Next

1. Watch the `Build Windows` workflow; on failure read logs, fix, commit, push, re-run.
2. On green build: record build run URL below and set Status to DONE.
