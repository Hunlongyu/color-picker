#ifndef COLOR_PICKER_UPDATE_RESTART_H
#define COLOR_PICKER_UPDATE_RESTART_H
#include <stdbool.h>
#include <wchar.h>
#include <win_autoupdate.h>

enum LaunchMode { LAUNCH_NORMAL, LAUNCH_STARTUP, LAUNCH_RESTART, LAUNCH_CLEANUP };
/* Wait for any predecessor before the single-instance check or UI initialization. */
enum LaunchMode resolve_launch_mode(int argc, wchar_t **argv);
au_err_t apply_update_package(au_ctx_t *ctx, const char *package, bool on_exit);
#endif
