#ifndef COLOR_PICKER_UPDATE_VERIFY_H
#define COLOR_PICKER_UPDATE_VERIFY_H

#include <win_autoupdate.h>

#define MAX_UPDATE_BYTES (128u * 1024 * 1024)
au_err_t check_update_asset(const au_asset_t *asset);

/* Recheck the downloaded EXE against the selected stable release before use. */
au_err_t verify_update_package(const char *package, const au_asset_t *asset, const au_version_t *version);

#endif
