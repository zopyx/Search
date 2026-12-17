// The download list on its own: rows, transfer states, speed arithmetic,
// duplicate detection and free file names. Plain GLib, so it is unit tested
// headless; main.c keeps the WebKitDownload beside each row.
#ifndef SEARCH_DOWNLOADS_H
#define SEARCH_DOWNLOADS_H

#include <glib.h>

typedef struct {
    char *url;   // where it came from, empty when unknown
    char *name;  // the file's name, as the page gave it
    char *path;  // where it is written (or was chosen to be)
    double progress; // 0..1
    int shown_percent;
    double speed_bps; // bytes per second, 0 when unknown or finished
    gboolean done;
    gboolean failed;
    gboolean cancelled;
    gint64 last_time; // monotonic microseconds of the previous speed sample
    guint64 last_bytes;
} DownloadInfo;

DownloadInfo *download_info_new(const char *url, const char *name, const char *path);
void download_info_clear(DownloadInfo *info);
void download_info_free(gpointer data);

gboolean download_info_active(const DownloadInfo *info);

// Smooths the transfer rate from two samples at least 200 ms apart; a first
// call or a quicker one only records the sample.
void download_update_speed(DownloadInfo *info, guint64 received, gint64 now_us);

// "512 B/s", "12.3 KB/s", "1.2 MB/s"; NULL when there is no speed to show.
char *downloads_format_speed(double bytes_per_sec);

// An existing row for the same address: an active transfer first, else the
// last finished one. Failed and cancelled rows do not count.
DownloadInfo *downloads_find_duplicate(GPtrArray *list, const char *url, gboolean *active);

// `dir/name`, or `dir/name (1).ext`, `... (2).ext` beside an existing file.
char *downloads_unique_path(const char *dir, const char *name);

// Frees and removes the row at `index`.
void downloads_remove_index(GPtrArray *list, guint index);

// Empties the list.
void downloads_clear(GPtrArray *list);

#endif
