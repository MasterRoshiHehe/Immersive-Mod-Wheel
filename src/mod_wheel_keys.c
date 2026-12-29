/* mod-wheel.asi: the key-pressing half of Mod Wheel (VISE native plugin, C).
 *
 * mod_wheel.luau draws the MODS wheel and decides what is shown. A Luau script
 * cannot press keys, so when you pick an entry it sends the event
 * "mod_wheel.press" {"vk":[..],"hold":ms} and this plugin presses those
 * Windows keys with SendInput (down in order, held, up in reverse), only while
 * the game window is in front. Mods that read GetAsyncKeyState or window
 * messages see it as a real key press.
 *
 * It also tells the script where your Homestead homes are ("mod_wheel.homes"),
 * read from mods\Homestead\{listings,safehouses,lots}.tsv and the list of homes
 * you own, %APPDATA%\app.skuza.vodka\data\homestead-owned.tsv (re-read every
 * 10 s, so a home you buy shows up without a restart).
 *
 * No game hooks, no memory writes, no natives.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "vise.h"

#define MW_VERSION "0.1.1"
#define KEY_POS 0x100 /* 0x100 + scan code: a place on the keyboard, whatever the layout prints on it */
#define MAX_KEYS 4
#define MAX_HOMES 24
#define MAX_PTS 48

static const vise_host_api_v1 *g_host;
static vise_handle_t g_tick, g_sub_press, g_sub_hello;
static wchar_t g_homestead_dir[MAX_PATH];
static wchar_t g_owned_path[MAX_PATH];
static FILETIME g_owned_time;
static int g_owned_seen; /* owned file read at least once (or found missing) */
static double g_since_check;
static int g_hello_seen;
static volatile LONG g_busy; /* a press is being played */

static void logf_(vise_log_level_t lvl, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof buf) n = (int)sizeof buf - 1;
    if (g_host && g_host->log) {
        vise_str_view_t v = { buf, (size_t)n };
        g_host->log(g_host->ctx, lvl, v);
    }
}

/* ---------- key presses ---------- */

typedef struct { WORD vk[MAX_KEYS]; int n; DWORD hold_ms; } press_job;

static int is_extended(WORD vk)
{
    switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
    case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_RCONTROL: case VK_RMENU: case VK_DIVIDE: case VK_NUMLOCK: case VK_SNAPSHOT:
        return 1;
    default:
        return 0;
    }
}

/* A place on the keyboard -> the key code it has on the game window's layout (0x27 is ; on US, AE on Danish). */
static WORD key_at(WORD code)
{
    if (code < KEY_POS) return code;
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), NULL));
    return (WORD)MapVirtualKeyExW(code - KEY_POS, MAPVK_VSC_TO_VK, layout);
}

static void fill_key(INPUT *in, WORD vk, int up)
{
    memset(in, 0, sizeof *in);
    in->type = INPUT_KEYBOARD;
    in->ki.wVk = vk;
    in->ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in->ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (is_extended(vk) ? KEYEVENTF_EXTENDEDKEY : 0);
}

int mw_game_in_front(void)
{
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w) return 0;
    GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

static DWORD WINAPI press_thread(LPVOID p)
{
    press_job job = *(press_job *)p;
    free(p);
    INPUT in;
    int i;
    for (i = 0; i < job.n; i++) {
        fill_key(&in, job.vk[i], 0);
        SendInput(1, &in, sizeof in);
        Sleep(15);
    }
    Sleep(job.hold_ms);
    for (i = job.n - 1; i >= 0; i--) {
        fill_key(&in, job.vk[i], 1);
        SendInput(1, &in, sizeof in);
        Sleep(10);
    }
    InterlockedExchange(&g_busy, 0);
    return 0;
}

/* Tiny reader for {"vk":[72,16],"hold":120}: numbers after "vk" and "hold". */
int mw_parse_press(const char *s, size_t len, press_job *job)
{
    char buf[512];
    if (len >= sizeof buf) return 0;
    memcpy(buf, s, len);
    buf[len] = 0;
    memset(job, 0, sizeof *job);
    job->hold_ms = 120;
    const char *p = strstr(buf, "\"vk\"");
    if (!p) return 0;
    p = strchr(p, '[');
    if (!p) return 0;
    p++;
    while (*p && *p != ']') {
        while (*p == ' ' || *p == ',') p++;
        if (*p == ']' || !*p) break;
        char *end;
        double v = strtod(p, &end);
        if (end == p) return 0;
        if (v < 1 || v > 0x1FF || v == 0xFF || v == KEY_POS || v != floor(v) || job->n >= MAX_KEYS) return 0;
        job->vk[job->n++] = (WORD)v;
        p = end;
    }
    if (job->n == 0) return 0;
    const char *h = strstr(buf, "\"hold\"");
    if (h) {
        h = strchr(h, ':');
        if (h) {
            double v = strtod(h + 1, NULL);
            if (v >= 30 && v <= 2000) job->hold_ms = (DWORD)v;
        }
    }
    return 1;
}

static void VISE_CALL on_press(void *user, vise_str_view_t name, vise_str_view_t payload)
{
    (void)user; (void)name;
    press_job job;
    if (!mw_parse_press(payload.data ? payload.data : "", payload.len, &job)) {
        logf_(VISE_LOG_WARN, "mod-wheel: press ignored, payload not understood (%u bytes)", (unsigned)payload.len);
        return;
    }
    if (!mw_game_in_front()) {
        logf_(VISE_LOG_WARN, "mod-wheel: press ignored, the game window is not in front");
        return;
    }
    if (InterlockedCompareExchange(&g_busy, 1, 0) != 0) {
        logf_(VISE_LOG_WARN, "mod-wheel: press ignored, the last one is still playing");
        return;
    }
    int i;
    for (i = 0; i < job.n; i++) {
        WORD code = job.vk[i];
        job.vk[i] = key_at(code);
        if (job.vk[i] == 0) {
            logf_(VISE_LOG_WARN, "mod-wheel: press ignored, no key at place 0x%02X on this keyboard", code - KEY_POS);
            InterlockedExchange(&g_busy, 0);
            return;
        }
        if (code >= KEY_POS)
            logf_(VISE_LOG_INFO, "mod-wheel: place 0x%02X is key 0x%02X on this keyboard", code - KEY_POS, job.vk[i]);
    }
    press_job *copy = (press_job *)malloc(sizeof job);
    if (!copy) { InterlockedExchange(&g_busy, 0); return; }
    *copy = job;
    HANDLE t = CreateThread(NULL, 0, press_thread, copy, 0, NULL);
    if (!t) { free(copy); InterlockedExchange(&g_busy, 0); return; }
    CloseHandle(t);
    logf_(VISE_LOG_INFO, "mod-wheel: pressing %d key(s), first 0x%02X, %lu ms", job.n, job.vk[0], (unsigned long)job.hold_ms);
}

/* ---------- Homestead homes ---------- */

typedef struct { char id[16]; char name[48]; float pts[MAX_PTS][3]; int n; int owned; } home_t;
static home_t g_homes[MAX_HOMES];
static int g_nhomes;

static home_t *find_home(const char *id, int create)
{
    int i;
    for (i = 0; i < g_nhomes; i++)
        if (strcmp(g_homes[i].id, id) == 0) return &g_homes[i];
    if (!create || g_nhomes >= MAX_HOMES) return NULL;
    home_t *h = &g_homes[g_nhomes++];
    memset(h, 0, sizeof *h);
    snprintf(h->id, sizeof h->id, "%s", id);
    return h;
}

static void add_pt(home_t *h, float x, float y, float z)
{
    if (!h || h->n >= MAX_PTS || !isfinite(x) || !isfinite(y) || !isfinite(z)) return;
    h->pts[h->n][0] = x; h->pts[h->n][1] = y; h->pts[h->n][2] = z;
    h->n++;
}

/* Splits a line on tabs in place; returns the field count. */
static int split_tabs(char *line, char **f, int max)
{
    int n = 0;
    char *p = line;
    while (n < max) {
        f[n++] = p;
        char *t = strchr(p, '\t');
        if (!t) break;
        *t = 0;
        p = t + 1;
    }
    char *e = f[n - 1] + strlen(f[n - 1]);
    while (e > f[n - 1] && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return n;
}

static FILE *open_w(const wchar_t *dir, const wchar_t *file)
{
    wchar_t path[MAX_PATH];
    if (dir) _snwprintf(path, MAX_PATH, L"%ls\\%ls", dir, file);
    else _snwprintf(path, MAX_PATH, L"%ls", file);
    path[MAX_PATH - 1] = 0;
    return _wfopen(path, L"rb");
}

/* listings.tsv / safehouses.tsv: id, kind, ?, x, y, z, price, name */
static void read_places(const wchar_t *file)
{
    FILE *fp = open_w(g_homestead_dir, file);
    char line[512];
    if (!fp) return;
    while (fgets(line, sizeof line, fp)) {
        char *f[10];
        if (line[0] == '#') continue;
        int n = split_tabs(line, f, 10);
        if (n < 6) continue;
        home_t *h = find_home(f[0], 1);
        if (!h) continue;
        if (n >= 8 && !h->name[0]) snprintf(h->name, sizeof h->name, "%s", f[7]);
        add_pt(h, strtof(f[3], NULL), strtof(f[4], NULL), strtof(f[5], NULL));
    }
    fclose(fp);
}

/* lots.tsv: id, kind (room/corner/...), x, y, z, - */
static void read_lots(void)
{
    FILE *fp = open_w(g_homestead_dir, L"lots.tsv");
    char line[256];
    if (!fp) return;
    while (fgets(line, sizeof line, fp)) {
        char *f[8];
        if (line[0] == '#') continue;
        int n = split_tabs(line, f, 8);
        if (n < 5) continue;
        if (strcmp(f[1], "room") != 0 && strcmp(f[1], "corner") != 0) continue;
        home_t *h = find_home(f[0], 0);
        if (!h) continue;
        add_pt(h, strtof(f[2], NULL), strtof(f[3], NULL), strtof(f[4], NULL));
    }
    fclose(fp);
}

/* homestead-owned.tsv: time, key, price, name */
static int read_owned(void)
{
    int i, count = 0;
    for (i = 0; i < g_nhomes; i++) g_homes[i].owned = 0;
    FILE *fp = open_w(NULL, g_owned_path);
    char line[256];
    if (!fp) return 0;
    while (fgets(line, sizeof line, fp)) {
        char *f[6];
        if (line[0] == '#') continue;
        int n = split_tabs(line, f, 6);
        if (n < 2) continue;
        home_t *h = find_home(f[1], 0);
        if (h && !h->owned) { h->owned = 1; count++; }
    }
    fclose(fp);
    return count;
}

void mw_load_homes(void)
{
    g_nhomes = 0;
    read_places(L"listings.tsv");
    read_places(L"safehouses.tsv");
    read_lots();
}

/* {"owned":N,"homes":[{"name":"..","p":[x,y,z,...]},...]} : owned homes only.
 * Luau payloads are capped at 512 nodes, so points stop at 400 numbers. */
size_t mw_homes_json(char *out, size_t cap)
{
    size_t len = 0;
    int i, j, owned = 0, numbers = 0;
    for (i = 0; i < g_nhomes; i++) owned += g_homes[i].owned;
#define PUT(...) do { int k_ = snprintf(out + len, cap - len, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - len) return 0; len += (size_t)k_; } while (0)
    PUT("{\"owned\":%d,\"homes\":[", owned);
    int first = 1;
    for (i = 0; i < g_nhomes; i++) {
        home_t *h = &g_homes[i];
        if (!h->owned || h->n == 0) continue;
        if (numbers + 3 > 400) break;
        char safe[48];
        size_t a = 0, b = 0;
        for (; h->name[a] && b + 1 < sizeof safe; a++) {
            unsigned char c = (unsigned char)h->name[a];
            if (c >= 0x20 && c != '"' && c != '\\') safe[b++] = (char)c;
        }
        safe[b] = 0;
        PUT("%s{\"name\":\"%s\",\"p\":[", first ? "" : ",", safe);
        first = 0;
        for (j = 0; j < h->n && numbers + 3 <= 400; j++, numbers += 3)
            PUT("%s%.1f,%.1f,%.1f", j ? "," : "", h->pts[j][0], h->pts[j][1], h->pts[j][2]);
        PUT("]}");
    }
    PUT("]}");
#undef PUT
    return len;
}

static void send_homes(const char *why)
{
    char json[8192];
    size_t n = mw_homes_json(json, sizeof json);
    if (!n || !g_host || !g_host->emit_event) return;
    vise_str_view_t name = { "mod_wheel.homes", 15 };
    vise_str_view_t payload = { json, n };
    vise_status_t st = g_host->emit_event(g_host->ctx, name, payload, VISE_EVENT_EMIT_DEFERRED);
    int owned = 0, i;
    for (i = 0; i < g_nhomes; i++) owned += g_homes[i].owned;
    logf_(VISE_LOG_INFO, "mod-wheel: homes sent (%s): %d known, %d owned, status %d", why, g_nhomes, owned, (int)st);
}

static int owned_changed(void)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(g_owned_path, GetFileExInfoStandard, &fa)) {
        int changed = !g_owned_seen || g_owned_time.dwLowDateTime || g_owned_time.dwHighDateTime;
        memset(&g_owned_time, 0, sizeof g_owned_time);
        g_owned_seen = 1;
        return changed;
    }
    if (g_owned_seen && CompareFileTime(&fa.ftLastWriteTime, &g_owned_time) == 0) return 0;
    g_owned_time = fa.ftLastWriteTime;
    g_owned_seen = 1;
    return 1;
}

static void VISE_CALL on_hello(void *user, vise_str_view_t name, vise_str_view_t payload)
{
    (void)user; (void)name; (void)payload;
    if (!g_hello_seen) logf_(VISE_LOG_INFO, "mod-wheel: the wheel script is running");
    g_hello_seen = 1;
    owned_changed();
    read_owned();
    send_homes("asked");
}

static void VISE_CALL on_tick(void *user, double dt)
{
    (void)user;
    if (!(dt > 0) || dt > 5) return;
    g_since_check += dt;
    if (g_since_check < 10.0) return;
    g_since_check = 0;
    if (g_hello_seen && owned_changed()) {
        read_owned();
        send_homes("owned homes changed");
    }
}

/* ---------- paths, init ---------- */

static void find_paths(void)
{
    HMODULE self = NULL;
    wchar_t p[MAX_PATH];
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)&find_paths, &self);
    DWORD n = GetModuleFileNameW(self, p, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) { g_homestead_dir[0] = 0; }
    else {
        /* ...\Vodka\plugins\mod-wheel.asi -> ...\Vodka\mods\Homestead */
        wchar_t *s = wcsrchr(p, L'\\');
        if (s) *s = 0;
        s = wcsrchr(p, L'\\');
        if (s) *s = 0;
        _snwprintf(g_homestead_dir, MAX_PATH, L"%ls\\mods\\Homestead", p);
        g_homestead_dir[MAX_PATH - 1] = 0;
    }
    wchar_t appdata[MAX_PATH];
    DWORD m = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (m == 0 || m >= MAX_PATH) g_owned_path[0] = 0;
    else {
        _snwprintf(g_owned_path, MAX_PATH, L"%ls\\app.skuza.vodka\\data\\homestead-owned.tsv", appdata);
        g_owned_path[MAX_PATH - 1] = 0;
    }
}

/* For the offline test: point at other folders. */
__declspec(dllexport) void mw_test_set_paths(const wchar_t *homestead_dir, const wchar_t *owned_file)
{
    _snwprintf(g_homestead_dir, MAX_PATH, L"%ls", homestead_dir);
    _snwprintf(g_owned_path, MAX_PATH, L"%ls", owned_file);
    g_homestead_dir[MAX_PATH - 1] = g_owned_path[MAX_PATH - 1] = 0;
    mw_load_homes();
    g_owned_seen = 0;
}

#define HAS(field) (host->size >= offsetof(vise_host_api_v1, field) + sizeof(host->field) && host->field)

__declspec(dllexport) vise_status_t VISE_CALL vise_plugin_init(const vise_host_api_v1 *host, vise_plugin_info_v1 *info)
{
    if (!host || !info) return VISE_ERR_INVALID_ARG;
    if (host->abi_major != 1 || host->abi_minor < 3) return VISE_ERR_ABI_MISMATCH;
    if (!HAS(log) || !HAS(register_tick) || !HAS(subscribe_event) || !HAS(emit_event))
        return VISE_ERR_NOT_SUPPORTED;
    if (g_host) return VISE_ERR_ALREADY_REGISTERED;
    info->size = sizeof *info;
    info->abi_major = 1;
    info->abi_minor = 3;
    info->name.data = "mod-wheel"; info->name.len = 9;
    info->version.data = MW_VERSION; info->version.len = sizeof MW_VERSION - 1;
    info->author.data = "GTA Modding project"; info->author.len = 19;
    g_host = host;

    find_paths();
    mw_load_homes();

    vise_str_view_t ev_press = { "mod_wheel.press", 15 };
    vise_str_view_t ev_hello = { "mod_wheel.hello", 15 };
    vise_status_t a = host->subscribe_event(host->ctx, ev_press, on_press, NULL, &g_sub_press);
    vise_status_t b = host->subscribe_event(host->ctx, ev_hello, on_hello, NULL, &g_sub_hello);
    vise_status_t c = host->register_tick(host->ctx, on_tick, NULL, &g_tick);
    if (a != VISE_OK || b != VISE_OK) {
        logf_(VISE_LOG_ERROR, "mod-wheel: could not listen for the wheel script (%d %d)", (int)a, (int)b);
        g_host = NULL;
        return a != VISE_OK ? a : b;
    }
    logf_(VISE_LOG_INFO, "mod-wheel %s: ready; %d Homestead places read, owned list %ls; tick %d",
          MW_VERSION, g_nhomes, g_owned_path[0] ? L"found path" : L"no APPDATA", (int)c);
    return VISE_OK;
}

__declspec(dllexport) void VISE_CALL vise_plugin_shutdown(const vise_host_api_v1 *host)
{
    if (!g_host || host != g_host) return;
    if (host->unsubscribe_event) {
        if (vise_handle_valid(g_sub_press)) host->unsubscribe_event(host->ctx, g_sub_press);
        if (vise_handle_valid(g_sub_hello)) host->unsubscribe_event(host->ctx, g_sub_hello);
    }
    if (host->unregister_tick && vise_handle_valid(g_tick)) host->unregister_tick(host->ctx, g_tick);
    g_host = NULL;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
    return TRUE;
}
