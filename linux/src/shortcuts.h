// Keyboard shortcuts: every menu command with its key, the overrides and the
// two keyboard options, kept in ~/.config/search-linux/shortcuts.ini.
// The defaults come from the menu table (menu.c) so the keys the menus show
// and the keys the handler matches cannot drift apart. Plain GLib, no GTK, so
// parsing, serialisation, conflict checks and the store are unit tested
// headless.
#ifndef SEARCH_SHORTCUTS_H
#define SEARCH_SHORTCUTS_H

#include <glib.h>

#include "menu.h"

#define SC_CTRL (1u << 0)
#define SC_ALT (1u << 1)
#define SC_SHIFT (1u << 2)
#define SC_SUPER (1u << 3)

// A key and the modifiers held with it. The key is a lowercase character or
// the name of a key that has none: left, right, up, down, return, delete,
// backspace, tab, space, escape, home, end, pageup, pagedown, f1…f12, comma,
// period, slash, semicolon, apostrophe, bracketleft, bracketright, minus,
// equal, backslash, grave. An empty key means "no shortcut".
typedef struct {
    guint mods;
    char key[24];
} KeyCombo;

// What is held while hovering a link to preview where it goes.
typedef enum {
    PEEK_NONE = 0,
    PEEK_CTRL,
    PEEK_ALT,
    PEEK_SHIFT,
    PEEK_SUPER,
} PeekModifier;

// The click that opens a link in the Peek panel (Settings › Keyboard & Mouse).
typedef enum {
    PEEK_CLICK_OFF = 0,
    PEEK_CLICK_SHIFT,
    PEEK_CLICK_CTRL,
    PEEK_CLICK_ALT,
    PEEK_CLICK_MIDDLE,
} PeekClick;

typedef enum {
    SHORTCUT_ROLE_PLAIN,
    // Stands aside while the caret is in a text field (Cut, Copy, Paste, …).
    SHORTCUT_ROLE_TEXT_EDIT,
} ShortcutRole;

// One command from the menu table, with its default key.
typedef struct {
    char *id; // menu action id ("new-tab", …)
    char *title;
    MenuSection section;
    KeyCombo base; // the menu table's key, empty when the menu has none
    ShortcutRole role;
} ShortcutSpec;

typedef struct Shortcuts Shortcuts;

// ── combos ──────────────────────────────────────────────────────────────────

// "Ctrl+Shift+T", "ctrl+alt+left", "Cmd+K" (⌘ reads as Ctrl), "Option+L" (⌥
// as Alt), "Ctrl++" / "Ctrl+plus" / "Ctrl+equal" all name the same key.
// FALSE for anything else and for "none".
gboolean keycombo_parse(const char *text, KeyCombo *out);
// Canonical text, "Ctrl+Alt+Shift+Super+Key": what shortcuts.ini holds.
char *keycombo_to_string(KeyCombo combo);
// As the UI shows it: "Ctrl+Shift+T", "Ctrl+←".
char *keycombo_display(KeyCombo combo);
// GTK accelerator for the menus, "<Control><Shift>t"; NULL when empty.
char *keycombo_to_accel(KeyCombo combo);
gboolean keycombo_equal(KeyCombo a, KeyCombo b);
gboolean keycombo_empty(KeyCombo combo);
// A key alone (or with Shift alone) is typing, never a shortcut; a function
// key may stand alone.
gboolean keycombo_usable(KeyCombo combo);

// ── the table ───────────────────────────────────────────────────────────────

gsize shortcuts_specs_count(void);
const ShortcutSpec *shortcuts_specs(void);
const ShortcutSpec *shortcuts_spec_find(const char *id);
const char *shortcuts_section_title(MenuSection section);

// Its default right now: the number keys follow the space-number option.
KeyCombo shortcuts_default_combo(const Shortcuts *shortcuts, const ShortcutSpec *spec);
// Its key right now: the override, or the default.
KeyCombo shortcuts_combo(const Shortcuts *shortcuts, const ShortcutSpec *spec);
gboolean shortcuts_is_changed(const Shortcuts *shortcuts, const ShortcutSpec *spec);
// The other command already on this key, or NULL.
const ShortcutSpec *shortcuts_conflict(const Shortcuts *shortcuts, const ShortcutSpec *except, KeyCombo combo);
// The command a pressed combo runs, or NULL.
const ShortcutSpec *shortcuts_lookup(const Shortcuts *shortcuts, KeyCombo combo);

// ── the store ───────────────────────────────────────────────────────────────

Shortcuts *shortcuts_open(const char *path);
void shortcuts_free(Shortcuts *shortcuts);
void shortcuts_save(Shortcuts *shortcuts);

// Settings transfer: the same key file layout as shortcuts.ini.
char *shortcuts_export_data(const Shortcuts *shortcuts, gsize *length);
// Replaces every override and both options from shortcuts.ini-format data.
gboolean shortcuts_import_data(Shortcuts *shortcuts, const char *data, gsize length,
                               GError **error);

// FALSE when the key is not usable or is taken by another command.
gboolean shortcuts_set_combo(Shortcuts *shortcuts, const ShortcutSpec *spec, KeyCombo combo);
// Gives the command no key on purpose.
gboolean shortcuts_clear_combo(Shortcuts *shortcuts, const ShortcutSpec *spec);
void shortcuts_reset(Shortcuts *shortcuts, const ShortcutSpec *spec);
// Every key and both options back to their defaults.
void shortcuts_reset_all(Shortcuts *shortcuts);

PeekModifier shortcuts_peek_modifier(const Shortcuts *shortcuts);
void shortcuts_set_peek_modifier(Shortcuts *shortcuts, PeekModifier peek);
const char *shortcuts_peek_modifier_name(PeekModifier peek);
PeekModifier shortcuts_peek_modifier_from_name(const char *name);

// The modified click (or middle click) that opens a link in the Peek panel.
PeekClick shortcuts_peek_click(const Shortcuts *shortcuts);
void shortcuts_set_peek_click(Shortcuts *shortcuts, PeekClick click);
const char *shortcuts_peek_click_name(PeekClick click);
PeekClick shortcuts_peek_click_from_name(const char *name);

// Additional peek trigger combinations (Option+Shift / Option+Command on the
// Mac: Alt+Shift-click and Alt+Ctrl-click here), independent of the primary
// click choice above. Both default to FALSE.
gboolean shortcuts_peek_alt_shift(const Shortcuts *shortcuts);
void shortcuts_set_peek_alt_shift(Shortcuts *shortcuts, gboolean enabled);
gboolean shortcuts_peek_alt_ctrl(const Shortcuts *shortcuts);
void shortcuts_set_peek_alt_ctrl(Shortcuts *shortcuts, gboolean enabled);

// Opt-in whole-window Mission Control overview for every peek. Default FALSE.
gboolean shortcuts_peek_mission(const Shortcuts *shortcuts);
void shortcuts_set_peek_mission(Shortcuts *shortcuts, gboolean enabled);

// FALSE (the default): Alt+1–9 jump to spaces, Ctrl+1–9 to tabs.
// TRUE: swapped, Ctrl+1–9 jump to spaces and Alt+1–9 to tabs.
gboolean shortcuts_space_numbers_on_ctrl(const Shortcuts *shortcuts);
void shortcuts_set_space_numbers_on_ctrl(Shortcuts *shortcuts, gboolean on_ctrl);

#endif
