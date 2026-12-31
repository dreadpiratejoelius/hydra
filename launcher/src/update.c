#include "update.h"
#include "game.h"

#include <windows.h>
#include <yyjson.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LATEST_RELEASE "https://api.github.com/repos/" HYDRA_REPOSITORY "/releases/latest"
#define DOWNLOADS "https://github.com/" HYDRA_REPOSITORY "/releases/download/"

/* Exactly three numbers, so a version is also safe to use in a file name. */
static bool parse_version(const char *s, unsigned out[3])
{
    char back[32];
    if (!s || sscanf(s, "%5u.%5u.%5u", &out[0], &out[1], &out[2]) != 3)
        return false;
    snprintf(back, sizeof back, "%u.%u.%u", out[0], out[1], out[2]);
    return strcmp(back, s) == 0;
}

static bool newer(const unsigned a[3], const unsigned b[3])
{
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i];
    return false;
}

static bool parse_installer(yyjson_val *asset, const char *version, Update *out)
{
    static const char prefix[] = "sha256:";
    const char *name = yyjson_get_str(yyjson_obj_get(asset, "name"));
    const char *url = yyjson_get_str(yyjson_obj_get(asset, "browser_download_url"));
    const char *digest = yyjson_get_str(yyjson_obj_get(asset, "digest"));
    char expected[64];
    snprintf(expected, sizeof expected, "HydraSetup-%s.exe", version);
    if (!name || strcmp(name, expected) != 0 || !url || strlen(url) >= sizeof out->url
        || _strnicmp(url, DOWNLOADS, sizeof DOWNLOADS - 1) != 0 || !digest || strncmp(digest, prefix, sizeof prefix - 1) != 0)
        return false;
    digest += sizeof prefix - 1;
    if (strlen(digest) != 64 || strspn(digest, "0123456789abcdefABCDEF") != 64)
        return false;
    snprintf(out->version, sizeof out->version, "%s", version);
    snprintf(out->url, sizeof out->url, "%s", url);
    snprintf(out->sha256, sizeof out->sha256, "%s", digest);
    return true;
}

bool update_parse(const char *json, size_t len, const char *current, Update *out)
{
    yyjson_doc *doc = yyjson_read(json, len, 0);
    yyjson_val *root = yyjson_doc_get_root(doc), *asset;
    const char *tag = yyjson_get_str(yyjson_obj_get(root, "tag_name"));
    unsigned latest[3], now[3];
    bool found = false;
    size_t i, n;
    if (tag && *tag == 'v' && parse_version(tag + 1, latest) && parse_version(current, now) && newer(latest, now)) {
        yyjson_arr_foreach(yyjson_obj_get(root, "assets"), i, n, asset) {
            if ((found = parse_installer(asset, tag + 1, out)))
                break;
        }
    }
    yyjson_doc_free(doc);
    return found;
}

bool update_check(Update *out, char err[HY_ERR_MAX])
{
    size_t len = 0;
    *err = '\0';
    char *json = https_get(LATEST_RELEASE, &len, err);
    bool found = json && update_parse(json, len, HYDRA_VERSION, out);
    free(json);
    return found;
}

static char *installer_path(const char *version)
{
    return str_format("%s\\updates\\HydraSetup-%s.exe", hydra_home(), version);
}

char *update_download(const Update *update, char err[HY_ERR_MAX])
{
    size_t len = 0;
    char hex[65], *path = installer_path(update->version), *data = https_get(update->url, &len, err);
    bool ok = false;
    if (data) {
        if (!sha256_hex(data, len, hex) || _stricmp(hex, update->sha256) != 0)
            snprintf(err, HY_ERR_MAX, "The downloaded update is damaged. Try again.");
        else if (!make_parent_dirs(path) || !file_write(path, data, len))
            snprintf(err, HY_ERR_MAX, "Could not write %s", path);
        else
            ok = true;
    }
    free(data);
    if (ok)
        return path;
    free(path);
    return NULL;
}

void update_clean_up(void)
{
    char *path = installer_path(HYDRA_VERSION);
    wchar_t *w = to_wide(path);
    DeleteFileW(w);
    free(w);
    free(path);
}

bool update_can_install(void)
{
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n == MAX_PATH)
        return false;
    char *path = from_wide(exe), *slash = strrchr(path, '\\');
    if (slash)
        *slash = '\0';
    char *uninstaller = str_format("%s\\unins000.exe", path);
    bool found = file_exists(uninstaller);
    free(uninstaller);
    free(path);
    return found;
}
