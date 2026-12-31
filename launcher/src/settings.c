#include "settings.h"
#include "game.h"

#include <yyjson.h>

#include <stdlib.h>
#include <string.h>

bool valid_picture_seconds(int seconds)
{
    return seconds == 0 || (seconds >= PICTURE_SECONDS_MIN && seconds <= PICTURE_SECONDS_MAX);
}

static char *settings_path(void) { return str_format("%s\\settings.json", hydra_home()); }

Settings settings_load(void)
{
    Settings s = {.grid = false, .picture_seconds = 30};
    size_t len = 0;
    char *path = settings_path(), *text = file_read(path, &len);
    yyjson_doc *doc = text ? yyjson_read(text, len, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(doc), *seconds = yyjson_obj_get(root, "picture_seconds");
    s.grid = yyjson_get_bool(yyjson_obj_get(root, "grid"));
    if (yyjson_is_int(seconds) && valid_picture_seconds(yyjson_get_int(seconds)))
        s.picture_seconds = yyjson_get_int(seconds);
    yyjson_doc_free(doc);
    free(text);
    free(path);
    return s;
}

bool settings_save(const Settings *s)
{
    char *path = settings_path();
    char *text = str_format("{\n  \"grid\": %s,\n  \"picture_seconds\": %d\n}\n", s->grid ? "true" : "false", s->picture_seconds);
    bool ok = file_write(path, text, strlen(text));
    free(text);
    free(path);
    return ok;
}
