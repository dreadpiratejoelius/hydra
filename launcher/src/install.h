/* Gets a Minecraft version in place: from .minecraft if it is complete there, otherwise into Hydra's own folder, with
 * files from .minecraft or Prism where they match and from Mojang where they do not. */
#ifndef HYDRA_INSTALL_H
#define HYDRA_INSTALL_H

#include "util.h"

#include <yyjson.h>

typedef struct {
    char *root;       /* a folder laid out like .minecraft; free it */
    yyjson_doc *info; /* Mojang's description of the version; free it with yyjson_doc_free */
} GameFiles;

/* `progress` may be NULL. It returns false to cancel. */
bool install_game(const char *version, bool (*progress)(void *ctx, const char *text), void *ctx,
                  GameFiles *out, char err[HY_ERR_MAX]);

/* Mojang's rule format: the last matching rule wins, and no match means no. */
bool rules_allow(yyjson_val *rules, bool has_server);

/* The files a library needs on Windows, each with path, url, sha1 and size. Returns how many there are. */
int library_files(yyjson_val *library, yyjson_val *out[2]);

#endif
