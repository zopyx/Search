#include "downloads.h"

#include <glib/gstdio.h>
#include <string.h>

DownloadInfo *download_info_new(const char *url, const char *name, const char *path) {
    DownloadInfo *info = g_new0(DownloadInfo, 1);
    info->url = g_strdup(url ? url : "");
    info->name = g_strdup(name && name[0] ? name : "download");
    info->path = g_strdup(path ? path : "");
    return info;
}

void download_info_clear(DownloadInfo *info) {
    if (info == NULL) return;
    g_free(info->url);
    g_free(info->name);
    g_free(info->path);
    info->url = info->name = info->path = NULL;
}

void download_info_free(gpointer data) {
    DownloadInfo *info = data;
    if (info == NULL) return;
    download_info_clear(info);
    g_free(info);
}

gboolean download_info_active(const DownloadInfo *info) {
    return info != NULL && !info->done && !info->failed && !info->cancelled;
}

void download_update_speed(DownloadInfo *info, guint64 received, gint64 now_us) {
    if (info == NULL) return;
    if (info->done || info->failed || info->cancelled) return;
    if (info->last_time == 0) {
        info->last_time = now_us;
        info->last_bytes = received;
        return;
    }
    gint64 elapsed = now_us - info->last_time;
    if (elapsed < 200000) return; // at most one sample every 200 ms
    if (received >= info->last_bytes) {
        info->speed_bps = (double)(received - info->last_bytes) * 1000000.0 / (double)elapsed;
    } else {
        info->speed_bps = 0;
    }
    info->last_time = now_us;
    info->last_bytes = received;
}

char *downloads_format_speed(double bytes_per_sec) {
    if (!(bytes_per_sec > 0)) return NULL;
    if (bytes_per_sec >= 1024.0 * 1024.0)
        return g_strdup_printf("%.1f MB/s", bytes_per_sec / (1024.0 * 1024.0));
    if (bytes_per_sec >= 1024.0)
        return g_strdup_printf("%.1f KB/s", bytes_per_sec / 1024.0);
    return g_strdup_printf("%.0f B/s", bytes_per_sec);
}

DownloadInfo *downloads_find_duplicate(GPtrArray *list, const char *url, gboolean *active) {
    if (active) *active = FALSE;
    if (list == NULL || url == NULL || url[0] == '\0') return NULL;
    DownloadInfo *finished = NULL;
    for (guint i = 0; i < list->len; i++) {
        DownloadInfo *info = g_ptr_array_index(list, i);
        if (g_strcmp0(info->url, url) != 0) continue;
        if (download_info_active(info)) {
            if (active) *active = TRUE;
            return info;
        }
        if (info->done) finished = info;
    }
    return finished;
}

char *downloads_unique_path(const char *dir, const char *name) {
    const char *base = name && name[0] ? name : "download";
    const char *slash = strrchr(base, '/');
    if (slash) base = slash + 1;
    if (base[0] == '\0') base = "download";
    char *candidate = g_build_filename(dir, base, NULL);
    if (!g_file_test(candidate, G_FILE_TEST_EXISTS)) return candidate;
    g_free(candidate);
    const char *dot = strrchr(base, '.');
    gboolean has_ext = dot != NULL && dot != base;
    char *stem = has_ext ? g_strndup(base, (size_t)(dot - base)) : g_strdup(base);
    const char *ext = has_ext ? dot : "";
    for (int i = 1; i < 1000; i++) {
        char *numbered = g_strdup_printf("%s (%d)%s", stem, i, ext);
        candidate = g_build_filename(dir, numbered, NULL);
        g_free(numbered);
        if (!g_file_test(candidate, G_FILE_TEST_EXISTS)) break;
        g_free(candidate);
        candidate = NULL;
    }
    g_free(stem);
    return candidate ? candidate : g_build_filename(dir, base, NULL);
}

void downloads_remove_index(GPtrArray *list, guint index) {
    if (list == NULL || index >= list->len) return;
    g_ptr_array_remove_index(list, index);
}

void downloads_clear(GPtrArray *list) {
    if (list) g_ptr_array_set_size(list, 0);
}
