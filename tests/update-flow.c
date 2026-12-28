/* Offline integration test. Release parsing, SHA-256, download cleanup,
   hotkey registration, UI dispatch, and EXE replacement use real code. */
#include "../src/app.h"
#include "../src/icons.h"
#include <stdio.h>
#include <stdlib.h>
#include "au_internal.h"
static wchar_t opened_link[256];
static HINSTANCE WINAPI capture_link(HWND window, LPCWSTR verb, LPCWSTR path, LPCWSTR args, LPCWSTR dir, INT show) {
    (void)window; (void)verb; (void)args; (void)dir; (void)show;
    wcsncpy(opened_link, path, ARRAYSIZE(opened_link) - 1);
    return (HINSTANCE)(INT_PTR)42;
}
static int failing_icon = -1;
static bool test_icon_pixels(int index, int size, unsigned char *rgba) {
    return index != failing_icon && icon_pixels(index, size, rgba);
}
#define icon_pixels test_icon_pixels
#define ShellExecuteW capture_link
#include "../src/panel.c"
#undef ShellExecuteW
#undef icon_pixels
#include "../src/main.c"
static LANGID system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
static DWORD system_light = 1;
static bool theme_unavailable;
static LANGID WINAPI test_ui_language(void) { return system_language; }
static LSTATUS WINAPI test_theme(HKEY key, LPCWSTR subkey, LPCWSTR value, DWORD flags,
                                LPDWORD type, PVOID data, LPDWORD size) {
    (void)key; (void)subkey; (void)flags;
    if (theme_unavailable || wcscmp(value, L"AppsUseLightTheme")) return ERROR_FILE_NOT_FOUND;
    if (*size < sizeof(DWORD)) return ERROR_MORE_DATA;
    memcpy(data, &system_light, sizeof(DWORD)); *size = sizeof(DWORD);
    if (type) *type = REG_DWORD;
    return ERROR_SUCCESS;
}
/* Exercise the real UTF-8 conversion and ownership transfer without touching
   the desktop clipboard. A failed write leaves the handle with the caller. */
static bool allow_clipboard, reject_write;
static wchar_t copied[256];
static HGLOBAL clipboard_data;
static BOOL test_open_clipboard(HWND window) { return allow_clipboard && window == app.window; }
static BOOL test_empty_clipboard(void) { copied[0] = 0; return TRUE; }
static HANDLE test_set_clipboard(UINT format, HANDLE data) {
    if (reject_write || format != CF_UNICODETEXT) return NULL;
    clipboard_data = data;
    return data;
}
static BOOL test_close_clipboard(void) {
    if (clipboard_data) {
        const wchar_t *value = GlobalLock(clipboard_data);
        if (value) {
            lstrcpynW(copied, value, ARRAYSIZE(copied));
            GlobalUnlock(clipboard_data);
        }
        GlobalFree(clipboard_data);
        clipboard_data = NULL;
    }
    return TRUE;
}
static BOOL no_beep(UINT kind) { (void)kind; return TRUE; }
#define OpenClipboard test_open_clipboard
#define EmptyClipboard test_empty_clipboard
#define SetClipboardData test_set_clipboard
#define CloseClipboard test_close_clipboard
#define MessageBeep no_beep
#define GetUserDefaultUILanguage test_ui_language
#define RegGetValueW test_theme
#include "../src/state.c"
#undef GetUserDefaultUILanguage
#undef RegGetValueW
#undef OpenClipboard
#undef EmptyClipboard
#undef SetClipboardData
#undef CloseClipboard
#undef MessageBeep
#include "../src/update.c"

/* An inactive Win32 desktop cannot be captured. Substitute only the frozen
   image and pointer, keeping the actual lens window and its focus handling. */
static BOOL test_blit(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD op) {
    if (op & CAPTUREBLT) return PatBlt(dst, x, y, w, h, BLACKNESS);
    return BitBlt(dst, x, y, w, h, src, sx, sy, op);
}
static POINT pointer = {100, 100};
static BOOL test_position(POINT *p) { *p = pointer; return TRUE; }
static BOOL test_move(int x, int y) { pointer = (POINT){x, y}; return TRUE; }
#define BitBlt test_blit
#define GetCursorPos test_position
#define SetCursorPos test_move
#include "../src/picker.c"
#undef SetCursorPos
#undef GetCursorPos
#undef BitBlt

static int failures, fixture, transfers;
static bool corrupt, unknown_size;
static char digest[65];
static const char release_notes[] = "## What's new\n\n- Lucide SVG icons\n- Updated settings\n- Download progress and restart\n\nChinese notes: \\u65b0\\u7248\\u66f4\\u65b0\\u8bf4\\u660e";
static void check(bool ok, const char *name) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name); fflush(stdout);
    if (!ok) failures++;
}
au_err_t __wrap_au_http_get_mem(au_ctx_t *ctx, const wchar_t *url, char **out, size_t *len, au_http_meta *meta) {
    (void)ctx; (void)url;
    Sleep(60);
    if (fixture == 1) return AU_ERR_NET;
    au_version_t current;
    au_version_parse(APP_VERSION, &current);
    char newer[64];
    snprintf(newer, sizeof(newer), "v%d.%d.%d", current.major, current.minor, current.patch + 1);
    const char *version = fixture == 2 ? APP_VERSION : newer;
    char notes[2048]; size_t n = 0;
    for (size_t i = 0; release_notes[i]; i++) {
        if (release_notes[i] == '\n') { notes[n++] = '\\'; notes[n++] = 'n'; }
        else notes[n++] = release_notes[i];
    }
    notes[n] = 0;
    char json[8192];
    snprintf(json, sizeof(json), "[{\"tag_name\":\"%s\",\"draft\":false,\"prerelease\":false,\"body\":\"%s\",\"assets\":[{\"name\":\"color-picker-x64.exe\",\"browser_download_url\":\"https://github.com/Hunlongyu/color-picker/releases/download/%s/color-picker-x64.exe\",\"digest\":\"sha256:%s\"}]}]", version, notes, version, fixture == 3 ? "invalid" : digest);
    *len = strlen(json); *out = _strdup(json);
    memset(meta, 0, sizeof(*meta)); meta->status = 200;
    return AU_OK;
}
au_err_t __wrap_au_http_get_file(au_ctx_t *ctx, const wchar_t *url, HANDLE target, au_http_meta *meta) {
    (void)url;
    FILE *file = fopen("next.bin", "rb"); if (!file) return AU_ERR_IO;
    transfers++;
    fseek(file, 0, SEEK_END); uint64_t total = (uint64_t)ftell(file); rewind(file);
    char buffer[4096]; size_t n; uint64_t done = 0; DWORD written;
    while ((n = fread(buffer, 1, sizeof(buffer), file))) {
        if (InterlockedCompareExchange(&ctx->cancel_flag, 0, 0)) { fclose(file); return AU_ERR_CANCELED; }
        if (corrupt && !done) buffer[0] ^= 1;
        if (!WriteFile(target, buffer, (DWORD)n, &written, NULL) || written != n) { fclose(file); return AU_ERR_IO; }
        done += n;
        uint64_t reported = fixture == 4 ? MAX_UPDATE_BYTES + 1 : unknown_size ? 0 : total;
        if (ctx->on_progress && ctx->on_progress(reported, done, ctx->userdata)) {
            fclose(file); return AU_ERR_CANCELED;
        }
        Sleep(8);
    }
    fclose(file); memset(meta, 0, sizeof(*meta)); return AU_OK;
}
static void pump(DWORD duration) {
    DWORD start = GetTickCount(); MSG msg;
    do {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(2);
    } while (GetTickCount() - start < duration);
}
static void hotkey_check(void) {
    const UINT mods = MOD_CONTROL | MOD_SHIFT;
    bool occupied = RegisterHotKey(NULL, 42, mods | MOD_NOREPEAT, VK_F8);
    check(occupied, "reserve the startup shortcut before the hidden panel starts");
    if (!occupied) return;
    register_saved_hotkey();
    check(!app.hotkey_id, "conflicting startup shortcut is unavailable");
    UnregisterHotKey(NULL, 42);
    DWORD start = GetTickCount();
    while (!app.hotkey_id && GetTickCount() - start < 5000) pump(20);
    check(app.hotkey_id && !IsWindowVisible(app.window) && !KillTimer(app.window, TIMER_HOTKEY),
          "hidden panel recovers the released shortcut and stops retrying");
    bool available = RegisterHotKey(NULL, 42, mods | MOD_NOREPEAT, VK_F8);
    check(!available && GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED, "Windows confirms shortcut ownership");
    if (available) UnregisterHotKey(NULL, 42);
    for (int visible = 0; visible <= 1; visible++) {
        if (visible) ShowWindow(app.window, SW_SHOWNOACTIVATE);
        SetFocus(NULL);
        SendMessageW(app.window, WM_HOTKEY, app.hotkey_id, MAKELPARAM(mods, VK_F8));
        check(picker_active() && GetFocus() == pick.window && !!IsWindowVisible(app.window) == visible,
              visible ? "unfocused panel opens a focused lens" : "tray hotkey opens a focused lens without showing panel");
        if (!picker_active()) continue;
        /* Exercise the message route without reserving a global arrow key. */
        LONG x = pointer.x;
        SendMessageW(app.window, WM_HOTKEY, app.hotkey_id, MAKELPARAM(0, VK_RIGHT));
        check(pointer.x == x + 1, "simulated bare arrow hotkey nudges the lens");
        SendMessageW(pick.window, WM_KEYDOWN, VK_ESCAPE, 0);
        check(!picker_active(), "Escape cancels the hotkey session");
    }
}
static void settle(void) {
    DWORD start = GetTickCount();
    while (update_busy() && GetTickCount() - start < 15000) pump(10);
    check(!update_busy(), "worker completes without blocking UI");
}
static void wait_for_download(void) {
    DWORD start = GetTickCount();
    while (info.phase == UPDATE_CHECKING && GetTickCount() - start < 5000) pump(5);
    check(info.phase == UPDATE_DOWNLOADING && !update_has_notice(),
          "silent download starts without a restart badge");
}
static void click_hit(int hit) {
    RECT r = physical(bounds(hit)); LPARAM point = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    SendMessageW(app.window, WM_LBUTTONDOWN, MK_LBUTTON, point);
    SendMessageW(app.window, WM_LBUTTONUP, 0, point);
    pump(10);
}
static void snapshot(const char *name) {
    RECT r; GetClientRect(app.window, &r);
    HDC screen = GetDC(app.window), dc = CreateCompatibleDC(screen);
    BITMAPINFO bi = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = r.right,
        .biHeight = -r.bottom, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    BYTE *pixels; HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    SendMessageW(app.window, WM_PRINT, (WPARAM)dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
    GdiFlush();
    for (int i = 0; i < r.right * r.bottom; i++) {
        BYTE blue = pixels[i*4]; pixels[i*4] = pixels[i*4+2]; pixels[i*4+2] = blue; pixels[i*4+3] = 255;
    }
    check(cui_write_png(name, pixels, r.right, r.bottom, r.right * 4), name);
    SelectObject(dc, old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(app.window, screen);
}
static const char *test_paste(void *unused) { (void)unused; return "#00AACC"; }
static void key_tap(WPARAM key, bool ctrl) {
    BYTE keys[256] = {0}; if (ctrl) keys[VK_CONTROL] = 0x80;
    SetKeyboardState(keys);
    SendMessageW(app.window, WM_KEYDOWN, key, 0); SendMessageW(app.window, WM_KEYUP, key, 0);
    ZeroMemory(keys, sizeof(keys)); SetKeyboardState(keys);
    if (ctrl) SendMessageW(app.window, WM_KEYUP, VK_CONTROL, 0);
    pump(20);
}
static void type_text(const wchar_t *text) {
    for (; *text; text++) SendMessageW(app.window, WM_CHAR, *text, 0);
    pump(20);
}
static void choose_item(const char *text) {
    pump(250);
    for (int i = panel.ui->node_count - 1; i >= 0; i--) {
        cui_node *n = &panel.ui->nodes[i];
        if (!n->text || strcmp(n->text, text) || n->parent < 0) continue;
        cui_node *item = &panel.ui->nodes[n->parent];
        if (!(item->flags & CUI_NF_INTERACTIVE)) continue;
        RECT r = physical(item->rect); LPARAM p = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        SendMessageW(app.window, WM_LBUTTONDOWN, MK_LBUTTON, p);
        SendMessageW(app.window, WM_LBUTTONUP, 0, p); pump(400); return;
    }
    check(false, "requested CUI menu item exists");
}
static void appearance_check(const wchar_t *directory) {
    App saved = app;
    swprintf(app.ini, MAX_PATH, L"%ls\\appearance-options.ini", directory);
    load_appearance();
    check(app.language == LANGUAGE_SYSTEM && app.theme == THEME_SYSTEM && !app.english && !app.dark,
          "new preferences default to system language and theme");
    system_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); system_light = 0;
    check(refresh_appearance() && app.english && app.dark, "system mode resolves current Windows appearance");
    set_language(LANGUAGE_ZH); set_theme(THEME_LIGHT);
    load_appearance();
    check(app.language == LANGUAGE_ZH && app.theme == THEME_LIGHT && !app.english && !app.dark,
          "existing zh-CN and light preferences remain explicit overrides");
    set_language(LANGUAGE_EN); set_theme(THEME_DARK);
    system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); system_light = 1;
    check(!refresh_appearance() && app.english && app.dark, "manual choices ignore system changes");
    load_appearance();
    check(app.language == LANGUAGE_EN && app.theme == THEME_DARK, "existing en and dark values reload correctly");
    set_language(LANGUAGE_SYSTEM); set_theme(THEME_SYSTEM);
    wchar_t language[32], theme[32];
    GetPrivateProfileStringW(L"settings", L"language", L"", language, ARRAYSIZE(language), app.ini);
    GetPrivateProfileStringW(L"settings", L"theme", L"", theme, ARRAYSIZE(theme), app.ini);
    check(!wcscmp(language, L"system") && !wcscmp(theme, L"system"), "system selections persist as system in INI");
    load_appearance();
    check(app.language == LANGUAGE_SYSTEM && app.theme == THEME_SYSTEM && !app.english && !app.dark,
          "system selections survive reload without becoming explicit values");
    theme_unavailable = true; system_light = 0; refresh_appearance();
    check(!app.dark, "missing system theme setting falls back to light");
    system_language = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT); refresh_appearance();
    check(app.english, "unsupported system languages fall back to English");
    theme_unavailable = false; system_light = 1;
    system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    app = saved; load_appearance();
}
static void canvas_check(void) {
    cui_input_focus(panel.ui, true);
    RECT r = physical(bounds(MENU));
    LPARAM point = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    SendMessageW(app.window, WM_LBUTTONDOWN, MK_LBUTTON, point);
    check(GetCapture() == app.window, "canvas press captures the mouse");
    ReleaseCapture();
    SendMessageW(app.window, WM_LBUTTONUP, 0, point);
    pump(20);
    check(!app.settings, "capture loss cancels canvas click");
    cui_focus_id(panel.ui, control_id(MENU));
    input_frame();
    key_tap(VK_TAB, false);
    check(cui_focused_id(panel.ui) == control_id(HIDE), "Tab moves from settings to hide");
    cui_focus_id(panel.ui, control_id(MENU));
    input_frame();
    key_tap(VK_RETURN, false);
    check(app.settings, "Enter activates focused settings button");
    cui_focus_id(panel.ui, control_id(MENU));
    input_frame();
    key_tap(VK_SPACE, false);
    check(!app.settings, "Space activates focused back button");
}
static bool pixel_matches(int x, int y, cui_color c) {
    RECT client; GetClientRect(app.window, &client);
    if (px(x) >= client.right || px(y) >= client.bottom || !panel.pixels) return false;
    const unsigned char *p = panel.pixels + 4 * (px(y) * client.right + px(x));
    return p[0] == c.b && p[1] == c.g && p[2] == c.r;
}
static bool progress_filled(int x) { return pixel_matches(x, 426, accent()); }
static void check_palette(int field_x, int field_y) {
    /* Sample the blank space below the title and inside the current field. */
    check(pixel_matches(104, 34, app.dark ? CUI_RGB(0x252525) : CUI_RGB(0xffffff)) &&
          pixel_matches(field_x, field_y, app.dark ? CUI_RGB(0x383838) : CUI_RGB(0xf6f3f1)),
          app.dark ? "shared dark background and field" : "shared light background and field");
}
static void progress_check(void) {
    UpdateInfo saved = info;
    info.phase = UPDATE_DOWNLOADING; info.percent = 90; input_frame();
    check(progress_filled(316) && !progress_filled(328), "bar shows 90 percent on first frame");
    info.phase = UPDATE_CANCELED; input_frame();
    info.phase = UPDATE_DOWNLOADING; info.percent = 10; input_frame();
    check(progress_filled(44) && !progress_filled(56), "retry starts at the new 10 percent immediately");
    info.phase = UPDATE_READY; info.percent = 100; input_frame();
    check(progress_filled(350), "verified download fills the bar on first frame");
    info = saved; input_frame();
}
static const char *value_caption(void) {
    cui_id id = cui_make_id(panel.ui, "format");
    for (int i = 0; i < panel.ui->node_count; i++) {
        cui_node *node = &panel.ui->nodes[i];
        if (node->id == id && node->first >= 0) {
            const char *text = panel.ui->nodes[node->first].text;
            return text ? text : "";
        }
    }
    return "";
}
static void panel_size_check(void) {
    pump(60);
    RECT client; GetClientRect(app.window, &client);
    int width = panel_width();
    float hex = cui_measure_text(panel.ui, CUI_FONT_BODY, 16, "#DDDDDD", -1).width;
    check(!app.count && client.bottom == px(PANEL_COMPACT_HEIGHT) && client.right == px(width) &&
          bounds(FORMAT).w >= ceilf(hex) + SELECT_INSETS && !strcmp(value_caption(), "HEX") && !*panel_value(),
          "empty selector shows HEX without inventing a copyable color");
    snapshot("panel-empty.png");
    click_hit(FORMAT); pump(250); snapshot("empty-format-open.png"); choose_item("HWB");
    GetClientRect(app.window, &client);
    check(app.format == HWB && !strcmp(value_caption(), "HWB") && client.right > px(width) && client.bottom == px(PANEL_COMPACT_HEIGHT),
          "switching to HWB expands the empty panel horizontally");
    click_hit(FORMAT); choose_item("HEX");
    remember_color(RGB(200, 27, 130)); pump(280);
    GetClientRect(app.window, &client);
    check(app.count == 1 && client.right == px(width) && client.bottom == px(PANEL_HEIGHT),
          "first picked color reveals history without changing width");
    snapshot("panel-first-color.png");
    click_hit(FORMAT); pump(250);
    int previews = 0;
    for (int i = 0; i < panel.ui->node_count; i++)
        if (panel.ui->nodes[i].paint == format_preview) previews++;
    check(previews == FORMAT_COUNT, "one value selector previews all five formats");
    snapshot("format-preview-hex.png");
    /* The popup casts a shadow on both sides. Compare the two edges, one
       above the swatch location and one above empty panel space. */
    int y = px(101), x = px(HISTORY_MARGIN);
    check(!memcmp(panel.pixels + 4 * (y * client.right + x),
                  panel.pixels + 4 * (y * client.right + client.right - x - 1), 3),
          "the popup leaves no sliver of the history strip");
    /* Start keyboard navigation on HEX even if the desktop pointer happened
       to be over a different item when the popup appeared. */
    SendMessageW(app.window, WM_MOUSEMOVE, 0, MAKELPARAM(px(45), px(97)));
    input_frame();
    key_tap(VK_DOWN, false); key_tap(VK_RETURN, false); pump(350);
    check(app.format == HSL && !strcmp(value_caption(), "hsl(324.3, 76.2%, 44.5%)"),
          "keyboard selection updates the read-only value");
    app.dark = true; panel_refresh(); input_frame();
    click_hit(FORMAT); pump(250); snapshot("format-preview-hsl-dark.png");
    key_tap(VK_ESCAPE, false); pump(350);
    check(app.format == HSL && !popup_active(), "canceling the value menu preserves the format");
    app.dark = false; panel_refresh(); input_frame();
    click_hit(FORMAT); choose_item("HEX");
    static const char *const names[] = {"panel-hex.png", "panel-hsl.png", "panel-rgb.png", "panel-cmyk.png", "panel-hwb.png"};
    static const char *const options[] = {"HEX", "HSL", "RGB", "CMYK", "HWB"};
    static const char *const longest[] = {"#DDDDDD", "hsl(359.9, 99.9%, 99.9%)", "rgb(255, 255, 255)",
                                         "100,100,100,100", "hwb(359.9, 99.9%, 99.9%)"};
    for (int step = 1; step <= FORMAT_COUNT; step++) {
        int i = step % FORMAT_COUNT;
        click_hit(FORMAT); choose_item(options[i]);
        GetClientRect(app.window, &client);
        cui_rect format = cui_get_rect(panel.ui, cui_make_id(panel.ui, "format"));
        float text = cui_measure_text(panel.ui, CUI_FONT_BODY, 16, panel_value(), -1).width;
        float max_text = cui_measure_text(panel.ui, CUI_FONT_BODY, 16, longest[i], -1).width;
        int expected = max(PANEL_MIN_WIDTH, (int)ceilf(max_text) + 2 * ROW_SIDE + SELECT_INSETS);
        check(app.format == i && client.right == px(expected) && client.bottom == px(PANEL_HEIGHT) &&
              !strcmp(value_caption(), panel_value()) && format.w >= text + SELECT_INSETS &&
              bounds(PICK).x + bounds(PICK).w <= format.x && format.x + format.w <= bounds(COPY).x &&
              bounds(COPY).x + bounds(COPY).w <= (float)client.right * 96.f / app.dpi - 7,
              "the read-only value selector fits between the pipette and copy button in each format");
        snapshot(names[i]);
        int before = client.right;
        COLORREF original = app.color;
        app.color = RGB(0, 0, 0); refresh_value(); input_frame(); GetClientRect(app.window, &client);
        check(client.right == before, "shorter colors do not shrink the current format");
        app.color = original;
        refresh_value(); input_frame();
    }
    app.format = HEX; refresh_value(); pump(50);
    GetClientRect(app.window, &client); check(client.right == px(width), "short values preserve panel width");
    click_hit(MENU); GetClientRect(app.window, &client);
    check(client.right == px(PANEL_WIDTH), "settings retains its full width");
    click_hit(MENU); GetClientRect(app.window, &client);
    check(client.right == px(width), "return from settings restores the selected format width");
    RECT r = physical(bounds(SWATCH)); LPARAM point = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    SendMessageW(app.window, WM_RBUTTONDOWN, MK_RBUTTON, point);
    SendMessageW(app.window, WM_RBUTTONUP, 0, point);
    GetClientRect(app.window, &client);
    check(!app.count && panel.history_removed_count && client.bottom == px(PANEL_HEIGHT),
          "last color stays visible during deletion animation");
    pump(300); GetClientRect(app.window, &client);
    check(!app.count && !panel.history_removed_count && client.bottom == px(PANEL_COMPACT_HEIGHT),
          "history row collapses after last deletion finishes");
    snapshot("panel-empty-after-delete.png");
    cui_texture old_icons[ICON_COUNT];
    memcpy(old_icons, panel.icons, sizeof(old_icons));
    failing_icon = ICON_CHECK; app.dpi = 144;
    check(!load_icons() && panel.icon_size == 48 && !memcmp(old_icons, panel.icons, sizeof(old_icons)),
          "failed DPI change retains the complete previous icon set");
    failing_icon = -1;
    panel_layout(); pump(50); GetClientRect(app.window, &client);
    check(panel.icon_size == 72 && client.right == px(width) && client.bottom == px(PANEL_COMPACT_HEIGHT),
          "HEX panel scales at 150 percent DPI");
    snapshot("panel-empty-150.png");
    app.dpi = 96; app.has_color = false; refresh_value(); panel_layout(); pump(50);
}
static bool history_saved(void) {
    wchar_t saved[128], expected[128] = L"";
    GetPrivateProfileStringW(L"history", L"colors", L"", saved, ARRAYSIZE(saved), app.ini);
    for (int i = 0; i < app.count; i++) {
        wchar_t hex[96]; color_text(app.history[i], HEX, hex);
        if (i) wcscat(expected, L",");
        wcscat(expected, hex);
    }
    return !wcscmp(saved, expected);
}
static void history_capacity_check(void) {
    const COLORREF swatches[] = {RGB(108,88,179), RGB(158,89,185), RGB(207,90,143), RGB(231,102,106),
        RGB(240,144,96), RGB(239,183,97), RGB(218,204,114), RGB(166,191,130), RGB(107,170,151),
        RGB(98,159,178), RGB(96,134,176), RGB(8,127,112)};
    int narrow = panel_history_capacity();
    click_hit(FORMAT); choose_item("HWB");
    int wide = panel_history_capacity();
    for (int i = 0; i < HISTORY_MAX; i++) remember_color(swatches[i]);
    pump(280);
    cui_rect last = bounds(SWATCH + app.count - 1);
    check(narrow < wide && app.count == wide && last.w >= SWATCH_SIZE &&
          fabsf(last.x + last.w - (panel_width() - HISTORY_MARGIN)) < .01f && history_saved(),
          "wide history fills all slots between the two margins");
    snapshot("history-hwb.png");
    COLORREF newest[HISTORY_MAX];
    memcpy(newest, app.history, sizeof(newest));
    click_hit(MENU); click_hit(MENU);
    check(app.count == wide, "opening settings leaves the active format's history intact");
    click_hit(FORMAT); choose_item("HEX");
    check(app.count == narrow && !memcmp(app.history, newest, narrow * sizeof(COLORREF)) && history_saved(),
          "narrowing removes only the oldest colors from memory and INI");
    snapshot("history-hex.png");
    remember_color(newest[2]);
    check(app.count == narrow && app.history[0] == newest[2] && app.history[1] == newest[0] &&
          app.history[narrow - 1] == newest[narrow - 1] && history_saved(),
          "duplicate pick moves to the front without dropping another color");
    remember_color(RGB(12, 34, 56)); pump(280);
    check(app.count == narrow && app.history[0] == RGB(12, 34, 56) &&
          app.history[narrow - 1] == newest[narrow - 2] && history_saved(),
          "a full row evicts the oldest color on a new pick");
    click_hit(FORMAT); choose_item("HWB");
    check(app.count == narrow && history_saved(), "widening leaves discarded colors out of history");
    for (int i = 0; i < HISTORY_MAX; i++) remember_color(swatches[i]);
    start_picker(); picker_key('C'); cancel_picker();
    check(app.format == HWB && app.count == wide && history_saved(), "canceling a format preview does not prune history");
    start_picker(); picker_key('C');
    if (picker_active()) SendMessageW(pick.window, WM_KEYDOWN, VK_RETURN, 0);
    pump(280);
    check(app.format == HEX && app.count == narrow && app.history[0] == RGB(0, 0, 0) && history_saved(),
          "confirming the picker format applies its capacity before inserting the color");
    click_hit(FORMAT); choose_item("HWB");
    for (int i = 0; i < HISTORY_MAX; i++) remember_color(swatches[i]);
    click_hit(MENU); click_hit(FORMAT); choose_item("RGB");
    check(app.settings && app.count == panel_history_capacity() && app.count < wide && history_saved(),
          "default format changes use the RGB width while settings are open");
    click_hit(FORMAT); choose_item("HEX"); click_hit(MENU);
    check(app.count == narrow && history_saved(), "switching back to the HEX default drops only excess entries");
}
static bool bright_text_centered(int hit) {
    RECT r = physical(bounds(hit));
    RECT client; GetClientRect(app.window, &client);
    if (!panel.pixels || r.right > client.right || r.bottom > client.bottom) return false;
    int top = r.bottom, bottom = r.top;
    /* Only count bright glyphs inside the field, excluding its border and arrow. */
    int end = r.right - px(hit == FORMAT ? 30 : 5);
    for (int y = r.top + px(2); y < r.bottom - px(2); y++) {
        for (int x = r.left + px(5); x < end; x++) {
            if (panel.pixels[4 * (y * client.right + x) + 1] < 145) continue;
            top = min(top, y); bottom = y;
            break;
        }
    }
    return top <= bottom && abs(top + bottom + 1 - r.top - r.bottom) <= 2;
}
static void alignment_check(void) {
    bool dark = app.dark;
    app.dark = true;
    for (int dpi = 96; dpi <= 192; dpi += 24) {
        app.dpi = dpi; panel_layout();
        for (int i = 0; i < FORMAT_COUNT; i++) {
            app.format = i; refresh_value(); input_frame();
            RECT client; GetClientRect(app.window, &client);
            check(client.right == px(panel.format_widths[i]), "format width scales with DPI");
        }
        app.format = HEX; panel_set_value(L"#477C74"); input_frame();
        char name[64];
        snprintf(name, sizeof(name), "panel-dark-hex-%d.png", dpi * 100 / 96);
        snapshot(name);
        check(bright_text_centered(FORMAT), "color value is vertically centered in the selector");
    }
    app.dark = dark; app.dpi = 96; refresh_value(); panel_layout(); input_frame();
}
static bool icon_highlighted(int hit) {
    RECT r = physical(bounds(hit)), client;
    GetClientRect(app.window, &client);
    if (!panel.pixels || r.right > client.right || r.bottom > client.bottom) return false;
    cui_color c = accent();
    /* Ignore the keyboard focus outline and allow antialiasing on thin strokes. */
    for (int y = r.top + px(5); y < r.bottom - px(5); y++) {
        for (int x = r.left + px(5); x < r.right - px(5); x++) {
            const unsigned char *p = panel.pixels + 4 * (y * client.right + x);
            if (p[1] - p[2] > (c.g - c.r) / 2 && p[0] - p[2] > (c.b - c.r) / 2) return true;
        }
    }
    return false;
}
static void icon_hover_check(void) {
    const int hits[] = {MENU, HIDE, QUIT, PICK, COPY};
    for (size_t i = 0; i < ARRAYSIZE(hits); i++) {
        int hit = hits[i];
        cui_rect r = bounds(hit);
        int x = (int)(r.x + r.w / 2), y = (int)(r.y + r.h / 2);
        SendMessageW(app.window, WM_MOUSEMOVE, 0, MAKELPARAM(px(x), px(y)));
        input_frame();
        check(icon_highlighted(hit) && pixel_matches((int)r.x + 4, y, surface()),
              "hover tints the icon and leaves the panel background unchanged");
        if (hit == COPY) snapshot(app.dark ? "copy-hover-dark.png" : "copy-hover-light.png");
        if (hit == MENU && app.dark) snapshot("settings-icon-hover.png");
        SendMessageW(app.window, WM_MOUSELEAVE, 0, 0);
        input_frame();
        check(!icon_highlighted(hit) && pixel_matches((int)r.x + 4, y, surface()),
              "leaving the icon restores neutral ink without a background tile");
    }
}
static void copy_feedback_check(void) {
    bool dark = app.dark;
    app.dark = true;
    allow_clipboard = true;
    panel_set_value(L"#477C74"); panel_refresh(); input_frame();
    check(!panel.copied_until && !icon_highlighted(COPY), "clipboard icon starts idle without highlight");
    snapshot("copy-idle.png");
    icon_hover_check();
    check_palette(43, 48);
    click_hit(COPY);
    ULONGLONG first = panel.copied_until;
    check(first > GetTickCount64() && !wcscmp(copied, L"#477C74"), "successful clipboard write shows the arrow");
    snapshot("copy-success.png");
    check(icon_highlighted(COPY), "successful copy highlights the arrow in dark mode");
    pump(80); click_hit(COPY);
    check(panel.copied_until > first, "a second successful copy extends the feedback");
    pump(COPY_FEEDBACK_MS + 100);
    check(!panel.copied_until && !icon_highlighted(COPY), "idle CUI wakeup restores the plain clipboard");
    snapshot("copy-restored.png");
    app.dark = false; panel_refresh(); input_frame();
    check(!icon_highlighted(COPY), "plain clipboard stays neutral in light mode");
    icon_hover_check();
    click_hit(COPY); snapshot("copy-success-light.png");
    check(icon_highlighted(COPY), "successful copy highlights the arrow in light mode");
    reject_write = true; click_hit(COPY);
    check(!panel.copied_until && !copied[0] && !icon_highlighted(COPY), "rejected clipboard write clears previous success");
    reject_write = false;
    panel_set_value(L""); click_hit(COPY);
    check(!panel.copied_until, "empty value never shows success");
    RECT r = physical(bounds(SWATCH));
    LPARAM point = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    SendMessageW(app.window, WM_LBUTTONDBLCLK, MK_LBUTTON, point);
    SendMessageW(app.window, WM_LBUTTONUP, 0, point); pump(30);
    check(panel.copied_until && copied[0], "double-clicking history keeps feedback after mouse release");
    click_hit(SWATCH + 1);
    check(!panel.copied_until, "changing the color clears the feedback");
    allow_clipboard = false;
    app.dark = dark; refresh_value(); panel_layout(); input_frame();
}
static void controls_check(void) {
    cui_platform_iface platform = {.set_clipboard = set_clipboard, .get_clipboard = test_paste, .set_text_input_rect = ime_caret};
    cui_set_platform(panel.ui, &platform);
    allow_clipboard = true;
    wchar_t expected[96]; color_text(app.color, app.format, expected);
    char original[96]; strcpy(original, panel_value());
    click_hit(FORMAT); key_tap(VK_ESCAPE, false); pump(350);
    key_tap('A', true); type_text(L"#123456 颜色值 Ω"); key_tap('V', true);
    key_tap(VK_BACK, false); key_tap(VK_DELETE, false); key_tap('X', true);
    check(!strcmp(panel_value(), original) && !strcmp(value_caption(), original),
          "typing, paste, deletion and cut cannot change the read-only color");
    key_tap('C', true);
    check(!wcscmp(copied, expected) && panel.copied_until, "Ctrl+C copies the displayed value with feedback");
    click_hit(FORMAT); pump(250);
    check(popup_active() && panel.menu_extent, "main CUI dropdown opens beyond compact panel");
    snapshot("main-format-open.png");
    choose_item("HWB");
    RECT client; GetClientRect(app.window, &client);
    check(app.format == HWB && client.bottom == px(PANEL_HEIGHT), "mouse selects last option and compact window size returns");
    color_text(app.color, HWB, expected); click_hit(COPY);
    check(!wcscmp(copied, expected) && !strcmp(value_caption(), panel_value()), "copy uses the new format without menu labels");
    allow_clipboard = false;
    click_hit(FORMAT); key_tap(VK_ESCAPE, false); pump(400);
    check(!popup_active() && IsWindowVisible(app.window), "Escape dismisses dropdown without hiding panel");
    app.format = HEX; refresh_value(); input_frame();
    click_hit(MENU); pump(200);
    bool taken = RegisterHotKey(NULL, 42, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_F9);
    check(taken, "reserve a conflicting replacement shortcut");
    click_hit(SHORTCUT); key_tap('A', true); type_text(L"Ctrl+Shift+F9"); key_tap(VK_RETURN, false);
    check(panel.shortcut_error && app.hotkey_id && !wcscmp(app.hotkey, L"Ctrl+Shift+F8"),
          "rejected shortcut leaves the previous binding intact");
    if (taken) UnregisterHotKey(NULL, 42);
    key_tap(VK_RETURN, false);
    check(!panel.shortcut_error && app.hotkey_id && !wcscmp(app.hotkey, L"Ctrl+Shift+F9"),
          "Enter retries the same shortcut after the conflict clears");
    int saved_id = app.hotkey_id;
    key_tap('A', true); type_text(L"bad shortcut"); key_tap(VK_RETURN, false);
    check(panel.shortcut_error && app.hotkey_id == saved_id, "invalid edit keeps the working shortcut registered");
    key_tap(VK_ESCAPE, false);
    check(!strcmp(panel.shortcut, "Ctrl+Shift+F9") && !panel.shortcut_error, "Escape restores saved shortcut");
    click_hit(FORMAT); key_tap(VK_DOWN, false); key_tap(VK_RETURN, false); pump(350);
    check(app.default_format == HSL, "keyboard selects CUI default format");
    click_hit(LANGUAGE); choose_item("English");
    check(app.english, "CUI language menu switches language");
    click_hit(THEME); choose_item("Dark");
    check(app.dark, "CUI theme menu switches theme");
    snapshot("settings-cui-dark-en.png");
    click_hit(HOME); check(!wcscmp(opened_link, L"https://github.com/Hunlongyu/color-picker"), "About website row opens project URL");
    click_hit(ISSUES); check(!wcscmp(opened_link, L"https://github.com/Hunlongyu/color-picker/issues"), "About feedback row opens issues URL");
    SendMessageW(app.window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet"); pump(20);
    check(app.english && app.dark, "settings notification preserves manual language and theme");
    click_hit(LANGUAGE); choose_item("System default");
    check(app.language == LANGUAGE_SYSTEM && !app.english && app.dark, "CUI language can independently follow system");
    click_hit(THEME); choose_item("系统默认");
    check(app.theme == THEME_SYSTEM && !app.dark, "CUI theme can follow system");
    snapshot("settings-system.png");
    system_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); system_light = 0;
    SendMessageW(app.window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet"); pump(50);
    check(app.english && app.dark && app.language == LANGUAGE_SYSTEM && app.theme == THEME_SYSTEM,
          "system change updates visible appearance while keeping system options selected");
    snapshot("settings-system-dark-en.png");
    system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); system_light = 1;
    SendMessageW(app.window, WM_THEMECHANGED, 0, 0); pump(50);
    check(!app.english && !app.dark, "theme notification refreshes followed appearance");
    app.format = app.default_format = HEX;
    panel_refresh(); refresh_value(); click_hit(MENU); pump(200);
}
int wmain(int argc, wchar_t **argv) {
    if (argc < 2) return 2;
    SetCurrentDirectoryW(argv[1]);
    wchar_t desktop_name[80]; swprintf(desktop_name, 80, L"CPUpdateQA%lu", GetCurrentProcessId());
    HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!desktop || !SetThreadDesktop(desktop)) return 2;
    app.instance = GetModuleHandleW(NULL); app.dpi = 96;
    wchar_t *invalid_args[] = {argv[0], L"--au-wait-pid=0", L"--startup"};
    check(resolve_launch_mode(3, invalid_args) == LAUNCH_STARTUP, "invalid predecessor preserves startup mode");
    invalid_args[1] = L"--au-wait-pid=4294967296";
    check(resolve_launch_mode(2, invalid_args) == LAUNCH_NORMAL, "out-of-range predecessor cannot trigger cleanup");
    bool exit_install = argc > 2 && !wcscmp(argv[2], L"--exit-install");
    if (exit_install) {
        swprintf(app.ini, MAX_PATH, L"%ls\\color-picker.ini", argv[1]);
        WritePrivateProfileStringW(L"history", L"colors",
            L"#102030,#112233,#223344,#334455,#445566,#556677,#667788,#778899,#8899AA,#99AABB,#AABBCC,#DDEEFF", app.ini);
    }
    check(load_settings() && silent_updates_enabled() && !update_check_delay(),
          "fresh preferences enable automatic and silent updates");
    appearance_check(argv[1]);
    wcscpy(app.hotkey, L"Ctrl+Shift+F8");
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_WIN95_CLASSES}; InitCommonControlsEx(&controls);
    WNDCLASSW cls = {.style = CS_DBLCLKS, .hInstance = app.instance, .lpfnWndProc = main_proc,
                     .lpszClassName = L"CPUpdatePanelQA"}; RegisterClassW(&cls);
    app.window = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP | WS_CLIPCHILDREN,
                                0, 0, PANEL_WIDTH, PANEL_HEIGHT, NULL, NULL, app.instance, NULL);
    if (!panel_init()) return 3;
    panel_ready = true;
    check(au_sha256_file(L"next.bin", digest) == AU_OK, "fixture SHA-256 computed");
    if (exit_install) {
        check(app.count == panel_history_capacity() && app.history[0] == RGB(16,32,48) && history_saved(),
              "startup trims saved history to the measured default format width");
        start_update(false);
        wait_for_download();
        settle();
        check(info.phase == UPDATE_READY && update_has_notice() && transfers == 1 &&
              !IsWindowVisible(app.window) && !app.settings && !app.update_view,
              "automatic check downloads and verifies once without opening UI");
        show_panel(); pump(120); snapshot("panel-update-badge.png"); click_hit(NOTICE);
        check(app.update_view && wcsstr(update_status(), L"退出"), "ready badge opens exit installation details");
        snapshot("ready-silent.png"); click_hit(MENU); click_hit(MENU); click_hit(HIDE);
        check(!IsWindowVisible(app.window) && update_has_notice() && !job.closing,
              "hiding to tray leaves the ready update pending");
        SendMessageW(app.window, WM_CLOSE, 0, 0);
        check(!IsWindow(app.window) && job.closing, "normal quit tears down the window before installation");
        if (failures) return 1;
        panel_destroy(); update_shutdown();
        check(false, "normal exit must install the verified update");
        return 1;
    }
    hotkey_check();
    canvas_check();
    panel_size_check();
    history_capacity_check();
    alignment_check();
    copy_feedback_check();
    controls_check();
    snapshot("panel.png");
    check_palette(43, 48);
    click_hit(MENU); snapshot("settings-light.png");
    check_palette(180, 87);
    check(panel_height() == SETTINGS_HEIGHT && cui_get_rect(panel.ui, control_id(SHORTCUT)).w > 100,
          "settings expands and shows CUI shortcut input");
    system_light = 0;
    refresh_appearance(); panel_refresh(); snapshot("settings-dark.png");
    check_palette(180, 87);
    check(pixel_matches(28, 79, CUI_RGB(0x2e2e2e)), "dark settings cards retain their neutral fill");
    system_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); system_light = 0;
    refresh_appearance(); panel_refresh(); snapshot("settings-dark-en.png");
    system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); system_light = 1;
    refresh_appearance(); panel_refresh();
    click_hit(AUTO_UPDATE);
    check(!app.auto_update && app.silent_update && !silent_updates_enabled(), "auto off suspends silent preference");
    click_hit(SILENT_UPDATE);
    check(app.silent_update, "paused silent toggle cannot be changed");
    snapshot("settings-paused.png");
    app.last_update_check = (UINT)time(NULL);
    click_hit(AUTO_UPDATE);
    check(silent_updates_enabled() && !update_busy(), "reenabling preserves silent choice and rate limit");
    click_hit(SILENT_UPDATE);
    check(!silent_updates_enabled() && GetPrivateProfileIntW(L"settings", L"silentUpdate", 1, app.ini) == 0,
          "silent switch persists manual mode");
    click_hit(MENU);
    app.last_update_check = 0;
    fixture = 1; start_update(false); settle();
    check(job.ctx && job.ctx->mirror_count == 1 && !wcscmp(job.ctx->mirrors[0], L"{url}"),
          "Color Picker keeps direct downloads when the updater adds default mirrors");
    check(info.phase == UPDATE_FAILED && !app.settings && !update_has_notice(), "automatic failure is quiet");
    start_update(false);
    check(!update_busy() && update_check_delay() &&
          app.last_update_check == GetPrivateProfileIntW(L"settings", L"lastUpdateCheck", 0, app.ini),
          "automatic checks are throttled for 24 hours across launches");
    fixture = 2; click_hit(MENU); click_hit(CHECK_UPDATE); settle();
    check(info.phase == UPDATE_CURRENT && app.update_view && !update_has_notice(), "manual check reports current version");
    snapshot("update-current.png");
    fixture = 3; start_update(true); settle();
    check(info.phase == UPDATE_FAILED && !update_has_notice(), "invalid release digest cannot enable installation");
    click_hit(MENU); click_hit(MENU);
    app.last_update_check -= 86400;
    fixture = 0; ShowWindow(app.window, SW_HIDE); start_update(false); settle();
    check(info.phase == UPDATE_AVAILABLE && !IsWindowVisible(app.window) && !app.settings && transfers == 0,
          "startup check marks update without showing panel or downloading");
    check(!update_has_notice() && update_can_view() && wcsstr(info.notes, L"新版更新说明"),
          "release notes are available in settings without a premature badge");
    show_panel(); snapshot("panel-update-available.png");
    check(hit_test(MAKELPARAM(px(46), px(16))) == NONE, "hidden badge leaves the title bar draggable beside Settings");
    click_hit(MENU); click_hit(CHECK_UPDATE);
    check(app.update_view && cui_get_rect(panel.ui, cui_make_id(panel.ui, "release-notes")).h > 0,
          "settings opens CUI release notes");
    snapshot("update-available.png");
    progress_check();
    click_hit(UPDATE_ACTION); pump(40); update_progress();
    check(info.phase == UPDATE_DOWNLOADING && info.percent > 0 && info.percent < 100, "download reports intermediate progress");
    snapshot("update-progress.png"); click_hit(UPDATE_ACTION); settle();
    check(info.phase == UPDATE_CANCELED && !update_has_notice() && update_can_view(), "cancel keeps release available for retry");
    wchar_t temp[MAX_PATH + 16]; GetModuleFileNameW(NULL, temp, MAX_PATH); wcscat(temp, L".autmp");
    check(GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES, "cancel removes partial download");
    au_asset_t oversized = *job.asset; oversized.size = MAX_UPDATE_BYTES + 1;
    check(check_update_asset(&oversized) == AU_ERR_NO_ASSET, "oversized asset is rejected before transfer");
    fixture = 4; click_hit(UPDATE_ACTION); settle();
    check(info.phase == UPDATE_FAILED && job.oversized && GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES,
          "unexpected oversized transfer stops and removes partial file");
    fixture = 0;
    corrupt = true; click_hit(UPDATE_ACTION); settle();
    check(info.phase == UPDATE_FAILED && job.result == AU_ERR_HASH && !update_has_notice(), "hash mismatch blocks installation");
    check(GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES, "hash failure removes download");
    snapshot("update-error.png");
    corrupt = false; unknown_size = true; click_hit(UPDATE_ACTION); pump(40);
    check(info.phase == UPDATE_DOWNLOADING && info.percent == -1, "unknown content length uses indeterminate progress");
    check(cui_needs_redraw(panel.ui), "indeterminate CUI progress schedules redraws");
    settle(); check(info.phase == UPDATE_READY && info.percent == 100, "verified download waits for restart action");
    check(update_has_notice() && !wcscmp(action_label(), L"重启安装"), "ready state offers explicit restart");
    click_hit(MENU); click_hit(MENU); snapshot("panel-update-badge.png");
    check(hit_test(MAKELPARAM(px(16), px(16))) == MENU &&
          hit_test(MAKELPARAM(px(46), px(16))) == NOTICE &&
          hit_test(MAKELPARAM(px(panel_width() - 76), px(16))) == NONE,
          "verified update sits directly beside Settings and frees its old title bar position");
    click_hit(NOTICE);
    check(app.update_view, "verified update badge opens release notes");
    snapshot("update-ready.png");
    check_palette(290, 342);
    system_language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); system_light = 0; refresh_appearance();
    app.dpi = 144; panel_layout(); snapshot("update-ready-dark-150.png");
    check_palette(290, 342);
    check(progress_filled(350), "verified bar remains full at 150 percent in dark mode");
    RECT client; GetClientRect(app.window, &client);
    check(client.right == 558 && client.bottom == 732 && panel.icon_size == 72, "DPI change rerasterizes SVGs and resizes details");
    if (argc > 2 && !wcscmp(argv[2], L"--install")) {
        check(failures == 0, "pre-install checks pass");
        if (failures) return 1;
        update_action();
        check(false, "installer must replace and restart the test process");
    }
    if (info.phase != UPDATE_READY) return 1;
    au_version_t wrong = job.release->ver;
    wrong.patch++;
    check(verify_update_package(job.package, job.asset, &wrong) == AU_ERR_NO_ASSET,
          "valid SHA-256 cannot override a mismatched file version");
    wchar_t backup[MAX_PATH + 4]; GetModuleFileNameW(NULL, backup, MAX_PATH); wcscat(backup, L".old");
    if (!CreateDirectoryW(backup, NULL)) return 1;
    check(apply_update_package(job.ctx, job.package, false) == AU_ERR_REPLACE && RemoveDirectoryW(backup),
          "installation preserves an unrelated directory at the backup path");
    FILE *changed_file = _wfopen(temp, L"ab");
    if (!changed_file) return 1;
    fputc(42, changed_file); fclose(changed_file);
    update_action();
    check(info.phase == UPDATE_FAILED && job.result == AU_ERR_HASH && !update_has_notice() &&
          GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES, "install rechecks and discards a changed EXE");
    update_destroy(); fixture = 0; app.dpi = 96;
    system_language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); system_light = 1; refresh_appearance();
    start_update(false); set_auto_update(false); settle();
    check(info.phase == UPDATE_IDLE && !update_has_notice(), "disabling automatic checks cancels a background check quietly");
    start_update(true); settle();
    check(info.phase == UPDATE_AVAILABLE && !update_has_notice(), "manual checks work with automatic checks disabled");
    update_destroy(); set_auto_update(true);
    set_silent_update(true); start_update(true); wait_for_download();
    set_silent_update(false); settle();
    check(info.phase == UPDATE_CANCELED && GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES,
          "disabling silent updates cancels background download and cleans staging");
    update_action(); settle();
    check(info.phase == UPDATE_READY && update_close(), "manual download is ready on quit");
    update_shutdown();
    check(GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES, "manual mode never replaces the EXE on quit");
    start_update(true); settle(); update_action(); pump(30);
    check(!update_close(), "exit cancels worker before destroying its context"); settle();
    check(!IsWindow(app.window), "window exits after cancellation completes");
    panel_destroy(); update_shutdown(); CloseDesktop(desktop);
    printf("Failures: %d\n", failures); return failures ? 1 : 0;
}
