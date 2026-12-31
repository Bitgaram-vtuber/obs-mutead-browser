# MuteAd — OBS 브라우저 소스 (광고 차단)

[English](#english) | [한국어](#한국어)

## 한국어

MuteAd는 OBS Studio 33.x용 Windows x64 네이티브 **브라우저 소스 플러그인**입니다.
시스템에 설치된 **Microsoft Edge WebView2 Evergreen Runtime**만 사용하며(Chromium을 번들하지
않음), `DirectComposition + Windows.Graphics.Capture(WGC)` 파이프라인으로 페이지를 OBS로
전달하고, 광고·트래커 차단을 네트워크 단계(`WebResourceRequested`)에서 수행합니다.
라이선스는 **0BSD**입니다.

### 주요 기능

- OBS 소스 속성: URL, 너비/높이, FPS 제한, 투명 배경, 커스텀 CSS, 새로고침, 광고 차단 ON/OFF,
  차단된 요청 수, 숨김 시 절전 모드(자동/항상 완전 절전/절전 안 함), OBS 오디오 믹서 연동.
- **필터 목록**: `filterslists-KO` Standard(기본 ON)·Unified·Classic(상호 배타), EasyList(기본 ON),
  EasyPrivacy(기본 ON), uBlock Filters / Badware(선택), 사용자 필터 URL 추가/삭제, 커스텀 룰,
  사이트별 화이트리스트, 팝업 차단, 최소 Cosmetic CSS(기본 ON), "필터 지금 업데이트" 버튼과
  마지막 업데이트 시각 표시.
- 필터 목록은 저장소/배포본에 포함하지 않고 런타임에 공식 URL에서 내려받아
  `%LocalAppData%\MuteAd\filter-cache`에 캐시합니다. 오프라인 최초 실행 시에는 자체 작성한
  초소형 폴백 규칙을 사용합니다.
- **공유 최적화**: 프로세스 전역 WebView2 환경 1개, 전역 필터 엔진(Rust) 1개 공유.
- **스마트 자동 절전(기본 Auto)**: 숨김 상태에서 오디오 재생 중이면 절전 안 함,
  WebSocket/EventSource 활성 페이지는 WGC 캡처만 정지(`TrySuspend` 생략), 그 외에는 캡처 정지 +
  `TrySuspend()`. 복귀 시 새로고침 없이 `Resume()`으로 깨어납니다.
- **Dirty-frame 최적화**: 새 WGC 프레임이 없으면 GPU 텍스처 복사를 생략합니다.
- **보안**: `AddHostObjectToScript` 미사용. 페이지와의 통신은 타입이 지정된 JSON
  `WebMessageReceived`/`PostWebMessageAsJson`만 사용합니다. 렌더링 실패(`ProcessFailed`) 시
  상한이 있는 자동 복구를 수행합니다.

### 요구 사항

- Windows 10 22H2 / Windows 11 x64
- OBS Studio **33.x** (64비트; 33.0.x·33.1.x 모두 지원)
- Microsoft Edge **WebView2 Evergreen Runtime** (Windows 11 및 최신 Windows 10에는 기본 설치됨;
  미설치 시 [공식 페이지](https://developer.microsoft.com/microsoft-edge/webview2/)에서 설치)
- 빌드 시: Visual Studio 2022 C++ 빌드 도구, CMake 3.28+, Rust stable(`x86_64-pc-windows-msvc`),
  인터넷 접속(WebView2 SDK NuGet 및 OBS SDK 다운로드)

### 설치

`MuteAd-windows-x64.zip`은 OBS 33의 서드파티 플러그인 레이아웃
(`obs-studio\plugins\mutead\mutead.dll` + `data\`)으로 패키징되어 있습니다. OBS 33.0.3 API로
빌드되므로 33.0.x와 33.1.x 모두에서 로드됩니다(OBS는 플러그인의 패치 버전을 무시하고 더 높은
major.minor만 거부합니다).

1. GitHub Releases에서 `MuteAd-windows-x64.zip`을 내려받습니다.
2. 사용 환경에 맞게 설치합니다.

**포터블 OBS** — `obs-studio\plugins\mutead\`가 `obs64.exe` 기준 `..\..\plugins\mutead\`에
오도록 `obs-studio` 폴더에 압축을 풉니다.

```
obs-studio\
├── bin\64bit\obs64.exe
└── plugins\
    └── mutead\
        ├── mutead.dll              ← OBS 33 로더가 읽는 위치
        ├── bin\64bit\mutead.dll    ← 고전 레이아웃(동일 바이너리)
        ├── data\locale\en-US.ini
        ├── data\locale\ko-KR.ini
        ├── LICENSE
        ├── THIRD_PARTY_NOTICES.md
        └── README.md
```

**설치형 OBS(비포터블)** — OBS 33은 `C:\ProgramData\obs-studio\plugins\<Plugin>\`에서 서드파티
플러그인을 찾습니다. zip 안의 `obs-studio\plugins\mutead` 폴더를
`C:\ProgramData\obs-studio\plugins\mutead`로 복사합니다(관리자 권한 필요). 또는 zip을 임의의
폴더에 풀고 `OBS_PLUGINS_PATH` 환경 변수를 `mutead\mutead.dll`이 들어 있는 `plugins` 폴더로
지정하면 Program Files/ProgramData를 건드리지 않고 로드됩니다(예: `C:\MuteAd\plugins\mutead\mutead.dll`
이 되도록 풀었다면 `setx OBS_PLUGINS_PATH C:\MuteAd\plugins`).

3. OBS를 시작하고 소스 추가 → **MuteAd 브라우저 (광고 차단)** (영문 UI: **MuteAd Browser (Ad-Block)**)을
   선택합니다.
4. 필요 시 소스 속성에서 URL·크기·FPS·투명 배경·절전 모드·필터 설정을 조정합니다.

> 고전 OBS 플러그인 레이아웃(`obs-studio\obs-plugins\64bit\mutead.dll` +
> `obs-studio\data\obs-plugins\mutead\data`)을 사용하는 환경에서도 `bin\64bit\mutead.dll`을
> `obs-plugins\64bit\`에, `data\locale\*.ini`를 `data\obs-plugins\mutead\data\locale\`에 복사해
> 동작합니다.

### 사용 팁

- **절전 모드**: `자동(Auto)`(기본), `항상 완전 절전`, `절전 안 함`.
  - Auto: 오디오 재생 중 → 깨어 있음 / WebSocket·EventSource 활성 → 캡처만 정지 /
    그 외 → 캡처 정지 + `TrySuspend()`.
- **필터 설정은 모든 MuteAd 소스가 공유**합니다(프로세스 전역 엔진 1개). 설정은
  `%LocalAppData%\MuteAd\filter-settings.json`에 저장됩니다.
- **오디오**: 모든 소스가 같은 WebView2 브라우저 프로세스의 오디오를 공유하므로, 여러 MuteAd
  소스가 동시에 있으면 각 소스에 같은 브라우저 오디오가 들어올 수 있습니다. 중복 소스는 OBS
  오디오 믹서에서 음소거하세요.
- **필터 업데이트 주기**: 시작 직후 1회 + 6시간마다 자동 갱신되며, 속성 창의
  "필터 지금 업데이트" 버튼으로 즉시 갱신할 수 있습니다.

### 소스에서 빌드하기

```powershell
# Rust 단위 테스트 + FFI 헤더 검사
cargo test --workspace --locked

# OBS Studio 33.0.3 소스에서 libobs / obs-frontend-api SDK 준비 (CI와 동일)
#   <obs-src> 에서:
#   cmake -S <obs-src> -B <obs-build> -G "Visual Studio 17 2022" -A x64 ^
#     -DOBS_CMAKE_VERSION:STRING=3.0.0 -DENABLE_CORE_MODULES=OFF -DENABLE_PLUGINS=OFF ^
#     -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF -DENABLE_HEVC=OFF ^
#     -DBUILD_TESTS=OFF -DENABLE_UNIT_TESTS=OFF -DENABLE_TEST_INPUT=OFF
#   cmake --build <obs-build> --config Release --target libobs obs-frontend-api --parallel
#   cmake --install <obs-build> --config Release --component Development --prefix C:\obs\prefix

# 플러그인 빌드
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  "-DCMAKE_PREFIX_PATH=C:\obs\prefix;<obs-src>\.deps\obs-deps-2026-10-23-x64;<obs-src>\.deps\obs-deps-qt6-2026-10-23-x64"
cmake --build build --config Release --parallel
cmake --install build --config Release --prefix staging
```

CI(`.github/workflows/build-windows.yml`)가 Windows x64에서 Rust 테스트, cbindgen 헤더 일치 검사,
OBS SDK 빌드, 플러그인 빌드, `MuteAd-windows-x64.zip` 패키징 및 업로드(태그 푸시 시 GitHub Release
자동 생성)를 수행합니다.

### 문서

- [ARCHITECTURE.md](ARCHITECTURE.md) — 구조, 스레딩, 해제 순서, 최적화
- [TEST_PLAN.md](TEST_PLAN.md) — Windows / Intel Iris Xe 실측 체크리스트
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) — 서드파티 고지 및 필터 목록 출처
- [LICENSE](LICENSE) — 0BSD

---

## English

MuteAd is a native **browser source plugin** for OBS Studio 33.x on Windows x64. It renders
pages with the system-installed **Microsoft Edge WebView2 Evergreen Runtime** (no bundled
Chromium), delivers frames to OBS through a `DirectComposition + Windows.Graphics.Capture
(WGC)` pipeline, and blocks ads and trackers at the network layer (`WebResourceRequested`).
Licensed under **0BSD**.

### Features

- Source properties: URL, width/height, FPS limit, transparent background, custom CSS,
  reload button, ad-block ON/OFF, blocked-request counter, sleep mode when hidden
  (Auto / Always fully sleep / Never), and OBS audio mixer integration.
- **Filter lists:** `filterslists-KO` Standard (default ON), Unified and Classic (mutually
  exclusive), EasyList (ON), EasyPrivacy (ON), uBlock Filters / Badware (optional), user
  filter list URLs, custom rules, per-site whitelist, popup blocking, minimal cosmetic CSS
  (ON), "Update filters now" button and last-updated timestamp.
- Filter lists are **never bundled**; they are downloaded at runtime from their official
  URLs and cached under `%LocalAppData%\MuteAd\filter-cache`. A tiny self-authored offline
  fallback ruleset is used before any list has been cached.
- **Shared optimization:** a single process-wide WebView2 environment and a single global
  Rust filter engine shared by all sources.
- **Smart auto-suspend (default Auto):** hidden sources never sleep while playing audio;
  pages with active WebSocket/EventSource connections only pause WGC capture (no
  `TrySuspend()`); everything else pauses capture and calls `TrySuspend()`. Waking uses
  `Resume()` and never reloads the page.
- **Dirty-frame optimization:** GPU texture copies are skipped when WGC produced no new frame.
- **Security:** `AddHostObjectToScript` is not used. The only host/page channel is typed
  JSON over `WebMessageReceived` / `PostWebMessageAsJson`. `ProcessFailed` triggers bounded
  automatic recovery.

### Requirements

- Windows 10 22H2 or Windows 11, x64
- OBS Studio **33.x** (64-bit; 33.0.x and 33.1.x are supported)
- Microsoft Edge **WebView2 Evergreen Runtime** (preinstalled on Windows 11 and current
  Windows 10; otherwise install from
  [Microsoft](https://developer.microsoft.com/microsoft-edge/webview2/))
- To build: Visual Studio 2022 C++ build tools, CMake 3.28+, Rust stable
  (`x86_64-pc-windows-msvc`), internet access (WebView2 SDK NuGet and OBS SDK)

### Install

`MuteAd-windows-x64.zip` is packaged in OBS 33's third-party plugin layout
(`obs-studio\plugins\mutead\mutead.dll` + `data\`). It is built against the OBS 33.0.3 API,
so it loads on both 33.0.x and 33.1.x (OBS ignores the plugin's patch version and only
rejects a higher major.minor).

1. Download `MuteAd-windows-x64.zip` from GitHub Releases.
2. Install it for your OBS setup.

**Portable OBS** — extract into the `obs-studio` folder so that
`obs-studio\plugins\mutead\` sits at `..\..\plugins\mutead\` relative to `obs64.exe`:

```
obs-studio\
├── bin\64bit\obs64.exe
└── plugins\
    └── mutead\
        ├── mutead.dll              ← loaded by the OBS 33 portable plugin loader
        ├── bin\64bit\mutead.dll    ← classic layout (same binary)
        ├── data\locale\en-US.ini
        ├── data\locale\ko-KR.ini
        ├── LICENSE
        ├── THIRD_PARTY_NOTICES.md
        └── README.md
```

**Installed (non-portable) OBS** — OBS 33 looks for third-party plugins in
`C:\ProgramData\obs-studio\plugins\<Plugin>\`. Copy the zip's
`obs-studio\plugins\mutead` folder to `C:\ProgramData\obs-studio\plugins\mutead` (requires
administrator rights). Alternatively extract the zip anywhere and point the
`OBS_PLUGINS_PATH` environment variable at the `plugins` folder that contains
`mutead\mutead.dll` (for example, if it is `C:\MuteAd\plugins\mutead\mutead.dll`, run
`setx OBS_PLUGINS_PATH C:\MuteAd\plugins`); this avoids touching Program Files/ProgramData.

3. Start OBS, add a source, and pick **MuteAd Browser (Ad-Block)** (Korean UI:
   **MuteAd 브라우저 (광고 차단)**).
4. Adjust URL, size, FPS, transparency, sleep mode and filter settings in the source
   properties as needed.

> Installations that use the legacy plugin layout
> (`obs-studio\obs-plugins\64bit\mutead.dll` + `obs-studio\data\obs-plugins\mutead\data`)
> can copy `bin\64bit\mutead.dll` to `obs-plugins\64bit\` and `data\locale\*.ini` to
> `data\obs-plugins\mutead\data\locale\` instead.

### Notes

- **Sleep mode:** `Auto` (default), `Always full sleep`, `Never sleep`. In Auto, hidden
  sources stay awake while playing audio, pause only capture while WebSocket/EventSource
  connections are active, and otherwise pause capture + `TrySuspend()`.
- **Filter settings are shared by all MuteAd sources** and stored in
  `%LocalAppData%\MuteAd\filter-settings.json`.
- **Audio:** because all sources share one WebView2 browser process, multiple MuteAd
  sources may receive the same browser audio; mute duplicate sources in the OBS mixer.
- **Filter refresh:** automatically shortly after startup and every 6 hours, plus on demand
  with the "Update filters now" button.
- **Build & CI:** see `.github/workflows/build-windows.yml`; every push runs Rust tests,
  the cbindgen header consistency check, builds the OBS 33 SDK + plugin, and uploads
  `MuteAd-windows-x64.zip`. Pushing a `v*` tag also publishes a GitHub Release.
- **Docs:** [ARCHITECTURE.md](ARCHITECTURE.md), [TEST_PLAN.md](TEST_PLAN.md),
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [LICENSE](LICENSE).
