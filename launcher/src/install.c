#include "install.h"
#include "game.h"
#include "prism.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION_LIST "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
#define ASSET_HOST "https://resources.download.minecraft.net"
#define WORKERS 8
#define ATTEMPTS 3
#define SOURCES 2

typedef struct {
    char *path, *url;
    char *sources[SOURCES]; /* where this PC may already have the same file */
    char sha1[41];
    long long size;
} Fetch;

typedef struct {
    Fetch *items;
    LONG count, cap;
    volatile LONG next, stop;
    volatile LONG64 done; /* bytes */
    long long total;
    SRWLOCK lock; /* guards err */
    char err[HY_ERR_MAX];
} FetchList;

static const char *jstr(yyjson_val *obj, const char *key)
{
    return yyjson_get_str(yyjson_obj_get(obj, key));
}

/* ---- version files ---- */

bool rules_allow(yyjson_val *rules, bool has_server)
{
    if (!rules)
        return true;
    bool allowed = false;
    size_t i, n;
    yyjson_val *rule;
    yyjson_arr_foreach(rules, i, n, rule) {
        bool match = true;
        yyjson_val *os = yyjson_obj_get(rule, "os");
        const char *name = jstr(os, "name"), *arch = jstr(os, "arch");
        if (name && strcmp(name, "windows") != 0)
            match = false;
        if (arch && strcmp(arch, "x86") == 0)
            match = false; /* 64-bit only */
        size_t j, m;
        yyjson_val *key, *want;
        yyjson_obj_foreach(yyjson_obj_get(rule, "features"), j, m, key, want) {
            bool have = has_server && strcmp(yyjson_get_str(key), "is_quick_play_multiplayer") == 0;
            if (have != yyjson_get_bool(want))
                match = false;
        }
        if (match) {
            const char *action = jstr(rule, "action");
            allowed = action && strcmp(action, "allow") == 0;
        }
    }
    return allowed;
}

int library_files(yyjson_val *library, yyjson_val *out[2])
{
    int count = 0;
    yyjson_val *downloads = yyjson_obj_get(library, "downloads");
    if (!jstr(library, "name") || !rules_allow(yyjson_obj_get(library, "rules"), false))
        return 0;
    /* Up to 1.18.2, native code sits in extra jars. LWJGL unpacks it from the class path by itself. */
    const char *classifier = jstr(yyjson_obj_get(library, "natives"), "windows");
    yyjson_val *native = classifier ? yyjson_obj_get(yyjson_obj_get(downloads, "classifiers"), classifier) : NULL;
    yyjson_val *artifact = yyjson_obj_get(downloads, "artifact");
    if (jstr(native, "path"))
        out[count++] = native;
    if (jstr(artifact, "path"))
        out[count++] = artifact;
    return count;
}

static yyjson_doc *read_json(const char *path)
{
    size_t len = 0;
    char *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    free(text);
    return doc;
}

static bool exists_and_free(char *path)
{
    bool found = file_exists(path);
    free(path);
    return found;
}

/* The version's description if everything it lists is there, apart from sounds and the like, which are too many to
 * look for on every start. Hydra writes the description last, so there it vouches for them. */
static yyjson_doc *load_complete(const char *root, const char *version)
{
    char *path = str_format("%s\\versions\\%s\\%s.json", root, version, version);
    yyjson_doc *doc = read_json(path);
    yyjson_val *info = yyjson_doc_get_root(doc), *lib, *files[2];
    const char *assets = jstr(yyjson_obj_get(info, "assetIndex"), "id");
    bool ok = assets && exists_and_free(str_format("%s\\versions\\%s\\%s.jar", root, version, version))
        && exists_and_free(str_format("%s\\assets\\indexes\\%s.json", root, assets));
    size_t i, n;
    yyjson_arr_foreach(yyjson_obj_get(info, "libraries"), i, n, lib) {
        int count = library_files(lib, files);
        for (int f = 0; ok && f < count; f++)
            ok = exists_and_free(str_format("%s/libraries/%s", root, jstr(files[f], "path")));
    }
    free(path);
    if (ok)
        return doc;
    yyjson_doc_free(doc);
    return NULL;
}

/* ---- fetching ---- */

static bool add_fetch(FetchList *list, char *path, char *url, char *source1, char *source2, const char *sha1, long long size)
{
    if (list->count == list->cap) {
        LONG cap = list->cap ? list->cap * 2 : 256;
        Fetch *items = realloc(list->items, (size_t)cap * sizeof *items);
        if (!items)
            abort();
        list->items = items;
        list->cap = cap;
    }
    Fetch *f = &list->items[list->count++];
    *f = (Fetch){.path = path, .url = url, .sources = {source1, source2}, .size = size};
    list->total += size;
    if (!sha1 || strlen(sha1) != 40)
        return false;
    memcpy(f->sha1, sha1, sizeof f->sha1);
    return true;
}

static void free_fetches(FetchList *list)
{
    for (LONG i = 0; i < list->count; i++) {
        free(list->items[i].path);
        free(list->items[i].url);
        for (int s = 0; s < SOURCES; s++)
            free(list->items[i].sources[s]);
    }
    free(list->items);
}

/* Shares the file on disk where Windows allows it, so another copy of the game costs no space. */
static bool take_local(const char *from, const char *to)
{
    wchar_t *wfrom = to_wide(from), *wto = to_wide(to);
    make_parent_dirs(to);
    DeleteFileW(wto); /* only ever a damaged copy */
    bool ok = CreateHardLinkW(wto, wfrom, NULL) || file_copy(from, to);
    free(wfrom);
    free(wto);
    return ok;
}

static bool fetch(const Fetch *f, volatile LONG *stop, char err[HY_ERR_MAX])
{
    if (file_sha1_matches(f->path, f->sha1))
        return true;
    for (int s = 0; s < SOURCES; s++)
        if (f->sources[s] && file_sha1_matches(f->sources[s], f->sha1) && take_local(f->sources[s], f->path))
            return true;
    for (int attempt = 0; attempt < ATTEMPTS && !*stop; attempt++) {
        if (attempt)
            Sleep(1000u * (DWORD)attempt);
        if (https_download(f->url, f->path, f->sha1, err))
            return true;
    }
    return false;
}

static DWORD WINAPI fetch_worker(void *arg)
{
    FetchList *list = arg;
    LONG i;
    https_cancel_with(&list->stop);
    while (!list->stop && (i = InterlockedIncrement(&list->next) - 1) < list->count) {
        char err[HY_ERR_MAX] = "";
        if (fetch(&list->items[i], &list->stop, err)) {
            InterlockedAdd64(&list->done, list->items[i].size);
        } else if (!InterlockedExchange(&list->stop, 1)) {
            AcquireSRWLockExclusive(&list->lock);
            snprintf(list->err, sizeof list->err, "%s", err);
            ReleaseSRWLockExclusive(&list->lock);
        }
    }
    return 0;
}

static bool fetch_all(FetchList *list, const char *version, bool (*progress)(void *, const char *), void *ctx,
                      char err[HY_ERR_MAX])
{
    HANDLE threads[WORKERS];
    DWORD count = 0;
    bool cancelled = false;
    for (int i = 0; i < WORKERS; i++)
        if ((threads[count] = CreateThread(NULL, 0, fetch_worker, list, 0, NULL)) != NULL)
            count++;
    if (!count) {
        snprintf(err, HY_ERR_MAX, "Could not start a thread (error %lu)", GetLastError());
        return false;
    }
    while (WaitForMultipleObjects(count, threads, TRUE, 200) == WAIT_TIMEOUT) {
        char text[96];
        snprintf(text, sizeof text, "Getting Minecraft %s (%lld%%)", version,
                 list->total ? list->done * 100 / list->total : 0);
        if (progress && !progress(ctx, text)) {
            cancelled = true;
            InterlockedExchange(&list->stop, 1);
        }
    }
    for (DWORD i = 0; i < count; i++)
        CloseHandle(threads[i]);
    if (cancelled || list->stop)
        snprintf(err, HY_ERR_MAX, "%s", cancelled ? "Cancelled" : list->err);
    return !cancelled && !list->stop;
}

/* ---- installing ---- */

static char *get_checked(const char *url, const char *sha1, size_t *len, char err[HY_ERR_MAX])
{
    char hex[41], *text = url && sha1 ? https_get(url, len, err) : NULL;
    if (!url || !sha1)
        snprintf(err, HY_ERR_MAX, "Mojang's version files have changed in a way Hydra does not understand");
    if (text && (!sha1_hex(text, *len, hex) || _stricmp(hex, sha1) != 0)) {
        snprintf(err, HY_ERR_MAX, "Checksum mismatch for %s", url);
        free(text);
        return NULL;
    }
    return text;
}

static char *get_description(const char *version, size_t *len, char err[HY_ERR_MAX])
{
    char *list = https_get(VERSION_LIST, len, err), *text = NULL;
    if (!list)
        return NULL;
    yyjson_doc *doc = yyjson_read(list, *len, 0);
    yyjson_val *entry, *found = NULL;
    size_t i, n;
    yyjson_arr_foreach(yyjson_obj_get(yyjson_doc_get_root(doc), "versions"), i, n, entry) {
        const char *id = jstr(entry, "id");
        if (id && strcmp(id, version) == 0)
            found = entry;
    }
    if (found)
        text = get_checked(jstr(found, "url"), jstr(found, "sha1"), len, err);
    else
        snprintf(err, HY_ERR_MAX, "There is no Minecraft %s. Check the version number.", version);
    yyjson_doc_free(doc);
    free(list);
    return text;
}

static bool safe_path(const char *path)
{
    return path && *path && *path != '/' && !strstr(path, "..") && !strpbrk(path, ":\\");
}

/* The game itself and its libraries. */
static bool list_code(FetchList *list, yyjson_val *info, const char *version, const char *root, const char *prism)
{
    yyjson_val *client = yyjson_obj_get(yyjson_obj_get(info, "downloads"), "client"), *lib, *files[2];
    const char *mc = minecraft_home(), *url = jstr(client, "url");
    size_t i, n;
    if (!url || !add_fetch(list, str_format("%s\\versions\\%s\\%s.jar", root, version, version), str_dup(url),
                           str_format("%s\\versions\\%s\\%s.jar", mc, version, version),
                           str_format("%s\\libraries\\com\\mojang\\minecraft\\%s\\minecraft-%s-client.jar", prism, version, version),
                           jstr(client, "sha1"), yyjson_get_sint(yyjson_obj_get(client, "size"))))
        return false;
    yyjson_arr_foreach(yyjson_obj_get(info, "libraries"), i, n, lib) {
        int count = library_files(lib, files);
        for (int f = 0; f < count; f++) {
            const char *path = jstr(files[f], "path");
            url = jstr(files[f], "url");
            if (!safe_path(path) || !url
                || !add_fetch(list, str_format("%s/libraries/%s", root, path), str_dup(url),
                              str_format("%s/libraries/%s", mc, path), str_format("%s/libraries/%s", prism, path),
                              jstr(files[f], "sha1"), yyjson_get_sint(yyjson_obj_get(files[f], "size"))))
                return false;
        }
    }
    return true;
}

/* Sounds, languages and the like, stored by checksum and shared between versions. */
static bool list_assets(FetchList *list, yyjson_val *index, const char *root, const char *prism)
{
    yyjson_val *name, *object;
    size_t i, n;
    yyjson_obj_foreach(yyjson_obj_get(index, "objects"), i, n, name, object) {
        const char *hash = jstr(object, "hash");
        if (!hash || strlen(hash) != 40 || strspn(hash, "0123456789abcdef") != 40)
            return false;
        add_fetch(list, str_format("%s\\assets\\objects\\%.2s\\%s", root, hash, hash),
                  str_format(ASSET_HOST "/%.2s/%s", hash, hash),
                  str_format("%s\\assets\\objects\\%.2s\\%s", minecraft_home(), hash, hash),
                  str_format("%s\\assets\\objects\\%.2s\\%s", prism, hash, hash),
                  hash, yyjson_get_sint(yyjson_obj_get(object, "size")));
    }
    return list->count > 0;
}

static bool install(const char *version, const char *root, bool (*progress)(void *, const char *), void *ctx,
                    char err[HY_ERR_MAX])
{
    FetchList list = {.lock = SRWLOCK_INIT};
    size_t len = 0, index_len = 0;
    yyjson_doc *index_doc = NULL;
    char *prism = prism_home(), *index = NULL, *text = get_description(version, &len, err);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    yyjson_val *info = yyjson_doc_get_root(doc), *assets = yyjson_obj_get(info, "assetIndex");
    const char *id = jstr(assets, "id");
    bool ok = false;
    if (!text)
        goto done;
    index = get_checked(jstr(assets, "url"), jstr(assets, "sha1"), &index_len, err);
    if (!index)
        goto done;
    index_doc = yyjson_read(index, index_len, 0);
    if (!safe_path(id) || strchr(id, '/') || !list_code(&list, info, version, root, prism)
        || !list_assets(&list, yyjson_doc_get_root(index_doc), root, prism)) {
        snprintf(err, HY_ERR_MAX, "Mojang's files for %s have changed in a way Hydra does not understand", version);
        goto done;
    }
    if (!fetch_all(&list, version, progress, ctx, err))
        goto done;
    /* Last, because the description marks the version as complete. */
    char *index_path = str_format("%s\\assets\\indexes\\%s.json", root, id);
    char *path = str_format("%s\\versions\\%s\\%s.json", root, version, version);
    ok = file_write(index_path, index, index_len) && file_write(path, text, len);
    if (!ok)
        snprintf(err, HY_ERR_MAX, "Could not write %s", path);
    free(path);
    free(index_path);
done:
    free_fetches(&list);
    yyjson_doc_free(index_doc);
    yyjson_doc_free(doc);
    free(index);
    free(text);
    free(prism);
    return ok;
}

bool install_game(const char *version, bool (*progress)(void *ctx, const char *text), void *ctx,
                  GameFiles *out, char err[HY_ERR_MAX])
{
    out->root = str_dup(minecraft_home());
    out->info = load_complete(out->root, version);
    if (out->info)
        return true;
    free(out->root);
    out->root = str_format("%s\\minecraft", hydra_home());
    out->info = load_complete(out->root, version);
    if (!out->info && install(version, out->root, progress, ctx, err)) {
        out->info = load_complete(out->root, version);
        if (!out->info)
            snprintf(err, HY_ERR_MAX, "Minecraft %s is still incomplete after downloading it", version);
    }
    if (out->info)
        return true;
    free(out->root);
    out->root = NULL;
    return false;
}
