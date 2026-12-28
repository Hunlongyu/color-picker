#include "app.h"
#include "icons.h"
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <imm.h>
#include <cui/cui.h>
#include <cui/cui_render.h>
#include <cui/cui_icons.h>
/* Keep host adapters for absolute widget placement, select popup geometry
   and glyph ink bounds here. CUI 1.6 exposes separate public focus APIs. */
#include <cui_internal.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

enum Hit { NONE, MENU, HOME, ISSUES, QUIT, PICK, FORMAT, STATUS, NOTICE, LANGUAGE, THEME,
           CLOSE_TO_TRAY, AUTO_UPDATE, SILENT_UPDATE, CHECK_UPDATE, UPDATE_ACTION, SHORTCUT, SWATCH };
enum { TIMER_HISTORY = 0x4350, TIMER_CUI, HISTORY_DURATION_MS = 240, COPY_FEEDBACK_MS = 1000 };
enum { MENU_GAP = 6, MENU_SPACE = 208 };
enum { GRIP_WIDTH = 20, BUTTON_SIZE = 30, ROW_Y = (PANEL_COMPACT_HEIGHT - BUTTON_SIZE) / 2,
       SELECT_INSETS = 44, SELECT_MIN = 134, HISTORY_MARGIN = 8, HISTORY_Y = PANEL_COMPACT_HEIGHT };
static const char *const format_names[FORMAT_COUNT] = {"HEX", "HSL", "RGB", "CMYK", "HWB"};
typedef struct {
    cui_rect rect;
    cui_corners corners;
    cui_color color;
} RemovedSwatch;
static struct {
    cui_ctx *ui;
    cui_sw_renderer *renderer;
    cui_texture icons[ICON_COUNT];
    int icon_size;
    float main_text_shift_em;
    int format_widths[FORMAT_COUNT];
    HWND tips, menu;
    cui_id menu_id;
    RECT menu_source;
    int bitmap_width, bitmap_height;
    int region_width, region_height;
    UINT region_dpi;
    int hover;
    bool menu_below, shortcut_dirty, shortcut_error, suppress_history;
    wchar_t surrogate;
    char value[96], shortcut[192];
    char *clipboard;
    ULONGLONG last_frame, copied_until;
    cui_rect history_from[HISTORY_MAX];
    float history_alpha_from[HISTORY_MAX];
    RemovedSwatch history_removed[HISTORY_MAX];
    int history_removed_count;
    ULONGLONG history_started;
    float history_progress;
    bool history_reorder;
    unsigned char *pixels;
    size_t capacity;
} panel = {.history_progress = 1.f};

static void update_tips(void);
static void activate(int hit);
static void draw_labels(cui_ctx *ui);
static void draw_controls(cui_ctx *ui);
static void commit_shortcut(void);
static RECT sync_geometry(bool layout);
static void close_popups(void);

static char *utf8(const wchar_t *text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    char *result = n > 0 ? malloc((size_t)n) : NULL;
    if (result) WideCharToMultiByte(CP_UTF8, 0, text, -1, result, n, NULL, NULL);
    return result;
}
void panel_set_value(const wchar_t *text) {
    char value[sizeof(panel.value)];
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, value, sizeof(value), NULL, NULL);
    if (n && strcmp(value, panel.value)) {
        memcpy(panel.value, value, (size_t)n);
        panel.copied_until = 0;
    }
}
static void control_name(int hit, char name[32]) {
    snprintf(name, 32, "control-%d", hit);
}
static cui_id control_id(int hit) {
    char id[32]; control_name(hit, id);
    return cui_make_id(panel.ui, id);
}
static bool popup_active(void) {
    for (int i = 0; i < panel.ui->popup_count; i++)
        if (panel.ui->popups[i].open) return true;
    return false;
}
static void close_popups(void) {
    if (panel.menu) ShowWindow(panel.menu, SW_HIDE);
    panel.menu_below = false;
    if (!panel.ui) return;
    for (int i = 0; i < panel.ui->popup_count; i++) {
        panel.ui->popups[i].open = false;
        panel.ui->popups[i].s = (cui_spring){0};
    }
    cui_focus_id(panel.ui, 0);
    panel.ui->active = 0;
}
static void set_clipboard(void *unused, const char *text) {
    (void)unused;
    bool copied = copy_text(text);
    if (app.settings || !IsWindowVisible(app.window)) return;
    /* A partial selection is not the whole color value. */
    panel.copied_until = copied && !strcmp(text, panel.value) ? GetTickCount64() + COPY_FEEDBACK_MS : 0;
    InvalidateRect(app.window, NULL, FALSE);
}
void copy_value(void) {
    set_clipboard(NULL, panel.value);
}
static const char *get_clipboard(void *unused) {
    (void)unused;
    free(panel.clipboard); panel.clipboard = NULL;
    if (OpenClipboard(app.window)) {
        HANDLE data = GetClipboardData(CF_UNICODETEXT);
        const wchar_t *text = data ? GlobalLock(data) : NULL;
        if (text) { panel.clipboard = utf8(text); GlobalUnlock(data); }
        CloseClipboard();
    }
    return panel.clipboard ? panel.clipboard : "";
}
static void ime_caret(void *unused, cui_rect caret) {
    (void)unused;
    HIMC imc = ImmGetContext(app.window);
    if (imc) {
        COMPOSITIONFORM form = {.dwStyle = CFS_POINT, .ptCurrentPos = {px((int)caret.x), px((int)(caret.y + caret.h))}};
        ImmSetCompositionWindow(imc, &form);
        ImmReleaseContext(app.window, imc);
    }
}
static bool load_font(void) {
    const wchar_t *files[] = {L"msyh.ttc", L"segoeui.ttf", L"simsun.ttc"};
    for (int i = 0; i < 3; i++) {
        wchar_t path[MAX_PATH]; GetWindowsDirectoryW(path, MAX_PATH);
        wcscat(path, L"\\Fonts\\"); wcscat(path, files[i]);
        HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE) continue;
        DWORD size = GetFileSize(file, NULL), got = 0;
        void *data = size != INVALID_FILE_SIZE ? malloc(size) : NULL;
        cui_font font = data && ReadFile(file, data, size, &got, NULL) && got == size
                            ? cui_font_load_memory(panel.ui, data, size, true) : -1;
        free(data); CloseHandle(file);
        if (font >= 0) {
            cui_font_set_role(panel.ui, CUI_FONT_BODY, font);
            cui_font_set_role(panel.ui, CUI_FONT_MEDIUM, font);
            /* CUI centers the font box. Center the main row on the 0.75 em
               capitals and digits instead, before rounding to device pixels. */
            cui_text_metrics m = cui_measure_text(panel.ui, CUI_FONT_BODY, 1.f, "", 0);
            panel.main_text_shift_em = (.75f - m.ascent - m.descent) * .5f;
            return true;
        }
    }
    return false;
}

int panel_height(void) {
    if (app.settings) return app.update_view ? UPDATE_HEIGHT : SETTINGS_HEIGHT;
    return app.count || panel.history_removed_count ? PANEL_HEIGHT : PANEL_COMPACT_HEIGHT;
}
static int value_width(void) {
    return max(SELECT_MIN, panel.format_widths[app.format]);
}
static int picker_x(void) {
    return GRIP_WIDTH + BUTTON_SIZE * (update_has_notice() ? 2 : 1);
}
static int value_x(void) {
    return picker_x() + BUTTON_SIZE + 4;
}
int panel_width(void) {
    return app.settings ? PANEL_WIDTH : value_x() + value_width() + BUTTON_SIZE + 8;
}
static void measure_format_widths(void) {
    static const char *const samples[FORMAT_COUNT] = {
        "#DDDDDD", "hsl(359.9, 99.9%, 99.9%)", "rgb(255, 255, 255)",
        "100,100,100,100", "hwb(359.9, 99.9%, 99.9%)"
    };
    /* Reserve the longest value plus the chevron and text margins. */
    for (int i = 0; i < FORMAT_COUNT; i++) {
        float width = cui_measure_text(panel.ui, CUI_FONT_BODY, 16, samples[i], -1).width;
        panel.format_widths[i] = (int)ceilf(width) + SELECT_INSETS;
    }
}
int panel_history_capacity(void) {
    /* Keep the existing six HEX slots and one extra for each additional
       button width. The current count and update badge never affect retention. */
    return min(HISTORY_MAX, 2 + value_width() / BUTTON_SIZE);
}
static float history_width(void) {
    return (float)(panel_width() - 2 * HISTORY_MARGIN) / panel_history_capacity();
}
static cui_color accent(void) { return app.dark ? CUI_RGB(0x65ddc4) : CUI_RGB(0x087f70); }
static cui_color muted(void) { return app.dark ? CUI_RGB(0xa8b3be) : CUI_RGB(0x65737f); }
static cui_color card(void) { return app.dark ? CUI_RGB(0x2e2e2e) : CUI_RGB(0xffffff); }
static cui_color edge(void) { return app.dark ? CUI_RGB(0x38424c) : CUI_RGB(0xe1e7ea); }

static cui_color surface(void) {
    return app.dark ? CUI_RGB(0x252525) : CUI_RGB(0xffffff);
}
static cui_color field(void) {
    return app.dark ? CUI_RGB(0x383838) : CUI_RGB(0xf6f3f1);
}
static cui_color ink(void) {
    return app.dark ? CUI_RGB(0xf3f1ef) : CUI_RGB(0x333333);
}
static cui_color from_pixel(COLORREF c) {
    return (cui_color){GetRValue(c), GetGValue(c), GetBValue(c), 255};
}
static cui_rect bounds(int hit) {
    switch (hit) {
    case MENU:
        return app.settings ? (cui_rect){1, 1, 30, 30} : (cui_rect){GRIP_WIDTH, ROW_Y, BUTTON_SIZE, BUTTON_SIZE};
    case NOTICE:
        return (cui_rect){GRIP_WIDTH + BUTTON_SIZE, ROW_Y, BUTTON_SIZE, BUTTON_SIZE};
    case HOME:
        return (cui_rect){17, 537, 338, 41};
    case ISSUES:
        return (cui_rect){17, 579, 338, 40};
    case QUIT:
        return app.settings ? (cui_rect){PANEL_WIDTH - 31, 1, 30, 30}
                            : (cui_rect){(float)panel_width() - BUTTON_SIZE - 4, ROW_Y, BUTTON_SIZE, BUTTON_SIZE};
    case PICK:
        return (cui_rect){(float)picker_x(), ROW_Y, BUTTON_SIZE, BUTTON_SIZE};
    case FORMAT:
        return app.settings ? (cui_rect){194, 117, 146, 32}
                            : (cui_rect){(float)value_x(), ROW_Y, (float)value_width(), BUTTON_SIZE};
    case STATUS:
        return (cui_rect){143, 77, 12, 12};
    case LANGUAGE: return (cui_rect){194, 196, 146, 32};
    case THEME: return (cui_rect){194, 244, 146, 32};
    case CLOSE_TO_TRAY: return (cui_rect){28, 290, 312, 36};
    case AUTO_UPDATE: return (cui_rect){28, 422, 312, 36};
    case SILENT_UPDATE: return (cui_rect){28, 466, 312, 36};
    case CHECK_UPDATE: return (cui_rect){210, 374, 130, 34};
    case UPDATE_ACTION: return (cui_rect){16, 438, 340, 34};
    case SHORTCUT: return (cui_rect){168, 67, 172, 32};
    default: {
        float width = history_width();
        cui_rect r = {HISTORY_MARGIN + (hit - SWATCH) * width, HISTORY_Y, width, BUTTON_SIZE};
        float t = panel.history_progress;
        if (t < 1.f) {
            cui_rect from = panel.history_from[hit - SWATCH];
            float remaining = 1.f - t;
            float eased = 1.f - remaining * remaining * remaining;
            r.x = from.x + (r.x - from.x) * eased;
            r.y = from.y + (r.y - from.y) * eased;
            r.w = from.w + (r.w - from.w) * eased;
            r.h = from.h + (r.h - from.h) * eased;
            if (hit == SWATCH && panel.history_reorder)
                r.y -= 16.f * t * (1.f - t);
        }
        return r;
    }
    }
}
static cui_corners swatch_corners(int index) {
    return (cui_corners){index == 0 ? 4.f : 0.f, index == app.count - 1 ? 4.f : 0.f,
                         index == app.count - 1 ? 4.f : 0.f, index == 0 ? 4.f : 0.f};
}
static float swatch_opacity(int index) {
    float remaining = 1.f - panel.history_progress;
    return 1.f - (1.f - panel.history_alpha_from[index]) * remaining * remaining;
}
static RemovedSwatch removed_swatch(int index) {
    RemovedSwatch swatch = panel.history_removed[index];
    float remaining = 1.f - panel.history_progress;
    float shrink = .35f * (1.f - remaining * remaining * remaining);
    swatch.rect.x += swatch.rect.w * shrink * .5f;
    swatch.rect.y += swatch.rect.h * shrink * .5f;
    swatch.rect.w *= 1.f - shrink;
    swatch.rect.h *= 1.f - shrink;
    swatch.color.a = (uint8_t)(swatch.color.a * remaining * remaining);
    return swatch;
}
static void finish_history_animation(void) {
    KillTimer(app.window, TIMER_HISTORY);
    bool was_animating = panel.history_progress < 1.f;
    panel.history_progress = 1.f;
    panel.history_removed_count = 0;
    if (was_animating) {
        if (panel.hover >= SWATCH)
            panel.hover = NONE;
        update_tips();
    }
}
static void fit_history(bool report_error) {
    int limit = panel_history_capacity();
    if (app.count <= limit) return;
    app.count = limit;
    save_history(report_error);
}
static bool capture_history_animation(cui_rect previous[HISTORY_MAX], float opacity[HISTORY_MAX]) {
    if (app.settings || !IsWindowVisible(app.window)) {
        finish_history_animation();
        return false;
    }
    /* Capture the displayed positions before the history array is reordered.
       Further picks and deletions continue from an unfinished transition. */
    for (int i = 0; i < app.count; i++) {
        previous[i] = bounds(SWATCH + i);
        opacity[i] = swatch_opacity(i);
    }
    int count = 0;
    for (int i = 0; i < panel.history_removed_count; i++) {
        RemovedSwatch swatch = removed_swatch(i);
        if (swatch.color.a)
            panel.history_removed[count++] = swatch;
    }
    panel.history_removed_count = count;
    return true;
}
static void start_history_animation(void) {
    panel.history_started = GetTickCount64();
    panel.history_progress = 0.f;
    if (!SetTimer(app.window, TIMER_HISTORY, 16, NULL))
        finish_history_animation();
}
void panel_animate_history(int previous_index, int next_count) {
    cui_rect previous[HISTORY_MAX] = {{0}};
    float opacity[HISTORY_MAX] = {0};
    if (!capture_history_animation(previous, opacity))
        return;
    bool is_new = previous_index == app.count;
    panel.history_reorder = !is_new;
    float width = history_width();
    panel.history_from[0] = is_new ? (cui_rect){HISTORY_MARGIN + width * .15f, HISTORY_Y + BUTTON_SIZE * .15f,
                                               width * .7f, BUTTON_SIZE * .7f} : previous[previous_index];
    panel.history_alpha_from[0] = is_new ? 0.f : opacity[previous_index];
    for (int i = 1; i < next_count; i++) {
        int source = i <= previous_index ? i - 1 : i;
        panel.history_from[i] = previous[source];
        panel.history_alpha_from[i] = opacity[source];
    }
    start_history_animation();
}
static void animate_history_removal(int index) {
    cui_rect previous[HISTORY_MAX] = {{0}};
    float opacity[HISTORY_MAX] = {0};
    if (!capture_history_animation(previous, opacity))
        return;
    /* Keep only the outgoing appearance. The actual history is deleted and
       persisted immediately, and hit testing uses only the remaining colors. */
    if (panel.history_removed_count == HISTORY_MAX) {
        memmove(panel.history_removed, panel.history_removed + 1, (HISTORY_MAX - 1) * sizeof(RemovedSwatch));
        panel.history_removed_count--;
    }
    cui_color color = from_pixel(app.history[index]);
    color.a = (uint8_t)(255.f * opacity[index]);
    panel.history_removed[panel.history_removed_count++] =
        (RemovedSwatch){previous[index], swatch_corners(index), color};
    for (int i = 0; i < app.count - 1; i++) {
        int source = i < index ? i : i + 1;
        panel.history_from[i] = previous[source];
        panel.history_alpha_from[i] = opacity[source];
    }
    panel.history_reorder = false;
    start_history_animation();
}
static RECT physical(cui_rect r) {
    return (RECT){px((int)r.x), px((int)r.y), px((int)(r.x + r.w)), px((int)(r.y + r.h))};
}
static bool visible_hit(int id) {
    if (id == HOME || id == ISSUES || id == STATUS)
        return app.settings && !app.update_view;
    if (id == NOTICE)
        return !app.settings && update_has_notice();
    if (id == LANGUAGE || id == THEME || id == CLOSE_TO_TRAY ||
        id == AUTO_UPDATE || id == SILENT_UPDATE || id == CHECK_UPDATE)
        return app.settings && !app.update_view;
    if (id == UPDATE_ACTION)
        return app.update_view;
    if (id == FORMAT)
        return !app.update_view;
    if (id == SHORTCUT)
        return app.settings && !app.update_view;
    if (id >= SWATCH)
        return !app.settings && !panel.menu_below;
    if (id == PICK)
        return !app.settings;
    return true;
}
static int hit_test(LPARAM l) {
    POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    for (int i = MENU; i < SWATCH + app.count; i++) {
        if (i == SILENT_UPDATE && !app.auto_update) continue;
        RECT r = physical(bounds(i));
        if (visible_hit(i) && PtInRect(&r, p))
            return i;
    }
    return NONE;
}
static void icon(cui_ctx *ui, int index, int hit, float size) {
    bool hover = panel.hover == hit;
    cui_color color = hover || hit == NOTICE ? accent() : ink();
    if (hover && hit == NOTICE) color = cui_mix(accent(), ink(), .45f);
    cui_rect box = bounds(hit);
    cui_rect r = {box.x + (box.w - size) / 2, box.y + (box.h - size) / 2, size, size};
    cui_draw_image(ui, panel.icons[index], r, (cui_rect){0, 0, 1, 1}, CUI_CORNERS(0), color);
}
static void image_at(cui_ctx *ui, int index, cui_rect r, cui_color color) {
    cui_draw_image(ui, panel.icons[index], r, (cui_rect){0, 0, 1, 1}, CUI_CORNERS(0), color);
}
static void button(cui_ctx *ui, int hit, bool primary) {
    cui_color fill = primary ? accent() : field();
    if (panel.hover == hit) {
        fill.r = (uint8_t)(fill.r * .92f);
        fill.g = (uint8_t)(fill.g * .92f);
        fill.b = (uint8_t)(fill.b * .92f);
    }
    cui_draw_rect(ui, bounds(hit), CUI_CORNERS(7), fill);
}
static void settings_card(cui_ctx *ui, float y, float height, float first_row) {
    cui_draw_rect_border(ui, (cui_rect){16, y, 340, height}, CUI_CORNERS(12), card(), edge(), 1);
    cui_draw_rect(ui, (cui_rect){28, y + first_row, 312, 1}, CUI_CORNERS(0), edge());
}
static void update_switch(cui_ctx *ui, int hit, bool on, bool enabled) {
    cui_rect row = bounds(hit);
    float x = row.x + row.w - 36, y = row.y + row.h * .5f;
    cui_color track = on ? accent() : edge();
    if (!enabled) track = cui_mix(track, card(), .45f);
    cui_draw_rect(ui, (cui_rect){x, y - 10, 36, 20}, CUI_CORNERS(10), track);
    cui_draw_circle(ui, (cui_vec2){x + (on ? 26 : 10), y}, 7, enabled ? CUI_RGB(0xffffff) : muted());
}
static void draw_canvas(cui_ctx *ui, cui_rect canvas, void *unused) {
    (void)unused;
    cui_draw_rect_border(ui, canvas, CUI_CORNERS(8), surface(), edge(), 1);
    /* A menu below the selector covers the second row. Keep the exposed
       edges free of swatches and disable them until dismissal. */
    if (!app.settings && !panel.menu_below) {
        for (int i = 0; i < panel.history_removed_count; i++) {
            RemovedSwatch swatch = removed_swatch(i);
            cui_draw_rect(ui, swatch.rect, swatch.corners, swatch.color);
        }
        for (int i = app.count - 1; i >= 0; i--) {
            cui_corners radius = swatch_corners(i);
            cui_rect r = bounds(SWATCH + i);
            if (panel.hover == SWATCH + i && panel.history_progress == 1.f)
                cui_draw_shadow(ui, r, radius, 4, 0, (cui_vec2){0, 0}, CUI_RGBA(0x33333399));
            cui_color color = from_pixel(app.history[i]);
            color.a = (uint8_t)(255.f * swatch_opacity(i));
            cui_draw_rect(ui, r, radius, color);
        }
    } else if (app.update_view) {
        cui_draw_rect_border(ui, (cui_rect){16, 132, 340, 244}, CUI_CORNERS(12), card(), edge(), 1);
        const UpdateInfo *u = update_info();
        button(ui, UPDATE_ACTION, u->phase != UPDATE_DOWNLOADING);
        image_at(ui, u->phase == UPDATE_READY ? ICON_CHECK : ICON_DOWNLOAD,
                 (cui_rect){20, 60, 26, 26}, accent());
    } else if (app.settings) {
        settings_card(ui, 58, 100, 50);
        settings_card(ui, 188, 144, 48);
        cui_draw_rect(ui, (cui_rect){28, 284, 312, 1}, CUI_CORNERS(0), edge());
        settings_card(ui, 362, 144, 56);
        cui_draw_rect(ui, (cui_rect){28, 462, 312, 1}, CUI_CORNERS(0), edge());
        settings_card(ui, 536, 84, 42);
        cui_draw_circle(ui, (cui_vec2){149, 83}, 3,
                        app.hotkey_id && !panel.shortcut_error ? CUI_RGB(0x17a05d) : CUI_RGB(0xdd4f43));
        button(ui, CHECK_UPDATE, true);
        update_switch(ui, CLOSE_TO_TRAY, app.close_to_tray, true);
        update_switch(ui, AUTO_UPDATE, app.auto_update, true);
        update_switch(ui, SILENT_UPDATE, silent_updates_enabled(), app.auto_update);
        image_at(ui, ICON_KEYBOARD, (cui_rect){28, 74, 18, 18}, muted());
        image_at(ui, ICON_PALETTE, (cui_rect){28, 124, 18, 18}, muted());
        image_at(ui, ICON_LANGUAGE, (cui_rect){28, 203, 18, 18}, muted());
        image_at(ui, ICON_THEME, (cui_rect){28, 251, 18, 18}, muted());
        if (panel.hover == HOME || panel.hover == ISSUES) {
            cui_corners corners = panel.hover == HOME ? (cui_corners){11, 11, 0, 0}
                                                      : (cui_corners){0, 0, 11, 11};
            cui_draw_rect(ui, bounds(panel.hover), corners, field());
        }
    }
    icon(ui, app.settings ? ICON_BACK : ICON_SETTINGS, MENU, 20);
    icon(ui, ICON_CLOSE, QUIT, 18);
    if (!app.settings) {
        image_at(ui, ICON_GRIP, (cui_rect){3, ROW_Y + 6, 18, 18}, muted());
        icon(ui, ICON_PICK, PICK, 20);
        if (update_has_notice()) {
            icon(ui, ICON_RESTART, NOTICE, 19);
            cui_draw_circle(ui, (cui_vec2){bounds(NOTICE).x + 24, ROW_Y + 5}, 3, CUI_RGB(0xf09a38));
        }
    }
    draw_labels(ui);
}
static void label(cui_ctx *ui, const wchar_t *s, cui_rect r, float size, cui_color color, UINT align) {
    char text[2048];
    if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, text, sizeof(text), NULL, NULL))
        return;
    cui_text_metrics m = cui_measure_text(ui, CUI_FONT_BODY, size, text, -1);
    float x = r.x;
    float width = m.width < r.w ? m.width : r.w;
    if (align == DT_CENTER) x += (r.w - width) * .5f;
    if (align == DT_RIGHT) x += r.w - width;
    cui_push_clip(ui, r);
    /* CUI draws from the font box top; measured height includes extra paragraph
       leading and would shift a single-line label above the control center. */
    float font_height = m.ascent - m.descent;
    int first_glyph = ui->dl.vtx_count;
    cui__draw_text_ellipsis(ui, CUI_FONT_BODY, size, x, r.y + (r.h - font_height) * .5f,
                            r.w, color, text, -1, false);
    if (align == DT_CENTER && ui->dl.vtx_count > first_glyph) {
        /* Center button captions by the glyphs CUI actually emitted, including
           fallback fonts. Snap to whole device pixels to keep the text crisp. */
        float top = ui->dl.vtx[first_glyph].y, bottom = top;
        for (int i = first_glyph; i < ui->dl.vtx_count; i++) {
            top = fminf(top, ui->dl.vtx[i].y); bottom = fmaxf(bottom, ui->dl.vtx[i].y);
        }
        float shift = roundf((r.y + r.h * .5f) * ui->scale - (top + bottom) * .5f);
        for (int i = first_glyph; i < ui->dl.vtx_count; i++) ui->dl.vtx[i].y += shift;
    }
    cui_pop_clip(ui);
}
static const wchar_t *action_label(void) {
    switch (update_info()->phase) {
    case UPDATE_CHECKING: return tr(L"正在检查…", L"Checking…");
    case UPDATE_DOWNLOADING: return tr(L"取消下载", L"Cancel download");
    case UPDATE_READY: return tr(L"重启安装", L"Restart and install");
    case UPDATE_FAILED: return tr(L"重试", L"Try again");
    case UPDATE_AVAILABLE:
    case UPDATE_CANCELED: return tr(L"下载更新", L"Download update");
    default: return tr(L"检查更新", L"Check for updates");
    }
}
static void draw_labels(cui_ctx *ui) {
    if (!app.settings) return;
    label(ui, app.update_view ? tr(L"软件更新", L"Software update") : tr(L"设置", L"Settings"),
          (cui_rect){42, 1, 220, 30}, 14, ink(), DT_LEFT);
    const UpdateInfo *u = update_info();
    wchar_t version[128];
    swprintf(version, ARRAYSIZE(version), tr(L"当前版本  %hs", L"Version  %hs"), APP_VERSION);
    if (app.update_view) {
        label(ui, u->version[0] ? u->version : tr(L"保持最新", L"Stay up to date"),
              (cui_rect){58, 56, 288, 32}, 22, ink(), DT_LEFT);
        label(ui, version, (cui_rect){58, 90, 288, 20}, 12, muted(), DT_LEFT);
        label(ui, tr(L"更新内容", L"Release notes"), (cui_rect){20, 110, 320, 22}, 12, muted(), DT_LEFT);
        label(ui, update_status(), (cui_rect){16, 384, 296, 32}, 12, muted(), DT_LEFT);
        if (u->phase == UPDATE_DOWNLOADING && u->percent >= 0) {
            wchar_t percent[16]; swprintf(percent, ARRAYSIZE(percent), L"%d%%", u->percent);
            label(ui, percent, (cui_rect){309, 383, 47, 23}, 12, muted(), DT_RIGHT);
        }
        label(ui, action_label(), bounds(UPDATE_ACTION), 14,
              u->phase == UPDATE_DOWNLOADING ? ink() : app.dark ? CUI_RGB(0x102c27) : CUI_RGB(0xffffff), DT_CENTER);
    } else {
        label(ui, tr(L"取色", L"COLOR PICKING"), (cui_rect){20, 32, 320, 26}, 12, muted(), DT_LEFT);
        label(ui, tr(L"常规", L"GENERAL"), (cui_rect){20, 162, 320, 26}, 12, muted(), DT_LEFT);
        label(ui, tr(L"软件更新", L"UPDATES"), (cui_rect){20, 336, 320, 26}, 12, muted(), DT_LEFT);
        label(ui, tr(L"关于", L"ABOUT"), (cui_rect){20, 510, 320, 26}, 12, muted(), DT_LEFT);
        label(ui, tr(L"快捷键", L"Shortcut"), (cui_rect){54, 68, 88, 30}, 14, ink(), DT_LEFT);
        label(ui, tr(L"默认格式", L"Format"), (cui_rect){54, 118, 132, 30}, 14, ink(), DT_LEFT);
        label(ui, tr(L"语言", L"Language"), (cui_rect){54, 197, 132, 30}, 14, ink(), DT_LEFT);
        label(ui, tr(L"主题", L"Theme"), (cui_rect){54, 245, 132, 30}, 14, ink(), DT_LEFT);
        label(ui, tr(L"关闭时最小化到托盘", L"Minimize to tray on close"), bounds(CLOSE_TO_TRAY), 14, ink(), DT_LEFT);
        label(ui, tr(L"自动检查更新", L"Check automatically"), bounds(AUTO_UPDATE), 14, ink(), DT_LEFT);
        label(ui, tr(L"静默更新", L"Silent updates"), bounds(SILENT_UPDATE), 14, app.auto_update ? ink() : muted(), DT_LEFT);
        label(ui, version, (cui_rect){28, 372, 176, 22}, 12, ink(), DT_LEFT);
        label(ui, update_status(), (cui_rect){28, 395, 176, 21}, 12, muted(), DT_LEFT);
        label(ui, update_can_view() ? tr(L"查看更新", L"View update") : tr(L"检查更新", L"Check updates"),
              bounds(CHECK_UPDATE), 12, app.dark ? CUI_RGB(0x102c27) : CUI_RGB(0xffffff), DT_CENTER);
        cui_rect website = bounds(HOME), feedback = bounds(ISSUES);
        label(ui, tr(L"官网", L"Website"), (cui_rect){28, website.y, 130, website.h}, 14, ink(), DT_LEFT);
        label(ui, L"GitHub", (cui_rect){164, website.y, 176, website.h}, 14, accent(), DT_RIGHT);
        label(ui, tr(L"反馈", L"Feedback"), (cui_rect){28, feedback.y, 130, feedback.h}, 14, ink(), DT_LEFT);
        label(ui, tr(L"提交问题", L"Report an issue"), (cui_rect){164, feedback.y, 176, feedback.h}, 14, accent(), DT_RIGHT);
    }
}
static void slot(cui_ctx *ui, cui_rect rect) {
    int node = cui__absolute(ui, 0, rect.x, rect.y, rect.w, rect.h);
    cui__open(ui, node);
}
static void svg_glyph(cui_ctx *ui, cui_node *node, void *data) {
    int index = (int)(uintptr_t)data - 1;
    cui_rect r = node->rect;
    r.x += (r.w - 16) * .5f; r.y += (r.h - 16) * .5f; r.w = r.h = 16;
    image_at(ui, index, r, node->text_color);
}
static void focus_outline(cui_ctx *ui, cui_rect r, void *data) {
    if (!cui_focus_visible(ui, *(const cui_id *)data)) return;
    r.x += 2; r.y += 2; r.w -= 4; r.h -= 4;
    cui_draw_rect_border(ui, r, CUI_CORNERS(5), CUI_TRANSPARENT, accent(), 1);
}
static void custom_control(cui_ctx *ui, int hit) {
    if (!visible_hit(hit)) return;
    cui_rect r = bounds(hit);
    char name[32]; control_name(hit, name);
    slot(ui, r);
    cui_id id = cui_make_id(ui, name);
    cui_canvas_result input = cui_canvas_ex(ui, name, CUI_PX(r.w), CUI_PX(r.h),
        focus_outline, &id, sizeof(id), &(cui_canvas_opts){.focusable = true});
    cui__close(ui);
    if (input.clicked) PostMessageW(app.window, MSG_PANEL_ACTION, hit, 0);
}
static void update_progress_bar(cui_ctx *ui, const UpdateInfo *u) {
    if (u->phase != UPDATE_DOWNLOADING && u->phase != UPDATE_CHECKING && u->phase != UPDATE_READY)
        return;
    cui_theme *theme = cui_theme_get(ui);
    cui_theme saved = *theme;
    theme->colors[CUI_TOKEN_CONTROL_TRACK] = edge();
    theme->colors[CUI_TOKEN_CONTROL_ON] = accent();
    /* Match the reported percentage immediately, even on retry. The
       indeterminate indicator uses CUI's frame clock independently. */
    theme->motion = 0;
    slot(ui, (cui_rect){16, 424, 340, 4});
    cui_progress_ex(ui, max(0, u->percent) / 100.f, &(cui_progress_opts){
        .width = CUI_PX(340), .height = 4,
        .indeterminate = u->phase == UPDATE_CHECKING || u->percent < 0});
    cui__close(ui);
    *theme = saved;
}
static void format_preview(cui_ctx *ui, cui_node *node, void *data) {
    wchar_t text[96];
    color_text(app.color, (int)(intptr_t)data, text);
    /* The format name already appears at the start of the menu row. */
    wchar_t *value = wcschr(text, L'(');
    if (value) {
        value++;
        wchar_t *end = wcschr(value, L')');
        if (end) *end = 0;
    } else value = text;
    cui_rect r = node->rect;
    r.x += 46; r.w -= 46;
    label(ui, value, r, 12, muted(), DT_LEFT);
}
/* Keep CUI's selection, check mark and keyboard navigation. Only the
   closed caption is the copyable value, with previews beside the menu names. */
static void style_value_select(cui_ctx *ui, int first) {
    cui_id id = cui_make_id(ui, "format");
    ULONGLONG now = GetTickCount64();
    if (panel.copied_until <= now) panel.copied_until = 0;
    else cui_request_wakeup(ui, (float)(panel.copied_until - now) / 1000.f);
    for (int i = first; i < ui->node_count; i++) {
        cui_node *n = &ui->nodes[i];
        if (n->id == id && n->first >= 0) {
            n->pad[3] = 11; n->pad[1] = 8; n->gap = 6;
            cui_node *caption = &ui->nodes[n->first];
            caption->move_y += panel.main_text_shift_em * caption->font_size;
            if (panel.value[0]) {
                caption->text = panel.value;
                caption->text_len = (int)strlen(panel.value);
            }
            /* A successful write briefly replaces the chevron. The entire
               field remains a format selector during the feedback. */
            if (panel.copied_until && !popup_active() && caption->next >= 0) {
                cui_node *chevron = &ui->nodes[caption->next];
                chevron->text = CUI_ICON_CHECK;
                chevron->text_color = accent();
            }
        } else if ((n->flags & CUI_NF_FLOATING) && n->anchor == id) {
            /* Lay the menu out off the bottom of the panel. Its owned
               window can present that part of the same CUI frame on either side. */
            panel.menu_id = n->id;
            cui_rect field = bounds(FORMAT);
            n->placement = CUI_PLACE_BOTTOM;
            n->offset = PANEL_HEIGHT + 16 - (field.y + field.h);
            n->min_w = max(n->min_w, min(224.f, (float)panel_width() - 16));
        } else if ((n->flags & CUI_NF_INTERACTIVE) && n->first >= 0) {
            cui_node *item = &ui->nodes[n->first];
            if (!item->text) continue;
            for (int f = 0; f < FORMAT_COUNT; f++) {
                if (strcmp(item->text, format_names[f])) continue;
                n->pad[1] = n->pad[3] = 7; n->gap = 5;
                item->font_size = 13;
                if (app.has_color) {
                    item->paint = format_preview;
                    item->paint_data = (void *)(intptr_t)f;
                }
                break;
            }
        }
    }
}
static void draw_controls(cui_ctx *ui) {
    cui_theme *theme = cui_theme_get(ui);
    theme->control_md = app.settings ? 32.f : 30.f;
    theme->text_body = app.settings ? 14.f : 16.f;
    theme->text_sm = 14;
    theme->radius_control = 7;
    theme->radius_panel = 10;
    theme->colors[CUI_TOKEN_SURFACE] = field();
    theme->colors[CUI_TOKEN_SURFACE_RAISED] = card();
    theme->colors[CUI_TOKEN_FOREGROUND] = ink();
    theme->colors[CUI_TOKEN_TEXT_MUTED] = muted();
    theme->colors[CUI_TOKEN_TEXT_SECONDARY] = muted();
    theme->colors[CUI_TOKEN_BORDER] = edge();
    theme->colors[CUI_TOKEN_BORDER_STRONG] = edge();
    theme->colors[CUI_TOKEN_ACCENT] = accent();
    theme->colors[CUI_TOKEN_ACCENT_STRONG] = accent();
    theme->colors[CUI_TOKEN_FOCUS_RING] = accent();
    custom_control(ui, MENU); custom_control(ui, NOTICE);
    if (app.settings) custom_control(ui, QUIT);
    else custom_control(ui, PICK);
    if (!app.update_view) {
        cui_rect r;
        if (app.settings) {
            r = bounds(SHORTCUT); slot(ui, r);
            char field_id[32]; control_name(SHORTCUT, field_id);
            int flags = cui_input_ex(ui, field_id, panel.shortcut, 64, &(cui_input_opts){.width = CUI_PX(r.w)});
            cui__close(ui);
            /* Enter also retries an unchanged binding after a conflict clears. */
            if (flags & (CUI_CHANGED | CUI_SUBMITTED)) panel.shortcut_dirty = true;
            if (flags & (CUI_SUBMITTED | CUI_BLURRED)) commit_shortcut();
        }
        int selected = app.settings ? app.default_format : app.format;
        r = bounds(FORMAT); slot(ui, r);
        int first = ui->node_count;
        if (cui_select_ex(ui, "format", format_names, FORMAT_COUNT, &selected, &(cui_select_opts){.width = CUI_PX(r.w)})) {
            finish_history_animation();
            app.format = selected;
            fit_history(true);
            if (app.settings) { app.default_format = selected; save_option(L"format", formats[selected]); }
            refresh_value(); cui_request_redraw(ui);
        }
        if (!app.settings) style_value_select(ui, first);
        cui__close(ui);
        if (app.settings) {
            const char *languages[] = {app.english ? "System default" : "系统默认", "简体中文", "English"};
            const char *themes[] = {app.english ? "System default" : "系统默认",
                                    app.english ? "Light" : "浅色", app.english ? "Dark" : "深色"};
            int language = app.language, selected_theme = app.theme;
            r = bounds(LANGUAGE); slot(ui, r);
            if (cui_select_ex(ui, "language", languages, 3, &language, &(cui_select_opts){.width = CUI_PX(r.w)})) {
                set_language(language);
                PostMessageW(app.window, MSG_PANEL_REFRESH, 0, 0);
            }
            cui__close(ui);
            r = bounds(THEME); slot(ui, r);
            if (cui_select_ex(ui, "theme", themes, 3, &selected_theme, &(cui_select_opts){.width = CUI_PX(r.w)})) {
                set_theme(selected_theme);
                PostMessageW(app.window, MSG_PANEL_REFRESH, 0, 0);
            }
            cui__close(ui);
            custom_control(ui, CLOSE_TO_TRAY);
            custom_control(ui, CHECK_UPDATE); custom_control(ui, AUTO_UPDATE);
            if (app.auto_update) custom_control(ui, SILENT_UPDATE);
            custom_control(ui, HOME); custom_control(ui, ISSUES);
        } else {
            for (int i = 0; i < app.count; i++) custom_control(ui, SWATCH + i);
            custom_control(ui, QUIT);
        }
    } else {
        const UpdateInfo *u = update_info();
        char *notes = u->notes;
        if (!notes || !*notes) {
            if (u->version[0])
                notes = app.english ? "No release notes were provided for this version." : "此版本未提供更新说明。";
            else
                notes = app.english ? "Release notes will appear here when an update is available." : "检查到新版本后，可在这里查看更新内容。";
        }
        slot(ui, (cui_rect){24, 140, 324, 228});
        cui_textarea_ex(ui, "release-notes", notes, strlen(notes) + 1,
                       &(cui_input_opts){.read_only = true, .height = 228, .width = CUI_PX(324)});
        cui__close(ui);
        update_progress_bar(ui, u);
        custom_control(ui, UPDATE_ACTION);
    }
    for (int i = 0; i < ui->node_count; i++) {
        cui_node *n = &ui->nodes[i];
        /* Use Lucide SVG masks in the real CUI controls instead of an icon font. */
        if (n->font != CUI_FONT_ICONS || !n->text) continue;
        int index = !strcmp(n->text, CUI_ICON_CHECK) ? ICON_CHECK : ICON_CHEVRON;
        n->text = NULL; n->text_len = 0; n->flags &= ~CUI_NF_TEXT;
        n->w = CUI_PX(16); n->h = CUI_PX(16);
        n->paint = svg_glyph; n->paint_data = (void *)(uintptr_t)(index + 1);
    }
}
static void blit_frame(HDC dc, RECT src) {
    int w = panel.bitmap_width, h = src.bottom - src.top;
    if (IsRectEmpty(&src) || src.top < 0 || src.bottom > panel.bitmap_height || src.right > w) return;
    BITMAPINFO bi = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = w,
                                   .biHeight = -h, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    SetDIBitsToDevice(dc, -src.left, 0, w, h, 0, 0, 0, h,
                      panel.pixels + 4 * w * src.top, &bi, DIB_RGB_COLORS);
}
static LRESULT CALLBACK menu_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        blit_frame(BeginPaint(hwnd, &ps), panel.menu_source);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        blit_frame((HDC)w, panel.menu_source);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
        /* CUI hit tests in the shared frame, including during mouse capture. */
        l = MAKELPARAM(GET_X_LPARAM(l) + panel.menu_source.left, GET_Y_LPARAM(l) + panel.menu_source.top);
        /* fall through */
    case WM_MOUSELEAVE:
    case WM_MOUSEWHEEL:
    case WM_CAPTURECHANGED: {
        LRESULT result;
        if (panel_message(hwnd, msg, w, l, &result)) return result;
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
static void sync_menu(void) {
    RECT src = panel.menu_id ? physical(cui_get_rect(panel.ui, panel.menu_id)) : (RECT){0};
    if (IsRectEmpty(&src) || !IsWindowVisible(app.window)) {
        if (IsWindowVisible(panel.menu)) ShowWindow(panel.menu, SW_HIDE);
        if (panel.menu_below) InvalidateRect(app.window, NULL, FALSE);
        panel.menu_below = false;
        return;
    }
    int width = src.right - src.left, height = src.bottom - src.top;
    RECT owner, previous;
    GetWindowRect(app.window, &owner);
    GetWindowRect(panel.menu, &previous);
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(app.window, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT work = monitor.rcWork, field = physical(bounds(FORMAT));
    int below = owner.top + field.bottom + px(MENU_GAP);
    int above = owner.top + field.top - px(MENU_GAP);
    int room_below = work.bottom - below, room_above = above - work.top;
    bool down = room_below >= height || room_below >= room_above;
    int x = max(work.left, min(owner.left + src.left, work.right - width));
    int y = max(work.top, min(down ? below : above - height, work.bottom - height));
    if (panel.menu_below != down) InvalidateRect(app.window, NULL, FALSE);
    panel.menu_below = down;
    panel.menu_source = src;
    bool resize = previous.right - previous.left != width || previous.bottom - previous.top != height;
    if (resize) {
        HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, px(20), px(20));
        if (!SetWindowRgn(panel.menu, region, FALSE)) DeleteObject(region);
    }
    if (resize || previous.left != x || previous.top != y || !IsWindowVisible(panel.menu))
        SetWindowPos(panel.menu, NULL, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    RedrawWindow(panel.menu, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
}
static void paint(HDC target) {
    if (panel.history_progress < 1.f) {
        ULONGLONG elapsed = GetTickCount64() - panel.history_started;
        if (elapsed >= HISTORY_DURATION_MS)
            finish_history_animation();
        else
            panel.history_progress = (float)elapsed / HISTORY_DURATION_MS;
    }
    RECT rc = sync_geometry(false);
    PAINTSTRUCT ps;
    HDC dc = target ? target : BeginPaint(app.window, &ps);
    int w = rc.right, h = app.settings ? rc.bottom : px(PANEL_HEIGHT + MENU_SPACE);
    size_t size = (size_t)w * h * 4;
    if (size > panel.capacity) {
        void *p = realloc(panel.pixels, size);
        if (!p) {
            if (!target)
                EndPaint(app.window, &ps);
            return;
        }
        panel.pixels = p;
        panel.capacity = size;
    }
    if (panel.ui && w && h) {
        cui_set_viewport(panel.ui, (float)panel_width(), (float)h * 96.f / app.dpi, (float)app.dpi / 96);
        ULONGLONG now = GetTickCount64();
        float dt = panel.last_frame ? (float)(now - panel.last_frame) / 1000.f : 1.f / 60;
        panel.last_frame = now;
        cui_begin_frame(panel.ui, dt);
        slot(panel.ui, (cui_rect){0, 0, (float)panel_width(), (float)panel_height()});
        cui_canvas(panel.ui, "panel", CUI_PX(panel_width()), CUI_PX(panel_height()), draw_canvas, NULL, 0);
        panel.ui->nodes[panel.ui->last_node].flags &= ~CUI_NF_INTERACTIVE;
        cui__close(panel.ui);
        panel.menu_id = 0;
        draw_controls(panel.ui);
        cui_end_frame(panel.ui);
        if (!panel.menu_id) h = rc.bottom;
        panel.bitmap_width = w;
        panel.bitmap_height = h;
        cui_sw_render(panel.renderer, cui_get_draw_data(panel.ui), panel.pixels, w, h, w * 4, CUI_SW_BGRA);
        blit_frame(dc, rc);
        /* A format selection can resize the panel within this frame. */
        if (rc.right != px(panel_width()) || rc.bottom != px(panel_height()))
            sync_geometry(false);
        sync_menu();
        float wakeup = cui_next_wakeup(panel.ui);
        if (IsWindowVisible(app.window) && (cui_needs_redraw(panel.ui) || wakeup >= 0))
            SetTimer(app.window, TIMER_CUI, cui_needs_redraw(panel.ui) ? 16 : max(16, (UINT)(wakeup * 1000)), NULL);
        else KillTimer(app.window, TIMER_CUI);
    }
    if (!target)
        EndPaint(app.window, &ps);
}
static const wchar_t *tooltip(int hit) {
    switch (hit) {
    case MENU:
        return app.settings ? tr(L"返回", L"Back") : tr(L"设置", L"Settings");
    case HOME:
        return tr(L"官网", L"Project website");
    case ISSUES:
        return tr(L"反馈", L"Report an issue");
    case QUIT:
        if (app.settings) return tr(L"返回主界面", L"Back to main panel");
        return app.close_to_tray ? tr(L"最小化到托盘", L"Minimize to tray") : tr(L"退出软件", L"Quit");
    case PICK:
        return tr(L"取色（C 切换格式，Esc 取消）", L"Pick a color (C changes format, Esc cancels)");
    case FORMAT:
        return app.settings ? tr(L"默认颜色格式", L"Default color format")
                            : tr(L"点击切换颜色格式，Ctrl+C 复制色值", L"Select a color format. Ctrl+C copies the value.");
    case STATUS:
        if (panel.shortcut_error && app.hotkey_id)
            return tr(L"快捷键无效或已被占用，原快捷键仍可用。按回车重试。",
                      L"Invalid or busy shortcut. The previous one still works. Press Enter to retry.");
        return app.hotkey_id ? tr(L"快捷键正常", L"Shortcut registered")
                             : tr(L"快捷键无效或已被占用", L"Shortcut invalid or already in use");
    case NOTICE: return tr(L"更新已就绪，点击查看更新内容和重启选项", L"Update ready. Click for release notes and restart options.");
    case LANGUAGE: return tr(L"界面语言", L"Interface language");
    case THEME: return tr(L"界面主题", L"Interface theme");
    case CLOSE_TO_TRAY:
        return tr(L"关闭主界面后继续在托盘运行，使用托盘菜单可退出软件。",
                  L"Keep running in the tray when the main panel closes. Use Quit in the tray menu to exit.");
    case AUTO_UPDATE: return tr(L"每 24 小时自动检查一次更新", L"Check for updates automatically every 24 hours.");
    case SILENT_UPDATE:
        if (!app.auto_update) return tr(L"开启自动检查更新后可用", L"Enable automatic checks to use silent updates.");
        return tr(L"后台下载并校验新版，正常退出时安装，不自动重启。",
                  L"Download and verify in the background. Install on quit without restarting.");
    case CHECK_UPDATE: return update_status();
    case UPDATE_ACTION: return action_label();
    case SHORTCUT: return tr(L"输入快捷键，按回车保存", L"Type a shortcut and press Enter to save");
    default:
        return tr(L"单击复制，右键删除", L"Click to copy, right-click to delete");
    }
}
static void update_tips(void) {
    for (int id = MENU; id < SWATCH + HISTORY_MAX; id++) {
        TOOLINFOW t = {.cbSize = sizeof(t), .hwnd = app.window, .uId = (UINT_PTR)id, .uFlags = TTF_SUBCLASS};
        SendMessageW(panel.tips, TTM_DELTOOLW, 0, (LPARAM)&t);
        if (!visible_hit(id) || id >= SWATCH + app.count)
            continue;
        t.rect = physical(bounds(id));
        t.lpszText = (wchar_t *)tooltip(id);
        SendMessageW(panel.tips, TTM_ADDTOOLW, 0, (LPARAM)&t);
    }
}
void panel_refresh(void) {
    if (app.settings || !IsWindowVisible(app.window)) {
        panel.copied_until = 0;
        finish_history_animation();
    }
    panel.hover = NONE;
    cui_set_theme(panel.ui, app.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
    panel_refresh_controls();
}
void panel_refresh_controls(void) {
    update_tips();
    InvalidateRect(app.window, NULL, FALSE);
}
static void restore_shortcut(void) {
    WideCharToMultiByte(CP_UTF8, 0, app.hotkey, -1, panel.shortcut, sizeof(panel.shortcut), NULL, NULL);
    panel.shortcut_dirty = panel.shortcut_error = false;
}
void panel_set_settings(bool open) {
    commit_shortcut();
    close_popups();
    app.update_view = false;
    app.settings = open;
    if (open) {
        restore_shortcut();
        if (!app.hotkey_id && set_hotkey(app.hotkey, false)) tray_update_changed();
    }
    panel_layout();
}
void panel_open_updates(void) {
    commit_shortcut();
    close_popups();
    app.settings = true; app.update_view = true;
    panel_layout(); show_panel(); SetFocus(app.window);
}
static void destroy_icons(cui_texture icons[ICON_COUNT]) {
    for (int i = 0; i < ICON_COUNT; i++)
        if (icons[i]) cui_image_destroy(panel.ui, icons[i]);
}
static bool load_icons(void) {
    int size = px(48);
    if (size == panel.icon_size)
        return true;
    unsigned char *rgba = malloc((size_t)size * size * 4);
    if (!rgba)
        return false;
    /* Keep the previous DPI's complete set until every new image is ready. */
    cui_texture next[ICON_COUNT] = {0};
    for (int i = 0; i < ICON_COUNT; i++) {
        if (icon_pixels(i, size, rgba))
            next[i] = cui_image_create(panel.ui, size, size, rgba);
        if (!next[i]) {
            destroy_icons(next);
            free(rgba);
            return false;
        }
    }
    free(rgba);
    destroy_icons(panel.icons);
    memcpy(panel.icons, next, sizeof(next));
    panel.icon_size = size;
    return true;
}
static RECT sync_geometry(bool layout) {
    int width = px(panel_width()), height = px(panel_height());
    RECT client = {0};
    GetClientRect(app.window, &client);
    if (layout || client.bottom != height || client.right != width) {
        RECT rect; GetWindowRect(app.window, &rect);
        MONITORINFO monitor = {.cbSize = sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(app.window, MONITOR_DEFAULTTONEAREST), &monitor);
        int x = max(monitor.rcWork.left, min(rect.left, monitor.rcWork.right - width));
        int y = max(monitor.rcWork.top, min(rect.top, monitor.rcWork.bottom - height));
        SetWindowPos(app.window, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        GetClientRect(app.window, &client);
        if (!layout) update_tips(); /* Full layouts refresh the tips in panel_refresh. */
    }
    if (client.right != panel.region_width || client.bottom != panel.region_height || app.dpi != panel.region_dpi) {
        HRGN region = CreateRoundRectRgn(0, 0, client.right + 1, client.bottom + 1, px(16), px(16));
        if (region && SetWindowRgn(app.window, region, FALSE)) {
            panel.region_width = client.right;
            panel.region_height = client.bottom;
            panel.region_dpi = app.dpi;
        } else if (region) {
            DeleteObject(region);
        }
    }
    return client;
}
void panel_layout(void) {
    load_icons();
    sync_geometry(true);
    panel_refresh();
}
static void commit_shortcut(void) {
    if (!panel.shortcut_dirty) return;
    wchar_t input[64] = L"";
    MultiByteToWideChar(CP_UTF8, 0, panel.shortcut, -1, input, ARRAYSIZE(input));
    panel.shortcut_error = !set_hotkey(input, true);
    tray_update_changed();
    panel.shortcut_dirty = false;
    panel_refresh_controls();
}
bool panel_init(void) {
    panel.renderer = cui_sw_create();
    if (!panel.renderer) return false;
    cui_sw_set_threads(panel.renderer, 1);
    panel.ui = cui_create(&(cui_ctx_desc){.renderer = cui_sw_iface(panel.renderer), .no_default_fonts = true});
    if (!panel.ui || !load_icons() || !load_font()) return false;
    measure_format_widths();
    cui_platform_iface platform = {.set_clipboard = set_clipboard, .get_clipboard = get_clipboard, .set_text_input_rect = ime_caret};
    cui_set_platform(panel.ui, &platform);
    WNDCLASSW cls = {.hInstance = app.instance, .lpfnWndProc = menu_proc,
                     .lpszClassName = L"ColorPickerFormatMenu", .hCursor = LoadCursorW(NULL, IDC_HAND)};
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    panel.menu = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"", WS_POPUP,
                                 0, 0, 0, 0, app.window, NULL, app.instance, NULL);
    if (!panel.menu) return false;
    panel.tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                app.window, NULL, app.instance, NULL);
    SendMessageW(panel.tips, TTM_SETMAXTIPWIDTH, 0, px(320));
    fit_history(false);
    refresh_value(); panel_layout();
    return true;
}
void panel_destroy(void) {
    finish_history_animation();
    KillTimer(app.window, TIMER_CUI);
    if (panel.ui) {
        destroy_icons(panel.icons);
        cui_destroy(panel.ui);
    }
    if (panel.renderer) cui_sw_destroy(panel.renderer);
    free(panel.pixels); free(panel.clipboard);
}
static void activate(int hit) {
    switch (hit) {
    case MENU:
        panel_set_settings(!app.settings || app.update_view);
        break;
    case HOME:
    case ISSUES:
        ShellExecuteW(app.window, L"open",
                      hit == HOME ? L"https://github.com/Hunlongyu/color-picker"
                                  : L"https://github.com/Hunlongyu/color-picker/issues",
                      NULL, NULL, SW_SHOWNORMAL);
        break;
    case QUIT:
        PostMessageW(app.window, WM_CLOSE, 0, 0);
        break;
    case PICK:
        start_picker();
        break;
    case NOTICE:
        if (update_has_notice()) panel_open_updates();
        break;
    case CHECK_UPDATE:
        if (update_can_view()) panel_open_updates();
        else start_update(true);
        break;
    case UPDATE_ACTION:
        update_action();
        break;
    case CLOSE_TO_TRAY:
        app.close_to_tray = !app.close_to_tray;
        save_option(L"closeToTray", app.close_to_tray ? L"1" : L"0");
        panel_refresh_controls();
        break;
    case AUTO_UPDATE:
        set_auto_update(!app.auto_update);
        break;
    case SILENT_UPDATE:
        if (app.auto_update) set_silent_update(!app.silent_update);
        break;
    default:
        if (hit >= SWATCH && hit < SWATCH + app.count) {
            app.color = app.history[hit - SWATCH];
            app.has_color = true;
            refresh_value();
            copy_value();
        }
    }
}
static cui_key input_key(WPARAM key) {
    if (key >= 'A' && key <= 'Z') return (cui_key)(CUI_KEY_A + key - 'A');
    if (key >= '0' && key <= '9') return (cui_key)(CUI_KEY_0 + key - '0');
    if (key >= VK_F1 && key <= VK_F12) return (cui_key)(CUI_KEY_F1 + key - VK_F1);
    switch (key) {
    case VK_TAB: return CUI_KEY_TAB; case VK_RETURN: return CUI_KEY_ENTER;
    case VK_ESCAPE: return CUI_KEY_ESCAPE; case VK_BACK: return CUI_KEY_BACKSPACE;
    case VK_DELETE: return CUI_KEY_DELETE; case VK_SPACE: return CUI_KEY_SPACE;
    case VK_LEFT: return CUI_KEY_LEFT; case VK_RIGHT: return CUI_KEY_RIGHT;
    case VK_UP: return CUI_KEY_UP; case VK_DOWN: return CUI_KEY_DOWN;
    case VK_HOME: return CUI_KEY_HOME; case VK_END: return CUI_KEY_END;
    case VK_PRIOR: return CUI_KEY_PAGE_UP; case VK_NEXT: return CUI_KEY_PAGE_DOWN;
    default: return CUI_KEY_NONE;
    }
}
static int input_mods(void) {
    return (GetKeyState(VK_SHIFT) < 0 ? CUI_MOD_SHIFT : 0) |
           (GetKeyState(VK_CONTROL) < 0 ? CUI_MOD_CTRL : 0) |
           (GetKeyState(VK_MENU) < 0 ? CUI_MOD_ALT : 0) |
           (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0 ? CUI_MOD_SUPER : 0);
}
static void input_frame(void) {
    RedrawWindow(app.window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
}
bool panel_message(HWND source, UINT msg, WPARAM w, LPARAM l, LRESULT *result) {
    *result = 0;
    switch (msg) {
    case MSG_PANEL_ACTION:
        activate((int)w);
        break;
    case MSG_PANEL_REFRESH:
        tray_update_changed(); panel_refresh();
        break;
    case WM_TIMER:
        if (w == TIMER_CUI) {
            KillTimer(app.window, TIMER_CUI);
            InvalidateRect(app.window, NULL, FALSE);
        } else if (w == TIMER_HISTORY) {
            if (app.settings || !IsWindowVisible(app.window)) finish_history_animation();
            InvalidateRect(app.window, NULL, FALSE);
        } else return false;
        break;
    case WM_MOVE:
        if (IsWindowVisible(panel.menu)) InvalidateRect(app.window, NULL, FALSE);
        return false;
    case WM_SHOWWINDOW:
        if (!w) {
            panel.copied_until = 0;
            finish_history_animation(); commit_shortcut(); close_popups();
            cui_input_focus(panel.ui, false);
            KillTimer(app.window, TIMER_CUI);
            sync_geometry(false);
        } else {
            InvalidateRect(app.window, NULL, FALSE);
        }
        return false;
    case WM_PAINT: paint(NULL); break;
    case WM_PRINTCLIENT: paint((HDC)w); break;
    case WM_ERASEBKGND: *result = 1; break;
    case WM_SETFOCUS:
        cui_input_focus(panel.ui, true); InvalidateRect(app.window, NULL, FALSE); break;
    case WM_KILLFOCUS:
        commit_shortcut(); close_popups(); cui_input_focus(panel.ui, false);
        sync_geometry(false); InvalidateRect(app.window, NULL, FALSE); break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP: {
        bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        if (w == VK_F4 && (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP)) return false;
        if (!app.settings && msg == WM_KEYDOWN && w == 'C' && input_mods() == CUI_MOD_CTRL) {
            if (panel.value[0]) copy_value();
            break;
        }
        if (down && w == VK_ESCAPE && !popup_active()) {
            if (cui_focused_id(panel.ui) == control_id(SHORTCUT)) {
                restore_shortcut();
                update_tips(); cui_focus_id(panel.ui, 0); input_frame(); break;
            }
            if (!cui_wants_keyboard(panel.ui)) {
                if (app.settings) activate(MENU); else ShowWindow(app.window, SW_HIDE);
                break;
            }
        }
        cui_input_key(panel.ui, input_key(w), down, input_mods());
        input_frame();
        break;
    }
    case WM_CHAR: {
        wchar_t chars[3] = {0}; wchar_t c = (wchar_t)w;
        if (c >= 0xd800 && c <= 0xdbff) { panel.surrogate = c; break; }
        if (c < 32 || c == 127) break;
        if (c >= 0xdc00 && c <= 0xdfff) {
            if (!panel.surrogate) break;
            chars[0] = panel.surrogate; chars[1] = c;
        } else chars[0] = c;
        panel.surrogate = 0;
        char text[12];
        if (WideCharToMultiByte(CP_UTF8, 0, chars, -1, text, sizeof(text), NULL, NULL))
            cui_input_text(panel.ui, text);
        input_frame(); break;
    }
    case WM_IME_COMPOSITION:
        if (l & GCS_RESULTSTR) {
            HIMC imc = ImmGetContext(app.window);
            LONG bytes = imc ? ImmGetCompositionStringW(imc, GCS_RESULTSTR, NULL, 0) : 0;
            wchar_t *text = bytes > 0 ? calloc((size_t)bytes + sizeof(wchar_t), 1) : NULL;
            if (text) {
                ImmGetCompositionStringW(imc, GCS_RESULTSTR, text, (DWORD)bytes);
                char *input = utf8(text); if (input) { cui_input_text(panel.ui, input); free(input); }
                free(text);
            }
            if (imc) ImmReleaseContext(app.window, imc);
            input_frame(); break;
        }
        return false;
    case WM_MOUSEWHEEL:
        cui_input_scroll(panel.ui, 0, (float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA);
        input_frame(); break;
    case WM_MOUSEMOVE: {
        cui_input_mouse_move(panel.ui, (float)GET_X_LPARAM(l) * 96 / app.dpi, (float)GET_Y_LPARAM(l) * 96 / app.dpi);
        panel.hover = popup_active() ? NONE : hit_test(l);
        InvalidateRect(app.window, NULL, FALSE);
        SetCursor(LoadCursorW(NULL, source == panel.menu ? IDC_HAND :
                              !app.settings && !panel.hover && !popup_active() ? IDC_SIZEALL :
                              panel.hover == SHORTCUT ? IDC_IBEAM :
                              panel.hover && panel.hover != STATUS ? IDC_HAND : IDC_ARROW));
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, source, 0}; TrackMouseEvent(&track);
        break;
    }
    case WM_MOUSELEAVE:
        panel.hover = NONE; cui_input_mouse_leave(panel.ui); InvalidateRect(app.window, NULL, FALSE); break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        SetFocus(app.window);
        int hit = hit_test(l);
        if (source == app.window && !hit && (!app.settings || GET_Y_LPARAM(l) < px(31)) && !popup_active()) {
            POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ClientToScreen(app.window, &at);
            commit_shortcut();
            SendMessageW(app.window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(at.x, at.y));
            break;
        }
        cui_input_mouse_move(panel.ui, (float)GET_X_LPARAM(l) * 96 / app.dpi, (float)GET_Y_LPARAM(l) * 96 / app.dpi);
        cui_input_mouse_button(panel.ui, CUI_MOUSE_LEFT, true);
        SetCapture(source); input_frame();
        break;
    }
    case WM_LBUTTONUP:
        cui_input_mouse_move(panel.ui, (float)GET_X_LPARAM(l) * 96 / app.dpi, (float)GET_Y_LPARAM(l) * 96 / app.dpi);
        cui_input_mouse_button(panel.ui, CUI_MOUSE_LEFT, false);
        input_frame();
        panel.ui->active = 0;
        if (GetCapture() == source) ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        cui_input_mouse_button(panel.ui, CUI_MOUSE_LEFT, false);
        panel.ui->active = 0;
        break;
    case WM_RBUTTONDOWN:
        panel.suppress_history = source == panel.menu || popup_active();
        cui_input_mouse_move(panel.ui, (float)GET_X_LPARAM(l) * 96 / app.dpi, (float)GET_Y_LPARAM(l) * 96 / app.dpi);
        cui_input_mouse_button(panel.ui, CUI_MOUSE_RIGHT, true); input_frame(); break;
    case WM_RBUTTONUP: {
        cui_input_mouse_button(panel.ui, CUI_MOUSE_RIGHT, false);
        int index = hit_test(l) - SWATCH;
        if (!panel.suppress_history && index >= 0 && index < app.count) {
            animate_history_removal(index); app.count--;
            memmove(app.history + index, app.history + index + 1, (size_t)(app.count - index) * sizeof(COLORREF));
            save_history(true); panel_refresh();
        }
        panel.suppress_history = false; input_frame(); break;
    }
    default: return false;
    }
    return true;
}
