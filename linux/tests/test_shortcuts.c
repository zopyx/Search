#include "shortcuts.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#include "menu.h"

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static KeyCombo combo_of(const char *text) {
    KeyCombo combo = {0};
    if (!keycombo_parse(text, &combo)) fprintf(stderr, "could not parse %s\n", text);
    return combo;
}

static void expect_parse(const char *text, const char *canonical) {
    KeyCombo combo;
    char what[128];
    g_snprintf(what, sizeof(what), "parse %s", text);
    if (!keycombo_parse(text, &combo)) {
        EXPECT(FALSE, what);
        return;
    }
    char *got = keycombo_to_string(combo);
    if (g_strcmp0(got, canonical) != 0) {
        fprintf(stderr, "  %s -> %s, wanted %s\n", text, got, canonical);
        EXPECT(FALSE, what);
    }
    g_free(got);
}

static void expect_default(Shortcuts *s, const char *id, const char *wanted) {
    const ShortcutSpec *spec = shortcuts_spec_find(id);
    char what[128];
    g_snprintf(what, sizeof(what), "%s has a spec", id);
    EXPECT(spec != NULL, what);
    if (spec == NULL) return;
    char *got = keycombo_to_string(shortcuts_default_combo(s, spec));
    if (g_strcmp0(got, wanted) != 0) {
        fprintf(stderr, "  default %s = '%s', wanted '%s'\n", id, got, wanted);
        g_snprintf(what, sizeof(what), "default key of %s", id);
        EXPECT(FALSE, what);
    }
    g_free(got);
}

int main(void) {
    // ── combos ──────────────────────────────────────────────────────────────
    expect_parse("Ctrl+Shift+T", "Ctrl+Shift+T");
    expect_parse("ctrl+shift+t", "Ctrl+Shift+T");
    expect_parse("Shift+Ctrl+T", "Ctrl+Shift+T");
    // Mac spelling reads as the Linux keys: Cmd is Ctrl, Option is Alt.
    expect_parse("Cmd+K", "Ctrl+K");
    expect_parse("Command+Option+L", "Ctrl+Alt+L");
    expect_parse("Option+Left", "Alt+Left");
    expect_parse("Control+Alt+Shift+V", "Ctrl+Alt+Shift+V");
    expect_parse("Super+Space", "Super+Space");
    // "+" and "=" are one key, "-" and "_" too; Shift says nothing about them.
    expect_parse("Ctrl+plus", "Ctrl+Equal");
    expect_parse("Ctrl++", "Ctrl+Equal");
    expect_parse("Ctrl+=", "Ctrl+Equal");
    expect_parse("Ctrl+Shift+=", "Ctrl+Equal");
    expect_parse("Ctrl+-", "Ctrl+Minus");
    expect_parse("Ctrl+Shift+_", "Ctrl+Minus");
    expect_parse("Ctrl+bracketleft", "Ctrl+Bracketleft");
    expect_parse("Ctrl+[", "Ctrl+Bracketleft");
    expect_parse("Ctrl+Shift+{", "Ctrl+Shift+Bracketleft");
    expect_parse("F11", "F11");
    expect_parse("Ctrl+1", "Ctrl+1");
    expect_parse("Alt+Left", "Alt+Left");
    {
        KeyCombo bad;
        EXPECT(!keycombo_parse("", &bad), "empty fails");
        EXPECT(!keycombo_parse("none", &bad), "none is not a combo");
        EXPECT(!keycombo_parse("Ctrl", &bad), "a modifier alone is not a combo");
        EXPECT(!keycombo_parse("Ctrl+", &bad), "trailing plus without a key fails");
        EXPECT(!keycombo_parse("Ctrl+Foo", &bad), "unknown key name fails");
        EXPECT(!keycombo_parse("Ctrl+T+X", &bad), "two keys fail");
        EXPECT(!keycombo_parse("Ctrl+F13", &bad), "no F13");
    }

    KeyCombo t = combo_of("Ctrl+T");
    KeyCombo shift_t = combo_of("Shift+T");
    KeyCombo alt_1 = combo_of("Alt+1");
    KeyCombo f5 = combo_of("F5");
    KeyCombo super_k = combo_of("Super+K");
    KeyCombo empty = {0};
    EXPECT(keycombo_usable(t), "Ctrl+T is a shortcut");
    EXPECT(keycombo_usable(alt_1), "Alt+1 is a shortcut");
    EXPECT(keycombo_usable(super_k), "Super+K is a shortcut");
    EXPECT(keycombo_usable(f5), "F5 is a shortcut");
    EXPECT(!keycombo_usable(shift_t), "Shift+T is typing");
    EXPECT(!keycombo_usable(combo_of("T")), "T is typing");
    EXPECT(!keycombo_usable(empty), "no key is not usable");
    EXPECT(keycombo_empty(empty), "empty combo");
    EXPECT(!keycombo_empty(t), "Ctrl+T is not empty");
    EXPECT(keycombo_equal(t, combo_of("ctrl+t")), "combos compare equal");
    EXPECT(!keycombo_equal(t, combo_of("Ctrl+Shift+T")), "Shift is a different combo");

    char *display = keycombo_display(combo_of("Ctrl+Shift+T"));
    EXPECT(g_strcmp0(display, "Ctrl+Shift+T") == 0, "display letters");
    g_free(display);
    display = keycombo_display(combo_of("Alt+Left"));
    EXPECT(g_strcmp0(display, "Alt+←") == 0, "display arrow");
    g_free(display);
    display = keycombo_display(combo_of("Ctrl+comma"));
    EXPECT(g_strcmp0(display, "Ctrl+,") == 0, "display comma");
    g_free(display);
    display = keycombo_display(empty);
    EXPECT(g_strcmp0(display, "None") == 0, "display empty");
    g_free(display);

    char *accel = keycombo_to_accel(combo_of("Ctrl+Shift+T"));
    EXPECT(g_strcmp0(accel, "<Control><Shift>t") == 0, "accel letters");
    g_free(accel);
    accel = keycombo_to_accel(combo_of("Ctrl+Alt+Shift+Super+K"));
    EXPECT(g_strcmp0(accel, "<Control><Alt><Shift><Super>k") == 0, "accel order");
    g_free(accel);
    accel = keycombo_to_accel(combo_of("Alt+Left"));
    EXPECT(g_strcmp0(accel, "<Alt>Left") == 0, "accel arrow");
    g_free(accel);
    accel = keycombo_to_accel(combo_of("Ctrl+comma"));
    EXPECT(g_strcmp0(accel, "<Control>comma") == 0, "accel comma");
    g_free(accel);
    accel = keycombo_to_accel(combo_of("F11"));
    EXPECT(g_strcmp0(accel, "F11") == 0, "accel function key");
    g_free(accel);
    EXPECT(keycombo_to_accel(empty) == NULL, "no accel without a key");

    // ── the table and its defaults ──────────────────────────────────────────
    char *dir = g_dir_make_tmp("search-shortcuts-XXXXXX", NULL);
    char *path = g_build_filename(dir, "shortcuts.ini", NULL);
    Shortcuts *s = shortcuts_open(path);

    EXPECT(shortcuts_peek_modifier(s) == PEEK_SHIFT, "peek defaults to Shift");
    EXPECT(shortcuts_peek_click(s) == PEEK_CLICK_SHIFT, "peek click defaults to Shift-click");
    EXPECT(!shortcuts_peek_alt_shift(s), "Alt+Shift-click peek defaults to off");
    EXPECT(!shortcuts_peek_alt_ctrl(s), "Alt+Ctrl-click peek defaults to off");
    EXPECT(!shortcuts_peek_mission(s), "Mission Control for peeks defaults to off");
    EXPECT(!shortcuts_space_numbers_on_ctrl(s), "tabs on Ctrl+1–9 by default");
    EXPECT(shortcuts_spec_find("does-not-exist") == NULL, "unknown action is not in the table");

    // The Mac's defaults, mapped to Ctrl for Cmd and Alt for Option.
    expect_default(s, "new-tab", "Ctrl+T");
    expect_default(s, "new-private-tab", "Ctrl+Shift+N");
    expect_default(s, "new-window", "Ctrl+N");
    expect_default(s, "new-space", "");
    expect_default(s, "reopen-tab", "Ctrl+Shift+T");
    expect_default(s, "open-address", "Ctrl+L");
    expect_default(s, "open-file", "Ctrl+O");
    expect_default(s, "import-bookmarks", "");
    expect_default(s, "close-tab", "Ctrl+W");
    expect_default(s, "close-window", "Ctrl+Shift+W");
    expect_default(s, "print", "Ctrl+P");
    expect_default(s, "settings", "Ctrl+Comma");
    expect_default(s, "quit", "Ctrl+Q");
    expect_default(s, "undo", "Ctrl+Z");
    expect_default(s, "copy", "Ctrl+C");
    expect_default(s, "paste-match", "Ctrl+Alt+Shift+V");
    expect_default(s, "find", "Ctrl+F");
    expect_default(s, "find-next", "Ctrl+G");
    expect_default(s, "find-previous", "Ctrl+Shift+G");
    expect_default(s, "show-sidebar", "Ctrl+Shift+S");
    expect_default(s, "hide-sidebar", "Ctrl+S");
    expect_default(s, "zoom-in", "Ctrl+Equal");
    expect_default(s, "zoom-out", "Ctrl+Minus");
    expect_default(s, "actual-size", "Ctrl+0");
    expect_default(s, "reload", "Ctrl+R");
    expect_default(s, "reload-origin", "Ctrl+Alt+R");
    expect_default(s, "reader", "Ctrl+Shift+R");
    expect_default(s, "hide-elements", "Ctrl+Shift+H");
    expect_default(s, "hidden-on-site", "Ctrl+Shift+U");
    expect_default(s, "web-inspector", "Ctrl+Shift+I");
    expect_default(s, "javascript-console", "Ctrl+Shift+J");
    expect_default(s, "inspect-element", "Ctrl+Alt+C");
    expect_default(s, "developer-mode", "Ctrl+Alt+Shift+I");
    expect_default(s, "full-screen", "F11");
    expect_default(s, "float-video", "Ctrl+Shift+P");
    expect_default(s, "split-view", "Ctrl+Alt+N");
    expect_default(s, "separate-split", "Ctrl+Alt+Shift+N");
    expect_default(s, "previous-tab", "Ctrl+Shift+Bracketleft");
    expect_default(s, "next-tab", "Ctrl+Shift+Bracketright");
    expect_default(s, "switch-tab", "Ctrl+K");
    expect_default(s, "duplicate-tab", "Ctrl+Shift+D");
    expect_default(s, "copy-address", "Ctrl+Shift+C");
    expect_default(s, "paste-and-go", "Ctrl+Shift+V");
    expect_default(s, "focus-left-pane", "Ctrl+Alt+Left");
    expect_default(s, "focus-right-pane", "Ctrl+Alt+Right");
    expect_default(s, "close-pane", "Ctrl+Alt+W");
    expect_default(s, "goto-tab-1", "Ctrl+1");
    expect_default(s, "goto-tab-9", "Ctrl+9");
    expect_default(s, "goto-space-1", "Alt+1");
    expect_default(s, "goto-space-9", "Alt+9");
    expect_default(s, "bookmark-this-page", "Ctrl+D");
    expect_default(s, "show-bookmarks", "Ctrl+Shift+B");
    expect_default(s, "back", "Ctrl+Bracketleft");
    expect_default(s, "forward", "Ctrl+Bracketright");
    expect_default(s, "show-history", "Ctrl+Y");
    expect_default(s, "show-downloads", "Ctrl+J");
    expect_default(s, "minimize", "Ctrl+M");

    // Cut, Copy, Paste … stand aside for a text field; browser keys do not.
    const ShortcutSpec *copy_spec = shortcuts_spec_find("copy");
    const ShortcutSpec *newtab_spec = shortcuts_spec_find("new-tab");
    EXPECT(copy_spec != NULL && copy_spec->role == SHORTCUT_ROLE_TEXT_EDIT, "copy is a text edit");
    EXPECT(newtab_spec != NULL && newtab_spec->role == SHORTCUT_ROLE_PLAIN, "new tab is not");

    // Space number keys swap over.
    shortcuts_set_space_numbers_on_ctrl(s, TRUE);
    expect_default(s, "goto-tab-1", "Alt+1");
    expect_default(s, "goto-space-1", "Ctrl+1");
    shortcuts_set_space_numbers_on_ctrl(s, FALSE);
    expect_default(s, "goto-tab-1", "Ctrl+1");
    expect_default(s, "goto-space-1", "Alt+1");

    // ── the table agrees with the menu ──────────────────────────────────────
    gsize count = shortcuts_specs_count();
    const ShortcutSpec *specs = shortcuts_specs();
    EXPECT(count > 50, "the table lists the whole menu");
    for (gsize i = 0; i < count; i++) {
        const MenuItem *item = menu_item_find(specs[i].id);
        EXPECT(item != NULL, "every shortcut is a menu command");
        if (item == NULL) continue;
        EXPECT(g_strcmp0(item->label, specs[i].title) == 0, "the shortcut repeats the menu's title");
        EXPECT(item->section == specs[i].section, "the shortcut sits in the menu's section");
        char *accel = keycombo_to_accel(shortcuts_default_combo(s, &specs[i]));
        if (accel == NULL) {
            EXPECT(item->accel == NULL, "a command without a default shows no key");
        } else if (g_strcmp0(item->accel, accel) != 0) {
            fprintf(stderr, "  %s: menu shows %s, table has %s\n", specs[i].id,
                    item->accel ? item->accel : "(none)", accel);
            EXPECT(FALSE, "the menu shows the shortcut table's default");
        }
        g_free(accel);
        EXPECT(shortcuts_section_title(specs[i].section)[0] != '\0', "every section has a heading");
    }
    // Every bindable menu entry is in the table, and no two defaults collide.
    gsize menu_count = 0;
    const MenuItem *items = menu_items(&menu_count);
    for (gsize i = 0; i < menu_count; i++) {
        if (items[i].action == NULL) continue;
        if (items[i].kind != MENU_ITEM_ACTION && items[i].kind != MENU_ITEM_CHECK) continue;
        EXPECT(shortcuts_spec_find(items[i].action) != NULL, "every menu command can take a key");
    }
    for (gsize i = 0; i < count; i++) {
        KeyCombo a = shortcuts_default_combo(s, &specs[i]);
        if (keycombo_empty(a)) continue;
        for (gsize j = i + 1; j < count; j++) {
            KeyCombo b = shortcuts_default_combo(s, &specs[j]);
            if (!keycombo_empty(b) && keycombo_equal(a, b)) {
                char *keys = keycombo_to_string(a);
                fprintf(stderr, "  %s and %s both use %s\n", specs[i].id, specs[j].id, keys);
                g_free(keys);
                EXPECT(FALSE, "no two commands share a default key");
            }
        }
        const ShortcutSpec *found = shortcuts_lookup(s, a);
        EXPECT(found == &specs[i], "a default key looks its command up");
    }
    EXPECT(strcmp(shortcuts_section_title(MENU_TOP), "Application") == 0, "root section heading");
    EXPECT(strcmp(shortcuts_section_title(MENU_GOTO_SPACE), "Tabs · Go to Space") == 0,
           "space submenu heading");

    // ── overrides, conflicts, clearing, resetting ───────────────────────────
    KeyCombo custom = combo_of("Ctrl+Shift+Y");
    EXPECT(shortcuts_set_combo(s, newtab_spec, custom), "a free combo is accepted");
    EXPECT(shortcuts_is_changed(s, newtab_spec), "the change is recorded");
    EXPECT(keycombo_equal(shortcuts_combo(s, newtab_spec), custom), "the new key is in force");
    EXPECT(shortcuts_lookup(s, custom) == newtab_spec, "the new key runs its command");
    EXPECT(shortcuts_lookup(s, combo_of("Ctrl+T")) == NULL, "the old key is free");
    EXPECT(!shortcuts_set_combo(s, shortcuts_spec_find("close-tab"), custom), "a taken key is refused");
    EXPECT(shortcuts_conflict(s, shortcuts_spec_find("close-tab"), custom) == newtab_spec,
           "the conflict names the other command");
    EXPECT(shortcuts_conflict(s, newtab_spec, custom) == NULL, "its own key is no conflict");
    EXPECT(shortcuts_set_combo(s, shortcuts_spec_find("close-tab"), combo_of("Ctrl+T")),
           "a freed default can be taken by another command");
    shortcuts_reset(s, shortcuts_spec_find("close-tab"));
    EXPECT(!shortcuts_set_combo(s, shortcuts_spec_find("close-tab"), combo_of("Ctrl+Shift+T")),
           "another command's default is taken");
    EXPECT(!shortcuts_set_combo(s, newtab_spec, combo_of("T")), "a typing key is refused");
    EXPECT(shortcuts_set_combo(s, newtab_spec, combo_of("Ctrl+T")), "the default back is accepted");
    EXPECT(!shortcuts_is_changed(s, newtab_spec), "a key equal to the default is no change");

    const ShortcutSpec *close_spec = shortcuts_spec_find("close-tab");
    EXPECT(shortcuts_clear_combo(s, close_spec), "clearing a key works");
    EXPECT(keycombo_empty(shortcuts_combo(s, close_spec)), "a cleared key is empty");
    EXPECT(shortcuts_is_changed(s, close_spec), "a cleared key is a change");
    EXPECT(shortcuts_lookup(s, combo_of("Ctrl+W")) == NULL, "a cleared key runs nothing");
    shortcuts_reset(s, close_spec);
    EXPECT(keycombo_equal(shortcuts_combo(s, close_spec), combo_of("Ctrl+W")), "reset restores the default");
    EXPECT(!shortcuts_is_changed(s, close_spec), "reset is no change");

    // ── saved, read back, unknown and garbage lines ignored ─────────────────
    EXPECT(shortcuts_set_combo(s, newtab_spec, custom), "set again before saving");
    shortcuts_set_peek_modifier(s, PEEK_ALT);
    shortcuts_set_peek_click(s, PEEK_CLICK_MIDDLE);
    shortcuts_set_peek_alt_shift(s, TRUE);
    shortcuts_set_peek_alt_ctrl(s, TRUE);
    shortcuts_set_peek_mission(s, TRUE);
    shortcuts_set_space_numbers_on_ctrl(s, TRUE);
    shortcuts_save(s);

    char *data = NULL;
    g_file_get_contents(path, &data, NULL, NULL);
    EXPECT(data != NULL && strstr(data, "new-tab=Ctrl+Shift+Y") != NULL, "override written");
    EXPECT(data != NULL && strstr(data, "reload=") == NULL, "defaults are not written");
    EXPECT(data != NULL && strstr(data, "peek-modifier=alt") != NULL, "peek option written");
    EXPECT(data != NULL && strstr(data, "peek-click=middle") != NULL, "peek click option written");
    EXPECT(data != NULL && strstr(data, "peek-click-alt-shift=true") != NULL,
           "Alt+Shift-click peek option written");
    EXPECT(data != NULL && strstr(data, "peek-click-alt-ctrl=true") != NULL,
           "Alt+Ctrl-click peek option written");
    EXPECT(data != NULL && strstr(data, "peek-mission=true") != NULL, "Mission Control option written");
    EXPECT(data != NULL && strstr(data, "space-numbers-on-ctrl=true") != NULL, "numbers option written");
    g_free(data);
    data = NULL;

    Shortcuts *again = shortcuts_open(path);
    EXPECT(keycombo_equal(shortcuts_combo(again, newtab_spec), custom), "override read back");
    EXPECT(shortcuts_peek_modifier(again) == PEEK_ALT, "peek read back");
    EXPECT(shortcuts_peek_click(again) == PEEK_CLICK_MIDDLE, "peek click read back");
    EXPECT(shortcuts_peek_alt_shift(again), "Alt+Shift-click peek read back");
    EXPECT(shortcuts_peek_alt_ctrl(again), "Alt+Ctrl-click peek read back");
    EXPECT(shortcuts_peek_mission(again), "Mission Control read back");
    EXPECT(shortcuts_space_numbers_on_ctrl(again), "numbers option read back");
    expect_default(again, "goto-space-1", "Ctrl+1");
    expect_default(again, "reload", "Ctrl+R");
    shortcuts_free(again);

    // A file with a cleared key, an unknown action and a junk combo.
    g_file_set_contents(path,
                        "[general]\npeek-modifier=super\n\n[shortcuts]\n"
                        "close-tab=none\nno-such-action=Ctrl+Q\nreload=not-a-key\n"
                        "new-tab=CTRL+SHIFT+Y\n",
                        -1, NULL);
    again = shortcuts_open(path);
    EXPECT(keycombo_empty(shortcuts_combo(again, shortcuts_spec_find("close-tab"))),
           "cleared key read back as empty");
    EXPECT(shortcuts_peek_modifier(again) == PEEK_SUPER, "super read back");
    EXPECT(keycombo_equal(shortcuts_combo(again, newtab_spec), combo_of("Ctrl+Shift+Y")),
           "case-insensitive override read back");
    EXPECT(keycombo_equal(shortcuts_combo(again, shortcuts_spec_find("reload")),
                          combo_of("Ctrl+R")),
           "junk combo ignored");
    shortcuts_save(again);
    data = NULL;
    g_file_get_contents(path, &data, NULL, NULL);
    EXPECT(data != NULL && strstr(data, "no-such-action") == NULL, "unknown action dropped on save");
    EXPECT(data != NULL && strstr(data, "close-tab=none") != NULL, "cleared key saved as none");
    g_free(data);

    // Settings transfer: export/import the shortcut key file data.
    shortcuts_set_peek_alt_shift(again, TRUE);
    shortcuts_set_peek_alt_ctrl(again, TRUE);
    shortcuts_set_peek_mission(again, TRUE);
    gsize sc_len = 0;
    char *sc_data = shortcuts_export_data(again, &sc_len);
    EXPECT(sc_data != NULL && strstr(sc_data, "close-tab=none") != NULL, "export has cleared key");
    EXPECT(sc_data != NULL && strstr(sc_data, "peek-modifier=super") != NULL, "export has peek option");
    EXPECT(sc_data != NULL && strstr(sc_data, "peek-click-alt-shift=true") != NULL,
           "export has Alt+Shift-click peek option");
    EXPECT(sc_data != NULL && strstr(sc_data, "peek-click-alt-ctrl=true") != NULL,
           "export has Alt+Ctrl-click peek option");
    EXPECT(sc_data != NULL && strstr(sc_data, "peek-mission=true") != NULL,
           "export has Mission Control option");
    Shortcuts *imported = shortcuts_open(NULL);
    GError *sc_error = NULL;
    EXPECT(shortcuts_import_data(imported, sc_data, sc_len, &sc_error), "shortcuts import succeeds");
    EXPECT(sc_error == NULL, "shortcuts import leaves no error");
    EXPECT(keycombo_empty(shortcuts_combo(imported, shortcuts_spec_find("close-tab"))),
           "import keeps cleared key");
    EXPECT(keycombo_equal(shortcuts_combo(imported, newtab_spec), combo_of("Ctrl+Shift+Y")),
           "import restores override");
    EXPECT(shortcuts_peek_modifier(imported) == PEEK_SUPER, "import restores peek option");
    EXPECT(shortcuts_peek_alt_shift(imported), "import restores Alt+Shift-click peek option");
    EXPECT(shortcuts_peek_alt_ctrl(imported), "import restores Alt+Ctrl-click peek option");
    EXPECT(shortcuts_peek_mission(imported), "import restores Mission Control option");
    const char *bad_sc = "[other]\nx=1\n";
    EXPECT(!shortcuts_import_data(imported, bad_sc, strlen(bad_sc), &sc_error),
           "shortcuts import rejects foreign file");
    EXPECT(sc_error != NULL, "shortcuts import sets an error");
    g_clear_error(&sc_error);
    g_free(sc_data);
    shortcuts_free(imported);

    shortcuts_reset_all(again);
    EXPECT(!shortcuts_is_changed(again, newtab_spec), "reset all clears overrides");
    EXPECT(shortcuts_peek_modifier(again) == PEEK_SHIFT, "reset all restores the peek default");
    EXPECT(shortcuts_peek_click(again) == PEEK_CLICK_SHIFT, "reset all restores the peek click default");
    EXPECT(!shortcuts_peek_alt_shift(again), "reset all turns Alt+Shift-click peek off");
    EXPECT(!shortcuts_peek_alt_ctrl(again), "reset all turns Alt+Ctrl-click peek off");
    EXPECT(!shortcuts_peek_mission(again), "reset all turns Mission Control off");
    EXPECT(!shortcuts_space_numbers_on_ctrl(again), "reset all restores the number defaults");
    shortcuts_free(again);

    shortcuts_free(s);
    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("shortcuts: all passed\n");
    return 0;
}
