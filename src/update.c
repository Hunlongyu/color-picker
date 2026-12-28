#include "app.h"
#include "update_restart.h"
#include "update_verify.h"
#include "au_internal.h"
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* UI owns the state machine; workers publish progress through atomics/messages. */
static const char asset_name[] = PICKER_ASSET_NAME;
static UpdateInfo info;
static struct {
    au_ctx_t *ctx;
    au_release_t *release;
    const au_asset_t *asset;
    HANDLE thread;
    bool downloading, background, canceled, closing, oversized;
    volatile LONG percent;
    au_err_t result;
    char package[4096];
} job;

const UpdateInfo *update_info(void) { return &info; }
/* The plain-text viewer only needs the changes, not GitHub's download badges. */
static char *release_text(char *body) {
    static const char heading[] = "### 本次更新";
    char *table = body ? strstr(body, "### 快捷下载") : NULL;
    char *changes = table ? strstr(table, heading) : NULL;
    if (!changes) return body;
    changes += sizeof(heading) - 1;
    changes += strspn(changes, "\r\n");
    return *changes ? changes : body;
}
bool update_busy(void) { return job.thread != NULL; }
bool update_has_notice(void) { return info.phase == UPDATE_READY; }
bool update_can_view(void) { return job.asset != NULL || update_busy(); }
bool silent_updates_enabled(void) { return app.auto_update && app.silent_update; }
UINT update_check_delay(void) {
    const UINT day = 24 * 60 * 60;
    time_t now = time(NULL);
    if (!app.last_update_check || now < app.last_update_check || now - app.last_update_check >= day)
        return 0;
    return (day - (UINT)(now - app.last_update_check)) * 1000;
}
static void record_check(void) {
    time_t now = time(NULL);
    if (now <= 0) return;
    app.last_update_check = (UINT)now;
    wchar_t stamp[24];
    swprintf(stamp, ARRAYSIZE(stamp), L"%u", app.last_update_check);
    /* A read-only portable folder must not turn a background check into a dialog. */
    WritePrivateProfileStringW(L"settings", L"lastUpdateCheck", stamp, app.ini);
}
static void changed(void) {
    panel_refresh_controls();
    tray_update_changed();
}
static void discard_package(void) {
    if (job.package[0]) {
        wchar_t *path = au_utf8_to_wide(job.package);
        if (path) { DeleteFileW(path); free(path); }
        job.package[0] = 0;
    }
}
static void update_destroy(void) {
    if (job.thread) return;
    discard_package();
    au_release_free(job.release);
    au_destroy(job.ctx);
    ZeroMemory(&job, sizeof(job));
    ZeroMemory(&info, sizeof(info));
}
static int progress(uint64_t total, uint64_t done, void *unused) {
    (void)unused;
    if (total > MAX_UPDATE_BYTES || done > MAX_UPDATE_BYTES) {
        job.oversized = true;
        return 1;
    }
    LONG percent = total ? (LONG)(100.0 * (double)done / (double)total) : -1;
    /* 100% is reserved for successful SHA-256 verification. */
    if (percent > 99) percent = 99;
    if (InterlockedExchange(&job.percent, percent) != percent)
        PostMessageW(app.window, MSG_UPDATE_PROGRESS, 0, 0);
    return 0;
}
void update_progress(void) {
    if (info.phase != UPDATE_DOWNLOADING) return;
    int percent = (int)InterlockedCompareExchange(&job.percent, 0, 0);
    if (info.percent == percent) return;
    /* Only the final verification step changes the status tooltip. */
    bool status_changed = (info.percent == 99) != (percent == 99);
    info.percent = percent;
    if (status_changed) panel_refresh_controls();
    else if (app.update_view) InvalidateRect(app.window, NULL, FALSE);
}
static unsigned __stdcall worker(void *unused) {
    (void)unused;
    if (job.downloading) {
        /* au_download owns <self>.autmp. Do not let a directory or link at that
           name reach the updater's recursive staging cleanup. */
        wchar_t path[MAX_PATH + 7];
        DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
        job.result = AU_ERR_IO;
        if (n && n < MAX_PATH) {
            wcscpy(path + n, L".autmp");
            DWORD attrs = GetFileAttributesW(path);
            if ((attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) ||
                !(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
                job.result = au_download(job.ctx, job.asset, job.package, sizeof(job.package));
        }
        if (job.oversized) job.result = AU_ERR_NO_ASSET;
        if (job.result == AU_OK)
            job.result = verify_update_package(job.package, job.asset, &job.release->ver);
    } else {
        job.result = au_fetch_latest(job.ctx, &job.release);
    }
    PostMessageW(app.window, MSG_UPDATE, 0, 0);
    return 0;
}
static void launch(void) {
    job.canceled = false;
    job.thread = (HANDLE)_beginthreadex(NULL, 0, worker, NULL, 0, NULL);
    if (!job.thread) { job.result = AU_ERR_NOMEM; info.phase = UPDATE_FAILED; }
    changed();
}
static void download(bool background) {
    au_reset_cancel(job.ctx);
    job.downloading = true;
    job.background = background;
    job.oversized = false;
    info.phase = UPDATE_DOWNLOADING;
    info.percent = -1;
    InterlockedExchange(&job.percent, -1);
    launch();
}
static void cancel_job(void) {
    job.canceled = true;
    au_cancel(job.ctx);
}
static void policy_changed(void) {
    if (update_busy() && job.background &&
        (!app.auto_update || (job.downloading && !silent_updates_enabled())))
        cancel_job();
    if (silent_updates_enabled() && info.phase == UPDATE_AVAILABLE)
        download(true);
    panel_refresh();
}
void set_auto_update(bool enabled) {
    app.auto_update = enabled;
    save_option(L"autoUpdate", enabled ? L"1" : L"0");
    policy_changed();
    if (enabled && !update_can_view()) start_update(false);
}
void set_silent_update(bool enabled) {
    if (!app.auto_update) return;
    app.silent_update = enabled;
    save_option(L"silentUpdate", enabled ? L"1" : L"0");
    policy_changed();
}
void start_update(bool manual) {
    if (manual) panel_open_updates();
    if (update_busy() || update_has_notice() || (manual && job.asset)) return;
    if (!manual && (!app.auto_update || update_check_delay())) return;
    update_destroy();
    job.background = !manual;
    const char *mirrors[] = {"{url}"};
    au_config_t cfg = {.owner = "Hunlongyu", .repo = "color-picker",
        .current_version = APP_VERSION, .asset_pattern = asset_name,
        .mode = AU_MODE_EXE, .mirrors = mirrors, .mirror_count = 1,
        .timeout_ms = 10000, .on_progress = progress};
    job.ctx = au_create(&cfg);
    if (!job.ctx) {
        job.result = AU_ERR_NOMEM; info.phase = UPDATE_FAILED; changed(); return;
    }
    info.phase = UPDATE_CHECKING;
    info.percent = -1;
    record_check();
    launch();
}
bool update_close(void) {
    job.closing = true;
    if (!job.thread) return true;
    cancel_job();
    ShowWindow(app.window, SW_HIDE);
    return false;
}
static au_err_t install(bool on_exit) {
    /* The user may leave a verified update pending for hours. Check the file
       again before either kind of replacement. */
    au_err_t result = verify_update_package(job.package, job.asset, &job.release->ver);
    return result == AU_OK ? apply_update_package(job.ctx, job.package, on_exit) : result;
}
void update_shutdown(void) {
    /* Only a normal quit reaches here with a ready package. The tray and
       hotkey have already been released. Never wait for an unfinished download. */
    if (job.closing && silent_updates_enabled() && info.phase == UPDATE_READY)
        install(true);
    update_destroy();
}
const wchar_t *update_status(void) {
    switch (info.phase) {
    case UPDATE_IDLE: return tr(L"从 GitHub 获取稳定版本", L"Stable releases from GitHub");
    case UPDATE_CHECKING: return tr(L"正在检查更新…", L"Checking for updates…");
    case UPDATE_CURRENT: return tr(L"已是最新版本", L"You're up to date");
    case UPDATE_AVAILABLE: return tr(L"发现新版本，查看更新内容", L"New version available");
    case UPDATE_DOWNLOADING:
        return info.percent == 99 ? tr(L"正在完成下载并校验…", L"Finishing download and verifying…")
                                 : tr(L"正在下载更新…", L"Downloading update…");
    case UPDATE_READY: return silent_updates_enabled()
        ? tr(L"更新就绪，退出时自动安装", L"Ready. Installs on exit")
        : tr(L"校验通过，重启即可安装", L"Verified. Ready to restart");
    case UPDATE_CANCELED: return tr(L"下载已取消，可重新下载", L"Download canceled. You can retry");
    default: break;
    }
    if (job.oversized) return tr(L"更新文件超过大小限制", L"Update file is too large");
    if (job.result == AU_ERR_NO_ASSET && job.asset)
        return tr(L"更新文件的架构或版本不匹配", L"Wrong update architecture or version");
    if (job.result == AU_ERR_REPLACE)
        return tr(L"替换失败，请检查目录权限及 .old 文件", L"Check folder permissions and the .old file");
    static const wchar_t *const errors[] = {
        L"", L"更新参数无效", L"内存不足，请稍后重试", L"无法连接 GitHub，请检查网络",
        L"GitHub 请求失败，请稍后重试", L"GitHub 请求过于频繁，请稍后重试",
        L"暂时没有可用的稳定版发布信息", L"发布中缺少当前架构的更新文件",
        L"文件读写失败，请检查目录权限", L"更新文件缺少校验值或 SHA-256 不匹配",
        L"无法解压更新文件", L"程序目录不可写", L"替换程序失败，请重试",
        L"无法启动新版本，请重试", L"已取消", L"更新状态异常，请重试"};
    static wchar_t error[256];
    if (!app.english && (unsigned)job.result < ARRAYSIZE(errors)) return errors[job.result];
    swprintf(error, ARRAYSIZE(error), L"Update failed: %hs", au_strerror(job.result));
    return error;
}
void update_finished(void) {
    if (!job.ctx || !job.thread) return;
    WaitForSingleObject(job.thread, INFINITE);
    CloseHandle(job.thread);
    job.thread = NULL;
    if (job.closing) { update_destroy(); DestroyWindow(app.window); return; }
    if (job.canceled && !job.downloading) {
        update_destroy();
        changed();
        return;
    }
    if (job.canceled) job.result = AU_ERR_CANCELED;
    if (job.downloading) {
        info.phase = job.result == AU_OK ? UPDATE_READY
            : job.result == AU_ERR_CANCELED ? UPDATE_CANCELED : UPDATE_FAILED;
        if (job.result == AU_OK) info.percent = 100;
        else discard_package();
    } else if (job.result == AU_OK && au_compare_current(job.ctx, job.release) > 0) {
        const au_asset_t *asset = au_pick_asset(job.release, asset_name);
        job.oversized = asset && asset->size > MAX_UPDATE_BYTES;
        job.result = check_update_asset(asset);
        if (job.result == AU_OK) {
            job.asset = asset;
            MultiByteToWideChar(CP_UTF8, 0, job.release->ver.raw, -1, info.version, ARRAYSIZE(info.version));
            info.notes = release_text(job.release->changelog);
            info.phase = UPDATE_AVAILABLE;
            if (silent_updates_enabled()) {
                download(true);
                return;
            }
        } else info.phase = UPDATE_FAILED;
    } else info.phase = job.result == AU_OK ? UPDATE_CURRENT : UPDATE_FAILED;
    changed();
}
void update_action(void) {
    if (update_busy()) {
        if (info.phase == UPDATE_DOWNLOADING) cancel_job();
        return;
    }
    if (info.phase == UPDATE_READY) {
        job.result = install(false);
        discard_package();
        info.phase = UPDATE_FAILED;
        changed();
    } else if (job.asset) {
        download(false);
    } else start_update(true);
}
