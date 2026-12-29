//! `plugins\mods-tab.ini` (optional; every key has a default).

use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::Mutex;

pub static ENABLED: AtomicBool = AtomicBool::new(true);
/// Use the pictures the Luau script loads as tile icons (else a stock icon).
pub static ICONS: AtomicBool = AtomicBool::new(true);
/// Longest wait for TAMED's wheel hooks before ours go in.
pub static WAIT_FOR_TAMED_S: AtomicU32 = AtomicU32::new(150);
/// Quiet time after the last hook change seen on the wheel functions.
pub static SETTLE_S: AtomicU32 = AtomicU32::new(8);
/// Re-chain our hooks if another mod restores the function underneath them.
pub static WATCHDOG: AtomicBool = AtomicBool::new(true);
static TAB_LABEL: Mutex<String> = Mutex::new(String::new());

#[inline]
pub fn enabled() -> bool {
    ENABLED.load(Ordering::Acquire)
}

pub fn tab_label() -> String {
    let g = TAB_LABEL.lock().unwrap_or_else(|e| e.into_inner());
    if g.is_empty() { "MODS".into() } else { g.clone() }
}

fn truthy(v: &str) -> bool {
    matches!(v.trim().to_ascii_lowercase().as_str(), "1" | "true" | "yes" | "on")
}

pub fn parse(text: &str) {
    for line in text.lines() {
        let line = line.split(['#', ';']).next().unwrap_or("").trim();
        let Some((k, v)) = line.split_once('=') else { continue };
        let (k, v) = (k.trim().to_ascii_lowercase(), v.trim());
        match k.as_str() {
            "enabled" => ENABLED.store(truthy(v), Ordering::Release),
            "icons" => ICONS.store(truthy(v), Ordering::Release),
            "watchdog" => WATCHDOG.store(truthy(v), Ordering::Release),
            "wait_for_tamed_s" => {
                if let Ok(n) = v.parse::<u32>() {
                    WAIT_FOR_TAMED_S.store(n.min(600), Ordering::Release);
                }
            }
            "settle_s" => {
                if let Ok(n) = v.parse::<u32>() {
                    SETTLE_S.store(n.min(120), Ordering::Release);
                }
            }
            "tab_label" => {
                let s: String = v.chars().filter(|c| !c.is_control()).take(24).collect();
                *TAB_LABEL.lock().unwrap_or_else(|e| e.into_inner()) = s;
            }
            _ => {}
        }
    }
}

pub fn load() -> String {
    let p = crate::sdk::plugin_dir().join("mods-tab.ini");
    match std::fs::read_to_string(&p) {
        Ok(t) => {
            parse(&t);
            format!("read {}", p.display())
        }
        Err(_) => "no mods-tab.ini, defaults".into(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn parses_keys() {
        parse("enabled = 0\nicons=no ; c\ntab_label=EXTRAS\nwait_for_tamed_s=9999\n");
        assert!(!enabled());
        assert!(!ICONS.load(Ordering::Acquire));
        assert_eq!(tab_label(), "EXTRAS");
        assert_eq!(WAIT_FOR_TAMED_S.load(Ordering::Acquire), 600);
        parse("enabled=1\nicons=1\ntab_label=\nwait_for_tamed_s=150");
        assert!(enabled());
        assert_eq!(tab_label(), "MODS");
    }
}
