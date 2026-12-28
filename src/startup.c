#include "app.h"

static const wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t run_name[] = L"Hunlongyu.ColorPicker";

/* Run accepts at most 260 characters, including the quotes and arguments. */
static LSTATUS read_startup(wchar_t command[MAX_PATH + 1], bool *enabled) {
    static const wchar_t suffix[] = L"\" --startup";
    *enabled = false;
    command[0] = L'"';
    DWORD length = GetModuleFileNameW(NULL, command + 1, MAX_PATH);
    if (!length) return GetLastError();
    if (length + ARRAYSIZE(suffix) > MAX_PATH) return ERROR_FILENAME_EXCED_RANGE;
    wcscpy(command + 1 + length, suffix);

    wchar_t current[MAX_PATH + 1];
    DWORD bytes = sizeof(current);
    LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, run_key, run_name, RRF_RT_REG_SZ,
                                  NULL, current, &bytes);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) return ERROR_SUCCESS;
    if (status != ERROR_SUCCESS) return status;
    /* Another portable copy may own this entry. Leave its command intact. */
    if (CompareStringOrdinal(current, -1, command, -1, TRUE) != CSTR_EQUAL)
        return ERROR_ALREADY_EXISTS;
    *enabled = true;
    return ERROR_SUCCESS;
}

bool startup_enabled(void) {
    wchar_t command[MAX_PATH + 1];
    bool enabled;
    return read_startup(command, &enabled) == ERROR_SUCCESS && enabled;
}

LSTATUS set_startup(bool enable) {
    wchar_t command[MAX_PATH + 1];
    bool enabled;
    LSTATUS status = read_startup(command, &enabled);
    if (status != ERROR_SUCCESS || enable == enabled) return status;
    if (!enable) return RegDeleteKeyValueW(HKEY_CURRENT_USER, run_key, run_name);
    return RegSetKeyValueW(HKEY_CURRENT_USER, run_key, run_name, REG_SZ, command,
                           (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)));
}
