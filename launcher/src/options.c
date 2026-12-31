#include "options.h"

#include "game.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const LOW[][2] = {
    {"renderDistance", "4"},        {"simulationDistance", "5"},   {"maxFps", "30"},
    {"renderClouds", "\"false\""},  {"entityShadows", "false"},    {"ao", "false"},
    {"cutoutLeaves", "false"},      {"particles", "2"},            {"mipmapLevels", "0"},
    {"maxAnisotropyBit", "1"},      {"biomeBlendRadius", "0"},     {"entityDistanceScaling", "0.5"},
    {"weatherRadius", "3"},         {"chunkSectionFadeInTime", "0.0"}, {"vignette", "false"},
    {"menuBackgroundBlurriness", "0"}, {"improvedTransparency", "false"},
    {"graphicsMode", "0"},          {"fancyGraphics", "false"},    {"graphicsPreset", "\"custom\""},
};
#define LOW_COUNT (sizeof LOW / sizeof *LOW)

/* Two settings used to be written another way. The game ignores settings it does not know. */
static const char *low_value(size_t i, int version)
{
    if (version && version < VERSION(1, 19, 0) && strcmp(LOW[i][0], "renderClouds") == 0)
        return "false";
    if (version && version < VERSION(1, 19, 4) && strcmp(LOW[i][0], "ao") == 0)
        return "0";
    return LOW[i][1];
}

/* Finds "key:" at the start of a line. Returns the line and its length without the line ending. */
static const char *find_line(const char *text, const char *key, size_t *len)
{
    size_t n = strlen(key);
    for (const char *line = text; *line;) {
        size_t line_len = strcspn(line, "\r\n");
        if (line_len > n && strncmp(line, key, n) == 0 && line[n] == ':') {
            *len = line_len;
            return line;
        }
        line += line_len;
        line += strspn(line, "\r\n");
    }
    return NULL;
}

/* Replaces, adds or (with a NULL value) removes one setting. Takes ownership of text. */
static char *set_line(char *text, const char *key, const char *value)
{
    size_t len = 0;
    const char *old = find_line(text, key, &len);
    size_t head = old ? (size_t)(old - text) : strlen(text);
    StrBuf sb = {0};
    sb_append_n(&sb, text, head);
    if (value) {
        if (sb.len && sb.data[sb.len - 1] != '\n')
            sb_append(&sb, "\n");
        sb_append(&sb, key);
        sb_append(&sb, ":");
        sb_append(&sb, value);
        if (!old)
            sb_append(&sb, "\n");
    }
    if (old) {
        const char *rest = old + len;
        if (!value) /* take the line ending with it */
            rest += (*rest == '\r') + (rest[*rest == '\r'] == '\n');
        sb_append(&sb, rest);
    }
    free(text);
    return sb.data;
}

bool options_set_low_graphics(const char *game_dir, bool on, int version, char err[HY_ERR_MAX])
{
    char *path = str_format("%s\\options.txt", game_dir);
    char *saved_path = str_format("%s\\hydra-saved-options.txt", game_dir);
    char *saved = file_read(saved_path, NULL), *text = NULL;
    bool ok = true;
    if (on == (saved != NULL))
        goto done; /* already as wanted */

    text = file_read(path, NULL);
    if (!text)
        text = str_dup("");
    if (on) {
        StrBuf keep = {0};
        sb_append(&keep, "# Settings to restore when low graphics is switched off in Hydra\n");
        for (size_t i = 0; i < LOW_COUNT; i++) {
            size_t len = 0;
            const char *line = find_line(text, LOW[i][0], &len);
            if (line) {
                sb_append_n(&keep, line, len);
                sb_append(&keep, "\n");
            }
        }
        ok = file_write(saved_path, keep.data, keep.len);
        sb_free(&keep);
        for (size_t i = 0; ok && i < LOW_COUNT; i++)
            text = set_line(text, LOW[i][0], low_value(i, version));
        ok = ok && file_write(path, text, strlen(text));
    } else {
        for (size_t i = 0; i < LOW_COUNT; i++) {
            size_t len = 0, key = strlen(LOW[i][0]) + 1;
            const char *line = find_line(saved, LOW[i][0], &len);
            char *value = line ? str_format("%.*s", (int)(len - key), line + key) : NULL;
            text = set_line(text, LOW[i][0], value);
            free(value);
        }
        ok = file_write(path, text, strlen(text));
        if (ok) {
            wchar_t *w = to_wide(saved_path);
            ok = DeleteFileW(w);
            free(w);
        }
    }
    if (!ok)
        snprintf(err, HY_ERR_MAX, "Could not change the graphics settings in %s", path);
done:
    free(text);
    free(saved);
    free(saved_path);
    free(path);
    return ok;
}

bool options_set_vulkan(const char *game_dir, bool on, char err[HY_ERR_MAX])
{
    static const char key[] = "preferredGraphicsBackend", vulkan[] = "preferredGraphicsBackend:\"vulkan\"";
    char *path = str_format("%s\\options.txt", game_dir), *text = file_read(path, NULL);
    if (!text)
        text = str_dup("");
    size_t len = 0;
    const char *line = find_line(text, key, &len);
    bool is_on = line && len == sizeof vulkan - 1 && strncmp(line, vulkan, len) == 0, ok = true;
    if (is_on != on) {
        text = set_line(text, key, on ? "\"vulkan\"" : "\"default\"");
        ok = file_write(path, text, strlen(text));
        if (!ok)
            snprintf(err, HY_ERR_MAX, "Could not change the graphics settings in %s", path);
    }
    free(text);
    free(path);
    return ok;
}
