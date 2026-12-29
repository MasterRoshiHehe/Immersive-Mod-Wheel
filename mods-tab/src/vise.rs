//! Minimal Rust view of the VISE C ABI (`sdk/include/vise.h`, ABI 1.3 part only).

#![allow(dead_code)]

use std::ffi::c_void;

pub const ABI_MAJOR: u16 = 1;
pub const ABI_MINOR: u16 = 3;
pub const VISE_OK: i32 = 0;
pub const VISE_ERR_ABI_MISMATCH: i32 = 2;
pub const VISE_ERR_INVALID_ARG: i32 = 1;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct StrView {
    pub data: *const u8,
    pub len: usize,
}

impl StrView {
    pub fn from_str(s: &str) -> Self {
        Self { data: s.as_ptr(), len: s.len() }
    }
    pub const fn empty() -> Self {
        Self { data: std::ptr::null(), len: 0 }
    }
    /// # Safety
    /// `data` must point to `len` readable bytes.
    pub unsafe fn as_string(&self) -> String {
        if self.data.is_null() || self.len == 0 {
            return String::new();
        }
        let b = unsafe { std::slice::from_raw_parts(self.data, self.len) };
        String::from_utf8_lossy(b).into_owned()
    }
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Handle {
    pub id: u32,
    pub generation: u32,
}

#[repr(C)]
pub struct TargetImageInfo {
    pub size: u32,
    pub coff_timestamp: u32,
    pub base_address: u64,
    pub image_size: u64,
    pub build: StrView,
}

pub type EventFn = unsafe extern "C" fn(user: *mut c_void, name: StrView, payload: StrView);
type Fp = *const c_void;

#[repr(C)]
pub struct HostApi {
    pub size: u32,
    pub abi_major: u16,
    pub abi_minor: u16,
    pub ctx: *mut c_void,
    pub log: unsafe extern "C" fn(*mut c_void, i32, StrView),
    pub register_tick: Fp,
    pub unregister_tick: Fp,
    pub query_capability: Fp,
    pub register_ui: Fp,
    pub unregister_ui: Fp,
    pub invoke_native: Fp,
    pub invoke_interface: Fp,
    pub resolve_native_name: Fp,
    pub is_menu_open: Fp,
    pub target_image: unsafe extern "C" fn(*mut c_void, *mut TargetImageInfo) -> i32,
    pub subscribe_event:
        unsafe extern "C" fn(*mut c_void, StrView, EventFn, *mut c_void, *mut Handle) -> i32,
    pub unsubscribe_event: unsafe extern "C" fn(*mut c_void, Handle) -> i32,
    pub emit_event: unsafe extern "C" fn(*mut c_void, StrView, StrView, u32) -> i32,
}

#[repr(C)]
pub struct PluginInfo {
    pub size: u32,
    pub abi_major: u16,
    pub abi_minor: u16,
    pub name: StrView,
    pub version: StrView,
    pub author: StrView,
}
