/* Finds and downloads newer versions of Hydra. Installing is left to the installer. */
#ifndef HYDRA_UPDATE_H
#define HYDRA_UPDATE_H

#include "util.h"

#define UPDATE_PAGE "https://github.com/" HYDRA_REPOSITORY "/releases/latest"

typedef struct {
    char version[32];
    char url[512];
    char sha256[65];
} Update;

/* Reads GitHub's description of a release. False unless it is newer than `current` and has a usable installer. */
bool update_parse(const char *json, size_t len, const char *current, Update *out);

/* True if a newer version is out. If the check itself fails, `err` says why; otherwise it is left empty. */
bool update_check(Update *out, char err[HY_ERR_MAX]);

/* Returns the path of the checked installer, or NULL. */
char *update_download(const Update *update, char err[HY_ERR_MAX]);

/* Deletes the installer that brought this version. */
void update_clean_up(void);

/* False for the portable copy, which the installer would not replace. */
bool update_can_install(void);

#endif
