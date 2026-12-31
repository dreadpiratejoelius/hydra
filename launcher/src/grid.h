/* The grid view: one tile per instance with a picture of its game. Shows what it is told, and tells its parent about
 * clicks through WM_NOTIFY with a GridNotice. */
#ifndef HYDRA_GRID_H
#define HYDRA_GRID_H

#include "instance.h"

#include <windows.h>
#include <commctrl.h>

#define GRID_PICTURE_WIDTH 640

typedef struct {
    NMHDR hdr; /* NM_CLICK or NM_DBLCLK */
    int tile;  /* -1 for none */
} GridNotice;

HWND grid_create(HWND parent, int id, HFONT font, int dpi);
void grid_set_tile(HWND grid, int i, const InstanceConfig *config, const InstanceStatus *status);
/* Takes ownership. NULL removes the picture. */
void grid_set_picture(HWND grid, int i, HBITMAP picture);
/* Tiles after it move down one place. */
void grid_remove(HWND grid, int i);
/* The bottom left corner of a tile's picture, on the screen. */
POINT grid_tile_corner(HWND grid, int i);
void grid_select(HWND grid, int i);

#endif
