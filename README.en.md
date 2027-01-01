# 🔇 MuteAd — An Ad-Blocking Browser Source for OBS Studio

> **"No more surprise ads popping up right on stream."**
>
> A free, open-source OBS Studio 33.x plugin powered by Windows' built-in **Microsoft Edge WebView2** and Rust **`adblock-rust`** —
> blocking ads and trackers before they load, handling YouTube and Chzzk smoothly, supporting native input, and automatically sleeping when hidden.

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

[한국어](README.md) | **English**

**⬇️ [Download Installer (`MuteAd-windows-x64-setup.exe`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)** · [Portable Archive (`MuteAd-windows-x64.zip`)](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip) · [Release Notes](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)

[Why MuteAd?](#-why-mutead) · [Comparison](#-how-does-it-compare) · [Features](#-features) · [Recommended Filters](#-recommended-filter-lists) · [Install](#-installation) · [Security Scans](#-security-scans--full-transparency) · [Backup & Restore](#-backup-restore--moving-to-a-new-pc-5-seconds) · [FAQ](#-faq) · [Credits & License](#-credits--license)

---

## 💡 Why MuteAd?

OBS Studio's built-in Browser Source is great — until an ad suddenly hijacks your stream and you remember you can't install browser extensions inside it.

This has been requested on the [OBS Forum](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/) since **2016**, yet there still wasn't a lightweight, general-purpose ad-blocking browser source plugin for OBS. So **MuteAd** was built from scratch: **quietly mute ads before they ever appear on stream.**

---

## 📊 How Does It Compare?

| Approach | Pros | Cons | **MuteAd v1.2.0** |
| --- | --- | --- | --- |
| **Built-in OBS Browser Source** | Included by default | No ad-block extensions → ads show right on stream | ✅ Blocks ads via network, scriptlets, `$redirect` & userscripts |
| **Chrome / Edge Window Capture** | Uses existing extensions | Window must stay open; messy transparency & layout | ✅ Native OBS source with transparency, smart sleep & URL control |
| **YouTube-only embed tools** | Simple for YouTube | Doesn't cover general websites or other platforms | ✅ Works across general sites, YouTube, Chzzk & more |
| **Curtain / overlay hiders** | Hides ads while visible | The ad still loads and plays underneath | ✅ Stops ads **before** they load |

---

## 🧩 Features

Since **`v1.0.0`**, global ad-blocking settings live in a dedicated **`Tools → MuteAd Settings...`** dialog, so you can manage every source from one clean place!

### 1. 🛠️ Dedicated Settings Dialog (`Tools → MuteAd Settings...`)
- **One shared engine across all sources** — keeps memory low no matter how many sources you add. *(Saved to `%APPDATA%\obs-studio\plugin_config\mutead\filter-settings.json`.)*
- **Master toggle** — turn ad & tracker blocking ON/OFF globally.
- **`filterslists-KO` variant** *(choose one)*: **Unified (default, recommended)** Korean + major global sites like YouTube · **Standard** Korean-focused balance · **Classic** conservative ruleset.
- **`EasyList` (default ON)** · **`EasyPrivacy` (default ON)** · **`uBlock Filters / Badware` (optional)**.
- **`Use Chzzk ad-removal script (crackle)` (default ON)** — caches and injects [`FilteringDev/crackle`](https://github.com/FilteringDev/crackle) (`MPL-2.0`) via a lightweight `@match` userscript loader to neutralize Chzzk pre-roll and mid-roll ad schedules. *(Toggle it OFF anytime in Settings!)*
- **Popup blocking** · **Minimal cosmetic CSS hiding (default ON)**.
- **Custom filter URLs · custom rules · allowlisted sites** — pasting a full URL automatically extracts its domain, and changes apply immediately without restarting OBS.
- **Lightweight block stats** — **Total blocked · Today · Top 10 blocked domains**.
- **Quiet update notification banner (`v1.2.0`)** — silently checks the latest GitHub Release when you open Settings. If a newer version is available, a soft dark-theme banner appears with a button to open the release page and an **`×`** dismiss button. It also leaves a friendly note in the OBS log and on the **`Tools → MuteAd Settings... (Update available)`** menu label. *(No automatic download or self-modification!)*
- **Clear browser login & cookies (`Advanced` tab, `v1.2.0`)** — wipe only built-in browser logins and cookies while keeping **all your filters, rules, and block stats safe**. Protected by a **friendly 2-step dark confirmation dialog + safety checkbox** (`Cancel` / `Never mind` focused by default), and works even when **zero `MuteAd` sources** are currently open!
- **Manual update & folder access** — updates automatically at startup + every 6 hours, plus instant buttons to refresh or open your config/cache folders.

### 2. 🖥️ Per-Source Properties (`MuteAd Browser (Ad-Block)`)
With global filters moved to `Tools`, source properties stay clean and easy to read:
- **`URL` · `Width` · `Height` · `FPS Limit` · `Transparent Background` · `Custom CSS` · `Refresh`**
- **Blocked ad counter** — see how many ads and trackers were stopped.
- **`Interact (IME)`** — opens a native Win32 popup window with full IME support (great for Korean/Japanese/Chinese input and safe minimize handling).
  - **Handy shortcuts:** `F5` / `Ctrl+R` *(reload)* · **`Alt+←` / `Alt+→` or mouse side buttons** *(back / forward)*
- **`Current page` & `[Save this URL]` / `[Return to saved URL]`** — displays a compact middle-elided URL (**hover to view the full address** in a tooltip). The save/return buttons appear only after navigating away from your saved URL.
- **`Open Ad-Block Settings...`** — jumps straight to `Tools → MuteAd Settings...`.

### 3. 😴 Smart Sleep When Hidden
- **`Auto (recommended)`** — when hidden, keeps active audio, WebSocket, or EventSource connections alive while pausing capture; puts idle pages to sleep with `TrySuspend()` and resumes cleanly without reloading.
- **`Always Sleep`** — maximum CPU/RAM savings whenever hidden.
- **`Never Sleep`** — keeps pages running as normal while hidden.

### 4. 🔊 Smart Audio Routing & Isolated Audio
- **Default mode** — automatically detects the active audible source and routes only one representative feed to OBS's mixer to prevent duplicate echo.
- **Isolated Audio (separate volume control)** — enable on any specific source that needs its own dedicated volume slider.

---

## ⭐ Recommended Filter Lists

> **💡 Tailor it to your stream & region!**
> Out of the box, **`EasyList` + `EasyPrivacy` + `filterslists-KO Unified` (which also covers YouTube & Korean platforms like Chzzk/SOOP)** keep most sites clean right away.
> For **English / international streamers**, adding **`uBlock filters`** and **`Fanboy's Annoyance List`** below is a great next step — and you can turn off the Chzzk toggle anytime if you don't use Korean platforms!

### 1️⃣ Built-in Defaults

| List | Default | What it does |
| --- | --- | --- |
| **`EasyList`** | **ON** | The core global filter list for banner, popup, and video ads across the web. |
| **`EasyPrivacy`** | **ON** | Blocks hidden analytics and tracking scripts — lighter pages and better privacy. |
| **`filterslists-KO Unified`** | **ON** | Built-in Korean web & SOOP rules plus YouTube / global site coverage. *(If you never visit Korean sites, you can switch to Standard or turn it off and add `uBlock filters` instead!)* |
| **`crackle` (Chzzk script)** | **ON** | Optional `@match` userscript that only runs on **Naver Chzzk (`chzzk.naver.com`)** to remove pre-roll/mid-roll ads. Zero impact on other sites — toggle OFF anytime in Settings. |
| **`uBlock Filters / Badware`** | OFF | Blocks malware, phishing, and fake download sites — handy if you ever open viewer-submitted links. |

> **※ What are Chzzk, SOOP & `filterslists-KO`? (Quick guide for international users)**
> - **Chzzk (`chzzk.naver.com`)** is **Naver's live-streaming platform** (widely used in South Korea after Twitch closed its Korean service). `crackle` only runs on `chzzk.naver.com` and has zero effect on YouTube, Twitch, or any other website — toggle **`Use Chzzk ad-removal script (crackle)`** OFF anytime in `Tools → MuteAd Settings...` if you don't use it.
> - **SOOP (`sooplive.com`, formerly AfreecaTV)** is another major Korean live-streaming platform. Its ad and anti-adblock rules are already covered by `filterslists-KO Unified`.
> - **`filterslists-KO` variants:** **Unified** *(default)* = Korean web/streaming + major global sites like YouTube · **Standard** = Korean web only *(slightly lighter)* · **Classic** = conservative legacy ruleset *(fallback if a Korean site ever breaks)*.
> - **Why Korean lists are included by default:** MuteAd is made by a Korean developer/streamer, so Korean platform support ships ready out of the box — while staying lightweight and friendly for English and international streamers too!

---

### 2️⃣ Optional External Filters (Global & Regional Picks)

> [!TIP]
> **🎯 Quick 1-Second Combos**
> - **English / Global streamers (recommended):** Defaults + **`uBlock filters`** + **`Fanboy's Annoyance List`**
> - **Privacy-first link sharing:** Add **`Legitimate URL Shortener`**
> - **Regional sites (EU / JP / CN):** Pick only the region you actually visit below!

Paste any URL below (one per line) into **`Tools → MuteAd Settings...` → Custom Filter List URLs**, then click **Save**!

---

#### 🍪 1. Cookie Banners & Annoying Popups *(pick **one** of the two!)*

| ⭐ **Fanboy's Annoyance List** `Light · Recommended` |
| --- |
| **What it blocks:** Cookie consent banners, newsletter popups, chat widgets, and floating banners. |
| **Who it's for:** Streamers who frequently open international news, wikis, or reference sites. |
| **When to add it:** Add this when *"Accept Cookies"* or *"Subscribe"* popups keep covering your browser source. *(If you mostly use Korean sites, you can skip it!)* |

```text
https://secure.fanboy.co.nz/fanboy-annoyance.txt
```

| 🧹 **AdGuard Annoyances** `Stronger` |
| --- |
| **What it blocks:** Cookie notices, app-install prompts, mobile banners, social buttons, and notification popups. |
| **Who it's for:** Streamers who want even fewer popups than Fanboy removes. |
| **When to add it:** Use this **instead of Fanboy** if *"Open in App"* or floating prompts still slip through. *(Overlaps with Fanboy — keep just one!)* |

```text
https://filters.adtidy.org/extension/ublock/filters/14.txt
```

---

#### 🛡️ 2. Extra Ad-Blocking Power

| ⭐ **uBlock filters** `Top Upgrade` |
| --- |
| **What it blocks:** Newer video/pop-under ads and anti-adblock bypass rules that EasyList hasn't caught yet. |
| **Who it's for:** Anyone who occasionally sees ads or *"Disable your ad blocker"* dialogs on YouTube or international sites. |
| **When to add it:** Start here if an ad ever slips past the defaults — if everything already looks clean, you don't need to add it! |

```text
https://ublockorigin.github.io/uAssets/filters/filters.txt
```

| 🌍 **AdGuard Base** `Secondary Backup` |
| --- |
| **What it blocks:** Global banner, text, and video ads not already covered by EasyList. |
| **Who it's for:** Users who want maximum backup coverage across international sites. |
| **When to add it:** Only add if international banners still show up even with `uBlock filters` enabled — otherwise most rules overlap and can be skipped! |

```text
https://filters.adtidy.org/extension/ublock/filters/2.txt
```

---

#### 🔗 3. Cleaner Links (Remove Tracking Tags)

| 🔗 **Legitimate URL Shortener** `Privacy` |
| --- |
| **What it blocks:** Strips tracking query parameters like `utm_source` and `fbclid` from URLs. |
| **Who it's for:** Streamers who frequently show or share clean links on screen. |
| **When to add it:** Add it if you want tidier URLs and less tracking metadata — totally optional if you only care about blocking visual ads. |

```text
https://raw.githubusercontent.com/DandelionSprout/adfilt/master/LegitimateURLShortener.txt
```

---

#### 🌍 4. Regional Lists *(only if you visit those sites!)*

| 🇩🇪 **EasyList Germany** `German` |
| --- |
| **What it blocks:** Ads on German-language news, tech, and community sites. |
| **When to add it:** Add it if you visit German sites on stream — skip otherwise! |

```text
https://easylist.to/easylistgermany/easylistgermany.txt
```

| 🇫🇷 **Liste FR** `French` |
| --- |
| **What it blocks:** Ads on French-language websites and news portals. |
| **When to add it:** Add it if you visit French sites on stream — skip otherwise! |

```text
https://easylist-downloads.adblockplus.org/liste_fr.txt
```

| 🇯🇵 **AdGuard Japanese** `Japanese` |
| --- |
| **What it blocks:** Ads on Japanese news, wikis, guides, communities, and video sites. |
| **When to add it:** Add it when Japanese ads show up on Japanese pages — if you don't visit them, feel free to skip! |

```text
https://filters.adtidy.org/extension/ublock/filters/7.txt
```

| 🇨🇳 **EasyList China** `Chinese` |
| --- |
| **What it blocks:** Banner and popup ads on Chinese-language sites and communities. |
| **When to add it:** Add it when Chinese banner ads appear on Chinese pages — skip otherwise! |

```text
https://easylist-downloads.adblockplus.org/easylistchina.txt
```

> [!NOTE]
> **💛 Adjust comfortably to match your setup!**
> There's no strict right number of filter lists — start with the defaults and add what fits the sites you actually use.
>
> That said, stacking too many overlapping lists can use extra memory or occasionally hide a legitimate button or layout element. If a page ever looks off, just remove the last URL you added or add that site to your **Allowlist** and it will go right back to normal.
>
> **✨ Built in since `v1.1.0`:** Open the **`Filter Store` tab** inside `Tools → MuteAd Settings...` to browse cards and install lists with a single click — no copy-pasting URLs!

---

## 📦 Installation

### Requirements
- **Windows 10 (22H2+) / Windows 11 (64-bit)**
- **GPU:** Any Direct3D 11 + WGC GPU (**NVIDIA GeForce · AMD Radeon · Intel Iris Xe / Arc**)
- **OBS Studio 33.x** (64-bit — `33.0.x` and `33.1.x`)
- **[Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** *(pre-installed on Windows 11 and most Windows 10 PCs; if missing, MuteAd guides you to the official download page.)*

### ⚠️ Use the Official `ProgramData` Path (`OBS 34.0+`)
Per OBS's [Legacy Plugin Developer Info](https://obsproject.com/kb/legacy-plugin-developer-info), **`OBS 34.0` drops the legacy `C:\Program Files\obs-studio\obs-plugins\64bit\` path**. MuteAd installs to the official **`C:\ProgramData\obs-studio\plugins\mutead\`** location.

> [!TIP]
> **Seeing a browser "dangerous file" or Windows SmartScreen warning?**
> MuteAd is a free open-source plugin without a paid code-signing certificate, so browsers (Chrome, Edge, Thorium) or Windows may show a caution prompt for newly released builds with low download history.
> - All source code is **100% public** here and built transparently via **GitHub Actions**.
> - In your browser, press **`Ctrl + J`** → click **`⋮` / `>`** → choose **`Keep dangerous file`**.
> - On Windows SmartScreen, click **`More info` → `Run anyway`**.

### Option A · Installer (Recommended)
1. Download **[⬇️ `MuteAd-windows-x64-setup.exe` directly](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64-setup.exe)** *(or browse release notes on the [Releases page](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest)).*
2. Run it — it installs automatically to **`C:\ProgramData\obs-studio\plugins\mutead\`** and gently prompts you if OBS is still running.
3. Since the installer is unsigned, Windows **SmartScreen** may show a blue prompt — click **More info → Run anyway**.
4. To uninstall later, use **Windows Settings → Apps → Installed apps → `MuteAd`** *(with an option to also remove saved settings and caches).*

### Option B · Portable ZIP
1. Download **[`MuteAd-windows-x64.zip`](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/MuteAd-windows-x64.zip)**.
2. Copy the extracted **`mutead`** folder into:
   - **Standard OBS:** `C:\ProgramData\obs-studio\plugins\mutead\` *(press `Win + R` to open the folder)*
   - **Portable OBS:** `obs-studio\plugins\mutead\`
   - **Custom path:** `setx OBS_PLUGINS_PATH C:\MuteAd\plugins`
3. Verify the layout:
   ```text
   ...\plugins\mutead\
   ├── mutead.dll
   ├── bin\64bit\mutead.dll
   ├── data\locale\ko-KR.ini
   ├── data\locale\en-US.ini
   ├── LICENSE
   ├── THIRD_PARTY_NOTICES.md
   └── README.md
   ```
4. Restart OBS and add **`+` → `MuteAd Browser (Ad-Block)`**. Manage filters, exceptions, stats, and the Chzzk toggle from **`Tools → MuteAd Settings...`**.
5. **To uninstall later (optional):** No digging through folders — download **[⬇️ `Uninstall-MuteAd.bat` directly](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest/download/Uninstall-MuteAd.bat)** for a guided EN/KO plugin-only or full clean removal. *(All assets are on the [Releases page](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest).)*

---

## 🛡️ Security Scans & Full Transparency

Every scan result and screenshot for **`v1.2.0`** is shared transparently below so you can verify the files yourself before running them.

- **Installer (`MuteAd-windows-x64-setup.exe`)**
  - **VirusTotal:** https://www.virustotal.com/gui/file/f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe
    *(Flagged only by 1 AI-based engine, **`SecureAge`** — a very common false positive for unsigned `Inno Setup` installers; a review request has already been submitted.)*

    ![MuteAd v1.2.0 setup.exe VirusTotal scan result](docs/mutead-v1.2.0-setup-virustotal.png)

  - **Hybrid Analysis (Sandbox Behavior Check):** https://hybrid-analysis.com/sample/f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe
    *(`MetaDefender`: **0 / 23 Clean!** Score `35/100` reflects normal installer behavior such as checking if `obs64.exe` is running and copying plugin files to `%ProgramData%`.)*

    ![MuteAd v1.2.0 setup.exe Hybrid Analysis scan result](docs/mutead-v1.2.0-setup-hybrid-analysis.png)

- **Portable Archive (`MuteAd-windows-x64.zip`)**
  - **VirusTotal:** https://www.virustotal.com/gui/file/705d0bfcb2196c5e69081247d532ac6dc69f31354925528e468cda6fa8c240b9

    ![MuteAd v1.2.0 zip VirusTotal scan result](docs/mutead-v1.2.0-zip-virustotal.png)

<details>
<summary>🔍 Technical Verification Details (`v1.2.0` CI Build Run & `SHA-256`)</summary>

- **Public CI build run (`68b676c`):** https://github.com/Bitgaram-vtuber/obs-mutead-browser/actions/runs/53195217364
- **`MuteAd-windows-x64-setup.exe` SHA-256:** `f26a9af1ce982a31f6e88071c73efc21eb2e8a92668cf5ff6e358abd537903fe`
- **`MuteAd-windows-x64.zip` SHA-256:** `705d0bfcb2196c5e69081247d532ac6dc69f31354925528e468cda6fa8c240b9`
</details>

---

## 💾 Backup, Restore & Moving to a New PC (5 Seconds!)

Want to keep your exact filters, rules, allowlist, and block stats when moving to a new PC or reinstalling OBS? No extra buttons needed — just copy one small folder!

### 🗂️ **What's Inside the Folder? (File by File)**
Inside `%APPDATA%\obs-studio\plugin_config\mutead\`:

| File | What It Stores | Back Up? |
| :--- | :--- | :---: |
| **`filter-settings.json`** | Enabled filters, `crackle` toggle, Filter Store installs, custom rules, allowlist | **✅ Yes!** |
| **`filter-stats.json`** | Total blocked count, today's count, Top 10 blocked domains | Optional |
| **`catalog-cache.json`** | Temporary Filter Store catalog cache *(auto-redownloaded anytime)* | No |

> *(Note: **`%LOCALAPPDATA%\MuteAd\`** holds `filter-cache\` (cached filter lists & compiled `engine-*.bin`) and `WebView2\` (browser cache & login cookies). These are recreated automatically, so you normally don't need to back them up.)*

### 📤 **1. How to Back Up**
1. Open **`Tools → MuteAd Settings...`** in OBS.
2. Click **`Open folder`** at the bottom right.
   - *(Or press `Win + R` and enter `%APPDATA%\obs-studio\plugin_config\mutead`.)*
3. Copy **`filter-settings.json`** (and **`filter-stats.json`** if you want to keep your block history) to your Desktop, USB drive, external drive, or cloud storage. Done!

### 📥 **2. How to Restore**
1. **Close OBS Studio completely first.** *(Otherwise your changes may not apply or may be overwritten.)*
2. Open `%APPDATA%\obs-studio\plugin_config\mutead`. *(If it doesn't exist yet, open OBS with MuteAd once and close it.)*
3. Paste your backed-up files into that folder and overwrite when asked.
4. Reopen OBS — all your filters, rules, and stats are right back where you left them! 🎉

> [!NOTE]
> When simply **updating with the installer (`MuteAd-windows-x64-setup.exe`)**, you don't even need to back up first — just close OBS and run the new installer, and everything is kept automatically.
> *(Note: `%LOCALAPPDATA%\MuteAd\WebView2` only stores browser cache and login cookies, so backing up `plugin_config\mutead` is usually all you need.)*

---

## 💬 Honest Developer Notes

1. **WebView2 is closed-source.** Sharing one `UserDataFolder` always spawns a single `Audio Service`, so MuteAd defaults to shared profiles + smart single-feed audio routing, with a one-click **Isolated Audio** checkbox whenever you want a separate volume bar.
2. **OBS's built-in Qt Interact window struggles with CJK IMEs.** MuteAd keeps compatibility while adding a native Win32 **`Interact (IME)`** window.
3. **No saved passwords / auto-login by design.** Storing user credentials inside an open-source streaming plugin wasn't a security line worth crossing.
4. **GPU capture uses `CreateFromVisual` (WGC).** Zero CPU copies and a single GPU `CopyResource` pass into reusable ring textures.
5. **Real-device tested through `v1.0.0`.** Testing on OBS 33.0.3 caught and fixed blank/black capture (`LWA_ALPHA` → `CreateFromVisual`), minimize-to-`1×1` resizing, WASAPI `FtmBase` activation, config folder creation (`os_mkdirs`), `.ini` quoting truncation, scriptlet (`##+js`) / `$redirect` / `sub_frame` / Service Worker ad leaks, popup input handling, and Chzzk pre-roll/mid-roll ads (`crackle` loader).
   AI coding tools helped with implementation and debugging, while core design, security boundaries, CI/unit tests, and real OBS log verification were directed and reviewed directly.

---

## ❓ FAQ

**Q. Is it completely free?**
Yes! Free and open source under **`BlueOak-1.0.0 OR GPL-2.0-or-later`**.

**Q. Does it block Chzzk ads?**
Yes — **`Use Chzzk ad-removal script (crackle)`** is ON by default under `Tools → MuteAd Settings...`. If Chzzk updates its player and something acts up temporarily, you can toggle it OFF anytime.

**Q. A website looks broken.**
Add that site's URL (or domain) to the **Allowlist** in `Tools → MuteAd Settings...`, or turn off any recently added custom filter URL.

**Q. Turning on Isolated Audio logged me out.**
Expected behavior — isolated audio uses a separate WebView2 `UserDataFolder` profile.

**Q. Does it work on NVIDIA and AMD GPUs?**
Yes! It uses standard **Direct3D 11 + WGC** with no vendor-specific code (NVIDIA GeForce, AMD Radeon, Intel Iris Xe / Arc). On dual-GPU laptops, make sure OBS and MuteAd run on the same GPU in Windows Graphics Settings.

---

## ⚡ Performance

| Metric | Before | After | Notes |
| --- | --- | --- | --- |
| Filter startup | **80.1 ms** (`.txt` parse) | **6.1 ms** (Linux) · **9 ms** (Windows) | **~13× faster** *(Linux x86_64 release median / real Windows OBS 33.0.3 log: `7,140,368 bytes` cache restore in `9 ms`)* |
| Rust unit tests | 20 / 20 | **All passing** | `cargo test --workspace --locked` *(Windows x64 CI)* |

> Check the [Releases page](https://github.com/Bitgaram-vtuber/obs-mutead-browser/releases/latest) for the latest installer and `mutead.dll` file sizes.

---

## 📜 Credits & License

> **MuteAd License (Dual-Licensed):** **`BlueOak-1.0.0 OR GPL-2.0-or-later`** (`Copyright (c) 2026 Bitgaram`)
> - **Standalone code & general use:** **[Blue Oak Model License 1.0.0 (BlueOak-1.0.0)](LICENSE)**
> - **OBS Studio (`libobs`) plugin linking & binary distribution:** **[GNU GPL v2.0 or later (GPL-2.0-or-later)](LICENSE-GPL-2.0-or-later)**
>
> *Kept **`BlueOak-1.0.0`** as the friendly, easy-to-read default, while also offering **`GPL-2.0-or-later`** to properly comply with OBS Studio (`libobs`, `GPL-2.0+`) licensing requirements.*
>
> Independently built against the public `libobs` plugin API — no GPL code from `obs-browser` or `obs-plugintemplate` was copied or forked.

> [!NOTE]
> **Three quick requests (beyond the legal license):**
> 1. **Keep attribution & license intact** — include `LICENSE`, `LICENSE-GPL-2.0-or-later`, or a link to `https://blueoakcouncil.org/license/1.0.0` when redistributing. Accidentally missed it? Just add it within **30 days** and we're completely good! *(under BlueOak-1.0.0)*
> 2. **Use it for good** — anything that genuinely helps streamers, viewers, or developers makes this worth it.
> 3. **Share feedback or improvements** — GPU test reports (NVIDIA/AMD/Win10–11) and ideas are always welcome in [Issues](https://github.com/Bitgaram-vtuber/obs-mutead-browser/issues)!

### Open Source & SDKs

| Component | Version | License | Purpose |
| --- | --- | --- | --- |
| **[OBS Studio (`libobs` · `obs-frontend-api`)](https://github.com/obsproject/obs-studio)** | 33.x | GPL-2.0-or-later | Public plugin & frontend menu API |
| **[Qt 6](https://www.qt.io/)** *(via OBS SDK)* | 6.x | LGPL-3.0 / GPL-3.0 | Dedicated settings dialog (`Tools → MuteAd Settings...`) UI |
| **[Microsoft Edge WebView2 SDK / Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)** | 1.0.4443.33 / system | Microsoft Software License Terms | Embedded system browser *(runtime not bundled)* |
| **[`brave/adblock-rust`](https://github.com/brave/adblock-rust)** | 0.14.0 | MPL-2.0 | Network, cosmetic & scriptlet ad-blocking engine |
| **[`arc-swap`](https://github.com/vorner/arc-swap)** | 1.7 | MIT OR Apache-2.0 | Lock-free engine snapshot swaps |
| **[`serde` / `serde_json`](https://github.com/serde-rs/json)** | 1.x | MIT OR Apache-2.0 | JSON config, stats & FFI serialization |
| **[`cbindgen`](https://github.com/mozilla/cbindgen)** *(build tool)* | 0.29.4 | MPL-2.0 | Generates `mutead_filter.h` |
| **[Inno Setup](https://jrsoftware.org/isinfo.php)** *(build tool)* | 7.1.1 | Inno Setup License | Windows `.exe` installer |

### Runtime-Fetched Lists & Scripts (Not Bundled)

MuteAd never bundles or redistributes these lists — it fetches them directly from their official sources at runtime and caches them locally under each project's original license:

| Item | Default | Source | Official URL |
| --- | --- | --- | --- |
| **filterslists-KO Unified** | ON | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` |
| **filterslists-KO Standard** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` |
| **filterslists-KO Classic** | OFF | [`@filteringdev/filterslists-ko`](https://www.npmjs.com/package/@filteringdev/filterslists-ko) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` |
| **crackle (Chzzk script)** | ON | [`FilteringDev/crackle`](https://github.com/FilteringDev/crackle) *(MPL-2.0)* | `https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js` |
| **EasyList** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easylist.txt` |
| **EasyPrivacy** | ON | [EasyList authors](https://easylist.to/) | `https://easylist.to/easylist/easyprivacy.txt` |
| **uBlock Filters / Badware** | OFF | [uBlock Origin (`uAssets`)](https://github.com/uBlockOrigin/uAssets) | `https://ublockorigin.github.io/uAssets/filters/badware.txt` |
| **uBlock Origin Filter Catalog (Store)** | Optional | [uBlock Origin (`assets.json`)](https://github.com/gorhill/uBlock) | `https://raw.githubusercontent.com/gorhill/uBlock/master/assets/assets.json` |
| **AdGuard Filter Catalog (Store)** | Optional | [AdGuard (`filters.json`)](https://github.com/AdguardTeam/AdguardFilters) | `https://filters.adtidy.org/extension/ublock/filters.json` |

### Thank You 🙏
- **OBS Project** — for building the heart of live streaming and keeping the public `libobs` & `obs-frontend-api` APIs open so plugins like `MuteAd` can exist.
- **Brave (`adblock-rust`)** — for open-sourcing a fast, reliable network, cosmetic & scriptlet ad-blocking engine.
- **FilteringDev (`filterslists-KO` & `crackle`)** — for maintaining the unified Korean filter list and the Chzzk ad-removal script.
- **EasyList / EasyPrivacy** — for decades of community effort setting the standard for web ad & tracker blocking.
- **uBlock Origin (`uAssets` & `assets.json`)** — for keeping essential filter lists and the public `assets.json` catalog available.
- **AdGuard (`filters.json`)** — for publishing a wide regional & purpose-based filter catalog used in the Filter Store.
- **Qt 6 & the Rust ecosystem (`arc-swap` · `serde` · `cbindgen`)** — for powering the clean settings UI and safe filter core.
- **Inno Setup (Jordan Russell & Martijn Laan)** — for providing a lightweight, rock-solid Windows installer for free.
- **Microsoft Edge WebView2 team & GitHub Actions** — for the embedded browser runtime and automated Windows CI builds.
- **And every streamer and user who tries `MuteAd`, reports bugs, and shares encouragement — thank you so much!** 💛

- **Related discussion:** [OBS Forum — Adblock on Browser Source (2016–2022)](https://obsproject.com/forum/threads/adblock-on-browser-source.60222/)
- **Trademarks:** OBS Studio, Microsoft Edge, and WebView2 are trademarks of their respective owners. MuteAd is not affiliated with or endorsed by the OBS Project or Microsoft.

See also: [ARCHITECTURE.en.md](ARCHITECTURE.en.md) · [ARCHITECTURE.md (KO)](ARCHITECTURE.md) · [TEST_PLAN.md](TEST_PLAN.md) · [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) · [LICENSING.md](LICENSING.md) · [LICENSE](LICENSE) · [LICENSE-GPL-2.0-or-later](LICENSE-GPL-2.0-or-later) · [한국어 README](README.md)

---

## 🌐 Translations & Community Locales Welcome!

MuteAd officially ships with **English (`en-US`) and Korean (`ko-KR`)** UI. **Unofficial and community translations are warmly welcome!** 😊

### 1️⃣ Creating a Translation File
1. Copy [`data/locale/en-US.ini`](data/locale/en-US.ini) and save it using your OBS locale code *(e.g. `ja-JP.ini`, `zh-CN.ini`, `es-ES.ini`)*.
2. **Translate only the text on the right side of `=`** *(keep key names on the left and placeholders like `%1` unchanged!)*.
3. Save the file using **`UTF-8` encoding** so characters display cleanly.

<details>
<summary>💡 Quick 1-Minute AI Draft Translation (click to expand)</summary>

Copy [`data/locale/en-US.ini`](data/locale/en-US.ini) into ChatGPT, Claude, Gemini, etc. and use this prompt:

```text
Do NOT change any key names on the left side of `=` or placeholders like %1 and \n.
Translate only the values on the right side of `=` into natural, friendly [Your Language].
```

Save the result as **`UTF-8`**, then give it a quick human pass to polish any awkward phrasing!
</details>

### 2️⃣ Installing & Applying a Translation *(10 Seconds, Zero Coding!)*
*(Whether you made it yourself or grabbed a `.ini` from someone else, just follow these exact steps!)*

1. Press the **`Win` + `R`** keys together on your keyboard.
2. Copy and paste this exact path into the box and press **Enter**:
   ```text
   C:\ProgramData\obs-studio\plugins\mutead\data\locale
   ```
   *(Using portable OBS? Open `obs-studio\plugins\mutead\data\locale` instead!)*
3. **Drag and drop** the `.ini` file into the folder that opens.
   *(Leave the existing `en-US.ini` and `ko-KR.ini` files right where they are!)*
4. In **OBS Studio → Settings → General → Language**, pick that language, then **fully close and reopen OBS**. Done! 🎉

### 3️⃣ Safety Check for Unofficial Files 🔒
- A translation must **always be a plain text `.ini` file only** — never run `.exe`, `.dll`, or `.bat` files bundled with an unofficial translation.
- Open the `.ini` in Notepad first to quickly verify its contents, and prefer files shared publicly via GitHub **Pull Requests** or **Issues**.

### 4️⃣ Sharing Your Translation (Optional)
- Open a **Pull Request** or **Issue** on GitHub with your `.ini` file! We'll review it and happily credit you in the official release.
