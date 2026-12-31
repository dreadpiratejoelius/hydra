/* Reads accounts and instances from Prism Launcher. Never writes to Prism's folder. */
#ifndef HYDRA_PRISM_H
#define HYDRA_PRISM_H

#include "util.h"

#define MAX_PRISM_ACCOUNTS 64
#define MAX_PRISM_INSTANCES 128

typedef struct {
    char name[17];
    char uuid[33];
    bool active;  /* Prism's default account */
    bool expired; /* needs refreshing in Prism */
} PrismAccount;

typedef struct {
    char folder[260];
    char version[32];
    int max_heap_mb;          /* 0 if Prism has no setting for this instance */
    const char *unsupported;  /* why it cannot be imported, or NULL */
} PrismInstance;

char *prism_home(void); /* its data folder, which may not exist; free it */
int prism_accounts(PrismAccount *out, int max);
/* Reads the current login. Hydra never stores it: free it with secret_free as soon as the game has started. */
bool prism_login(const char *uuid, char name[17], char **token, char err[HY_ERR_MAX]);
void secret_free(char *s);

int prism_instances(PrismInstance *out, int max);
/* A valid instance name close to Prism's folder name. */
void prism_suggest_name(const PrismInstance *p, char *out, size_t size);

typedef struct {
    volatile long cancel;            /* set to stop early */
    volatile long files, megabytes;  /* copied so far */
    volatile long skipped;           /* could not be read, usually because the game is open */
} CopyProgress;

/* Copies the game folder without logs, crash reports or caches. Running it again resumes safely. */
bool prism_copy(const PrismInstance *p, const char *game_dir, CopyProgress *progress, char err[HY_ERR_MAX]);

#endif
