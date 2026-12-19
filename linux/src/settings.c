#include "settings.h"
#include "ai.h"
#include "atrest.h"
#include "translate.h"

#include <glib/gstdio.h>
#include <gio/gio.h>
#include <string.h>

static const Engine engines[] = {
    ENGINE_GOOGLE, ENGINE_DUCKDUCKGO, ENGINE_BING, ENGINE_ECOSIA,
    ENGINE_STARTPAGE, ENGINE_KAGI, ENGINE_BRAVE, ENGINE_QWANT,
};

const char *settings_engine_name(Engine engine) {
    switch (engine) {
    case ENGINE_GOOGLE: return "google";
    case ENGINE_DUCKDUCKGO: return "duckduckgo";
    case ENGINE_BING: return "bing";
    case ENGINE_ECOSIA: return "ecosia";
    case ENGINE_STARTPAGE: return "startpage";
    case ENGINE_KAGI: return "kagi";
    case ENGINE_BRAVE: return "brave";
    case ENGINE_QWANT: return "qwant";
    }
    return "google";
}

Engine settings_engine_from_name(const char *name) {
    for (guint i = 0; i < G_N_ELEMENTS(engines); i++) {
        if (g_strcmp0(name, settings_engine_name(engines[i])) == 0) return engines[i];
    }
    return ENGINE_GOOGLE;
}

const char *settings_engine_template(Engine engine) {
    switch (engine) {
    case ENGINE_GOOGLE: return "https://www.google.com/search?q=%s";
    case ENGINE_DUCKDUCKGO: return "https://duckduckgo.com/?q=%s";
    case ENGINE_BING: return "https://www.bing.com/search?q=%s";
    case ENGINE_ECOSIA: return "https://www.ecosia.org/search?q=%s";
    case ENGINE_STARTPAGE: return "https://www.startpage.com/sp/search?query=%s";
    case ENGINE_KAGI: return "https://kagi.com/search?q=%s";
    case ENGINE_BRAVE: return "https://search.brave.com/search?q=%s";
    case ENGINE_QWANT: return "https://www.qwant.com/?q=%s";
    }
    return "https://www.google.com/search?q=%s";
}

const char *settings_theme_name(Theme theme) {
    switch (theme) {
    case THEME_SYSTEM: return "system";
    case THEME_LIGHT: return "light";
    case THEME_DARK: return "dark";
    }
    return "system";
}

Theme settings_theme_from_name(const char *name) {
    if (g_strcmp0(name, "light") == 0) return THEME_LIGHT;
    if (g_strcmp0(name, "dark") == 0) return THEME_DARK;
    return THEME_SYSTEM;
}

const char *settings_layout_name(WindowLayout layout) {
    switch (layout) {
    case LAYOUT_SIDEBAR: return "sidebar";
    case LAYOUT_TOP_TABS: return "top";
    }
    return "sidebar";
}

WindowLayout settings_layout_from_name(const char *name) {
    if (g_strcmp0(name, "top") == 0) return LAYOUT_TOP_TABS;
    return LAYOUT_SIDEBAR;
}

const char *settings_scrollbar_style_name(ScrollbarStyle style) {
    switch (style) {
    case SCROLLBARS_OVERLAY: return "overlay";
    case SCROLLBARS_HIDDEN: return "hidden";
    case SCROLLBARS_SYSTEM: break;
    }
    return "system";
}

ScrollbarStyle settings_scrollbar_style_from_name(const char *name) {
    if (g_strcmp0(name, "overlay") == 0) return SCROLLBARS_OVERLAY;
    if (g_strcmp0(name, "hidden") == 0) return SCROLLBARS_HIDDEN;
    return SCROLLBARS_SYSTEM;
}

// Pages get these through a user style sheet; scroll.js toggles
// html.search-scrolling for a short while on each scroll so the thumb
// stays faint until the page is actually scrolled.
const char *settings_scrollbars_css(ScrollbarStyle style) {
    if (style == SCROLLBARS_OVERLAY) {
        return
            "::-webkit-scrollbar { width: 10px; height: 10px; }\n"
            "::-webkit-scrollbar-track { background: transparent; }\n"
            "::-webkit-scrollbar-corner { background: transparent; }\n"
            "::-webkit-scrollbar-thumb {\n"
            "  background-color: rgba(128,128,128,0.16);\n"
            "  border-radius: 999px; border: 2px solid transparent;\n"
            "  background-clip: content-box;\n"
            "  transition: background-color 0.35s ease;\n"
            "}\n"
            "html.search-scrolling::-webkit-scrollbar-thumb,\n"
            "::-webkit-scrollbar-thumb:hover {\n"
            "  background-color: rgba(128,128,128,0.65);\n"
            "}\n";
    }
    if (style == SCROLLBARS_HIDDEN) {
        return
            "html { scrollbar-width: none; }\n"
            "::-webkit-scrollbar { width: 0; height: 0; display: none !important; }\n";
    }
    return NULL;
}

const char *settings_newtab_bg_name(NewTabBackground bg) {
    switch (bg) {
    case NEWTAB_BG_PLAIN: return "plain";
    case NEWTAB_BG_COLOR: return "color";
    case NEWTAB_BG_GRADIENT: return "gradient";
    case NEWTAB_BG_MURAL: return "mural";
    case NEWTAB_BG_STICKERS: return "stickers";
    case NEWTAB_BG_IMAGE: return "image";
    }
    return "plain";
}

NewTabBackground settings_newtab_bg_from_name(const char *name) {
    if (g_strcmp0(name, "color") == 0) return NEWTAB_BG_COLOR;
    if (g_strcmp0(name, "gradient") == 0) return NEWTAB_BG_GRADIENT;
    if (g_strcmp0(name, "mural") == 0) return NEWTAB_BG_MURAL;
    if (g_strcmp0(name, "stickers") == 0) return NEWTAB_BG_STICKERS;
    if (g_strcmp0(name, "image") == 0) return NEWTAB_BG_IMAGE;
    return NEWTAB_BG_PLAIN;
}

gboolean settings_valid_hex_color(const char *color) {
    if (color == NULL || color[0] != '#' || strlen(color) != 7) return FALSE;
    for (int i = 1; i < 7; i++) {
        if (!g_ascii_isxdigit(color[i])) return FALSE;
    }
    return TRUE;
}

const char *settings_darken_light_pages_css(void) {
    return
        "@media (prefers-color-scheme: light) {\n"
        "  html { filter: invert(1) hue-rotate(180deg) !important; background: #ffffff !important; }\n"
        "  img, picture, video, canvas, svg { filter: invert(1) hue-rotate(180deg) !important; }\n"
        "}\n";
}

static const BackgroundPreset gradients[] = {
    {"dusk", "Dusk",
     "background-color:#0f2027;background-image:linear-gradient(135deg,#0f2027 0%,#203a43 45%,#2c5364 100%);"},
    {"dawn", "Dawn",
     "background-color:#ffecd2;background-image:linear-gradient(135deg,#ffecd2 0%,#fcb69f 100%);"},
    {"ocean", "Ocean",
     "background-color:#1e3c72;background-image:linear-gradient(135deg,#1e3c72 0%,#2a5298 100%);"},
    {"forest", "Forest",
     "background-color:#134e5e;background-image:linear-gradient(135deg,#134e5e 0%,#71b280 100%);"},
    {"plum", "Plum",
     "background-color:#41295a;background-image:linear-gradient(135deg,#41295a 0%,#2f0743 100%);"},
};

static const BackgroundPreset murals[] = {
    {"stars", "Stars",
     "background-color:#0b1020;background-image:radial-gradient(circle,rgba(255,255,255,.75) 1px,transparent 1.7px),"
     "radial-gradient(circle,rgba(255,255,255,.45) 1px,transparent 1.7px),"
     "linear-gradient(160deg,#0b1020 0%,#1b2a4a 100%);"
     "background-size:72px 72px,113px 113px,cover;background-position:0 0,29px 41px,center;"},
    {"dunes", "Dunes",
     "background-color:#e8c9a0;background-image:radial-gradient(ellipse at 20% 100%,#c98b5a 0 36%,transparent 37%),"
     "radial-gradient(ellipse at 80% 105%,#b36b46 0 42%,transparent 43%),"
     "linear-gradient(180deg,#f6d7b0 0%,#e8b88a 100%);background-size:cover;"},
    {"rings", "Rings",
     "background-color:#10243e;background-image:repeating-radial-gradient(circle at 50% 50%,"
     "rgba(120,180,255,.18) 0 2px,transparent 2px 28px),"
     "linear-gradient(160deg,#0d1b2a 0%,#1b3a5c 100%);"},
    {"grid", "Grid",
     "background-color:#161b22;background-image:linear-gradient(rgba(255,255,255,.08) 1px,transparent 1px),"
     "linear-gradient(90deg,rgba(255,255,255,.08) 1px,transparent 1px),"
     "radial-gradient(circle at 50% 30%,#243447,#0f141b);"
     "background-size:32px 32px,32px 32px,cover;"},
    {"aurora", "Aurora",
     "background-color:#0d1b2a;background-image:radial-gradient(ellipse at 20% 20%,rgba(0,255,200,.35),transparent 55%),"
     "radial-gradient(ellipse at 80% 30%,rgba(120,80,255,.4),transparent 55%),"
     "radial-gradient(ellipse at 45% 85%,rgba(255,120,180,.28),transparent 60%),"
     "linear-gradient(160deg,#0a1220 0%,#152238 100%);"},
};

static const char *color_presets[] = {
    "#34495e", "#1e3a5f", "#3d5a40", "#5b3a5e", "#7a4a2b", "#2f2f33",
};

// The ten sticker packs, in the order the Appearance page lists them. Their
// artwork and colours live in data/stickers.js; the ids must match.
static const StickerPack sticker_packs[] = {
    {"space", "Space"},
    {"roadTrip", "Road Trip"},
    {"ocean", "Ocean"},
    {"jungle", "Jungle"},
    {"streetFood", "Street Food"},
    {"retroTech", "Retro Tech"},
    {"weather", "Weather"},
    {"music", "Music"},
    {"wonders", "Wonders"},
    {"search", "Search"},
};

gsize settings_gradient_count(void) { return G_N_ELEMENTS(gradients); }
const BackgroundPreset *settings_gradient_at(gsize index) {
    return index < G_N_ELEMENTS(gradients) ? &gradients[index] : NULL;
}
const BackgroundPreset *settings_gradient_find(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(gradients); i++) {
        if (g_strcmp0(gradients[i].id, id) == 0) return &gradients[i];
    }
    return NULL;
}
gsize settings_mural_count(void) { return G_N_ELEMENTS(murals); }
const BackgroundPreset *settings_mural_at(gsize index) {
    return index < G_N_ELEMENTS(murals) ? &murals[index] : NULL;
}
const BackgroundPreset *settings_mural_find(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(murals); i++) {
        if (g_strcmp0(murals[i].id, id) == 0) return &murals[i];
    }
    return NULL;
}
gsize settings_color_preset_count(void) { return G_N_ELEMENTS(color_presets); }
gsize settings_sticker_pack_count(void) { return G_N_ELEMENTS(sticker_packs); }
const StickerPack *settings_sticker_pack_at(gsize index) {
    return index < G_N_ELEMENTS(sticker_packs) ? &sticker_packs[index] : NULL;
}
const StickerPack *settings_sticker_pack_find(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(sticker_packs); i++) {
        if (g_strcmp0(sticker_packs[i].id, id) == 0) return &sticker_packs[i];
    }
    return NULL;
}
const char *settings_color_preset_at(gsize index) {
    return index < G_N_ELEMENTS(color_presets) ? color_presets[index] : NULL;
}

static gboolean safe_image_data_uri(const char *uri) {
    if (uri == NULL || !g_str_has_prefix(uri, "data:image/")) return FALSE;
    for (const char *p = uri; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (g_ascii_isalnum(c)) continue;
        if (strchr("+/=;:,-._", c) != NULL) continue;
        return FALSE;
    }
    return TRUE;
}

char *settings_newtab_css(const Settings *settings, gboolean dark, const char *image_data_uri) {
    const char *fallback = dark ? "#1c1c1c" : "#ffffff";
    GString *css = g_string_new(NULL);
    NewTabBackground bg = settings ? settings->newtab_bg : NEWTAB_BG_PLAIN;
    switch (bg) {
    case NEWTAB_BG_COLOR: {
        const char *color = settings && settings_valid_hex_color(settings->newtab_color)
                                ? settings->newtab_color
                                : SETTINGS_DEFAULT_NEWTAB_COLOR;
        g_string_append_printf(css, "background-color:%s;", color);
        break;
    }
    case NEWTAB_BG_GRADIENT: {
        const BackgroundPreset *p = settings ? settings_gradient_find(settings->newtab_gradient) : NULL;
        if (p == NULL) p = &gradients[0];
        g_string_append(css, p->css);
        break;
    }
    case NEWTAB_BG_MURAL: {
        const BackgroundPreset *p = settings ? settings_mural_find(settings->newtab_mural) : NULL;
        if (p == NULL) p = &murals[0];
        g_string_append(css, p->css);
        break;
    }
    case NEWTAB_BG_STICKERS:
        // The canvas (data/stickers.js) paints the pack's ground colour and
        // the stickers; the body keeps the plain ground until it does.
        g_string_append_printf(css, "background-color:%s;", fallback);
        break;
    case NEWTAB_BG_IMAGE:
        if (safe_image_data_uri(image_data_uri)) {
            g_string_append_printf(css,
                                   "background-color:#111111;background-image:url(\"%s\");"
                                   "background-size:cover;background-position:center;background-repeat:no-repeat;",
                                   image_data_uri);
        } else {
            g_string_append_printf(css, "background-color:%s;", fallback);
        }
        break;
    case NEWTAB_BG_PLAIN:
    default:
        g_string_append_printf(css, "background-color:%s;", fallback);
        break;
    }
    return g_string_free(css, FALSE);
}

const char *settings_reader_theme_name(ReaderTheme theme) {
    switch (theme) {
    case READER_THEME_LIGHT: return "light";
    case READER_THEME_DARK: return "dark";
    case READER_THEME_SEPIA: return "sepia";
    case READER_THEME_AUTO: return "auto";
    }
    return "auto";
}

ReaderTheme settings_reader_theme_from_name(const char *name) {
    if (g_strcmp0(name, "light") == 0) return READER_THEME_LIGHT;
    if (g_strcmp0(name, "dark") == 0) return READER_THEME_DARK;
    if (g_strcmp0(name, "sepia") == 0) return READER_THEME_SEPIA;
    return READER_THEME_AUTO;
}

// Puts every field back to its default. Safe on a zeroed struct and on one in
// use (the owned strings are freed); the path is left alone.
static void settings_defaults(Settings *s) {
    s->engine = ENGINE_GOOGLE;
    s->block_ads = TRUE;
    s->restore_session = TRUE;
    s->sidebar = TRUE;
    s->layout = LAYOUT_SIDEBAR;
    s->sidebar_icons_only = FALSE;
    s->sidebar_show_newtab = TRUE;
    s->sidebar_show_bookmarks = TRUE;
    s->sidebar_show_downloads = TRUE;
    s->sidebar_show_profile = TRUE;
    s->fullscreen_hide_sidebar = TRUE;
    s->high_contrast_tabs = FALSE;
    s->roomy_tabs = FALSE;
    s->reduced_motion = FALSE;
    s->focus_rings = TRUE;
    s->tidy_titles = FALSE;
    s->bookmarks_bar = TRUE;
    s->bookmarks_bar_icons = FALSE;
    s->block_popups = TRUE;
    s->custom_filters = TRUE;
    s->suggest = FALSE;
    s->clean_links = TRUE;
    s->omnibox_commands = TRUE;
    s->go_to_selection = TRUE;
    s->web_inspector = TRUE;
    s->developer_local = TRUE;
    s->encrypt_at_rest = FALSE;
    s->theme = THEME_SYSTEM;
    s->reduce_motion = FALSE;
    s->scrollbars = SCROLLBARS_SYSTEM;
    s->glass = FALSE;
    s->newtab_bg = NEWTAB_BG_PLAIN;
    g_free(s->newtab_color);
    s->newtab_color = g_strdup(SETTINGS_DEFAULT_NEWTAB_COLOR);
    g_free(s->newtab_gradient);
    s->newtab_gradient = g_strdup("dusk");
    g_free(s->newtab_mural);
    s->newtab_mural = g_strdup("stars");
    g_free(s->newtab_pack);
    s->newtab_pack = g_strdup("space");
    s->newtab_density = 0.5;
    s->newtab_scale = 0.5;
    g_free(s->newtab_image);
    s->newtab_image = g_strdup("");
    s->darken_light_pages = FALSE;
    s->standard_menu = FALSE;
    g_free(s->proxy);
    s->proxy = g_strdup("");
    s->warn_download_duplicates = TRUE;
    s->ask_where_to_save = FALSE;
    s->remember_download_folder = FALSE;
    s->always_show_downloads = FALSE;
    s->show_screenshots = FALSE;
    s->download_notifications = TRUE;
    s->mailto_handler_enabled = FALSE;
    g_free(s->webmail_url);
    s->webmail_url = g_strdup("");
    g_free(s->last_download_dir);
    s->last_download_dir = g_strdup("");
    s->translate_enabled = TRUE;
    g_free(s->translate_target);
    s->translate_target = g_strdup(TRANSLATE_DEFAULT_TARGET);
    g_free(s->translate_endpoint);
    s->translate_endpoint = g_strdup(TRANSLATE_DEFAULT_ENDPOINT);
    s->ai_enabled = FALSE;
    g_free(s->ai_endpoint);
    s->ai_endpoint = g_strdup(AI_DEFAULT_ENDPOINT);
    g_free(s->ai_model);
    s->ai_model = g_strdup(AI_DEFAULT_MODEL);
    s->ai_local_engine = FALSE;
    s->agent_enabled = FALSE;
    s->scripting_enabled = FALSE;
    s->tab_sleep_enabled = TRUE;
    s->tab_sleep_minutes = 30;
    s->tab_sleep_max_tabs = 12;
    s->reader_font_size = READER_FONT_DEFAULT;
    s->reader_line_width = READER_WIDTH_DEFAULT;
    s->reader_theme = READER_THEME_AUTO;
    s->welcomed = FALSE;
    s->first_run = FALSE;
    s->check_for_updates = TRUE;
    s->update_interval_hours = 24;
    s->update_channel = UPDATE_CHANNEL_STABLE;
    g_free(s->update_target_version);
    s->update_target_version = g_strdup("");
    s->update_require_signature = TRUE;
}

void settings_reset_defaults(Settings *s) {
    if (s == NULL) return;
    settings_defaults(s);
}

gboolean settings_reduced_motion(const Settings *s) {
    return s != NULL && (s->reduce_motion || s->reduced_motion);
}

static const char *update_channel_text(UpdateChannel channel) {
    return channel == UPDATE_CHANNEL_BETA ? "beta" : "stable";
}

static UpdateChannel update_channel_from_text(const char *text) {
    if (text != NULL && g_ascii_strcasecmp(text, "beta") == 0) return UPDATE_CHANNEL_BETA;
    return UPDATE_CHANNEL_STABLE;
}

// Same semver shape as updater_version_is_valid(): numeric core up to
// major.minor.patch, optional -prerelease and +build metadata, nothing else.
static gboolean update_version_text_valid(const char *text) {
    if (text == NULL || text[0] == '\0') return FALSE;
    const char *p = text;
    if (*p == 'v' || *p == 'V') p++;
    int parts = 0;
    while (parts < 3) {
        if (!g_ascii_isdigit(*p)) {
            if (parts == 0) return FALSE;
            break;
        }
        while (g_ascii_isdigit(*p)) p++;
        parts++;
        if (parts < 3) {
            if (*p == '.') {
                p++;
                if (!g_ascii_isdigit(*p)) return FALSE;
            } else {
                break;
            }
        }
    }
    if (parts == 0) return FALSE;
    if (parts == 3 && *p == '.') return FALSE;
    if (*p == '-') {
        p++;
        const char *start = p;
        while (*p != '\0' && *p != '+') p++;
        if (p == start) return FALSE;
        for (const char *q = start; q < p; q++) {
            if (!(g_ascii_isalnum(*q) || *q == '-' || *q == '.')) return FALSE;
        }
    }
    if (*p == '+') {
        p++;
        const char *start = p;
        while (*p != '\0') p++;
        if (p == start) return FALSE;
        for (const char *q = start; q < p; q++) {
            if (!(g_ascii_isalnum(*q) || *q == '-' || *q == '.')) return FALSE;
        }
    }
    return *p == '\0';
}

static gboolean read_bool(GKeyFile *file, const char *key, gboolean fallback) {
    GError *error = NULL;
    gboolean value = g_key_file_get_boolean(file, "general", key, &error);
    if (error != NULL) {
        g_error_free(error);
        return fallback;
    }
    return value;
}

static void read_string(GKeyFile *file, const char *key, char **slot) {
    char *value = g_key_file_get_string(file, "general", key, NULL);
    if (value == NULL) return;
    g_free(*slot);
    *slot = value;
}

// A 0..1 knob kept as a double; missing, malformed or out-of-range values
// leave the fallback (out-of-range numbers are clamped).
static double read_unit_double(GKeyFile *file, const char *key, double fallback) {
    GError *error = NULL;
    double value = g_key_file_get_double(file, "general", key, &error);
    if (error != NULL) {
        g_error_free(error);
        return fallback;
    }
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    return value;
}

static void settings_apply_file(Settings *s, GKeyFile *file) {
    char *engine = g_key_file_get_string(file, "general", "engine", NULL);
    if (engine) {
        s->engine = settings_engine_from_name(engine);
        g_free(engine);
    }
    char *theme = g_key_file_get_string(file, "general", "theme", NULL);
    if (theme) {
        s->theme = settings_theme_from_name(theme);
        g_free(theme);
    }
    char *layout = g_key_file_get_string(file, "general", "layout", NULL);
    if (layout) {
        s->layout = settings_layout_from_name(layout);
        g_free(layout);
    }
    char *scrollbars = g_key_file_get_string(file, "general", "scrollbar-style", NULL);
    if (scrollbars) {
        s->scrollbars = settings_scrollbar_style_from_name(scrollbars);
        g_free(scrollbars);
    }
    char *newtab_bg = g_key_file_get_string(file, "general", "newtab-background", NULL);
    if (newtab_bg) {
        s->newtab_bg = settings_newtab_bg_from_name(newtab_bg);
        g_free(newtab_bg);
    }
    char *newtab_color = g_key_file_get_string(file, "general", "newtab-color", NULL);
    if (newtab_color) {
        if (settings_valid_hex_color(newtab_color)) {
            g_free(s->newtab_color);
            s->newtab_color = newtab_color;
        } else {
            g_free(newtab_color);
        }
    }
    char *newtab_gradient = g_key_file_get_string(file, "general", "newtab-gradient", NULL);
    if (newtab_gradient) {
        if (settings_gradient_find(newtab_gradient) != NULL) {
            g_free(s->newtab_gradient);
            s->newtab_gradient = newtab_gradient;
        } else {
            g_free(newtab_gradient);
        }
    }
    char *newtab_mural = g_key_file_get_string(file, "general", "newtab-mural", NULL);
    if (newtab_mural) {
        if (settings_mural_find(newtab_mural) != NULL) {
            g_free(s->newtab_mural);
            s->newtab_mural = newtab_mural;
        } else {
            g_free(newtab_mural);
        }
    }
    char *newtab_pack = g_key_file_get_string(file, "general", "newtab-pack", NULL);
    if (newtab_pack) {
        if (settings_sticker_pack_find(newtab_pack) != NULL) {
            g_free(s->newtab_pack);
            s->newtab_pack = newtab_pack;
        } else {
            g_free(newtab_pack);
        }
    }
    s->newtab_density = read_unit_double(file, "newtab-density", s->newtab_density);
    s->newtab_scale = read_unit_double(file, "newtab-scale", s->newtab_scale);
    read_string(file, "newtab-image", &s->newtab_image);
    read_string(file, "proxy", &s->proxy);
    char *translate_target = g_key_file_get_string(file, "general", "translate-target", NULL);
    if (translate_target) {
        if (translate_language_known(translate_target)) {
            g_free(s->translate_target);
            s->translate_target = translate_target;
        } else {
            g_free(translate_target);
        }
    }
    read_string(file, "translate-endpoint", &s->translate_endpoint);
    read_string(file, "ai-endpoint", &s->ai_endpoint);
    read_string(file, "ai-model", &s->ai_model);

    s->block_ads = read_bool(file, "block-ads", s->block_ads);
    s->restore_session = read_bool(file, "restore-session", s->restore_session);
    s->sidebar = read_bool(file, "sidebar", s->sidebar);
    s->sidebar_icons_only = read_bool(file, "sidebar-icons-only", s->sidebar_icons_only);
    s->sidebar_show_newtab = read_bool(file, "sidebar-newtab", s->sidebar_show_newtab);
    s->sidebar_show_bookmarks = read_bool(file, "sidebar-bookmarks", s->sidebar_show_bookmarks);
    s->sidebar_show_downloads = read_bool(file, "sidebar-downloads", s->sidebar_show_downloads);
    s->sidebar_show_profile = read_bool(file, "sidebar-profile", s->sidebar_show_profile);
    s->fullscreen_hide_sidebar =
        read_bool(file, "fullscreen-hide-sidebar", s->fullscreen_hide_sidebar);
    s->high_contrast_tabs = read_bool(file, "high-contrast-tabs", s->high_contrast_tabs);
    s->roomy_tabs = read_bool(file, "roomy-tabs", s->roomy_tabs);
    s->reduced_motion = read_bool(file, "reduced-motion", s->reduced_motion);
    s->focus_rings = read_bool(file, "focus-rings", s->focus_rings);
    s->tidy_titles = read_bool(file, "tidy-titles", s->tidy_titles);
    s->bookmarks_bar = read_bool(file, "bookmarks-bar", s->bookmarks_bar);
    s->bookmarks_bar_icons = read_bool(file, "bookmarks-bar-icons", s->bookmarks_bar_icons);
    s->warn_download_duplicates =
        read_bool(file, "warn-download-duplicates", s->warn_download_duplicates);
    s->ask_where_to_save = read_bool(file, "ask-where-to-save", s->ask_where_to_save);
    s->remember_download_folder =
        read_bool(file, "remember-download-folder", s->remember_download_folder);
    s->always_show_downloads =
        read_bool(file, "always-show-downloads", s->always_show_downloads);
    s->show_screenshots = read_bool(file, "show-screenshots", s->show_screenshots);
    s->download_notifications =
        read_bool(file, "download-notifications", s->download_notifications);
    s->mailto_handler_enabled =
        read_bool(file, "mailto-handler", s->mailto_handler_enabled);
    read_string(file, "webmail-url", &s->webmail_url);
    read_string(file, "last-download-dir", &s->last_download_dir);
    s->block_popups = read_bool(file, "block-popups", s->block_popups);
    s->custom_filters = read_bool(file, "custom-filters", s->custom_filters);
    s->suggest = read_bool(file, "suggestions", s->suggest);
    s->clean_links = read_bool(file, "clean-links", s->clean_links);
    s->omnibox_commands = read_bool(file, "omnibox-commands", s->omnibox_commands);
    s->go_to_selection = read_bool(file, "go-to-selection", s->go_to_selection);
    s->web_inspector = read_bool(file, "web-inspector", s->web_inspector);
    s->developer_local = read_bool(file, "developer-local", s->developer_local);
    s->encrypt_at_rest = read_bool(file, "encrypt-at-rest", s->encrypt_at_rest);
    s->translate_enabled = read_bool(file, "translate-enabled", s->translate_enabled);
    s->ai_enabled = read_bool(file, "ai-enabled", s->ai_enabled);
    s->ai_local_engine = read_bool(file, "ai-local-engine", s->ai_local_engine);
    s->agent_enabled = read_bool(file, "agent-enabled", s->agent_enabled);
    s->scripting_enabled = read_bool(file, "scripting-enabled", s->scripting_enabled);
    s->darken_light_pages = read_bool(file, "darken-light-pages", s->darken_light_pages);
    s->standard_menu = read_bool(file, "standard-menu", s->standard_menu);
    s->reduce_motion = read_bool(file, "reduce-motion", s->reduce_motion);
    s->glass = read_bool(file, "glass", s->glass);
    s->tab_sleep_enabled = read_bool(file, "tab-sleep-enabled", s->tab_sleep_enabled);
    GError *e = NULL;
    gint minutes = g_key_file_get_integer(file, "general", "tab-sleep-minutes", &e);
    if (e) g_clear_error(&e);
    else if (minutes >= 1 && minutes <= 240) s->tab_sleep_minutes = minutes;
    gint max_tabs = g_key_file_get_integer(file, "general", "tab-sleep-max-tabs", &e);
    if (e) g_clear_error(&e);
    else if (max_tabs >= 2 && max_tabs <= 100) s->tab_sleep_max_tabs = max_tabs;
    gint font_size = g_key_file_get_integer(file, "general", "reader-font-size", &e);
    if (e) g_clear_error(&e);
    else {
        if (font_size < READER_FONT_MIN) font_size = READER_FONT_MIN;
        if (font_size > READER_FONT_MAX) font_size = READER_FONT_MAX;
        s->reader_font_size = (int)font_size;
    }
    gint line_width = g_key_file_get_integer(file, "general", "reader-line-width", &e);
    if (e) g_clear_error(&e);
    else {
        if (line_width < READER_WIDTH_MIN) line_width = READER_WIDTH_MIN;
        if (line_width > READER_WIDTH_MAX) line_width = READER_WIDTH_MAX;
        s->reader_line_width = (int)line_width;
    }
    char *reader_theme = g_key_file_get_string(file, "general", "reader-theme", NULL);
    if (reader_theme) {
        s->reader_theme = settings_reader_theme_from_name(reader_theme);
        g_free(reader_theme);
    }
    s->welcomed = read_bool(file, "welcomed", s->welcomed);
    s->check_for_updates = read_bool(file, "check-for-updates", s->check_for_updates);
    gint update_hours = g_key_file_get_integer(file, "general", "update-interval-hours", &e);
    if (e) g_clear_error(&e);
    else {
        if (update_hours < 1) update_hours = 1;
        if (update_hours > 168) update_hours = 168;
        s->update_interval_hours = (int)update_hours;
    }
    char *update_channel = g_key_file_get_string(file, "general", "update-channel", NULL);
    if (update_channel != NULL) {
        s->update_channel = update_channel_from_text(update_channel);
        g_free(update_channel);
    }
    char *update_target = g_key_file_get_string(file, "general", "update-target-version", NULL);
    if (update_target != NULL) {
        char *trimmed = g_strstrip(update_target);
        g_free(s->update_target_version);
        s->update_target_version = update_version_text_valid(trimmed) ? g_strdup(trimmed) : g_strdup("");
        g_free(update_target);
    }
    s->update_require_signature = read_bool(file, "update-require-signature",
                                            s->update_require_signature);
}

Settings *settings_open(const char *path) {
    return settings_open_ex(path, NULL);
}

Settings *settings_open_ex(const char *path, const guint8 key[32]) {
    Settings *s = g_new0(Settings, 1);
    s->path = g_strdup(path);
    settings_defaults(s);
    gboolean existed = g_file_test(path, G_FILE_TEST_EXISTS);

    char *contents = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    if (atrest_read_text(path, key, key != NULL, &contents, &len, &read_error)) {
        if (contents != NULL) {
            GKeyFile *file = g_key_file_new();
            GError *error = NULL;
            if (g_key_file_load_from_data(file, contents, len, G_KEY_FILE_NONE, &error)) {
                settings_apply_file(s, file);
            }
            if (error != NULL) g_error_free(error);
            g_key_file_free(file);
        }
        g_free(contents);
        if (key != NULL) {
            memcpy(s->atrest_key, key, sizeof s->atrest_key);
            s->atrest_key_set = TRUE;
        }
    } else {
        if (read_error != NULL) {
            gboolean missing = g_error_matches(read_error, G_FILE_ERROR, G_FILE_ERROR_NOENT) ||
                               g_error_matches(read_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
            if (!missing) {
                g_warning("search: could not read settings from %s: %s", path, read_error->message);
                // A sealed file we cannot open must not be replaced by plain text.
                if (atrest_file_is_encrypted(path)) s->atrest_locked = TRUE;
            }
            g_error_free(read_error);
        }
    }
    s->first_run = !existed;
    return s;
}

void settings_set_encryption(Settings *s, const guint8 key[32], gboolean encrypt) {
    if (s == NULL) return;
    if (s->atrest_key_set) memset(s->atrest_key, 0, sizeof s->atrest_key);
    s->atrest_key_set = FALSE;
    s->encrypt_at_rest = encrypt ? TRUE : FALSE;
    if (encrypt && key != NULL) {
        memcpy(s->atrest_key, key, sizeof s->atrest_key);
        s->atrest_key_set = TRUE;
    }
}

static void settings_fill_file(const Settings *s, GKeyFile *file) {
    g_key_file_set_string(file, "general", "engine", settings_engine_name(s->engine));
    g_key_file_set_string(file, "general", "theme", settings_theme_name(s->theme));
    g_key_file_set_string(file, "general", "newtab-background", settings_newtab_bg_name(s->newtab_bg));
    g_key_file_set_string(file, "general", "newtab-color",
                          settings_valid_hex_color(s->newtab_color) ? s->newtab_color
                                                                     : SETTINGS_DEFAULT_NEWTAB_COLOR);
    g_key_file_set_string(file, "general", "newtab-gradient",
                          s->newtab_gradient ? s->newtab_gradient : "dusk");
    g_key_file_set_string(file, "general", "newtab-mural",
                          s->newtab_mural ? s->newtab_mural : "stars");
    g_key_file_set_string(file, "general", "newtab-pack",
                          s->newtab_pack ? s->newtab_pack : "space");
    double density = s->newtab_density < 0 ? 0 : (s->newtab_density > 1 ? 1 : s->newtab_density);
    double scale = s->newtab_scale < 0 ? 0 : (s->newtab_scale > 1 ? 1 : s->newtab_scale);
    g_key_file_set_double(file, "general", "newtab-density", density);
    g_key_file_set_double(file, "general", "newtab-scale", scale);
    g_key_file_set_string(file, "general", "newtab-image", s->newtab_image ? s->newtab_image : "");
    g_key_file_set_boolean(file, "general", "darken-light-pages", s->darken_light_pages);
    g_key_file_set_boolean(file, "general", "standard-menu", s->standard_menu);
    g_key_file_set_string(file, "general", "proxy", s->proxy ? s->proxy : "");
    g_key_file_set_boolean(file, "general", "block-ads", s->block_ads);
    g_key_file_set_boolean(file, "general", "restore-session", s->restore_session);
    g_key_file_set_boolean(file, "general", "sidebar", s->sidebar);
    g_key_file_set_string(file, "general", "layout", settings_layout_name(s->layout));
    g_key_file_set_string(file, "general", "scrollbar-style",
                          settings_scrollbar_style_name(s->scrollbars));
    g_key_file_set_boolean(file, "general", "fullscreen-hide-sidebar", s->fullscreen_hide_sidebar);
    g_key_file_set_boolean(file, "general", "reduce-motion", s->reduce_motion);
    g_key_file_set_boolean(file, "general", "glass", s->glass);
    g_key_file_set_boolean(file, "general", "sidebar-icons-only", s->sidebar_icons_only);
    g_key_file_set_boolean(file, "general", "sidebar-newtab", s->sidebar_show_newtab);
    g_key_file_set_boolean(file, "general", "sidebar-bookmarks", s->sidebar_show_bookmarks);
    g_key_file_set_boolean(file, "general", "sidebar-downloads", s->sidebar_show_downloads);
    g_key_file_set_boolean(file, "general", "sidebar-profile", s->sidebar_show_profile);
    g_key_file_set_boolean(file, "general", "high-contrast-tabs", s->high_contrast_tabs);
    g_key_file_set_boolean(file, "general", "roomy-tabs", s->roomy_tabs);
    g_key_file_set_boolean(file, "general", "reduced-motion", s->reduced_motion);
    g_key_file_set_boolean(file, "general", "focus-rings", s->focus_rings);
    g_key_file_set_boolean(file, "general", "tidy-titles", s->tidy_titles);
    g_key_file_set_boolean(file, "general", "bookmarks-bar", s->bookmarks_bar);
    g_key_file_set_boolean(file, "general", "bookmarks-bar-icons", s->bookmarks_bar_icons);
    g_key_file_set_boolean(file, "general", "warn-download-duplicates", s->warn_download_duplicates);
    g_key_file_set_boolean(file, "general", "ask-where-to-save", s->ask_where_to_save);
    g_key_file_set_boolean(file, "general", "remember-download-folder", s->remember_download_folder);
    g_key_file_set_boolean(file, "general", "always-show-downloads", s->always_show_downloads);
    g_key_file_set_boolean(file, "general", "show-screenshots", s->show_screenshots);
    g_key_file_set_boolean(file, "general", "download-notifications", s->download_notifications);
    g_key_file_set_boolean(file, "general", "mailto-handler", s->mailto_handler_enabled);
    g_key_file_set_string(file, "general", "webmail-url", s->webmail_url ? s->webmail_url : "");
    g_key_file_set_string(file, "general", "last-download-dir",
                          s->last_download_dir ? s->last_download_dir : "");
    g_key_file_set_boolean(file, "general", "block-popups", s->block_popups);
    g_key_file_set_boolean(file, "general", "custom-filters", s->custom_filters);
    g_key_file_set_boolean(file, "general", "suggestions", s->suggest);
    g_key_file_set_boolean(file, "general", "clean-links", s->clean_links);
    g_key_file_set_boolean(file, "general", "omnibox-commands", s->omnibox_commands);
    g_key_file_set_boolean(file, "general", "go-to-selection", s->go_to_selection);
    g_key_file_set_boolean(file, "general", "web-inspector", s->web_inspector);
    g_key_file_set_boolean(file, "general", "developer-local", s->developer_local);
    g_key_file_set_boolean(file, "general", "encrypt-at-rest", s->encrypt_at_rest);
    g_key_file_set_boolean(file, "general", "translate-enabled", s->translate_enabled);
    g_key_file_set_string(file, "general", "translate-target",
                          s->translate_target ? s->translate_target : TRANSLATE_DEFAULT_TARGET);
    g_key_file_set_string(file, "general", "translate-endpoint",
                          s->translate_endpoint ? s->translate_endpoint : TRANSLATE_DEFAULT_ENDPOINT);
    g_key_file_set_boolean(file, "general", "ai-enabled", s->ai_enabled);
    g_key_file_set_boolean(file, "general", "ai-local-engine", s->ai_local_engine);
    g_key_file_set_boolean(file, "general", "agent-enabled", s->agent_enabled);
    g_key_file_set_boolean(file, "general", "scripting-enabled", s->scripting_enabled);
    g_key_file_set_string(file, "general", "ai-endpoint",
                          s->ai_endpoint ? s->ai_endpoint : AI_DEFAULT_ENDPOINT);
    g_key_file_set_string(file, "general", "ai-model",
                          s->ai_model ? s->ai_model : AI_DEFAULT_MODEL);
    g_key_file_set_boolean(file, "general", "tab-sleep-enabled", s->tab_sleep_enabled);
    g_key_file_set_integer(file, "general", "tab-sleep-minutes", s->tab_sleep_minutes);
    g_key_file_set_integer(file, "general", "tab-sleep-max-tabs", s->tab_sleep_max_tabs);
    g_key_file_set_integer(file, "general", "reader-font-size", s->reader_font_size);
    g_key_file_set_integer(file, "general", "reader-line-width", s->reader_line_width);
    g_key_file_set_string(file, "general", "reader-theme", settings_reader_theme_name(s->reader_theme));
    g_key_file_set_boolean(file, "general", "welcomed", s->welcomed);
    g_key_file_set_boolean(file, "general", "check-for-updates", s->check_for_updates);
    g_key_file_set_integer(file, "general", "update-interval-hours", s->update_interval_hours);
    g_key_file_set_string(file, "general", "update-channel",
                          update_channel_text(s->update_channel));
    g_key_file_set_string(file, "general", "update-target-version",
                          s->update_target_version ? s->update_target_version : "");
    g_key_file_set_boolean(file, "general", "update-require-signature",
                           s->update_require_signature);
}

char *settings_export_data(const Settings *s, gsize *length) {
    if (s == NULL) return NULL;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "transfer", "version", 1);
    g_key_file_set_string(file, "transfer", "format", "search-settings");
    settings_fill_file(s, file);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    if (length != NULL) *length = len;
    return data;
}

gboolean settings_import_data(Settings *s, const char *data, gsize length, GError **error) {
    if (s == NULL) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No settings to import into.");
        return FALSE;
    }
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_data(file, data, length, G_KEY_FILE_NONE, error)) {
        g_key_file_free(file);
        return FALSE;
    }
    if (!g_key_file_has_group(file, "general")) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Not a Search settings file (missing [general]).");
        g_key_file_free(file);
        return FALSE;
    }
    if (g_key_file_has_group(file, "transfer")) {
        GError *verr = NULL;
        int version = g_key_file_get_integer(file, "transfer", "version", &verr);
        if (verr != NULL) g_error_free(verr);
        else if (version > 1) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                        "Settings file version %d is newer than this Search understands.", version);
            g_key_file_free(file);
            return FALSE;
        }
    }
    settings_defaults(s);
    settings_apply_file(s, file);
    g_key_file_free(file);
    return TRUE;
}

void settings_save(Settings *s) {
    if (s == NULL) return;
    if (s->atrest_locked) {
        g_warning("search: settings.ini is sealed and could not be unlocked; it was not overwritten.");
        return;
    }
    gboolean encrypt = s->encrypt_at_rest && s->atrest_key_set;
    if (s->encrypt_at_rest && !s->atrest_key_set) {
        g_warning("search: at-rest encryption is on but no key is loaded; settings.ini was not written.");
        return;
    }
    GKeyFile *file = g_key_file_new();
    settings_fill_file(s, file);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    GError *error = NULL;
    if (!atrest_write_text(s->path, data, (gssize)len, s->atrest_key, encrypt, &error)) {
        g_warning("search: could not save settings to %s: %s", s->path,
                  error != NULL ? error->message : "unknown error");
        if (error != NULL) g_error_free(error);
    }
    g_free(data);
    g_key_file_free(file);
}

void settings_free(Settings *s) {
    if (s == NULL) return;
    if (s->atrest_key_set) memset(s->atrest_key, 0, sizeof s->atrest_key);
    g_free(s->path);
    g_free(s->newtab_color);
    g_free(s->newtab_gradient);
    g_free(s->newtab_mural);
    g_free(s->newtab_pack);
    g_free(s->newtab_image);
    g_free(s->proxy);
    g_free(s->last_download_dir);
    g_free(s->webmail_url);
    g_free(s->translate_target);
    g_free(s->translate_endpoint);
    g_free(s->ai_endpoint);
    g_free(s->ai_model);
    g_free(s->update_target_version);
    g_free(s);
}
