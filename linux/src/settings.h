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
    NEWTAB_BG_PLAIN,
    NEWTAB_BG_COLOR,
    NEWTAB_BG_GRADIENT,
    NEWTAB_BG_MURAL,
    NEWTAB_BG_IMAGE,
} NewTabBackground;

#define SETTINGS_DEFAULT_NEWTAB_COLOR "#34495e"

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
    // New tab background: plain, a colour, a gradient preset, a CSS-drawn
    // mural preset, or a local image copied into the config folder.
    NewTabBackground newtab_bg;
    char *newtab_color;    // "#rrggbb"
    char *newtab_gradient; // preset id
    char *newtab_mural;    // preset id
    char *newtab_image;    // cached path, empty for none
    gboolean darken_light_pages; // CSS filter on pages that stay light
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
} Settings;

Settings *settings_open(const char *path);
void settings_save(Settings *settings);
void settings_free(Settings *settings);

const char *settings_engine_name(Engine engine);
Engine settings_engine_from_name(const char *name);
const char *settings_engine_template(Engine engine);

const char *settings_theme_name(Theme theme);
Theme settings_theme_from_name(const char *name);

const char *settings_newtab_bg_name(NewTabBackground bg);
NewTabBackground settings_newtab_bg_from_name(const char *name);
gboolean settings_valid_hex_color(const char *color);

// Bundled presets, in the order the Appearance page lists them.
typedef struct {
    const char *id;
    const char *label;
    const char *css;
} BackgroundPreset;

gsize settings_gradient_count(void);
const BackgroundPreset *settings_gradient_at(gsize index);
const BackgroundPreset *settings_gradient_find(const char *id);
gsize settings_mural_count(void);
const BackgroundPreset *settings_mural_at(gsize index);
const BackgroundPreset *settings_mural_find(const char *id);
gsize settings_color_preset_count(void);
const char *settings_color_preset_at(gsize index);

// Full body background declarations for a new tab; image_data_uri is a
// data:image/... URL supplied by the caller when the image is cached.
char *settings_newtab_css(const Settings *settings, gboolean dark, const char *image_data_uri);
// The user style sheet that darkens light pages when enabled (a CSS filter).
const char *settings_darken_light_pages_css(void);

#endif
