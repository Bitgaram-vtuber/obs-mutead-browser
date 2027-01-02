# MuteAd 아키텍처

> 관련 문서: [ARCHITECTURE.en.md](ARCHITECTURE.en.md) · [README.md](README.md) · [README.en.md](README.en.md) · [LICENSING.md](LICENSING.md) · [TEST_PLAN.md](TEST_PLAN.md) · [CHANGELOG.md](CHANGELOG.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

MuteAd는 Windows x64용 **OBS Studio 33.x 네이티브 브라우저 소스 플러그인**입니다. 웹페이지는
번들 Chromium 없이 시스템의 **Microsoft Edge WebView2 Evergreen Runtime**으로 렌더링하고,
광고·트래커는 **네트워크 계층**(`WebResourceRequested`)과 최소 코스메틱 CSS로 차단합니다.
한글·CJK 입력은 **트랙 A(OBS 기본 Interact 호환) + 트랙 B(네이티브 Win32 IME 팝업 창)**
투트랙으로 처리합니다.

## 전체 구조

```
[OBS 그래픽 스레드]
  MuteAdSource — tick / render → gs_texture_open_shared (WGC 슬롯 3개 캐시) → gs_draw_sprite
                ← obs_source_output_audio (WASAPI 프로세스 루프백 스레드, MTA)
        │ PostTask(WM_APP+0x41) / atomics + sequence
        ▼
[WebView2 UI 스레드 (STA, 프로세스 전역 1개)]
  WebViewRuntime::Impl — UI WndProc 1개 + 작업 큐

  환경 맵 (key = audio profile, single-flight 생성)
    ├─ "" (공유 기본, 로그에는 shared) — %LocalAppData%\MuteAd\WebView2
    │    → 소스 여러 개가 브라우저 프로세스 1개 · 메모리 1벌 · 로그인 1개 공유
    └─ "<profile>" (선택: 독립 오디오 ON 소스마다)
         — %LocalAppData%\MuteAd\WebView2-isolated-<profile>
         → 별도 브라우저/Audio Service 프로세스 · 독립 OBS 믹서 볼륨 · 별도 로그인

  세션(소스)마다: 화면 밖으로 숨기지 않은(primary monitor 0,0) host HWND + DirectComposition visual +
                 ICoreWebView2CompositionController
  트랙 A: OBS 기본 Interact 입력 (mouse_* · key_click · focus) → CDP / SendMouseInput
  트랙 B: 네이티브 Win32 팝업 창 (한글/CJK IME)
          — 같은 컨트롤러를 put_ParentWindow로 팝업 HWND에 다시 부착 (재생성·새로고침 없음)
  WebResourceRequested → FilterService(전역) → FilterFfi → Rust (ArcSwap 스냅샷)
        │ FrameArrived (free-threaded)
        ▼
[WGC 워커 스레드 (세션마다)]
  WgcCapture — Windows.Graphics.Capture 아이템 + D3D11 device + 공유 슬롯 3개
  GPU CopyResource 1회 → sequence + generation 발행 ← OBS가 gs_texture_open_shared로 오픈
```

---

## 1. 모듈과 소스 등록

- `src/plugin-main.cpp`가 모듈을 한 번만 선언(`OBS_DECLARE_MODULE()`)하고
  `OBS_MODULE_USE_DEFAULT_LOCALE("mutead", "en-US")`를 사용합니다.
- `obs_module_load()`는 먼저 WebView2를 확인합니다. Evergreen Runtime이 없으면 친절한 안내
  로그를 남기고 `false`를 반환하며, OBS는 충돌 없이 모듈만 건너뜁니다.
- 있으면 `obs_register_source()`로 소스를 등록하고 `obs_source_info.id = "mutead_browser_source"`
  를 씁니다. `obs_source_info`는 모듈 수명 동안 유지되는 함수 내부 `static`입니다.
  (`icon_type = OBS_ICON_TYPE_BROWSER`, Track A용 `mouse_click`·`mouse_move`·`mouse_wheel`·
  `focus`·`key_click` 콜백 등록 — 4장 참고)
- 표시 이름은 `data/locale/ko-KR.ini`·`data/locale/en-US.ini`에서 가져옵니다:
  `MuteAd 브라우저 (광고 차단)` / `MuteAd Browser (Ad-Block)`.
- `obs_module_unload()`는 **WebView2 런타임 스레드를 먼저 멈춘 뒤** 필터 다운로드 워커를
  멈춥니다. 그래야 파괴된 엔진과 콜백이 경합하지 않습니다.
- 로드/언로드 로그:
  `[MuteAd] 플러그인 로드 완료 (WebView2 <버전>, ABI v<n>)`, `[MuteAd] 플러그인 언로드 완료`.

## 2. 프로세스 전역 WebView2 구조 — 환경 맵 (최적화 ①)

`WebViewRuntime` 싱글턴 하나가 다음을 소유합니다.

- **전용 STA UI 스레드**: 메시지 전용 작업 창(`WM_APP+0x41` 작업 큐, `WM_APP+0x42` 종료)으로
  모든 WebView2 콜백을 펌프합니다. 다른 스레드(OBS 소스 스레드 등)는 `PostTask`로만 작업을
  넘기므로 WebView2 객체가 아파트먼트 경계를 넘지 않습니다.
- **환경 맵(`std::map<std::wstring, EnvSlot>`, key = audio profile)**: 키마다 **single-flight**
  로 생성합니다(`EnvSlot::creating` + `waiters`). 동시에 세션이 만들어져도 같은 키의 진행 중인
  환경 생성을 함께 기다리며, 환경 생성 완료 시 대기열의 세션을 한꺼번에 컨트롤러 생성 단계로
  넘깁니다. 환경 맵 키는 공유 기본이면 빈 문자열 `""`이고, 독립 오디오 소스는
  `EnvKeyFor(audio_profile)`로 정해지는 소스 설정의 프로필 id입니다(로그에는 공유가 `shared`로
  표시됨).
  - **공유 기본 환경(`""`)**: UserDataFolder `%LocalAppData%\MuteAd\WebView2`.
    `독립 오디오 사용` OFF인 모든 소스가 여기 들어가 **브라우저 프로세스 1개, 메모리 1벌,
    로그인 세션 1개**를 공유합니다. 이 환경은 프로세스 수명 동안 유지됩니다.
  - **독립 오디오 환경(`<profile>`)**: `독립 오디오 사용` ON 소스마다 소스 설정에 영속되는
    안정적인 난수 `audio_profile`(허용 문자 집합 밖 문자는 새 난수 id로 대체)을 가지며,
    UserDataFolder `%LocalAppData%\MuteAd\WebView2-isolated-<profile>`에 **별도의
    브라우저/Audio Service 프로세스, 독립 OBS 믹서 볼륨 바, 별도 로그인**을 가집니다.
    (비밀번호 저장·자동 로그인은 구현하지 않습니다.) 해당 프로필의 마지막 소스가 파괴되거나
    공유로 되돌아가면 환경 참조를 해제해 브라우저 프로세스가 종료되게 하고, **프로필 폴더는
    남겨** 다음에 로그인이 유지되게 합니다. 체크박스를 바꾸면(`SetIsolatedAudio`) 선택한
    환경 위에서 컨트롤러를 다시 만듭니다.
- **세션별 WebView2 객체**: host HWND, `ICoreWebView2CompositionController`, 컨트롤러,
  컴포지션 컨트롤러, DirectComposition device/target/visual, 이벤트 토큰, Track A/B 입력 상태.
  프로세스 간 OBS가 읽는 세션 상태는 `SessionShared`의 원자값(차단 수, WS/ES 카운트, 재생 중
  오디오, `browser_pid`, `audio_output_enabled`, `page_loaded`, `suspended`, `capture_active`,
  `recoveries`)에 있습니다.

브라우저 스위치(`kBrowserArguments`):

- 첫 실행/백그라운드 네트워킹, 번역, 동기화, 브라우저 확장, 알림, 자동 업데이트 관련 UI,
  자동 DevTools를 끕니다. `put_AllowSingleSignOnUsingOSPrimaryAccount(FALSE)`,
  `put_AreBrowserExtensionsEnabled(FALSE)`도 설정합니다.
- 사이트 로그인·미디어 재생·투명 배경·입력·IME에 영향을 주지 않는 보수적 절전 스위치를
  추가했습니다(최종 최적화 패스):
  `--disable-breakpad`(충돌 업로드 없음), `--disable-domain-reliability`,
  `--disable-client-side-phishing-detection`,
  `--disable-component-extensions-with-background-pages`, `--no-pings`(하이퍼링크 감사 핑 없음),
  `--disable-background-mode`.
- 기존의 안전한 스위치(`--autoplay-policy=no-user-gesture-required`,
  `--disable-background-networking`, `--disable-features=msWebOOUI,...`)는 유지합니다.
  보이는 페이지나 오디오 재생 페이지의 타이머/렌더링을 조절할 수 있는 플래그는 의도적으로
  넣지 않았습니다. Edge 자체 팝업 차단은 끄고(`--disable-popup-blocking`) MuteAd가 직접
  팝업을 결정합니다.

호스트 창과 투명도:

- 호스트 창은 주 모니터 `(0, 0)`에 `WS_POPUP` + `WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
  WS_EX_TRANSPARENT`로 만들고 `SetWindowPos(host, HWND_BOTTOM, 0, 0, phys_w, phys_h,
  SWP_NOACTIVATE | SWP_SHOWWINDOW)`로 표시·유지합니다. `WS_EX_LAYERED`/`LWA_ALPHA`는 사용하지
  않아 호스트 창과 WebView2가 항상 100% 불투명(alpha 255)으로 그려지고, WGC는 이 불투명한
  창을 캡처합니다(알파 1/255 레이어드 창은 WGC가 투명/검은 화면으로 캡처하는 문제가 있었음).
  `WS_EX_NOREDIRECTIONBITMAP`과 화면 밖 `(-32000, -32000)` 배치도 Windows 11 / Intel Iris Xe에서
  WGC가 검은 프레임만 주는 문제가 있어 사용하지 않습니다. 상호작용 팝업 창(Track B)은 열릴 때
  정상적인 전면 불투명 창으로 표시됩니다. 창 크기는 `GetDpiForWindow` 기준으로 보정해
  125%/150% DPI에서도 물리 픽셀 크기가 `target_w`/`target_h`보다 작아지지 않게 합니다.
  **컴포지션 컨트롤러만** 캡처하며 `PrintWindow`/BitBlt/GDI 화면 캡처는 어디에도 쓰지 않습니다.
- 소스의 `투명 배경` 옵션이 켜져 있으면 `DefaultBackgroundColor`를 완전 투명(alpha 0)으로
  설정합니다.

## 3. 렌더링과 캡처 파이프라인

1. `CreateCoreWebView2CompositionController`가 페이지를 호스트 창의 DirectComposition visual에
   렌더링합니다.
2. `WgcCapture`가 그 창에 대한 `Windows.Graphics.Capture` 아이템, free-threaded D3D11 device,
   `D3D11_RESOURCE_MISC_SHARED` RGBA 텍스처 3개(슬롯)를 만듭니다.
3. `FrameArrived`(소스의 FPS 제한으로 스로틀) 때 free-threaded 워커가 WGC 프레임 표면을
   `ID3D11Texture2D`로 받아 다음 슬롯(최신/그리는 중인 슬롯은 절대 아님)으로 GPU
   `CopyResource`/`CopySubresourceRegion`을 1회 수행하고, `Flush()`한 뒤 슬롯 인덱스와 원자적
   시퀀스 번호를 발행합니다. 파이프라인 어디에도 CPU 리드백이나 CPU 메모리 복사는 없습니다.
4. OBS 그래픽 스레드는 WGC 슬롯마다 OBS 공유 텍스처 하나를 캐시(`gs_texture_open_shared`)해
   프레임마다 재사용합니다. 캡처 객체·슬롯 세트 generation·공유 핸들이 바뀔 때(세션 재생성/
   리사이즈)만 슬롯을 다시 열고, 가장 최신 슬롯을 premultiplied-alpha 블렌드 상태 안에서
   `gs_draw_sprite`로 그립니다. 그리기 크기는 팝업 크기가 아니라 **소스 설정의 너비/높이**라서,
   크기를 바꾼 네이티브 상호작용 팝업도 OBS 소스를 꽉 채웁니다.
5. **슬롯 세트 generation과 은퇴 큐(retired queue):** 발행 정보에는 슬롯 세트 generation이
   함께 실립니다. `Resize()`/`Stop()`/`Start()` 때 생산자는 발행을 무효화(`published = 0`,
   `generation++`, `sequence++`)하고, 소비자는 `AcquireResult::Reset`을 받으면 즉시 그리기를
   멈추고 캐시한 OBS 텍스처를 파괴합니다(팝업 복귀/리사이즈 중 오래된 프레임 잔상 없음).
   그다음 `AcknowledgeGeneration(new_generation)`을 호출합니다. 이전 슬롯 세트는 WGC의
   `retired` 큐에 보관되어 이 확인(ack) 이후에만 해제되므로, OBS 그래픽 스레드가 아직 그리는
   중일 수 있는 공유 텍스처를 `Resize()`가 먼저 해제하는 일이 없습니다. `gs_texture_open_shared`
   는 레거시 32비트 `D3D11_RESOURCE_MISC_SHARED` 공유 HANDLE(<= 32비트로 가드)을 받습니다.
   OBS API는 임의의 NT 핸들을 받지 않기 때문입니다.
6. **팝업 클라이언트 영역 크롭:** WGC 창 캡처는 제목 표시줄·비클라이언트 프레임을 포함한
   DWM 확장 프레임 경계를 돌려줍니다. 그래서 Track B 팝업처럼 클라이언트 영역 크기로
   캡처할 때는 `ComputeCropOrigin()`이 클라이언트 원점 오프셋을 구해
   `CopySubresourceRegion`으로 **클라이언트 부분 사각형만** 복사합니다. 공유 텍스처가 OBS가
   기대하는 정확한 크기를 유지합니다.
7. **변경 프레임 스킵(dirty-frame optimization, ④):** 마지막으로 그린 뒤 시퀀스 번호가 그대로면
   그래픽 스레드는 그리기를 건너뜁니다. 유휴 페이지는 GPU 대역폭을 쓰지 않습니다. 리사이즈는
   슬롯을 원자적으로 교체하고, 이전 슬롯은 그래픽 스레드가 더 이상 붙잡고 있지 않을 때만
   해제합니다.
8. **zero-copy 현실 점검:** WGC의 프레임 풀 표면은 캡처 세션이 소유하며 교차 장치 공유 가능한
   핸들이 아니므로, 공개 WGC API로는 OBS까지 진짜 zero-copy 전달이 불가능합니다. 구현된
   경로는 가장 복사가 적은 방식입니다:
   DirectComposition GPU 합성 → WGC GPU 표면 → 공유 D3D11 슬롯으로 GPU `CopyResource` 1회 →
   OBS가 공유 핸들을 직접 엽니다. 최종 패스에서 프레임마다 `gs_texture_open_shared`/파괴를
   반복하던 churn을 없앴고(이제 슬롯마다 1회), 프레임 풀 깊이는 지연을 묶기 위해 2로
   유지합니다.

## 4. 상호작용과 한글/CJK IME — 트랙 A + 트랙 B

MuteAd의 입력은 **OBS 기본 Interact 창 호환(트랙 A)**과 **네이티브 Win32 팝업 창(트랙 B)** 두
트랙입니다. 둘 다 같은 WebView2 세션(같은 페이지, 같은 컨트롤러)을 쓰며, 모든 진입점은
`PostTask`로 UI 스레드에 넘겨 실행됩니다(팝업 상태는 UI 스레드 전용).

### 트랙 A — OBS 기본 Interact 창 호환

- `obs_source_info`의 `mouse_click`·`mouse_move`·`mouse_wheel`·`focus`·`key_click` 콜백이
  `WebViewRuntime::SendMouseClick`/`SendMouseMove`/`SendMouseWheel`/`SendFocus`/`SendKey`로
  전달됩니다.
- 좌표는 **소스 픽셀** 단위이고, 수정자 키 비트는 OBS `INTERACT_*` 레이아웃입니다. WebView2
  런타임이 `obs-module.h` 외의 OBS 헤더에 의존하지 않도록 이 비트 값을
  `webview-runtime.hpp`의 `interact_mod` 네임스페이스에 로컬로 복사해 둡니다.
  `ToClientPoint()`가 현재 대상 크기(팝업이 열려 있으면 팝업 클라이언트 크기, 아니면 소스
  크기)로 좌표를 매핑합니다.
- 마우스는 `ICoreWebView2CompositionController::SendMouseInput`으로 보냅니다. 좌/중/우 클릭
  (더블클릭 포함), 이동, 휠/가로 휠, 이탈(LEAVE)을 처리하고, 누르고 있는 버튼과 수정자 키는
  `COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS`로 합칩니다.
- 키보드는 DevTools Protocol의 `Input.dispatchKeyEvent`(`BuildCdpKeyParams`)로 보냅니다.
  `DescribeKey()`가 가상 키/문자로부터 CDP `key`·`code`·`text`·`location`·`keypad`를 만듭니다.
  **비ASCII 텍스트**(예: 한글 IME 커밋)는 `Input.insertText`로 전달하고 key-up에서는 무시하며,
  `pressed_keys`(반복/해제 추적)에는 절대 넣지 않습니다(M8 수정).
- `SendFocus(true)`는 `MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC)`,
  `SendFocus(false)`는 눌린 키 해제(`ReleaseInputs`)입니다.
- **상호작용 깨우기:** 마우스·키·휠·포커스·팝업 열기/닫기는 모두 `TouchInteraction()`을 불러
  `interaction_wake_until = GetTickCount64() + 8000`(`kInteractionWakeHoldMs`)을 설정하고
  `EvaluateSleep()`·`ArmWakeTimer()`를 호출합니다. 즉 상호작용 중에는 절전에 들어가지 않고
  캡처·WebView2가 살아 있으며, 홀드가 끝나면 `kInteractionTimerId` 타이머가 깨어나 상태를
  다시 평가합니다.
- **한계:** OBS 기본 Interact 창(Qt)은 한글 IME 조합을 WebView2로 안정적으로 넘겨주지
  못합니다. 그래서 트랙 B를 따로 둡니다.

### 트랙 B — 네이티브 Win32 팝업 창(한글/CJK IME)

속성의 `상호작용 창 열기 (한글 입력)` 버튼(`MuteAdSource.InteractOpen`, 키
`mutead_interact_open`) → `ToggleInteractWindow(session_id)`:

- 팝업이 없으면 `OpenInteractWindow()`, 열려 있으면 `RequestCloseInteractWindow(close_after=true)`
  로 닫습니다(토글).
- **열기 (`OpenInteractWindow`)**
  1. 이미 창이 있으면 보여 주고 포커스를 준 뒤 `TouchInteraction()`.
  2. 절전 중인 세션이면 **재부착/캡처 전에 먼저 깨웁니다**(`interaction_wake_until` 설정 →
     `EvaluateSleep()` → `ArmWakeTimer()`).
  3. 클래스 `MuteAdInteractWindow`의 **최상위(top-level) `WS_OVERLAPPEDWINDOW` 창**을 소스
     크기(최소 16px)로 만듭니다. 최소 추적 크기는 240×160(`WM_GETMINMAXINFO`), 제목은 로케일
     `MuteAd.InteractWindowTitle` = `MuteAd 상호작용 창 (한글 입력)`(없으면 `MuteAd Interact`).
  4. **같은 DirectComposition visual 트리를 옮깁니다**: `dcomp->CreateTargetForHwnd(popup, TRUE)`
     → 기존 대상 `SetRoot(nullptr)` → 새 대상 `SetRoot(root_visual)` → `Commit()`. 실패하면
     기존 대상에 루트를 되돌리고 경고 로그만 남깁니다.
  5. `ApplyControllerHost()`: `controller->put_ParentWindow(popup)` +
     `put_Bounds(팝업 클라이언트 사각형)` + `NotifyParentWindowPositionChanged()` — **새
     컨트롤러를 만들거나 페이지를 새로고침하지 않고** 같은 컨트롤러를 팝업 HWND에 다시
     부착합니다. 이어서 `put_IsVisible(TRUE)`.
  6. `ShowWindow(SW_SHOWNORMAL)` + `UpdateWindow(popup)` 뒤 WGC 캡처를 `Stop()`하고
     `Start(popup, popup_client_w, popup_client_h)`로 팝업 창 클라이언트 크기에 맞춰 다시
     시작합니다(3장 6번 크롭).
  7. `TouchInteraction()` → `SetForegroundWindow(popup)` → `SetFocus(popup)`.
- **왜 한글이 되는가:** 팝업은 `WS_EX_NOACTIVATE`가 아닌 진짜 최상위 Win32 창이라 Windows
  TSF/IME가 포커스된 팝업 안의 WebView2 창에 정상적으로 붙습니다.
- **포커스 위임(지연 `MoveFocus`):** 팝업은 `WM_SETFOCUS`에서 절대 `MoveFocus`를 동기 호출하지
  않고 `PostMessageW(hwnd, WM_MUTEAD_FOCUS_DELEGATE, ...)`로 한 메시지 루프 틱 뒤로 미룹니다
  (WebView2가 아직 자체 포커스 처리를 하는 중일 수 있음). 지연 처리에서
  `session->popup_active && session->popup_hwnd == hwnd && GetFocus() == hwnd`를 다시 확인한
  뒤 `OnPopupFocusGained()`가
  `controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC)`를 호출하고
  `TouchInteraction()`을 겁니다.
- **리사이즈:** `WM_SIZE` → `OnPopupResize(false)`, `WM_EXITSIZEMOVE` → `OnPopupResize(true)`.
  클라이언트 크기가 바뀌면 `controller->put_Bounds()` +
  `NotifyParentWindowPositionChanged()`, `capture->Resize(w, h)`.
- **포커스 잃음(`WM_KILLFOCUS`, 팝업 밖으로):** `ReleaseInputs(dispatch key-up)` +
  `SendSafeCompositionEnd(false)`.
- **안전한 조합 종료(`SendSafeCompositionEnd`):** CDP로 Escape 키 down/up을 보내 **진행 중인
  IME 조합을 취소**한 뒤, `ExecuteScript`로 현재 활성 요소를 `blur()`합니다(blur가 편집
  호스트를 커밋/정리함 — WebView2 #5475). 창을 숨기거나 포커스를 잃기 전에 수행합니다.
- **닫기(`WM_CLOSE` → `RequestCloseInteractWindow(close_after=true)`):** `ReleaseInputs` →
  깨우기 홀드 설정 → 400 ms 폴백 타이머(`kPopupCloseTimerId`, `kPopupCloseFallbackMs`) →
  `SendSafeCompositionEnd(true)`. blur 스크립트가 끝나면 `WM_MUTEAD_POPUP_CLOSE_NOW`를 보내
  `CloseInteractWindow()`를 실행합니다. 웹뷰가 없으면 바로 닫기 메시지를 보내고, 폴백
  타이머는 blur 완료가 오지 않아도 창을 닫습니다.
  `CloseInteractWindow()`는 `popup_active = false`, `ReleaseInputs`, `RestoreHostSurface()`
  (컨트롤러를 `host_window`로 되돌리고 소스 크기 bounds 복구, DComp 루트를 호스트 대상으로,
  캡처 `Stop()`→호스트 창·소스 크기로 `Start()`, `EvaluateSleep()`), `DestroyWindow(popup)`,
  `last_backspace_tick`/`last_mouse_point` 초기화, 깨우기 홀드 재설정을 합니다.
- **예상 밖 파괴(`WM_DESTROY`, 예: 시스템 종료):** `popup_hwnd = nullptr`로 정리하고 다음 UI
  틱에 `RestoreHostSurface()`를 예약해 죽은 HWND에 컨트롤러가 부모로 남지 않게 합니다.
- **Backspace 직후 클릭 가드:** `SendKey`에서 가상 키 `0x08`(Backspace)을 보면
  `last_backspace_tick`을 기록하고, 그로부터 150 ms(`kBackspaceClickGuardMs`) 안에 들어온
  마우스 버튼-다운은 80 ms(`kDeferredMouseDelayMs`, `kDeferredMouseTimerId`) 지연 큐
  (`pending_mouse`)에 넣었다가 보냅니다. IME 조합을 Backspace로 지운 직후 클릭이 TSF 상태와
  경합할 수 있기 때문입니다(WebView2 #5808/#5809). `ReleaseInputs`는 예약 타이머를 끄고 큐를
  비웁니다.
- **절전 연동:** `EvaluateSleep()`은 `popup_active || interaction_wake_until > now`를 "상호
  작용 중"으로 보고 무조건 `Awake`로 둡니다. 열려 있는 동안에는 `TrySuspend`/`Low` 상태가
  풀리고(`Resume()` + `put_IsVisible(TRUE)` + 캡처 재개, 메모리 단계는 수동으로 `NORMAL`
  복원) 페이지를 새로고침하지 않습니다.
- 팝업은 비밀번호 저장·자동 로그인을 하지 않으며, 독립 오디오 프로필은 자기 브라우저
  프로필의 로그인을 따로 씁니다.

## 5. 스마트 자동 절전 + 정밀 메모리 단계 (최적화 ③/⑥)

절전은 소스별 속성입니다: `auto`(기본), `always`(항상 완전 절전), `off`(절전 안 함).
`EvaluateSleep()`이 세션마다 목표 상태 하나를 정합니다.

| 상태 | `auto` | `always` | `off` |
|---|---|---|---|
| 보임, 또는 상호작용 창 열림 / 트랙 A 포커스 홀드 | 깨어 있음 | 깨어 있음 | 깨어 있음 |
| 숨김, 페이지가 오디오 재생 중 또는 WebSocket/EventSource 활성 | 캡처 일시정지 + `MemoryUsageTargetLevel(Low)` (런타임 < 19면 깨어 있음 폴백) | 캡처 일시정지 + `TrySuspend()` | 깨어 있음 |
| 숨김, 그 외 | 캡처 일시정지 + `TrySuspend()` | 캡처 일시정지 + `TrySuspend()` | 깨어 있음 |

- 오디오 상태는 `ICoreWebView2_8::get_IsDocumentPlayingAudio`와 그 변경 이벤트
  (`IsDocumentPlayingAudioChanged`)로 읽습니다.
- 실시간 연결 감지는 `AddScriptToExecuteOnDocumentCreated`로 등록하는 작은 읽기 전용 카운팅
  훅입니다(`crates/mutead-filter-core/src/scripts.rs`의 `REALTIME_HOOK_JS`). `WebSocket`/
  `EventSource` 생성자만 감싸 열린 인스턴스 수를 세고 `PostWebMessageAsJson`으로 보고하며,
  C++ 쪽은 `WebMessageReceived`에서 타입이 있는 JSON(`mutead:realtime`)만 받아들입니다. 훅은
  페이지 데이터, 네트워크 트래픽, 미디어를 절대 바꾸지 않습니다.
  - WebSocket은 `close`/`error`에서 해제합니다.
  - EventSource는 `close()` 호출 시 **즉시** 해제하고(스펙상 close 이벤트가 없음), `error`는
    `readyState === CLOSED`(2)일 때만 해제합니다(자동 재연결 중의 `error`와 구분).
- **메모리 목표 단계(`ICoreWebView2_19::put_MemoryUsageTargetLevel`):** 숨겨진 오디오/
  실시간 소스는 스크립트와 네트워크 연결을 살린 채 메모리 사용만 낮춥니다(`LOW`). 소스를
  다시 보이게 하거나 OBS Interact 입력, 트랙 B 팝업 열기 때 즉시 `NORMAL`로 **수동** 복원하고
  (WebView2 기본값에 기대지 않음) WGC 캡처를 다시 켭니다.
- **혼합 전환 금지:** 저메모리 상태와 `TrySuspend`/`Resume` 상태는 같은 전환에서 바꾸지
  않습니다. `Low`에서 `TrySuspend`로 갈 때는 먼저 `NORMAL`로 되돌리고 `TrySuspend`를 다음 UI
  틱으로 미룹니다. `Suspend`에서 `Low`로 갈 때는 먼저 `Resume()`을 부르고 다음 틱에 `LOW`를
  적용합니다. `TrySuspend`에서 깨기 위해 항상 `Resume()` + `put_IsVisible(TRUE)` + 캡처 재개만
  쓰며, 페이지를 새로고침하거나 재시작해 깨우는 일은 없습니다. `TrySuspend()`가 진행 중일 때
  소스가 보이게 되면 완료 콜백이 다시 평가해 즉시 재개합니다.

## 6. 네트워크 계층 광고 차단과 Rust 엔진 (최적화 ②)

- **보안 모델:** `AddHostObjectToScript`는 쓰지 않습니다. 호스트/페이지 채널은 타입이 있는
  JSON을 싣는 `WebMessageReceived` / `PostWebMessageAsJson`뿐입니다. 탐색·팝업·권한은 명시적
  으로 처리하며, 팝업 차단 토글이 켜져 있으면 `NewWindowRequested`에서 자동 팝업 경로를
  막습니다.
- **차단 지점:** `WebResourceRequested`(필터 `*`)가 요청을 막는 유일한 곳입니다. 일치하는
  하위 요청은 합성 `CreateWebResourceResponse`(HTTP 403, 빈 본문) + `put_Handled(TRUE)`로
  응답합니다. 광고와 싸우는 JavaScript 폴백은 없고 미디어 재생도 조작하지 않습니다.
- **동기 경량 경로(최적화 ③):** 핸들러는 deferral을 잡지 않습니다. UTF-8 할당 전에 UTF-16
  URI에서 비네트워크 스킴을 걸러 내고, 흔한 `GET`은 메서드 변환을 건너뛰며, 세션 URL을 복사
  없이 전달하고, 요청별 디버그 포맷은 스로틀합니다. Rust에서는 화이트리스트 매칭이 할당 없이
  ASCII 대소문자 구분 없이(`host_slice_from_url`) 동작하고, 읽기 전용 `ArcSwap` 스냅샷을
  락 없이 불러옵니다. 요청 평가 중 뮤텍스를 잡지 않습니다.
- **코스메틱/커스텀 CSS 중복 제거(최적화 ④):** `InjectPageCss`는 URL + 엔진 generation별로
  코스메틱 스크립트를 캐시하고 현재 문서에 이미 무엇을 넣었는지 기억해, `DOMContentLoaded`·
  `NavigationCompleted`·새로고침 콜백이 같은 CSS를 두 번 넣지 않게 합니다. 커스텀 CSS를
  제거하면 제거 스크립트를 넣습니다. Rust 코어도 정규화된 `(host, path)`별로 코스메틱
  스크립트를 캐시합니다(소문자 host, query/fragment 제거, 상한 128개, 스냅샷 generation
  표시). 같은 페이지를 반복 조회할 때 필터가 바뀌기 전까지 선택자 생성을 다시 하지 않고, 한
  host 안의 다른 path 결과가 섞이지 않습니다.
- **iframe 출처 한계:** `WebResourceRequested`는 교차 출처 iframe 하위 요청을 포함한 하위
  리소스를 `session->current_url`(최상위 문서)을 출처 URL로 삼아 평가합니다. 요청
  `Referer` 헤더는 iframe 출처 추론에 의도적으로 쓰지 않습니다 — 페이지가 참조 정책으로
  생략/변조할 수 있고, 자주 없으며, `ICoreWebView2HttpRequestHeaders`로 읽으면 UI 스레드의
  동기 요청마다 COM/UTF-8 작업이 늘기 때문입니다. 대상 URL이 화이트리스트에 있는 문서/iframe
  탐색은 Rust의 `document` 검사가 계속 허용합니다. 이는 빠른 경로를 가볍고 결정적으로
  유지하려고 고른 알려진 퍼스트파티 귀속 한계입니다.
- **이벤트 핸들러 수명:** 모든 `add_*` 등록 토큰(9종)을 세션에 저장하고
  `CloseController()`/`TeardownSession()`에서 WebView2 인터페이스를 해제하기 전에 역순으로
  제거합니다(COM 포인터 유효성 검사 포함).
- **`ProcessFailed` 복구:** 상한이 있는 자동 복구를 합니다(60초 창에 3회). 브라우저 프로세스
  종료는 **환경 단위**로 그 환경의 컨트롤러만 다시 만듭니다(독립 오디오 브라우저가 죽어도
  공유 환경은 초기화되지 않음). 렌더러/유틸리티/GPU 프로세스 실패는 해당 WebView를
  새로고침합니다. 상한을 넘으면 로그를 남기고 루프하지 않고 쉬게 둡니다.
- **Rust 워크스페이스:**
  - `crates/mutead-filter-core`: 순수 안전 Rust(개념적으로 `#![forbid(unsafe_code)]`,
    `unsafe` 0건). 설정 파싱/검증, 화이트리스트, 목록 카탈로그, 내장 스크립트(`REALTIME_HOOK_JS`,
    코스메틱 CSS, 오프라인 폴백 규칙), `adblock` 기반 엔진을 소유합니다.
  - `crates/mutead-filter-ffi`: `unsafe`가 있는 유일한 크레이트. `mutead_` 접두사와 불투명
    `*mut MuteAdEngine` 토큰, `#[repr(C)] MuteAdStatus`를 가진 얇은 `extern "C"` ABI를
    노출합니다. 모든 진입점이 본문을
    `std::panic::catch_unwind(AssertUnwindSafe(..))`로 감싸 패닉을 오류 상태로 바꿉니다
    (워크스페이스는 `panic = "unwind"` 유지). Rust가 소유한 문자열/상태는
    `mutead_string_free()` / `mutead_status_free()`로만 해제합니다.
  - C 헤더는 cbindgen으로 생성합니다(`usize_is_size_t = true`, enum 변형 이름에 enum 이름
    접두사). CI는 커밋된 헤더가 cbindgen 출력과 다르면 실패합니다.
- **전역 엔진 공유:** Rust 쪽은 프로세스 전역 엔진 하나를 가지며 설정 스냅샷은 불변 `Arc`를
  `ArcSwap`으로 원자 교체합니다. 모든 OBS 소스가 공유하고, 소스별 광고 차단 ON/OFF는 C++
  쪽의 값싼 확인입니다.
- **`FilterService`:** 프로세스 전역 싱글턴이 공유 엔진을 소유하고, 설정을
  `obs_module_config_path("filter-settings.json")`(OBS 모듈 설정 폴더 — 일반 설치 기준
  `%APPDATA%\obs-studio\plugin_config\mutead\filter-settings.json`)에 저장하며, 내려받은 목록
  각각을 `%LocalAppData%\MuteAd\filter-cache\<FNV1a-hex>.txt`에 캐시합니다. 백그라운드
  스레드가 WinHTTP로 갱신합니다(연결 8초 / 수신 12초 타임아웃, 16 MiB 상한, HTTP 200만
  허용, 6시간 간격, 시작 약 2초 뒤 1회 갱신, 수동 `필터 지금 업데이트`). 실패한 목록은
  15→30→60→120초 백오프로 재시도합니다. 캐시가 하나도 없으면 자체 작성한 오프라인 폴백
  규칙을 씁니다.
- **엔진 바이너리 캐시(최적화 ②):** 재빌드 뒤 `SharedEngine::export_snapshot`이 컴파일된
  adblock-rust 엔진(`Engine::serialize`)을 직렬화하고 `FilterService`가
  `filter-cache\engine-<cache_key>.bin`에 씁니다(오래된 `engine-*.bin`은 제거). 시작 시 캐시
  키를 계산합니다 — **표준 FNV-1a 64비트**(offset basis `14695981039346656037`
  = `0xCBF29CE484222325`, prime `1099511628211` = `0x100000001B3`, 길이 프리픽스 포함)로 캐시
  포맷, 코어 버전, 내장 목록 URL, 폴백 규칙, 커스텀 URL/규칙/화이트리스트를 포함한 전체 설정
  JSON, 저장된 모든 목록 텍스트의 key+길이+해시를 섞습니다. SHA-256은 `Cargo.lock`에 `sha2`
  크레이트가 없고 로컬 캐시 키 하나 때문에 의존성을 추가할 이유가 없어 채택하지 않았습니다.
  먼저 `mutead_engine_restore_snapshot`을 시도하고, 파일이 없거나 오래됐거나 잘렸거나 손상됐을
  때만 `Engine::new_with_filter_set`의 `.txt` 파싱으로 폴백합니다(adblock-rust의 헤더/체크섬
  검증이 손상을 거부). `.txt` 목록 캐시는 폴백의 소스 오브 트루스로 남습니다. 파싱·복원
  시간은 로그로 남습니다(`mutead: 필터 엔진 바이너리 캐시 복원 완료 (...)`).
  `ApplySettings()`도 `Configure()`가 엔진을 재빌드한 직후 바이너리 캐시를 저장하도록
  예약해(`cache_save_pending_` → 필터 워커 스레드가 `RefreshNow()`에서 최신 키로
  `SaveEngineCache()` 수행) 필터 옵션·커스텀 규칙·화이트리스트 변경 뒤 다음 OBS 시작에서
  `.txt`를 다시 파싱하지 않게 합니다.

### 내장 필터 목록

| 키 | 이름 | 기본값 |
|---|---|---|
| `filterslists-ko-unified` | filterslists-KO Unified | ON (기본값, Standard/Classic과 상호 배타) |
| `filterslists-ko-standard` | filterslists-KO Standard | OFF |
| `filterslists-ko-classic` | filterslists-KO Classic | OFF |
| `easylist` | EasyList | ON |
| `easyprivacy` | EasyPrivacy | ON |
| `ublock-badware` | uBlock Filters / Badware | OFF |

기본 목록 종류는 `filterslists-ko-unified`(Unified)입니다. 공식 문서 기준 Unified는
Standard의 규칙에 YouTube 등 주요 국제 인터넷 사이트 대응을 더한 목록입니다. Rust
`ListVariant::default()`, C++ `GlobalFilterSettings::variant`, `filter-settings.json`의
`variant` 기본값이 모두 `unified`이며, 설정 파일에 이미 저장된 선택(`standard` 등)은 그대로
유지됩니다. 목록 텍스트는 저장소에 커밋하거나 번들하지 않습니다. URL은
`crates/mutead-filter-core/src/lists.rs`에 있고 `THIRD_PARTY_NOTICES.md`에 문서화합니다.

## 7. 오디오 믹서 연동과 자동 중복 방지

- **환경당 출력 소스 1개(고정 leader/sticky owner):** UI 스레드가 `CoreWebView2Environment`
  마다 오디오 소유자(`EnvSlot::audio_owner`)를 유지합니다. `IsDocumentPlayingAudioChanged`,
  탐색, 컨트롤러 생성/파괴, 세션 해체 때 소유자를 다시 계산합니다. **기존 소유자가 아직
  오디오를 재생 중이면 고정**하므로 다른 소스의 짧은 알림음이 출력을 가로채지 못합니다.
  소유자가 재생을 멈추거나 닫히거나 사라질 때만 다른 재생 소스(재생 시작이 가장 최근인
  것 우선)가 이어받고, 없으면 그 환경의 활성 세션 id가 가장 낮은 소스가 폴백이 되어 어떤
  페이지든 소리가 나기 시작하면 바로 준비돼 있습니다. `shared->audio_output_enabled = true`는
  소유자만 받고, 같은 환경의 다른 소스는 WASAPI 캡처를 아예 건너뜁니다(소유권이 옮겨가면
  기존 캡처를 멈춤). 그래서 공유 환경은 사용자 조작이나 경고 팝업 없이 중복/에코 오디오를
  만들지 않습니다.
- **독립 오디오:** 속성 맨 아래 체크박스 하나(`독립 오디오 사용 (별도 볼륨 조절)` / `Use
  isolated audio (separate volume)`)를 켠 소스는 자기 환경과 브라우저 프로세스를 가지므로
  각자 Audio Service PID, OBS 믹서 항목, 볼륨 슬라이더를 가집니다. 기본(OFF) 소스들은 환경
  1개, 메모리 1벌, 로그인 1개를 공유합니다.
- **캡처:** `AudioCapture`는 자체 MTA 스레드에서 돕니다. `get_BrowserProcessId`가 보고해
  세션의 `SessionShared::browser_pid`에 저장된 브라우저 프로세스 ID에 대해
  `ActivateAudioInterfaceAsync`(`VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`,
  `PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE`)로 WASAPI 프로세스 루프백 캡처 스트림을
  엽니다. 48 kHz / 스테레오 / 16비트 PCM을 planar float로 변환해 단조 증가 타임스탬프로
  `obs_source_output_audio()`에 보냅니다. 패킷마다 타임스탬프를 `os_gettime_ns() - duration`과
  비교해 **100 ms을 넘게 벗어나면 재동기화**하므로 일시정지·언더런 뒤에도 A/V 드리프트가
  누적되지 않습니다. `ProcessFailed` 복구 뒤 브라우저 PID가 바뀌면 새 PID로 캡처를 다시
  시작합니다(소스별 재시도 최소 5초 간격). 로그:
  `MuteAd: 오디오 출력 소스 활성화 (PID=<pid>)`.

## 8. 종료 순서

종료는 안전한 역순을 따릅니다.

```
WgcCapture::DetachAndReleaseDevice()   (장치가 살아 있을 때 WGC 프레임 풀/세션부터 해제)
        │
        ▼
controller / composition controller / DirectComposition visual & target
        │
        ▼
세션별 환경 참조, 그다음 런타임 정지 시 프로세스 전역 환경
        │
        ▼
WgcCapture::Stop()                     (최종 워커 join, 슬롯 해제)
```

소스 하나를 없앨 때는 오디오 캡처를 먼저 멈춰 오디오 콜백이 소스를 건드리지 못하게 하고,
UI 스레드에서 WebView 세션을 동기적으로 파괴(8초 타임아웃 가드)한 뒤 캡처 객체를
해제합니다.

## 9. 빌드 시스템과 패키징

- CMake 3.28+ (Windows x64, C++20, MSVC `/utf-8 /permissive-`)가 설치된 OBS SDK prefix에서
  `OBS::libobs`를 찾고(`find_package(libobs REQUIRED)`), WebView2 NuGet 패키지
  (`Microsoft.Web.WebView2` 1.0.4443.33)를 `EXPECTED_HASH`(SHA-256) 검증과 함께 `<build>/_deps`로
  내려받으며, 커스텀 명령으로 Rust 정적 라이브러리를 빌드합니다:
  `cargo build --release --locked -p mutead-filter-ffi --target x86_64-pc-windows-msvc`.
- **릴리스 최적화(최적화 ⑦):** Rust `[profile.release]`는 `opt-level = 3`, `lto = "thin"`,
  `codegen-units = 1`, `panic = "unwind"`(FFI `catch_unwind`에 필요), `strip = "debuginfo"`.
  MSVC Release에 `/Oi /Ot /Gw /Gy`, CMake `INTERPROCEDURAL_OPTIMIZATION_RELEASE`(`/GL` +
  `/LTCG`), `/OPT:REF /OPT:ICF`를 더합니다. `/utf-8 /permissive- /EHsc /W3 /MP`는 정확성을
  위해 유지하고 fast-math나 동작을 바꾸는 플래그는 쓰지 않습니다.
- 모듈 출력은 `mutead.dll`(`PREFIX ""`). 설치 규칙은 `bin/64bit`, 로케일은 `data/locale`에
  놓습니다.
- **GitHub Actions(`.github/workflows/build-windows.yml`)**: Rust 테스트(`cargo test --workspace
  --locked`, 25/25)와 cbindgen 헤더 일치 검사를 돌리고, **OBS Studio 33.0.3** 소스에서
  `libobs` + `obs-frontend-api`를 빌드해(deps 캐시; **33.0.3이 최소 API 대상이라 OBS 33.0.x와
  33.1.x 모두에서 로드됨**) MuteAd를 빌드한 뒤, OBS 33 포터블 플러그인 레이아웃으로
  스테이징한 `package/` 폴더를 `MuteAd-windows-x64` 아티팩트로 올립니다(아티팩트를 내려받으면
  `MuteAd-windows-x64.zip` 하나가 되고, zip 루트에 바로 `obs-studio/plugins/mutead/...`가
  들어 있음). `main` 푸시와 `v*` 태그 푸시, 수동 실행(`workflow_dispatch`)에서 돕니다.
  `v*` 태그 푸시 시 Release 잡이, `chore(deps)` PR 머지 시 Auto-release 잡이
  **자동으로 GitHub Release(초안/정식)를 생성**하고 `.exe` · `.zip` · `.bat` 산출물을
  첨부합니다. 또한 `Resolve build version` 단계에서 해석한 버전 1개를
  `MUTEAD_PLUGIN_VERSION`(DLL)과 `MUTEAD_INSTALLER_VERSION`(설치 파일)에 동시 전달하고,
  ISCC 직전에 `CMakeCache.txt`를 대조 검증해 버전 불일치를 원천 차단합니다.
- OBS 33의 포터블 플러그인 레이아웃:

```
MuteAd-windows-x64.zip
└── obs-studio/
    └── plugins/
        └── mutead/
            ├── mutead.dll              ← OBS 33 포터블 플러그인 로더가 읽는 위치
            ├── bin/64bit/mutead.dll    ← 고전 레이아웃, 같은 바이너리
            ├── data/locale/en-US.ini
            ├── data/locale/ko-KR.ini
            ├── LICENSE
            ├── THIRD_PARTY_NOTICES.md
            └── README.md
```

### 설치 경로 (OBS 33.x / OBS 34.0 대비)

| OBS | 넣는 위치 |
|---|---|
| **일반 설치형 (권장, OBS 34+ 공식 경로)** | `C:\ProgramData\obs-studio\plugins\mutead\` (바로 안에 `mutead.dll`, `data\locale\*.ini`) |
| **포터블(무설치)** | `obs-studio\plugins\mutead\` (`obs64.exe`가 있는 폴더 기준) |
| **ProgramData를 건드리기 싫을 때** | 임의 위치에 풀고 `OBS_PLUGINS_PATH`를 `mutead` 폴더가 든 `plugins` 폴더로 지정 |

OBS 공식 정책([Legacy Plugin Developer Info](https://obsproject.com/kb/legacy-plugin-developer-info),
2026-09-21 안내)에 따라 **OBS 34.0부터 구형 경로**(`obs-plugins\64bit\`,
`data\obs-plugins\<이름>\`)는 더 이상 읽지 않습니다. MuteAd는 위 신형 레이아웃
(`plugins\mutead\mutead.dll`)을 기본으로 배포합니다.

## 10. 스레딩 요약

| 스레드 | 소유 | 절대 건드리지 않음 |
|---|---|---|
| OBS 그래픽 스레드 | OBS 텍스처, `gs_draw_sprite` (`obs_source_output_audio`는 오디오 스레드가 호출) | WebView2, DComp, WASAPI |
| WebView2 UI 스레드 (STA) | 환경 맵, 컨트롤러, DComp, host/팝업 HWND, `WebResourceRequested`, 절전 상태, 트랙 A/B 입력 상태 | OBS 그래프 API |
| WGC 워커(`FrameArrived`, free-threaded) | D3D11 캡처 device, 프레임 풀, 공유 슬롯으로의 `CopyResource` | WebView2, OBS |
| WASAPI 오디오 스레드 (MTA) | `IAudioClient`, 선택된 소유자 소스의 루프백 캡처, `obs_source_output_audio` | WebView2 UI 객체 |
| 필터 워커(WinHTTP) | 설정 파일, 캐시 파일, 공유 Rust 엔진 재빌드, 바이너리 캐시 저장 | WebView2, OBS |

스레드 간 인계는 `PostTask`(UI 스레드), 원자값 + 시퀀스 번호(캡처 슬롯), `ArcSwap`(필터
스냅샷)을 씁니다.

---

관련 문서: [README.md](README.md) · [README.en.md](README.en.md) · [TEST_PLAN.md](TEST_PLAN.md) ·
[CHANGELOG.md](CHANGELOG.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) · [LICENSE](LICENSE)

## 11. v1.1.x ~ v1.2.0 추가 구성 요소

- **이중 라이선스 (`BlueOak-1.0.0 OR GPL-2.0-or-later`)**: `libobs`(`GPL-2.0+`)와 결합된 `.dll` 배포 요건을 정확히 준수하기 위해 `OR` 이중 라이선스를 채택했습니다. 상세 내용은 [LICENSING.md](LICENSING.md) 및 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)를 참고하세요.
- **필터 스토어 카탈로그 (무서버 런타임 조회)**: 별도 백엔드나 GitHub Actions 없이 공개 `uBlock Origin assets.json`(예비: `uAssetsCDN`)과 `AdGuard filters.json`을 런타임에 직접 내려받아 `%AppData%\obs-studio\plugin_config\mutead\catalog-cache.json`에 캐시합니다.
- **경량 `@match` 유저스크립트 로더 (`crackle`)**: `crates/mutead-filter-core/src/userscript.rs`에서 `@match` 규칙을 파싱해 `FilteringDev/crackle`(`MPL-2.0`)을 `AddScriptToExecuteOnDocumentCreated` 경로로 주입합니다. `chzzk.naver.com` 접속 시에만 동작하며 다른 사이트에는 영향을 주지 않습니다.
- **조용한 새 버전 알림 배너 (`v1.2.0`)**: 설정 창을 열 때 기존 `WinHttpOpen` 경로로 GitHub Releases 최신 태그를 1회 조회하고, 새 버전이 있을 때만 상단 인디고 배너(`×` 닫기)를 표시합니다. 자동 다운로드·자동 파일 교체는 수행하지 않습니다.
- **전용 설정 창 & 브라우저 데이터 초기화 (`v1.2.0` 반영 완료)**: 전역 필터·예외·통계는 `도구 → MuteAd 설정...`(커스텀 다크 Qt 6 UI)에 모여 있으며, 필터·설정은 `%AppData%\obs-studio\plugin_config\mutead\`에, 캐시·브라우저 프로필은 `%LocalAppData%\MuteAd\`에 분리 저장됩니다. 로그인·쿠키 초기화는 활성 WebView2 소스가 있을 때 `ICoreWebView2Profile2::ClearBrowsingDataAll`을 호출하고, 소스가 0개일 때는 잠기지 않은 `%LocalAppData%\MuteAd\WebView2` 폴더만 정리하는 구조입니다.
## 12. v1.2.1 ~ v1.2.3 추가 구성 요소

- **열어 둔 `속성` 창 실시간 URL 갱신 (`v1.2.1`)**: `상호작용` 창 등에서 현재 페이지 주소가 바뀔 때 `obs_source_update_properties`를 호출해, 이미 열려 있는 OBS `속성` 창의 `현재 페이지` 표시가 닫지 않고도 즉시 갱신됩니다.
- **조용한 하루 1회 업데이트 확인 · 4곳 알림 · 환영 로그 · `번역 폴더 열기` (`v1.2.2`)**: OBS 시작 약 5초 뒤 하루에 한 번(24시간 간격, 팝업 없음, 기본 ON/OFF 토글 가능) GitHub Releases 최신 태그를 확인합니다. 새 버전이 있으면 `OBS 로그`(세션당 1줄), `도구 → MuteAd 설정... (새 버전)`, 소스 `속성` 창 안내 1줄, 설정 창 상단 배너의 4곳에 표시합니다. `last_seen_version`과 현재 버전을 비교해 업데이트 직후 첫 실행 시 환영 로그 1줄을 남기며, `고급 설정` 탭의 `번역 폴더 열기` 버튼으로 로케일 `.ini` 폴더를 바로 열 수 있습니다.
- **DLL · 설치 파일 버전 단일 소스 자동 동기화 (`v1.2.3`)**: `CMakeLists.txt`가 `-DMUTEAD_PLUGIN_VERSION` 오버라이드를 받아 `MUTEAD_VERSION`에 주입하고(앞의 `v` 제거, 미지정 시 `PROJECT_VERSION`), `build-windows.yml`이 동일한 해석 버전을 CMake와 Inno Setup 양쪽에 전달한 뒤 ISCC 직전에 `CMakeCache.txt`를 대조 검문합니다. `src/filter-service.cpp`의 `ParseSemver` · `IsNewerVersion`은 정수 3자리 비교라 `v1.2.10 > v1.2.2`도 정확히 처리합니다.
