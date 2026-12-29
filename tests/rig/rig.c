/* Offline rig for mods-tab.asi under Wine: fake VISE host + fake game image with the stock
 * prologues at the real 1.0.2.1 RVAs + a fake "TAMED" that hooks the five wheel functions
 * a second after start. Drives Unlock / UI event / pad calls like the wheel script would. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "vise.h"

static int fails;
#define CHECK(c, what) do { if (c) printf("ok   %s\n", what); else { printf("FAIL %s\n", what); fails++; } } while (0)

/* ---- fake host ---- */
static vise_event_fn subs[16]; static char subnames[16][64]; static int nsubs;
static char emit_name[64][64], emit_json[64][1024]; static volatile LONG nemits;
static char logs[400][300]; static volatile LONG nlogs;
static CRITICAL_SECTION cs;
static void VISE_CALL h_log(void *c, vise_log_level_t l, vise_str_view_t m)
{ (void)c; (void)l; EnterCriticalSection(&cs); if (nlogs < 400) { snprintf(logs[nlogs], 300, "%.*s", (int)m.len, m.data); printf("  [vise.log] %s\n", logs[nlogs]); nlogs++; } LeaveCriticalSection(&cs); }
static vise_status_t VISE_CALL h_sub(void *c, vise_str_view_t n, vise_event_fn fn, void *u, vise_handle_t *o)
{ (void)c; (void)u; snprintf(subnames[nsubs], 64, "%.*s", (int)n.len, n.data); subs[nsubs++] = fn; o->id = (uint32_t)nsubs; o->generation = 1; return VISE_OK; }
static vise_status_t VISE_CALL h_emit(void *c, vise_str_view_t n, vise_str_view_t p, uint32_t f)
{ (void)c; (void)f; LONG i = nemits; if (i < 64) { snprintf(emit_name[i], 64, "%.*s", (int)n.len, n.data); snprintf(emit_json[i], 1024, "%.*s", (int)p.len, p.data); printf("  [emit] %s %s\n", emit_name[i], emit_json[i]); nemits++; } return VISE_OK; }
static uint64_t g_base, g_size;
static vise_status_t VISE_CALL h_image(void *c, vise_target_image_info_v1 *o)
{ (void)c; o->base_address = g_base; o->image_size = g_size; o->coff_timestamp = 1; o->build.data = "1.0.2.1-fake"; o->build.len = 12; return VISE_OK; }
static void fire(const char *name, const char *payload)
{ for (int i = 0; i < nsubs; i++) if (!strcmp(subnames[i], name)) { vise_str_view_t n = { name, strlen(name) }, p = { payload, strlen(payload) }; subs[i](NULL, n, p); } }
static int log_has(const char *s)
{ int r = 0; EnterCriticalSection(&cs); for (int i = 0; i < nlogs; i++) if (strstr(logs[i], s)) { r = 1; break; } LeaveCriticalSection(&cs); return r; }
static int wait_log(const char *s, int ms) { for (int t = 0; t < ms; t += 50) { if (log_has(s)) return 1; Sleep(50); } return 0; }

/* ---- fake game image ---- */
#define RVA_UNLOCK 0x04D9DAB0u
#define RVA_NATIVES_LOCK 0x0AAD44E0u
#define RVA_TEXT 0x0375D280u
#define RVA_UIEV 0x056B6B10u
#define RVA_UIREP 0x0230C540u
#define RVA_FIELD 0x044D1200u
#define RVA_OBJ 0x044D11D0u
#define RVA_PUSH 0x01B96760u
#define RVA_PAD 0x0439EEB0u
#define RVA_TXTREF 0x00B851E0u
#define RVA_VIS 0x00B844A0u
#define RVA_ALPHA 0x0194F690u
#define RVA_STYLE 0x00669EF0u
#define RVA_INVAL 0x0076C100u
static uint8_t *img;
static void put(uint32_t rva, const char *hex)
{ uint8_t *p = img + rva; unsigned v; while (*hex) { while (*hex == ' ') hex++; if (!*hex) break; sscanf(hex, "%2x", &v); *p++ = (uint8_t)v; hex += 2; } }

static void build_image(void)
{
    g_size = 0x0AC00000ull;
    img = VirtualAlloc(NULL, g_size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    g_base = (uint64_t)img;
    /* minimal PE32+ header with a TLS directory whose AddressOfIndex holds 0 */
    img[0] = 'M'; img[1] = 'Z'; *(uint32_t *)(img + 0x3C) = 0x80;
    *(uint32_t *)(img + 0x80) = 0x4550; *(uint16_t *)(img + 0x98) = 0x20B;
    *(uint32_t *)(img + 0x98 + 0x70 + 9 * 8) = 0x1000;
    *(uint64_t *)(img + 0x1010) = g_base + 0x1100; *(uint32_t *)(img + 0x1100) = 0;
    put(RVA_UNLOCK, "48 8B 01 FF 49 10 C3");
    put(RVA_TEXT, "56 57 53 48 83 EC 40 45 31 C9 31 F6 48 83 C4 40 5B 5F 5E 31 C0 C3");
    put(RVA_UIEV, "41 56 56 57 53 5B 5F 5E 41 5E C3");
    put(RVA_UIREP, "56 57 53 48 83 EC 40 48 83 C4 40 5B 5F 5E C3");
    put(RVA_OBJ, "56 57 48 83 EC 28 48 89 C8 48 83 C4 28 5F 5E C3");
    put(RVA_FIELD, "56 57 48 83 EC 28 48 89 C8 48 83 C4 28 5F 5E C3");
    put(RVA_PUSH, "41 57 41 56 41 55 41 54 41 5C 41 5D 41 5E 41 5F C3");
    put(RVA_PAD, "B8 01 00 00 00 C4 E2 69 F7 C0 C3");
    put(RVA_TXTREF, "56 48 83 EC 20 48 89 CE 48 83 C4 20 5E 31 C0 C3");
    put(RVA_VIS, "56 48 83 EC 20 38 91 54 01 00 00 48 83 C4 20 5E C3");
    put(RVA_ALPHA, "56 48 83 EC 20 38 91 57 01 00 00 48 83 C4 20 5E C3");
    put(RVA_STYLE, "56 53 48 83 EC 28 89 D3 48 89 CE 48 83 C4 28 5B 5E C3");
    put(RVA_INVAL, "56 57 53 48 83 EC 20 8B 81 4C 01 00 00 48 83 C4 20 5B 5F 5E C3");
}

/* ---- fake TAMED: E9 hooks that count calls and pass on ---- */
typedef uint64_t (*fn4)(uint64_t, uint64_t, uint64_t, uint64_t);
static fn4 t_orig[5];
static volatile LONG tamed_rb_calls, tamed_rb_last = -1, tamed_ev_calls, tamed_text_calls;
static uint64_t t_text(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { tamed_text_calls++; return t_orig[0](a, b, c, d); }
static uint64_t t_ev(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { tamed_ev_calls++; return t_orig[1](a, b, c, d); }
static uint64_t t_rep(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { return t_orig[2](a, b, c, d); }
static uint64_t t_push(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { return t_orig[3](a, b, c, d); }
static uint64_t t_pad(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { if (b == 3) { tamed_rb_calls++; tamed_rb_last = (LONG)c; } return t_orig[4](a, b, c, d); }
static uint8_t tamed_e9[5][5];
static void tamed_hook(int k, uint32_t rva, int len, void *cfn)
{
    uint8_t *t = img + rva, *tr = img + 0x0A000000 + k * 64, *relay = tr + 32;
    memcpy(tr, t, len);
    tr[len] = 0xFF; tr[len + 1] = 0x25; memset(tr + len + 2, 0, 4); *(uint64_t *)(tr + len + 6) = (uint64_t)(t + len);
    relay[0] = 0xFF; relay[1] = 0x25; memset(relay + 2, 0, 4); *(uint64_t *)(relay + 6) = (uint64_t)cfn;
    t_orig[k] = (fn4)tr;
    uint8_t p[5] = { 0xE9 }; int32_t rel = (int32_t)(relay - (t + 5)); memcpy(p + 1, &rel, 4);
    memcpy(t, p, 5); memcpy(tamed_e9[k], p, 5);
    FlushInstructionCache(GetCurrentProcess(), t, 5);
}

/* ---- a game TLS block for this thread: slot 20 of a copied TLS array (PE says 0) ---- */
static uint8_t tlsblk[0x2000];
static uint64_t tls_arr[128];
static void install_fake_tls(void)
{
    uint64_t *orig;
    __asm__ volatile("mov %%gs:0x58, %0" : "=r"(orig));
    for (int i = 0; i < 4; i++) tls_arr[i] = orig ? orig[i] : 0;
    tls_arr[20] = (uint64_t)tlsblk;
    uint64_t *mine = tls_arr;
    __asm__ volatile("mov %0, %%gs:0x58" : : "r"(mine) : "memory");
}
static fn4 F(uint32_t rva) { return (fn4)(img + rva); }
static void unlock_n(int n) { for (int i = 0; i < n; i++) { F(RVA_UNLOCK)(g_base + RVA_NATIVES_LOCK, 0, 0, 0); Sleep(20); } }

/* fake WeaponWheelRoot */
static uint8_t root[0x200], typeobj[16], slotsbuf[64];
static uint32_t wheel_hash = 0xAAE9639Cu;
static void field(uint32_t off) { F(RVA_UIEV)(1, (uint64_t)&wheel_hash, (uint64_t)(root + off), 0); }
static void pad(uint32_t btn, uint32_t down) { F(RVA_PAD)(0x5000, btn, down, 0); }

static int emitted(LONG from, const char *name, const char *part)
{ for (LONG i = from; i < nemits; i++) if (!strcmp(emit_name[i], name) && strstr(emit_json[i], part)) return 1; return 0; }
static LONG synth;
/* L1 goes down, the wheel opens on `tab`; the game moves to ITEMS when it sees R1 go down, as in the real one */
static int open_wheel(uint32_t tab, int polls)
{
    uint32_t last = 0; synth = 0;
    *(uint32_t *)(root + 0x104) = tab; *(uint32_t *)(root + 0xFC) = 0;
    pad(2, 1); pad(3, 0); Sleep(30);
    field(0x104); field(0xFC);
    for (int i = 0; i < polls; i++) {
        pad(2, 1); pad(3, 0);
        if (tamed_rb_last == 1 && !last) { synth++; *(uint32_t *)(root + 0x104) = 1; field(0x104); }
        last = (uint32_t)tamed_rb_last;
        Sleep(10); if (i % 4 == 0) { field(0x104); F(RVA_UNLOCK)(g_base + RVA_NATIVES_LOCK, 0, 0, 0); }
    }
    return log_has("guest's tabs after") || 1;
}
static void focus(uint32_t f) { *(uint32_t *)(root + 0xFC) = f; field(0xFC); }
static void close_wheel(void) { focus(0xA); pad(2, 0); unlock_n(3); }

int main(int argc, char **argv)
{
    (void)argc;
    InitializeCriticalSection(&cs);
    build_image();
    CHECK(LoadLibraryA(argv[2]) != NULL, "fake TAMED.asi loaded");

    /* lock word: owner id in the high half; this thread's TLS block holds the same id */
    *(uint64_t *)(img + RVA_NATIVES_LOCK) = (uint64_t)0x1234 << 32 | 1;
    *(uint32_t *)(tlsblk + 0x1454) = 0x1234;
    *(uint64_t *)(tlsblk + 0x1470) = (uint64_t)root; /* any non-zero script ctx */
    install_fake_tls();

    HMODULE m = LoadLibraryA(argv[1]);
    CHECK(m != NULL, "mods-tab.asi loads");
    if (!m) return 1;
    typedef vise_status_t (VISE_CALL *init_fn)(const vise_host_api_v1 *, vise_plugin_info_v1 *);
    init_fn init = (init_fn)GetProcAddress(m, "vise_plugin_init");
    CHECK(init && GetProcAddress(m, "vise_plugin_shutdown"), "exports vise_plugin_init / shutdown");

    vise_host_api_v1 host; memset(&host, 0, sizeof host);
    host.size = sizeof host; host.abi_major = 1; host.abi_minor = 2;
    host.log = h_log; host.subscribe_event = h_sub; host.emit_event = h_emit; host.target_image = h_image;
    vise_plugin_info_v1 info; memset(&info, 0, sizeof info);
    CHECK(init(&host, &info) == VISE_ERR_ABI_MISMATCH, "refuses a host older than ABI 1.3");
    host.abi_minor = 10;
    CHECK(init(&host, &info) == VISE_OK, "init OK on ABI 1.10");
    CHECK(info.abi_major == 1 && info.abi_minor == 3, "reports ABI 1.3");
    CHECK(nsubs == 4, "listens for mod_wheel.tab, stick, guest and guest_turn");

    CHECK(wait_log("hooked WidgetApplyStyle", 5000), "early hooks placed at start (Unlock, text refresh, 3 widget functions)");
    CHECK(img[RVA_PAD] == 0xB8, "wheel hooks wait (PadSetButton untouched before TAMED)");

    Sleep(1000);
    tamed_hook(0, RVA_TEXT, 12, t_text);
    tamed_hook(1, RVA_UIEV, 5, t_ev);
    tamed_hook(2, RVA_UIREP, 7, t_rep);
    tamed_hook(3, RVA_PUSH, 8, t_push);
    tamed_hook(4, RVA_PAD, 10, t_pad);
    printf("  (fake TAMED hooked the five wheel functions)\n");

    CHECK(wait_log("placing the wheel hooks: TAMED's hooks are in", 15000), "waits for TAMED, then places the wheel hooks");
    CHECK(wait_log("MODS tab ready", 5000), "MODS tab ready");
    CHECK(log_has("hooked PadSetButton +0x0439eeb0 (chained-e9") , "PadSetButton chained in front of TAMED");
    CHECK(log_has("hooked UiEvent +0x056b6b10 (chained-e9"), "UiEvent chained in front of TAMED");

    unlock_n(6);
    CHECK(log_has("game TLS slot 20 (PE directory says 0)"), "finds the game TLS slot from the natives lock owner (PE index wrong, like TAMED saw)");

    fire("mod_wheel.tab", "{\"items\":[{\"id\":\"homestead_edit\",\"label\":\"Edit home\",\"mod\":\"Homestead\",\"icon\":\"0x0000000000000000\"},"
                          "{\"id\":\"hair\",\"label\":\"Tie / untie hair\",\"mod\":\"Tie Up Hair\"},{\"id\":\"scene\",\"label\":\"Street Scene\",\"mod\":\"Street Scene\"}]}");
    unlock_n(3);

    /* root that passes is_root(): two quick-use objects of the same script type, slot arrays */
    *(uint64_t *)typeobj = 0x0000002000000040ull;
    *(uint64_t *)(root + 0x190) = (uint64_t)typeobj; *(uint64_t *)(root + 0x1A0) = (uint64_t)typeobj;
    *(uint64_t *)(root + 0x18) = (uint64_t)slotsbuf; *(uint64_t *)(root + 0x20) = (uint64_t)slotsbuf;
    *(uint32_t *)(root + 0x104) = 1; /* game tab index: ITEMS */
    *(uint32_t *)(root + 0xFC) = 0;
    LONG ev0 = tamed_ev_calls;
    field(0x110); field(0x114); field(0x118);
    CHECK(tamed_ev_calls > ev0, "UI events still reach TAMED");

    /* hold L1, R1 up seen on ITEMS, then R1 down: enter MODS, R1 swallowed */
    pad(2, 1); pad(3, 0); Sleep(120);
    pad(3, 1);
    CHECK(tamed_rb_last == 0, "R1 on ITEMS is swallowed (TAMED sees it released, stays on ITEMS)");
    pad(3, 0);
    unlock_n(2);

    /* point at slot 3 (index 2) after 150 ms, then close the wheel */
    Sleep(200);
    *(uint32_t *)(root + 0xFC) = 2; field(0xFC);
    *(uint32_t *)(root + 0xFC) = 0xA; field(0xFC);
    pad(2, 0);
    LONG before = nemits;
    unlock_n(3);
    int found = 0;
    for (LONG i = before; i < nemits; i++) if (!strcmp(emit_name[i], "mod_wheel.tab_pick") && strstr(emit_json[i], "\"id\":\"scene\"")) found = 1;
    CHECK(found, "pick on L1 release sends mod_wheel.tab_pick for the pointed entry (Street Scene)");

    /* open MODS and close at once: nothing runs */
    pad(2, 1); pad(3, 0); Sleep(120); pad(3, 1); pad(3, 0);
    *(uint32_t *)(root + 0xFC) = 0xA; field(0xFC); pad(2, 0);
    before = nemits; unlock_n(3);
    found = 0; for (LONG i = before; i < nemits; i++) if (!strcmp(emit_name[i], "mod_wheel.tab_pick")) found = 1;
    CHECK(!found, "closing MODS without pointing runs nothing");

    /* stick pushed counts as pointing at the default focus */
    pad(2, 1); pad(3, 0); Sleep(120); pad(3, 1); pad(3, 0);
    unlock_n(1);
    *(uint32_t *)(root + 0xFC) = 0; field(0xFC);
    Sleep(150);
    fire("mod_wheel.stick", "{\"on\":true}"); fire("mod_wheel.stick", "{\"on\":false}");
    *(uint32_t *)(root + 0xFC) = 0xA; field(0xFC); pad(2, 0);
    before = nemits; unlock_n(3);
    found = 0; for (LONG i = before; i < nemits; i++) if (!strcmp(emit_name[i], "mod_wheel.tab_pick") && strstr(emit_json[i], "homestead_edit")) found = 1;
    CHECK(found, "stick push + release runs the focused entry (Edit home)");

    /* R1 on MODS goes on to TAMED (its PETS tab) */
    pad(2, 1); pad(3, 0); Sleep(120); pad(3, 1); pad(3, 0);
    LONG rb0 = tamed_rb_calls;
    pad(3, 1);
    CHECK(tamed_rb_calls > rb0 && tamed_rb_last == 1, "R1 on MODS is passed on (TAMED sees it pressed: goes to PETS)");
    pad(3, 0);
    pad(2, 0);

    /* empty list: R1 on ITEMS goes straight on (no MODS tab) */
    fire("mod_wheel.tab", "{\"items\":[]}"); unlock_n(2);
    *(uint32_t *)(root + 0x104) = 1; field(0x104);
    pad(2, 1); pad(3, 0); Sleep(120); pad(3, 1);
    CHECK(tamed_rb_last == 1, "no entries: R1 on ITEMS goes straight to TAMED");
    pad(3, 0); pad(2, 0);

    /* ---- a guest has the wheel ---- */
    fire("mod_wheel.tab", "{\"items\":[{\"id\":\"homestead_edit\",\"label\":\"Edit home\",\"mod\":\"Homestead\"}]}");
    Sleep(900); unlock_n(2);
#define GUEST "{\"tabs\":[{\"name\":\"NEXT\",\"items\":[{\"id\":\"n0\",\"label\":\"a\"},{\"id\":\"n1\",\"label\":\"b\"},{\"id\":\"n2\",\"label\":\"c\"},{\"id\":\"n3\",\"label\":\"d\"},{\"id\":\"n4\",\"label\":\"e\"},{\"id\":\"n5\",\"label\":\"f\"},{\"id\":\"n6\",\"label\":\"g\"},{\"id\":\"n7\",\"label\":\"h\"},{\"id\":\"n8\",\"label\":\"i\"},{\"id\":\"n9\",\"label\":\"j\"}]},{\"name\":\"CLOTHES\",\"items\":[{\"id\":\"c0\",\"label\":\"Shoes\"},{\"id\":\"c1\",\"label\":\"Hat\"}]}]}"
    fire("mod_wheel.guest", GUEST); before = nemits;
    open_wheel(0, 40);
    CHECK(synth == 1, "guest: the wheel opens on WEAPONS, R1 is pressed for the player exactly once");
    CHECK(emitted(before, "mod_wheel.guest_focus", "\"open\":true"), "guest: hears that its wheel is open");
    focus(2); unlock_n(2);
    CHECK(emitted(before, "mod_wheel.guest_focus", "\"n2\""), "guest: hears what is pointed at");
    CHECK(!strcmp((char *)F(RVA_TEXT)(0, *(uint32_t *)(root + 0x70), 0, 0), "c"), "guest: the middle shows that entry's name");
    CHECK(*(uint32_t *)(root + 0x110) == 1 && *(uint32_t *)(root + 0x114) == 2, "guest: the counter says page 1 of 2");
    close_wheel();
    CHECK(emitted(before, "mod_wheel.guest_pick", "\"n2\"") && !emitted(before, "mod_wheel.tab_pick", ""), "guest: letting go picks it, and only the guest hears it");
    CHECK(emitted(before, "mod_wheel.guest_focus", "\"open\":false"), "guest: hears that it closed");
    Sleep(500); fire("mod_wheel.guest", GUEST); before = nemits;
    open_wheel(1, 30); CHECK(synth == 0, "guest: a wheel that opens on ITEMS needs no R1");
    focus(1); rb0 = tamed_rb_calls; pad(3, 1); CHECK(tamed_rb_last == 0, "guest: R1 is the guest's, TAMED doesn't see it"); pad(3, 0); unlock_n(2);
    CHECK(!strcmp((char *)F(RVA_TEXT)(0, *(uint32_t *)(root + 0x70), 0, 0), "Hat"), "guest: R1 = its second tab");
    close_wheel(); CHECK(!emitted(before, "mod_wheel.guest_pick", ""), "guest: after R1 it has to be pointed at again");
    Sleep(500); fire("mod_wheel.guest", GUEST); before = nemits;
    open_wheel(1, 30); fire("mod_wheel.guest_turn", "{\"d\":1}"); unlock_n(2); Sleep(200); focus(0); focus(1); unlock_n(1); close_wheel();
    CHECK(emitted(before, "mod_wheel.guest_pick", "\"n9\""), "guest: page two");
    fire("mod_wheel.guest", GUEST); before = nemits; pad(2, 1); for (int i = 0; i < 60; i++) { pad(2, 1); pad(3, 0); if (tamed_rb_last == 1) synth = 99; Sleep(5); } pad(2, 0);
    CHECK(synth != 99, "guest: L1 without a wheel presses nothing"); unlock_n(2);
    /* silent for 3 s: everything is as before */
    Sleep(3100); unlock_n(2); before = nemits;
    open_wheel(1, 20); CHECK(synth == 0, "guest gone silent: nothing is pressed");
    pad(3, 0); Sleep(120); pad(3, 1); pad(3, 0); unlock_n(2); Sleep(200); focus(1); focus(0); close_wheel();
    CHECK(emitted(before, "mod_wheel.tab_pick", "homestead_edit") && !emitted(before, "mod_wheel.guest_pick", ""), "guest gone silent: the MODS tab is back and works");
    fire("mod_wheel.guest", GUEST); open_wheel(1, 20); close_wheel(); fire("mod_wheel.guest", "{\"tabs\":[]}"); Sleep(800); unlock_n(2);
    open_wheel(1, 20); rb0 = tamed_rb_calls; pad(3, 0); Sleep(120); pad(3, 1); pad(3, 0); pad(3, 1);
    CHECK(tamed_rb_last == 1, "guest done: R1 on MODS goes to TAMED again"); pad(3, 0); pad(2, 0);

    /* watchdog: TAMED writes its own jump back over ours */
    memcpy(img + RVA_PAD, tamed_e9[4], 5);
    CHECK(wait_log("PadSetButton +0x0439eeb0: our hook was removed", 6000), "watchdog sees the removed hook");
    CHECK(wait_log("hooked PadSetButton +0x0439eeb0 (chained-e9", 1000) && img[RVA_PAD] == 0xE9 && memcmp(img + RVA_PAD, tamed_e9[4], 5) != 0,
          "and chains it in front again");

    printf("%s (%d failed)\n", fails ? "FAILED" : "ALL PASSED", fails);
    fflush(stdout);
    ExitProcess(fails ? 1 : 0);
}
