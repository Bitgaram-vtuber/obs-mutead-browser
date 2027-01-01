# 라이선스 안내 / Licensing

**MuteAd (`obs-mutead-browser`)**는 **`BlueOak-1.0.0 OR GPL-2.0-or-later`** 이중 라이선스로 제공합니다.
**MuteAd (`obs-mutead-browser`)** is dual-licensed under **`BlueOak-1.0.0 OR GPL-2.0-or-later`**.

Copyright (c) 2026 Bitgaram

---

## 한국어

**MuteAd (`obs-mutead-browser`)**는 아래 두 라이선스 중 사용 목적에 맞는 쪽을 선택할 수 있는 **`OR` 이중 라이선스**로 제공합니다.

- **Blue Oak Model License 1.0.0 (`BlueOak-1.0.0`)** — [`LICENSE`](LICENSE)
  원래 지키고 싶었던 읽기 쉽고 따뜻한 기본 라이선스입니다. 독립 코드 및 일반 사용에 적합합니다.
- **GNU GPL v2.0 or later (`GPL-2.0-or-later`)** — [`LICENSE-GPL-2.0-or-later`](LICENSE-GPL-2.0-or-later)
  **OBS Studio(`libobs`, `GPL-2.0+`)**의 라이선스 조건을 정확히 지키기 위해 함께 열어 두었습니다. `libobs`와 결합된 `.dll` 플러그인 바이너리를 배포할 때는 **`GPL-2.0-or-later`**를 기준으로 합니다.

### 함께 사용한 오픈소스 · SDK

| 구성 요소 | 라이선스 | 역할 |
| :--- | :--- | :--- |
| OBS Studio (`libobs` · `obs-frontend-api`) | `GPL-2.0-or-later` | 플러그인 API & 설정 메뉴 연동 |
| `Qt 6` | `LGPL-3.0-or-later` | 설정 창 & 커스텀 다크 UI |
| `brave/adblock-rust` | `MPL-2.0` | 광고 차단 엔진 (네트워크 · 코스메틱 · 스크립틀릿) |
| `arc-swap` | `MIT OR Apache-2.0` | 락 프리 엔진 스냅샷 교체 *(`GPLv2+` 호환을 위해 `MIT` 기준)* |
| `serde` / `serde_json` | `MIT OR Apache-2.0` | 설정 · 통계 JSON 및 FFI 직렬화 *(`GPLv2+` 호환을 위해 `MIT` 기준)* |
| Microsoft Edge WebView2 SDK / Runtime | Microsoft Software License Terms | 시스템 브라우저 임베딩 *(런타임 미동봉)* |
| `cbindgen` *(빌드 도구)* | `MPL-2.0` | `mutead_filter.h` 자동 생성 |
| Inno Setup *(빌드 도구)* | Inno Setup License | Windows 설치 프로그램(`.exe`) 빌드 |
| `FilteringDev/crackle` *(선택 외부 스크립트)* | `MPL-2.0` | 치지직 광고 제거 스크립트 *(원격 로드, 설정에서 ON/OFF 가능)* |

---

## English

You may choose either of the following licenses for this project:

- **Blue Oak Model License 1.0.0 (`BlueOak-1.0.0`)** — [`LICENSE`](LICENSE)
  Kept as the friendly, easy-to-read default for standalone code and general use.
- **GNU General Public License v2.0 or later (`GPL-2.0-or-later`)** — [`LICENSE-GPL-2.0-or-later`](LICENSE-GPL-2.0-or-later)
  Added to accurately comply with **OBS Studio (`libobs`, `GPL-2.0+`)** licensing requirements when linking and distributing combined plugin binaries.

Choose whichever license fits your use case. When distributing compiled OBS Studio plugin binaries linked against `libobs`, use **`GPL-2.0-or-later`**.

### Third-Party Components

| Component | License | Role |
| :--- | :--- | :--- |
| OBS Studio (`libobs` · `obs-frontend-api`) | `GPL-2.0-or-later` | Dynamic plugin API & settings menu |
| `Qt 6` | `LGPL-3.0-or-later` | Settings dialog & custom dark UI |
| `brave/adblock-rust` | `MPL-2.0` | Ad-blocking engine (network, cosmetic, scriptlets) |
| `arc-swap` | `MIT OR Apache-2.0` | Lock-free engine snapshot swap *(used under `MIT` for GPLv2+ compatibility)* |
| `serde` / `serde_json` | `MIT OR Apache-2.0` | JSON config, stats & FFI serialization *(used under `MIT` for GPLv2+ compatibility)* |
| Microsoft Edge WebView2 SDK / Runtime | Microsoft Software License Terms | System browser embed *(runtime not bundled)* |
| `cbindgen` *(build tool)* | `MPL-2.0` | Generates `mutead_filter.h` |
| Inno Setup *(build tool)* | Inno Setup License | Builds the Windows installer (`.exe`) |
| `FilteringDev/crackle` *(optional external script)* | `MPL-2.0` | Optional Chzzk ad-removal script *(fetched remotely, toggleable)* |
