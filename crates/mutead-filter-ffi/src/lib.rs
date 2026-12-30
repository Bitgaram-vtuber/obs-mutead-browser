//! Thin C ABI layer for MuteAd.
//!
//! Every entry point catches panics (`panic = "unwind"`), validates raw pointers, and never
//! unwinds across the FFI boundary. Memory allocated by Rust is released exclusively through
//! the `mutead_*_free` functions declared in the generated header.
//!
//! The OBS plugin owns one opaque `MuteAdEngine` token per source; all tokens share the single
//! process-wide `SharedEngine`, whose immutable `Arc` snapshot is swapped atomically.

#![deny(missing_docs)]
#![deny(unsafe_op_in_unsafe_fn)]
#![allow(clippy::missing_safety_doc)]

use std::ffi::{CStr, CString};
use std::os::raw::c_char;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::OnceLock;

use mutead_filter_core::{FilterConfig, SharedEngine, BUILTIN_LISTS};
use serde::Serialize;

use mutead_filter_core::scripts::REALTIME_HOOK_JS;

/// ABI version of the exported C interface.
pub const MUTEAD_ABI_VERSION: u32 = 1;

/// Result codes returned in [`MuteAdStatus::code`].
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MuteAdResultCode {
    /// Operation succeeded.
    Ok = 0,
    /// A required pointer argument was null or invalid UTF-8.
    InvalidArgument = -1,
    /// Configuration JSON could not be parsed.
    InvalidJson = -2,
    /// The filter core returned an error.
    CoreError = -3,
    /// The engine handle was null.
    NullHandle = -4,
    /// A panic was caught at the FFI boundary.
    Panic = -99,
}

/// Status returned by mutating entry points. `message` is owned by Rust and must be released
/// with [`mutead_status_free`].
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct MuteAdStatus {
    /// One of [`MuteAdResultCode`] as a raw integer.
    pub code: i32,
    /// UTF-8 diagnostic message (always allocated, may be empty).
    pub message: *mut c_char,
}

/// Result of a network request evaluation.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct MuteAdMatch {
    /// Non-zero when the request should be blocked.
    pub blocked: i32,
    /// Non-zero when an `important` rule matched.
    pub important: i32,
}

/// Opaque engine handle token. The underlying engine is process-wide and shared.
pub struct MuteAdEngine {
    _private: u8,
}

fn shared() -> &'static SharedEngine {
    static GLOBAL: OnceLock<SharedEngine> = OnceLock::new();
    GLOBAL.get_or_init(SharedEngine::new)
}

fn status(code: MuteAdResultCode, message: &str) -> MuteAdStatus {
    let cleaned: String = message.replace('\0', " ");
    let message = CString::new(cleaned)
        .unwrap_or_else(|_| CString::new("error").expect("static string without NUL"));
    MuteAdStatus {
        code: code as i32,
        message: message.into_raw(),
    }
}

fn owned_string(value: Option<String>) -> *mut c_char {
    let text = value.unwrap_or_default().replace('\0', " ");
    CString::new(text)
        .unwrap_or_else(|_| CString::new("").expect("empty string without NUL"))
        .into_raw()
}

/// # Safety
/// `ptr` must be null or a valid NUL-terminated C string for the duration of the call.
unsafe fn cstr_arg<'a>(ptr: *const c_char) -> Option<&'a str> {
    if ptr.is_null() {
        return None;
    }
    let cstr = unsafe { CStr::from_ptr(ptr) };
    cstr.to_str().ok()
}

fn engine_valid(engine: *mut MuteAdEngine) -> bool {
    !engine.is_null()
}

fn run_status<F>(f: F) -> MuteAdStatus
where
    F: FnOnce() -> MuteAdStatus,
{
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(result) => result,
        Err(_) => status(MuteAdResultCode::Panic, "panic caught at FFI boundary"),
    }
}

fn run_string<F>(f: F) -> *mut c_char
where
    F: FnOnce() -> Option<String>,
{
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(value) => owned_string(value),
        Err(_) => owned_string(None),
    }
}

/// Returns the ABI version of this library.
#[no_mangle]
pub extern "C" fn mutead_abi_version() -> u32 {
    MUTEAD_ABI_VERSION
}

/// Creates a new opaque engine handle token. Never panics; returns null only on allocation
/// failure, which is treated as an abort by the Rust runtime.
#[no_mangle]
pub extern "C" fn mutead_engine_create() -> *mut MuteAdEngine {
    match catch_unwind(AssertUnwindSafe(|| {
        let _ = shared();
        Box::into_raw(Box::new(MuteAdEngine { _private: 0 }))
    })) {
        Ok(ptr) => ptr,
        Err(_) => std::ptr::null_mut(),
    }
}

/// Destroys an engine handle token created by [`mutead_engine_create`]. The shared engine
/// itself stays alive for the lifetime of the process. Safe to call with null.
///
/// # Safety
/// `engine` must be null or a pointer returned by [`mutead_engine_create`] that has not been
/// destroyed yet, and no other thread may use it concurrently.
#[no_mangle]
pub extern "C" fn mutead_engine_destroy(engine: *mut MuteAdEngine) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if engine.is_null() {
            return;
        }
        // SAFETY: caller guarantees the pointer came from Box::into_raw above and is unique.
        unsafe {
            drop(Box::from_raw(engine));
        }
    }));
}

/// Releases the message owned by a [`MuteAdStatus`] and resets it. Safe to call with null or
/// an already-freed status.
///
/// # Safety
/// `status` must be null or point to a status returned by a `mutead_*` function whose message
/// has not been freed yet.
#[no_mangle]
pub extern "C" fn mutead_status_free(status: *mut MuteAdStatus) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if status.is_null() {
            return;
        }
        // SAFETY: caller passes a valid, exclusive pointer to a status value.
        let st = unsafe { &mut *status };
        if !st.message.is_null() {
            // SAFETY: message was allocated by CString::into_raw in `status`.
            unsafe {
                drop(CString::from_raw(st.message));
            }
            st.message = std::ptr::null_mut();
        }
        st.code = MuteAdResultCode::Ok as i32;
    }));
}

/// Releases any string allocated by Rust for this library. Safe to call with null.
///
/// # Safety
/// `ptr` must be null or a pointer returned by one of the `mutead_*` functions that return
/// owned strings, and it must not be freed twice.
#[no_mangle]
pub extern "C" fn mutead_string_free(ptr: *mut c_char) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if ptr.is_null() {
            return;
        }
        // SAFETY: pointer came from CString::into_raw in this library.
        unsafe {
            drop(CString::from_raw(ptr));
        }
    }));
}

/// Applies a JSON configuration document (see `FilterConfig` in the header documentation) and
/// rebuilds the immutable snapshot atomically.
///
/// # Safety
/// `engine` must be a live handle and `config_json` must be a valid NUL-terminated UTF-8 string.
#[no_mangle]
pub extern "C" fn mutead_engine_configure(
    engine: *mut MuteAdEngine,
    config_json: *const c_char,
) -> MuteAdStatus {
    run_status(|| {
        if !engine_valid(engine) {
            return status(MuteAdResultCode::NullHandle, "engine handle is null");
        }
        // SAFETY: validated by caller contract.
        let Some(json) = (unsafe { cstr_arg(config_json) }) else {
            return status(
                MuteAdResultCode::InvalidArgument,
                "config_json is null or not valid UTF-8",
            );
        };
        let config: FilterConfig = match serde_json::from_str(json) {
            Ok(config) => config,
            Err(error) => {
                return status(
                    MuteAdResultCode::InvalidJson,
                    &format!("config_json parse error: {error}"),
                );
            }
        };
        match shared().configure(config) {
            Ok(generation) => status(MuteAdResultCode::Ok, &format!("generation={generation}")),
            Err(error) => status(MuteAdResultCode::CoreError, &error.to_string()),
        }
    })
}

/// Stores one downloaded or cached filter list text under `key` without rebuilding.
/// The snapshot is not modified until [`mutead_engine_rebuild`] succeeds.
///
/// # Safety
/// `engine` must be a live handle; `key` and `text` must be valid NUL-terminated UTF-8 strings.
#[no_mangle]
pub extern "C" fn mutead_engine_set_list_text(
    engine: *mut MuteAdEngine,
    key: *const c_char,
    text: *const c_char,
) -> MuteAdStatus {
    run_status(|| {
        if !engine_valid(engine) {
            return status(MuteAdResultCode::NullHandle, "engine handle is null");
        }
        // SAFETY: validated by caller contract.
        let (Some(key), Some(text)) =
            (unsafe { cstr_arg(key) }, unsafe { cstr_arg(text) })
        else {
            return status(
                MuteAdResultCode::InvalidArgument,
                "key or text is null or not valid UTF-8",
            );
        };
        match shared().set_list_text(key, text) {
            Ok(()) => status(MuteAdResultCode::Ok, "ok"),
            Err(error) => status(MuteAdResultCode::CoreError, &error.to_string()),
        }
    })
}

/// Removes stored list text for `key` (does not rebuild until requested).
///
/// # Safety
/// `engine` must be a live handle and `key` a valid NUL-terminated UTF-8 string.
#[no_mangle]
pub extern "C" fn mutead_engine_clear_list_text(
    engine: *mut MuteAdEngine,
    key: *const c_char,
) -> MuteAdStatus {
    run_status(|| {
        if !engine_valid(engine) {
            return status(MuteAdResultCode::NullHandle, "engine handle is null");
        }
        // SAFETY: validated by caller contract.
        let Some(key) = (unsafe { cstr_arg(key) }) else {
            return status(
                MuteAdResultCode::InvalidArgument,
                "key is null or not valid UTF-8",
            );
        };
        match shared().clear_list_text(key) {
            Ok(removed) => status(MuteAdResultCode::Ok, if removed { "removed" } else { "absent" }),
            Err(error) => status(MuteAdResultCode::CoreError, &error.to_string()),
        }
    })
}

/// Compiles a new engine snapshot from all stored list texts and the current configuration,
/// then swaps it in atomically. Readers keep using the previous snapshot until the swap.
///
/// # Safety
/// `engine` must be a live handle.
#[no_mangle]
pub extern "C" fn mutead_engine_rebuild(engine: *mut MuteAdEngine) -> MuteAdStatus {
    run_status(|| {
        if !engine_valid(engine) {
            return status(MuteAdResultCode::NullHandle, "engine handle is null");
        }
        match shared().rebuild() {
            Ok(generation) => status(MuteAdResultCode::Ok, &format!("generation={generation}")),
            Err(error) => status(MuteAdResultCode::CoreError, &error.to_string()),
        }
    })
}

/// Evaluates a network request. Invalid or empty URLs are allowed (never blocked).
///
/// # Safety
/// `engine` must be a live handle; string arguments must be null or valid NUL-terminated UTF-8.
#[no_mangle]
pub extern "C" fn mutead_engine_check_request(
    engine: *mut MuteAdEngine,
    url: *const c_char,
    source_url: *const c_char,
    resource_type: *const c_char,
    method: *const c_char,
) -> MuteAdMatch {
    match catch_unwind(AssertUnwindSafe(|| {
        if !engine_valid(engine) {
            return MuteAdMatch::default();
        }
        // SAFETY: validated by caller contract; null arguments become empty strings.
        let url = unsafe { cstr_arg(url) }.unwrap_or("");
        // SAFETY: as above.
        let source_url = unsafe { cstr_arg(source_url) }.unwrap_or("");
        // SAFETY: as above.
        let resource_type = unsafe { cstr_arg(resource_type) }.unwrap_or("other");
        // SAFETY: as above.
        let method = unsafe { cstr_arg(method) }.unwrap_or("GET");
        if url.is_empty() {
            return MuteAdMatch::default();
        }
        let outcome = shared().check_request(url, source_url, resource_type, method);
        MuteAdMatch {
            blocked: i32::from(outcome.blocked),
            important: i32::from(outcome.important),
        }
    })) {
        Ok(result) => result,
        Err(_) => MuteAdMatch::default(),
    }
}

/// Popup blocking decision (`NewWindowRequested`). Returns 1 when the popup should be blocked.
///
/// # Safety
/// `engine` must be a live handle; string arguments must be null or valid NUL-terminated UTF-8.
#[no_mangle]
pub extern "C" fn mutead_engine_should_block_popup(
    engine: *mut MuteAdEngine,
    opener_url: *const c_char,
    target_url: *const c_char,
    user_initiated: i32,
) -> i32 {
    match catch_unwind(AssertUnwindSafe(|| {
        if !engine_valid(engine) {
            return 0;
        }
        // SAFETY: validated by caller contract; null arguments become empty strings.
        let opener_url = unsafe { cstr_arg(opener_url) }.unwrap_or("");
        // SAFETY: as above.
        let target_url = unsafe { cstr_arg(target_url) }.unwrap_or("");
        if target_url.is_empty() {
            return 0;
        }
        i32::from(shared().should_block_popup(opener_url, target_url, user_initiated != 0))
    })) {
        Ok(result) => result,
        Err(_) => 0,
    }
}

/// Returns 1 when the URL host is whitelisted.
///
/// # Safety
/// `engine` must be a live handle and `url` null or a valid NUL-terminated UTF-8 string.
#[no_mangle]
pub extern "C" fn mutead_engine_is_whitelisted(
    engine: *mut MuteAdEngine,
    url: *const c_char,
) -> i32 {
    match catch_unwind(AssertUnwindSafe(|| {
        if !engine_valid(engine) {
            return 0;
        }
        // SAFETY: validated by caller contract.
        let url = unsafe { cstr_arg(url) }.unwrap_or("");
        if url.is_empty() {
            return 0;
        }
        i32::from(shared().is_whitelisted(url))
    })) {
        Ok(result) => result,
        Err(_) => 0,
    }
}

/// Returns the current snapshot generation (0 before the first rebuild).
///
/// # Safety
/// `engine` must be a live handle.
#[no_mangle]
pub extern "C" fn mutead_engine_generation(engine: *mut MuteAdEngine) -> u64 {
    match catch_unwind(AssertUnwindSafe(|| {
        if !engine_valid(engine) {
            return 0;
        }
        shared().generation()
    })) {
        Ok(value) => value,
        Err(_) => 0,
    }
}

/// Returns a JSON document describing the engine status. Free with [`mutead_string_free`].
///
/// # Safety
/// `engine` must be a live handle.
#[no_mangle]
pub extern "C" fn mutead_engine_stats_json(engine: *mut MuteAdEngine) -> *mut c_char {
    run_string(|| {
        if !engine_valid(engine) {
            return Some("{}".to_string());
        }
        Some(shared().stats_json())
    })
}

/// Returns the minimal cosmetic CSS injection script for `url`, or an empty string when
/// cosmetic filtering is disabled, the page is whitelisted, or nothing matches.
/// Free with [`mutead_string_free`].
///
/// # Safety
/// `engine` must be a live handle and `url` null or a valid NUL-terminated UTF-8 string.
#[no_mangle]
pub extern "C" fn mutead_engine_cosmetic_script(
    engine: *mut MuteAdEngine,
    url: *const c_char,
) -> *mut c_char {
    run_string(|| {
        if !engine_valid(engine) {
            return None;
        }
        // SAFETY: validated by caller contract.
        let url = unsafe { cstr_arg(url) }.unwrap_or("");
        if url.is_empty() {
            return None;
        }
        shared().cosmetic_script(url)
    })
}

#[derive(Serialize)]
struct BuiltinListDto {
    key: &'static str,
    name: &'static str,
    url: &'static str,
    variant: Option<&'static str>,
}

/// Returns the built-in list catalogue as JSON: `[{key,name,url,variant}]`.
/// Free with [`mutead_string_free`].
#[no_mangle]
pub extern "C" fn mutead_builtin_lists_json() -> *mut c_char {
    run_string(|| {
        let lists: Vec<BuiltinListDto> = BUILTIN_LISTS
            .iter()
            .map(|list| BuiltinListDto {
                key: list.key,
                name: list.name,
                url: list.url,
                variant: list.variant.map(|variant| match variant {
                    mutead_filter_core::ListVariant::Standard => "standard",
                    mutead_filter_core::ListVariant::Unified => "unified",
                    mutead_filter_core::ListVariant::Classic => "classic",
                }),
            })
            .collect();
        serde_json::to_string(&lists).ok()
    })
}

/// Returns the read-only WebSocket/EventSource counter hook script.
/// Free with [`mutead_string_free`].
#[no_mangle]
pub extern "C" fn mutead_realtime_hook_script() -> *mut c_char {
    run_string(|| Some(REALTIME_HOOK_JS.to_string()))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cstr(s: &str) -> CString {
        CString::new(s).unwrap()
    }

    fn take_status(mut st: MuteAdStatus) -> (i32, String) {
        let code = st.code;
        let message = if st.message.is_null() {
            String::new()
        } else {
            // SAFETY: test helper; message is a valid C string owned by the status.
            unsafe { CStr::from_ptr(st.message) }
                .to_string_lossy()
                .into_owned()
        };
        mutead_status_free(&mut st);
        assert!(st.message.is_null());
        (code, message)
    }

    fn take_string(ptr: *mut c_char) -> String {
        if ptr.is_null() {
            return String::new();
        }
        // SAFETY: test helper; ptr is a valid C string owned by Rust.
        let s = unsafe { CStr::from_ptr(ptr) }
            .to_string_lossy()
            .into_owned();
        mutead_string_free(ptr);
        s
    }

    #[test]
    fn abi_version_and_null_handling() {
        assert_eq!(mutead_abi_version(), MUTEAD_ABI_VERSION);
        let st = mutead_engine_configure(std::ptr::null_mut(), std::ptr::null());
        let (code, _) = take_status(st);
        assert_eq!(code, MuteAdResultCode::NullHandle as i32);
        let st = mutead_engine_rebuild(std::ptr::null_mut());
        let (code, _) = take_status(st);
        assert_eq!(code, MuteAdResultCode::NullHandle as i32);
        let outcome = mutead_engine_check_request(
            std::ptr::null_mut(),
            std::ptr::null(),
            std::ptr::null(),
            std::ptr::null(),
            std::ptr::null(),
        );
        assert_eq!(outcome.blocked, 0);
        mutead_engine_destroy(std::ptr::null_mut());
        mutead_string_free(std::ptr::null_mut());
        mutead_status_free(std::ptr::null_mut());
    }

    #[test]
    fn full_engine_lifecycle_through_c_abi() {
        let engine = mutead_engine_create();
        assert!(!engine.is_null());

        // Default fallback blocks doubleclick.
        let url = cstr("https://securepubads.g.doubleclick.net/tag/js/gpt.js");
        let page = cstr("https://news.example.com/");
        let script = cstr("script");
        let method = cstr("GET");
        let hit = mutead_engine_check_request(
            engine,
            url.as_ptr(),
            page.as_ptr(),
            script.as_ptr(),
            method.as_ptr(),
        );
        assert_eq!(hit.blocked, 1);

        // Configure with custom rule and whitelist.
        let config = cstr(
            r#"{"block_ads":true,"variant":"unified","easylist":false,"easyprivacy":false,"badware":false,"custom_urls":[],"custom_rules":["||ffi-ads.example^"],"whitelist":["whitelisted.example"],"popup_block":true,"cosmetic":true}"#,
        );
        let st = mutead_engine_configure(engine, config.as_ptr());
        let (code, _) = take_status(st);
        assert_eq!(code, 0);

        let key = cstr("filterslists-ko-unified");
        let list = cstr("sample.example##.ffi-cosmetic\n");
        let st = mutead_engine_set_list_text(engine, key.as_ptr(), list.as_ptr());
        let (code, _) = take_status(st);
        assert_eq!(code, 0);
        let st = mutead_engine_rebuild(engine);
        let (code, _) = take_status(st);
        assert_eq!(code, 0);
        assert!(mutead_engine_generation(engine) >= 1);

        let ad_url = cstr("https://ffi-ads.example/b.js");
        let hit = mutead_engine_check_request(
            engine,
            ad_url.as_ptr(),
            page.as_ptr(),
            script.as_ptr(),
            method.as_ptr(),
        );
        assert_eq!(hit.blocked, 1);

        let wl_page = cstr("https://sub.whitelisted.example/x");
        let hit = mutead_engine_check_request(
            engine,
            ad_url.as_ptr(),
            wl_page.as_ptr(),
            script.as_ptr(),
            method.as_ptr(),
        );
        assert_eq!(hit.blocked, 0);
        let wl = cstr("https://whitelisted.example/");
        assert_eq!(mutead_engine_is_whitelisted(engine, wl.as_ptr()), 1);

        // Popup decision.
        let popup_url = cstr("https://random-popup.test/");
        let popup = mutead_engine_should_block_popup(engine, page.as_ptr(), popup_url.as_ptr(), 0);
        assert_eq!(popup, 1);

        // Cosmetic script for an unrelated host is empty; sample.example has no matching URL yet.
        let host = cstr("https://sample.example/page");
        let cosmetic = take_string(mutead_engine_cosmetic_script(engine, host.as_ptr()));
        assert!(cosmetic.is_empty() || cosmetic.contains("mutead-cosmetic"));

        // Built-in catalogue and realtime hook.
        let lists_json = take_string(mutead_builtin_lists_json());
        let parsed: serde_json::Value = serde_json::from_str(&lists_json).unwrap();
        assert_eq!(parsed.as_array().unwrap().len(), 6);
        let hook = take_string(mutead_realtime_hook_script());
        assert!(hook.contains("mutead:realtime"));

        let stats = take_string(mutead_engine_stats_json(engine));
        let parsed: serde_json::Value = serde_json::from_str(&stats).unwrap();
        assert_eq!(parsed["config"]["variant"], "unified");

        // Invalid JSON produces InvalidJson status.
        let bad = cstr("{not json");
        let st = mutead_engine_configure(engine, bad.as_ptr());
        let (code, _) = take_status(st);
        assert_eq!(code, MuteAdResultCode::InvalidJson as i32);

        // Clear list text.
        let st = mutead_engine_clear_list_text(engine, key.as_ptr());
        let (code, message) = take_status(st);
        assert_eq!(code, 0);
        assert_eq!(message, "removed");

        mutead_engine_destroy(engine);
    }
}
