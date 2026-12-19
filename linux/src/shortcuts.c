#include "shortcuts.h"

#include <string.h>

#include <glib/gstdio.h>
#include <gio/gio.h>

// ── key names ───────────────────────────────────────────────────────────────

static gboolean one_of(const char *name, const char *const *list) {
    for (guint i = 0; list[i] != NULL; i++) {
        if (strcmp(name, list[i]) == 0) return TRUE;
    }
    return FALSE;
}

static gboolean canon_named(const char *name) {
    static const char *const named[] = {
        "left", "right", "up", "down", "return", "delete", "backspace", "tab", "space",
        "escape", "home", "end", "pageup", "pagedown", "comma", "period", "slash",
        "semicolon", "apostrophe", "bracketleft", "bracketright", "minus", "equal",
        "backslash", "grave", NULL,
    };
    return one_of(name, named);
}

static gboolean canon_function(const char *name) {
    if (name[0] != 'f' || name[1] == '\0') return FALSE;
    char *end = NULL;
    long n = strtol(name + 1, &end, 10);
    return end != NULL && *end == '\0' && n >= 1 && n <= 12;
}

// Maps a key as GDK names it, as GTK accelerators spell it or as a person
// types it onto the canonical name. `low` is already lowercase.
static gboolean canonical_key(const char *low, char out[24]) {
    static const struct {
        const char *alias;
        const char *key;
    } aliases[] = {
        {"esc", "escape"}, {"enter", "return"}, {"del", "delete"}, {"pgup", "pageup"},
        {"pgdn", "pagedown"}, {"pgdown", "pagedown"}, {"page_up", "pageup"},
        {"page_down", "pagedown"}, {"iso_left_tab", "tab"}, {"kp_enter", "return"},
        {"kp_add", "equal"}, {"kp_subtract", "minus"},
        {",", "comma"}, {"<", "comma"}, {".", "period"}, {">", "period"},
        {"/", "slash"}, {"?", "slash"}, {";", "semicolon"}, {":", "semicolon"},
        {"'", "apostrophe"}, {"quotedbl", "apostrophe"}, {"[", "bracketleft"},
        {"{", "bracketleft"}, {"braceleft", "bracketleft"}, {"]", "bracketright"},
        {"}", "bracketright"}, {"braceright", "bracketright"},
        {"-", "minus"}, {"_", "minus"}, {"underscore", "minus"},
        {"=", "equal"}, {"+", "equal"}, {"plus", "equal"},
        {"\\", "backslash"}, {"|", "backslash"}, {"bar", "backslash"},
        {"`", "grave"}, {"~", "grave"}, {"asciitilde", "grave"},
        {"exclam", "1"}, {"at", "2"}, {"numbersign", "3"}, {"dollar", "4"},
        {"percent", "5"}, {"asciicircum", "6"}, {"ampersand", "7"}, {"asterisk", "8"},
        {"parenleft", "9"}, {"parenright", "0"},
        {"kp_0", "0"}, {"kp_1", "1"}, {"kp_2", "2"}, {"kp_3", "3"}, {"kp_4", "4"},
        {"kp_5", "5"}, {"kp_6", "6"}, {"kp_7", "7"}, {"kp_8", "8"}, {"kp_9", "9"},
    };
    if (strlen(low) == 1) {
        char ch = low[0];
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            out[0] = ch;
            out[1] = '\0';
            return TRUE;
        }
    }
    if (canon_named(low) || canon_function(low)) {
        g_strlcpy(out, low, 24);
        return TRUE;
    }
    for (guint i = 0; i < G_N_ELEMENTS(aliases); i++) {
        if (strcmp(low, aliases[i].alias) == 0) {
            g_strlcpy(out, aliases[i].key, 24);
            return TRUE;
        }
    }
    return FALSE;
}

// "+" and "=" are one key (⇧= is + on most keyboards, a key of its own on
// others), "-" and "_" too; Shift says nothing about them.
static void normalize_combo(KeyCombo *combo) {
    if (combo == NULL) return;
    for (char *p = combo->key; *p != '\0'; p++) *p = (char)g_ascii_tolower(*p);
    if (strcmp(combo->key, "plus") == 0 || strcmp(combo->key, "equal") == 0) {
        g_strlcpy(combo->key, "equal", sizeof(combo->key));
        combo->mods &= ~SC_SHIFT;
    } else if (strcmp(combo->key, "minus") == 0) {
        combo->mods &= ~SC_SHIFT;
    }
}

gboolean keycombo_parse(const char *text, KeyCombo *out) {
    if (text == NULL || out == NULL) return FALSE;
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0] == '\0' || g_ascii_strcasecmp(trimmed, "none") == 0) {
        g_free(trimmed);
        return FALSE;
    }
    KeyCombo combo = {0};
    gsize len = strlen(trimmed);
    char *work = NULL;
    if (len >= 3 && trimmed[len - 1] == '+' && trimmed[len - 2] == '+') {
        // "Ctrl++": the last "+" is the key itself.
        work = g_strdup_printf("%.*s+plus", (int)(len - 2), trimmed);
    } else {
        work = g_strdup(trimmed);
    }
    g_free(trimmed);
    char **parts = g_strsplit(work, "+", -1);
    gboolean good = TRUE;
    gboolean have_key = FALSE;
    char key[24] = {0};
    for (int i = 0; parts[i] != NULL && good; i++) {
        char *raw = g_strstrip(parts[i]);
        if (raw[0] == '\0') {
            good = FALSE;
            break;
        }
        char *low = g_ascii_strdown(raw, -1);
        guint bit = 0;
        if (strcmp(low, "ctrl") == 0 || strcmp(low, "control") == 0 || strcmp(low, "primary") == 0 ||
            strcmp(low, "cmd") == 0 || strcmp(low, "command") == 0)
            bit = SC_CTRL;
        else if (strcmp(low, "alt") == 0 || strcmp(low, "option") == 0 || strcmp(low, "opt") == 0 ||
                 strcmp(low, "meta") == 0)
            bit = SC_ALT;
        else if (strcmp(low, "shift") == 0)
            bit = SC_SHIFT;
        else if (strcmp(low, "super") == 0 || strcmp(low, "win") == 0 || strcmp(low, "windows") == 0)
            bit = SC_SUPER;
        if (bit != 0) {
            if (have_key) good = FALSE; // modifiers come first
            combo.mods |= bit;
        } else if (have_key || !canonical_key(low, key)) {
            good = FALSE;
        } else {
            have_key = TRUE;
        }
        g_free(low);
    }
    g_strfreev(parts);
    g_free(work);
    if (!good || !have_key) return FALSE;
    g_strlcpy(combo.key, key, sizeof(combo.key));
    normalize_combo(&combo);
    *out = combo;
    return TRUE;
}

static void append_mods(GString *out, guint mods, const char *ctrl, const char *alt, const char *shift,
                        const char *super) {
    if (mods & SC_CTRL) g_string_append(out, ctrl);
    if (mods & SC_ALT) g_string_append(out, alt);
    if (mods & SC_SHIFT) g_string_append(out, shift);
    if (mods & SC_SUPER) g_string_append(out, super);
}

static void serialized_key(const char *key, char out[24]) {
    if (key[0] == '\0') {
        out[0] = '\0';
        return;
    }
    if (key[1] == '\0') {
        out[0] = (char)g_ascii_toupper(key[0]);
        out[1] = '\0';
        return;
    }
    if (key[0] == 'f' && canon_function(key)) {
        g_snprintf(out, 24, "F%s", key + 1);
        return;
    }
    static const struct {
        const char *key;
        const char *shown;
    } named[] = {
        {"left", "Left"}, {"right", "Right"}, {"up", "Up"}, {"down", "Down"},
        {"return", "Return"}, {"delete", "Delete"}, {"backspace", "Backspace"},
        {"tab", "Tab"}, {"space", "Space"}, {"escape", "Escape"}, {"home", "Home"},
        {"end", "End"}, {"pageup", "Pageup"}, {"pagedown", "Pagedown"},
        {"comma", "Comma"}, {"period", "Period"}, {"slash", "Slash"},
        {"semicolon", "Semicolon"}, {"apostrophe", "Apostrophe"},
        {"bracketleft", "Bracketleft"}, {"bracketright", "Bracketright"},
        {"minus", "Minus"}, {"equal", "Equal"}, {"backslash", "Backslash"},
        {"grave", "Grave"},
    };
    for (guint i = 0; i < G_N_ELEMENTS(named); i++) {
        if (strcmp(key, named[i].key) == 0) {
            g_strlcpy(out, named[i].shown, 24);
            return;
        }
    }
    g_strlcpy(out, key, 24);
}

char *keycombo_to_string(KeyCombo combo) {
    if (combo.key[0] == '\0') return g_strdup("");
    GString *out = g_string_new(NULL);
    append_mods(out, combo.mods, "Ctrl+", "Alt+", "Shift+", "Super+");
    char key[24];
    serialized_key(combo.key, key);
    g_string_append(out, key);
    return g_string_free(out, FALSE);
}

char *keycombo_display(KeyCombo combo) {
    if (combo.key[0] == '\0') return g_strdup("None");
    GString *out = g_string_new(NULL);
    append_mods(out, combo.mods, "Ctrl+", "Alt+", "Shift+", "Super+");
    const char *key = combo.key;
    if (strcmp(key, "left") == 0) g_string_append(out, "\xe2\x86\x90");
    else if (strcmp(key, "right") == 0) g_string_append(out, "\xe2\x86\x92");
    else if (strcmp(key, "up") == 0) g_string_append(out, "\xe2\x86\x91");
    else if (strcmp(key, "down") == 0) g_string_append(out, "\xe2\x86\x93");
    else if (strcmp(key, "return") == 0) g_string_append(out, "\xe2\x86\xa9");
    else if (strcmp(key, "delete") == 0) g_string_append(out, "\xe2\x8c\xab");
    else if (strcmp(key, "space") == 0) g_string_append(out, "Space");
    else if (strcmp(key, "escape") == 0) g_string_append(out, "Esc");
    else if (strcmp(key, "tab") == 0) g_string_append(out, "Tab");
    else if (strcmp(key, "pageup") == 0) g_string_append(out, "PgUp");
    else if (strcmp(key, "pagedown") == 0) g_string_append(out, "PgDn");
    else if (strcmp(key, "comma") == 0) g_string_append(out, ",");
    else if (strcmp(key, "period") == 0) g_string_append(out, ".");
    else if (strcmp(key, "slash") == 0) g_string_append(out, "/");
    else if (strcmp(key, "semicolon") == 0) g_string_append(out, ";");
    else if (strcmp(key, "apostrophe") == 0) g_string_append(out, "'");
    else if (strcmp(key, "bracketleft") == 0) g_string_append(out, "[");
    else if (strcmp(key, "bracketright") == 0) g_string_append(out, "]");
    else if (strcmp(key, "minus") == 0) g_string_append(out, "-");
    else if (strcmp(key, "equal") == 0) g_string_append(out, "=");
    else if (strcmp(key, "backslash") == 0) g_string_append(out, "\\");
    else if (strcmp(key, "grave") == 0) g_string_append(out, "`");
    else {
        char shown[24];
        serialized_key(key, shown);
        g_string_append(out, shown);
    }
    return g_string_free(out, FALSE);
}

char *keycombo_to_accel(KeyCombo combo) {
    if (combo.key[0] == '\0') return NULL;
    GString *out = g_string_new(NULL);
    append_mods(out, combo.mods, "<Control>", "<Alt>", "<Shift>", "<Super>");
    const char *key = combo.key;
    if (key[1] == '\0') {
        g_string_append_c(out, g_ascii_tolower(key[0]));
        return g_string_free(out, FALSE);
    }
    if (key[0] == 'f' && canon_function(key)) {
        g_string_append_c(out, 'F');
        g_string_append(out, key + 1);
    } else if (strcmp(key, "left") == 0) g_string_append(out, "Left");
    else if (strcmp(key, "right") == 0) g_string_append(out, "Right");
    else if (strcmp(key, "up") == 0) g_string_append(out, "Up");
    else if (strcmp(key, "down") == 0) g_string_append(out, "Down");
    else if (strcmp(key, "return") == 0) g_string_append(out, "Return");
    else if (strcmp(key, "delete") == 0) g_string_append(out, "Delete");
    else if (strcmp(key, "backspace") == 0) g_string_append(out, "BackSpace");
    else if (strcmp(key, "tab") == 0) g_string_append(out, "Tab");
    else if (strcmp(key, "space") == 0) g_string_append(out, "space");
    else if (strcmp(key, "escape") == 0) g_string_append(out, "Escape");
    else if (strcmp(key, "home") == 0) g_string_append(out, "Home");
    else if (strcmp(key, "end") == 0) g_string_append(out, "End");
    else if (strcmp(key, "pageup") == 0) g_string_append(out, "Page_Up");
    else if (strcmp(key, "pagedown") == 0) g_string_append(out, "Page_Down");
    else g_string_append(out, key); // comma, equal, bracketleft, … as GTK spells them
    return g_string_free(out, FALSE);
}

gboolean keycombo_equal(KeyCombo a, KeyCombo b) {
    return a.mods == b.mods && strcmp(a.key, b.key) == 0;
}

gboolean keycombo_empty(KeyCombo combo) {
    return combo.key[0] == '\0';
}

gboolean keycombo_usable(KeyCombo combo) {
    if (combo.key[0] == '\0') return FALSE;
    if ((combo.mods & (SC_CTRL | SC_ALT | SC_SUPER)) != 0) return TRUE;
    return canon_function(combo.key);
}

// ── the table, built from the menu ──────────────────────────────────────────

static GArray *specs;
static gsize specs_ready;

static gboolean text_edit_action(const char *id) {
    return strcmp(id, "undo") == 0 || strcmp(id, "redo") == 0 || strcmp(id, "cut") == 0 ||
           strcmp(id, "copy") == 0 || strcmp(id, "paste") == 0 || strcmp(id, "paste-match") == 0 ||
           strcmp(id, "select-all") == 0;
}

// A GTK accelerator as the menu table writes it ("<Control><Shift>bracketleft")
// as a combo.
static KeyCombo combo_from_accel(const char *accel) {
    KeyCombo combo = {0};
    if (accel == NULL || accel[0] == '\0') return combo;
    const char *p = accel;
    while (*p == '<') {
        const char *end = strchr(p, '>');
        if (end == NULL) break;
        char *name = g_ascii_strdown(p + 1, (gssize)(end - p - 1));
        if (strcmp(name, "control") == 0 || strcmp(name, "primary") == 0) combo.mods |= SC_CTRL;
        else if (strcmp(name, "alt") == 0) combo.mods |= SC_ALT;
        else if (strcmp(name, "shift") == 0) combo.mods |= SC_SHIFT;
        else if (strcmp(name, "super") == 0) combo.mods |= SC_SUPER;
        g_free(name);
        p = end + 1;
    }
    char *low = g_ascii_strdown(p, -1);
    char key[24] = {0};
    if (canonical_key(low, key)) {
        g_strlcpy(combo.key, key, sizeof(combo.key));
        normalize_combo(&combo);
    }
    g_free(low);
    return combo;
}

static void build_specs(void) {
    specs = g_array_new(FALSE, FALSE, sizeof(ShortcutSpec));
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    for (gsize i = 0; i < count; i++) {
        const MenuItem *it = &items[i];
        if (it->action == NULL) continue;
        if (it->kind != MENU_ITEM_ACTION && it->kind != MENU_ITEM_CHECK) continue;
        ShortcutSpec spec = {0};
        spec.id = g_strdup(it->action);
        spec.title = g_strdup(it->label);
        spec.section = it->section;
        spec.base = combo_from_accel(it->accel);
        spec.role = text_edit_action(it->action) ? SHORTCUT_ROLE_TEXT_EDIT : SHORTCUT_ROLE_PLAIN;
        g_array_append_val(specs, spec);
    }
}

static void ensure_specs(void) {
    if (g_once_init_enter(&specs_ready)) {
        build_specs();
        g_once_init_leave(&specs_ready, 1);
    }
}

gsize shortcuts_specs_count(void) {
    ensure_specs();
    return specs->len;
}

const ShortcutSpec *shortcuts_specs(void) {
    ensure_specs();
    return (const ShortcutSpec *)specs->data;
}

const ShortcutSpec *shortcuts_spec_find(const char *id) {
    if (id == NULL) return NULL;
    ensure_specs();
    for (guint i = 0; i < specs->len; i++) {
        const ShortcutSpec *spec = &g_array_index(specs, ShortcutSpec, i);
        if (strcmp(spec->id, id) == 0) return spec;
    }
    return NULL;
}

const char *shortcuts_section_title(MenuSection section) {
    const char *title = menu_section_title(section);
    if (title != NULL) return title;
    if (section == MENU_GOTO_TAB) return "Tabs · Go to Tab";
    if (section == MENU_GOTO_SPACE) return "Tabs · Go to Space";
    if (section == MENU_SIDE_PANEL) return "View · Side Panel";
    if (section == MENU_TOP) return "Application";
    return "Other";
}

// ── the store ───────────────────────────────────────────────────────────────

struct Shortcuts {
    char *path;
    GHashTable *overrides; // id -> KeyCombo* (an empty combo means "no key")
    PeekModifier peek;
    PeekClick peek_click;
    gboolean peek_alt_shift;
    gboolean peek_alt_ctrl;
    gboolean peek_mission;
    gboolean space_numbers_ctrl;
};

static gboolean space_number_id(const char *id, gboolean *is_space) {
    if (g_str_has_prefix(id, "goto-tab-") && id[9] >= '1' && id[9] <= '9' && id[10] == '\0') {
        *is_space = FALSE;
        return TRUE;
    }
    if (g_str_has_prefix(id, "goto-space-") && id[11] >= '1' && id[11] <= '9' && id[12] == '\0') {
        *is_space = TRUE;
        return TRUE;
    }
    return FALSE;
}

gboolean shortcuts_space_numbers_on_ctrl(const Shortcuts *shortcuts) {
    return shortcuts != NULL && shortcuts->space_numbers_ctrl;
}

void shortcuts_set_space_numbers_on_ctrl(Shortcuts *shortcuts, gboolean on_ctrl) {
    if (shortcuts != NULL) shortcuts->space_numbers_ctrl = on_ctrl;
}

PeekModifier shortcuts_peek_modifier(const Shortcuts *shortcuts) {
    return shortcuts != NULL ? shortcuts->peek : PEEK_SHIFT;
}

void shortcuts_set_peek_modifier(Shortcuts *shortcuts, PeekModifier peek) {
    if (shortcuts != NULL) shortcuts->peek = peek;
}

const char *shortcuts_peek_modifier_name(PeekModifier peek) {
    switch (peek) {
    case PEEK_NONE: return "none";
    case PEEK_CTRL: return "ctrl";
    case PEEK_ALT: return "alt";
    case PEEK_SHIFT: return "shift";
    case PEEK_SUPER: return "super";
    }
    return "shift";
}

PeekModifier shortcuts_peek_modifier_from_name(const char *name) {
    if (name == NULL) return PEEK_SHIFT;
    if (strcmp(name, "none") == 0) return PEEK_NONE;
    if (strcmp(name, "ctrl") == 0) return PEEK_CTRL;
    if (strcmp(name, "alt") == 0) return PEEK_ALT;
    if (strcmp(name, "shift") == 0) return PEEK_SHIFT;
    if (strcmp(name, "super") == 0) return PEEK_SUPER;
    return PEEK_SHIFT;
}

PeekClick shortcuts_peek_click(const Shortcuts *shortcuts) {
    return shortcuts != NULL ? shortcuts->peek_click : PEEK_CLICK_SHIFT;
}

void shortcuts_set_peek_click(Shortcuts *shortcuts, PeekClick click) {
    if (shortcuts != NULL) shortcuts->peek_click = click;
}

const char *shortcuts_peek_click_name(PeekClick click) {
    switch (click) {
    case PEEK_CLICK_OFF: return "off";
    case PEEK_CLICK_CTRL: return "ctrl";
    case PEEK_CLICK_ALT: return "alt";
    case PEEK_CLICK_SHIFT: return "shift";
    case PEEK_CLICK_MIDDLE: return "middle";
    }
    return "shift";
}

PeekClick shortcuts_peek_click_from_name(const char *name) {
    if (name == NULL) return PEEK_CLICK_SHIFT;
    if (strcmp(name, "off") == 0) return PEEK_CLICK_OFF;
    if (strcmp(name, "ctrl") == 0) return PEEK_CLICK_CTRL;
    if (strcmp(name, "alt") == 0) return PEEK_CLICK_ALT;
    if (strcmp(name, "shift") == 0) return PEEK_CLICK_SHIFT;
    if (strcmp(name, "middle") == 0) return PEEK_CLICK_MIDDLE;
    return PEEK_CLICK_SHIFT;
}

gboolean shortcuts_peek_alt_shift(const Shortcuts *shortcuts) {
    return shortcuts != NULL && shortcuts->peek_alt_shift;
}

void shortcuts_set_peek_alt_shift(Shortcuts *shortcuts, gboolean enabled) {
    if (shortcuts != NULL) shortcuts->peek_alt_shift = enabled;
}

gboolean shortcuts_peek_alt_ctrl(const Shortcuts *shortcuts) {
    return shortcuts != NULL && shortcuts->peek_alt_ctrl;
}

void shortcuts_set_peek_alt_ctrl(Shortcuts *shortcuts, gboolean enabled) {
    if (shortcuts != NULL) shortcuts->peek_alt_ctrl = enabled;
}

gboolean shortcuts_peek_mission(const Shortcuts *shortcuts) {
    return shortcuts != NULL && shortcuts->peek_mission;
}

void shortcuts_set_peek_mission(Shortcuts *shortcuts, gboolean enabled) {
    if (shortcuts != NULL) shortcuts->peek_mission = enabled;
}

KeyCombo shortcuts_default_combo(const Shortcuts *shortcuts, const ShortcutSpec *spec) {
    KeyCombo empty = {0};
    if (spec == NULL) return empty;
    gboolean is_space = FALSE;
    if (space_number_id(spec->id, &is_space)) {
        // Ctrl+1–9 pick tabs and Alt+1–9 spaces; with the option set the two swap.
        gboolean swapped = shortcuts_space_numbers_on_ctrl(shortcuts);
        gboolean ctrl = is_space ? swapped : !swapped;
        KeyCombo combo = {0};
        combo.mods = ctrl ? SC_CTRL : SC_ALT;
        combo.key[0] = spec->id[is_space ? 11 : 9];
        combo.key[1] = '\0';
        return combo;
    }
    return spec->base;
}

KeyCombo shortcuts_combo(const Shortcuts *shortcuts, const ShortcutSpec *spec) {
    if (spec == NULL) {
        KeyCombo empty = {0};
        return empty;
    }
    if (shortcuts != NULL) {
        const KeyCombo *override = g_hash_table_lookup(shortcuts->overrides, spec->id);
        if (override != NULL) return *override;
    }
    return shortcuts_default_combo(shortcuts, spec);
}

gboolean shortcuts_is_changed(const Shortcuts *shortcuts, const ShortcutSpec *spec) {
    if (shortcuts == NULL || spec == NULL) return FALSE;
    return g_hash_table_contains(shortcuts->overrides, spec->id);
}

const ShortcutSpec *shortcuts_conflict(const Shortcuts *shortcuts, const ShortcutSpec *except, KeyCombo combo) {
    if (keycombo_empty(combo)) return NULL;
    ensure_specs();
    for (guint i = 0; i < specs->len; i++) {
        const ShortcutSpec *spec = &g_array_index(specs, ShortcutSpec, i);
        if (spec == except) continue;
        KeyCombo other = shortcuts_combo(shortcuts, spec);
        if (!keycombo_empty(other) && keycombo_equal(other, combo)) return spec;
    }
    return NULL;
}

const ShortcutSpec *shortcuts_lookup(const Shortcuts *shortcuts, KeyCombo combo) {
    if (keycombo_empty(combo)) return NULL;
    ensure_specs();
    for (guint i = 0; i < specs->len; i++) {
        const ShortcutSpec *spec = &g_array_index(specs, ShortcutSpec, i);
        KeyCombo have = shortcuts_combo(shortcuts, spec);
        if (!keycombo_empty(have) && keycombo_equal(have, combo)) return spec;
    }
    return NULL;
}

static void shortcuts_apply_file(Shortcuts *shortcuts, GKeyFile *file) {
    char *peek = g_key_file_get_string(file, "general", "peek-modifier", NULL);
    if (peek != NULL) {
        shortcuts->peek = shortcuts_peek_modifier_from_name(peek);
        g_free(peek);
    }
    char *peek_click = g_key_file_get_string(file, "general", "peek-click", NULL);
    if (peek_click != NULL) {
        shortcuts->peek_click = shortcuts_peek_click_from_name(peek_click);
        g_free(peek_click);
    }
    GError *e = NULL;
    gboolean alt_shift = g_key_file_get_boolean(file, "general", "peek-click-alt-shift", &e);
    if (e != NULL) g_error_free(e);
    else shortcuts->peek_alt_shift = alt_shift;
    e = NULL;
    gboolean alt_ctrl = g_key_file_get_boolean(file, "general", "peek-click-alt-ctrl", &e);
    if (e != NULL) g_error_free(e);
    else shortcuts->peek_alt_ctrl = alt_ctrl;
    e = NULL;
    gboolean mission = g_key_file_get_boolean(file, "general", "peek-mission", &e);
    if (e != NULL) g_error_free(e);
    else shortcuts->peek_mission = mission;
    e = NULL;
    gboolean on_ctrl = g_key_file_get_boolean(file, "general", "space-numbers-on-ctrl", &e);
    if (e != NULL) g_error_free(e);
    else shortcuts->space_numbers_ctrl = on_ctrl;

    gsize n = 0;
    char **keys = g_key_file_get_keys(file, "shortcuts", &n, NULL);
    for (gsize i = 0; keys != NULL && i < n; i++) {
        const ShortcutSpec *spec = shortcuts_spec_find(keys[i]);
        if (spec == NULL) continue; // an action that no longer exists
        char *value = g_key_file_get_string(file, "shortcuts", keys[i], NULL);
        if (value == NULL) continue;
        g_strstrip(value);
        KeyCombo combo = {0};
        if (value[0] == '\0' || g_ascii_strcasecmp(value, "none") == 0) {
            // Cleared on purpose: only kept when the default is not empty anyway.
            KeyCombo base = shortcuts_default_combo(shortcuts, spec);
            if (!keycombo_empty(base)) {
                KeyCombo *stored = g_new0(KeyCombo, 1);
                g_hash_table_insert(shortcuts->overrides, g_strdup(spec->id), stored);
            }
        } else if (keycombo_parse(value, &combo) && keycombo_usable(combo)) {
            KeyCombo *stored = g_new0(KeyCombo, 1);
            *stored = combo;
            g_hash_table_insert(shortcuts->overrides, g_strdup(spec->id), stored);
        }
        g_free(value);
    }
    g_strfreev(keys);
}

Shortcuts *shortcuts_open(const char *path) {
    Shortcuts *shortcuts = g_new0(Shortcuts, 1);
    shortcuts->path = g_strdup(path);
    shortcuts->overrides = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    shortcuts->peek = PEEK_SHIFT;
    shortcuts->peek_click = PEEK_CLICK_SHIFT;
    shortcuts->peek_alt_shift = FALSE;
    shortcuts->peek_alt_ctrl = FALSE;
    shortcuts->peek_mission = FALSE;
    shortcuts->space_numbers_ctrl = FALSE;

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (path != NULL && g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        shortcuts_apply_file(shortcuts, file);
    }
    if (error != NULL) g_error_free(error);
    g_key_file_free(file);
    return shortcuts;
}

void shortcuts_free(Shortcuts *shortcuts) {
    if (shortcuts == NULL) return;
    g_hash_table_unref(shortcuts->overrides);
    g_free(shortcuts->path);
    g_free(shortcuts);
}

static void shortcuts_fill_file(const Shortcuts *shortcuts, GKeyFile *file) {
    ensure_specs();
    g_key_file_set_string(file, "general", "peek-modifier", shortcuts_peek_modifier_name(shortcuts->peek));
    g_key_file_set_string(file, "general", "peek-click", shortcuts_peek_click_name(shortcuts->peek_click));
    g_key_file_set_boolean(file, "general", "peek-click-alt-shift", shortcuts->peek_alt_shift);
    g_key_file_set_boolean(file, "general", "peek-click-alt-ctrl", shortcuts->peek_alt_ctrl);
    g_key_file_set_boolean(file, "general", "peek-mission", shortcuts->peek_mission);
    g_key_file_set_boolean(file, "general", "space-numbers-on-ctrl", shortcuts->space_numbers_ctrl);

    // Only what differs from the defaults: a default that changes later still
    // reaches everyone who never touched it (Shortcuts.swift keeps it the same way).
    for (guint i = 0; i < specs->len; i++) {
        const ShortcutSpec *spec = &g_array_index(specs, ShortcutSpec, i);
        const KeyCombo *override = g_hash_table_lookup(shortcuts->overrides, spec->id);
        if (override == NULL) continue;
        if (keycombo_empty(*override)) {
            g_key_file_set_string(file, "shortcuts", spec->id, "none");
        } else {
            char *text = keycombo_to_string(*override);
            g_key_file_set_string(file, "shortcuts", spec->id, text);
            g_free(text);
        }
    }
}

char *shortcuts_export_data(const Shortcuts *shortcuts, gsize *length) {
    if (shortcuts == NULL) return NULL;
    GKeyFile *file = g_key_file_new();
    shortcuts_fill_file(shortcuts, file);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    if (length != NULL) *length = len;
    return data;
}

gboolean shortcuts_import_data(Shortcuts *shortcuts, const char *data, gsize length,
                               GError **error) {
    if (shortcuts == NULL) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No shortcuts to import into.");
        return FALSE;
    }
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_data(file, data, length, G_KEY_FILE_NONE, error)) {
        g_key_file_free(file);
        return FALSE;
    }
    if (!g_key_file_has_group(file, "general") && !g_key_file_has_group(file, "shortcuts")) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Not a Search shortcuts file.");
        g_key_file_free(file);
        return FALSE;
    }
    g_hash_table_remove_all(shortcuts->overrides);
    shortcuts->peek = PEEK_SHIFT;
    shortcuts->peek_click = PEEK_CLICK_SHIFT;
    shortcuts->peek_alt_shift = FALSE;
    shortcuts->peek_alt_ctrl = FALSE;
    shortcuts->peek_mission = FALSE;
    shortcuts->space_numbers_ctrl = FALSE;
    shortcuts_apply_file(shortcuts, file);
    g_key_file_free(file);
    return TRUE;
}

void shortcuts_save(Shortcuts *shortcuts) {
    if (shortcuts == NULL || shortcuts->path == NULL) return;
    GKeyFile *file = g_key_file_new();
    shortcuts_fill_file(shortcuts, file);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *dir = g_path_get_dirname(shortcuts->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(shortcuts->path, data, (gssize)len, &error)) {
        g_warning("search: could not save shortcuts to %s: %s", shortcuts->path, error->message);
        g_error_free(error);
    } else {
        g_chmod(shortcuts->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
}

static void store_override(Shortcuts *shortcuts, const ShortcutSpec *spec, KeyCombo combo) {
    KeyCombo *stored = g_new0(KeyCombo, 1);
    *stored = combo;
    g_hash_table_replace(shortcuts->overrides, g_strdup(spec->id), stored);
}

gboolean shortcuts_set_combo(Shortcuts *shortcuts, const ShortcutSpec *spec, KeyCombo combo) {
    if (shortcuts == NULL || spec == NULL) return FALSE;
    normalize_combo(&combo);
    if (!keycombo_usable(combo)) return FALSE;
    if (shortcuts_conflict(shortcuts, spec, combo) != NULL) return FALSE;
    if (keycombo_equal(combo, shortcuts_default_combo(shortcuts, spec))) {
        g_hash_table_remove(shortcuts->overrides, spec->id);
        return TRUE;
    }
    store_override(shortcuts, spec, combo);
    return TRUE;
}

gboolean shortcuts_clear_combo(Shortcuts *shortcuts, const ShortcutSpec *spec) {
    if (shortcuts == NULL || spec == NULL) return FALSE;
    KeyCombo base = shortcuts_default_combo(shortcuts, spec);
    if (keycombo_empty(base)) {
        g_hash_table_remove(shortcuts->overrides, spec->id);
        return TRUE;
    }
    KeyCombo none = {0};
    store_override(shortcuts, spec, none);
    return TRUE;
}

void shortcuts_reset(Shortcuts *shortcuts, const ShortcutSpec *spec) {
    if (shortcuts == NULL || spec == NULL) return;
    g_hash_table_remove(shortcuts->overrides, spec->id);
}

void shortcuts_reset_all(Shortcuts *shortcuts) {
    if (shortcuts == NULL) return;
    g_hash_table_remove_all(shortcuts->overrides);
    shortcuts->peek = PEEK_SHIFT;
    shortcuts->peek_click = PEEK_CLICK_SHIFT;
    shortcuts->peek_alt_shift = FALSE;
    shortcuts->peek_alt_ctrl = FALSE;
    shortcuts->peek_mission = FALSE;
    shortcuts->space_numbers_ctrl = FALSE;
}
