#include "zoom.h"

#include <glib/gstdio.h>
#include <math.h>
#include <string.h>

struct ZoomLevels {
    char *path;
    GKeyFile *file;
};

ZoomLevels *zoom_open(const char *path) {
    ZoomLevels *z = g_new0(ZoomLevels, 1);
    z->path = g_strdup(path);
    z->file = g_key_file_new();
    GError *error = NULL;
    if (!g_key_file_load_from_file(z->file, path, G_KEY_FILE_NONE, &error) && error) g_error_free(error);
    return z;
}

void zoom_free(ZoomLevels *levels) {
    if (levels == NULL) return;
    g_key_file_free(levels->file);
    g_free(levels->path);
    g_free(levels);
}

double zoom_get(ZoomLevels *levels, const char *host) {
    if (levels == NULL || host == NULL || host[0] == '\0') return 1.0;
    GError *error = NULL;
    double value = g_key_file_get_double(levels->file, "zoom", host, &error);
    if (error) {
        g_error_free(error);
        return 1.0;
    }
    if (value < 0.25) value = 0.25;
    if (value > 5.0) value = 5.0;
    return value;
}

void zoom_set(ZoomLevels *levels, const char *host, double zoom) {
    if (levels == NULL || host == NULL || host[0] == '\0') return;
    if (fabs(zoom - 1.0) < 0.001) g_key_file_remove_key(levels->file, "zoom", host, NULL);
    else g_key_file_set_double(levels->file, "zoom", host, zoom);
    char *data = g_key_file_to_data(levels->file, NULL, NULL);
    char *dir = g_path_get_dirname(levels->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(levels->path, data, -1, &error)) {
        g_warning("search: could not save zoom levels: %s", error->message);
        g_error_free(error);
    } else {
        g_chmod(levels->path, 0600);
    }
    g_free(data);
}
