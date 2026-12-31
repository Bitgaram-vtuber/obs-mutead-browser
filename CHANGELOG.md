# 변경 이력 (Changelog)

MuteAd의 주요 변경 사항을 기록합니다. 형식은
[Keep a Changelog](https://keepachangelog.com/ko/1.1.0/)를 따르고, 버전은
[유의적 버전(Semantic Versioning)](https://semver.org/lang/ko/)을 따릅니다.

> 관련 문서: [README.md](README.md) · [README.en.md](README.en.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [TEST_PLAN.md](TEST_PLAN.md)

## [미배포] (Unreleased)

### 변경

- **라이선스:** 저장소 라이선스를 `0BSD`에서 **Blue Oak Model License 1.0.0 (`BlueOak-1.0.0`)**으로
  전환했습니다. `LICENSE`에는 공식 원문을 수정 없이 그대로 담았고, `README.md`·`README.en.md`
  배지와 라이선스 안내, `THIRD_PARTY_NOTICES.md`, `Cargo.toml`의 SPDX 식별자, `src/`·
  `CMakeLists.txt`의 SPDX 헤더도 모두 `BlueOak-1.0.0`으로 맞췄습니다. `v0.1.0` 태그와 릴리스는
  역사적 기록으로서 `0BSD`를 그대로 유지하며, `BlueOak-1.0.0`은 다음 릴리스(`v0.1.1`)부터
  적용됩니다.
- **필터:** 기본 `filterslists-KO` 목록을 **Standard → Unified**로 전환했습니다. 공식 문서 기준
  Unified는 Standard 규칙에 YouTube 등 주요 국제 사이트 대응을 더한 목록입니다. Rust
  `ListVariant::default()`, C++ 설정 기본값(`unified`), 속성 드롭다운 순서(Unified → Standard →
  Classic), 한·영 로케일의 `(권장)` 표시가 모두 Unified 기준으로 바뀌었습니다. 기본값 변경으로
  설정 JSON이 달라져 기존 Standard 기준 `engine-*.bin` 바이너리 캐시는 자동으로 무효화됩니다.
  `filter-settings.json`이나 소스 속성에 이미 저장된 목록 종류 선택은 그대로 유지됩니다.
- 문서: `ARCHITECTURE.md`·`TEST_PLAN.md`를 한국어로 전면 개편(환경 맵 구조, 트랙 A/B 한글 IME,
  실제 코드 기준 경로·로그 반영, 표 번호 정리).
- 문서: 이 `CHANGELOG.md`와 GitHub 이슈 템플릿(`.github/ISSUE_TEMPLATE/`) 추가.
- CI: `build-windows.yml`에서 자동 GitHub Release 게시 단계를 제거(Release는 유지보수자가 직접
  게시). 아티팩트는 스테이징한 `package/` 폴더를 직접 올려 `MuteAd-windows-x64` 아티팩트를
  내려받으면 `MuteAd-windows-x64.zip` 하나로 바로 풀리도록 수정(이중 zip 제거).

## [0.1.0] - 2027-01-01

첫 공개 릴리스입니다. (태그 `v0.1.0`, 커밋 `53c6476`)

### 추가

- **OBS Studio 33.x용 네이티브 브라우저 소스** `MuteAd 브라우저 (광고 차단)` /
  `MuteAd Browser (Ad-Block)` (Windows x64, OBS 33.0.3 SDK로 빌드해 33.0.x·33.1.x 호환).
  시스템 **Microsoft Edge WebView2 Evergreen Runtime**을 사용하며 Chromium을 번들하지 않음.
- **네트워크 계층 광고·트래커 차단**: Rust **`adblock-rust`** 엔진을 FFI(안전 Rust 코어 +
  `catch_unwind` 경계의 FFI 크레이트)로 붙이고 모든 OBS 소스가 전역 엔진 하나를 `ArcSwap`
  스냅샷으로 공유. `WebResourceRequested`에서 동기·할당 최소 경로로 차단(HTTP 403 합성 응답).
- **필터 목록 런타임 다운로드(배포본 미번들)**: `filterslists-KO` Standard(기본)·Unified·Classic
  택 1, EasyList(기본)·EasyPrivacy(기본)·uBlock Filters / Badware, 사용자 필터 목록 URL,
  커스텀 규칙, 사이트별 화이트리스트, 오프라인 폴백 규칙. WinHTTP 백그라운드 갱신(시작 직후 1회
  + 6시간 간격 + 수동 "필터 지금 업데이트", 16 MiB 상한, HTTP 200만).
- **바이너리 스냅샷 캐시**: 컴파일된 엔진을 `engine-<cache_key>.bin`으로 저장해 콜드 스타트
  필터 초기화가 `.txt` 파싱 중앙값 **80.1 ms → 6.1 ms**(약 13배, 로컬 Linux x86_64 릴리스
  벤치·기본 3목록 약 15만 규칙, 스냅샷 7,085,336 B). 캐시 키는 길이 프리픽스를 쓴 표준
  FNV-1a 64비트, 손상/오래된 캐시는 `.txt` 재파싱으로 폴백.
- **DirectComposition + Windows.Graphics.Capture 렌더링**: GPU `CopyResource` 1회·CPU 복사 0회,
  공유 슬롯 3개를 OBS가 슬롯마다 한 번만 열어 재사용, 변경 프레임 스킵(dirty-frame skip),
  투명 배경(premultiplied-alpha), FPS 제한, WGC 슬롯 세트 generation과 은퇴 큐.
- **트랙 A + 트랙 B 입력(한글/CJK IME)**: OBS 기본 Interact 창 호환(마우스·키·포커스 →
  `SendMouseInput`/CDP)과, 속성의 `상호작용 창 열기 (한글 입력)` 버튼으로 여는 네이티브 Win32
  팝업 창(같은 컨트롤러를 `put_ParentWindow`로 다시 부착, `WM_SETFOCUS`에서 한 틱 지연한
  `MoveFocus`, 팝업 클라이언트 영역 크롭 캡처, 리사이즈, Backspace 직후 클릭 80 ms 지연 가드,
  blur 기반 안전한 조합 종료).
- **스마트 자동 절전**: 숨김 시 `TrySuspend()`/`Resume()`(새로고침 없음), 오디오·WebSocket·
  EventSource가 살아 있으면 캡처만 멈추고 `MemoryUsageTargetLevel(Low)`, 저메모리와 절전 전환을
  섞지 않음, 읽기 전용 실시간 카운터 훅(EventSource `close()`/`CLOSED` 구분).
- **오디오 자동 관리**: 환경당 대표 소스 1개만 WASAPI 프로세스 루프백(`AudioCapture`, MTA
  스레드)으로 OBS 믹서에 출력하는 고정 leader(sticky owner) 방식으로 중복·에코 방지. 소스별
  체크박스 `독립 오디오 사용 (별도 볼륨 조절)`(`Use isolated audio (separate volume)`)로
  `WebView2-isolated-<profile>` 환경을 따로 써서 독립 믹서 볼륨·별도 로그인 지원(비밀번호
  저장·자동 로그인은 의도적으로 미구현).
- **안정성·복구**: `ProcessFailed` 상한 복구(60초에 3회, 브라우저 프로세스 종료는 환경 단위),
  이벤트 핸들러 토큰 역순 해제, WebView2 Runtime이 없을 때 친절한 로그 후 안전 비활성화,
  팝업 차단, 코스메틱/커스텀 CSS 중복 주입 방지, iframe 출처 한계 문서화.
- **패키징·문서**: OBS 33 포터블 레이아웃과 **OBS 34.0 대비 `C:\ProgramData\obs-studio\plugins\mutead\`**
  설치 경로 안내(구형 `obs-plugins\64bit\` 경로는 OBS 34.0부터 미지원), `0BSD` 라이선스,
  `THIRD_PARTY_NOTICES.md`, 한국어/영어 README, 한·영 로케일.

### 수정 (안정성)

- 코드 리뷰에서 찾은 **11건** 수정: WASAPI 타임스탬프 100 ms 재동기화, WGC `Resize()` 수명
  레이스(세대 + `AcknowledgeGeneration()` + 은퇴 큐), 팝업 복귀 잔상(`AcquireResult::Reset`),
  트랙 A 비ASCII 키 `pressed_keys` 누수, 오디오 대표 소스 고정(sticky leader), 코스메틱 캐시
  키 `(host, path)` 정규화, WebView2 이벤트 토큰 9종 역순 해제, EventSource 훅 해제 정확성,
  `FilterService::ApplySettings()`의 엔진 캐시 즉시 저장 예약 등.
- 폴리싱 **4건** + 스레드 오프로드: `util.hpp` `Fnv1a64` 표준 offset basis
  (`14695981039346656037`) 수정, `WriteTextFile()` 원자적 쓰기(`.tmp` +
  `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`), `ReadTextFile()` 짧은
  읽기/실패 시 안전 실패, 빈 캐시 경로 가드, `ApplySettings()` 캐시 저장을 필터 워커
  스레드로 위임. MSVC 호환을 위해 C++26 `std::atomic::fetch_max`를 CAS로 교체.

### 검증

- `cargo test --workspace --locked`: **25/25 통과**(core 22 + FFI 3), cbindgen 헤더 일치.
- GitHub Actions Windows x64 빌드(러너 `windows-2025`, 컴파일러 MSVC) 통과,
  `MuteAd-windows-x64.zip` 아티팩트 생성·검증(`mutead.dll` **3,540,992 B**, 최적화 전
  3,417,600 B 대비 +123,392 B). GitHub Release `v0.1.0` 자산은 `MuteAd-windows-x64.zip`.
- **솔직한 한계:** Windows OBS GUI에서의 수동 체크리스트(`TEST_PLAN.md` 2~10장 — 렌더링,
  절전, 필터, 트랙 A/B 한글 IME, 오디오, 성능 수치)는 아직 커뮤니티/실기기 검증 대기 중입니다.
  로컬에서 확인된 것은 플러그인 로드(설치형 OBS 33.0.3, Intel Iris Xe, `OBS_PLUGINS_PATH`)와
  CI 빌드·아티팩트, Linux 릴리스 Rust 벤치마크까지입니다.

[미배포]: https://github.com/Bitgaram-vtuber/obs-mutead-browser/compare/v0.1.0...main
[0.1.0]: https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/tag/v0.1.0
