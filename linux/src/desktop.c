#include "desktop.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

static gboolean run_command(const char *const argv[], char **standard_out, GError **error) {
    char *out = NULL;
    char *err = NULL;
    int status = 0;
    GError *spawn_error = NULL;
    gboolean ok = g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL,
                               standard_out != NULL ? &out : NULL, &err, &status, &spawn_error);
    if (!ok) {
        if (error != NULL) *error = spawn_error;
        else if (spawn_error != NULL) g_error_free(spawn_error);
        g_free(out);
        g_free(err);
        return FALSE;
    }
    GError *exit_error = NULL;
    if (!g_spawn_check_wait_status(status, &exit_error)) {
        if (error != NULL) {
            if (err != NULL && err[0] != '\0') {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", g_strstrip(err));
                g_error_free(exit_error);
            } else {
                *error = exit_error;
            }
        } else if (exit_error != NULL) {
            g_error_free(exit_error);
        }
        g_free(out);
        g_free(err);
        return FALSE;
    }
    g_free(err);
    if (standard_out != NULL) *standard_out = out ? out : g_strdup("");
    else g_free(out);
    return TRUE;
}

static void run_command_quiet(const char *const argv[]) {
    gboolean ok = run_command(argv, NULL, NULL);
    (void)ok;
}

char *desktop_quote_exec(const char *path) {
    const char *raw = path != NULL && path[0] != '\0' ? path : "search";
    gboolean quote = FALSE;
    for (const char *p = raw; *p != '\0'; p++) {
        if (g_ascii_isspace(*p) || strchr("\"'\\><~|&;$*?#()`", *p) != NULL) {
            quote = TRUE;
            break;
        }
    }
    GString *out = g_string_new(NULL);
    if (quote) g_string_append_c(out, '"');
    for (const char *p = raw; *p != '\0'; p++) {
        if (*p == '%') {
            g_string_append(out, "%%");
        } else if (quote && (*p == '\\' || *p == '"' || *p == '`' || *p == '$')) {
            g_string_append_c(out, '\\');
            g_string_append_c(out, *p);
        } else {
            g_string_append_c(out, *p);
        }
    }
    if (quote) g_string_append_c(out, '"');
    return g_string_free(out, FALSE);
}

char *desktop_entry_content(const char *exec_path) {
    char *exec = desktop_quote_exec(exec_path);
    char *content = g_strdup_printf(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Version=1.0\n"
        "Name=Search\n"
        "GenericName=Web Browser\n"
        "Comment=Small, quiet browser on GTK 4 and WebKitGTK\n"
        "Exec=%s %%U\n"
        "Icon=web-browser\n"
        "Terminal=false\n"
        "Categories=Network;WebBrowser;\n"
        "MimeType=%s\n"
        "StartupNotify=true\n"
        "StartupWMClass=Search\n"
        "X-GNOME-UsesNotifications=true\n",
        exec, DESKTOP_HANDLED_MIMES);
    g_free(exec);
    return content;
}

char *desktop_entry_path(const char *data_home) {
    const char *base = data_home != NULL && data_home[0] != '\0' ? data_home : g_get_user_data_dir();
    return g_build_filename(base, "applications", DESKTOP_FILE_NAME, NULL);
}

char *desktop_launcher_from_exe(const char *exe_path) {
    if (exe_path == NULL || exe_path[0] == '\0') return g_strdup("search");
    char *dir = g_path_get_dirname(exe_path);
    char *candidate = g_build_filename(dir, "search", NULL);
    g_free(dir);
    if (g_file_test(candidate, G_FILE_TEST_IS_EXECUTABLE)) return candidate;
    g_free(candidate);
    return g_strdup(exe_path);
}

char *desktop_launcher_path(const char *argv0) {
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe != NULL) {
        char *launcher = desktop_launcher_from_exe(exe);
        g_free(exe);
        return launcher;
    }
    if (argv0 != NULL && strchr(argv0, '/') != NULL) {
        return g_canonicalize_filename(argv0, NULL);
    }
    char *found = g_find_program_in_path(argv0 != NULL ? argv0 : "search");
    if (found != NULL) return found;
    return g_strdup(argv0 != NULL ? argv0 : "search");
}

gboolean desktop_write_entry(const char *path, const char *launcher, GError **error) {
    if (path == NULL || path[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No desktop entry path given.");
        return FALSE;
    }
    char *content = desktop_entry_content(launcher);
    char *dir = g_path_get_dirname(path);
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        int saved = errno;
        g_set_error(error, G_IO_ERROR, g_io_error_from_errno(saved),
                    "Could not create %s: %s", dir, g_strerror(saved));
        g_free(dir);
        g_free(content);
        return FALSE;
    }
    g_free(dir);
    gboolean ok = g_file_set_contents(path, content, (gssize)strlen(content), error);
    if (ok) g_chmod(path, 0644);
    g_free(content);
    return ok;
}

gboolean desktop_install_entry(const char *launcher, char **installed_path, GError **error) {
    char *path = desktop_entry_path(NULL);
    if (!desktop_write_entry(path, launcher, error)) {
        g_free(path);
        return FALSE;
    }
    char *dir = g_path_get_dirname(path);
    const char *const update_argv[] = {"update-desktop-database", dir, NULL};
    run_command_quiet(update_argv);
    g_free(dir);
    if (installed_path != NULL) *installed_path = path;
    else g_free(path);
    return TRUE;
}

static gboolean query_mime_default(const char *mime, char **out) {
    const char *const argv[] = {"xdg-mime", "query", "default", mime, NULL};
    return run_command(argv, out, NULL);
}

gboolean desktop_register_default(GError **error) {
    const char *const mime_argv[] = {
        "xdg-mime", "default", DESKTOP_FILE_NAME,
        "x-scheme-handler/http", "x-scheme-handler/https", "text/html", NULL,
    };
    GError *mime_error = NULL;
    gboolean mime_ok = run_command(mime_argv, NULL, &mime_error);

    const char *const settings_argv[] = {
        "xdg-settings", "set", "default-web-browser", DESKTOP_FILE_NAME, NULL,
    };
    GError *settings_error = NULL;
    gboolean settings_ok = run_command(settings_argv, NULL, &settings_error);

    if (!mime_ok && !settings_ok) {
        if (error != NULL) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "Could not register the default browser: xdg-mime: %s; xdg-settings: %s",
                        mime_error ? mime_error->message : "failed",
                        settings_error ? settings_error->message : "failed");
        }
        g_clear_error(&mime_error);
        g_clear_error(&settings_error);
        return FALSE;
    }
    g_clear_error(&mime_error);
    g_clear_error(&settings_error);
    return TRUE;
}

static gboolean string_is_ours(const char *value) {
    if (value == NULL) return FALSE;
    char *trimmed = g_strstrip(g_strdup(value));
    gboolean ours = strcmp(trimmed, DESKTOP_FILE_NAME) == 0;
    g_free(trimmed);
    return ours;
}

char *desktop_current_default_browser(void) {
    char *out = NULL;
    const char *const get_argv[] = {"xdg-settings", "get", "default-web-browser", NULL};
    if (run_command(get_argv, &out, NULL)) {
        char *trimmed = g_strstrip(g_strdup(out));
        g_free(out);
        if (trimmed[0] != '\0') return trimmed;
        g_free(trimmed);
    } else {
        g_free(out);
    }
    out = NULL;
    if (query_mime_default("x-scheme-handler/https", &out)) {
        char *trimmed = g_strstrip(g_strdup(out));
        g_free(out);
        return trimmed;
    }
    g_free(out);
    return g_strdup("");
}

gboolean desktop_check_default_browser(void) {
    char *out = NULL;
    const char *const check_argv[] = {
        "xdg-settings", "check", "default-web-browser", DESKTOP_FILE_NAME, NULL,
    };
    if (run_command(check_argv, &out, NULL)) {
        char *trimmed = g_strstrip(g_strdup(out));
        gboolean yes = g_ascii_strcasecmp(trimmed, "yes") == 0;
        g_free(trimmed);
        g_free(out);
        if (yes) return TRUE;
    } else {
        g_free(out);
    }
    char *http = NULL;
    char *https = NULL;
    gboolean ok_http = query_mime_default("x-scheme-handler/http", &http);
    gboolean ok_https = query_mime_default("x-scheme-handler/https", &https);
    gboolean ours = ok_http && ok_https && string_is_ours(http) && string_is_ours(https);
    g_free(http);
    g_free(https);
    return ours;
}

char *desktop_status_text(void) {
    char *path = desktop_entry_path(NULL);
    gboolean installed = g_file_test(path, G_FILE_TEST_EXISTS);
    gboolean is_default = desktop_check_default_browser();
    char *current = desktop_current_default_browser();
    GString *text = g_string_new(NULL);
    if (is_default) {
        g_string_append(text, "Search is the default browser and web handler.\n");
    } else if (current != NULL && current[0] != '\0' && strcmp(current, DESKTOP_FILE_NAME) != 0) {
        g_string_append_printf(text, "Current default browser: %s.\n", current);
    } else {
        g_string_append(text, "Search is not the default browser yet.\n");
    }
    g_string_append_printf(text, "Desktop entry: %s (%s).", path,
                           installed ? "installed" : "not installed");
    g_free(current);
    g_free(path);
    return g_string_free(text, FALSE);
}
