// Page zoom remembered per site, in ~/.config/search-linux/zooms.ini.
#ifndef SEARCH_ZOOM_H
#define SEARCH_ZOOM_H

#include <glib.h>

typedef struct ZoomLevels ZoomLevels;

ZoomLevels *zoom_open(const char *path);
void zoom_free(ZoomLevels *levels);

// 1.0 when the site has no saved zoom.
double zoom_get(ZoomLevels *levels, const char *host);
// 1.0 removes the saved zoom for the site.
void zoom_set(ZoomLevels *levels, const char *host, double zoom);

#endif
