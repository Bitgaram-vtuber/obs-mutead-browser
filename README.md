# 🔇 MuteAd — 광고를 조용히 재우는 OBS 브라우저 소스

> **"방송 화면에 갑자기 광고 뜨는 그 아찔한 순간… 이제 끝."**
>
> Windows에 이미 들어 있는 **Microsoft Edge WebView2**와 Rust **`adblock-rust`** 엔진을 붙여서
> **광고·트래커는 뜨기도 전에 컷, 치지직·유튜브까지 깔끔하게, 한글 입력은 네이티브로, 안 쓸 땐 알아서 절전까지** 해 주는
> OBS Studio 33.x용 무료·오픈소스 플러그인입니다.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/Version-v1.2.0-2EA043.svg?variant=outline&mode=dark" />
  <img alt="Version: v1.2.0" src="https://shieldcn.dev/badge/Version-v1.2.0-2EA043.svg?variant=outline&mode=light" />
</picture>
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
  <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/badge/License-BlueOak--1.0.0%20OR%20GPL--2.0+-2EA043.svg?variant=outline&mode=dark" />
  <img alt="License: BlueOak-1.0.0 OR GPL-2.0-or-later" src="https://shieldcn.dev/badge/License-BlueOak--1.0.0%20OR%20GPL--2.0+-2EA043.svg?variant=outline&mode=light" />
</picture>

**한국어** | [English](README.en.md)

**⬇️ [간편 설치 프로그램 다운로드 (`MuteAd-windows-x64-setup.exe`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)** · [포터블 압축파일 (`MuteAd-windows-x64.zip`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip) · [릴리스 노트 보기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)

> [!NOTE]
> ### 🌍 Hi there! Looking for English?
> Welcome! I'm a Korean developer, so this main page starts in Korean—thanks for understanding!
> That said, MuteAd was made with **streamers everywhere** in mind: a **full English UI (`en-US`)**, **EasyList & EasyPrivacy**, custom filter URLs, and a lightweight `@match` userscript loader are built right in.
>
> **→ [Read the full English guide (README.en.md)](README.en.md)**

[왜 만들었나요?](#-왜-만들었나요) · [다른 방법과 비교](#-다른-방법과-뭐가-좋나요) · [기능 소개](#-기능-하나하나-소개-왕초보도-ok) · [추천 필터 목록](#-추천-필터-목록-복붙해서-바로-추가) · [설치법](#-설치-방법-처음-까는-분도-그대로-따라-하세요) · [보안 검사](#-보안-검사--무결성-확인) · [백업·복원](#-설정-백업복원--pc-옮기기-5초면-끝) · [FAQ](#-자주-묻는-질문-faq) · [출처·라이선스·감사](#-출처--라이선스--진심으로-감사한-분들)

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

| 방법 | 장점 | 아쉬운 점 | **MuteAd v1.2.0은?** |
| --- | --- | --- | --- |
| **OBS 기본 브라우저 소스** | 설치 없이 기본 포함 | 확장 프로그램 차단 → 광고 그대로 노출 | ✅ 네트워크·스크립틀릿·`$redirect`·유저스크립트로 즉시 차단 |
| **크롬/엣지 창 캡처** | 평소 쓰던 확장 프로그램 사용 가능 | 창이 항상 열려 있어야 하고, 투명 배경·창 관리 번거로움 | ✅ OBS 안에서 투명 배경·절전·URL 관리 한 번에 |
| **유튜브 임베드 전용 도구** | 유튜브 영상만 쓸 땐 간편 | 일반 웹페이지·치지직·다른 사이트 커버 불가 | ✅ 일반 웹사이트 + 유튜브 + 치지직 프리롤/미드롤까지 지원 |
| **광고 중 화면 가리는 커튼형** | 광고가 보일 때 가려 줌 | 광고가 **이미 뜨고 재생되는 것** 자체는 못 막음 | ✅ 광고가 내려와 뜨기 **전에** 차단 |

---

## 🧩 기능 하나하나 소개 (왕초보도 OK!)

`v1.0.0`에서는 **전역 필터 설정을 상단 `도구 → MuteAd 설정...` 전용 창으로 깔끔하게 분리**해서, 소스를 여러 개 띄워도 한 곳에서 한 번에 관리할 수 있습니다!

### 1. 🛠️ 전용 설정 창 (`도구 → MuteAd 설정...`)
- **엔진 1개로 모든 소스 공유** — 소스를 여러 개 띄워도 필터 엔진 **1개만 공유**해 메모리를 아낍니다. *(설정 저장: `%APPDATA%\obs-studio\plugin_config\mutead\filter-settings.json`)*
- **`광고 및 추적기 차단`** — 전체 차단 ON/OFF 메인 스위치
- **`filterslists-KO 목록 종류`** *(택 1)*: **Unified(권장, 기본 ON)** 한국어 + YouTube 등 주요 국제 사이트 대응 · **Standard** 한국어 균형 · **Classic** 클래식
- **`EasyList` (기본 ON)** / **`EasyPrivacy` (기본 ON)** / **`uBlock Filters / Badware` (선택)**
- **`치지직 광고 제거 스크립트 사용 (crackle)` (기본 ON)** — 치지직의 `GFP Video Ad Schedule` · `Naver SSP Waterfall` · `/seoraksan` 프리롤·미드롤 광고 응답을 비활성화하는 공개 스크립트(`crackle.user.js`, MPL-2.0)를 경량 **`@match` 로더**로 자동 캐시·주입합니다. *(원치 않으면 토글 한 번으로 OFF 가능!)*
- **`팝업 차단`** · **`최소 코스메틱 CSS로 광고 요소 숨기기` (기본 ON)**
- **`사용자 필터 목록 URL 추가` · `커스텀 필터 규칙` · `사이트별 예외(화이트리스트)`** — URL을 통째로 붙여 넣어도 도메인만 깔끔하게 추출되며, 저장 시 OBS 재시작 없이 즉시 반영됩니다.
- **차단 통계** — **누적 차단 · 오늘 차단 · 많이 막은 사이트 TOP 10**을 가벼운 JSON으로 보여 줍니다.
- **새 버전 알림 배너 (`v1.2.0`)** — 설정 창을 열 때 백그라운드에서 조용히 GitHub 최신 버전을 확인해요. 새 버전이 나왔을 때만 상단에 다크 UI 배너가 살짝 뜨고, **`×` 버튼**으로 편하게 닫을 수 있어요. OBS 로그와 **`도구 → MuteAd 설정... (새 버전)`** 메뉴 이름에도 함께 안내해 주며, **파일을 자동으로 내려받거나 교체하지 않아 안심**하고 쓰셔도 돼요!
- **브라우저 로그인·쿠키 초기화 (`고급 설정` 탭, `v1.2.0`)** — 다른 계정으로 다시 로그인하고 싶을 때, **광고 차단 설정·통계는 그대로 두고** 내장 브라우저의 로그인과 쿠키만 깔끔하게 비울 수 있어요. 실수로 누르실까 봐 **두 번 물어보는 안심 확인 창 + 이해 체크박스**(`취소`/`그만두기` 기본 선택)를 넣었고, 소스를 하나도 안 켜 둔 상태에서도 바로 작동해요!
- **`필터 지금 업데이트` / 설정·캐시 폴더 열기** — 시작 직후 1회 + 6시간마다 자동 갱신, 급할 땐 즉시 갱신

### 2. 🖥️ 개별 소스 속성 (`MuteAd 브라우저 (광고 차단)`)
복잡한 필터 옵션을 `도구` 메뉴로 옮겨서, 소스 속성 창은 꼭 필요한 항목만 남겨 한눈에 들어옵니다!
- **`URL` · `너비 (px)` · `높이 (px)` · `FPS 제한` · `투명 배경` · `커스텀 CSS` · `새로고침`**
- **`차단된 광고 수`** — 이 소스에서 막힌 광고·추적기 현황 확인
- **`상호작용 (한글 지원)`** — Windows 네이티브 팝업 창이 열려 **한글 `한/영` 전환·조합**이 깔끔하게 동작합니다. *(기본 환경에서 로그인해 두면 다른 기본 MuteAd 소스에서도 로그인이 유지되며, 창을 최소화(`-`)해도 OBS 화면이 깨지지 않습니다.)*
  - **알아두면 편한 단축키:** `F5` / `Ctrl+R` *(새로고침)* · **`Alt+←` / `Alt+→` 또는 마우스 옆 버튼** *(뒤로 / 앞으로 가기)*
- **`현재 페이지` & `[이 주소로 저장]` / `[원래 주소로 돌아가기]`** — 주소를 길게 줄여서 보여 주며 **마우스를 올리면 툴팁으로 전체 주소**를 확인할 수 있습니다. 다른 페이지로 이동했을 때만 저장·복귀 버튼이 나타납니다.
- **`광고 차단 설정 열기...`** — 버튼 한 번으로 `도구 → MuteAd 설정...` 창 바로 열기

### 3. 😴 숨김 시 절전 모드 — *안 볼 땐 알아서 쉬는 효자 기능*
- **`자동 (권장)`** — 눈 아이콘으로 숨겨도 **오디오·WebSocket·EventSource**가 살아 있으면 화면 캡처만 쉬고 연결은 유지합니다(`MemoryUsageTargetLevel(Low)`). 일반 페이지는 `TrySuspend()`로 재웠다가, 다시 보이면 **새로고침 없이** `Resume()`으로 깨웁니다.
- **`항상 완전 절전`** — 숨기면 무조건 재워서 CPU·메모리를 최대로 아낍니다.
- **`절전 안 함`** — 숨겨져 있어도 평소처럼 계속 돌려야 할 페이지용입니다.

### 4. 🔊 오디오 자동 관리 & 독립 오디오 — *에코는 컷, 필요하면 따로 조절*
- **기본 모드 (체크 해제)** — 여러 소스를 띄워도 실제 소리가 나는 소스를 자동 감지해 **대표 소스 1개만** OBS 오디오 믹서로 출력합니다. *(중복 에코 방지!)*
- **`독립 오디오 사용 (별도 볼륨 조절)`** — 볼륨 바를 따로 두고 싶은 소스만 체크박스 하나만 켜면 됩니다.

---

## ⭐ 추천 필터 목록 (복붙해서 바로 추가!)

> **💡 편하게 골라 쓰세요!**
> MuteAd의 **기본값(`filterslists-KO Unified` + `EasyList` + `EasyPrivacy` + `crackle`)만 켜 두셔도** 한국어 사이트·유튜브·치지직·대부분의 해외 사이트는 충분히 깨끗해요.
> 그 위에 **내 방송 스타일과 자주 띄우는 사이트에 맞춰** 필요한 목록을 하나씩 편하게 더해 보시면 됩니다! *(아래 카드를 보고 `도구 → MuteAd 설정...`의 **`사용자 필터 목록 URL`**에 붙여 넣어 주세요.)*

### 1️⃣ 이미 기본으로 들어 있는 필수 조합 (그대로 두시는 걸 추천!)

| 목록 | 기본 | 어떤 필터이고, 무엇을 해 주나요? |
| --- | --- | --- |
| **`filterslists-KO Unified`** | **ON** | 한국어 사이트(뉴스·커뮤니티·포털·**SOOP(숲)** 등) 광고·안티애드블록 규칙에 **YouTube 같은 주요 국제 사이트 대응**까지 합친 통합 목록입니다. *(Standard·Classic 중 **Unified**가 가장 무난한 기본값!)* |
| **`EasyList`** | **ON** | 전 세계 광고 차단기들이 공통으로 쓰는 **가장 기본적인 글로벌 배너·팝업·동영상 광고 목록**입니다. 해외 웹사이트의 웬만한 광고는 여기서 1차로 걸러집니다. |
| **`EasyPrivacy`** | **ON** | 화면에 보이는 배너 대신 **내 방문 기록·클릭·체류 시간을 몰래 모으는 추적기(트래커)**를 막아 주는 목록입니다. 페이지가 더 가볍고 프라이버시도 지켜 줍니다. |
| **`crackle` (치지직 스크립트)** | **ON** | 일반 필터 리스트만으로는 못 막는 **치지직 프리롤·미드롤 동영상 광고**(`GFP Video Ad Schedule` · `Naver SSP Waterfall` · `/seoraksan`) 응답에서 광고만 쏙 빼 주는 공개 스크립트(`MPL-2.0`)입니다. 치지직이 업데이트돼 잠깐 꼬일 때만 설정에서 토글로 끄시면 됩니다. |
| **`uBlock Filters / Badware`** | OFF | 광고가 아니라 **악성코드 배포·피싱·가짜 다운로드 페이지**를 막아 주는 보안 목록입니다. 방송 중 시청자가 준 링크를 실수로 여는 사고를 줄이고 싶다면 **켜 두셔도 좋습니다!** |

> **※ `filterslists-KO` 3종 차이:**
> - **Unified (기본 추천):** 한국어 + YouTube 등 주요 국제 사이트 대응
> - **Standard:** 한국어 사이트 균형형 (국제 대응 제외, 살짝 더 가벼움)
> - **Classic:** 예전 방식의 보수적인 한국어 목록 *(특정 사이트가 깨질 때 대안용)*

### 2️⃣ 더 깔끔하게 쓰고 싶을 때 골라 쓰는 외부 필터

> [!TIP]
> **🎯 내 상황별 1초 추천 조합** *(처음엔 이것만 보세요!)*
> - **가볍게 방송용 (대부분 OK):** **추가 0개** — 기본값만으로 한국·유튜브·치지직·SOOP 커버!
> - **뉴스·자료·해외 웹 자주 띄움:** 기본값 + **`Fanboy's Annoyance List`** + **`uBlock filters`**
> - **일본 게임·버튜버 자료 자주 봄:** 기본값 + **`AdGuard Japanese`**

`도구 → MuteAd 설정...` → **`사용자 필터 목록 URL`** 칸에 **원하는 주소만 한 줄씩 붙여 넣고 `[저장]`**하면 바로 적용됩니다!

---

#### 🍪 1. 쿠키 동의창·구독 팝업 제거 *(둘 중 **1개만** 선택!)*

| ⭐ **Fanboy's Annoyance List** `가벼움 · 추천` |
| --- |
| **무엇을 막나요?** 해외 사이트의 쿠키 동의 배너, 뉴스레터 구독 팝업, 채팅 위젯, 떠다니는 플로팅 배너 |
| **누구에게 추천?** 방송 중 해외 뉴스·위키·자료 사이트를 자주 띄우는 분 |
| **이런 상황이면 설치하세요!** 해외 사이트 열 때마다 *"Accept Cookies"*·*"구독하시겠어요?"* 팝업이 화면을 가릴 때 *(용도: 방송 화면 깔끔하게 유지)* — 한국 사이트만 쓰시면 **굳이 필요 없어요!** *(`AdGuard Annoyances`와 겹침)* |

```text
https://secure.fanboy.co.nz/fanboy-annoyance.txt
```

| 🧹 **AdGuard Annoyances** `강력 차단` |
| --- |
| **무엇을 막나요?** 쿠키 알림, 앱 설치 유도, 모바일 전환 배너, 소셜 공유 버튼, 알림 허용 팝업까지 싹! |
| **누구에게 추천?** Fanboy로도 남는 팝업까지 깔끔하게 지우고 싶은 분 |
| **이런 상황이면 설치하세요!** `Fanboy`를 넣었는데도 *"앱으로 열기"*·*"알림 허용"*·플로팅 배너가 계속 남아 거슬릴 때 *(용도: Fanboy 대체 강력 정리)* — **둘 중 1개만** 쓰세요! |

```text
https://filters.adtidy.org/extension/ublock/filters/14.txt
```

---

#### 🛡️ 2. 광고 차단력 한 단계 더 UP

| ⭐ **uBlock filters** `보강 1순위` |
| --- |
| **무엇을 막나요?** EasyList가 놓치는 최신 동영상·팝언더 광고, 안티애드블록(차단 감지) 우회 규칙 |
| **누구에게 추천?** 유튜브·해외 스트리밍·최신 웹사이트에서 가끔 뚫리는 광고를 더 줄이고 싶은 분 |
| **이런 상황이면 설치하세요!** 기본값으로 쓰고 있는데 **"광고 차단을 꺼 주세요" 창**이 뜨거나 **유튜브·해외 사이트 광고가 한 번이라도 뚫렸을 때** *(용도: 최신 광고·안티애드블록 우회 보강)* — 기본값으로 잘 막히면 안 넣어도 됩니다! |

```text
https://ublockorigin.github.io/uAssets/filters/filters.txt
```

| 🌍 **AdGuard Base** `2차 방어선` |
| --- |
| **무엇을 막나요?** EasyList에 빠진 전 세계 배너·텍스트·동영상 광고 |
| **누구에게 추천?** 해외 웹사이트 차단 누락을 최소화하고 싶은 분 |
| **이런 상황이면 설치하세요!** `uBlock filters`까지 넣었는데도 **해외 사이트에 자꾸 배너 광고가 남을 때만** 추가하세요 *(용도: 해외 배너 2차 방어)* — 대부분은 겹치므로 **생략해도 무방**합니다! |

```text
https://filters.adtidy.org/extension/ublock/filters/2.txt
```

---

#### 🔗 3. 주소 추적 꼬리표(`utm_*`) 정리

| 🔗 **Legitimate URL Shortener** `프라이버시` |
| --- |
| **무엇을 막나요?** 링크 뒤에 길게 붙는 `utm_source`, `fbclid` 같은 추적 파라미터 자동 제거 |
| **누구에게 추천?** 방송 화면에 링크를 자주 띄우거나 추적 코드가 신경 쓰이는 분 |
| **이런 상황이면 설치하세요!** 주소창이나 공유 링크 뒤에 지저분한 **`?utm_...` 추적 꼬리표를 깔끔하게 떼고 싶을 때** *(용도: 프라이버시·링크 정리)* — 화면 광고 차단이 목적이 아니라면 **안 넣어도 됩니다!** |

```text
https://raw.githubusercontent.com/DandelionSprout/adfilt/master/LegitimateURLShortener.txt
```

---

#### 🌍 4. 해외 언어 사이트 전용 *(쓰는 언어만 골라 추가!)*

| 🇯🇵 **AdGuard Japanese** `일본어` |
| --- |
| **무엇을 막나요?** 일본 뉴스·위키·커뮤니티·영상 사이트 전용 광고 |
| **누구에게 추천?** 일본 게임 공략, 버튜버 자료, 일본 뉴스 등을 자주 띄우는 분 |
| **이런 상황이면 설치하세요!** 방송에서 **일본어 위키·공략·뉴스·버튜버 사이트를 띄웠는데 일본어 광고가 그대로 보일 때** *(용도: 일본어 웹 전용)* — 일본 사이트를 자주 보지 않으신다면 건너뛰셔도 좋아요! |

```text
https://filters.adtidy.org/extension/ublock/filters/7.txt
```

| 🇨🇳 **EasyList China** `중국어` |
| --- |
| **무엇을 막나요?** 중국어 웹페이지·커뮤니티 전용 배너·팝업 광고 |
| **누구에게 추천?** 중국어 자료·게임 정보 사이트를 자주 확인하는 분 |
| **이런 상황이면 설치하세요!** 방송에서 **중국어 자료·게임 정보·커뮤니티를 열었는데 중국어 배너 광고가 보일 때** *(용도: 중국어 웹 전용)* — 중국 사이트를 자주 보지 않으신다면 건너뛰셔도 좋아요! |

```text
https://easylist-downloads.adblockplus.org/easylistchina.txt
```

> [!NOTE]
> **💛 내 환경에 맞게 가볍게 맞춰 보세요!**
> 필터 개수는 정답이 따로 없어요. 내 PC 사양과 자주 여는 사이트에 맞춰 **조금씩 추가해 보면서 가장 편한 조합을 찾으시는 게** 제일 좋습니다!
>
> 다만 목록이 겹쳐 너무 많아지면 메모리를 더 쓰거나 정상 버튼·레이아웃이 살짝 어색해질 수 있어요 — 그럴 땐 방금 추가한 URL을 잠시 빼거나 해당 사이트만 **`예외 사이트`**에 넣어 주시면 바로 원래대로 돌아옵니다.
>
> **✨ `v1.1.0+` 기본 내장:** 위 추천 목록들은 URL 복붙 없이 `도구 → MuteAd 설정...` 안의 **`필터 스토어` 탭**에서 카드로 골라 **`[설치]` 버튼 한 번**으로 바로 설치할 수 있습니다!

---

## 📦 설치 방법 (처음 까는 분도 그대로 따라 하세요!)

### 0️⃣ 준비물 체크
- **Windows 10 (22H2 이상) / Windows 11 (64비트)**
- **GPU:** Direct3D 11 + WGC 지원 그래픽카드 (**NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc 모두 지원** — 제조사 전용 코드 없음)
- **OBS Studio 33.x** (64비트 — `33.0.x`, `33.1.x` 모두 OK)
- **[Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** *(Windows 11과 최신 Windows 10에는 이미 기본 설치돼 있어요. 미설치 시 MuteAd가 공식 다운로드 페이지 안내 창을 띄워 줍니다.)*

---

### ⚠️ 잠깐! 옛날 OBS 플러그인 폴더 지원이 종료됩니다 (`OBS 34.0`부터)

**OBS 공식 정책([Legacy Plugin Developer Info](https://obsproject.com/kb/legacy-plugin-developer-info))**에 따라 **`OBS 34.0`부터는 구형 `Program Files` 경로가 더 이상 지원되지 않습니다.**

| 구분 | 경로 | 상태 |
| --- | --- | --- |
| **구형 (지원 종료 예정)** | `C:\Program Files\obs-studio\obs-plugins\64bit\`<br>`C:\Program Files\obs-studio\data\obs-plugins\<이름>\` | ❌ **`OBS 34.0`부터 OBS가 읽지 않음** |
| **신형 (공식 권장 ✅)** | **`C:\ProgramData\obs-studio\plugins\mutead\`** | ✅ **OBS 33.x · 앞으로의 OBS 34+ 대비 공식 경로** |

---

> [!TIP]
> **브라우저에서 "위험한 파일" / SmartScreen 경고가 뜨나요?**
> MuteAd는 유료 코드 서명 인증서가 없는 **무료 오픈소스** 프로그램이라, 새로 나온 버전은 다운로드 수가 적을 때 Chrome · Edge · Thorium이나 Windows가 일단 조심하라고 경고를 띄울 수 있어요!
> - 모든 코드는 이 GitHub 저장소에 **100% 공개**되어 있고, **GitHub Actions**가 자동으로 빌드해요.
> - 브라우저에서 막혔을 땐 **`Ctrl + J` (다운로드 기록) → `⋮` 또는 `>` → `위험한 파일 보관(다운로드)`**를 누르시면 됩니다.
> - Windows 파란 창(SmartScreen)이 뜨면 **`추가 정보` → `실행`**을 눌러 주세요!

### 1️⃣ 설치 방법 고르기 — 아래 둘 중 **하나만** 하면 돼요!

#### ✅ 방법 A · 간편 설치 프로그램 (권장 — 더블클릭만 하면 끝!)
1. **[⬇️ `MuteAd-windows-x64-setup.exe` 바로 내려받기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64-setup.exe)** *(또는 [Releases 페이지](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)에서 변경 내역과 함께 확인)*
2. 더블클릭해 안내를 따라가면 **`C:\ProgramData\obs-studio\plugins\mutead\`** 에 자동 설치됩니다. *(OBS가 실행 중이면 종료 안내를 띄워 줘요!)*
3. 코드 서명 전이라 Windows **SmartScreen** 파란 창이 뜨면 **`추가 정보` → `실행`** 을 누르면 됩니다.
4. 나중에 지울 때는 **Windows 설정 → 앱 → 설치된 앱**에서 **`MuteAd`** 를 제거하면 됩니다. *(원할 때 필터 설정·캐시까지 함께 삭제할지 선택 가능!)*

#### 📦 방법 B · 수동 설치 (`MuteAd-windows-x64.zip`)
1. **[⬇️ 최신 `MuteAd-windows-x64.zip` 바로 내려받기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)**
2. 압축을 풀어 나온 **`mutead` 폴더 통째로** 아래 경로에 넣습니다.
   - **일반 설치형 OBS:** `Win + R` → `C:\ProgramData\obs-studio\plugins` → 안에 `mutead` 폴더 복사 *(관리자 권한 "계속")*
   - **포터블 OBS:** `obs-studio\plugins\mutead\` 위치에 복사
   - **다른 경로 지정(`OBS_PLUGINS_PATH`):** PowerShell에서 `setx OBS_PLUGINS_PATH C:\MuteAd\plugins`
3. **`mutead` 폴더 안 구조 확인:**
   ```text
   ...\plugins\mutead\
   ├── mutead.dll              ← 이게 바로 보이면 OK!
   ├── bin\64bit\mutead.dll    ← 고전 레이아웃용 (동일 파일)
   ├── data\locale\ko-KR.ini
   ├── data\locale\en-US.ini
   ├── LICENSE
   ├── THIRD_PARTY_NOTICES.md
   └── README.md
   ```
   *(주의: `plugins\mutead\mutead\mutead.dll`처럼 폴더가 두 번 겹치면 OBS가 못 찾아요!)*
4. **나중에 지울 때 (선택):** 폴더 찾을 번거로움 없이, **[⬇️ `Uninstall-MuteAd.bat` 바로 내려받기](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/Uninstall-MuteAd.bat)** 후 실행하면 한/영 자동 감지로 **플러그인만 삭제 / 설정·캐시까지 완전 삭제**를 쉽게 고를 수 있어요. *(전체 파일은 [Releases 페이지](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)에서 확인)*

### 2️⃣ OBS에서 불러오기
1. **OBS Studio**를 다시 켭니다.
2. **소스 목록**에서 **`+` → `MuteAd 브라우저 (광고 차단)`** 클릭! *(영문 UI: `MuteAd Browser (Ad-Block)`)*
3. **URL**을 적고, 필터·예외 사이트·통계·치지직 스크립트는 상단 **`도구 → MuteAd 설정...`** 에서 관리하시면 끝! 🎉

---

## 🛡️ 보안 검사 · 무결성 확인

> **처음 설치하시거나 경고창이 떠서 걱정되시나요?**
> MuteAd는 비싼 인증서 없이 배포하는 **무료 오픈소스** 프로그램이라, 새로 나온 버전은 다운로드 수가 적을 때 브라우저나 Windows SmartScreen이 *"일단 조심하세요"* 하고 안내할 수 있어요. 그래서 **검사 결과와 스크린샷을 숨김없이 그대로 공개**합니다!

- **설치 파일 (`MuteAd-windows-x64-setup.exe`)**
  - **VirusTotal:** https://www.virustotal.com/gui/file/f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe
    *(AI 백신 **`SecureAge` 1곳**에서만 경고로 나왔어요. 인증서 없는 새 설치 프로그램에서 자주 생기는 **오탐**이며, 이미 해제 요청을 보내 두었습니다.)*

    ![MuteAd v1.2.0 setup.exe VirusTotal 검사 결과](docs/mutead-v1.2.0-setup-virustotal.png)

  - **Hybrid Analysis (실행 행동 검사):** https://hybrid-analysis.com/sample/f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe
    *(내장 **`MetaDefender` 백신 23곳 전부 정상(`0 / 23`)!** 점수 `35/100`은 설치할 때 "OBS 켜져 있나요?" 확인하고 프로그램 폴더에 복사하는 **설치 파일의 정상 동작** 때문이에요.)*

    ![MuteAd v1.2.0 setup.exe Hybrid Analysis 검사 결과](docs/mutead-v1.2.0-setup-hybrid-analysis.png)

- **포터블 파일 (`MuteAd-windows-x64.zip`)**
  - **VirusTotal:** https://www.virustotal.com/gui/file/705d0bfcb2196c5e69081247d532ac6dc69f31354925528e468cda6fa8c240b9

    ![MuteAd v1.2.0 zip VirusTotal 검사 결과](docs/mutead-v1.2.0-zip-virustotal.png)

<details>
<summary>🔍 개발자·꼼꼼한 분용 상세 정보 (`v1.2.0` CI 빌드 로그 · `SHA-256` 해시)</summary>

- **공개 CI 빌드 로그 (`68b676c`):** https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/53195217364
- **`MuteAd-windows-x64-setup.exe` SHA-256:** `f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe`
- **`MuteAd-windows-x64.zip` SHA-256:** `705d0bfcb2196c5e69081247d532ac6dc69f31354925528e468cda6fa8c240b9`
</details>

---

## 💾 설정 백업·복원 & PC 옮기기 (5초면 끝!)

새 컴퓨터로 옮기거나 OBS를 밀고 다시 깔아도, **기존에 고른 필터·규칙·예외 사이트·통계**를 그대로 살릴 수 있어요! (어려운 내보내기 버튼 없이 폴더만 복사하면 됩니다!)

### 🗂️ **폴더 안에 들어 있는 파일, 하나씩 뭐인가요?**
`%APPDATA%\obs-studio\plugin_config\mutead\` 안에 있는 파일들입니다:

| 파일 이름 | 무엇이 들어 있나요? | 백업 추천? |
| :--- | :--- | :---: |
| **`filter-settings.json`** | 켜 둔 필터·`crackle` 설정 · 필터 스토어 설치 목록 · 커스텀 규칙 · 예외 사이트(화이트리스트) | **✅ 꼭 백업!** |
| **`filter-stats.json`** | 누적 차단 수 · 오늘 차단 수 · 많이 막은 사이트 TOP 10 통계 | 선택 |
| **`catalog-cache.json`** | 필터 스토어 목록 임시 캐시 *(없어도 자동으로 다시 받아 와요!)* | 불필요 |

> *(참고: **`%LOCALAPPDATA%\MuteAd\`** 안의 `filter-cache\`(필터 원본·고속 엔진 `engine-*.bin` 캐시)와 `WebView2\`(임시 브라우저 캐시·로그인 쿠키)는 자동 재생성되는 폴더이므로 따로 백업하지 않으셔도 됩니다!)*

### 📤 **1. 백업하는 법 (저장해 두기)**
1. OBS 상단 **`도구 → MuteAd 설정...`** 을 엽니다.
2. 창 맨 아래 오른쪽의 **`폴더 열기`** 버튼을 누릅니다.
   - *(직접 열려면 `Win + R` → `%APPDATA%\obs-studio\plugin_config\mutead` 입력 후 엔터!)*
3. 열린 폴더 안에 있는 파일들(예: `filter-settings.json`, 통계 파일 등)을 **바탕화면이나 USB · 외장 드라이브 · 클라우드**에 그대로 복사해 두면 끝!

### 📥 **2. 복원하는 법 (다시 불러오기)**
1. **먼저 OBS Studio를 완전히 닫아 주세요.** *(켜 둔 채로 덮어쓰면 적용이 안 되거나 다시 덮여요!)*
2. `%APPDATA%\obs-studio\plugin_config\mutead` 폴더를 엽니다. *(폴더가 아직 없다면 한 번만 `MuteAd`를 실행했다가 끄면 자동으로 생겨요.)*
3. 아까 백업해 둔 파일들을 **같은 폴더 안에 덮어쓰기** 합니다.
4. OBS를 다시 켜면 **예전에 쓰던 설정·필터·통계가 그대로** 돌아옵니다! 🎉

> [!NOTE]
> 간편 설치 프로그램(`MuteAd-windows-x64-setup.exe`)으로 **새 버전 업데이트만 하실 때는 백업도 필요 없어요!** OBS만 닫고 새 `.exe`를 실행하면 기존 설정과 필터는 자동으로 그대로 남습니다.
> *(※ 참고: `%LOCALAPPDATA%\MuteAd\WebView2` 폴더는 로그인 쿠키·캐시가 들어 있는 임시 폴더이므로, 보통은 위의 `plugin_config\mutead` 폴더만 백업하시면 충분해요.)*

---

## 💬 솔직한 개발자 이야기 & "어쩔 수 없었어요"

멋진 말만 늘어놓기보다, 만들면서 부딪힌 벽이랑 타협한 지점을 **있는 그대로** 적어 두고 싶었습니다.

1. **WebView2는 클로즈드 소스라 속을 못 뜯어고칩니다.**
   - 같은 `UserDataFolder`를 공유하면 Chromium/WebView2 구조상 **`Audio Service`가 무조건 1개**만 뜹니다.
   - 그래서 **기본은 공유 + 대표 1개 자동 출력**, 볼륨 바가 따로 필요한 소스만 **`독립 오디오 사용` 체크박스 1개**로 푸는 쪽이 제일 합리적이었습니다.
2. **OBS 기본 Interact 창(Qt)은 한글 IME를 잘 못 넘겨줍니다.**
   - 그래서 **OBS 기본 Interact 호환 + 네이티브 Win32 한글 입력 창(`상호작용 (한글 지원)`)** 투트랙으로 갔습니다.
3. **비밀번호 저장 · 자동 로그인은 일부러 안 넣었습니다.**
   - 오픈소스 방송 플러그인에 계정 비밀번호를 저장하는 건 보안상 넘으면 안 되는 선이라고 생각해 과감히 제외했습니다.
4. **WGC 공개 API 특성상 완전 Zero-copy는 안 됩니다.**
   - DirectComposition Visual을 `CreateFromVisual`로 직접 캡처해 **CPU 복사 0회 + GPU `CopyResource` 1회**로 최적화했습니다.
5. **실기기 테스트까지 거치며 정말 끝까지 고쳤습니다.**
   - `v0.1.0` → `v1.0.0` 사이 OBS 33.0.3 실기기 테스트에서 나온 **검은/투명 화면(`LWA_ALPHA` · `CreateFromVisual` 전환), 최소화 시 `1×1` 회색 화면, WASAPI `FtmBase` 활성화, 설정 폴더 생성(`os_mkdirs`), `.ini` 큰따옴표 파싱 잘림, 스크립틀릿(`##+js`)·`$redirect`·`sub_frame`/Service Worker 광고 누수, 상호작용 창 클릭/스크롤 먹통, 치지직 프리롤/미드롤(`crackle` 연동)**까지 전부 찾아내 고쳤습니다.
   - 구현·리팩터링·디버깅에는 AI 코딩 도구의 도움을 적극 받되, 핵심 설계 방향·보안 선·CI/단위 테스트·실기기 OBS 로그 검증은 직접 끝까지 챙겼습니다.

---

## ❓ 자주 묻는 질문 (FAQ)

**Q. 정말 0원 무료인가요?**
네! 완전 무료이고 오픈소스(`BlueOak-1.0.0 OR GPL-2.0-or-later`)입니다.

**Q. 치지직 광고도 정말 막히나요?**
네! 기본 ON으로 들어 있는 **`치지직 광고 제거 스크립트 사용 (crackle)`**(`도구 → MuteAd 설정...`)이 `GFP Video Ad Schedule` · `Naver SSP Waterfall` · `/seoraksan` 응답을 처리해 줍니다. 다만 치지직이 광고 구조를 변경하면 일시적으로 다시 뜰 수 있으며, 상류 `crackle` 업데이트를 로컬 캐시가 자동으로 받아 대응합니다.

**Q. 어떤 사이트는 화면이 깨져 보여요.**
광고 차단 규칙이 정상 요소까지 건드린 경우일 수 있어요. `도구 → MuteAd 설정...`의 **예외 사이트**에 그 사이트 URL(또는 도메인)을 넣거나, **`최소 코스메틱 CSS`** / **추가한 외부 필터**를 하나씩 꺼서 확인해 보세요.

**Q. 로그인이 자꾸 안 되거나 한글이 안 쳐져요.**
OBS 기본 상호작용 창 대신 속성 안의 **`상호작용 (한글 지원)`** 버튼을 눌러 보세요!

**Q. `독립 오디오 사용`을 켰는데 로그인이 풀렸어요.**
정상 동작입니다! 오디오를 완전히 분리하려면 WebView2 환경(`UserDataFolder`)을 따로 써야 해서, 해당 소스만 새 프로필로 시작합니다.

**Q. NVIDIA나 AMD 그래픽카드에서도 되나요?**
네! 표준 **Direct3D 11 + WGC** 방식이라 **NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc** 모두 지원합니다. 듀얼 GPU 노트북에서 화면이 까맣게 나오면 Windows 그래픽 설정에서 OBS와 같은 GPU로 맞춰 주세요.

**Q. 앞으로 OBS가 업데이트돼도 계속 쓸 수 있나요?**
`MuteAd`는 `33.0.3` SDK로 빌드돼 **33.0.x · 33.1.x 모두 지원**하며, `ProgramData\obs-studio\plugins\` 경로로 **`OBS 34.0` 정책 변경**에도 대비됩니다.

---

## ⚡ 성능 (실측 기준)

| 지표 | 이전 | 현재 | 측정 기준 |
| --- | --- | --- | --- |
| 필터 초기화 속도 | **80.1 ms** (`.txt` 파싱) | **6.1 ms** (Linux) · **9 ms** (Windows 실측) | **약 13× 빨라짐** *(Linux x86_64 release 중앙값 / Windows OBS 33.0.3 로그 실측 `7,140,368 bytes` 캐시 복원 `9 ms`)* |
| Rust 단위 테스트 | 20 / 20 | **전체 통과** | `cargo test --workspace --locked` *(CI Windows x64 기준)* |

> ※ `80.1 ms → 6.1 ms`는 순수 Rust 코어의 Linux release 벤치마크(기본 목록 3종 ~150,366줄, 5회 중앙값)이며, **`9 ms`**는 실제 Windows OBS Studio `33.0.3` 로그에서 측정한 바이너리 캐시 복원 수치입니다. 최신 `mutead.dll`·설치 파일 크기는 [Releases 페이지](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)에서 확인하실 수 있습니다.

---

## 📜 출처 · 라이선스 · 진심으로 감사한 분들

> **MuteAd 본체 라이선스 (이중 라이선스):** **`BlueOak-1.0.0 OR GPL-2.0-or-later`** (`Copyright (c) 2026 Bitgaram`)
> - **독립 코드 · 일반 사용:** **[Blue Oak Model License 1.0.0 (BlueOak-1.0.0)](LICENSE)**
> - **OBS Studio(`libobs`) 플러그인 링크 · 바이너리 배포:** **[GNU GPL v2.0 or later (GPL-2.0-or-later)](LICENSE-GPL-2.0-or-later)**
>
> *원래 지키고 싶었던 읽기 쉽고 따뜻한 **`BlueOak-1.0.0`**을 기본으로 두면서, OBS Studio(`libobs`, `GPL-2.0+`) 라이선스 조건을 정확히 지키기 위해 **`GPL-2.0-or-later`**를 함께 열어 두었습니다.*
>
> MuteAd는 `obs-browser`, `obs-plugintemplate` 등 GPL 라이선스의 OBS 소스 코드를 복사·포크·파생하지 않고, 공개된 `libobs` 플러그인 API만 사용해 독립적으로 작성했습니다.

> [!NOTE]
> **법적 의무와 별개로, 제작자로서 이 세 가지만 부탁드려요:**
> 1. **출처·라이선스를 함께 남겨 주세요.** 코드를 가져다 배포하실 때는 `LICENSE` · `LICENSE-GPL-2.0-or-later` 파일이나 `https://blueoakcouncil.org/license/1.0.0` 링크를 함께 챙겨 주세요. 실수로 빠뜨리셨더라도 **30일 안에만 추가해 주시면 언제든 괜찮습니다!** *(BlueOak-1.0.0 기준)*
> 2. **세상을 조금 더 이롭게 하는 데 써 주세요.** 방송하시는 분, 시청자분, 개발자분들께 실제로 도움이 되는 좋은 곳에 보태어 주시면 정말 큰 보람이 될 것 같아요.
> 3. **개선 아이디어나 실측 결과는 편하게 나눠 주세요.** 포크해서 마음껏 개선하셔도 환영해요! 버그 수정이나 다른 GPU 환경(NVIDIA/AMD/Win10·11)의 테스트 제보가 생기면 [Issues](https://github.com/Bitgaram-vtuber/obs-mutead-browser/issues)로 가볍게 알려 주세요!

### 함께 활용한 오픈소스 · SDK

| 구성 요소 | 버전 | 라이선스 | 용도 |
| --- | --- | --- | --- |
| **[OBS Studio (`libobs` · `obs-frontend-api`)](https://github.com/obsproject/obs-studio)** | 33.x | GPL-2.0-or-later | 동적 로드 플러그인 공개 API · 설정 메뉴 |
| **[Qt 6](https://www.qt.io/)** *(OBS SDK 제공)* | 6.x | LGPL-3.0 / GPL-3.0 | 전용 설정 창(`도구 → MuteAd 설정...`) UI |
| **[Microsoft Edge WebView2 SDK / Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** | 1.0.4443.33 / 시스템 | Microsoft Software License Terms | 시스템 브라우저 임베드 *(런타임 미번들)* |
| **[`brave/adblock-rust`](https://github.com/brave/adblock-rust)** | 0.14.0 | MPL-2.0 | 네트워크·코스메틱·스크립틀릿 광고 차단 엔진 |
| **[`arc-swap`](https://github.com/vorner/arc-swap)** | 1.7 | MIT OR Apache-2.0 | 락 없는 전역 필터 엔진 스냅샷 교체 |
| **[`serde` / `serde_json`](https://github.com/serde-rs/json)** | 1.x | MIT OR Apache-2.0 | JSON 설정·통계·FFI 직렬화 |
| **[`cbindgen`](https://github.com/mozilla/cbindgen)** *(빌드 도구)* | 0.29.4 | MPL-2.0 | `mutead_filter.h` 자동 생성 |
| **[Inno Setup](https://jrsoftware.org/isinfo.php)** *(빌드 도구)* | 7.1.1 | Inno Setup License | 간편 설치 프로그램(`.exe`) 제작 |

### 런타임에 내려받는 필터 · 스크립트 (배포본 미포함 · 출처 & 감사)

MuteAd는 아래 목록을 **저장소나 배포 압축파일에 포함·재배포하지 않으며**, 실행 시 공식 주소에서 직접 내려받아 로컬 캐시에 보관합니다. 각 목록의 원본 라이선스와 약관을 따릅니다.

| 항목 | 기본 | 출처 | 공식 URL |
| --- | --- | --- | --- |
| **filterslists-KO Unified** | ON | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` |
| **filterslists-KO Standard** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` |
| **filterslists-KO Classic** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` |
| **crackle (치지직 광고 제거)** | ON | [`FilteringDev/crackle`](https://github.com/FilteringDev/crackle) *(MPL-2.0)* | `https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js` |
| **EasyList** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easylist.txt` |
| **EasyPrivacy** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easyprivacy.txt` |
| **uBlock Filters / Badware** | OFF | [uBlock Origin (`uAssets`)](https://github.com/uBlockOrigin/uAssets) | `https://ublockorigin.github.io/uAssets/filters/badware.txt` |
| **uBlock Origin 필터 목록 (스토어)** | 선택 | [uBlock Origin (`assets.json`)](https://github.com/gorhill/uBlock) | `https://raw.githubusercontent.com/gorhill/uBlock/master/assets/assets.json` |
| **AdGuard 필터 목록 (스토어)** | 선택 | [AdGuard (`filters.json`)](https://github.com/AdguardTeam/AdguardFilters) | `https://filters.adtidy.org/extension/ublock/filters.json` |

### 진심으로 감사한 분들 🙏
- **OBS Project** — 방송의 중심을 지켜 주고 공개 `libobs`·`obs-frontend-api` API를 열어 주신 덕분에 `MuteAd`가 탄생할 수 있었습니다.
- **Brave (`adblock-rust`)** — 빠르고 안정적인 네트워크·코스메틱·스크립틀릿 광고 차단 엔진을 오픈소스로 만들어 주셔서 감사합니다.
- **FilteringDev (`filterslists-KO` · `crackle`)** — 한국 환경에 딱 맞는 통합 필터 목록과 치지직 광고 제거 스크립트를 꾸준히 관리해 주셔서 진심으로 감사합니다.
- **EasyList / EasyPrivacy** — 전 세계 웹 광고·추적 차단의 표준이 되어 준 오래된 노력에 감사드립니다.
- **uBlock Origin (`uAssets` · `assets.json`)** — 수많은 유용한 필터 목록과 공개 카탈로그(`assets.json`)를 유지해 주셔서 감사합니다.
- **AdGuard (`filters.json`)** — 필터 스토어에서 폭넓은 지역·목적별 필터를 쉽게 찾을 수 있게 공개해 주셔서 감사합니다.
- **Qt 6 · Rust 생태계 (`arc-swap` · `serde` · `cbindgen`)** — 깔끔한 설정 창 UI와 안전한 코어를 만들 수 있게 해 준 모든 오픈소스 기여자분들께 감사합니다.
- **Inno Setup (Jordan Russell & Martijn Laan)** — 가볍고 믿음직한 Windows 설치 프로그램을 무료로 제공해 주셔서 감사합니다.
- **Microsoft Edge WebView2 팀 · GitHub Actions** — 시스템 브라우저 임베드 환경과 자동 빌드·테스트 기반을 지원해 주셔서 감사합니다.
- **그리고 `MuteAd`를 직접 써 주시고 제보와 응원을 남겨 주신 모든 스트리머·사용자분들께 진심으로 감사드립니다!** 💛

- **참고한 공개 논의:** [OBS 공식 포럼 — Adblock on Browser Source (2016~2022)](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/)
- **상표 고지:** OBS Studio, Microsoft Edge, WebView2는 각 소유자의 상표입니다. 이 프로젝트는 OBS Project 또는 Microsoft와 제휴되거나 공식 보증된 프로젝트가 아닙니다.

관련 문서: [ARCHITECTURE.md](ARCHITECTURE.md) · [TEST_PLAN.md](TEST_PLAN.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) · [LICENSING.md](LICENSING.md) · [LICENSE](LICENSE) · [LICENSE-GPL-2.0-or-later](LICENSE-GPL-2.0-or-later) · [English README](README.en.md)
---

## 🌐 번역 기여 & 비공식 번역 환영!

현재 공식 UI는 **한국어(`ko-KR`) · 영어(`en-US`)**를 지원해요. 다른 언어로 쓰고 싶으신 분, **비공식 번역도 정말 환영합니다!** 😊

### 1️⃣ 번역 파일 만들기
1. [`data/locale/en-US.ini`](data/locale/en-US.ini) 파일을 복사해서 OBS 언어 코드 이름으로 저장하세요 *(예: `ja-JP.ini`, `zh-CN.ini`, `es-ES.ini`)*.
2. **`=` 오른쪽 문장만 번역**해 주세요 *(왼쪽 키 이름과 `%1` 같은 자리 표시자는 그대로 두어야 정상 동작해요!)*.
3. 글자가 깨지지 않도록 **반드시 `UTF-8` 인코딩**으로 저장해 주세요.

<details>
<summary>💡 AI로 1분 만에 번역 초안 만들기 (클릭해 펼치기)</summary>

[`data/locale/en-US.ini`](data/locale/en-US.ini) 내용을 복사해 ChatGPT · Claude · Gemini 등에 붙여 넣고 아래처럼 요청해 보세요:

```text
= 왼쪽 키 이름과 %1, \n 같은 기호는 절대 바꾸지 말고,
= 오른쪽 문장만 [원하는 언어]로 친근하고 자연스럽게 번역해 줘.
```

결과를 메모장에 붙여 넣어 **`UTF-8`**로 저장한 뒤, 어색한 표현만 한 번 눈으로 다듬어 주시면 완성입니다!
</details>

### 2️⃣ 번역 파일 설치 & 적용 방법 *(비개발자도 10초면 끝!)*
*(직접 만든 파일이나, 다른 분이 공유해 준 `.ini` 파일을 그대로 따라 넣으시면 돼요!)*

1. 키보드에서 **`Win` 키 + `R` 키**를 동시에 누릅니다.
2. 뜬 작은 창에 아래 주소를 그대로 복사·붙여 넣기 하고 **엔터**를 누릅니다.
   ```text
   C:\ProgramData\obs-studio\plugins\mutead\data\locale
   ```
   *(포터블 OBS를 쓰시면 `obs-studio\plugins\mutead\data\locale` 폴더를 여시면 돼요!)*
3. 열린 폴더 안에 **`.ini` 번역 파일을 마우스로 쏙 끌어다 놓습니다.**
   *(기존 `ko-KR.ini`, `en-US.ini`는 건드리실 필요 없어요!)*
4. **OBS Studio → 설정 → 일반 → 언어**를 그 언어로 바꾼 뒤, **OBS를 완전히 껐다가 다시 켜면** 끝! 🎉

### 3️⃣ 비공식 번역 파일 쓸 때 꼭 확인해 주세요! 🔒
- 번역 파일은 **반드시 순수 텍스트(`.ini`) 파일인지** 확인하세요! *(`.exe`, `.dll`, `.bat` 등 실행 파일이 섞여 있으면 절대 실행하지 마세요.)*
- 넣기 전에 **메모장 등으로 직접 열어** 이상한 링크나 내용이 없는지 가볍게 확인하고, **가능하면 공식 저장소의 PR·Issue에서 공유된 파일**을 사용하시는 걸 권장합니다.

### 4️⃣ 공식 반영 요청 (선택)
- 만든 `.ini` 파일을 GitHub **Pull Request** 또는 **Issue**로 올려 주시면, 검수 후 정식 버전에 함께 넣어 드리고 **번역자 닉네임도 크레딧에 남겨 드립니다!**
