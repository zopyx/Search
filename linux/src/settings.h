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

typedef struct {
    char *path;
    Engine engine;
    gboolean block_ads;       // the tracker blocking list (on by default)
    gboolean restore_session; // bring back the tabs and spaces of the last run (on)
    gboolean sidebar;         // the column of tabs on the left (on by default)
    Theme theme;
    char *proxy; // "http://host:port", empty for the system's own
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

#endif
