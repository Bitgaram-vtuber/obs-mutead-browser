# Bundled scriptlet resources

`mutead-resources.json` is a filtered subset of `data/brave/brave-resources.json` from
[brave/adblock-rust](https://github.com/brave/adblock-rust) (the same project that provides the
`adblock` crate), used by MuteAd's offline scriptlet (`##+js(...)`) and `$redirect` support.
The upstream file is distributed under the Mozilla Public License 2.0 (MPL-2.0); a copy of the
license is included in `LICENSE-MPL-2.0.txt`. The subset keeps the uBlock Origin-compatible
scriptlet/redirect resource format and removes Brave-specific browser resources.
