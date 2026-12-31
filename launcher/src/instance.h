/* Instances: saved configuration plus the running game process, if any. */
#ifndef HYDRA_INSTANCE_H
#define HYDRA_INSTANCE_H

#include "prism.h"
#include "util.h"

#define MAX_INSTANCES 64

typedef struct {
    char name[49];
    char version[32];
    char username[17];
    char account[33]; /* a Prism account's UUID, or "" for offline */
    char server[256]; /* "" for none */
    int max_heap_mb;
    bool low_graphics;
    bool vulkan; /* gives memory back when hidden, but some mods need OpenGL */
} InstanceConfig;

typedef enum {
    ST_STOPPED,
    ST_QUEUED,
    ST_PREPARING,
    ST_LOADING,
    ST_MENU,
    ST_CONNECTING,
    ST_IN_WORLD,
    ST_DISCONNECTED,
    ST_STOPPING,
    ST_FAILED
} InstanceState;

/* A consistent copy of everything the UI shows. */
typedef struct {
    InstanceState state;
    bool visible;
    char detail[HY_ERR_MAX]; /* error, disconnect reason or position */
    unsigned long pid;
    double ram_mb;      /* private memory that is in RAM */
    double cpu_percent; /* of the whole machine, since the last query */
    unsigned picture_version; /* changes with each new picture; 0 if there is none since it started */
    unsigned log_version; /* changes whenever a log line is added */
} InstanceStatus;

typedef struct Instance Instance;

/* Loads saved instances. Call once, before anything else here. */
void instances_init(void);
/* Stops every game, waiting for clean exits before ending the rest. */
void instances_shutdown(void);

int instance_count(void);
Instance *instance_at(int i);
Instance *instance_find(const char *name);
const InstanceConfig *instance_config(const Instance *in);
char *instance_dir(const Instance *in); /* the game directory; free it */
char *instance_dir_for(const char *name);

/* NULL if the configuration is usable, otherwise what is wrong with it. */
const char *config_problem(const InstanceConfig *cfg);
/* Settings for an imported instance, under a name that is still free. No account is chosen. */
void config_from_prism(const PrismInstance *p, InstanceConfig *cfg);
Instance *instance_create(const InstanceConfig *cfg, char err[HY_ERR_MAX]);
/* Changes settings of a stopped instance. The name cannot change. */
bool instance_update(Instance *in, const InstanceConfig *cfg, char err[HY_ERR_MAX]);

/* Moves a stopped instance's folder to the Recycle Bin and forgets it. Later instances move down one place. */
bool instance_delete(Instance *in, char err[HY_ERR_MAX]);

bool instance_running(Instance *in);
/* Downloads whatever the instance needs to start, without starting it. Stops like a running game does. */
bool instance_prepare(Instance *in, char err[HY_ERR_MAX]);
bool instance_start(Instance *in, char err[HY_ERR_MAX]);
void instance_stop(Instance *in);
void instance_set_visible(Instance *in, bool visible);
/* Also trims hidden games and ends a game that ignored a stop request for too long. Call about once a second. */
InstanceStatus instance_status(Instance *in);
/* Asks a hidden game to draw itself unseen and take a new picture. */
void instance_request_picture(Instance *in);
char *instance_picture(const Instance *in); /* the picture file; free it */
char *instance_log(Instance *in); /* recent output; free it */

const char *state_text(InstanceState s);

#endif
