// The screenshots in Downloads (Settings › Downloads): Search's own captures
// (screenshot-YYYYMMDD-HHMMSS.png in the downloads folder) and, when the
// setting is on, the screenshots desktop tools write into the usual picture
// folder. Plain GLib + GIO, no GTK, so the naming rules, listing and actions
// are unit tested headless.
#ifndef SEARCH_SCREENSHOTS_H
#define SEARCH_SCREENSHOTS_H

#include <gio/gio.h>
#include <glib.h>

typedef struct {
    char *path;    // absolute file path
    char *name;    // file name as shown in the list
    gint64 mtime_us; // modification time, seconds since the epoch * 1e6
} ScreenshotEntry;

void screenshot_entry_free(gpointer data);

// TRUE for the image kinds a screenshot is saved as (png, jpg, jpeg, heic,
// tiff, tif, gif, bmp, webp).
gboolean screenshots_is_image_kind(const char *name);

// The name follows the screenshot naming the desktop tools and Search use:
// "Screenshot 2026-11-25 at 22.33.22.png", "Bildschirmfoto vom ...",
// "Screenshot from 2024-01-01 12-00-00.png", "Screenshot_20240101_120000.png",
// "screenshot-20261219-043000.png", and the other Mac/desktop prefixes.
gboolean screenshots_name_matches(const char *name);

// Image kind and screenshot name together: what the list shows.
gboolean screenshots_is_screenshot(const char *name);

// Lists the screenshots in the given folders, newest first, hidden files and
// non-screenshot files skipped, duplicate paths listed once. Missing or
// unreadable folders are skipped silently. Never returns NULL.
GPtrArray *screenshots_list_dirs(const char *const *dirs, guint n_dirs);

// The folders Search lists by default: the downloads folder (Search's own
// captures) and, when include_desktop is TRUE, the desktop screenshot folder.
GPtrArray *screenshots_list(gboolean include_desktop);

// Number of entries screenshots_list(include_desktop) would return.
guint screenshots_count(gboolean include_desktop);

// Where Search's own screenshots are saved: the XDG Downloads folder, else
// ~/Downloads. Newly allocated.
char *screenshots_download_dir(void);

// Where the desktop's screenshot tool saves its files: SEARCH_SCREENSHOT_DIR
// when set (tests), else $XDG_PICTURES_DIR/Screenshots if that folder exists,
// else $XDG_PICTURES_DIR if it exists, else the desktop folder, else
// ~/Desktop. Newly allocated.
char *screenshots_desktop_dir(void);

// The folder selection above from explicit values (unit tests and
// screenshots_desktop_dir): override, pictures/{Screenshots,,}, desktop, home.
char *screenshots_desktop_dir_from(const char *override, const char *pictures,
                                   const char *desktop, const char *home);

// The three actions on one screenshot. FALSE and @error set when the file is
// gone or cannot be opened/shown/removed; never crashes on empty paths.
gboolean screenshots_open(const char *path, GError **error);
gboolean screenshots_reveal(const char *path, GError **error);
gboolean screenshots_remove(const char *path, GError **error);

// Tests only: replaces the URI launcher used by open and reveal; pass NULL to
// restore the desktop launcher.
typedef gboolean (*ScreenshotLauncher)(const char *uri, GError **error);
void screenshots_set_launcher(ScreenshotLauncher launcher);

#endif
