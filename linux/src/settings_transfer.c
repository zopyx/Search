#include "settings_transfer.h"

static void copy_group(GKeyFile *src, const char *from, GKeyFile *dst, const char *to) {
    gsize n = 0;
    char **keys = g_key_file_get_keys(src, from, &n, NULL);
    for (gsize i = 0; keys != NULL && i < n; i++) {
        char *value = g_key_file_get_string(src, from, keys[i], NULL);
        if (value == NULL) continue;
        g_key_file_set_string(dst, to, keys[i], value);
        g_free(value);
    }
    g_strfreev(keys);
}

char *settings_transfer_build(const Settings *settings, const Shortcuts *shortcuts,
                              gsize *length) {
    GKeyFile *out = g_key_file_new();
    char *settings_data = settings_export_data(settings, NULL);
    if (settings_data != NULL) {
        g_key_file_load_from_data(out, settings_data, -1, G_KEY_FILE_NONE, NULL);
        g_free(settings_data);
    }
    char *shortcuts_data = shortcuts_export_data(shortcuts, NULL);
    GKeyFile *sc = g_key_file_new();
    if (shortcuts_data != NULL &&
        g_key_file_load_from_data(sc, shortcuts_data, -1, G_KEY_FILE_NONE, NULL)) {
        copy_group(sc, "shortcuts", out, "shortcuts");
        copy_group(sc, "general", out, "shortcut-options");
    }
    g_free(shortcuts_data);
    g_key_file_free(sc);
    gsize len = 0;
    char *data = g_key_file_to_data(out, &len, NULL);
    g_key_file_free(out);
    if (length != NULL) *length = len;
    return data;
}

gboolean settings_transfer_import(Settings *settings, Shortcuts *shortcuts, const char *data,
                                  gsize length, GError **error) {
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_data(file, data, length, G_KEY_FILE_NONE, error)) {
        g_key_file_free(file);
        return FALSE;
    }
    GKeyFile *sc = NULL;
    if (g_key_file_has_group(file, "shortcuts") || g_key_file_has_group(file, "shortcut-options")) {
        sc = g_key_file_new();
        copy_group(file, "shortcuts", sc, "shortcuts");
        copy_group(file, "shortcut-options", sc, "general");
    }
    g_key_file_free(file);
    if (!settings_import_data(settings, data, length, error)) {
        if (sc != NULL) g_key_file_free(sc);
        return FALSE;
    }
    if (sc != NULL) {
        gsize slen = 0;
        char *sdata = g_key_file_to_data(sc, &slen, NULL);
        g_key_file_free(sc);
        GError *serr = NULL;
        gboolean ok = shortcuts_import_data(shortcuts, sdata, slen, &serr);
        g_free(sdata);
        if (!ok) {
            if (error != NULL) g_propagate_error(error, serr);
            else g_clear_error(&serr);
            return FALSE;
        }
    }
    return TRUE;
}
