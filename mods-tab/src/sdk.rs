//! VISE host bridge (log, events) and the `logs\mods-tab.log` writer.

#![allow(dead_code)]

use std::fs::{self, OpenOptions};
use std::io::Write;
use std::os::windows::ffi::OsStringExt;
use std::path::PathBuf;
use std::sync::atomic::{AtomicPtr, AtomicU32, Ordering};
use std::sync::{Mutex, OnceLock};

use windows_sys::Win32::System::LibraryLoader::{
    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
    GetModuleFileNameW, GetModuleHandleExW,
};

use crate::vise::{HostApi, StrView};

static HOST: AtomicPtr<HostApi> = AtomicPtr::new(std::ptr::null_mut());
static PLUGIN_DIR: OnceLock<PathBuf> = OnceLock::new();
static LOG_FILE: OnceLock<Mutex<Option<fs::File>>> = OnceLock::new();
static TITLE_TLS_INDEX: AtomicU32 = AtomicU32::new(u32::MAX);

pub fn set_host(host: *const HostApi) {
    HOST.store(host as *mut HostApi, Ordering::Release);
}

pub fn host() -> Option<&'static HostApi> {
    let p = HOST.load(Ordering::Acquire);
    if p.is_null() { None } else { Some(unsafe { &*p }) }
}

pub fn set_title_tls_index(i: u32) {
    TITLE_TLS_INDEX.store(i, Ordering::Release);
}

pub fn title_tls_index() -> Option<u32> {
    let idx = TITLE_TLS_INDEX.load(Ordering::Acquire);
    (idx != u32::MAX).then_some(idx)
}

/// Folder holding `mods-tab.asi` (normally `<Vodka>\plugins`).
pub fn plugin_dir() -> &'static PathBuf {
    PLUGIN_DIR.get_or_init(|| {
        let mut hmod = std::ptr::null_mut();
        let ok = unsafe {
            GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                plugin_dir as *const () as *const u16,
                &mut hmod,
            )
        };
        if ok == 0 {
            return PathBuf::from(".");
        }
        let mut buf = vec![0u16; 1024];
        let n = unsafe { GetModuleFileNameW(hmod, buf.as_mut_ptr(), buf.len() as u32) } as usize;
        let p = PathBuf::from(std::ffi::OsString::from_wide(&buf[..n]));
        p.parent().map(|d| d.to_path_buf()).unwrap_or_else(|| PathBuf::from("."))
    })
}

/// `<Vodka>` (the folder above `plugins`).
pub fn root_dir() -> PathBuf {
    let d = plugin_dir();
    d.parent().map(|p| p.to_path_buf()).unwrap_or_else(|| d.clone())
}

pub fn open_log() {
    let _ = LOG_FILE.get_or_init(|| {
        let dir = root_dir().join("logs");
        let _ = fs::create_dir_all(&dir);
        let file = OpenOptions::new()
            .create(true)
            .write(true)
            .truncate(true)
            .open(dir.join("mods-tab.log"))
            .ok();
        Mutex::new(file)
    });
}

/// One line in `logs\mods-tab.log`, stamped with seconds since the plugin started.
pub fn log(msg: &str) {
    let t = crate::now_ms();
    if let Some(m) = LOG_FILE.get() {
        if let Ok(mut g) = m.lock() {
            if let Some(f) = g.as_mut() {
                let _ = writeln!(f, "[{:>6}.{:03}] {msg}", t / 1000, t % 1000);
                let _ = f.flush();
            }
        }
    }
}

/// Key lines: `logs\mods-tab.log` and `vise.log`.
pub fn log_both(msg: &str) {
    log(msg);
    if let Some(h) = host() {
        let line = format!("mods-tab: {msg}");
        unsafe { (h.log)(h.ctx, 2, StrView::from_str(&line)) };
    }
}

/// Emits a VISE event, deferred to the next script tick (allowed from any thread).
pub fn emit(name: &str, json: &str) -> i32 {
    let Some(h) = host() else { return -1 };
    unsafe { (h.emit_event)(h.ctx, StrView::from_str(name), StrView::from_str(json), 1) }
}

pub mod language {
    pub fn mode() -> u32 {
        0
    }
}
