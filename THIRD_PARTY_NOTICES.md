# Third-Party Notices

MuteAd (`Bitgaram-vtuber/obs-mutead-browser`) is released under the Blue Oak Model License
1.0.0 (`BlueOak-1.0.0`, see `LICENSE`). It does **not** copy, fork or derive from obs-browser,
obs-plugintemplate, or any other GPL-licensed OBS Studio source code. It uses the public
OBS Studio plugin API (`libobs`) and interacts with third-party components listed below.

## Build and runtime dependencies

| Component | Version | License | Usage |
|---|---|---|---|
| OBS Studio (`libobs`, plugin API headers) | 33.x | GPL-2.0-or-later | Headers and import library used to build a dynamically loaded plugin. No OBS source is copied or modified. |
| Microsoft Edge WebView2 SDK (`Microsoft.Web.WebView2` NuGet) | 1.0.4443.33 | Microsoft Software License Terms (WebView2 SDK) | Headers and static loader used to embed the **system** WebView2 Evergreen Runtime. The SDK is fetched at configure time and is not committed to this repository. |
| Microsoft Edge WebView2 Evergreen Runtime | system-installed | Microsoft Software License Terms | Rendering engine supplied by Windows; not bundled. |
| `brave/adblock-rust` (`adblock` crate) | 0.14.0 | MPL-2.0 | Network-request and cosmetic filtering engine. |
| `arc-swap` | 1.7 | MIT OR Apache-2.0 | Atomic snapshot swap for the global filter engine. |
| `serde`, `serde_json` | 1.x | MIT OR Apache-2.0 | JSON configuration and FFI structs. |
| Transitive Rust crates | locked in `Cargo.lock` | respective licenses | Compiled into `mutead_filter_ffi.lib`; see `Cargo.lock` for the exact set. |
| cbindgen (build tool only) | 0.29.4 | MPL-2.0 | Generates `crates/mutead-filter-ffi/include/mutead_filter.h`. |
| Inno Setup (build tool only) | 7.1.1 (64-bit) | Inno Setup License | Compiles `installer/MuteAd.iss` into the optional `MuteAd-windows-x64-setup.exe` installer in CI. Used only at build time; no Inno Setup code is linked into `mutead.dll`. |

## Filter list sources (runtime downloads only)

MuteAd does **not** bundle or re-distribute filter lists in this repository or in release
archives. The following lists are downloaded at runtime from their public upstream URLs
and cached locally under `%LocalAppData%\MuteAd\filter-cache\`. Each list remains subject
to its own upstream license and terms:

| List | Default | Upstream URL | Upstream project |
|---|---|---|---|
| filterslists-KO Unified | ON (default) | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt` | `@filteringdev/filterslists-ko` (filterslists-KO) |
| filterslists-KO Standard | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin.txt` | filterslists-KO |
| filterslists-KO Classic | OFF | `https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-classic.txt` | filterslists-KO |
| EasyList | ON | `https://easylist.to/easylist/easylist.txt` | EasyList authors |
| EasyPrivacy | ON | `https://easylist.to/easylist/easyprivacy.txt` | EasyList authors |
| uBlock Filters / Badware | OFF | `https://ublockorigin.github.io/uAssets/filters/badware.txt` | uBlock Origin (`uAssets`) |

The Unified, Standard and Classic variants are mutually exclusive. The default variant is
Unified, which per the upstream documentation adds countermeasures for major international
websites such as YouTube on top of the Standard rules. User-added list URLs
are downloaded from the URL the user supplies.

## Bundled scriptlet and redirect resources

MuteAd embeds a filtered offline subset of `data/brave/brave-resources.json` from
[brave/adblock-rust](https://github.com/brave/adblock-rust) at
`crates/mutead-filter-core/resources/mutead-resources.json`. It provides the uBlock
Origin-compatible scriptlet (`##+js(...)`: `set-constant`, `json-prune`, `remove-node-text`,
`abort-current-inline-script`, `abort-on-property-read`, `json-prune-fetch-response`,
`trusted-replace-xhr-response`, `trusted-replace-fetch-response`, etc.) and `$redirect` noop
resources (empty JS/CSS, 1x1 GIF) used offline. The upstream `brave/adblock-rust` repository is
licensed under **MPL-2.0**; a copy of that license is included at
`crates/mutead-filter-core/resources/LICENSE-MPL-2.0.txt` and applies to that resource data
file. No GPL-licensed uBlock Origin source files are copied into this repository. The bundled
file also ships in source packages only as data; it is compiled into the Rust static library.

## Optional userscript: FilteringDev/crackle

When the "Use Chzzk ad-removal script (crackle)" option is enabled (default ON), MuteAd
downloads the userscript
`https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js` at runtime
and caches it locally at `%APPDATA%\obs-studio\plugin_config\mutead\crackle.user.js`. The
cached script is injected into Chzzk pages according to its `==UserScript==` `@match`
rules. [FilteringDev/crackle](https://github.com/FilteringDev/crackle) is distributed under
the Mozilla Public License 2.0 (**MPL-2.0**); the script file is not bundled in this
repository or release archive, and the upstream license header is preserved in the cached
file. If the download fails, MuteAd logs one warning and continues using the existing filter
engine without the userscript.

## Minimal offline fallback rules

`crates/mutead-filter-core/src/scripts.rs` contains a small, self-authored fallback rule
set (well-known ad hostnames and obvious ad paths) used only when no downloaded list has
been cached yet. It is original to this project and is not derived from any third-party
list.

## Inno Setup (installer build tool only)

The optional `MuteAd-windows-x64-setup.exe` installer is compiled from `installer/MuteAd.iss`
with **Inno Setup 7** (64-bit), a separate free tool by Jordan Russell and Martijn Laan. It is
not linked into `mutead.dll` and is not needed at runtime; the plugin itself stays
`BlueOak-1.0.0`.

Inno Setup is Copyright (C) 1997-2026 Jordan Russell. Portions Copyright (C) 2000-2026
Martijn Laan. It is provided "as-is" without warranty, and permission is granted to anyone
to use it for any purpose, including commercial applications, and to alter and redistribute
it, provided that copyright notices are retained, its origin is not misrepresented, and
modified versions are plainly marked as such. An acknowledgment in the product documentation
is appreciated but not required. Full license text:
<https://jrsoftware.org/files/is/license.txt>. MuteAd thanks Jordan Russell, Martijn Laan
and the Inno Setup contributors for this freely available installer builder.

## Trademarks

OBS Studio, Microsoft Edge and WebView2 are trademarks of their respective owners. This
project is not affiliated with or endorsed by the OBS Project or Microsoft.
