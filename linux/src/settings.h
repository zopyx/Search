// What the person chose in Settings, as a small key file under
// ~/.config/search-linux/settings.ini.
#ifndef SEARCH_SETTINGS_H
#define SEARCH_SETTINGS_H

#include <glib.h>

typedef enum {
    ENGINE_GOOGLE,
    ENGINE_DUCKDUCKGO,
    ENGINE_BING,
    ENGINE_ECOSIA,
    ENGINE_STARTPAGE,
    ENGINE_KAGI,
    ENGINE_BRAVE,
    ENGINE_QWANT,
} Engine;

typedef enum {
    THEME_SYSTEM,
    THEME_LIGHT,
    THEME_DARK,
} Theme;

typedef enum {
    READER_THEME_AUTO,
    READER_THEME_LIGHT,
    READER_THEME_DARK,
    READER_THEME_SEPIA,
} ReaderTheme;

#define READER_FONT_MIN 14
#define READER_FONT_MAX 28
#define READER_WIDTH_MIN 480
#define READER_WIDTH_MAX 1200
#define READER_FONT_DEFAULT 19
#define READER_WIDTH_DEFAULT 680

typedef struct {
    char *path;
    Engine engine;
    gboolean block_ads;       // the tracker blocking list (on by default)
    gboolean restore_session; // bring back the tabs and spaces of the last run (on)
    gboolean sidebar;         // the column of tabs on the left (on by default)
    gboolean bookmarks_bar;   // the bookmarks bar above the page (on by default)
    gboolean bookmarks_bar_icons; // bar shows only letters/icons, not titles
    gboolean block_popups;    // stop script-opened popups (on by default)
    gboolean custom_filters;  // apply the person's own filter rules (on)
    gboolean suggest;         // live suggestions from the search engine (off by default)
    gboolean web_inspector;   // WebKit developer extras: Inspect Element everywhere (on)
    gboolean developer_local; // Developer Mode on local sites by itself (on)
    Theme theme;
    char *proxy; // "http://host:port", empty for the system's own
    // Downloads (Settings › General › Downloads, and the downloads panel).
    gboolean warn_download_duplicates; // ask before downloading an address again (on)
    gboolean ask_where_to_save;        // a save dialog for every download (off)
    gboolean remember_download_folder; // start that dialog in the last folder (off)
    gboolean always_show_downloads;    // keep the sidebar's Downloads button (off)
    char *last_download_dir;           // the folder picked last, empty for none
    gboolean translate_enabled; // page context menu offers Translate to …
    char *translate_target;     // target language code, "en" by default
    char *translate_endpoint;   // endpoint template with {lang} and {q}
    // Reader mode typography and colours (Settings › General).
    int reader_font_size;   // px, 14..28
    int reader_line_width;  // px, 480..1200
    ReaderTheme reader_theme;
} Settings;

Settings *settings_open(const char *path);
void settings_save(Settings *settings);
void settings_free(Settings *settings);

const char *settings_engine_name(Engine engine);
Engine settings_engine_from_name(const char *name);
const char *settings_engine_template(Engine engine);

const char *settings_theme_name(Theme theme);
Theme settings_theme_from_name(const char *name);

const char *settings_reader_theme_name(ReaderTheme theme);
ReaderTheme settings_reader_theme_from_name(const char *name);

#endif
