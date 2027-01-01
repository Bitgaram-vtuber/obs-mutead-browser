# Licensing / 라이선스 안내

**MuteAd** (`obs-mutead-browser`) is dual-licensed under **`BlueOak-1.0.0 OR GPL-2.0-or-later`**.

`Copyright (c) 2026 Bitgaram`

---

## English

You may choose **either** of the following licenses for this project:

1. **Blue Oak Model License 1.0.0 (`BlueOak-1.0.0`)** — [`LICENSE`](LICENSE)
   - Kept as the friendly, easy-to-read default for standalone code and general use.
2. **GNU General Public License v2.0 or later (`GPL-2.0-or-later`)** — [`LICENSE-GPL-2.0-or-later`](LICENSE-GPL-2.0-or-later)
   - Offered for smooth compatibility when linking with OBS Studio (`libobs`) and distributing combined plugin binaries.

> Choose whichever license fits your use case. When distributing compiled OBS Studio plugin binaries linked against `libobs`, use `GPL-2.0-or-later`.

### Third-Party Components

| Component | License | Role |
| --- | --- | --- |
| OBS Studio (`libobs` · `obs-frontend-api`) | `GPL-2.0-or-later` | Dynamic plugin API & settings menu |
| `brave/adblock-rust` | `MPL-2.0` | Ad-blocking engine (network, cosmetic, scriptlets) |
| `arc-swap` | `MIT OR Apache-2.0` | Lock-free engine snapshot swap (used under `MIT` for GPLv2+ compatibility) |
| `serde` / `serde_json` | `MIT OR Apache-2.0` | JSON config, stats & FFI serialization (used under `MIT` for GPLv2+ compatibility) |
| Microsoft Edge WebView2 SDK / Runtime | Microsoft Software License Terms | System browser embed (runtime not bundled) |
| `cbindgen` *(build tool)* | `MPL-2.0` | Generates `mutead_filter.h` |
| Inno Setup *(build tool)* | Inno Setup License | Builds the Windows installer (`.exe`) |
| `FilteringDev/crackle` *(optional external script)* | `MPL-2.0` | Optional Chzzk ad-removal script (fetched remotely, toggleable) |

---

## 한국어

**MuteAd**는 두 라이선스 중 사용 목적에 맞는 쪽을 선택할 수 있는 **`OR` 이중 라이선스**로 제공합니다.

1. **[Blue Oak Model License 1.0.0 (`BlueOak-1.0.0`)](LICENSE)**
   - 원래 지키고 싶었던 읽기 쉽고 따뜻한 기본 라이선스입니다. 독립 코드 및 일반 사용에 적합합니다.
2. **[GNU GPL v2.0 or later (`GPL-2.0-or-later`)](LICENSE-GPL-2.0-or-later)**
   - OBS Studio의 핵심 엔진(`libobs`)과 매끄럽게 어울리도록 함께 열어 두었습니다. `libobs`와 결합된 `.dll` 바이너리를 배포할 때는 이 라이선스를 기준으로 합니다.
