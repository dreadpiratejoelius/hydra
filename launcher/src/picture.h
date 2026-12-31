/* Loads picture files for drawing. The calling thread must have COM initialised. */
#ifndef HYDRA_PICTURE_H
#define HYDRA_PICTURE_H

#include <windows.h>

/* Scaled down to at most `max_width`, keeping its shape. NULL on failure; free with DeleteObject. */
HBITMAP picture_load(const char *path, int max_width);

#endif
