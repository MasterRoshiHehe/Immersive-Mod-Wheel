//! MODS tab for GTA's L1 wheel, as a VISE native plugin (`plugins\mods-tab.asi`).
//!
//! Ported from Lucia Emotes (fxceless/bbc-mods, GPL-3.0-or-later): `detour.rs`, `math.rs`,
//! `rva.rs`, `wheel.rs` and `tab_pill.rs` are adapted copies. Entries come from `mod_wheel.luau`
//! (VISE event `mod_wheel.tab`); a pick goes back as `mod_wheel.tab_pick`.

#![allow(clippy::missing_safety_doc)]

mod config;
mod detour;
mod items;
mod math;
mod rva;
mod sdk;
mod tab_pill;
mod vise;
mod wheel;

use std::ffi::c_void;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, AtomicUsize, Ordering};
use std::time::{Duration, Instant};

use windows_sys::Win32::System::LibraryLoader::GetModuleHandleA;

use crate::rva::{ENTRY_UNLOCK, RVA_NATIVES_LOCK, RVA_UNLOCK, read_safe, is_valid_ptr};
use crate::vise::{Handle, HostApi, PluginInfo, StrView};
use crate::wheel::HookSpec;

pub const VERSION: &str = "0.3.0";

static INITIALIZED: AtomicBool = AtomicBool::new(false);
static START_TIME: OnceLock<Instant> = OnceLock::new();
static ORIG_UNLOCK: AtomicUsize = AtomicUsize::new(0);
static LAST_TICK_MS: AtomicU64 = AtomicU64::new(0);
/// Set once the five wheel hooks are in (after TAMED's).
pub static WHEEL_READY: AtomicBool = AtomicBool::new(false);
static TLS_CANDIDATE: AtomicU32 = AtomicU32::new(u32::MAX);
static TLS_HITS: AtomicU32 = AtomicU32::new(0);
static TLS_TRIES: AtomicU32 = AtomicU32::new(0);
static PE_TLS_INDEX: AtomicU32 = AtomicU32::new(u32::MAX);
static TICKS: AtomicU64 = AtomicU64::new(0);

thread_local! {
    static IN_TICK: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

pub fn now_ms() -> u64 {
    START_TIME.get_or_init(Instant::now).elapsed().as_millis() as u64
}

// ============================================================================
// Game TLS slot (needed to know when we are on the script thread holding the natives lock)
// ============================================================================

/// `AddressOfIndex` from the game image's TLS directory. Under Vodka this can read 0 while the
/// real slot differs, so it is only the first candidate.
fn pe_tls_index(base: usize) -> Option<u32> {
    let lfanew = read_safe::<u32>(base + 0x3C)? as usize;
    if read_safe::<u32>(base + lfanew)? != 0x0000_4550 {
        return None;
    }
    let opt = base + lfanew + 0x18;
    if read_safe::<u16>(opt)? != 0x20B {
        return None;
    }
    let tls_rva = read_safe::<u32>(opt + 0x70 + 9 * 8)? as usize;
    if tls_rva == 0 {
        return None;
    }
    let addr_of_index = read_safe::<u64>(base + tls_rva + 0x10)? as usize;
    read_safe::<u32>(addr_of_index)
}

fn tls_array() -> usize {
    let tls: usize;
    unsafe {
        std::arch::asm!("mov {}, qword ptr gs:[0x58]", out(reg) tls, options(nostack, readonly, preserves_flags));
    }
    tls
}

/// Called from the Unlock hook while this thread holds the natives lock: the game's TLS block of
/// this thread has the lock owner id at +0x1454. A slot must match 3 times before it is used.
fn discover_tls_slot(b: usize) {
    if sdk::title_tls_index().is_some() {
        return;
    }
    let tries = TLS_TRIES.fetch_add(1, Ordering::Relaxed);
    if tries > 20_000 {
        return;
    }
    let Some(word) = read_safe::<u64>(b + RVA_NATIVES_LOCK) else { return };
    let owner = (word >> 32) as u32;
    if owner == u32::MAX {
        return;
    }
    let tls = tls_array();
    if !is_valid_ptr(tls) {
        return;
    }
    let matches = |i: u32| -> bool {
        let Some(blk) = read_safe::<usize>(tls + i as usize * 8).filter(|&p| is_valid_ptr(p)) else {
            return false;
        };
        if read_safe::<u32>(blk + 0x1454) != Some(owner) {
            return false;
        }
        owner != 0 || read_safe::<usize>(blk + 0x1470).is_some_and(is_valid_ptr)
    };
    let pe = PE_TLS_INDEX.load(Ordering::Relaxed);
    let found = if pe != u32::MAX && pe < 1088 && matches(pe) {
        Some(pe)
    } else {
        (0..128u32).find(|&i| matches(i))
    };
    let Some(i) = found else {
        if tries == 2000 {
            sdk::log_both(&format!("TLS slot still not found after 2000 tries (PE index {pe}, owner {owner:#x})"));
        }
        return;
    };
    if TLS_CANDIDATE.swap(i, Ordering::AcqRel) == i {
        if TLS_HITS.fetch_add(1, Ordering::AcqRel) + 1 >= 3 {
            sdk::set_title_tls_index(i);
            sdk::log_both(&format!("game TLS slot {i} (PE directory says {pe}), owner id {owner:#x}"));
        }
    } else {
        TLS_HITS.store(1, Ordering::Release);
    }
}

// ============================================================================
// Script-thread Unlock hook: wheel redraws and the 16 ms tick
// ============================================================================

unsafe fn tick_locked(now: u64) {
    wheel::tick_safety_locked(now);
    let can = config::enabled() && WHEEL_READY.load(Ordering::Acquire) && items::count() > 0;
    wheel::set_can_open(can);

    if let Some(wheel::Pick { slot, item: it, guest }) = wheel::take_pending_pick() {
        let json = serde_json::json!({ "slot": slot + 1, "id": it.id, "label": it.label }).to_string();
        let rc = sdk::emit(if guest { "mod_wheel.guest_pick" } else { "mod_wheel.tab_pick" }, &json);
        sdk::log_both(&format!("picked slot {} '{}' ({}) -> event rc={rc}", slot + 1, it.label, it.group));
        wheel::picks_logged().fetch_add(1, Ordering::Relaxed);
    }
    static SAID: std::sync::Mutex<(bool, String, usize, usize)> = std::sync::Mutex::new((false, String::new(), 0, 0));
    let focus = wheel::guest_focus();
    if let Ok(mut said) = SAID.lock()
        && *said != focus
    {
        sdk::emit("mod_wheel.guest_focus", &serde_json::json!({ "open": focus.0, "id": focus.1, "tab": focus.2, "page": focus.3 }).to_string());
        *said = focus;
    }

    let n = TICKS.fetch_add(1, Ordering::Relaxed);
    if n == 0 {
        sdk::log("first script tick seen under the natives lock");
    }
}

extern "win64" fn hook_unlock(lock_ptr: usize) {
    let b = rva::base();
    if b != 0 && lock_ptr == b + RVA_NATIVES_LOCK {
        discover_tls_slot(b);
        if sdk::title_tls_index().is_some() {
            wheel::redraw_if_needed_locked();
            let now = now_ms();
            let prev = LAST_TICK_MS.load(Ordering::Relaxed);
            if now.saturating_sub(prev) >= 16
                && LAST_TICK_MS.compare_exchange(prev, now, Ordering::AcqRel, Ordering::Relaxed).is_ok()
            {
                let entered = IN_TICK.with(|c| if c.get() { false } else { c.set(true); true });
                if entered {
                    unsafe { tick_locked(now) };
                    IN_TICK.with(|c| c.set(false));
                }
            }
        }
    }
    let orig = ORIG_UNLOCK.load(Ordering::Acquire);
    if orig != 0 {
        let f: extern "win64" fn(usize) = unsafe { std::mem::transmute(orig) };
        f(lock_ptr);
    }
}

// ============================================================================
// Hook placement, TAMED wait and watchdog (background thread)
// ============================================================================

struct Placed {
    spec: HookSpec,
    /// First bytes at the target right after we placed the hook.
    ours: [u8; 14],
    /// The previous owner's destination (what our hook calls on).
    prev: usize,
    rechains: u32,
    warned: bool,
}

fn read14(addr: usize) -> [u8; 14] {
    read_safe::<[u8; 14]>(addr).unwrap_or([0; 14])
}

fn jump_dest(at: usize, b: &[u8; 14]) -> Option<usize> {
    if b[0] == 0xE9 {
        let rel = i32::from_le_bytes([b[1], b[2], b[3], b[4]]) as isize;
        return Some((at + 5).wrapping_add_signed(rel));
    }
    if b[0..6] == [0xFF, 0x25, 0, 0, 0, 0] {
        return Some(u64::from_le_bytes(b[6..14].try_into().unwrap()) as usize);
    }
    None
}

fn place(base: usize, spec: HookSpec) -> Option<Placed> {
    let target = base + spec.rva;
    let before = read14(target);
    match unsafe { detour::detour_or_chain(target, spec.entry, &[], spec.hook, spec.orig) } {
        Ok(mode) => {
            let prev = spec.orig.load(Ordering::Acquire);
            let first = if before[..spec.entry.len().min(14)] == spec.entry[..spec.entry.len().min(14)] {
                "stock".to_string()
            } else {
                format!("{:02x?}", &before[..6])
            };
            sdk::log_both(&format!("hooked {} +{:#010x} ({mode}; was {first})", spec.name, spec.rva));
            Some(Placed { spec, ours: read14(target), prev, rechains: 0, warned: false })
        }
        Err(e) => {
            sdk::log(&format!("could not hook {} +{:#010x} yet: {e}", spec.name, spec.rva));
            None
        }
    }
}

fn place_all(base: usize, specs: Vec<HookSpec>, retry_for: Duration) -> Vec<Placed> {
    let t0 = Instant::now();
    let mut todo = specs;
    let mut done = Vec::new();
    loop {
        let mut left = Vec::new();
        for s in todo {
            match place(base, s) {
                Some(p) => done.push(p),
                None => left.push(s),
            }
        }
        todo = left;
        if todo.is_empty() || t0.elapsed() >= retry_for {
            break;
        }
        std::thread::sleep(Duration::from_millis(500));
    }
    for s in &todo {
        sdk::log_both(&format!("FAILED to hook {} +{:#010x}; the MODS tab stays off", s.name, s.rva));
    }
    done
}

fn module_loaded(name: &[u8]) -> bool {
    !unsafe { GetModuleHandleA(name.as_ptr()) }.is_null()
}

/// Waits until TAMED's hooks on the shared wheel functions are in and have stopped changing.
fn wait_for_tamed(base: usize, specs: &[HookSpec]) -> &'static str {
    let wait_max = Duration::from_secs(config::WAIT_FOR_TAMED_S.load(Ordering::Acquire) as u64);
    let settle = Duration::from_secs(config::SETTLE_S.load(Ordering::Acquire) as u64);
    let t0 = Instant::now();
    let mut last: Vec<[u8; 14]> = specs.iter().map(|s| read14(base + s.rva)).collect();
    let mut last_change = Instant::now();
    let pad = specs.iter().position(|s| s.name == "PadSetButton");
    loop {
        std::thread::sleep(Duration::from_millis(250));
        let cur: Vec<[u8; 14]> = specs.iter().map(|s| read14(base + s.rva)).collect();
        for (i, s) in specs.iter().enumerate() {
            if cur[i] != last[i] {
                sdk::log(&format!(
                    "{} +{:#010x} changed by another mod: {:02x?}",
                    s.name, s.rva, &cur[i][..6]
                ));
                last_change = Instant::now();
            }
        }
        last = cur;
        let tamed = module_loaded(b"TAMED.asi\0") || module_loaded(b"tamed.asi\0");
        let pad_hooked = pad.is_some_and(|i| {
            let e = specs[i].entry;
            last[i][..e.len()] != *e
        });
        let quiet = last_change.elapsed() >= settle;
        if tamed && pad_hooked && quiet {
            return "TAMED's hooks are in";
        }
        if !tamed && t0.elapsed() >= Duration::from_secs(20) && quiet {
            return "TAMED is not loaded";
        }
        if t0.elapsed() >= wait_max {
            return if tamed { "gave up waiting for TAMED's hooks (timeout)" } else { "timeout" };
        }
    }
}

fn watchdog(base: usize, placed: &mut [Placed]) {
    for p in placed.iter_mut() {
        let target = base + p.spec.rva;
        let cur = read14(target);
        if cur == p.ours {
            continue;
        }
        let stock = cur[..p.spec.entry.len()] == *p.spec.entry;
        let back_to_prev = jump_dest(target, &cur).is_some_and(|d| d == p.prev);
        if (stock || back_to_prev) && p.rechains < 5 {
            p.rechains += 1;
            sdk::log_both(&format!(
                "{} +{:#010x}: our hook was removed ({}); placing it again ({}/5)",
                p.spec.name,
                p.spec.rva,
                if stock { "function restored" } else { "the previous hook was written back" },
                p.rechains
            ));
            if let Some(np) = place(base, p.spec) {
                p.ours = np.ours;
                p.prev = np.prev;
            }
        } else if !p.warned {
            p.warned = true;
            sdk::log(&format!(
                "{} +{:#010x}: another mod patched over our hook ({:02x?}); assuming it chains on to us",
                p.spec.name,
                p.spec.rva,
                &cur[..6]
            ));
            p.ours = cur;
        }
    }
}

fn installer(base: usize) {
    let unlock = HookSpec {
        name: "Unlock",
        rva: RVA_UNLOCK,
        entry: ENTRY_UNLOCK,
        hook: hook_unlock as *const () as usize,
        orig: &ORIG_UNLOCK,
    };
    let mut early = vec![unlock];
    early.extend(wheel::early_hooks());
    early.extend(tab_pill::early_hooks());
    let mut placed = place_all(base, early, Duration::from_secs(60));

    let specs = wheel::wheel_hooks();
    let why = wait_for_tamed(base, &specs);
    sdk::log_both(&format!("placing the wheel hooks: {why}"));
    let mut wheel_placed = place_all(base, specs.clone(), Duration::from_secs(10));
    if wheel_placed.len() == specs.len() {
        wheel::resolve_raw_after_install();
        WHEEL_READY.store(true, Ordering::Release);
        sdk::log_both("MODS tab ready: hold L1, go to ITEMS, press R1 once more");
    } else {
        sdk::log_both("MODS tab OFF: not every wheel hook could be placed");
    }
    placed.append(&mut wheel_placed);

    let mut beat = 0u32;
    loop {
        std::thread::sleep(Duration::from_secs(2));
        if config::WATCHDOG.load(Ordering::Acquire) {
            watchdog(base, &mut placed);
        }
        beat += 1;
        if beat % 150 == 0 {
            sdk::log(&format!(
                "alive: {} entries, ticks {}, picks {}, tls {:?}",
                items::count(),
                TICKS.load(Ordering::Relaxed),
                wheel::picks_logged().load(Ordering::Relaxed),
                sdk::title_tls_index()
            ));
        }
    }
}

// ============================================================================
// VISE events from mod_wheel.luau
// ============================================================================

unsafe extern "C" fn on_tab_event(_user: *mut c_void, _name: StrView, payload: StrView) {
    let json = unsafe { payload.as_string() };
    match items::parse(&json) {
        Ok(list) => {
            let labels: Vec<String> = list.iter().map(|i| i.label.clone()).collect();
            if items::set(list) {
                wheel::items_changed();
                sdk::log(&format!("entries now: {labels:?}"));
            }
        }
        Err(e) => sdk::log(&format!("mod_wheel.tab refused: {e}")),
    }
}

/// Another plugin has the whole wheel for a while: `mod_wheel.guest` {tabs:[{name, items:[{id,label,mod,icon}]}]}, at least
/// every 2 s, no tabs when over. It hears `mod_wheel.guest_focus` {open,id,tab,page} and `mod_wheel.guest_pick` {slot,id,label}.
unsafe extern "C" fn on_guest_event(_user: *mut c_void, _name: StrView, payload: StrView) {
    match items::parse_guest(&unsafe { payload.as_string() }) {
        Ok(tabs) => wheel::guest_changed(tabs, now_ms()),
        Err(e) => sdk::log(&format!("mod_wheel.guest refused: {e}")),
    }
}

unsafe extern "C" fn on_guest_turn_event(_user: *mut c_void, _name: StrView, payload: StrView) {
    let json = unsafe { payload.as_string() };
    let d = serde_json::from_str::<serde_json::Value>(&json).ok().and_then(|v| v.get("d").and_then(|d| d.as_i64())).unwrap_or(0);
    wheel::guest_turn(d.signum());
}

unsafe extern "C" fn on_stick_event(_user: *mut c_void, _name: StrView, payload: StrView) {
    let json = unsafe { payload.as_string() };
    let on = serde_json::from_str::<serde_json::Value>(&json)
        .ok()
        .and_then(|v| v.get("on").and_then(|b| b.as_bool()))
        .unwrap_or(false);
    wheel::set_stick(on);
}

// ============================================================================
// VISE entry points
// ============================================================================

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vise_plugin_init(host: *const HostApi, info: *mut PluginInfo) -> i32 {
    if host.is_null() {
        return vise::VISE_ERR_INVALID_ARG;
    }
    if !info.is_null() {
        unsafe {
            (*info).size = std::mem::size_of::<PluginInfo>() as u32;
            (*info).abi_major = vise::ABI_MAJOR;
            (*info).abi_minor = vise::ABI_MINOR;
            (*info).name = StrView::from_str("mods-tab");
            (*info).version = StrView::from_str(VERSION);
            (*info).author = StrView::from_str("GTA Modding project (port of Lucia Emotes, GPL-3)");
        }
    }
    let h = unsafe { &*host };
    if h.abi_major != vise::ABI_MAJOR
        || h.abi_minor < vise::ABI_MINOR
        || (h.size as usize) < std::mem::size_of::<HostApi>()
    {
        return vise::VISE_ERR_ABI_MISMATCH;
    }
    if INITIALIZED.swap(true, Ordering::AcqRel) {
        return vise::VISE_OK;
    }
    let _ = now_ms();
    sdk::set_host(host);
    sdk::open_log();
    let cfg = config::load();

    let mut ti = vise::TargetImageInfo {
        size: std::mem::size_of::<vise::TargetImageInfo>() as u32,
        coff_timestamp: 0,
        base_address: 0,
        image_size: 0,
        build: StrView::empty(),
    };
    let rc = unsafe { (h.target_image)(h.ctx, &mut ti) };
    let build = unsafe { ti.build.as_string() };
    sdk::log_both(&format!(
        "{VERSION} starting: {cfg}; game image rc={rc} base={:#x} build='{build}'",
        ti.base_address
    ));

    for (name, f) in [
        ("mod_wheel.tab", on_tab_event as vise::EventFn),
        ("mod_wheel.stick", on_stick_event as vise::EventFn),
        ("mod_wheel.guest", on_guest_event as vise::EventFn),
        ("mod_wheel.guest_turn", on_guest_turn_event as vise::EventFn),
    ] {
        let mut hd = Handle::default();
        let r = unsafe { (h.subscribe_event)(h.ctx, StrView::from_str(name), f, std::ptr::null_mut(), &mut hd) };
        if r != vise::VISE_OK {
            sdk::log_both(&format!("could not listen for {name} (rc={r})"));
        }
    }

    if !config::enabled() {
        sdk::log_both("off in mods-tab.ini (enabled=0); no hooks placed");
        return vise::VISE_OK;
    }
    if rc != vise::VISE_OK || ti.base_address == 0 {
        sdk::log_both("no game image; no hooks placed");
        return vise::VISE_OK;
    }
    let base = ti.base_address as usize;
    rva::BASE.store(base, Ordering::Release);
    let pe = pe_tls_index(base);
    if let Some(i) = pe {
        PE_TLS_INDEX.store(i, Ordering::Release);
    }
    sdk::log(&format!("PE TLS index: {pe:?}"));
    if !rva::verify_prologues(base) {
        sdk::log("some prologues differ from 1.0.2.1 (see lines above); hooks only go where bytes match or another mod's jump is");
    }
    std::thread::spawn(move || installer(base));
    vise::VISE_OK
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vise_plugin_shutdown(_host: *const HostApi) {
    // Hooks stay (other mods may chain onto them); just stop acting.
    config::ENABLED.store(false, Ordering::Release);
    sdk::log("shutdown: MODS tab off");
}
