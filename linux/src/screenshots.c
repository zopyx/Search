#include "screenshots.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

static const char *const image_kinds[] = {"png", "jpg", "jpeg", "heic", "tiff",
                                          "tif", "gif", "bmp",  "webp", NULL};

// The names desktop screenshot tools use, in the languages the Mac app knows
// plus the separators of the Linux tools (GNOME "Screenshot from ...",
// KDE/xfce "Screenshot_...", Search's own "screenshot-...").
static const char *const name_prefixes[] = {
    "Screenshot",       "Screen Shot",      "Capture d’écran", "Capture d'écran",
    "Bildschirmfoto",   "Captura de pantalla", "Schermafbeelding", "Istantanea schermo",
    "Skärmavbild",      "Skjermbilde",      "Skærmbillede",    "Näyttökuva",
    "Zrzut ekranu",     "Captura de Tela",  "Captura de ecrã", "Снимок экрана",
    "スクリーンショット", "截屏",            "螢幕快照",        "스크린샷",
    NULL,
};

static ScreenshotLauncher uri_launcher = NULL;

void screenshot_entry_free(gpointer data) {
    ScreenshotEntry *entry = data;
    if (entry == NULL) return;
    g_free(entry->path);
    g_free(entry->name);
    g_free(entry);
}

static gboolean is_separator(char c) {
    return c == ' ' || c == '_' || c == '-';
}

static gboolean starts_with_ci(const char *text, const char *prefix) {
    // Case-folds ASCII only; non-ASCII prefix bytes must match exactly.
    return g_ascii_strncasecmp(text, prefix, strlen(prefix)) == 0;
}

gboolean screenshots_is_image_kind(const char *name) {
    if (name == NULL) return FALSE;
    const char *dot = strrchr(name, '.');
    if (dot == NULL || dot == name || dot[1] == '\0') return FALSE;
    char *ext = g_ascii_strdown(dot + 1, -1);
    gboolean found = FALSE;
    for (gsize i = 0; image_kinds[i] != NULL; i++) {
        if (strcmp(ext, image_kinds[i]) == 0) {
            found = TRUE;
            break;
        }
    }
    g_free(ext);
    return found;
}

static const char *const connectors[] = {"from", "vom", "at", "um", "à", "am", "de", "del", "of", NULL};

gboolean screenshots_name_matches(const char *name) {
    if (name == NULL) return FALSE;
    for (gsize i = 0; name_prefixes[i] != NULL; i++) {
        const char *prefix = name_prefixes[i];
        if (!starts_with_ci(name, prefix)) continue;
        const char *rest = name + strlen(prefix);
        // A separator or the date right after the word (CJK names have no
        // separator); "Screenshot.png" or "Screenshots of..." stop here.
        if (!(is_separator(*rest) || g_ascii_isdigit(*rest))) continue;
        while (is_separator(*rest)) rest++;
        // GNOME writes "Screenshot from 2024-...", KDE/German "vom ...".
        for (gsize c = 0; connectors[c] != NULL; c++) {
            if (!starts_with_ci(rest, connectors[c])) continue;
            const char *after = rest + strlen(connectors[c]);
            if (is_separator(*after) || g_ascii_isdigit(*after)) {
                rest = after;
                while (is_separator(*rest)) rest++;
                break;
            }
        }
        if (g_ascii_isdigit(*rest)) return TRUE;
    }
    return FALSE;
}

gboolean screenshots_is_screenshot(const char *name) {
    return screenshots_is_image_kind(name) && screenshots_name_matches(name);
}

static gint64 mtime_us_of(const char *path) {
    GStatBuf st;
    if (g_stat(path, &st) != 0) return 0;
    gint64 seconds = (gint64)st.st_mtime;
#ifdef __linux__
    return seconds * G_USEC_PER_SEC + (gint64)(st.st_mtim.tv_nsec / 1000);
#else
    return seconds * G_USEC_PER_SEC;
#endif
}

static gint compare_entries(gconstpointer a, gconstpointer b) {
    const ScreenshotEntry *ea = *(const ScreenshotEntry *const *)a;
    const ScreenshotEntry *eb = *(const ScreenshotEntry *const *)b;
    if (ea->mtime_us != eb->mtime_us) return ea->mtime_us > eb->mtime_us ? -1 : 1;
    int by_name = strcmp(ea->name, eb->name);
    if (by_name != 0) return by_name;
    return strcmp(ea->path, eb->path);
}

static void scan_dir(const char *dir, GPtrArray *out, GHashTable *seen) {
    if (dir == NULL || dir[0] == '\0') return;
    GDir *handle = g_dir_open(dir, 0, NULL);
    if (handle == NULL) return;
    const char *name;
    while ((name = g_dir_read_name(handle)) != NULL) {
        if (name[0] == '.') continue;
        if (!screenshots_is_screenshot(name)) continue;
        char *path = g_build_filename(dir, name, NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR) || g_hash_table_contains(seen, path)) {
            g_free(path);
            continue;
        }
        g_hash_table_add(seen, g_strdup(path));
        ScreenshotEntry *entry = g_new0(ScreenshotEntry, 1);
        entry->path = path;
        entry->name = g_strdup(name);
        entry->mtime_us = mtime_us_of(path);
        g_ptr_array_add(out, entry);
    }
    g_dir_close(handle);
}

GPtrArray *screenshots_list_dirs(const char *const *dirs, guint n_dirs) {
    GPtrArray *entries = g_ptr_array_new_with_free_func(screenshot_entry_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; dirs != NULL && i < n_dirs; i++) scan_dir(dirs[i], entries, seen);
    g_hash_table_unref(seen);
    g_ptr_array_sort(entries, compare_entries);
    return entries;
}

char *screenshots_download_dir(void) {
    const char *special = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (special != NULL && special[0] != '\0') return g_strdup(special);
    return g_build_filename(g_get_home_dir(), "Downloads", NULL);
}

char *screenshots_desktop_dir_from(const char *override, const char *pictures,
                                   const char *desktop, const char *home) {
    if (override != NULL && override[0] != '\0') return g_strdup(override);
    if (pictures != NULL && pictures[0] != '\0') {
        char *shots = g_build_filename(pictures, "Screenshots", NULL);
        if (g_file_test(shots, G_FILE_TEST_IS_DIR)) return shots;
        g_free(shots);
        if (g_file_test(pictures, G_FILE_TEST_IS_DIR)) return g_strdup(pictures);
    }
    if (desktop != NULL && desktop[0] != '\0' && g_file_test(desktop, G_FILE_TEST_IS_DIR))
        return g_strdup(desktop);
    if (home != NULL && home[0] != '\0') return g_build_filename(home, "Desktop", NULL);
    return g_build_filename(g_get_home_dir(), "Desktop", NULL);
}

char *screenshots_desktop_dir(void) {
    const char *override = g_getenv("SEARCH_SCREENSHOT_DIR");
    const char *pictures = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
    const char *desktop = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
    return screenshots_desktop_dir_from(override, pictures, desktop, g_get_home_dir());
}

GPtrArray *screenshots_list(gboolean include_desktop) {
    char *own = screenshots_download_dir();
    char *desktop = include_desktop ? screenshots_desktop_dir() : NULL;
    const char *dirs[2] = {own, desktop};
    guint n_dirs = 1;
    if (desktop != NULL && g_strcmp0(desktop, own) != 0 && desktop[0] != '\0') n_dirs = 2;
    GPtrArray *entries = screenshots_list_dirs(dirs, n_dirs);
    g_free(own);
    g_free(desktop);
    return entries;
}

guint screenshots_count(gboolean include_desktop) {
    GPtrArray *entries = screenshots_list(include_desktop);
    guint count = entries->len;
    g_ptr_array_unref(entries);
    return count;
}

void screenshots_set_launcher(ScreenshotLauncher launcher) {
    uri_launcher = launcher;
}

static gboolean launch_uri(const char *uri, GError **error) {
    if (uri_launcher != NULL) return uri_launcher(uri, error);
    return g_app_info_launch_default_for_uri(uri, NULL, error);
}

gboolean screenshots_open(const char *path, GError **error) {
    if (path == NULL || path[0] == '\0' || !g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Screenshot not found");
        return FALSE;
    }
    char *uri = g_filename_to_uri(path, NULL, error);
    if (uri == NULL) return FALSE;
    gboolean ok = launch_uri(uri, error);
    g_free(uri);
    return ok;
}

gboolean screenshots_reveal(const char *path, GError **error) {
    if (path == NULL || path[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Screenshot not found");
        return FALSE;
    }
    char *dir = g_path_get_dirname(path);
    gboolean exists = g_file_test(dir, G_FILE_TEST_IS_DIR);
    char *uri = exists ? g_filename_to_uri(dir, NULL, error) : NULL;
    if (!exists) g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Screenshot folder not found");
    g_free(dir);
    if (uri == NULL) return FALSE;
    gboolean ok = launch_uri(uri, error);
    g_free(uri);
    return ok;
}

gboolean screenshots_remove(const char *path, GError **error) {
    if (path == NULL || path[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "No screenshot given");
        return FALSE;
    }
    if (g_remove(path) != 0) {
        int saved = errno;
        g_set_error(error, G_IO_ERROR, g_io_error_from_errno(saved),
                    "Could not remove screenshot: %s", g_strerror(saved));
        return FALSE;
    }
    return TRUE;
}
