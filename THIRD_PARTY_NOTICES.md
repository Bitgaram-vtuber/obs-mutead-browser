# 서드파티 고지 / Third-Party Notices

**MuteAd (`Bitgaram-vtuber/obs-mutead-browser`)**는 **`BlueOak-1.0.0 OR GPL-2.0-or-later`** 이중 라이선스로 배포됩니다(`LICENSE`, `LICENSE-GPL-2.0-or-later` 참고). `obs-browser` · `obs-plugintemplate` 등 OBS Studio의 소스코드를 복사·포크하지 않았으며, 공개 플러그인 API(`libobs`)와 아래 서드파티 구성 요소를 사용합니다.

**MuteAd (`Bitgaram-vtuber/obs-mutead-browser`)** is dual-licensed under **`BlueOak-1.0.0 OR GPL-2.0-or-later`** (see `LICENSE` and `LICENSE-GPL-2.0-or-later`). It does **not** copy, fork, or derive from `obs-browser`, `obs-plugintemplate`, or any other GPL-licensed OBS Studio source code. It uses the public OBS Studio plugin API (`libobs`) and interacts with the third-party components listed below.

---

## 한국어

### 1. 빌드 및 런타임 의존성

| 구성 요소 | 버전 | 라이선스 | 용도 |
| :--- | :--- | :--- | :--- |
| OBS Studio (`libobs`, 플러그인 API 헤더) | 33.x | `GPL-2.0-or-later` | 동적 로드 플러그인 빌드용 헤더·임포트 라이브러리 *(OBS 소스코드 복사·수정 없음)* |
| `Qt 6` | 시스템/OBS 제공 | `LGPL-3.0-or-later` | 설정 창 및 커스텀 다크 UI |
| Microsoft Edge WebView2 SDK (`Microsoft.Web.WebView2`) | 1.0.4443.33 | Microsoft Software License Terms | 시스템 WebView2 Evergreen 런타임 임베딩용 헤더·로더 *(저장소 미포함, 빌드 시 내려받음)* |
| Microsoft Edge WebView2 Evergreen Runtime | 시스템 설치본 | Microsoft Software License Terms | Windows가 제공하는 렌더링 엔진 *(배포본 미동봉)* |
| `brave/adblock-rust` (`adblock` crate) | 0.14.0 | `MPL-2.0` | 네트워크 요청 및 코스메틱 광고 차단 엔진 |
| `arc-swap` | 1.7 | `MIT OR Apache-2.0` | 전역 필터 엔진 락 프리 스냅샷 교체 *(`GPLv2+` 호환을 위해 `MIT` 기준)* |
| `serde`, `serde_json` | 1.x | `MIT OR Apache-2.0` | JSON 설정·통계 및 FFI 직렬화 *(`GPLv2+` 호환을 위해 `MIT` 기준)* |
| 하위 의존 Rust 크레이트 | `Cargo.lock` 고정 | 각 라이선스 | `mutead_filter_ffi.lib` 정적 링크 *(정확한 목록은 `Cargo.lock` 참고)* |
| `cbindgen` *(빌드 도구)* | 0.29.4 | `MPL-2.0` | `crates/mutead-filter-ffi/include/mutead_filter.h` 자동 생성 |
| Inno Setup *(빌드 도구)* | 7.1.1 (64-bit) | Inno Setup License | CI에서 `installer/MuteAd.iss`로 설치 파일(`.exe`) 빌드 *(`mutead.dll`에 미포함)* |

### 2. 런타임 다운로드 필터·스크립트 (배포본 미포함)

MuteAd는 아래 목록을 저장소나 릴리스 압축본에 포함해 재배포하지 않습니다. 실행 시 각 공식 주소에서 직접 받아 `%LocalAppData%\MuteAd\filter-cache\`에 캐시하며, 각 목록은 해당 원본의 라이선스와 약관을 따릅니다.

| 목록 | 기본값 | 공식 URL | 제작·배포처 |
| :--- | :---: | :--- | :--- |
| `filterslists-KO Unified` | ON (기본) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` | `@filteringdev/filterslists-ko` (`filterslists-KO`) |
| `filterslists-KO Standard` | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` | `filterslists-KO` |
| `filterslists-KO Classic` | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` | `filterslists-KO` |
| `EasyList` | ON | `https://easylist.to/easylist/easylist.txt` | EasyList authors |
| `EasyPrivacy` | ON | `https://easylist.to/easylist/easyprivacy.txt` | EasyList authors |
| `uBlock Filters / Badware` | OFF | `https://ublockorigin.github.io/uAssets/filters/badware.txt` | uBlock Origin (`uAssets`) |
| `FilteringDev/crackle` | ON (기본) | `https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js` | `FilteringDev/crackle` (`MPL-2.0`, 치지직 전용) |

- `Unified` · `Standard` · `Classic`은 셋 중 **하나만 선택**합니다. 기본값인 `Unified`는 `Standard`에 YouTube 등 주요 해외 사이트 대응 규칙이 추가된 버전입니다.
- 사용자가 직접 추가한 외부 필터 URL은 입력한 주소에서 그대로 내려받습니다.

### 3. 필터 스토어 카탈로그 출처 (런타임 조회 전용)

필터 스토어 탭은 별도 중계 서버나 GitHub Actions 없이 아래 공개 카탈로그 JSON을 런타임에 직접 읽어 `%AppData%\obs-studio\plugin_config\mutead\catalog-cache.json`에 캐시합니다.

| 카탈로그 | 공식 URL | 원본 프로젝트 |
| :--- | :--- | :--- |
| `uBlock Origin assets.json` | `https://raw.githubusercontent.com/gorhill/uBlock/master/assets/assets.json` *(예비: `uAssetsCDN`)* | `gorhill/uBlock` |
| `AdGuard filters.json` | `https://filters.adtidy.org/extension/ublock/filters.json` | `AdGuardTeam/AdguardFilters` |

### 4. 동봉된 스크립틀릿 및 리다이렉트 리소스

MuteAd는 [`brave/adblock-rust`](https://github.com/brave/adblock-rust)의 `data/brave/brave-resources.json`에서 추린 오프라인 부분 집합을 `crates/mutead-filter-core/resources/mutead-resources.json`에 포함합니다. uBlock Origin 호환 스크립틀릿(`##+js(...)`: `set-constant`, `json-prune`, `remove-node-text`, `abort-current-inline-script`, `abort-on-property-read`, `json-prune-fetch-response`, `trusted-replace-xhr-response`, `trusted-replace-fetch-response` 등) 및 `$redirect` noop 리소스(빈 JS/CSS, 1×1 GIF)를 오프라인으로 제공합니다. 원본 `brave/adblock-rust` 저장소는 **`MPL-2.0`** 라이선스를 따르며, 전문은 `crates/mutead-filter-core/resources/LICENSE-MPL-2.0.txt`에 포함되어 있습니다.

---

## English

### 1. Build and runtime dependencies

| Component | Version | License | Usage |
| :--- | :--- | :--- | :--- |
| OBS Studio (`libobs`, plugin API headers) | 33.x | `GPL-2.0-or-later` | Headers and import library used to build a dynamically loaded plugin. No OBS source is copied or modified. |
| `Qt 6` | system / bundled with OBS | `LGPL-3.0-or-later` | Settings dialog & custom dark UI. |
| Microsoft Edge WebView2 SDK (`Microsoft.Web.WebView2` NuGet) | 1.0.4443.33 | Microsoft Software License Terms (WebView2 SDK) | Headers and static loader used to embed the **system** WebView2 Evergreen Runtime. Fetched at configure time and not committed to this repository. |
| Microsoft Edge WebView2 Evergreen Runtime | system-installed | Microsoft Software License Terms | Rendering engine supplied by Windows; not bundled. |
| `brave/adblock-rust` (`adblock` crate) | 0.14.0 | `MPL-2.0` | Network-request and cosmetic filtering engine. |
| `arc-swap` | 1.7 | `MIT OR Apache-2.0` | Atomic snapshot swap for the global filter engine *(used under `MIT` for GPLv2+ compatibility)*. |
| `serde`, `serde_json` | 1.x | `MIT OR Apache-2.0` | JSON configuration, stats, and FFI structs *(used under `MIT` for GPLv2+ compatibility)*. |
| Transitive Rust crates | locked in `Cargo.lock` | respective licenses | Compiled into `mutead_filter_ffi.lib`; see `Cargo.lock` for the exact set. |
| `cbindgen` *(build tool only)* | 0.29.4 | `MPL-2.0` | Generates `crates/mutead-filter-ffi/include/mutead_filter.h`. |
| Inno Setup *(build tool only)* | 7.1.1 (64-bit) | Inno Setup License | Compiles `installer/MuteAd.iss` into `MuteAd-windows-x64-setup.exe` in CI; no Inno Setup code is linked into `mutead.dll`. |

### 2. Filter list & script sources (runtime downloads only)

MuteAd does **not** bundle or redistribute filter lists or userscripts in this repository or in release archives. They are downloaded at runtime from their public upstream URLs and cached locally under `%LocalAppData%\MuteAd\filter-cache\`. Each list remains subject to its own upstream license and terms:

| List / Script | Default | Upstream URL | Upstream project |
| :--- | :---: | :--- | :--- |
| `filterslists-KO Unified` | ON (default) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` | `@filteringdev/filterslists-ko` (`filterslists-KO`) |
| `filterslists-KO Standard` | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` | `filterslists-KO` |
| `filterslists-KO Classic` | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` | `filterslists-KO` |
| `EasyList` | ON | `https://easylist.to/easylist/easylist.txt` | EasyList authors |
| `EasyPrivacy` | ON | `https://easylist.to/easylist/easyprivacy.txt` | EasyList authors |
| `uBlock Filters / Badware` | OFF | `https://ublockorigin.github.io/uAssets/filters/badware.txt` | uBlock Origin (`uAssets`) |
| `FilteringDev/crackle` | ON (default) | `https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js` | `FilteringDev/crackle` (`MPL-2.0`, Chzzk only) |

- The `Unified`, `Standard`, and `Classic` variants are mutually exclusive. The default is `Unified`, which adds countermeasures for major international websites such as YouTube on top of the `Standard` rules.
- User-added list URLs are downloaded directly from the URL the user supplies.

### 3. Filter Store catalog sources (runtime lookup only)

The Filter Store tab fetches the public catalog JSON files below directly at runtime (no backend server or GitHub Actions involved) and caches them at `%AppData%\obs-studio\plugin_config\mutead\catalog-cache.json`:

| Catalog | Upstream URL | Upstream project |
| :--- | :--- | :--- |
| `uBlock Origin assets.json` | `https://raw.githubusercontent.com/gorhill/uBlock/master/assets/assets.json` *(fallback: `uAssetsCDN`)* | `gorhill/uBlock` |
| `AdGuard filters.json` | `https://filters.adtidy.org/extension/ublock/filters.json` | `AdGuardTeam/AdguardFilters` |

### 4. Bundled scriptlet and redirect resources

MuteAd embeds a filtered offline subset of `data/brave/brave-resources.json` from [`brave/adblock-rust`](https://github.com/brave/adblock-rust) at `crates/mutead-filter-core/resources/mutead-resources.json`. It provides the uBlock Origin-compatible scriptlet (`##+js(...)`: `set-constant`, `json-prune`, `remove-node-text`, `abort-current-inline-script`, `abort-on-property-read`, `json-prune-fetch-response`, `trusted-replace-xhr-response`, `trusted-replace-fetch-response`, etc.) and `$redirect` noop resources (empty JS/CSS, 1×1 GIF) used offline. The upstream `brave/adblock-rust` repository is licensed under **`MPL-2.0`**; a copy of that license is included at `crates/mutead-filter-core/resources/LICENSE-MPL-2.0.txt` and applies to that resource data.
