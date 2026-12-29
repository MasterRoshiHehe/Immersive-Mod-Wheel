/* Offline test for mod-wheel.asi under Wine: a fake VISE host. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "vise.h"

static vise_event_fn subs[8]; static char subnames[8][64]; static int nsubs;
static char last_emit_name[64], last_emit[8192]; static int emits;
static char lastlog[1024];
static int fails;
#define CHECK(c, what) do { if (c) printf("ok   %s\n", what); else { printf("FAIL %s\n", what); fails++; } } while (0)

static void VISE_CALL h_log(void *ctx, vise_log_level_t l, vise_str_view_t m)
{ (void)ctx; snprintf(lastlog, sizeof lastlog, "%.*s", (int)m.len, m.data); printf("  [log %d] %s\n", (int)l, lastlog); }
static vise_status_t VISE_CALL h_tick(void *ctx, vise_tick_fn fn, void *u, vise_handle_t *out)
{ (void)ctx; (void)fn; (void)u; out->id = 1; out->generation = 1; return VISE_OK; }
static vise_status_t VISE_CALL h_sub(void *ctx, vise_str_view_t name, vise_event_fn fn, void *u, vise_handle_t *out)
{ (void)ctx; (void)u; snprintf(subnames[nsubs], 64, "%.*s", (int)name.len, name.data); subs[nsubs++] = fn; out->id = (uint32_t)nsubs; out->generation = 1; return VISE_OK; }
static vise_status_t VISE_CALL h_emit(void *ctx, vise_str_view_t name, vise_str_view_t p, uint32_t flags)
{ (void)ctx; (void)flags; snprintf(last_emit_name, 64, "%.*s", (int)name.len, name.data); snprintf(last_emit, sizeof last_emit, "%.*s", (int)p.len, p.data); emits++; return VISE_OK; }

static void fire(const char *name, const char *payload)
{
    int i;
    for (i = 0; i < nsubs; i++) if (!strcmp(subnames[i], name)) {
        vise_str_view_t n = { name, strlen(name) }, p = { payload, strlen(payload) };
        subs[i](NULL, n, p);
    }
}

static int got_down, got_up; static WPARAM got_vk;
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_KEYDOWN) { got_down++; got_vk = w; }
    if (m == WM_KEYUP) got_up++;
    return DefWindowProcW(h, m, w, l);
}
static void pump(int ms)
{
    DWORD end = GetTickCount() + ms; MSG msg;
    while ((int)(end - GetTickCount()) > 0) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(5);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    HMODULE m = LoadLibraryA(argv[1]);
    CHECK(m != NULL, "mod-wheel.asi loads");
    if (!m) return 1;
    typedef vise_status_t (VISE_CALL *init_fn)(const vise_host_api_v1 *, vise_plugin_info_v1 *);
    typedef void (*paths_fn)(const wchar_t *, const wchar_t *);
    init_fn init = (init_fn)GetProcAddress(m, "vise_plugin_init");
    paths_fn paths = (paths_fn)GetProcAddress(m, "mw_test_set_paths");
    CHECK(init && paths && GetProcAddress(m, "vise_plugin_shutdown"), "exports vise_plugin_init / shutdown");

    vise_host_api_v1 host; memset(&host, 0, sizeof host);
    host.size = sizeof host; host.abi_major = 1; host.abi_minor = 10;
    host.log = h_log; host.register_tick = h_tick; host.subscribe_event = h_sub; host.emit_event = h_emit;
    vise_plugin_info_v1 info; memset(&info, 0, sizeof info);

    vise_host_api_v1 old = host; old.abi_minor = 2;
    CHECK(init(&old, &info) == VISE_ERR_ABI_MISMATCH, "refuses a VISE without events (ABI < 1.3)");

    CHECK(init(&host, &info) == VISE_OK, "init OK on ABI 1.10");
    CHECK(info.abi_major == 1 && info.abi_minor == 3 && info.name.len == 9, "reports mod-wheel, ABI 1.3");
    CHECK(nsubs == 2, "listens for mod_wheel.press and mod_wheel.hello");

    wchar_t a2[MAX_PATH], a3[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, a2, MAX_PATH); MultiByteToWideChar(CP_UTF8, 0, argv[3], -1, a3, MAX_PATH);
    paths(a2, a3);
    fire("mod_wheel.hello", "{\"v\":1}");
    printf("  emitted %s: %s\n", last_emit_name, last_emit);
    CHECK(!strcmp(last_emit_name, "mod_wheel.homes"), "answers hello with mod_wheel.homes");
    CHECK(strstr(last_emit, "\"owned\":1") && strstr(last_emit, "10th Ave Apartment") && strstr(last_emit, "-1001.5,1070.5,6.1"),
          "owned: 10th Ave Apartment at its listing point");
    CHECK(!strstr(last_emit, "Star Island"), "homes not owned are left out");

    fire("mod_wheel.press", "{\"vk\":[999]}");
    CHECK(strstr(lastlog, "not understood") != NULL, "bad key code refused");
    fire("mod_wheel.press", "garbage");
    CHECK(strstr(lastlog, "not understood") != NULL, "bad payload refused");

    /* A real window in front: the key must reach it. */
    WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = wp; wc.lpszClassName = L"mwtest"; wc.hInstance = GetModuleHandleW(NULL);
    RegisterClassW(&wc);
    HWND w = CreateWindowW(L"mwtest", L"game", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL, NULL, wc.hInstance, NULL);
    ShowWindow(w, SW_SHOW); SetForegroundWindow(w); SetFocus(w); pump(500);
    printf("  foreground is ours: %d\n", GetForegroundWindow() == w);
    fire("mod_wheel.press", "{\"vk\":[72],\"hold\":120}");
    CHECK(strstr(lastlog, "pressing 1 key") != NULL, "press accepted with the game window in front");
    pump(80);
    int async_during = (GetAsyncKeyState(0x48) & 0x8000) != 0;
    fire("mod_wheel.press", "{\"vk\":[76]}");
    CHECK(strstr(lastlog, "still playing") != NULL, "a second press while one plays is refused");
    pump(400);
    printf("  WM_KEYDOWN %d (vk 0x%02X), WM_KEYUP %d, GetAsyncKeyState(H) while held %d\n", got_down, (unsigned)got_vk, got_up, async_during);
    CHECK(got_down >= 1 && got_vk == 0x48 && got_up >= 1, "window got H down and up");
    CHECK(async_during, "GetAsyncKeyState sees H held during the press");

    fire("mod_wheel.press", "{\"vk\":[17,16,82],\"hold\":60}");
    pump(400);
    CHECK(strstr(lastlog, "pressing 3 key") != NULL, "Ctrl+Shift+R accepted (3 keys)");

    fire("mod_wheel.press", "{\"vk\":[295],\"hold\":120}");
    pump(400);
    printf("  layout %p, place 0x27 -> vk 0x%02X, back to scan 0x%02X\n", (void *)GetKeyboardLayout(0), (unsigned)got_vk, MapVirtualKeyW((UINT)got_vk, MAPVK_VK_TO_VSC));
    CHECK(MapVirtualKeyW((UINT)got_vk, MAPVK_VK_TO_VSC) == 0x27, "place 0x27 arrives as the key OStim listens for");
    fire("mod_wheel.press", "{\"vk\":[256]}");
    CHECK(strstr(lastlog, "not understood") != NULL, "empty place refused");
    ShowWindow(w, SW_MINIMIZE); 
    HWND other = CreateWindowW(L"BUTTON", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    (void)other;
    typedef void (VISE_CALL *sd_fn)(const vise_host_api_v1 *);
    ((sd_fn)GetProcAddress(m, "vise_plugin_shutdown"))(&host);
    printf(fails ? "FAILURES: %d\n" : "ALL PASS\n", fails);
    return fails;
}
