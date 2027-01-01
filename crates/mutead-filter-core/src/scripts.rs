//! Embedded scripts and the tiny self-authored offline fallback ruleset.

/// Self-authored, intentionally small fallback ruleset used when no downloaded list
/// is cached yet. It contains only well-known ad hostnames and obvious ad paths.
pub const FALLBACK_RULES: &str = "\
! MuteAd offline fallback rules (self-authored minimal set)
||doubleclick.net^
||googlesyndication.com^
||googleadservices.com^
||adservice.google.com^
||amazon-adsystem.com^
||adnxs.com^
||taboola.com^
||outbrain.com^
||criteo.com^
||criteo.net^
||pubmatic.com^
||rubiconproject.com^
||openx.net^
||ads.yahoo.com^
||ads.twitter.com^
||ads.linkedin.com^
||scorecardresearch.com^
||quantserve.com^
||adsrvr.org^
||adform.net^
||smartadserver.com^
||casalemedia.com^
||moatads.com^
||yieldmo.com^
||2mdn.net^
||youtube.com/pagead/
||youtube.com/api/stats/ads
||youtube.com/get_midroll_info
";

/// Minimal read-only grouping hook. It wraps WebSocket/EventSource constructors only to
/// count open instances and reports the typed JSON message `mutead:realtime` back to the
/// host. WebSocket releases on close/error; EventSource releases immediately when
/// `close()` is called (the spec fires no close event) and otherwise only on `error` when
/// `readyState === CLOSED` (2), because `error` also fires during automatic reconnection.
/// It never rewrites, blocks, or inspects payloads.
pub const REALTIME_HOOK_JS: &str = r#"(function () {
  'use strict';
  if (window.__muteadRealtimeHookInstalled) { return; }
  try {
    Object.defineProperty(window, '__muteadRealtimeHookInstalled', { value: true, enumerable: false, configurable: false, writable: false });
  } catch (e) {
    try { window.__muteadRealtimeHookInstalled = true; } catch (e2) {}
  }
  var wsActive = 0;
  var esActive = 0;
  var lastSent = '';
  function post() {
    try {
      var msg = JSON.stringify({ type: 'mutead:realtime', ws: wsActive, es: esActive });
      if (msg === lastSent) { return; }
      lastSent = msg;
      if (window.chrome && window.chrome.webview && typeof window.chrome.webview.postMessage === 'function') {
        window.chrome.webview.postMessage(msg);
      }
    } catch (e) {}
  }
  function wrap(name, counter, isEventSource) {
    var Native = window[name];
    if (typeof Native !== 'function') { return; }
    var Wrapped = function (a, b) {
      var instance = arguments.length > 1 ? new Native(a, b) : new Native(a);
      counter.bump(1);
      var done = false;
      function release() {
        if (!done) { done = true; counter.bump(-1); }
      }
      if (isEventSource) {
        try {
          var nativeClose = instance.close;
          if (typeof nativeClose === 'function') {
            instance.close = function () {
              release();
              return nativeClose.apply(instance, arguments);
            };
          }
        } catch (e) {}
        try {
          instance.addEventListener('error', function () {
            var closed = typeof Native.CLOSED !== 'undefined' ? Native.CLOSED : 2;
            if (instance.readyState === closed) { release(); }
          });
        } catch (e) {}
      } else {
        try {
          instance.addEventListener('close', release);
          instance.addEventListener('error', release);
        } catch (e) {}
      }
      return instance;
    };
    try { Wrapped.prototype = Native.prototype; } catch (e) {}
    try {
      ['CONNECTING', 'OPEN', 'CLOSING', 'CLOSED'].forEach(function (k) {
        if (typeof Native[k] !== 'undefined') { Wrapped[k] = Native[k]; }
      });
    } catch (e) {}
    try { window[name] = Wrapped; } catch (e) {}
  }
  wrap('WebSocket', { bump: function (d) { wsActive = Math.max(0, wsActive + d); post(); } }, false);
  wrap('EventSource', { bump: function (d) { esActive = Math.max(0, esActive + d); post(); } }, true);
  post();
})();"#;

/// Wraps the scriptlet code produced by `adblock-rust` in an isolated function scope so
/// helper function names (e.g. `safeSelf`) never collide with page globals, while keeping
/// all `##+js(...)` invocations able to call their dependency functions.
///
/// No `'use strict'` is forced (some uBO/AdGuard scriptlets rely on sloppy-mode behavior).
/// The whole body is guarded by try/catch and reports errors through `console.warn`, and a
/// safe `window.__muteadScriptletLoaded` flag lets the host verify execution.
pub fn build_injected_script(raw_scriptlet: &str) -> String {
    let body = raw_scriptlet.trim();
    format!(
        "(function(){{\ntry {{ window.__muteadScriptletLoaded = window.__muteadScriptletLoaded || 0; }} catch (e) {{}}\ntry {{\n{body}\ntry {{ window.__muteadScriptletLoaded = (window.__muteadScriptletLoaded || 0) + 1; }} catch (e) {{}}\n}} catch (e) {{\ntry {{ console.warn('[MuteAd] scriptlet error', e && e.message ? e.message : e); }} catch (x) {{}}\n}}\n}})();"
    )
}

/// Builds the minimal cosmetic CSS `<style>` injection script for one page.
///
/// The CSS string is JSON-encoded so that no page content can break the script.
pub fn build_cosmetic_script(css: &str) -> String {
    let css_json = serde_json::to_string(css).unwrap_or_else(|_| "\"\"".to_string());
    format!(
        "(function(){{try{{var css={css_json};var id='mutead-cosmetic';var el=document.getElementById(id);if(!css){{if(el){{el.remove();}}return;}}if(!el){{el=document.createElement('style');el.id=id;el.setAttribute('data-mutead','1');(document.head||document.documentElement).appendChild(el);}}el.textContent=css;}}catch(e){{}}}})();"
    )
}
