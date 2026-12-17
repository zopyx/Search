#include "settings_transfer.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void) {
    char *dir = g_dir_make_tmp("search-transfer-XXXXXX", NULL);
    char *settings_path = g_build_filename(dir, "settings.ini", NULL);
    char *shortcuts_path = g_build_filename(dir, "shortcuts.ini", NULL);
    GError *error = NULL;

    Settings *src = settings_open(settings_path);
    Shortcuts *src_sc = shortcuts_open(shortcuts_path);
    src->engine = ENGINE_QWANT;
    src->theme = THEME_DARK;
    src->sidebar = FALSE;
    src->suggest = TRUE;
    src->ask_where_to_save = TRUE;
    g_free(src->proxy);
    src->proxy = g_strdup("http://127.0.0.1:3128");

    const ShortcutSpec *newtab = shortcuts_spec_find("new-tab");
    EXPECT(newtab != NULL, "new-tab spec exists");
    KeyCombo custom = {0};
    EXPECT(keycombo_parse("Ctrl+Shift+Y", &custom), "parse custom combo");
    EXPECT(shortcuts_set_combo(src_sc, newtab, custom), "set shortcut override");
    shortcuts_set_peek_modifier(src_sc, PEEK_ALT);
    shortcuts_set_space_numbers_on_ctrl(src_sc, TRUE);

    gsize len = 0;
    char *data = settings_transfer_build(src, src_sc, &len);
    EXPECT(data != NULL && len > 0, "transfer builds data");
    EXPECT(data != NULL && strstr(data, "[transfer]") != NULL, "transfer group present");
    EXPECT(data != NULL && strstr(data, "format=search-settings") != NULL, "transfer format present");
    EXPECT(data != NULL && strstr(data, "engine=qwant") != NULL, "settings group exported");
    EXPECT(data != NULL && strstr(data, "[shortcuts]") != NULL, "shortcuts group exported");
    EXPECT(data != NULL && strstr(data, "[shortcut-options]") != NULL, "shortcut options group exported");
    EXPECT(data != NULL && strstr(data, "new-tab=Ctrl+Shift+Y") != NULL, "shortcut override exported");
    EXPECT(data != NULL && strstr(data, "peek-modifier=alt") != NULL, "peek option exported");
    EXPECT(data != NULL && strstr(data, "space-numbers-on-ctrl=true") != NULL,
           "space-number option exported");

    Settings *dst = settings_open(settings_path);
    Shortcuts *dst_sc = shortcuts_open(shortcuts_path);
    EXPECT(settings_transfer_import(dst, dst_sc, data, len, &error), "transfer imports");
    EXPECT(error == NULL, "transfer import leaves no error");
    EXPECT(dst->engine == ENGINE_QWANT, "import engine");
    EXPECT(dst->theme == THEME_DARK, "import theme");
    EXPECT(dst->sidebar == FALSE, "import sidebar");
    EXPECT(dst->suggest == TRUE, "import suggestions");
    EXPECT(dst->ask_where_to_save == TRUE, "import downloads");
    EXPECT(g_strcmp0(dst->proxy, "http://127.0.0.1:3128") == 0, "import proxy");
    EXPECT(keycombo_equal(shortcuts_combo(dst_sc, newtab), custom), "import shortcut override");
    EXPECT(shortcuts_peek_modifier(dst_sc) == PEEK_ALT, "import peek option");
    EXPECT(shortcuts_space_numbers_on_ctrl(dst_sc), "import space-number option");
    g_free(data);
    settings_free(src);
    shortcuts_free(src_sc);
    settings_free(dst);
    shortcuts_free(dst_sc);

    // A settings-only file (old settings.ini) leaves shortcuts untouched.
    Settings *s_only = settings_open(settings_path);
    Shortcuts *sc_only = shortcuts_open(shortcuts_path);
    shortcuts_set_peek_modifier(sc_only, PEEK_SUPER);
    shortcuts_set_space_numbers_on_ctrl(sc_only, TRUE);
    const char *ini = "[general]\nengine=bing\ntheme=light\n";
    error = NULL;
    EXPECT(settings_transfer_import(s_only, sc_only, ini, strlen(ini), &error),
           "settings-only import succeeds");
    EXPECT(error == NULL, "settings-only import leaves no error");
    EXPECT(s_only->engine == ENGINE_BING, "settings-only import engine");
    EXPECT(s_only->theme == THEME_LIGHT, "settings-only import theme");
    EXPECT(shortcuts_peek_modifier(sc_only) == PEEK_SUPER, "settings-only keeps shortcuts");
    EXPECT(shortcuts_space_numbers_on_ctrl(sc_only), "settings-only keeps shortcut options");

    // Invalid files are refused with an error.
    error = NULL;
    const char *garbage = "not a settings file";
    EXPECT(!settings_transfer_import(s_only, sc_only, garbage, strlen(garbage), &error),
           "garbage transfer rejected");
    EXPECT(error != NULL, "garbage transfer sets error");
    g_clear_error(&error);
    settings_free(s_only);
    shortcuts_free(sc_only);

    g_remove(settings_path);
    g_remove(shortcuts_path);
    g_rmdir(dir);
    g_free(settings_path);
    g_free(shortcuts_path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("settings_transfer: all passed\n");
    return 0;
}
