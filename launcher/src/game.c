#include "game.h"

#include <yyjson.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- locations ---- */

static char *resolve_home(const char *override_var, const char *leaf)
{
    char *path = env_get(override_var);
    if (path)
        return path;
    char *appdata = env_get("APPDATA");
    path = str_format("%s\\%s", appdata ? appdata : ".", leaf);
    free(appdata);
    return path;
}

/* First called from main before any thread starts, so the caches need no lock. */
const char *hydra_home(void)
{
    static char *path;
    if (!path)
        path = resolve_home("HYDRA_HOME", "Hydra");
    return path;
}

const char *minecraft_home(void)
{
    static char *path;
    if (!path)
        path = resolve_home("HYDRA_MINECRAFT", ".minecraft");
    return path;
}

/* ---- validation ---- */

static bool all_chars(const char *s, size_t min, size_t max, const char *extra)
{
    size_t n = strlen(s);
    if (n < min || n > max)
        return false;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && !strchr(extra, *s))
            return false;
    return true;
}

bool valid_instance_name(const char *s)
{
    static const char *const reserved[] = {"con", "prn", "aux", "nul"};
    if (!all_chars(s, 1, 48, " _-") || *s == ' ' || s[strlen(s) - 1] == ' ')
        return false;
    for (size_t i = 0; i < sizeof reserved / sizeof *reserved; i++)
        if (_stricmp(s, reserved[i]) == 0)
            return false;
    return !(strlen(s) == 4 && isdigit((unsigned char)s[3])
             && (_strnicmp(s, "com", 3) == 0 || _strnicmp(s, "lpt", 3) == 0));
}

bool valid_username(const char *s) { return all_chars(s, 3, 16, "_"); }
bool valid_account_id(const char *s) { return strlen(s) == 32 && strspn(s, "0123456789abcdef") == 32; }
bool valid_version(const char *s) { return all_chars(s, 1, 31, ".-_") && !strstr(s, ".."); }
bool valid_server(const char *s) { return all_chars(s, 1, 255, ".-:[]") && *s != '-'; }

bool is_loopback_server(const char *s)
{
    char host[256];
    if (*s == '[')
        return strncmp(s, "[::1]", 5) == 0 && (s[5] == '\0' || s[5] == ':');
    snprintf(host, sizeof host, "%s", s);
    char *colon = strchr(host, ':');
    if (colon)
        *colon = '\0';
    if (_stricmp(host, "localhost") == 0)
        return true;
    unsigned a, b, c, d;
    char tail;
    return sscanf(host, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) == 4
        && a == 127 && b < 256 && c < 256 && d < 256;
}

/* ---- version files ---- */

static const char *jstr(yyjson_val *obj, const char *key)
{
    return yyjson_get_str(yyjson_obj_get(obj, key));
}

/* Mojang's rule format: the last matching rule wins, and no match means no. */
static bool rules_allow(yyjson_val *rules, bool has_server)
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

static yyjson_doc *load_version(const char *version, char err[HY_ERR_MAX])
{
    size_t len = 0;
    char *path = str_format("%s\\versions\\%s\\%s.json", minecraft_home(), version, version);
    char *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    if (!doc)
        snprintf(err, HY_ERR_MAX, "Minecraft %s is not installed. Run it once in the official launcher.", version);
    free(text);
    free(path);
    return doc;
}

static yyjson_doc *load_fabric(const char *version, char err[HY_ERR_MAX])
{
    size_t len = 0;
    char *path = str_format("%s\\fabric\\%s-%s.json", hydra_home(), FABRIC_LOADER_VERSION, version);
    char *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    if (!doc) {
        free(text);
        char *url = str_format("https://meta.fabricmc.net/v2/versions/loader/%s/%s/profile/json",
                               version, FABRIC_LOADER_VERSION);
        text = https_get(url, &len, err);
        doc = text ? yyjson_read(text, len, 0) : NULL;
        if (doc && !yyjson_is_arr(yyjson_obj_get(yyjson_doc_get_root(doc), "libraries"))) {
            yyjson_doc_free(doc);
            doc = NULL;
        }
        if (doc)
            file_write(path, text, len);
        else if (text)
            snprintf(err, HY_ERR_MAX, "Fabric returned an unreadable profile for %s", version);
        free(url);
    }
    free(text);
    free(path);
    return doc;
}

/* "group:artifact:version[:classifier]" -> "group:artifact[:classifier]", so versions can be compared. */
static void library_key(const char *name, char *out, size_t size)
{
    const char *a = strchr(name, ':'), *v = a ? strchr(a + 1, ':') : NULL, *c = v ? strchr(v + 1, ':') : NULL;
    int head = v ? (int)(v - name) : (int)strlen(name);
    snprintf(out, size, "%.*s%s", head, name, c ? c : "");
}

/* "group:artifact:version" -> "gr/oup/artifact/version/artifact-version.jar" */
static char *maven_path(const char *name)
{
    char group[128], artifact[128], version[64];
    if (sscanf(name, "%127[^:]:%127[^:]:%63[^:]", group, artifact, version) != 3
        || strstr(name, "..") || strpbrk(name, "/\\"))
        return NULL;
    for (char *p = group; *p; p++)
        if (*p == '.')
            *p = '/';
    return str_format("%s/%s/%s/%s-%s.jar", group, artifact, version, artifact, version);
}

static bool add_fabric_library(StrBuf *cp, yyjson_val *lib, char err[HY_ERR_MAX])
{
    const char *name = jstr(lib, "name"), *base = jstr(lib, "url"), *sha1 = jstr(lib, "sha1");
    char *rel = name ? maven_path(name) : NULL;
    if (!rel || !base) {
        snprintf(err, HY_ERR_MAX, "Unexpected library in the Fabric profile: %s", name ? name : "(unnamed)");
        free(rel);
        return false;
    }
    char *url = str_format("%s%s", base, rel);
    char *path = str_format("%s/libraries/%s", hydra_home(), rel);
    char *sum_path = str_format("%s.sha1", path), *sum = NULL;
    bool ok = true;
    if (!sha1) { /* The loader itself is listed without a hash; Maven publishes it alongside. */
        sum = file_read(sum_path, NULL);
        if (!sum) {
            char *sum_url = str_format("%s.sha1", url);
            size_t len = 0;
            sum = https_get(sum_url, &len, err);
            ok = sum && len >= 40;
            if (ok) {
                sum[40] = '\0';
                file_write(sum_path, sum, 40);
            }
            free(sum_url);
        }
        sha1 = sum;
    }
    ok = ok && https_download(url, path, sha1, err);
    if (ok) {
        sb_append(cp, cp->len ? ";" : "");
        sb_append(cp, path);
    }
    free(sum);
    free(sum_path);
    free(path);
    free(url);
    free(rel);
    return ok;
}

static char *game_jar(const char *version)
{
    return str_format("%s/versions/%s/%s.jar", minecraft_home(), version, version);
}

/* The libraries only. The game jar must stay off Java's own class path: its 10 MB of signature data makes Java hang
 * when AutoCreateSharedArchive is on. Fabric is told where it is instead. */
static char *build_classpath(const char *version, yyjson_val *game, yyjson_val *fabric, char err[HY_ERR_MAX])
{
    StrBuf cp = {0};
    size_t i, n, j, m;
    yyjson_val *lib, *fab;
    yyjson_val *fabric_libs = yyjson_obj_get(fabric, "libraries");
    yyjson_arr_foreach(fabric_libs, i, n, lib) {
        if (!add_fabric_library(&cp, lib, err))
            goto fail;
    }
    yyjson_arr_foreach(yyjson_obj_get(game, "libraries"), i, n, lib) {
        const char *name = jstr(lib, "name");
        const char *rel = jstr(yyjson_obj_get(yyjson_obj_get(lib, "downloads"), "artifact"), "path");
        if (!name || !rel || !rules_allow(yyjson_obj_get(lib, "rules"), false))
            continue;
        char key[256], other[256];
        bool replaced = false;
        library_key(name, key, sizeof key);
        yyjson_arr_foreach(fabric_libs, j, m, fab) {
            const char *fab_name = jstr(fab, "name");
            library_key(fab_name ? fab_name : "", other, sizeof other);
            replaced = replaced || strcmp(key, other) == 0;
        }
        if (replaced)
            continue;
        char *path = str_format("%s/libraries/%s", minecraft_home(), rel);
        bool found = file_exists(path);
        if (found) {
            sb_append(&cp, ";");
            sb_append(&cp, path);
        } else {
            snprintf(err, HY_ERR_MAX, "Missing game file %s. Run %s once in the official launcher.", rel, version);
        }
        free(path);
        if (!found)
            goto fail;
    }
    char *jar = game_jar(version);
    bool have_jar = file_exists(jar);
    free(jar);
    if (!have_jar) {
        snprintf(err, HY_ERR_MAX, "The Minecraft %s jar is missing. Run it once in the official launcher.", version);
        goto fail;
    }
    return cp.data;
fail:
    sb_free(&cp);
    return NULL;
}

char *game_classpath(const char *version, char err[HY_ERR_MAX])
{
    yyjson_doc *game = load_version(version, err);
    yyjson_doc *fabric = game ? load_fabric(version, err) : NULL;
    char *cp = fabric ? build_classpath(version, yyjson_doc_get_root(game), yyjson_doc_get_root(fabric), err) : NULL;
    yyjson_doc_free(fabric);
    yyjson_doc_free(game);
    if (cp) { /* for the compiler, which has no such problem */
        char *jar = game_jar(version), *full = str_format("%s;%s", cp, jar);
        free(jar);
        free(cp);
        cp = full;
    }
    return cp;
}

/* ---- command line ---- */

typedef struct {
    const char *key, *value;
} Var;

static void add_expanded(StrBuf *cmd, const char *arg, const Var *vars)
{
    char *s = str_dup(arg);
    for (; vars->key; vars++) {
        char *next = str_replace(s, vars->key, vars->value);
        free(s);
        s = next;
    }
    sb_append_arg(cmd, s);
    free(s);
}

static void add_arguments(StrBuf *cmd, yyjson_val *list, const Var *vars, bool has_server)
{
    size_t i, n, j, m;
    yyjson_val *item, *part;
    yyjson_arr_foreach(list, i, n, item) {
        if (yyjson_is_str(item)) {
            add_expanded(cmd, yyjson_get_str(item), vars);
            continue;
        }
        if (!rules_allow(yyjson_obj_get(item, "rules"), has_server))
            continue;
        yyjson_val *value = yyjson_obj_get(item, "value");
        if (yyjson_is_str(value))
            add_expanded(cmd, yyjson_get_str(value), vars);
        yyjson_arr_foreach(value, j, m, part) {
            if (yyjson_is_str(part))
                add_expanded(cmd, yyjson_get_str(part), vars);
        }
    }
}

int java_major_version(const char *home)
{
    char *path = str_format("%s\\release", home), *text = file_read(path, NULL);
    const char *v = text ? strstr(text, "JAVA_VERSION=\"") : NULL;
    int major = v ? atoi(v + strlen("JAVA_VERSION=\"")) : 0;
    free(text);
    free(path);
    return major;
}

/* Downloads Mojang's own build of Java, file by file. An interrupted download resumes on the next start. */
static bool download_java(const char *component, const char *home, const LaunchSpec *spec, char err[HY_ERR_MAX])
{
    static const char index_url[] = "https://piston-meta.mojang.com/v1/products/java-runtime/"
                                    "2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json";
    size_t len = 0, i, n;
    bool ok = false;
    yyjson_doc *index = NULL, *manifest = NULL;
    yyjson_val *name, *file;
    char *manifest_text = NULL, *text = https_get(index_url, &len, err), hex[41];
    if (!text)
        return false;
    index = yyjson_read(text, len, 0);
    yyjson_val *builds = yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(index), "windows-x64"), component);
    yyjson_val *entry = yyjson_obj_get(yyjson_arr_get_first(builds), "manifest");
    const char *url = jstr(entry, "url"), *sha1 = jstr(entry, "sha1");
    if (!url || !sha1) {
        snprintf(err, HY_ERR_MAX, "Mojang does not offer %s for this PC. Install Java 25 instead.", component);
        goto done;
    }
    manifest_text = https_get(url, &len, err);
    if (!manifest_text)
        goto done;
    if (!sha1_hex(manifest_text, len, hex) || _stricmp(hex, sha1) != 0) {
        snprintf(err, HY_ERR_MAX, "Checksum mismatch for %s", url);
        goto done;
    }
    manifest = yyjson_read(manifest_text, len, 0);
    yyjson_val *files = yyjson_obj_get(yyjson_doc_get_root(manifest), "files");
    size_t total = yyjson_obj_size(files);
    /* "release" marks a complete install, so it is written in a second pass. */
    for (int last = 0; total && last < 2; last++) {
        yyjson_obj_foreach(files, i, n, name, file) {
            const char *rel = yyjson_get_str(name);
            yyjson_val *raw = yyjson_obj_get(yyjson_obj_get(file, "downloads"), "raw");
            const char *file_url = jstr(raw, "url"), *file_sha1 = jstr(raw, "sha1");
            if (!file_url || !file_sha1 || (strcmp(rel, "release") == 0) != (last == 1))
                continue;
            if (strstr(rel, "..") || strpbrk(rel, ":\\") || *rel == '/') {
                snprintf(err, HY_ERR_MAX, "Unexpected file in the Java download: %s", rel);
                goto done;
            }
            char status[64];
            snprintf(status, sizeof status, "Downloading Java (%zu%%)", i * 100 / total);
            if (spec->progress && !spec->progress(spec->progress_ctx, status)) {
                snprintf(err, HY_ERR_MAX, "Cancelled");
                goto done;
            }
            char *path = str_format("%s/%s", home, rel);
            bool got = https_download(file_url, path, file_sha1, err);
            free(path);
            if (!got)
                goto done;
        }
    }
    ok = java_major_version(home) != 0;
    if (!ok)
        snprintf(err, HY_ERR_MAX, "The Java download is incomplete");
done:
    yyjson_doc_free(manifest);
    yyjson_doc_free(index);
    free(manifest_text);
    free(text);
    return ok;
}

/* Uses an installed Java of the version the game asks for, otherwise Hydra's own copy. */
static char *find_java(yyjson_val *game, const LaunchSpec *spec, char err[HY_ERR_MAX])
{
    static const char *const vars[] = {"HYDRA_JAVA_HOME", "JAVA_HOME"};
    yyjson_val *wanted = yyjson_obj_get(game, "javaVersion");
    int major = yyjson_get_int(yyjson_obj_get(wanted, "majorVersion"));
    const char *component = jstr(wanted, "component");
    if (!major || !component || strpbrk(component, "/\\:.")) {
        snprintf(err, HY_ERR_MAX, "The %s version files do not say which Java they need", spec->version);
        return NULL;
    }
    for (size_t i = 0; i < sizeof vars / sizeof *vars; i++) {
        char *home = env_get(vars[i]);
        if (home && java_major_version(home) == major) {
            char *exe = str_format("%s\\bin\\java.exe", home);
            free(home);
            return exe;
        }
        free(home);
    }
    char *home = str_format("%s\\runtime\\%s", hydra_home(), component), *exe = NULL;
    if (java_major_version(home) == major || download_java(component, home, spec, err))
        exe = str_format("%s\\bin\\java.exe", home);
    free(home);
    return exe;
}

char *game_command_line(const LaunchSpec *spec, char err[HY_ERR_MAX])
{
    char uuid[37];
    StrBuf cmd = {0};
    char *cp = NULL, *assets = NULL, *natives = NULL, *heap = NULL, *java = NULL;
    yyjson_doc *game_doc = load_version(spec->version, err);
    yyjson_doc *fabric_doc = game_doc ? load_fabric(spec->version, err) : NULL;
    if (!fabric_doc)
        goto done;
    yyjson_val *game = yyjson_doc_get_root(game_doc), *fabric = yyjson_doc_get_root(fabric_doc);
    const char *main_class = jstr(fabric, "mainClass");
    const char *asset_index = jstr(yyjson_obj_get(game, "assetIndex"), "id");
    if (!main_class || !asset_index || (!spec->uuid && !offline_uuid(spec->username, uuid))) {
        snprintf(err, HY_ERR_MAX, "The %s version files are incomplete", spec->version);
        goto done;
    }
    cp = build_classpath(spec->version, game, fabric, err);
    if (!cp)
        goto done;

    assets = str_format("%s\\assets", minecraft_home());
    natives = str_format("%s\\natives\\%s", hydra_home(), spec->version);
    heap = str_format("-Xmx%dM", spec->max_heap_mb);
    java = find_java(game, spec, err);
    if (!java)
        goto done;
    const Var vars[] = {
        {"${natives_directory}", natives},
        {"${launcher_name}", "Hydra"},
        {"${launcher_version}", "0.1"},
        {"${classpath}", cp},
        {"${auth_player_name}", spec->username},
        {"${version_name}", spec->version},
        {"${game_directory}", spec->game_dir},
        {"${assets_root}", assets},
        {"${assets_index_name}", asset_index},
        {"${auth_uuid}", spec->uuid ? spec->uuid : uuid},
        {"${auth_access_token}", spec->access_token ? spec->access_token : "0"},
        {"${clientid}", ""},
        {"${auth_xuid}", ""},
        {"${version_type}", "release"},
        {"${quickPlayMultiplayer}", spec->server},
        {NULL, NULL},
    };

    sb_append_arg(&cmd, java);
    /* Small and steady: one collector thread, and give freed memory back to Windows. */
    static const char *const tuning[] = {
        "-Xms64M", "-XX:+UseSerialGC", "-XX:MinHeapFreeRatio=10", "-XX:MaxHeapFreeRatio=25",
        "-XX:+UseCompactObjectHeaders", "-XX:+UseStringDeduplication", "-Dhydra.managed=true",
        "-Dstdout.encoding=UTF-8", "-Dstderr.encoding=UTF-8"};
    for (size_t i = 0; i < sizeof tuning / sizeof *tuning; i++)
        sb_append_arg(&cmd, tuning[i]);
    sb_append_arg(&cmd, heap);
    /* Java writes this file when the game exits and rebuilds it by itself if it does not fit any more. */
    char *cache = str_format("-XX:SharedArchiveFile=%s", spec->class_cache);
    sb_append_arg(&cmd, "-XX:+AutoCreateSharedArchive");
    sb_append_arg(&cmd, cache);
    sb_append_arg(&cmd, "-Xlog:cds*=off");
    sb_append_arg(&cmd, "-Xlog:aot*=off");
    free(cache);
    char *jar = game_jar(spec->version), *jar_arg = str_format("-Dfabric.gameJarPath=%s", jar);
    sb_append_arg(&cmd, jar_arg);
    free(jar_arg);
    free(jar);
    bool has_server = *spec->server != '\0';
    yyjson_val *fabric_args = yyjson_obj_get(fabric, "arguments"), *game_args = yyjson_obj_get(game, "arguments");
    add_arguments(&cmd, yyjson_obj_get(fabric_args, "jvm"), vars, has_server);
    add_arguments(&cmd, yyjson_obj_get(game_args, "jvm"), vars, has_server);
    sb_append_arg(&cmd, main_class);
    add_arguments(&cmd, yyjson_obj_get(game_args, "game"), vars, has_server);
    add_arguments(&cmd, yyjson_obj_get(fabric_args, "game"), vars, has_server);
done:
    free(java);
    free(heap);
    free(natives);
    free(assets);
    free(cp);
    yyjson_doc_free(fabric_doc);
    yyjson_doc_free(game_doc);
    return cmd.data;
}
