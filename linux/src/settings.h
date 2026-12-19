// What the person chose in Settings, as a small key file under
// ~/.config/search-linux/settings.ini.
#ifndef SEARCH_SETTINGS_H
#define SEARCH_SETTINGS_H

#include <glib.h>

#include "updater.h"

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
    LAYOUT_SIDEBAR,
    LAYOUT_TOP_TABS,
} WindowLayout;

typedef enum {
    SCROLLBARS_SYSTEM,
    SCROLLBARS_OVERLAY,
    SCROLLBARS_HIDDEN,
} ScrollbarStyle;

typedef enum {
    NEWTAB_BG_PLAIN,
    NEWTAB_BG_COLOR,
    NEWTAB_BG_GRADIENT,
    NEWTAB_BG_MURAL,
    NEWTAB_BG_STICKERS,
    NEWTAB_BG_IMAGE,
} NewTabBackground;

#define SETTINGS_DEFAULT_NEWTAB_COLOR "#34495e"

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
    WindowLayout layout;      // sidebar on the left, or tabs across the top
    gboolean sidebar_icons_only; // fold the sidebar to a narrow icon strip
    gboolean sidebar_show_newtab; // configurable sidebar buttons
    gboolean sidebar_show_bookmarks;
    gboolean sidebar_show_downloads;
    gboolean sidebar_show_profile;
    gboolean fullscreen_hide_sidebar; // hide sidebar/top strip in full screen (on)
    gboolean high_contrast_tabs; // stronger tab title contrast
    gboolean roomy_tabs;         // taller, more padded tab rows
    gboolean reduced_motion;     // turn off UI animations
    gboolean focus_rings;        // strong visible focus rings (on by default)
    gboolean tidy_titles;        // tidy tab titles: strip site suffixes, trim length
    gboolean bookmarks_bar;   // the bookmarks bar above the page (on by default)
    gboolean bookmarks_bar_icons; // bar shows only letters/icons, not titles
    gboolean block_popups;    // stop script-opened popups (on by default)
    gboolean custom_filters;  // apply the person's own filter rules (on)
    gboolean suggest;         // live suggestions from the search engine (off by default)
    gboolean clean_links;     // strip tracking parameters from opened/copied links (on)
    gboolean omnibox_commands; // words like "priv tab" or "hide el" run commands (on)
    gboolean go_to_selection; // right-click selected address: Go to … (on)
    gboolean web_inspector;   // WebKit developer extras: Inspect Element everywhere (on)
    gboolean developer_local; // Developer Mode on local sites by itself (on)
    gboolean encrypt_at_rest; // Seal history, session and closed tabs (AES-256-GCM, key in keyring)
    Theme theme;
    gboolean reduce_motion;  // no GTK revealer/CSS animation (off)
    ScrollbarStyle scrollbars; // system, thin auto-hide overlay, or hidden
    gboolean glass;          // translucent chrome where the display is composited (off)
    // New tab background: plain, a colour, a gradient preset, a CSS-drawn
    // mural preset, a sticker pack drawn on a canvas, or a local image copied
    // into the config folder.
    NewTabBackground newtab_bg;
    char *newtab_color;    // "#rrggbb"
    char *newtab_gradient; // preset id
    char *newtab_mural;    // preset id
    char *newtab_pack;     // sticker pack id ("space", "ocean", ...)
    double newtab_density; // 0..1: how many stickers
    double newtab_scale;   // 0..1: how big a sticker is
    char *newtab_image;    // cached path, empty for none
    gboolean darken_light_pages; // CSS filter on pages that stay light
    gboolean standard_menu;      // standard menu bar instead of the hamburger button (off)
    char *proxy; // "http://host:port", empty for the system's own
    // Downloads (Settings › Downloads, and the downloads panel).
    gboolean warn_download_duplicates; // ask before downloading an address again (on)
    gboolean ask_where_to_save;        // a save dialog for every download (off)
    gboolean remember_download_folder; // start that dialog in the last folder (off)
    gboolean always_show_downloads;    // keep the sidebar's Downloads button (off)
    gboolean show_screenshots;         // list desktop screenshots in Downloads (off)
    gboolean download_notifications;   // desktop notification when a download finishes (on)
    // Mailto links / webmail handler (Settings › Integration). Opt-in, off by
    // default so installing the entry cannot hijack the desktop's mail client;
    // webmail-url is the compose URL template (empty = external xdg-email).
    gboolean mailto_handler_enabled;
    char *webmail_url;
    char *last_download_dir;           // the folder picked last, empty for none
    gboolean translate_enabled; // page context menu offers Translate to …
    char *translate_target;     // target language code, "en" by default
    char *translate_endpoint;   // endpoint template with {lang} and {q}
    // AI add-on (Settings › AI): opt-in, OpenAI-compatible endpoint; the API
    // key is kept in the keyring, never in settings.ini.
    gboolean ai_enabled;
    char *ai_endpoint;          // base URL, e.g. http://127.0.0.1:11434/v1
    char *ai_model;             // model name sent in requests
    gboolean ai_local_engine;   // run the pinned model on this device (llama.cpp engine)
    // Coding agents in this browser (AgentControl): opt-in, off by default;
    // listens on Agent/agent.sock in the config folder, asks in the window.
    gboolean agent_enabled;
    // Read-only scripting API (the Linux counterpart of the AppleScript
    // dictionary): opt-in, off by default; listens on Script/script.sock.
    gboolean scripting_enabled;
    // Tab memory: inactive tabs unload after the idle time or when more than
    // the limit of tabs are loaded; kept-awake tabs are never unloaded.
    gboolean tab_sleep_enabled;
    int tab_sleep_minutes;  // idle minutes before an inactive tab sleeps (1..240)
    int tab_sleep_max_tabs; // most loaded tabs before the oldest inactive sleep (2..100)
    // Reader mode typography and colours (Settings › General).
    int reader_font_size;   // px, 14..28
    int reader_line_width;  // px, 480..1200
    ReaderTheme reader_theme;
    gboolean welcomed;      // the first-run welcome was shown and left
    gboolean first_run;     // no settings.ini existed when the profile opened
    // Updates (Settings › Updates): GitHub Releases checks, never auto-install.
    gboolean check_for_updates; // on by default
    int update_interval_hours;  // 1..168, default 24
    UpdateChannel update_channel; // stable (default) or beta (prereleases)
    char *update_target_version;   // "" = newest in the channel, or an exact version
    gboolean update_require_signature; // require the Ed25519-signed checksum (on)
    // At-rest sealing of settings.ini itself: the key is held in memory only
    // and never written to the file.
    guint8 atrest_key[32];
    gboolean atrest_key_set;
    gboolean atrest_locked; // sealed settings.ini that could not be unlocked: never overwrite
} Settings;

Settings *settings_open(const char *path);
// Opens settings.ini, decrypting a sealed file with key (NULL reads plain
// files only). A sealed file that cannot be unlocked leaves defaults and
// locks saving so the file is not overwritten.
Settings *settings_open_ex(const char *path, const guint8 key[32]);
// Sets (or clears, key NULL) the in-memory at-rest key and the encrypt-at-rest
// flag; settings_save() then seals or unseals settings.ini.
void settings_set_encryption(Settings *settings, const guint8 key[32], gboolean encrypt);
void settings_save(Settings *settings);
void settings_free(Settings *settings);

// Put every setting back to its default, keeping the file path.
void settings_reset_defaults(Settings *settings);

// True when either motion switch asks for less movement: Appearance › Reduce
// motion or Accessibility › Reduced motion (the Mac's Motion.reduced covers
// both the person's choice and the system's setting).
gboolean settings_reduced_motion(const Settings *s);

// Settings transfer: a key file with [transfer] plus [general] (and room for
// the shortcuts sections the app adds). The same [general] layout as
// settings.ini, so an exported file can also be used as settings.ini.
char *settings_export_data(const Settings *settings, gsize *length);
// Replaces the settings with the file's values (missing keys fall back to
// defaults). FALSE and an error for a file without a [general] group.
gboolean settings_import_data(Settings *settings, const char *data, gsize length,
                              GError **error);

const char *settings_engine_name(Engine engine);
Engine settings_engine_from_name(const char *name);
const char *settings_engine_template(Engine engine);

const char *settings_theme_name(Theme theme);
Theme settings_theme_from_name(const char *name);

const char *settings_layout_name(WindowLayout layout);
WindowLayout settings_layout_from_name(const char *name);

const char *settings_scrollbar_style_name(ScrollbarStyle style);
ScrollbarStyle settings_scrollbar_style_from_name(const char *name);
// WebKit user style sheet for pages: thin auto-hide overlay scrollbars or
// hidden scrollbars; NULL for the system default.
const char *settings_scrollbars_css(ScrollbarStyle style);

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

// Sticker packs for the blank new tab (the artwork is data/stickers.js).
typedef struct {
    const char *id;
    const char *label;
} StickerPack;

gsize settings_sticker_pack_count(void);
const StickerPack *settings_sticker_pack_at(gsize index);
const StickerPack *settings_sticker_pack_find(const char *id);
gsize settings_color_preset_count(void);
const char *settings_color_preset_at(gsize index);

// Full body background declarations for a new tab; image_data_uri is a
// data:image/... URL supplied by the caller when the image is cached.
char *settings_newtab_css(const Settings *settings, gboolean dark, const char *image_data_uri);
// The user style sheet that darkens light pages when enabled (a CSS filter).
const char *settings_darken_light_pages_css(void);

const char *settings_reader_theme_name(ReaderTheme theme);
ReaderTheme settings_reader_theme_from_name(const char *name);

#endif
