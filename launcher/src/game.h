/* Turns an installed Minecraft version plus Fabric Loader into a Java command line. */
#ifndef HYDRA_GAME_H
#define HYDRA_GAME_H

#include "util.h"

#define FABRIC_LOADER_VERSION "0.20.1"

typedef struct {
    const char *version;  /* e.g. "26.3" */
    const char *username;
    const char *uuid;         /* NULL for an offline account */
    const char *access_token; /* NULL for an offline account */
    const char *server;   /* "" to stay on the title screen */
    const char *game_dir;
    int max_heap_mb;
    const char *class_cache;  /* where Java keeps prepared game code between starts */
    /* Told about long downloads. Returning false abandons the launch. */
    bool (*progress)(void *ctx, const char *text);
    void *progress_ctx;
} LaunchSpec;

/* %APPDATA%\Hydra, or HYDRA_HOME. Never fails; do not free. */
const char *hydra_home(void);
/* %APPDATA%\.minecraft, or HYDRA_MINECRAFT. Read only: Hydra never writes there. */
const char *minecraft_home(void);

/* Builds the ';'-separated class path, downloading the game and Fabric Loader if needed. NULL on failure. */
char *game_classpath(const char *version, char err[HY_ERR_MAX]);
/* Builds the full command line, downloading whatever is missing. NULL on failure. */
char *game_command_line(const LaunchSpec *spec, char err[HY_ERR_MAX]);

/* Sorts versions: 1.21.11 -> 0x01150B, 26.3 -> 0x1A0300. 0 for snapshots and anything else that is not a release. */
int version_number(const char *version);
#define VERSION(a, b, c) ((a) << 16 | (b) << 8 | (c))
/* Which build of the Hydra mod fits, or NULL if none does. */
const char *mod_for_version(const char *version);
#define SUPPORTED_VERSIONS "1.14 to 1.21.11 and 26.1 to 26.4"

/* The major version in a Java home's "release" file, or 0. */
int java_major_version(const char *home);

bool valid_instance_name(const char *s);
bool valid_username(const char *s);
bool valid_account_id(const char *s); /* a Minecraft UUID without dashes */
bool valid_version(const char *s);
bool valid_server(const char *s);   /* host[:port] or [ipv6]:port */
bool is_loopback_server(const char *s);

#endif
