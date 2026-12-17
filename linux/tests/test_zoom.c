#include "zoom.h"

#include <glib/gstdio.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void) {
    char *dir = g_dir_make_tmp("search-zoom-XXXXXX", NULL);
    char *path = g_build_filename(dir, "zooms.ini", NULL);

    ZoomLevels *z = zoom_open(path);
    EXPECT(fabs(zoom_get(z, "heise.de") - 1.0) < 0.001, "default is 1.0");
    zoom_set(z, "heise.de", 1.25);
    zoom_set(z, "example.com", 0.8);
    EXPECT(fabs(zoom_get(z, "heise.de") - 1.25) < 0.001, "heise 1.25");
    EXPECT(fabs(zoom_get(z, "example.com") - 0.8) < 0.001, "example 0.8");
    zoom_free(z);

    ZoomLevels *again = zoom_open(path);
    EXPECT(fabs(zoom_get(again, "heise.de") - 1.25) < 0.001, "persisted");
    zoom_set(again, "heise.de", 1.0);
    EXPECT(fabs(zoom_get(again, "heise.de") - 1.0) < 0.001, "reset to 1.0");
    zoom_free(again);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("zoom: all passed\n");
    return 0;
}
