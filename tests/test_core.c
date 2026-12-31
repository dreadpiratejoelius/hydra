#include "game.h"
#include "install.h"
#include "instance.h"
#include "options.h"
#include "settings.h"
#include "update.h"

#include <windows.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(g_failed++, printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x)))

static void test_argument_quoting(void)
{
    static const char *const args[] = {"plain", "", "two words", "C:\\dir with space\\", "say \"hi\"",
                                       "a\\\\\"b", " leading and trailing ", "tail\\"};
    StrBuf cmd = {0};
    int count = 0;
    sb_append_arg(&cmd, "x.exe");
    for (size_t i = 0; i < sizeof args / sizeof *args; i++)
        sb_append_arg(&cmd, args[i]);
    wchar_t *w = to_wide(cmd.data), **parsed = CommandLineToArgvW(w, &count);
    CHECK(count == (int)(sizeof args / sizeof *args) + 1);
    for (int i = 1; parsed && i < count; i++) {
        char *back = from_wide(parsed[i]);
        CHECK(strcmp(back, args[i - 1]) == 0);
        free(back);
    }
    LocalFree(parsed);
    free(w);
    sb_free(&cmd);
}

static void test_strings_and_hashes(void)
{
    char hex[41], sha256[65], uuid[37];
    char *s = str_replace("${a}/x/${a}", "${a}", "${a}b");
    CHECK(strcmp(s, "${a}b/x/${a}b") == 0);
    free(s);
    CHECK(sha1_hex("abc", 3, hex) && strcmp(hex, "a9993e364706816aba3e25717850c26c9cd0d89d") == 0);
    CHECK(sha256_hex("abc", 3, sha256)
          && strcmp(sha256, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    CHECK(offline_uuid("Notch", uuid) && strcmp(uuid, "b50ad385-829d-3141-a216-7e7d7539ba7f") == 0);
}

static bool parses(const char *tag, const char *file, const char *host, const char *digest, const char *current, Update *u)
{
    char *json = str_format("{\"tag_name\":\"%s\",\"assets\":[{\"name\":\"notes.txt\"},{\"name\":\"%s\","
                            "\"browser_download_url\":\"https://%s/" HYDRA_REPOSITORY "/releases/download/x/y.exe\","
                            "\"digest\":\"%s\"}]}", tag, file, host, digest);
    bool ok = update_parse(json, strlen(json), current, u);
    free(json);
    return ok;
}

static void test_update(void)
{
    static const char hash[] = "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    static const char setup[] = "HydraSetup-0.10.0.exe", host[] = "github.com";
    Update u = {0};
    CHECK(parses("v0.10.0", setup, host, hash, "0.9.9", &u) && strcmp(u.version, "0.10.0") == 0
          && strcmp(u.sha256, hash + 7) == 0);
    CHECK(!parses("v0.10.0", setup, host, hash, "0.10.0", &u) && !parses("v0.10.0", setup, host, hash, "1.0.0", &u));
    CHECK(!parses("v0.10.0", "other.exe", host, hash, "0.9.9", &u));
    CHECK(!parses("v0.10.0", setup, "github.com.example.org", hash, "0.9.9", &u));
    CHECK(!parses("v0.10.0", setup, host, "sha256:1234", "0.9.9", &u) && !parses("v0.10.0", setup, host, "", "0.9.9", &u));
    CHECK(!parses("v0.10.0/../x", setup, host, hash, "0.9.9", &u) && !parses("nightly", setup, host, hash, "0.9.9", &u));
    CHECK(!update_parse("<html>", 6, "0.1.0", &u) && !update_parse("{}", 2, "0.1.0", &u));
}

static void test_validation(void)
{
    CHECK(valid_instance_name("My alt-2"));
    CHECK(!valid_instance_name("") && !valid_instance_name("..") && !valid_instance_name("a/b"));
    CHECK(!valid_instance_name("NUL") && !valid_instance_name("com1") && !valid_instance_name("trail "));
    CHECK(valid_username("Player_1") && !valid_username("ab") && !valid_username("has space"));
    CHECK(valid_version("26.4.1") && !valid_version("..\\x") && !valid_version("26..3"));
    CHECK(valid_server("localhost:25565") && !valid_server("a b") && !valid_server("--demo"));
}

static int count_files(const char *json, const char *first)
{
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *files[2];
    int n = library_files(yyjson_doc_get_root(doc), files);
    CHECK(n == 0 || strcmp(yyjson_get_str(yyjson_obj_get(files[0], "path")), first) == 0);
    yyjson_doc_free(doc);
    return n;
}

static void test_library_files(void)
{
    CHECK(count_files("{\"name\":\"a:b:1\",\"downloads\":{\"artifact\":{\"path\":\"b.jar\"}}}", "b.jar") == 1);
    CHECK(count_files("{\"name\":\"a:b:1\",\"natives\":{\"windows\":\"w\"},\"downloads\":{\"artifact\":{\"path\":\"b.jar\"},"
                      "\"classifiers\":{\"w\":{\"path\":\"n.jar\"},\"l\":{\"path\":\"l.jar\"}}}}", "n.jar") == 2);
    CHECK(count_files("{\"name\":\"a:b:1\",\"rules\":[{\"action\":\"allow\",\"os\":{\"name\":\"osx\"}}],"
                      "\"downloads\":{\"artifact\":{\"path\":\"b.jar\"}}}", "") == 0);
}

static void test_settings(void)
{
    char *path = str_format("%s\\settings.json", hydra_home());
    Settings s = {.grid = true, .picture_seconds = 90};
    CHECK(settings_save(&s));
    s = settings_load();
    CHECK(s.grid && s.picture_seconds == 90);
    CHECK(file_write(path, "{\"picture_seconds\": 1}", 22));
    s = settings_load();
    CHECK(!s.grid && s.picture_seconds == 30);
    CHECK(valid_picture_seconds(0) && valid_picture_seconds(5) && !valid_picture_seconds(4) && !valid_picture_seconds(-5)
          && !valid_picture_seconds(3601));
    free(path);
}

static void test_loopback(void)
{
    CHECK(is_loopback_server("localhost") && is_loopback_server("LOCALHOST:1"));
    CHECK(is_loopback_server("127.0.0.1:25565") && is_loopback_server("127.8.9.1"));
    CHECK(is_loopback_server("[::1]") && is_loopback_server("[::1]:25565"));
    CHECK(!is_loopback_server("127.0.0.1.example.com") && !is_loopback_server("localhost.example.com"));
    CHECK(!is_loopback_server("10.0.0.1") && !is_loopback_server("[::1]x") && !is_loopback_server("127.1"));
}

static void test_files(void)
{
    char *path = str_format("%s\\t\\deep\\file.txt", hydra_home()), *data;
    size_t len = 0;
    CHECK(file_write(path, "abc", 3) && file_write(path, "abcd", 4));
    data = file_read(path, &len);
    CHECK(data && len == 4 && strcmp(data, "abcd") == 0);
    CHECK(file_sha1_matches(path, "81FE8BFE87576C3ECB22426F8E57847382917ACF"));
    CHECK(!file_sha1_matches(path, "a9993e364706816aba3e25717850c26c9cd0d89d"));
    free(data);
    free(path);
}

static void test_java_version(void)
{
    static const char release[] = "IMPLEMENTOR=\"x\"\nJAVA_RUNTIME_VERSION=\"21.0.1+2\"\nJAVA_VERSION=\"25.0.3\"\n";
    char *home = str_format("%s\\jdk", hydra_home()), *path = str_format("%s\\release", home);
    CHECK(file_write(path, release, sizeof release - 1) && java_major_version(home) == 25);
    CHECK(java_major_version("Z:\\missing") == 0);
    free(path);
    free(home);
}

static void test_low_graphics(void)
{
    static const char original[] = "version:5023\nrenderDistance:12\nmaxFps:120\nparticles:0\nlang:en_us";
    char *dir = str_format("%s\\options", hydra_home()), *path = str_format("%s\\options.txt", dir);
    char err[HY_ERR_MAX], *text;
    CHECK(file_write(path, original, sizeof original - 1));
    CHECK(options_set_low_graphics(dir, false, VERSION(26, 3, 0), err)); /* nothing to undo */
    CHECK(options_set_low_graphics(dir, true, VERSION(26, 3, 0), err));
    text = file_read(path, NULL);
    CHECK(text && strstr(text, "\nrenderDistance:4\n") && strstr(text, "\nmaxFps:30\n") && strstr(text, "\nao:false\n"));
    CHECK(text && strstr(text, "version:5023\n") == text && strstr(text, "\nlang:en_us\n"));
    char *tweaked = str_replace(text ? text : "", "renderDistance:4", "renderDistance:7");
    char *changed = str_replace(tweaked, "lang:en_us", "lang:nb_no");
    CHECK(file_write(path, changed, strlen(changed)) && options_set_low_graphics(dir, true, VERSION(26, 3, 0), err));
    free(text);
    text = file_read(path, NULL);
    CHECK(text && strcmp(text, changed) == 0); /* a second start keeps the player's own tweaks */
    free(text);
    CHECK(options_set_low_graphics(dir, false, VERSION(26, 3, 0), err));
    text = file_read(path, NULL);
    CHECK(text && strcmp(text, "version:5023\nrenderDistance:12\nmaxFps:120\nparticles:0\nlang:nb_no\n") == 0);
    free(text);
    CHECK(file_write(path, original, sizeof original - 1) && options_set_low_graphics(dir, true, VERSION(1, 18, 2), err));
    text = file_read(path, NULL);
    CHECK(text && strstr(text, "\nao:0\n") && strstr(text, "\nrenderClouds:false\n"));
    free(text);
    free(changed);
    free(tweaked);
    free(path);
    free(dir);
}

static void test_vulkan(void)
{
    char *dir = str_format("%s\\vulkan", hydra_home()), *path = str_format("%s\\options.txt", dir);
    char err[HY_ERR_MAX], *text;
    CHECK(file_write(path, "maxFps:60\npreferredGraphicsBackend:\"opengl\"\nao:true\n", 52));
    CHECK(options_set_vulkan(dir, false, err)); /* an explicit choice of OpenGL stays */
    text = file_read(path, NULL);
    CHECK(text && strstr(text, "\npreferredGraphicsBackend:\"opengl\"\n"));
    free(text);
    CHECK(options_set_vulkan(dir, true, err) && options_set_vulkan(dir, true, err));
    text = file_read(path, NULL);
    CHECK(text && strcmp(text, "maxFps:60\npreferredGraphicsBackend:\"vulkan\"\nao:true\n") == 0);
    free(text);
    CHECK(options_set_vulkan(dir, false, err));
    text = file_read(path, NULL);
    CHECK(text && strcmp(text, "maxFps:60\npreferredGraphicsBackend:\"default\"\nao:true\n") == 0);
    free(text);
    free(path);
    free(dir);
}

static void test_versions(void)
{
    CHECK(version_number("1.21.11") == VERSION(1, 21, 11) && version_number("26.3") == VERSION(26, 3, 0));
    CHECK(version_number("1.9") < version_number("1.14") && version_number("1.21.11") < version_number("26.1"));
    CHECK(!version_number("26.4-snapshot-5") && !version_number("1.21.") && !version_number("23w14a") && !version_number(""));
    CHECK(strcmp(mod_for_version("1.14"), "legacy") == 0 && strcmp(mod_for_version("1.21.11"), "legacy") == 0);
    CHECK(strcmp(mod_for_version("26.1.2"), "26.1") == 0 && strcmp(mod_for_version("26.2"), "26.2") == 0);
    CHECK(strcmp(mod_for_version("26.3"), "26.3") == 0 && strcmp(mod_for_version("26.4.1"), "26.3") == 0);
    CHECK(!mod_for_version("26.5"));
    CHECK(!mod_for_version("1.13.2") && !mod_for_version("1.21.12") && !mod_for_version("1.8.9"));

    char *home = str_format("%s\\java8", hydra_home()), *release = str_format("%s\\release", home);
    CHECK(file_write(release, "JAVA_VERSION=\"1.8.0_51\"\n", 24) && java_major_version(home) == 8);
    CHECK(file_write(release, "JAVA_VERSION=\"21.0.7\"\n", 22) && java_major_version(home) == 21);
    free(release);
    free(home);
}

static void test_prism(void)
{
    char *home = str_format("%s\\prism", hydra_home()), *path, err[HY_ERR_MAX], name[17], *token = NULL;
    static const char *const files[][2] = {
        {"accounts.json", "{\"accounts\":["
            "{\"type\":\"MSA\",\"active\":true,\"entitlement\":{\"ownsMinecraft\":true},\"ygg\":{\"token\":\"good\",\"exp\":99999999999},\"profile\":{\"name\":\"Current\",\"id\":\"0123456789abcdef0123456789abcdef\"}},"
            "{\"type\":\"MSA\",\"entitlement\":{\"ownsMinecraft\":true},\"ygg\":{\"token\":\"old\",\"exp\":1000},\"profile\":{\"name\":\"Stale\",\"id\":\"1123456789abcdef0123456789abcdef\"}},"
            "{\"type\":\"MSA\",\"entitlement\":{\"ownsMinecraft\":false},\"ygg\":{\"token\":\"x\",\"exp\":99999999999},\"profile\":{\"name\":\"NoGame\",\"id\":\"2123456789abcdef0123456789abcdef\"}},"
            "{\"type\":\"Offline\",\"profile\":{\"name\":\"Off\",\"id\":\"3123456789abcdef0123456789abcdef\"}}]}"},
        {"instances\\My [Pack]!\\mmc-pack.json", "{\"components\":[{\"uid\":\"net.minecraft\",\"version\":\"26.3\"},{\"uid\":\"net.fabricmc.fabric-loader\"}]}"},
        {"instances\\My [Pack]!\\instance.cfg", "[General]\nOverrideMemory=true\nMaxMemAlloc=6144\n"},
        {"instances\\My [Pack]!\\minecraft\\mods\\a.jar", "jar"},
        {"instances\\My [Pack]!\\minecraft\\logs\\latest.log", "log"},
        {"instances\\My [Pack]!\\minecraft\\config\\logs\\keep.txt", "keep"},
        {"instances\\Forged\\mmc-pack.json", "{\"components\":[{\"uid\":\"net.minecraft\",\"version\":\"26.3\"},{\"uid\":\"net.minecraftforge\"}]}"}};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        path = str_format("%s\\%s", home, files[i][0]);
        CHECK(file_write(path, files[i][1], strlen(files[i][1])));
        free(path);
    }
    wchar_t *whome = to_wide(home);
    SetEnvironmentVariableW(L"HYDRA_PRISM", whome);
    free(whome);

    PrismAccount a[8];
    CHECK(prism_accounts(a, 8) == 2 && a[0].active && !a[0].expired && a[1].expired);
    CHECK(prism_login(a[0].uuid, name, &token, err) && strcmp(name, "Current") == 0 && strcmp(token, "good") == 0);
    secret_free(token);
    CHECK(!prism_login(a[1].uuid, name, &token, err) && !token && strstr(err, "expired"));
    CHECK(!prism_login("2123456789abcdef0123456789abcdef", name, &token, err) && !token);

    static PrismInstance in[8];
    int n = prism_instances(in, 8), pack = n == 2 && in[0].unsupported ? 1 : 0;
    CHECK(n == 2 && !in[pack].unsupported && in[!pack].unsupported);
    InstanceConfig c;
    config_from_prism(&in[pack], &c);
    CHECK(strcmp(c.name, "My Pack") == 0 && c.max_heap_mb == 2048 && !config_problem(&c));
    char *to = str_format("%s\\copied", home);
    CopyProgress p = {0};
    CHECK(prism_copy(&in[pack], to, &p, err) && p.files == 2 && p.skipped == 0);
    path = str_format("%s\\config\\logs\\keep.txt", to);
    CHECK(file_exists(path));
    free(path);
    path = str_format("%s\\logs", to);
    CHECK(!file_exists(path));
    free(path);
    free(to);
    free(home);
}

static void test_instances(void)
{
    char err[HY_ERR_MAX] = "", name[49];
    snprintf(name, sizeof name, "test %lu", GetCurrentProcessId());
    InstanceConfig c = {.version = "26.3", .username = "Tester", .server = "localhost", .max_heap_mb = 1024};
    snprintf(c.name, sizeof c.name, "%s", name);
    Instance *in = instance_create(&c, err);
    CHECK(in && instance_find(name) == in);
    CHECK(!instance_create(&c, err));
    snprintf(c.server, sizeof c.server, "play.example.com");
    CHECK(in && !instance_update(in, &c, err) && strstr(err, "Offline accounts"));
    snprintf(c.account, sizeof c.account, "0123456789abcdef0123456789abcdef");
    CHECK(in && instance_update(in, &c, err)); /* a linked account may join any server */
    c.server[0] = c.account[0] = '\0';
    CHECK(in && instance_update(in, &c, err) && *instance_config(in)->server == '\0');
    CHECK(in && !instance_running(in) && instance_status(in).state == ST_STOPPED);
}

int main(void)
{
    instances_init();
    test_argument_quoting();
    test_strings_and_hashes();
    test_update();
    test_validation();
    test_library_files();
    test_settings();
    test_loopback();
    test_files();
    test_java_version();
    test_low_graphics();
    test_vulkan();
    test_versions();
    test_prism();
    test_instances();
    printf(g_failed ? "%d checks failed\n" : "all checks passed\n", g_failed);
    return g_failed != 0;
}
