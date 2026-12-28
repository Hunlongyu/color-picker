#include "../src/app.h"

static const wchar_t run_path[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t value_name[] = L"Hunlongyu.ColorPicker";
static const wchar_t other[] = L"\"C:\\Other Copy\\color-picker.exe\" --startup";
static int failures;

static void check(bool ok, const wchar_t *name) {
    wprintf(L"%ls %ls\n", ok ? L"PASS" : L"FAIL", name);
    if (!ok) failures++;
}

static bool matches(HKEY run, const wchar_t *name, const wchar_t *expected) {
    wchar_t data[MAX_PATH + 16];
    DWORD bytes = sizeof(data), type;
    return RegQueryValueExW(run, name, NULL, &type, (BYTE *)data, &bytes) == ERROR_SUCCESS &&
           type == REG_SZ && bytes == (wcslen(expected) + 1) * sizeof(wchar_t) &&
           !wmemcmp(data, expected, bytes / sizeof(wchar_t));
}

static void test_startup(HKEY run) {
    wchar_t exe[MAX_PATH], command[MAX_PATH + 16];
    DWORD length = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
    if (!length || length >= ARRAYSIZE(exe)) {
        check(false, L"resolve test executable");
        return;
    }
    swprintf(command, ARRAYSIZE(command), L"\"%ls\" --startup", exe);
    check(RegSetValueExW(run, L"Unrelated", 0, REG_SZ, (const BYTE *)other, sizeof(other)) == ERROR_SUCCESS,
          L"seed another startup entry");
    check(!startup_enabled() && RegQueryValueExW(run, value_name, NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND,
          L"startup defaults off without registering a command");
    check(set_startup(true) == ERROR_SUCCESS && startup_enabled() && matches(run, value_name, command),
          L"enable writes the quoted EXE and --startup as REG_SZ");
    check(set_startup(true) == ERROR_SUCCESS && matches(run, value_name, command), L"enabling twice is safe");
    check(set_startup(false) == ERROR_SUCCESS && !startup_enabled() &&
          RegQueryValueExW(run, value_name, NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND,
          L"disable removes the current command");
    check(set_startup(false) == ERROR_SUCCESS, L"disabling twice is safe");
    check(matches(run, L"Unrelated", other), L"unrelated startup entry survives");

    check(RegSetValueExW(run, value_name, 0, REG_SZ, (const BYTE *)other, sizeof(other)) == ERROR_SUCCESS &&
          !startup_enabled(), L"a different copy is not this EXE");
    check(set_startup(true) != ERROR_SUCCESS && matches(run, value_name, other), L"refuse to overwrite another copy");
    check(set_startup(false) != ERROR_SUCCESS && matches(run, value_name, other), L"refuse to delete another copy");
}

int wmain(void) {
    wchar_t path[96];
    swprintf(path, ARRAYSIZE(path), L"Software\\ColorPickerStartupQA-%lu-%llu", GetCurrentProcessId(), GetTickCount64());
    HKEY root, run;
    DWORD disposition;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS,
                        NULL, &root, &disposition) != ERROR_SUCCESS) return 2;
    if (disposition != REG_CREATED_NEW_KEY) {
        RegCloseKey(root);
        return 2;
    }
    /* Never run the production API unless HKCU is redirected. The Run key
       must itself be volatile because its parent is volatile. */
    if (RegOverridePredefKey(HKEY_CURRENT_USER, root) != ERROR_SUCCESS) {
        check(false, L"isolate HKCU");
    } else {
        if (RegCreateKeyExW(root, run_path, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS,
                            NULL, &run, NULL) == ERROR_SUCCESS) {
            test_startup(run);
            RegCloseKey(run);
        } else {
            check(false, L"create isolated Run key");
        }
        check(RegOverridePredefKey(HKEY_CURRENT_USER, NULL) == ERROR_SUCCESS, L"restore HKCU");
    }
    RegCloseKey(root);
    check(RegDeleteTreeW(HKEY_CURRENT_USER, path) == ERROR_SUCCESS, L"remove temporary registry tree");
    return failures ? 1 : 0;
}
