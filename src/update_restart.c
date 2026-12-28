#include "update_restart.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

/* au_apply starts the replacement with --au-wait-pid=<old PID> in both modes.
   Match that argument against a process-local marker inherited only on quit. */
static const wchar_t exit_marker[] = L"HUNLONGYU_COLOR_PICKER_EXIT_UPDATE";

static bool backup_path(wchar_t *path) {
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!n || n >= MAX_PATH - 4) return false;
    wcscpy(path + n, L".old");
    return true;
}

au_err_t apply_update_package(au_ctx_t *ctx, const char *package, bool on_exit) {
    /* The library removes a pre-existing backup recursively. Never let an
       unrelated file or directory in the portable folder be used as one. */
    wchar_t path[MAX_PATH];
    if (!backup_path(path) || GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND) return AU_ERR_REPLACE;
    if (on_exit) {
        wchar_t marker[48];
        swprintf(marker, ARRAYSIZE(marker), L"--au-wait-pid=%lu", GetCurrentProcessId());
        if (!SetEnvironmentVariableW(exit_marker, marker)) return AU_ERR_STATE;
    }
    au_err_t result = au_apply(ctx, package); /* Exits the old process on success. */
    if (on_exit) SetEnvironmentVariableW(exit_marker, NULL);
    return result;
}

static bool valid_predecessor(const wchar_t *arg) {
    static const wchar_t prefix[] = L"--au-wait-pid=";
    if (wcsncmp(arg, prefix, ARRAYSIZE(prefix) - 1)) return false;
    const wchar_t *digits = arg + ARRAYSIZE(prefix) - 1;
    if (!*digits || digits[wcsspn(digits, L"0123456789")]) return false;
    unsigned long long pid = wcstoull(digits, NULL, 10);
    return pid && pid <= MAXDWORD && pid != GetCurrentProcessId();
}

enum LaunchMode resolve_launch_mode(int argc, wchar_t **argv) {
    /* au_apply forwards the old command line. An explicit restart should
       show the panel even when the original process started at sign-in. */
    if (argc < 2 || !valid_predecessor(argv[1])) {
        for (int i = 1; i < argc; i++)
            if (!wcscmp(argv[i], L"--startup")) return LAUNCH_STARTUP;
        return LAUNCH_NORMAL;
    }
    wchar_t marker[48];
    DWORD n = GetEnvironmentVariableW(exit_marker, marker, ARRAYSIZE(marker));
    bool cleanup_only = n && n < ARRAYSIZE(marker) && !wcscmp(marker, argv[1]);
    SetEnvironmentVariableW(exit_marker, NULL);
    au_wait_for_predecessor_w(argc, argv, 10000);
    /* Single-EXE updates own only this backup, never the ZIP staging folder. */
    wchar_t path[MAX_PATH];
    if (backup_path(path)) {
        for (int i = 0; i < 20; i++) {
            if (DeleteFileW(path)) break;
            DWORD error = GetLastError();
            if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED) break;
            Sleep(50);
        }
    }
    return cleanup_only ? LAUNCH_CLEANUP : LAUNCH_RESTART;
}
