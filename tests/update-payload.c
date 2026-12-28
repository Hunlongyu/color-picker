#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "update_restart.h"

static int mark(const char *name) {
    FILE *marker = fopen(name, "wb");
    if (!marker) return 1;
    fputs("ok", marker);
    return fclose(marker) != 0;
}

int wmain(int argc, wchar_t **argv) {
    enum LaunchMode mode = resolve_launch_mode(argc, argv);
    if (mode == LAUNCH_CLEANUP) return mark("cleanup-only.txt");
    if (mode == LAUNCH_RESTART) return mark("restarted.txt");
    if (mode == LAUNCH_STARTUP) return 1;
    return mark("next-launch.txt");
}
