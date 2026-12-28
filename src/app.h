#ifndef COLOR_PICKER_APP_H
#define COLOR_PICKER_APP_H
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#if defined(_M_ARM64EC) || defined(__arm64ec__)
#error ARM64EC is not a native ARM64 release target.
#elif defined(_M_ARM64) || defined(__aarch64__)
#define PICKER_PE_MACHINE IMAGE_FILE_MACHINE_ARM64
#elif defined(_M_X64) || defined(__x86_64__)
#define PICKER_PE_MACHINE IMAGE_FILE_MACHINE_AMD64
#else
#error Build Color Picker for Windows x64 or ARM64.
#endif

enum { PANEL_WIDTH = 372, PANEL_COMPACT_HEIGHT = 46, PANEL_HEIGHT = 84,
       SETTINGS_HEIGHT = 632, UPDATE_HEIGHT = 488, HISTORY_MAX = 12 };
enum Format { HEX, HSL, RGB_FORMAT, CMYK, HWB, FORMAT_COUNT };
enum Language { LANGUAGE_SYSTEM, LANGUAGE_ZH, LANGUAGE_EN };
enum Theme { THEME_SYSTEM, THEME_LIGHT, THEME_DARK };
enum { MSG_TRAY = WM_APP + 1, MSG_UPDATE, MSG_SHOW, MSG_UPDATE_PROGRESS, MSG_PANEL_ACTION, MSG_PANEL_REFRESH, MSG_EXIT };
typedef struct {
    HINSTANCE instance;
    HWND window;
    UINT dpi;
    UINT last_update_check;
    bool english, dark, auto_update, silent_update, close_to_tray, settings, update_view, has_color;
    int format, default_format, count, hotkey_id;
    int language, theme;
    COLORREF color, history[HISTORY_MAX];
    wchar_t hotkey[64], ini[MAX_PATH];
} App;
extern App app;
extern const wchar_t *const formats[FORMAT_COUNT];
static inline const wchar_t *tr(const wchar_t *zh, const wchar_t *en) {
    return app.english ? en : zh;
}
static inline int px(int dip) {
    return MulDiv(dip, app.dpi, 96);
}
void color_text(COLORREF color, int format, wchar_t out[96]);
bool load_settings(void);
bool startup_enabled(void);
LSTATUS set_startup(bool enable);
bool refresh_appearance(void);
void set_language(int language);
void set_theme(int theme);
void save_history(bool report_error);
void save_option(const wchar_t *key, const wchar_t *value);
void remember_color(COLORREF color);
bool set_hotkey(const wchar_t *text, bool persist);
void refresh_value(void);
void copy_value(void);
bool copy_text(const char *utf8);
void panel_set_value(const wchar_t *text);
bool panel_init(void);
void panel_layout(void);
void panel_refresh(void);
void panel_refresh_controls(void);
int panel_height(void);
int panel_width(void);
void panel_set_settings(bool open);
void panel_open_updates(void);
int panel_history_capacity(void);
void panel_animate_history(int previous_index, int next_count);
void panel_destroy(void);
bool panel_message(HWND source, UINT message, WPARAM w, LPARAM l, LRESULT *result);
void start_picker(void);
void picker_key(UINT key);
bool picker_active(void);
void cancel_picker(void);
void show_panel(void);
void tray_update_changed(void);
enum UpdatePhase { UPDATE_IDLE, UPDATE_CHECKING, UPDATE_CURRENT, UPDATE_AVAILABLE,
                   UPDATE_DOWNLOADING, UPDATE_READY, UPDATE_FAILED, UPDATE_CANCELED };
typedef struct {
    enum UpdatePhase phase;
    int percent;
    wchar_t version[64];
    char *notes; /* Read-only UTF-8 owned by the current release. */
} UpdateInfo;
const UpdateInfo *update_info(void);
const wchar_t *update_status(void);
bool update_has_notice(void);
bool update_can_view(void);
bool silent_updates_enabled(void);
void set_auto_update(bool enabled);
void set_silent_update(bool enabled);
UINT update_check_delay(void);
void start_update(bool manual);
void update_finished(void);
void update_progress(void);
void update_action(void);
bool update_busy(void);
bool update_close(void);
void update_shutdown(void);
#endif
