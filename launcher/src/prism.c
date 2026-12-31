#include "prism.h"
#include "game.h"

#include <windows.h>
#include <yyjson.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPIRY_MARGIN_SECONDS 300

static char *prism_home(void)
{
    char *home = env_get("HYDRA_PRISM"), *appdata;
    if (home)
        return home;
    appdata = env_get("APPDATA");
    home = str_format("%s\\PrismLauncher", appdata ? appdata : ".");
    free(appdata);
    return home;
}

void secret_free(char *s)
{
    if (s)
        SecureZeroMemory(s, strlen(s));
    free(s);
}

/* ---- accounts ---- */

static yyjson_doc *load_accounts(void)
{
    size_t len = 0;
    char *home = prism_home(), *path = str_format("%s\\accounts.json", home), *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    secret_free(text);
    free(path);
    free(home);
    return doc;
}

/* Fills in one account. False if it is not a usable Microsoft account that owns the game. */
static bool parse_account(yyjson_val *v, PrismAccount *out)
{
    yyjson_val *profile = yyjson_obj_get(v, "profile"), *login = yyjson_obj_get(v, "ygg");
    const char *type = yyjson_get_str(yyjson_obj_get(v, "type"));
    const char *name = yyjson_get_str(yyjson_obj_get(profile, "name"));
    const char *uuid = yyjson_get_str(yyjson_obj_get(profile, "id"));
    if (!type || strcmp(type, "MSA") != 0 || !name || !valid_username(name) || !uuid || !valid_account_id(uuid)
        || !yyjson_get_bool(yyjson_obj_get(yyjson_obj_get(v, "entitlement"), "ownsMinecraft")))
        return false;
    snprintf(out->name, sizeof out->name, "%s", name);
    snprintf(out->uuid, sizeof out->uuid, "%s", uuid);
    out->active = yyjson_get_bool(yyjson_obj_get(v, "active"));
    out->expired = !yyjson_get_str(yyjson_obj_get(login, "token"))
        || yyjson_get_num(yyjson_obj_get(login, "exp")) < (double)time(NULL) + EXPIRY_MARGIN_SECONDS;
    return true;
}

int prism_accounts(PrismAccount *out, int max)
{
    yyjson_doc *doc = load_accounts();
    size_t i, n;
    int count = 0;
    yyjson_val *v;
    yyjson_arr_foreach(yyjson_obj_get(yyjson_doc_get_root(doc), "accounts"), i, n, v) {
        if (count < max && parse_account(v, &out[count]))
            count++;
    }
    yyjson_doc_free(doc);
    return count;
}

bool prism_login(const char *uuid, char name[17], char **token, char err[HY_ERR_MAX])
{
    yyjson_doc *doc = load_accounts();
    size_t i, n;
    yyjson_val *v;
    snprintf(err, HY_ERR_MAX, "This account is no longer in Prism Launcher. Choose another one under Edit.");
    *token = NULL;
    yyjson_arr_foreach(yyjson_obj_get(yyjson_doc_get_root(doc), "accounts"), i, n, v) {
        PrismAccount a;
        if (!parse_account(v, &a) || strcmp(a.uuid, uuid) != 0)
            continue;
        if (a.expired) {
            snprintf(err, HY_ERR_MAX, "The login for %s has expired. In Prism, open Manage Accounts, "
                     "refresh it, then start again.", a.name);
        } else {
            snprintf(name, 17, "%s", a.name);
            *token = str_dup(yyjson_get_str(yyjson_obj_get(yyjson_obj_get(v, "ygg"), "token")));
        }
        break;
    }
    yyjson_doc_free(doc);
    return *token != NULL;
}

/* ---- instances ---- */

/* Reads "key=number" from Prism's settings file. */
static int cfg_int(const char *text, const char *key)
{
    size_t n = strlen(key);
    for (const char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL)
        if (strncmp(line, key, n) == 0 && line[n] == '=')
            return strncmp(line + n + 1, "true", 4) == 0 ? 1 : atoi(line + n + 1);
    return 0;
}

static bool read_instance(const char *folder, PrismInstance *out)
{
    char *home = prism_home(), *path = str_format("%s\\instances\\%s\\mmc-pack.json", home, folder);
    size_t len = 0, i, n;
    char *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    yyjson_val *c, *components = yyjson_obj_get(yyjson_doc_get_root(doc), "components");
    bool other_loader = false;
    memset(out, 0, sizeof *out);
    snprintf(out->folder, sizeof out->folder, "%s", folder);
    yyjson_arr_foreach(components, i, n, c) {
        const char *uid = yyjson_get_str(yyjson_obj_get(c, "uid"));
        const char *version = yyjson_get_str(yyjson_obj_get(c, "version"));
        if (!uid)
            continue;
        if (strcmp(uid, "net.minecraft") == 0 && version)
            snprintf(out->version, sizeof out->version, "%s", version);
        other_loader = other_loader || strcmp(uid, "net.minecraftforge") == 0
            || strcmp(uid, "net.neoforged") == 0 || strcmp(uid, "org.quiltmc.quilt-loader") == 0;
    }
    if (other_loader) /* A vanilla instance is fine: Hydra adds Fabric itself. */
        out->unsupported = "not Fabric";
    else if (!valid_version(out->version))
        out->unsupported = "no Minecraft version";
    else if (strcmp(out->version, HYDRA_GAME_VERSION) != 0)
        out->unsupported = "Hydra needs " HYDRA_GAME_VERSION;
    bool ok = doc != NULL;
    yyjson_doc_free(doc);
    free(text);
    free(path);

    path = str_format("%s\\instances\\%s\\instance.cfg", home, folder);
    text = file_read(path, NULL);
    if (text && cfg_int(text, "OverrideMemory"))
        out->max_heap_mb = cfg_int(text, "MaxMemAlloc");
    free(text);
    free(path);
    free(home);
    return ok;
}

int prism_instances(PrismInstance *out, int max)
{
    char *home = prism_home(), *pattern = str_format("%s\\instances\\*", home);
    wchar_t *wpattern = to_wide(pattern);
    WIN32_FIND_DATAW fd;
    int count = 0;
    HANDLE find = FindFirstFileW(wpattern, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.')
                continue;
            char *folder = from_wide(fd.cFileName);
            if (strlen(folder) < sizeof out->folder && read_instance(folder, &out[count]))
                count++;
            free(folder);
        } while (count < max && FindNextFileW(find, &fd));
        FindClose(find);
    }
    free(wpattern);
    free(pattern);
    free(home);
    return count;
}

void prism_suggest_name(const PrismInstance *p, char *out, size_t size)
{
    size_t n = 0;
    for (const char *s = p->folder; *s && n + 1 < size && n < 40; s++) {
        char one[2] = {*s, '\0'};
        bool keep = (unsigned char)*s < 128 && (*s == ' ' ? n > 0 : valid_instance_name(one));
        if (keep)
            out[n++] = *s;
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    if (!valid_instance_name(out))
        snprintf(out, size, "Prism import");
}

/* ---- copying ---- */

static bool skip_top_level(const wchar_t *name)
{
    static const wchar_t *const names[] = {L"logs", L"crash-reports", L"debug", L"backups", L".fabric",
                                           L"downloads", L"server-resource-packs"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (_wcsicmp(name, names[i]) == 0)
            return true;
    return _wcsnicmp(name, L"hs_err_pid", 10) == 0;
}

static wchar_t *join(const wchar_t *dir, const wchar_t *name)
{
    size_t n = wcslen(dir) + wcslen(name) + 2;
    wchar_t *out = malloc(n * sizeof *out);
    if (out)
        swprintf(out, n, L"%ls\\%ls", dir, name);
    return out;
}

/* Links are not followed, so a link back to a parent folder cannot loop. */
static bool copy_tree(const wchar_t *from, const wchar_t *to, bool top, CopyProgress *p, ULONGLONG *bytes)
{
    if (!CreateDirectoryW(to, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    WIN32_FIND_DATAW fd;
    wchar_t *pattern = join(from, L"*");
    HANDLE find = pattern ? FindFirstFileW(pattern, &fd) : INVALID_HANDLE_VALUE;
    free(pattern);
    if (find == INVALID_HANDLE_VALUE)
        return false;
    bool ok = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0
            || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || (top && skip_top_level(fd.cFileName)))
            continue;
        wchar_t *src = join(from, fd.cFileName), *dst = join(to, fd.cFileName);
        if (!src || !dst) {
            ok = false;
        } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ok = copy_tree(src, dst, false, p, bytes);
        } else if (CopyFileW(src, dst, FALSE)) {
            *bytes += ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            InterlockedIncrement(&p->files);
            InterlockedExchange(&p->megabytes, (long)(*bytes >> 20));
        } else {
            DWORD e = GetLastError();
            if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_FILE_NOT_FOUND
                || e == ERROR_ACCESS_DENIED)
                InterlockedIncrement(&p->skipped);
            else {
                SetLastError(e);
                ok = false;
            }
        }
        free(src);
        free(dst);
    } while (ok && !p->cancel && FindNextFileW(find, &fd));
    DWORD e = GetLastError();
    FindClose(find);
    SetLastError(e);
    return ok && !p->cancel;
}

/* The \\?\ form lifts the 260-character path limit. */
static wchar_t *long_path(const char *path)
{
    wchar_t *w = to_wide(path), full[32768];
    DWORD n = GetFullPathNameW(w, 32700, full, NULL);
    free(w);
    if (n == 0 || n >= 32700)
        return NULL;
    size_t size = n + 5;
    wchar_t *out = malloc(size * sizeof *out);
    if (out)
        swprintf(out, size, L"\\\\?\\%ls", full);
    return out;
}

bool prism_copy(const PrismInstance *p, const char *game_dir, CopyProgress *progress, char err[HY_ERR_MAX])
{
    char *home = prism_home(), *src = str_format("%s\\instances\\%s\\minecraft", home, p->folder);
    if (!file_exists(src)) {
        free(src);
        src = str_format("%s\\instances\\%s\\.minecraft", home, p->folder);
    }
    wchar_t *from = long_path(src), *to = long_path(game_dir);
    ULONGLONG bytes = 0;
    bool ok = make_dirs(game_dir) && from && to && copy_tree(from, to, true, progress, &bytes);
    if (progress->cancel)
        snprintf(err, HY_ERR_MAX, "Import cancelled");
    else if (!ok)
        snprintf(err, HY_ERR_MAX, "Could not copy %s (error %lu)", src, GetLastError());
    free(to);
    free(from);
    free(src);
    free(home);
    return ok;
}
