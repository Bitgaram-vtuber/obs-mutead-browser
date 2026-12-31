# 🔇 MuteAd — 광고를 조용히 재우는 OBS 브라우저 소스

> **"방송 화면에 갑자기 광고 뜨는 그 아찔한 순간… 이제 끝."**
>
> Windows에 이미 들어 있는 **Microsoft Edge WebView2**와 Rust **`adblock-rust`** 엔진을 붙여서
> **광고·트래커는 뜨기도 전에 컷, 한글 입력은 네이티브로 깔끔하게, 안 쓸 땐 알아서 절전까지** 해 주는
> OBS Studio 33.x용 무료·오픈소스 플러그인입니다.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/Platform-Windows%20x64-0078D6.svg?variant=outline&logo=windows&mode=dark" />
  <img alt="Platform: Windows x64" src="https://shieldcn.dev/badge/Platform-Windows%20x64-0078D6.svg?variant=outline&logo=windows&mode=light" />
</picture>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/OBS%20Studio-33.0.3%2B-302E31.svg?variant=outline&logo=obsstudio&mode=dark" />
  <img alt="OBS Studio: 33.0.3+" src="https://shieldcn.dev/badge/OBS%20Studio-33.0.3%2B-302E31.svg?variant=outline&logo=obsstudio&mode=light" />
</picture>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/Engine-WebView2%20%2B%20adblock--rust-F74C00.svg?variant=outline&logo=rust&mode=dark" />
  <img alt="Engine: WebView2 + adblock-rust" src="https://shieldcn.dev/badge/Engine-WebView2%20%2B%20adblock--rust-F74C00.svg?variant=outline&logo=rust&mode=light" />
</picture>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/License-BlueOak--1.0.0-2EA043.svg?variant=outline&mode=dark" />
  <img alt="License: BlueOak-1.0.0" src="https://shieldcn.dev/badge/License-BlueOak--1.0.0-2EA043.svg?variant=outline&mode=light" />
</picture>

**한국어** | [English](README.en.md)

**⬇️ [최신 버전 바로 다운로드 (`MuteAd-windows-x64.zip`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)** · [간편 설치 프로그램(.exe) · 릴리스 노트 보기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)

> [!NOTE]
> ### 🌍 Hi there! Looking for English?
> Welcome! I'm a Korean developer, so this main page starts in Korean—thanks for understanding!
> That said, MuteAd was made with **streamers everywhere** in mind: a **full English UI (`en-US`)**, **EasyList & EasyPrivacy**, and custom filter URLs are built right in.
>
> **→ [Read the full English guide (README.en.md)](README.en.md)**

[왜 만들었나요?](#-왜-만들었나요) · [다른 방법과 비교](#-다른-방법과-뭐가-좋나요) · [기능 하나하나 소개](#-기능-하나하나-소개) · [솔직한 개발기](#-솔직한-개발자-이야기--어쩔-수-없었어요) · [설치법](#-설치-방법-처음-까는-분도-그대로-따라-하세요) · [FAQ](#-자주-묻는-질문-FAQ) · [출처·라이선스·감사](#-출처--라이선스--진심으로-감사한-분들)

---

## 💡 왜 만들었나요?

OBS 기본 브라우저 소스는 정말 고마운 기능입니다. 그런데 방송하다 보면 딱 한 번쯤 속으로 외치게 되는 순간이 있어요.

> **"아, 웹페이지 띄워 놨는데 또 광고야…! 크롬 확장 프로그램도 못 까는데 어떡하지…?"**

사실 이 고민은 저만의 고민이 아니었습니다.
[OBS 공식 포럼 스레드](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/)를 보면 **2016년부터** *"브라우저 소스에도 광고 차단 넣어 주세요"*라는 요청이 꾸준히 올라왔습니다. 그런데 OBS 내장 CEF 구조나 유지보수 사정상 쉽게 풀리지 않았고, 2026년 말까지도 **일반 웹페이지 광고를 범용으로 막아 주는 OBS 브라우저 소스 플러그인**은 공개 생태계에 사실상 없었습니다.

*"기다리다 지치면 어쩌겠어요. 없으면 직접 만들어 봐야지…!"*

그래서 **내 방송에서도 가볍게 쓰고, 같은 고민 하던 분들도 그냥 설치해서 바로 쓰실 수 있게** 처음부터 새로 만든 게 바로 **MuteAd**입니다.
이름 뜻은 아주 직관적이에요. **광고를 조용히 음소거(Mute)해 버린다!**

---

## 📊 다른 방법과 뭐가 좋나요?

| 방법 | 장점 | 아쉬운 점 | **MuteAd는?** |
| --- | --- | --- | --- |
| **OBS 기본 브라우저 소스** | 설치 없이 기본 포함 | 확장 프로그램 차단 → 광고 그대로 노출 | ✅ 네트워크 단계에서 광고·트래커 즉시 차단 |
| **크롬/엣지 창 캡처** | 평소 쓰던 확장 프로그램 사용 가능 | 창이 항상 열려 있어야 하고, 투명 배경·창 관리 번거로움 | ✅ OBS 안에서 투명 배경·절전·URL 관리 한 번에 |
| **유튜브 임베드 전용 도구** | 유튜브 영상만 쓸 땐 간편 | 일반 웹페이지·다른 사이트는 커버 불가 | ✅ 일반 웹사이트까지 폭넓게 지원 |
| **광고 중 화면 가리는 커튼형** | 광고가 보일 때 가려 줌 | 광고가 **이미 뜨고 재생되는 것** 자체는 못 막음 | ✅ 광고가 내려와 뜨기 **전에** 차단 |

---

## 🧩 기능 하나하나 소개 (왕초보도 OK!)

OBS에서 **`MuteAd 브라우저 (광고 차단)`** 소스를 추가하고 **속성**을 열면 보이는 기능들을 하나씩 쉽게 풀어 드릴게요.

### 1. 🖥️ 기본 화면 설정 — *깔끔하게, 원하는 크기와 투명도로*
- **`URL`** — 띄울 웹사이트 주소입니다. (예: `https://...`)
- **`너비 (px)` / `높이 (px)`** — 브라우저 소스의 해상도입니다. 너무 크게 잡으면 메모리를 더 쓰니 화면 크기에 맞추는 게 좋아요.
- **`FPS 제한`** — 초당 몇 프레임으로 가져올지 정합니다. 정적인 웹페이지는 낮춰 두면 저사양 PC·노트북이 훨씬 편해집니다!
- **`투명 배경`** — 배경을 투명하게 뚫어서 채팅창·위젯처럼 방송 화면 위에 얹을 수 있어요.
- **`커스텀 CSS`** — 글자 색·크기·여백을 내 취향대로 다듬고 싶을 때 넣는 스타일 코드입니다.
- **`새로고침`** — 페이지가 멈추거나 바뀐 내용을 다시 불러올 때 콕 누르세요.

### 2. 🛡️ 광고·트래커 차단 & 필터 — *엔진 1개로 모든 소스 공유*
> **핵심:** 소스를 여러 개 띄워도 필터 엔진 **1개만 공유**해서 메모리를 아껴 줍니다! *(설정 저장: `%APPDATA%\obs-studio\plugin_config\mutead\filter-settings.json`)*

- **`광고 및 추적기 차단`** — 전체 차단 ON/OFF 메인 스위치입니다.
- **`filterslists-KO 목록 종류`** *(택 1)*: **Unified(권장, 기본 ON)** 한국어 필터 + YouTube 등 주요 국제 사이트 대응 · **Standard** 한국어 최적 균형 · **Classic** 클래식
- **`EasyList` (기본 ON)** — 전 세계 대표 광고 차단 목록
- **`EasyPrivacy` (기본 ON)** — 방문 기록 추적기(트래커) 차단 목록
- **`uBlock Filters / Badware` (선택)** — 악성·수상한 사이트 차단 추가
- **`팝업 차단`** — 방송 중 새 창이 툭 튀어나오는 사고 방지
- **`최소 코스메틱 CSS로 광고 요소 숨기기` (기본 ON)** — 광고가 빠진 빈 칸까지 깔끔하게 접어 줍니다
- **`사용자 필터 목록 URL 추가` · `커스텀 필터 규칙` · `사이트별 화이트리스트`** — 내 규칙을 직접 더하거나 특정 사이트만 잠깐 풀 수 있어요
- **`필터 지금 업데이트` / `필터 목록 상태`** — **시작 직후 1회 + 6시간마다 자동 갱신**, 급할 땐 바로 갱신
- **`차단된 요청 수`** — MuteAd가 조용히 막아 준 광고·트래커 수 *(은근 보는 재미!)*

### 3. ⌨️ 상호작용 & 한글 입력 — *`한/영` 전환까지 깔끔하게*
- **`상호작용 창 열기 (한글 입력)`** — 클릭하면 **Windows 네이티브 팝업 창**이 열립니다!
  - 기본 OBS 상호작용(Interact) 창(Qt)은 한글 조합이 잘 깨지지만, 이 창에선 로그인·검색·채팅에서 **한글 `한/영` 전환과 조합이 그대로** 동작해요.
  - 기본 환경에서 한 번 로그인해 두면 다른 기본 MuteAd 소스에서도 로그인이 그대로 유지됩니다!

### 4. 😴 숨김 시 절전 모드 — *안 볼 땐 알아서 쉬는 효자 기능*
- **`자동 (권장)`** — 눈 아이콘으로 숨겨도 **오디오·WebSocket·EventSource**가 살아 있으면 화면 캡처만 쉬고 연결은 유지합니다(`MemoryUsageTargetLevel(Low)`). 일반 페이지는 `TrySuspend()`로 재웠다가, 다시 보이면 **새로고침 없이** `Resume()`으로 깨웁니다.
- **`항상 완전 절전`** — 숨기면 무조건 재워서 CPU·메모리를 최대로 아낍니다.
- **`절전 안 함`** — 숨겨져 있어도 평소처럼 계속 돌려야 할 페이지용입니다.

### 5. 🔊 오디오 자동 관리 & 독립 오디오 — *에코는 컷, 필요하면 따로 조절*
- **기본 모드 (체크 해제)** — 여러 소스를 띄워도 실제 소리가 나는 소스를 자동 감지해 **대표 소스 1개만** OBS 오디오 믹서로 출력합니다. *(중복 에코 방지!)*
- **`독립 오디오 사용 (별도 볼륨 조절)`** — 볼륨 바를 따로 두고 싶은 소스만 맨 아래 이 체크박스 하나만 켜면 됩니다.

---

## 💬 솔직한 개발자 이야기 & "어쩔 수 없었어요"

멋진 말만 늘어놓기보다, 만들면서 부딪힌 벽이랑 타협한 지점을 **있는 그대로** 적어 두고 싶었습니다.

1. **WebView2는 클로즈드 소스라 속을 못 뜯어고칩니다.**
   - 같은 `UserDataFolder`를 공유하면 프로필을 나눠도 Chromium/WebView2 구조상 **`Audio Service`가 무조건 1개**만 뜹니다.
   - *"그럼 모든 소스를 기본으로 분리하면 되잖아?"* → 그러면 메모리도 배로 먹고, 사이트마다 매번 다시 로그인해야 해서 오히려 너무 불편해지더라고요.
   - 그래서 **기본은 공유 + 대표 1개 자동 출력**, 꼭 필요한 소스만 **`독립 오디오 사용` 체크박스 1개**로 푸는 쪽이 제일 합리적이었습니다. DLL 후킹이나 가상 케이블 강제 설치 같은 위험한 꼼수는 아예 뺐습니다!

2. **OBS 기본 Interact 창(Qt)은 한글 IME를 잘 못 넘겨줍니다.**
   - 아무리 우회해도 구조적인 한계가 분명해서, **OBS 기본 Interact 호환(트랙 A) + 네이티브 Win32 한글 입력 창(트랙 B)** 투트랙으로 갔습니다. 버튼 한 번 더 누르는 수고는 있지만, 한글이 멀쩡히 쳐지는 게 훨씬 중요하니까요!

3. **비밀번호 저장 · 자동 로그인은 일부러 안 넣었습니다.**
   - `독립 오디오 사용`을 켠 소스는 별도 프로필이라 다시 로그인해야 하는 귀찮음이 있습니다.
   - 하지만 오픈소스 방송 플러그인에 계정 비밀번호를 저장하는 건 보안상 절대 넘으면 안 되는 선이라고 생각해서 과감히 제외했어요.

4. **WGC 공개 API 특성상 완전 Zero-copy는 안 됩니다.**
   - `Windows.Graphics.Capture` 프레임 풀의 표면은 공유 핸들로 바로 열 수 없어서 **CPU 복사 0회 + GPU `CopyResource` 1회** 구조로 최선을 다했습니다. (링 슬롯 텍스처는 한 번만 열어 재사용합니다.)

5. **그래도 정말 끝까지, 최선을 다했습니다.**
   - 코드 리뷰에서 잡아낸 **11가지 버그**(WASAPI 타임스탬프 드리프트, WGC 리사이즈 레이스, 팝업 닫은 뒤 잔상, 비ASCII 키 누수, 오디오 대표 소스 튐, 코스메틱 캐시 키, 이벤트 토큰 해제, EventSource 훅 누수, 설정 변경 시 캐시 즉시 저장 등)를 싹 고쳤습니다.
   - 표준 Direct3D 11 + WGC만 써서 **NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc** 가리지 않고 돌아갑니다. *(직접 로드 테스트한 환경이 Intel Iris Xe였고, Windows 빌드는 클라우드 CI인 GitHub Actions로 돌렸어요!)*
   - **OBS 33.0.3 SDK**로 빌드해서 33.0.x / 33.1.x 모두 호환됩니다.
   - **AI 도구 활용에 대해서도 솔직하게 적어 둘게요:**
     저는 문법을 다 외워서 손으로만 치는 개발자라기보다, **"무엇이 불편한지 찾고, 어떻게 풀지 설계하고, 결과물을 직접 따져 보는 쪽"**에 가깝습니다.
     그래서 구현·리팩터링·디버깅 과정에는 AI 코딩 도구의 도움을 적극 받았습니다.
     대신 **① 핵심 설계와 기능 방향(한글 입력 투트랙, 오디오 자동 관리 등), ② 보안 선(비밀번호 저장 금지·필터 미번들), ③ GitHub Actions CI 빌드 및 Rust 단위 테스트(25/25) 통과 확인, ④ 코드 리뷰로 찾아낸 버그 11건 수정 검증**까지, 완성도와 최종 책임은 직접 꼼꼼하게 챙겼습니다!

---

## 📦 설치 방법 (처음 까는 분도 그대로 따라 하세요!)

### 0️⃣ 준비물 체크
- **Windows 10 (22H2 이상) / Windows 11 (64비트)**
- **GPU:** Direct3D 11 + WGC 지원 그래픽카드 (**NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc 모두 지원** — 제조사 전용 코드 없음)
- **OBS Studio 33.x** (64비트 — `33.0.x`, `33.1.x` 모두 OK)
- **[Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** *(Windows 11과 최신 Windows 10에는 이미 기본 설치돼 있어요. 따로 안 까셔도 되는 분이 대부분입니다!)*

---

### ⚠️ 잠깐! 옛날 OBS 플러그인 폴더 지원이 종료됩니다 (`OBS 34.0`부터)

예전 블로그나 유튜브 설치법에서는 대부분 플러그인을 **`C:\Program Files\obs-studio\obs-plugins\64bit\`**에 넣으라고 안내합니다.
하지만 **OBS 공식 정책([Legacy Plugin Developer Info](https://obsproject.com/kb/legacy-plugin-developer-info), 2026-09-21 안내)**에 따라 **`OBS 34.0`부터는 아래 구형 경로가 더 이상 지원되지 않습니다.**

| 구분 | 경로 | 상태 |
| --- | --- | --- |
| **구형 (지원 종료 예정)** | `C:\Program Files\obs-studio\obs-plugins\64bit\`<br>`C:\Program Files\obs-studio\data\obs-plugins\<이름>\` | ❌ **`OBS 34.0`부터 OBS가 읽지 않음** (여기에 넣으면 플러그인이 목록에 안 떠요!) |
| **신형 (공식 권장 ✅)** | **`C:\ProgramData\obs-studio\plugins\mutead\`** | ✅ **OBS 33.x · 앞으로의 OBS 34+ 대비 공식 경로** |

*(쉽게 말해, OBS가 이제 **"프로그램 설치 폴더(`Program Files`)를 건드리지 말고, 플러그인은 `ProgramData`라는 공용 폴더에 모아 두자!"**로 바뀐 거예요. 그래서 아래 **①번 방법**대로 넣으시면 가장 안전합니다!)*

---

### 1️⃣ 설치 방법 고르기 — 아래 둘 중 **하나만** 하면 돼요!

#### ✅ 방법 A · 간편 설치 프로그램 (권장 — 더블클릭만 하면 끝!)

1. **[Releases 페이지](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)** 에서 최신 릴리스 **Assets**에 있는 **`MuteAd-windows-x64-setup.exe`** 를 내려받습니다. *(설치 프로그램은 다음 릴리스부터 Releases에 함께 올라가요. 아직 안 보이면 아래 방법 B로 설치해 주세요!)*
2. 내려받은 `.exe`를 **더블클릭**하고 안내를 따라가면, OBS 공식 플러그인 경로인 **`C:\ProgramData\obs-studio\plugins\mutead\`** 에 알아서 설치됩니다. *(OBS 33.x · 34.0+ 호환)*
3. **잠깐!** 아직 코드 서명 전인 설치 프로그램이라, Windows **SmartScreen**이 *"Windows의 PC 보호"* 파란 창을 띄울 수 있어요. MuteAd 공식 릴리스이니 **`추가 정보` → `실행`** 을 누르면 됩니다.
4. 설치가 끝나면 OBS를 다시 켜고, 아래 **3️⃣ OBS에서 불러오기**만 따라 하면 끝! 🎉
   - 설치 전에 OBS Studio가 켜져 있으면, 마법사가 **`다시 시도` / `취소`** 로 부드럽게 안내해요.
   - 나중에 지울 때는 Windows **설정 → 앱 → 설치된 앱**에서 **`MuteAd Browser (Ad-Block)`** 을 제거하면 되고, OBS 설정(`%APPDATA%\obs-studio\plugin_config\mutead\`)과 필터 캐시(`%LocalAppData%\MuteAd\`)는 그대로 남아요.

#### 📦 방법 B · 수동 설치 (`MuteAd-windows-x64.zip` — 압축 풀어 직접 넣기)

1. **[⬇️ 최신 `MuteAd-windows-x64.zip` 바로 내려받기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)** *(릴리스 노트나 이전 버전은 [Releases 페이지](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)에서 볼 수 있어요!)*
2. 압축을 풀면 **`obs-studio` → `plugins` → `mutead`** 폴더가 나옵니다.
   - 우리가 복사할 폴더는 바로 이 **`mutead` 폴더 통째로**입니다!

### 2️⃣ 내 OBS 종류에 맞게 폴더 넣기 (방법 B를 골랐을 때 — 아래 중 딱 1개만!)

#### ① 일반 설치형 OBS *(방법 B에서 가장 추천!)*
> `ProgramData`는 평소 파일 탐색기에서 **숨김 폴더**라 안 보입니다. 아래 단축키를 쓰면 1초 만에 열려요!

1. **실행 중이던 OBS를 완전히 끕니다.**
2. 키보드에서 **`Win` + `R`** 을 동시에 눌러 "실행" 창을 엽니다.
3. 아래 주소를 그대로 붙여 넣고 **Enter**를 누릅니다.
   ```text
   C:\ProgramData\obs-studio\plugins
   ```
   - *(만약 "경로를 찾을 수 없습니다"가 뜨면 `C:\ProgramData\obs-studio`를 먼저 열고, 그 안에 `plugins`라는 새 폴더를 직접 만들어 들어가면 됩니다!)*
4. 아까 압축을 푼 **`mutead` 폴더**를 방금 열린 `plugins` 폴더 안에 그대로 끌어다 놓습니다. *(관리자 권한 확인 창이 뜨면 **"계속"** 클릭!)*
5. **`mutead` 폴더를 열었을 때 딱 이렇게 보이면 성공입니다!**
   ```text
   C:\ProgramData\obs-studio\plugins\mutead\
   ├── mutead.dll              ← 이게 바로 보이면 OK!
   ├── bin\64bit\mutead.dll    ← 고전 레이아웃용 (동일 파일)
   ├── data\locale\ko-KR.ini
   ├── data\locale\en-US.ini
   ├── LICENSE
   ├── THIRD_PARTY_NOTICES.md
   └── README.md
   ```
   *(주의: `plugins\mutead\mutead\mutead.dll`처럼 `mutead` 폴더가 두 번 겹치면 OBS가 못 찾아요!)*

#### ② 포터블(무설치) OBS
`obs64.exe`가 들어 있는 `obs-studio` 폴더 안에 그대로 압축을 풀어, 아래 모양이 되게 놓습니다.
```text
obs-studio\
├── bin\64bit\obs64.exe
└── plugins\
    └── mutead\
        ├── mutead.dll              ← OBS 33 로더가 읽는 위치
        ├── bin\64bit\mutead.dll    ← 고전 레이아웃용 (동일 파일)
        ├── data\locale\ko-KR.ini
        ├── data\locale\en-US.ini
        ├── LICENSE
        ├── THIRD_PARTY_NOTICES.md
        └── README.md
```

#### ③ 시스템 폴더(`ProgramData`)를 건드리기 싫을 때 (`OBS_PLUGINS_PATH`)
1. 편한 위치(예: `C:\MuteAd\plugins\mutead\mutead.dll`)에 압축을 풉니다.
2. **PowerShell**을 열고 아래 한 줄을 복사해 붙여 넣고 **Enter**를 누릅니다.
   ```powershell
   setx OBS_PLUGINS_PATH C:\MuteAd\plugins
   ```
3. OBS를 새로 켭니다. *(폴더를 지우거나 옮기면 환경 변수도 같이 바꿔 주면 돼요!)*

### 3️⃣ OBS에서 불러오기
1. **OBS Studio**를 다시 켭니다.
2. 아래 **소스 목록**에서 **`+` 버튼**을 누릅니다.
3. **`MuteAd 브라우저 (광고 차단)`**을 클릭합니다! *(영문 UI: `MuteAd Browser (Ad-Block)`)*
4. 원하는 **URL**을 적고, 필요하면 크기·FPS·투명 배경·절전 모드·필터를 맞춰 주시면 끝! 🎉

---

## ❓ 자주 묻는 질문 (FAQ)

**Q. 정말 0원 무료인가요?**
네! 완전 무료이고 오픈소스(`BlueOak-1.0.0`)입니다.

**Q. 어떤 사이트는 화면이 깨져 보여요.**
광고 차단 규칙이 정상 요소까지 건드린 경우일 수 있어요. 속성에서 **`사이트별 화이트리스트`**에 그 사이트 도메인을 넣거나, **`최소 코스메틱 CSS`** / **`광고 및 추적기 차단`**을 잠깐 꺼서 확인해 보세요.

**Q. 로그인이 자꾸 안 되거나 한글이 안 쳐져요.**
OBS 기본 상호작용 창 대신 속성 안의 **`상호작용 창 열기 (한글 입력)`** 버튼을 눌러 보세요!

**Q. `독립 오디오 사용`을 켰는데 로그인이 풀렸어요.**
정상 동작입니다! 오디오를 완전히 분리하려면 WebView2 환경(`UserDataFolder`)을 따로 써야 해서, 해당 소스만 새 프로필로 시작합니다.

**Q. 설치했는데 `+` 목록에 MuteAd가 안 보여요.**
폴더 깊이를 확인해 주세요! **`...\plugins\mutead\mutead.dll`** 처럼 `mutead` 폴더 바로 안에 `mutead.dll`이 있어야 합니다. *(Windows 10/11에서 WebView2 런타임이 깔려 있는지도 확인해 주세요.)*

**Q. NVIDIA나 AMD 그래픽카드에서도 되나요?**
네! 제조사 전용 코드가 전혀 없는 표준 **Direct3D 11 + WGC** 방식이라 **NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc** 모두 지원합니다. *(직접 로드 테스트한 환경이 Intel Iris Xe였을 뿐이에요!)* 다만 내장+외장 **듀얼 GPU 노트북**에서 화면이 까맣게 나오면 Windows 그래픽 설정에서 OBS와 같은 GPU로 맞춰 주세요.

**Q. 앞으로 OBS가 업데이트돼도 계속 쓸 수 있나요?**
OBS는 신형 SDK로 빌드된 플러그인만 구형 OBS에서 거부하고, 구형 SDK 플러그인은 신형 OBS에서도 허용하는 정책을 쓰고 있습니다. `MuteAd`는 `33.0.3` SDK로 빌드돼 있어서 **33.0.x · 33.1.x 모두 지원**하며, `ProgramData\obs-studio\plugins\` 경로를 쓰면 **`OBS 34.0` 경로 변경**에도 대비됩니다.

---

## ⚡ 성능 (실측 기준)

| 지표 | 이전 | 현재 | 측정 기준 |
| --- | --- | --- | --- |
| 필터 초기화 속도 | **80.1 ms** (`.txt` 파싱) | **6.1 ms** (바이너리 캐시 복원) | **약 13× 빨라짐** *(Linux x86_64 release, 기본 목록 3종 ~150,366줄, 5회 중앙값, 스냅샷 7,085,336 B)* |
| `mutead.dll` 크기 | 3,417,600 B | 3,540,992 B | Windows x64 Release CI 기준 *(캐시 FFI · 오디오 분리 · M8 안정화 포함)* |
| Rust 단위 테스트 | 20 / 20 | **25 / 25** | `cargo test --workspace --locked` 통과 |

> ※ 필터 파싱 수치는 동일 순수 Rust 코어의 Linux release 벤치마크이고, DLL 크기는 GitHub Actions Windows x64 아티팩트 실측값입니다.

---

## 🔨 소스에서 직접 빌드하기

필요 도구: Visual Studio 2022 C++ 빌드 도구, CMake 3.28+, Rust stable (`x86_64-pc-windows-msvc`), 인터넷 연결

```powershell
# 1) Rust 단위 테스트 + FFI 헤더 일치 검사
cargo test --workspace --locked

# 2) OBS Studio 33.0.3 SDK 준비 (CI와 동일)
cmake -S <obs-src> -B <obs-build> -G "Visual Studio 17 2022" -A x64 ^
  -DOBS_CMAKE_VERSION:STRING=3.0.0 -DENABLE_CORE_MODULES=OFF -DENABLE_PLUGINS=OFF ^
  -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF -DENABLE_HEVC=OFF ^
  -DBUILD_TESTS=OFF -DENABLE_UNIT_TESTS=OFF -DENABLE_TEST_INPUT=OFF
cmake --build <obs-build> --config Release --target libobs obs-frontend-api --parallel
cmake --install <obs-build> --config Release --component Development --prefix C:\obs\prefix

# 3) 플러그인 빌드 & 스테이징
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  "-DCMAKE_PREFIX_PATH=C:\obs\prefix;<obs-src>\.deps\obs-deps-2026-10-23-x64;<obs-src>\.deps\obs-deps-qt6-2026-10-23-x64"
cmake --build build --config Release --parallel
cmake --install build --config Release --prefix staging
```

GitHub Actions(`.github/workflows/build-windows.yml`)가 push마다 테스트·빌드·`MuteAd-windows-x64` 아티팩트 업로드를 자동 수행하며(아티팩트 다운로드 시 단일 `MuteAd-windows-x64.zip`), GitHub Release는 Releases 페이지에서 수동으로 게시합니다.

---

## 📜 출처 · 라이선스 · 진심으로 감사한 분들

> **MuteAd 본체 라이선스:** **[Blue Oak Model License 1.0.0 (BlueOak-1.0.0)](LICENSE)** (`Copyright (c) 2026 Bitgaram`)
>
> MuteAd는 `obs-browser`, `obs-plugintemplate` 등 GPL 라이선스의 OBS 소스 코드를 복사·포크·파생하지 않고, 공개된 `libobs` 플러그인 API만 사용해 독립적으로 작성했습니다.

> [!NOTE]
> **라이선스 적용 기준 & 제작자의 부탁**
> - **법적 기준:** 공식 [LICENSE](LICENSE) 원문(`BlueOak-1.0.0`)이 그대로 적용됩니다. 자유롭게 사용·수정·배포하실 수 있으며(비공개 사용 포함), 특허 보호와 **표기 누락 시 30일 유예 조항**이 포함됩니다.
> - **전환 사정:** 다른 작은 도구들처럼 가볍게 `0BSD`로 시작했지만, 많은 시간과 시행착오, 고생 끝에 만든 프로젝트라 최소한의 출처 표기와 가치는 꼭 지키고 싶었습니다. 그렇다고 무거운 라이선스로 가기는 저도 싫어서 친근하고 읽기 쉬운 **`BlueOak-1.0.0`**을 선택했습니다.
>
> **법적 의무와 별개로, 제작자로서 이 세 가지만 부탁드려요:**
> 1. **출처·라이선스를 함께 남겨 주세요.** 코드를 가져다 배포하실 때는 `LICENSE` 파일이나 `https://blueoakcouncil.org/license/1.0.0` 링크를 함께 챙겨 주세요. 실수로 빠뜨리셨더라도 **30일 안에만 추가해 주시면 언제든 괜찮습니다!**
> 2. **세상을 조금 더 이롭게 하는 데 써 주세요.** 방송하시는 분, 시청자분, 개발자분들께 실제로 도움이 되는 좋은 곳에 보태어 주시면 정말 큰 보람이 될 것 같아요.
> 3. **개선 아이디어나 실측 결과는 편하게 나눠 주세요.** 포크해서 마음껏 개선하고 나만의 도구로 만드셔도 환영해요! 강제는 아니지만 버그 수정, 좋은 아이디어, 다른 GPU 환경(NVIDIA/AMD/Win10·11)의 OBS 통계 제보가 생기면 [Issues](https://github.com/Bitgaram-vtuber/obs-mutead-browser/issues)로 가볍게 알려 주세요!

### 함께 활용한 오픈소스 · SDK (출처 & 라이선스 & 감사)

| 구성 요소 (출처 링크) | 버전 | 라이선스 | 어디에 썼나요? · 감사 인사 |
| --- | --- | --- | --- |
| **[OBS Studio (`libobs`)](https://github.com/obsproject/obs-studio)** | 33.x | GPL-2.0-or-later | 동적 로드 플러그인용 공개 API 헤더·임포트 라이브러리. 전 세계 무료 방송 생태계를 지켜 주셔서 감사합니다! |
| **[Microsoft Edge WebView2 SDK](https://developer.microsoft.com/microsoft-edge/webview2/)** | 1.0.4443.33 | Microsoft Software License Terms | 시스템 WebView2를 가볍게 임베드하기 위한 SDK *(저장소 미포함, 빌드 시 fetch)*. |
| **[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** | 시스템 설치본 | Microsoft Software License Terms | Windows 기본 렌더링 엔진 *(배포본 미번들)*. DirectComposition · WGC · WASAPI와 함께 큰 힘이 됐습니다! |
| **[`brave/adblock-rust`](https://github.com/brave/adblock-rust)** (`adblock`) | 0.14.0 | MPL-2.0 | 네트워크·코스메틱 광고 차단 핵심 엔진. 빠르고 단단한 Rust 엔진을 공개해 주셔서 진심으로 감사합니다! |
| **[`arc-swap`](https://github.com/vorner/arc-swap)** | 1.7 | MIT OR Apache-2.0 | 전역 필터 엔진 스냅샷을 락 없이 원자적으로 교체하는 데 활용했습니다. 감사합니다! |
| **[`serde` / `serde_json`](https://github.com/serde-rs/json)** | 1.x | MIT OR Apache-2.0 | JSON 설정 및 FFI 구조체 직렬화. Rust 생태계의 보물, 감사합니다! |
| **[`cbindgen`](https://github.com/mozilla/cbindgen)** *(빌드 도구 전용)* | 0.29.4 | MPL-2.0 | `crates/mutead-filter-ffi/include/mutead_filter.h` 자동 생성. 덕분에 FFI 실수를 크게 줄였습니다! |
| **[Inno Setup](https://jrsoftware.org/isinfo.php)** *(빌드 도구 전용)* | 7.1.1 | Inno Setup License | 간편 설치 프로그램(`MuteAd-windows-x64-setup.exe`) 제작에만 사용했습니다. 무료로 좋은 설치 도구를 만들어 주셔서 진심으로 감사합니다! |
| 기타 전이적 Rust 크레이트 | `Cargo.lock` 고정 | 각 크레이트 라이선스 | `mutead_filter_ffi.lib` 정적 링크 (전체 목록은 `Cargo.lock` 참고). |

### 런타임에 내려받는 필터 목록 (배포본 미포함 · 출처 & 감사)

MuteAd는 아래 필터 목록을 **저장소나 배포 압축파일에 포함·재배포하지 않습니다.**
실행할 때 공식 주소에서 직접 받아 `%LocalAppData%\MuteAd\filter-cache\`에 캐시하며, **각 목록의 원본 라이선스와 약관**을 따릅니다. 매일 필터를 가꿔 주시는 모든 관리자·기여자분들께 깊이 감사드립니다! 🙏

| 목록 | 기본 | 프로젝트 출처 | 공식 URL |
| --- | --- | --- | --- |
| **filterslists-KO Unified** | ON (기본값) | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` |
| **filterslists-KO Standard** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` |
| **filterslists-KO Classic** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` |
| **EasyList** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easylist.txt` |
| **EasyPrivacy** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easyprivacy.txt` |
| **uBlock Filters / Badware** | OFF | [uBlock Origin (`uAssets`)](https://github.com/uBlockOrigin/uAssets) | `https://ublockorigin.github.io/uAssets/filters/badware.txt` |

*(Standard / Unified / Classic은 상호 배타 선택입니다. 기본값은 **Unified**로, [공식 문서](https://github.com/FilteringDev/filterslists-KO) 기준 Unified는 Standard의 규칙에 YouTube 같은 주요 국제 웹 사이트 대응을 더한 목록입니다. 오프라인 최초 실행 시에는 `crates/mutead-filter-core/src/scripts.rs`에 자체 작성한 초소형 폴백 규칙만 사용합니다.)*

### 진심으로 감사한 분들 🙏

- **OBS Project와 모든 기여자분들** — 무료·오픈소스로 전 세계 수많은 방송과 창작의 터전을 만들어 주신 덕분에 이 플러그인도 세상에 나올 수 있었습니다. 감사합니다!
- **Brave (`adblock-rust`) 팀과 기여자분들** — 빠르고 단단한 Rust 광고 차단 엔진을 오픈소스로 공개해 주신 덕분에, 무거운 확장 프로그램 없이도 깔끔하게 네트워크 단에서 광고를 막을 수 있었습니다. 감사합니다!
- **`@filteringdev/filterslists-ko` 관리자·기여자분들** — 한국어 웹 환경에 꼭 맞는 필터를 꾸준히 관리하고 갱신해 주시는 덕분에 국내 사용자분들도 쾌적하게 쓰실 수 있습니다. 감사합니다!
- **EasyList · EasyPrivacy 저자 및 기여자분들** — 오랜 시간 전 세계 웹을 더 깨끗하고 안전하게 만들어 주셔서 감사합니다!
- **uBlock Origin (`uAssets`) 관리자·기여자분들** — 악성·수상한 사이트로부터 사용자를 지키는 소중한 목록을 공개해 주셔서 감사합니다!
- **`arc-swap` · `serde` · `serde_json` · `cbindgen` 및 Rust 오픈소스 생태계** — 작은 부분 하나까지 믿고 쓸 수 있게 만들어 주신 모든 개발자분들께 감사합니다!
- **Inno Setup을 만들어 주신 Jordan Russell · Martijn Laan 님** — 덕분에 MuteAd도 더블클릭 몇 번이면 설치되는 간편 설치 프로그램을 갖게 되었습니다. 감사합니다!
- **Microsoft Edge WebView2 · DirectComposition · WGC · WASAPI 팀** — Windows에 이미 갖춰진 탄탄한 기반 기술 덕분에 Chromium을 따로 번들하지 않고도 가볍게 구현할 수 있었습니다. 감사합니다!
- **GitHub & GitHub Actions** — 매번 push할 때마다 Windows x64 빌드와 테스트를 클라우드에서 대신 돌려준 덕분에 끝까지 완성할 수 있었습니다. 감사합니다!
- **그리고 MuteAd를 찾아와 주신 모든 스트리머·사용자분들** — 직접 써 보시고 버그 제보, 개선 아이디어, 따뜻한 말 한마디, 별 하나라도 남겨 주시는 모든 분들께 진심으로 감사드립니다!

### 참고 자료 · 상표 고지

- **참고한 공개 논의:** [OBS 공식 포럼 — Adblock on Browser Source (2016~2022)](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/)
- **상표 고지:** OBS Studio, Microsoft Edge, WebView2는 각 소유자의 상표입니다. 이 프로젝트는 OBS Project 또는 Microsoft와 제휴되거나 공식 보증된 프로젝트가 아닙니다.

관련 문서: [ARCHITECTURE.md](ARCHITECTURE.md) · [TEST_PLAN.md](TEST_PLAN.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) · [LICENSE](LICENSE) · [English README](README.en.md)
