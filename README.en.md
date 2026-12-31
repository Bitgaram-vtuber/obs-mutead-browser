# 🔇 MuteAd — An Ad-Blocking Browser Source for OBS Studio

> **"That awkward moment when an ad suddenly pops up live on stream… gone for good."**
>
> Instead of bundling another Chromium copy, MuteAd pairs the **Microsoft Edge WebView2 Evergreen Runtime** already on Windows with Rust's **`adblock-rust`** engine—**blocking ads and trackers before they even render, keeping CJK/Korean IME smooth, and sleeping automatically when hidden.**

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

[한국어](README.md) | **English**

**⬇️ [Download latest (`MuteAd-windows-x64.zip`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)** · [Easy installer (.exe) & release notes](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)

> [!NOTE]
> ### 🌍 Welcome — built with streamers everywhere in mind!
> I'm a Korean developer, so the main repository page starts in Korean (thanks for understanding!).
> Inside the plugin, you get a **full English UI (`en-US`)**, **EasyList & EasyPrivacy** enabled by default, and support for your own custom filter URLs.
>
> **→ [한국어 안내 문서 보기 (README.md)](README.md)**

[Why I built it](#-why-i-built-it) · [Comparison](#-how-it-compares) · [Features](#-feature-walkthrough) · [Honest dev notes](#-honest-developer-notes--things-i-couldnt-magically-fix) · [Install](#-how-to-install-beginner-friendly) · [FAQ](#-faq) · [Sources, Licenses & Thanks](#-sources-licenses--heartfelt-thanks)

---

## 💡 Why I built it

OBS Studio's built-in browser source is awesome—except for that one moment every streamer eventually runs into:

> **"I opened a webpage in OBS… and now an ad is playing live, and I can't even install an ad-blocker."**

Turns out I wasn't alone. People have been asking for ad-blocking in OBS's browser source on the [official OBS forum](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/) since **2016**. Between OBS's embedded CEF architecture and maintenance realities, a general-purpose ad-blocking browser source plugin still didn't exist publicly.

*"Well, if it doesn't exist yet… I guess I'll just build it myself!"*

And that's **MuteAd**—literally short for **muting ads** right out of your stream.

---

## 📊 How it compares

| Option | Good for | Catch | **MuteAd** |
| --- | --- | --- | --- |
| **OBS built-in browser source** | Preinstalled, zero setup | No extension support → ads show up | ✅ Blocks ads/trackers at the network layer |
| **Window-capturing Chrome/Edge** | Uses your normal extensions | Window must stay open; transparency & clutter | ✅ Runs inside OBS with transparency & auto-sleep |
| **YouTube-embed-only tools** | Handy for YT embeds only | Can't handle general webpages | ✅ Works on general websites too |
| **Ad-curtain overlays** | Hides the screen during ads | Ads still load and play | ✅ Blocks ads **before** they load |

---

## 🧩 Feature Walkthrough

Every control you see inside **Properties** of **`MuteAd Browser (Ad-Block)`**, explained plainly:

### 1. 🖥️ Display Basics — *clean, sized to fit, transparent if you want*
- **`URL`** — the webpage to load.
- **`Width (px)` / `Height (px)`** — source resolution. Match what you actually need to save memory.
- **`FPS limit`** — cap frame rate; lowering it for static pages keeps laptops cool and light.
- **`Transparent background`** — drop the page background so overlays/chat widgets float right over your scene.
- **`Custom CSS`** — tweak fonts, colors, or spacing on the fly.
- **`Reload page`** — refresh the page with one click.

### 2. 🛡️ Ad & Tracker Blocking — *one shared engine for every source*
> **Neat detail:** even with multiple MuteAd sources, only **one** Rust filter engine runs in memory. *(Settings saved at `%APPDATA%\obs-studio\plugin_config\mutead\filter-settings.json`.)*

- **`Block ads and trackers`** — master ON/OFF switch.
- **`filterslists-KO` variant** *(choose one)*: **Unified (recommended, default ON)** — Korean filters plus major global sites such as YouTube · **Standard** — Korean sites only · **Classic**
- **`EasyList` (default ON)** — classic global ad filter list.
- **`EasyPrivacy` (default ON)** — blocks tracking scripts and analytics beacons.
- **`uBlock Filters / Badware` (optional)** — extra protection against malicious/shady sites.
- **`Block pop-ups`** — stops surprise popup windows mid-stream.
- **`Hide ad elements with cosmetic CSS` (default ON)** — collapses empty spaces left behind by blocked ads.
- **`Additional filter list URLs` · `Custom filter rules` · `Whitelisted sites`** — add your own lists/rules, or exempt a site that breaks.
- **`Update filters now` / `Filter list status`** — refreshes automatically **shortly after startup + every 6 hours**, or anytime on demand.
- **`Blocked requests`** — live count of ads and trackers MuteAd quietly stopped. *(Strangely satisfying to watch!)*

### 3. ⌨️ Interaction & CJK/Korean IME — *typing actually works*
- **`Open Interact Window (IME)`** — opens a **native Windows Win32 popup**!
  - OBS's built-in Qt Interact window can't reliably relay CJK/Korean IME composition. This native popup lets Hangul/CJK switching and composition work normally for logins, search, and chat.
  - Log in once in the default environment and it carries over to every other default MuteAd source.

### 4. 😴 Smart Auto-Suspend — *takes a nap when you're not looking*
- **`Auto` (recommended)** — when a source is hidden, if **audio or WebSocket/EventSource** is still active, MuteAd pauses only capture and drops memory target to `Low` (connections stay alive!). Otherwise it calls `TrySuspend()` and wakes back up via `Resume()` **without reloading**.
- **`Always sleep fully`** — always suspend when hidden for maximum CPU/RAM savings.
- **`Never sleep`** — keep running normally even while hidden.

### 5. 🔊 Automatic Audio & Optional Isolation — *no echo by default*
- **Default mode (unchecked)** — even with multiple MuteAd sources, MuteAd detects which one is actually playing sound and routes **only one representative source** to OBS's audio mixer *(no double/triple echo!)*.
- **`Use isolated audio (separate volume)`** — need a dedicated volume slider for one source? Check this single box at the bottom of its properties.

---

## 💬 Honest Developer Notes & "Things I Couldn't Magically Fix"

Instead of pretending everything is magic, here are the real engineering trade-offs:

1. **WebView2 is closed-source.**
   - All sources sharing one `UserDataFolder` share a **single `Audio Service`**—even with multi-profile.
   - Separating *every* source by default would double memory usage and force logins everywhere. So MuteAd defaults to **shared environment + single auto-elected audio output**, and gives you **one checkbox** (`Use isolated audio`) when you genuinely need separate volume bars. No fragile DLL hooking or virtual audio cables!

2. **OBS's built-in Qt Interact window has structural CJK IME limits.**
   - Rather than fighting Qt endlessly, MuteAd supports **Track A** (built-in Interact compatibility) and **Track B** (native Win32 popup window for proper IME). One extra click, way better typing.

3. **No password saving or auto-login—on purpose.**
   - Isolated-audio sources use a fresh profile, so you'll need to log in again there. Storing user passwords inside an open-source OBS plugin is a security line I refuse to cross.

4. **Public WGC APIs don't expose true zero-copy.**
   - Frame-pool surfaces can't be opened directly as shared textures, so MuteAd uses **zero CPU copies + one GPU `CopyResource`**, reusing each ring-slot texture after opening it once.

5. **I still gave it everything I had—and about AI tools, honestly:**
   - I'm more of a *"spot the problem → design the fix → verify every detail"* creator than someone who memorizes every C++/Rust API by heart.
   - I openly used **AI coding tools** for implementation, refactoring, and debugging—while personally owning **① the core design & feature choices, ② security boundaries (no password saving, no bundled filter lists), ③ GitHub Actions CI & Rust tests (25/25), and ④ fixing 11 real bugs found during code review.**
   - Standard **Direct3D 11 + WGC** with **zero vendor-specific code** means **NVIDIA GeForce, AMD Radeon, and Intel Iris Xe / Arc** all work! *(The real-machine OBS load test was done on an Intel Iris Xe laptop; Windows binaries were built via GitHub Actions cloud CI.)*

---

## 💻 Requirements

- **OS:** Windows 10 (22H2+) / Windows 11 (64-bit)
- **GPU:** Any Direct3D 11 + WGC GPU (**NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc** — no vendor lock-in)
- **OBS Studio:** **33.x** (64-bit — `33.0.x` and `33.1.x` both supported)
- **Runtime:** [Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) *(already preinstalled on Windows 11 and modern Windows 10)*

---

## 📦 How to Install (Beginner-Friendly)

### ⚠️ Important: Legacy Plugin Folder Deprecation (`OBS 34.0`)

Older guides tell you to drop plugins into **`C:\Program Files\obs-studio\obs-plugins\64bit\`**.
Per OBS's official policy ([*Legacy Plugin Developer Info*](https://obsproject.com/kb/legacy-plugin-developer-info), 2026-09-21), **starting with `OBS 34.0`, legacy paths are no longer supported:**

| Type | Path | Status |
| --- | --- | --- |
| **Legacy (being discontinued)** | `C:\Program Files\obs-studio\obs-plugins\64bit\`<br>`C:\Program Files\obs-studio\data\obs-plugins\<name>\` | ❌ **No longer loaded in `OBS 34.0`+** |
| **New official path ✅** | **`C:\ProgramData\obs-studio\plugins\mutead\`** | ✅ **Supported in OBS 33.x and ready for OBS 34+** |

### Step 1 — Pick one installation method (just ONE of the two!)

#### ✅ Option 1 · Easy installer (recommended — just double-click!)

1. Open the **[Releases page](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)** and download **`MuteAd-windows-x64-setup.exe`** from the latest release's **Assets**. *(The installer ships with upcoming releases; if it is not listed yet, use Option 2 below.)*
2. **Double-click** the downloaded `.exe` and follow the wizard — it installs straight to OBS's official plugin path, **`C:\ProgramData\obs-studio\plugins\mutead\`** *(OBS 33.x · 34.0+ ready)*.
3. **Heads-up:** the installer is not code-signed yet, so Windows **SmartScreen** may show a blue *"Windows protected your PC"* prompt. It is the official MuteAd release — click **More info → Run anyway**.
4. When the wizard finishes, restart OBS and follow **Step 3** below. 🎉
   - If OBS Studio is running, the wizard kindly asks you to close it and offers **Retry / Cancel**.
   - To remove it later, open **Settings → Apps → Installed apps** and uninstall **`MuteAd Browser (Ad-Block)`**. Your OBS settings (`%APPDATA%\obs-studio\plugin_config\mutead\`) and filter cache (`%LocalAppData%\MuteAd\`) stay safe.

#### 📦 Option 2 · Manual install (`MuteAd-windows-x64.zip`)
1. **[⬇️ Download the latest `MuteAd-windows-x64.zip`](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)** *(want release notes or an older version? Check the [Releases page](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)!)*
2. Inside, you'll find **`obs-studio` → `plugins` → `mutead`**. That whole **`mutead`** folder is what you copy!

### Step 2 — Put it in the right place (Option 2 — pick ONE)

#### ① Installed OBS *(recommended for Option 2)*
1. **Close OBS completely.**
2. Press **`Win` + `R`**, paste the path below, and press **Enter** *(this opens `ProgramData` even though it's normally hidden!)*:
   ```text
   C:\ProgramData\obs-studio\plugins
   ```
   - *(If Windows says it can't find the folder, open `C:\ProgramData\obs-studio` first and create a new folder named `plugins`.)*
3. Drag the **`mutead`** folder into `plugins` (click **Continue** if asked for admin permission).
4. Check that it looks **exactly** like this *(not `plugins\mutead\mutead\mutead.dll`!)*:
   ```text
   C:\ProgramData\obs-studio\plugins\mutead\
   ├── mutead.dll
   ├── bin\64bit\mutead.dll
   ├── data\locale\en-US.ini
   ├── data\locale\ko-KR.ini
   ├── LICENSE
   ├── THIRD_PARTY_NOTICES.md
   └── README.md
   ```

#### ② Portable OBS
Extract directly into your `obs-studio` folder so `mutead.dll` sits at `obs-studio\plugins\mutead\mutead.dll`.

#### ③ Custom path (`OBS_PLUGINS_PATH`)
Extract anywhere (e.g., `C:\MuteAd\plugins\mutead\mutead.dll`), open **PowerShell**, and run:
```powershell
setx OBS_PLUGINS_PATH C:\MuteAd\plugins
```

### Step 3 — Add it in OBS
1. Restart **OBS Studio**.
2. Click **`+`** under **Sources** → **`MuteAd Browser (Ad-Block)`** *(Korean UI: `MuteAd 브라우저 (광고 차단)`)*.
3. Enter your **URL** and you're good to go! 🎉

---

## ❓ FAQ

**Is it really free?**
Yes—100% free and open-source (`BlueOak-1.0.0`).

**A site looks broken.**
A filter rule might be too aggressive. Add the domain to **Whitelisted sites**, or temporarily toggle off **Hide ad elements with cosmetic CSS** / **Block ads and trackers**.

**Typing Korean/CJK or logging in acts weird.**
Use the **`Open Interact Window (IME)`** button inside the source's properties instead of OBS's built-in Interact window.

**Enabling `Use isolated audio` signed me out.**
Expected! Audio isolation requires a separate WebView2 `UserDataFolder`, so that source starts with a fresh profile.

**Does it work on NVIDIA or AMD GPUs?**
Yes! There is zero vendor-specific code—standard **Direct3D 11 + WGC** works on **NVIDIA GeForce, AMD Radeon, and Intel Iris Xe / Arc**. *(If you're on a dual-GPU laptop and see a black screen, match OBS and WebView2 to the same GPU in Windows Graphics Settings.)*

**It doesn't show up under `+` in OBS.**
Double-check the folder depth: **`...\plugins\mutead\mutead.dll`** (not nested twice), and confirm the **WebView2 Evergreen Runtime** is installed.

**Will it keep working after future OBS updates?**
OBS allows plugins built with older SDKs to load on newer OBS versions (only rejecting plugins compiled with a *newer* `major.minor` SDK). MuteAd targets **OBS 33.0.3 SDK** (compatible with both `33.0.x` and `33.1.x`), and installing under `ProgramData\obs-studio\plugins\` prepares you for **`OBS 34.0`**.

---

## ⚡ Performance (Measured)

| Metric | Before | After | Notes |
| --- | --- | --- | --- |
| Filter startup | **80.1 ms** (`.txt` parse) | **6.1 ms** (binary snapshot restore) | **~13× faster** *(Linux x86_64 release benchmark, 3 default lists, ~150,366 lines, median of 5, snapshot 7,085,336 B)* |
| `mutead.dll` size | 3,417,600 B | 3,540,992 B | Windows x64 Release CI *(includes cache FFI, audio isolation, and stability fixes)* |
| Rust unit tests | 20 / 20 | **25 / 25** | `cargo test --workspace --locked` |

---

## 🔨 Build from Source

Requires: Visual Studio 2022 C++ Build Tools, CMake 3.28+, Rust stable (`x86_64-pc-windows-msvc`), and internet access.

```powershell
# 1) Rust tests + FFI header check
cargo test --workspace --locked

# 2) OBS Studio 33.0.3 SDK (same as CI)
cmake -S <obs-src> -B <obs-build> -G "Visual Studio 17 2022" -A x64 ^
  -DOBS_CMAKE_VERSION:STRING=3.0.0 -DENABLE_CORE_MODULES=OFF -DENABLE_PLUGINS=OFF ^
  -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF -DENABLE_HEVC=OFF ^
  -DBUILD_TESTS=OFF -DENABLE_UNIT_TESTS=OFF -DENABLE_TEST_INPUT=OFF
cmake --build <obs-build> --config Release --target libobs obs-frontend-api --parallel
cmake --install <obs-build> --config Release --component Development --prefix C:\obs\prefix

# 3) Build & stage MuteAd
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  "-DCMAKE_PREFIX_PATH=C:\obs\prefix;<obs-src>\.deps\obs-deps-2026-10-23-x64;<obs-src>\.deps\obs-deps-qt6-2026-10-23-x64"
cmake --build build --config Release --parallel
cmake --install build --config Release --prefix staging
```

Every push triggers `.github/workflows/build-windows.yml` to test, build, and upload the `MuteAd-windows-x64` artifact (a single clean `MuteAd-windows-x64.zip`). GitHub Releases are published manually from the Releases page.

---

## 📜 Sources, Licenses & Heartfelt Thanks

> **MuteAd license:** **[Blue Oak Model License 1.0.0 (BlueOak-1.0.0)](LICENSE)** (`Copyright (c) 2026 Bitgaram`)
>
> MuteAd does **not** copy, fork, or derive from GPL OBS source code (`obs-browser`, `obs-plugintemplate`, etc.). It is written independently against the public `libobs` plugin API.

> [!NOTE]
> **License Notes & Maker's Wish**
> - **Legal terms:** The unmodified [LICENSE](LICENSE) (`BlueOak-1.0.0`) governs this project. You are free to use, modify, and redistribute it (including privately), with explicit patent protection and a **30-day excuse clause** for missed notices.
> - **Why I switched:** I started with `0BSD` like my other small tools, but after realizing how much time, trial and error, and hard work went into `MuteAd`, I wanted attribution and that effort to be gently respected. Even so, I didn't want to lock it behind a heavy license, so I chose the plain-language, forgiving **`BlueOak-1.0.0`**.
>
> **Beyond the license itself, I'd warmly appreciate three small favors:**
> 1. **Please keep the license notice with copies.** When sharing or redistributing the code, include the `LICENSE` text or a link to `https://blueoakcouncil.org/license/1.0.0`. If it's ever missed by mistake, adding it within **30 days** makes everything completely fine!
> 2. **Please put it to good use.** Using `MuteAd` in ways that genuinely help streamers, viewers, or developers—making things a little better—means the world to me.
> 3. **Please feel free to share improvements or test reports.** You're also more than welcome to fork it, improve it, and make it your own! Totally optional, of course, but bug fixes, ideas, or OBS stats from other GPUs (NVIDIA/AMD, Windows 10/11) are always welcome in [Issues](https://github.com/Bitgaram-vtuber/obs-mutead-browser/issues)!

### Open-Source & SDK Dependencies

| Component | Version | License | Purpose |
| --- | --- | --- | --- |
| **[OBS Studio (`libobs`)](https://github.com/obsproject/obs-studio)** | 33.x | GPL-2.0-or-later | Public plugin API headers & import library |
| **[Microsoft Edge WebView2 SDK](https://developer.microsoft.com/microsoft-edge/webview2/)** | 1.0.4443.33 | Microsoft Software License Terms | Embeds system WebView2 *(fetched at build time, not committed)* |
| **[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** | System-installed | Microsoft Software License Terms | Windows rendering engine *(not bundled)* |
| **[`brave/adblock-rust`](https://github.com/brave/adblock-rust)** (`adblock`) | 0.14.0 | MPL-2.0 | Network & cosmetic ad-blocking engine |
| **[`arc-swap`](https://github.com/vorner/arc-swap)** | 1.7 | MIT OR Apache-2.0 | Lock-free atomic snapshot swap for the global filter engine |
| **[`serde` / `serde_json`](https://github.com/serde-rs/json)** | 1.x | MIT OR Apache-2.0 | JSON config and FFI struct serialization |
| **[`cbindgen`](https://github.com/mozilla/cbindgen)** *(build tool only)* | 0.29.4 | MPL-2.0 | Generates `crates/mutead-filter-ffi/include/mutead_filter.h` |
| **[Inno Setup](https://jrsoftware.org/isinfo.php)** *(build tool only)* | 7.1.1 | Inno Setup License | Builds the optional `MuteAd-windows-x64-setup.exe` easy installer |
| Transitive Rust crates | locked in `Cargo.lock` | Respective licenses | Linked statically into `mutead_filter_ffi.lib` |

### Runtime Filter List Sources *(never bundled)*

MuteAd does **not** bundle or redistribute filter lists. They are downloaded at runtime from their official upstream URLs and cached under `%LocalAppData%\MuteAd\filter-cache\`, remaining under their own licenses and terms:

| List | Default | Upstream | URL |
| --- | --- | --- | --- |
| **filterslists-KO Unified** | ON (default) | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` |
| **filterslists-KO Standard** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` |
| **filterslists-KO Classic** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` |
| **EasyList** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easylist.txt` |
| **EasyPrivacy** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easyprivacy.txt` |
| **uBlock Filters / Badware** | OFF | [uBlock Origin (`uAssets`)](https://github.com/uBlockOrigin/uAssets) | `https://ublockorigin.github.io/uAssets/filters/badware.txt` |

*(Unified, Standard and Classic are mutually exclusive choices. The default is **Unified**, which per the [official docs](https://github.com/FilteringDev/filterslists-KO) adds countermeasures for major global sites such as YouTube on top of the Standard rules. For offline first launches, only a tiny self-authored fallback list in `crates/mutead-filter-core/src/scripts.rs` is used.)*

### Heartfelt Thanks 🙏

- **OBS Project & contributors** — thank you for keeping a free, open streaming platform alive for creators everywhere.
- **Brave (`adblock-rust`) team & contributors** — thank you for sharing such a fast, reliable Rust filtering engine.
- **`@filteringdev/filterslists-ko` maintainers & contributors** — thank you for keeping Korean web filtering sharp and up to date.
- **EasyList & EasyPrivacy authors & contributors** — thank you for years of making the web cleaner and safer.
- **uBlock Origin (`uAssets`) maintainers & contributors** — thank you for protecting users from malicious and shady domains.
- **`arc-swap`, `serde`, `serde_json`, `cbindgen`, and the Rust ecosystem** — thank you for rock-solid building blocks.
- **Jordan Russell & Martijn Laan (Inno Setup)** — thank you for a free, polished installer builder that lets MuteAd install with just a few clicks.
- **Microsoft Edge WebView2, DirectComposition, WGC & WASAPI teams** — thank you for platform APIs that made a lightweight design possible without bundling Chromium.
- **GitHub & GitHub Actions** — thank you for running Windows x64 builds and tests on every push.
- **Every streamer and user who tries MuteAd** — thank you for every bug report, idea, kind word, or star!

### Reference & Trademarks

- **Public discussion referenced:** [OBS Official Forum — Adblock on Browser Source (2016–2022)](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/)
- **Trademarks:** OBS Studio, Microsoft Edge, and WebView2 are trademarks of their respective owners. This project is not affiliated with or endorsed by the OBS Project or Microsoft.

Docs: [ARCHITECTURE.md](ARCHITECTURE.md) · [TEST_PLAN.md](TEST_PLAN.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) · [LICENSE](LICENSE) · [한국어 README](README.md)
