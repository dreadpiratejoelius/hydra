/* The "low graphics" switch, applied to a game folder's options.txt while the game is not running. */
#ifndef HYDRA_OPTIONS_H
#define HYDRA_OPTIONS_H

#include "util.h"

/* version is a version_number(). Turning it on saves the settings it changes; turning it off puts exactly those back. Settings are only touched
 * when the switch changes, so anything the player adjusts in the game afterwards is kept. */
bool options_set_low_graphics(const char *game_dir, bool on, int version, char err[HY_ERR_MAX]);

/* Picks the graphics API. When off, only a previous "vulkan" is undone, so an explicit OpenGL choice is kept. */
bool options_set_vulkan(const char *game_dir, bool on, char err[HY_ERR_MAX]);

#endif
