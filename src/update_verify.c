#include "app.h"
#include "update_verify.h"
#include "au_internal.h"
#include <winver.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static bool native_executable(HANDLE file) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 pe;
    DWORD n;
    if (!ReadFile(file, &dos, sizeof(dos), &n, NULL) || n != sizeof(dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < (LONG)sizeof(dos))
        return false;
    LARGE_INTEGER offset = {.QuadPart = dos.e_lfanew};
    return SetFilePointerEx(file, offset, NULL, FILE_BEGIN) &&
           ReadFile(file, &pe, sizeof(pe), &n, NULL) && n == sizeof(pe) &&
           pe.Signature == IMAGE_NT_SIGNATURE && pe.FileHeader.Machine == PICKER_PE_MACHINE &&
           (pe.FileHeader.Characteristics & IMAGE_FILE_EXECUTABLE_IMAGE) &&
           !(pe.FileHeader.Characteristics & IMAGE_FILE_DLL) &&
           pe.FileHeader.SizeOfOptionalHeader >= sizeof(pe.OptionalHeader) &&
           pe.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
           (pe.OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI ||
            pe.OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI);
}

static au_err_t check_file_version(const wchar_t *path, const au_version_t *version) {
    DWORD size = GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, path, NULL);
    if (!size || size > 1024 * 1024) return AU_ERR_NO_ASSET;
    void *block = malloc(size);
    if (!block) return AU_ERR_NOMEM;
    void *root = NULL;
    UINT bytes;
    au_err_t result = AU_ERR_NO_ASSET;
    if (GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, path, 0, size, block) &&
        VerQueryValueW(block, L"\\", &root, &bytes) && root && bytes >= sizeof(VS_FIXEDFILEINFO)) {
        const VS_FIXEDFILEINFO *v = root;
        if (v->dwSignature == VS_FFI_SIGNATURE && v->dwFileType == VFT_APP &&
            HIWORD(v->dwFileVersionMS) == version->major && LOWORD(v->dwFileVersionMS) == version->minor &&
            HIWORD(v->dwFileVersionLS) == version->patch && LOWORD(v->dwFileVersionLS) == 0)
            result = AU_OK;
    }
    free(block);
    return result;
}

au_err_t check_update_asset(const au_asset_t *asset) {
    if (!asset || asset->size > MAX_UPDATE_BYTES) return AU_ERR_NO_ASSET;
    return au_sha256_hex_valid(asset->sha256) ? AU_OK : AU_ERR_HASH;
}

au_err_t verify_update_package(const char *package, const au_asset_t *asset, const au_version_t *version) {
    if (!package || !*package || !asset || !version) return AU_ERR_ARG;
    if (version->prerelease[0]) return AU_ERR_NO_ASSET;
    au_err_t result = check_update_asset(asset);
    if (result != AU_OK) return result;
    wchar_t *path = au_utf8_to_wide(package);
    if (!path) return AU_ERR_ARG;

    /* Deny writes and renames throughout the hash, PE and version checks. */
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    result = AU_ERR_IO;
    if (file != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info;
        if (GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
            !info.nFileSizeHigh && info.nFileSizeLow && info.nFileSizeLow <= MAX_UPDATE_BYTES) {
            char digest[65];
            result = au_sha256_file(path, digest);
            if (result == AU_OK && (_stricmp(digest, asset->sha256) ||
                (asset->size && asset->size != info.nFileSizeLow))) result = AU_ERR_HASH;
            if (result == AU_OK)
                result = native_executable(file) ? check_file_version(path, version) : AU_ERR_NO_ASSET;
        }
        CloseHandle(file);
    }
    free(path);
    return result;
}
