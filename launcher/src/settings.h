/* Settings of the launcher itself, kept in settings.json in Hydra's folder. */
#ifndef HYDRA_SETTINGS_H
#define HYDRA_SETTINGS_H

#include <stdbool.h>

#define PICTURE_SECONDS_MIN 5
#define PICTURE_SECONDS_MAX 3600

typedef struct {
    bool grid;           /* show pictures of the games instead of the list */
    int picture_seconds; /* between new pictures of a hidden game, 0 for never */
} Settings;

/* Defaults for whatever is missing or out of range. */
Settings settings_load(void);
bool settings_save(const Settings *s);
bool valid_picture_seconds(int seconds);

#endif
