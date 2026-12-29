//! The up to 8 entries shown on the MODS tab. The Luau script (`mod_wheel.luau`) decides what
//! fits where the player is and sends the list as the VISE event `mod_wheel.tab`.

use std::sync::Mutex;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicUsize, Ordering};

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Item {
    pub id: String,
    pub label: String,
    pub group: String,
    pub icon: u64,
}

/// What the tiles show now.
static ITEMS: Mutex<Vec<Item>> = Mutex::new(Vec::new());
/// The MODS tab's own entries.
static BASE: Mutex<Vec<Item>> = Mutex::new(Vec::new());
static COUNT: AtomicUsize = AtomicUsize::new(0);
static GENERATION: AtomicU32 = AtomicU32::new(0);

#[inline]
pub fn count() -> usize {
    COUNT.load(Ordering::Acquire)
}

pub fn generation() -> u32 {
    GENERATION.load(Ordering::Acquire)
}

pub fn get(slot: usize) -> Option<Item> {
    ITEMS.lock().ok()?.get(slot).cloned()
}

pub fn label(slot: usize) -> String {
    get(slot).map(|i| i.label).unwrap_or_default()
}

pub fn group(slot: usize) -> String {
    get(slot).map(|i| i.group).unwrap_or_default()
}

pub fn icon(slot: usize) -> u64 {
    get(slot).map(|i| i.icon).unwrap_or(0)
}

// A guest: another plugin that has the whole wheel for a while, with tabs of its own (event `mod_wheel.guest`).
struct Guest {
    tabs: Vec<(String, Vec<Item>)>,
    heard_ms: u64,
}
static GUEST: Mutex<Option<Guest>> = Mutex::new(None);
static ACTIVE: AtomicBool = AtomicBool::new(false);
static TAB: AtomicUsize = AtomicUsize::new(0);
static TABS: AtomicUsize = AtomicUsize::new(0);
static PAGE: AtomicUsize = AtomicUsize::new(0);
/// A guest says every second that it is still there.
const GUEST_SILENT_MS: u64 = 3000;

fn guest_lock() -> std::sync::MutexGuard<'static, Option<Guest>> {
    GUEST.lock().unwrap_or_else(|e| e.into_inner())
}

/// The wheel that is open now is the guest's.
#[inline]
pub fn guest_active() -> bool {
    ACTIVE.load(Ordering::Acquire)
}
pub fn guest_tab() -> usize {
    TAB.load(Ordering::Acquire)
}
pub fn guest_tabs() -> usize {
    TABS.load(Ordering::Acquire)
}
/// (page, pages), counted from 1.
pub fn guest_pages() -> (usize, usize) {
    let n = guest_lock().as_ref().and_then(|g| g.tabs.get(guest_tab())).map_or(0, |t| t.1.len());
    let pages = n.div_ceil(8).max(1);
    (PAGE.load(Ordering::Acquire).min(pages - 1) + 1, pages)
}
pub fn guest_tab_name(i: usize) -> String {
    guest_lock().as_ref().and_then(|g| g.tabs.get(i)).map(|t| t.0.clone()).unwrap_or_default()
}

/// Works out what the tiles show. True when that changed.
fn publish() -> bool {
    let list: Vec<Item> = if guest_active() {
        let g = guest_lock();
        g.as_ref()
            .and_then(|g| g.tabs.get(guest_tab()))
            .map(|t| {
                let page = PAGE.load(Ordering::Acquire).min(t.1.len().div_ceil(8).max(1) - 1);
                t.1.iter().skip(page * 8).take(8).cloned().collect()
            })
            .unwrap_or_default()
    } else {
        BASE.lock().unwrap_or_else(|e| e.into_inner()).clone()
    };
    let mut g = ITEMS.lock().unwrap_or_else(|e| e.into_inner());
    if *g == list {
        return false;
    }
    COUNT.store(list.len(), Ordering::Release);
    *g = list;
    GENERATION.fetch_add(1, Ordering::AcqRel);
    true
}

/// `{"tabs":[{"name":"NEXT","items":[...]}, ...]}`; no tabs = the guest is done.
pub fn parse_guest(json: &str) -> Result<Vec<(String, Vec<Item>)>, String> {
    let v: serde_json::Value = serde_json::from_str(json).map_err(|e| format!("bad JSON: {e}"))?;
    let mut out = Vec::new();
    for t in v.get("tabs").and_then(|t| t.as_array()).into_iter().flatten().take(12) {
        let items: Vec<Item> = t.get("items").and_then(|i| i.as_array()).into_iter().flatten().take(200).filter_map(item).collect();
        let name = text(t.get("name"), 24);
        if !items.is_empty() && !name.is_empty() {
            out.push((name, items));
        }
    }
    Ok(out)
}

/// Stores what the guest offers. True when what is on the screen changed.
pub fn set_guest(tabs: Vec<(String, Vec<Item>)>, now: u64) -> bool {
    let n = tabs.len();
    *guest_lock() = if n == 0 { None } else { Some(Guest { tabs, heard_ms: now }) };
    TABS.store(n, Ordering::Release);
    if guest_active() {
        if TAB.load(Ordering::Acquire) >= n {
            TAB.store(0, Ordering::Release);
            PAGE.store(0, Ordering::Release);
        }
        return n > 0 && publish();
    }
    false
}
pub fn guest_here(now: u64) -> bool {
    guest_lock().as_ref().is_some_and(|g| now.saturating_sub(g.heard_ms) < GUEST_SILENT_MS)
}
/// Decided when L1 goes down, and true for as long as the wheel is open.
pub fn guest_begin(on: bool) -> bool {
    let was = ACTIVE.swap(on, Ordering::AcqRel);
    TAB.store(0, Ordering::Release);
    PAGE.store(0, Ordering::Release);
    publish() || was != on
}
pub fn guest_next_tab() {
    let n = guest_tabs().max(1);
    TAB.store((guest_tab() + 1) % n, Ordering::Release);
    PAGE.store(0, Ordering::Release);
    publish();
}
pub fn guest_turn(d: i64) -> bool {
    let (page, pages) = guest_pages();
    if !guest_active() || pages < 2 {
        return false;
    }
    PAGE.store((page as i64 - 1 + d).rem_euclid(pages as i64) as usize, Ordering::Release);
    publish()
}

/// Each entry has one action (no LT/RT variants).
#[inline]
pub fn variant_count(_slot: usize) -> usize {
    1
}

fn parse_icon(v: &serde_json::Value) -> u64 {
    match v {
        serde_json::Value::String(s) => {
            let t = s.trim();
            let t = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")).unwrap_or(t);
            u64::from_str_radix(t, 16).unwrap_or(0)
        }
        serde_json::Value::Number(n) => n.as_u64().unwrap_or(0),
        _ => 0,
    }
}

fn text(v: Option<&serde_json::Value>, max: usize) -> String {
    v.and_then(|x| x.as_str())
        .unwrap_or("")
        .chars()
        .filter(|c| !c.is_control())
        .take(max)
        .collect()
}

fn item(e: &serde_json::Value) -> Option<Item> {
    let it = Item {
        id: text(e.get("id"), 64),
        label: text(e.get("label"), 60),
        group: text(e.get("mod"), 40),
        icon: e.get("icon").map(parse_icon).unwrap_or(0),
    };
    (!it.label.is_empty()).then_some(it)
}

/// Parses a `mod_wheel.tab` payload. Accepts `items` as a JSON array or as an object with
/// keys "1".."8" (how an array with holes can arrive from Luau).
pub fn parse(json: &str) -> Result<Vec<Item>, String> {
    let v: serde_json::Value = serde_json::from_str(json).map_err(|e| format!("bad JSON: {e}"))?;
    let list: Vec<serde_json::Value> = match v.get("items") {
        Some(serde_json::Value::Array(a)) => a.clone(),
        Some(serde_json::Value::Object(o)) => {
            let mut kv: Vec<(usize, serde_json::Value)> = o
                .iter()
                .filter_map(|(k, v)| k.parse::<usize>().ok().map(|n| (n, v.clone())))
                .collect();
            kv.sort_by_key(|(n, _)| *n);
            kv.into_iter().map(|(_, v)| v).collect()
        }
        None | Some(serde_json::Value::Null) => Vec::new(),
        Some(_) => return Err("items is not a list".into()),
    };
    let mut out = Vec::new();
    for e in list.iter().take(8) {
        out.extend(item(e));
    }
    Ok(out)
}

/// Stores a new list. Returns true when it differs from the current one.
pub fn set(list: Vec<Item>) -> bool {
    *BASE.lock().unwrap_or_else(|e| e.into_inner()) = list;
    publish()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_array_and_object() {
        let a = parse(r#"{"items":[{"id":"h","label":"Edit home","mod":"Homestead","icon":"0x00000000000000FF"},{"label":""}]}"#).unwrap();
        assert_eq!(a.len(), 1);
        assert_eq!(a[0].icon, 0xFF);
        assert_eq!(a[0].group, "Homestead");
        let b = parse(r#"{"items":{"2":{"label":"B"},"1":{"label":"A"}}}"#).unwrap();
        assert_eq!(b.iter().map(|i| i.label.as_str()).collect::<Vec<_>>(), ["A", "B"]);
        assert!(parse(r#"{"items":[]}"#).unwrap().is_empty());
        assert!(parse(r#"{}"#).unwrap().is_empty());
        assert!(parse("nope").is_err());
    }

    #[test]
    fn caps_at_eight_and_tracks_changes() {
        let many: Vec<String> = (0..12).map(|i| format!(r#"{{"label":"L{i}"}}"#)).collect();
        let j = format!(r#"{{"items":[{}]}}"#, many.join(","));
        let l = parse(&j).unwrap();
        assert_eq!(l.len(), 8);
        assert!(set(l.clone()));
        assert!(!set(l));
        assert_eq!(count(), 8);
        assert_eq!(label(7), "L7");
        assert_eq!(label(8), "");

        // a guest takes the wheel only while it is open, page by page, and gives it back
        let many: Vec<String> = (0..11).map(|i| format!(r#"{{"id":"n{i}","label":"N{i}"}}"#)).collect();
        let j = format!(r#"{{"tabs":[{{"name":"NEXT","items":[{}]}},{{"name":"CLOTHES","items":[{{"id":"c","label":"Shoes"}}]}},{{"name":"none","items":[]}}]}}"#, many.join(","));
        let g = parse_guest(&j).unwrap();
        assert_eq!(g.len(), 2);
        assert!(!set_guest(g.clone(), 1000));
        assert_eq!(label(0), "L0");
        assert!(guest_here(2000) && !guest_here(4001));
        assert!(guest_begin(true));
        assert_eq!((label(0).as_str(), count(), guest_pages()), ("N0", 8, (1, 2)));
        assert!(guest_turn(-1));
        assert_eq!((label(2).as_str(), count(), guest_pages()), ("N10", 3, (2, 2)));
        guest_next_tab();
        assert_eq!((label(0).as_str(), guest_pages()), ("Shoes", (1, 1)));
        assert!(!guest_turn(1));
        assert!(set_guest(g[..1].to_vec(), 5000));
        assert_eq!(label(0), "N0");
        assert!(guest_begin(false));
        assert_eq!(label(7), "L7");
        set_guest(Vec::new(), 6000);
        assert!(!guest_here(6000));
    }
}
