# MuteAd Progress Checkpoint

- Status: **DONE** (M1–M9 complete; M8 green in run `52986783260`; M9 polishing commit
  `e81b9e4`, green in run `52989362588`; artifact downloaded and verified)
- Repository: `Bitgaram-vtuber/obs-mutead-browser` (private)
- Last updated: 2026-12-31
- Final code build run: https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52989362588 (commit `e81b9e4`)
- Artifact: `MuteAd-windows-x64.zip` (GitHub artifact id `18340106499`, 2,985,862 bytes),
  downloaded without Authorization on the Azure redirect and verified: contains
  `MuteAd-windows-x64.zip` (inner zip sha256
  `52bbde7627fdb0687c166ab21049881a810fa29609d44749d24381a12ae036b0`)
  with `obs-studio/plugins/mutead/mutead.dll` (3,540,992 bytes; sha256
  `c80b138009698e43f3f3026f61aeb4f3fca58de3e96043724a54a8cd15237102`, PE32+ x86-64 DLL),
  identical `bin/64bit/mutead.dll`, `data/locale/en-US.ini` (line 15
  `MuteAdSource.IsolatedAudio=Use isolated audio (separate volume)`), `data/locale/ko-KR.ini`
  (line 15 `MuteAdSource.IsolatedAudio=독립 오디오 사용 (별도 볼륨 조절)`), `LICENSE`,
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
- **mutead.dll size:** before **3,417,600 bytes** (run `52873272307`) → after **3,531,264 bytes**
  (run `52977893720`, +113,664 bytes / +3.3% for the binary-cache FFI + audio isolation code);
  outer artifact 2,866,306 → 2,975,697 bytes. Built with MSVC Release `/Oi /Ot /Gw /Gy`
  `/GL`+`/LTCG` `/OPT:REF /OPT:ICF` and Rust `opt-level=3`, thin LTO, codegen-units=1.
- **Verification scope:** local measurements come from Linux x86_64 release Rust benchmark
  (same pure-Rust code); Windows numbers for DLL/zip come from the downloaded GitHub Actions
  artifact of run `52977893720`. Windows OBS GUI runtime logs (OBS-side parse/restore ms,
  interactive rendering/audio/IME checks) remain covered by `TEST_PLAN.md` manual checks;
  no Windows GUI is available in this cloud sandbox.

## M8 — 코드 리뷰 지적 11건 안정화 (2026-12-31)

- 상태: **완료**. 구현 커밋 `b835a7b` (11건 전체), MSVC 호환 수정 커밋 `638cba1`
  (`std::atomic::fetch_max` → CAS). `cargo test --workspace --locked`: **25/25 통과**
  (core 22 + FFI 3, `cosmetic_cache_key_normalizes_host_and_path`·EventSource 훅 단언 포함).
  `REALTIME_HOOK_JS`는 Node 목으로 EventSource 재연결 error 미감소 / CLOSED error 감소 /
  close() 즉시 감소 / 중복 감소 방지 검증.
- CI: 최종 green run `52986783260` (commit `638cba1`), 실패 run `52985683034`는
  `wgc-capture.cpp`의 `fetch_max` MSVC 미지원(C2039) 1건 수정 후 통과.
- Artifact: id `18339905149`, 2,985,931 bytes (302 Location만 뽑아 Authorization 없이 다운로드),
  내부 `mutead.dll` 3,539,968 bytes (이전 3,531,264 → +8,704 bytes), 두 DLL 경로 sha256 동일
  (`79739e90...b2701b48`), 로케일 파일 확인 완료.
- 1) WASAPI 타임스탬프: 패킷마다 `now - duration`과 비교해 100 ms 초과 차이 시 재동기화
  (`src/audio-capture.cpp`).
- 2) WGC `Resize()` 레이스: 슬롯 세대(generation) + `published` 패킹 + 소비자
  `AcknowledgeGeneration()` 도입, 이전 슬롯 세대는 ack 전까지 retired 큐에 보관.
  `gs_texture_open_shared` 32비트 레거시 `D3D11_RESOURCE_MISC_SHARED` 핸들 전용 주석/가드 추가
  (`src/wgc-capture.*`, `src/mutead-source.cpp`).
- 3) `RestoreHostSurface()` 잔상: `Stop()`/`Start()`/`Resize()`가 publication을 무효화하고
  소비자는 `AcquireResult::Reset`에서 즉시 캐시 텍스처를 버리고 그리기를 중단.
- 4) Track A 비ASCII 키 누수: `HasNonAscii(key.text)`는 `pressed_keys`에 push하지 않음.
- 5) 오디오 대표 소스 sticky leader: 기존 owner가 재생 중이면 유지, 중지/종료 시에만 재선출.
- 6) 코스메틱 캐시 키: `(host, path)` 정규화(소문자 host, query/fragment 제거, 상한 128 유지)
  + Rust 단위 테스트 `cosmetic_cache_key_normalizes_host_and_path` 추가.
- 7) WebView2 이벤트 토큰: 9개 `add_*` 토큰을 세션에 저장하고 `RemoveEventHandlers()`로
  역순 해제(`CloseController()`, `TeardownSession()`), COM 포인터 유효성 체크 포함.
- 8) `OnWebResourceRequested` iframe 출처: Referer는 페이지 정책으로 생략/변조 가능하고 동기
  경로에 헤더 조회 비용이 추가되므로 신뢰하지 않음. top-level `current_url` 기준 판정 한계를
  코드 주석과 ARCHITECTURE.md에 명시 (동기 fast-path 유지).
- 9) `compute_cache_key`: `Cargo.lock`에 `sha2`가 없어 새 의존성을 추가하지 않고 기존
  FNV-1a 64비트(+길이 프리픽스) 유지, 사유를 ARCHITECTURE.md/본 파일에 기록.
- 10) `REALTIME_HOOK_JS`: EventSource `close()` 래핑으로 즉시 감소, `error`는
  `readyState === CLOSED(2)`일 때만 감소; WebSocket은 기존 close/error + done 플래그 유지.
  Node 목으로 재연결 error 미감소/close 즉시 감소/중복 감소 방지 검증.
- 11) `FilterService::ApplySettings()`: 엔진 재빌드 성공 후 `SaveEngineCache(cache_key)` 즉시 저장.

## M9 — 폴리싱 4건 (2026-12-31)

- 커밋 `e81b9e4` (구현), `cargo test --workspace --locked`: 25/25 통과, cbindgen 헤더 일치.
- 1) `src/util.hpp` `Fnv1a64` 초기 상수를 표준 offset basis `14695981039346656037ull`로 수정
  (이전 값은 한 자리 빠져 있었음). 목록/엔진 캐시 파일명이 새 해시로 바뀌므로 첫 실행에서
  캐시가 한 번 재생성됨(손상/불일치 시 기존 fallback으로 안전).
- 2) `WriteTextFile()`: `<path>.tmp`에 먼저 쓰고 `MoveFileExW(tmp, path,
  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`로 원자적 교체, 쓰기/이동 실패 시
  `.tmp` 삭제 및 기존 대상 파일 보존. 빈 경로 거부.
- 3) `ReadTextFile()`: `ReadFile` 실패/0바이트 조기 종료 또는 `offset != expected_size`이면
  `out.clear()` 후 `false` 반환 (파일 크기 조회 실패 시에도 clear).
- 4) `src/filter-service.cpp`: `LocalAppDataMuteAd()`가 빈 문자열이면 `CachePath()`/
  `EngineCachePath()`가 빈 경로를 반환하고, `LoadCacheIntoEngine`/`WriteCache`/
  `RemoveOtherEngineCaches`/`TryRestoreEngineCache`/`SaveEngineCache`가 루트 경로에 접근하지
  않고 조용히 건너뛰거나 경고 로그만 남김.
- `ApplySettings()`의 `SaveEngineCache`: 워커 스레드로 이전함. `cache_save_pending_` 플래그를
  세우고 `NotifyWorker(false)`로 깨우며, `RefreshNow()`가 시작 시 플래그를 exchange로 소비해
  최신 `ffi_.CacheKey()`로 `SaveEngineCache()` 수행. 워커가 아직 시작되지 않은 경우에만
  기존처럼 동기 저장하는 fallback 유지(동작 변화 없음).
- CI/Artifact: run `52989362588` (commit `e81b9e4`) success — Rust 테스트 + Windows x64 빌드
  모두 통과. 아티팩트 id `18340106499` (2,985,862 bytes, `mutead.dll` 3,540,992 bytes,
  이전 3,539,968 → +1,024 bytes) 302 Location만 뽑아 Authorization 없이 다운로드·검증 완료.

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
- Run 6 (`52954978256`, commit `e7cc42f`): success — Track A+B (OBS Interact + native IME
  popup) baseline before M7.
- Run 7 (`52976847651`, commit `981cb2c`): Rust tests + cbindgen header success; plugin build
  failed at `filter-service.cpp(460)`: `std::lock_guard<std::mutex>` on `engine_m_` inside
  `FilterService::SaveEngineCache() const` (C2665). Fixed by making `engine_m_` `mutable`.
- Run 9 (`52985683034`, commit `b835a7b`): Rust tests success; plugin build failed with
  `wgc-capture.cpp(661)`: `std::atomic::fetch_max` is not available in MSVC C++20 STL (C2039).
  Replaced with a compare-exchange loop (`638cba1`).
- Run 11 (`52989362588`, commit `e81b9e4`, https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52989362588):
  - `Rust tests & FFI header check`: success (25/25 tests, cbindgen header in sync).
  - `Build OBS plugin (Windows x64)`: success. Artifact `MuteAd-windows-x64.zip` (id
    `18340106499`, 2,985,862 bytes) downloaded via 302 Location without Authorization and
    verified (inner zip + identical DLL paths + locale files). Final docs commit is
    `[skip ci]` so this verified code artifact remains the latest build.
- Run 10 (`52986783260`, commit `638cba1`, https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52986783260):
  - `Rust tests & FFI header check`: success (25/25 tests, cbindgen header in sync).
  - `Build OBS plugin (Windows x64)`: success. Artifact `MuteAd-windows-x64.zip` (id
    `18339905149`, 2,985,931 bytes) downloaded via 302 Location without Authorization and
    verified (inner zip + both identical DLL paths + locale files). Final docs commit is
    `[skip ci]` so this verified code artifact remains the latest build.
- Run 8 (`52977893720`, commit `1d20d4e`, https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/52977893720):
  - `Rust tests & FFI header check`: success (Windows MSVC: 24/24 tests, cbindgen header in sync).
  - `Build OBS plugin (Windows x64)`: success. Artifact `MuteAd-windows-x64.zip` (id
    `18336100134`, 2,975,697 bytes) downloaded without auth on the 302 redirect and verified
    as listed at the top of this file. Final docs-only commit is marked `[skip ci]` so this
    verified code artifact remains the latest build.

## Next

1. Optional: push a `v*` tag (e.g. `v0.1.0`) to auto-publish a GitHub Release.
2. Manual GUI verification of the updated `TEST_PLAN.md` sections 2–8 on real Windows/OBS
   hardware (isolated audio mixer separation, low-memory sleep transitions, binary-cache
   fallback logs, rendering/IME regression, resize/popup-close flicker check). Plugin load,
   CI, and artifact verification are done.
