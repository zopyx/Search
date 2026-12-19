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

char *desktop_entry_content_for(const char *exec_path, gboolean include_mailto) {
    char *exec = desktop_quote_exec(exec_path);
    char *mimes = include_mailto
                      ? g_strconcat(DESKTOP_HANDLED_MIMES, DESKTOP_MAILTO_MIME ";", NULL)
                      : g_strdup(DESKTOP_HANDLED_MIMES);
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
        exec, mimes);
    g_free(exec);
    g_free(mimes);
    return content;
}

char *desktop_entry_content(const char *exec_path) {
    return desktop_entry_content_for(exec_path, FALSE);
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

gboolean desktop_write_entry_for(const char *path, const char *launcher, gboolean include_mailto,
                                 GError **error) {
    if (path == NULL || path[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No desktop entry path given.");
        return FALSE;
    }
    char *content = desktop_entry_content_for(launcher, include_mailto);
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

gboolean desktop_write_entry(const char *path, const char *launcher, GError **error) {
    return desktop_write_entry_for(path, launcher, FALSE, error);
}

gboolean desktop_install_entry_for(const char *launcher, gboolean include_mailto,
                                   char **installed_path, GError **error) {
    char *path = desktop_entry_path(NULL);
    if (!desktop_write_entry_for(path, launcher, include_mailto, error)) {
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

gboolean desktop_install_entry(const char *launcher, char **installed_path, GError **error) {
    return desktop_install_entry_for(launcher, FALSE, installed_path, error);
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
    char *mailto = desktop_current_mailto_handler();
    if (strcmp(mailto, DESKTOP_FILE_NAME) == 0) {
        g_string_append(text, "\nMailto links: handled by Search.");
    } else if (mailto[0] != '\0') {
        g_string_append_printf(text, "\nMailto links: %s.", mailto);
    } else {
        g_string_append(text, "\nMailto links: no desktop handler registered.");
    }
    g_free(mailto);
    g_free(current);
    g_free(path);
    return g_string_free(text, FALSE);
}

// ── mailto: links and webmail handler ──────────────────────────────────────

static const DesktopWebmailProvider webmail_providers[] = {
    {"gmail", "Gmail",
     "https://mail.google.com/mail/?view=cm&fs=1&to={to}&su={subject}&body={body}"},
    {"outlook", "Outlook",
     "https://outlook.live.com/mail/0/deeplink/compose?to={to}&subject={subject}&body={body}"},
    {"fastmail", "Fastmail",
     "https://www.fastmail.com/mail/action/compose/?to={to}&subject={subject}&body={body}"},
};

const DesktopWebmailProvider *desktop_webmail_providers(gsize *count) {
    if (count != NULL) *count = G_N_ELEMENTS(webmail_providers);
    return webmail_providers;
}

const char *desktop_webmail_template_for(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(webmail_providers); i++) {
        if (strcmp(webmail_providers[i].id, id) == 0) return webmail_providers[i].template;
    }
    return NULL;
}

static const char *const webmail_placeholders[] = {"to", "cc", "bcc", "subject", "body", NULL};

gboolean desktop_webmail_template_valid(const char *template, GError **error) {
    if (template == NULL || template[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Webmail URL is empty.");
        return FALSE;
    }
    size_t len = strlen(template);
    if (len > 2048) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Webmail URL is too long.");
        return FALSE;
    }
    for (const char *p = template; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c == 0x7f) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Webmail URL must not contain spaces or control characters.");
            return FALSE;
        }
    }
    gboolean https = g_ascii_strncasecmp(template, "https://", 8) == 0;
    gboolean http = g_ascii_strncasecmp(template, "http://", 7) == 0;
    if (!https && !http) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Webmail URL must start with http:// or https://.");
        return FALSE;
    }
    const char *authority = template + (https ? 8 : 7);
    const char *authority_end = authority;
    while (*authority_end && *authority_end != '/' && *authority_end != '?' && *authority_end != '#')
        authority_end++;
    if (authority_end == authority) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Webmail URL has no host.");
        return FALSE;
    }
    for (const char *p = authority; p < authority_end; p++) {
        if (*p == '@') {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Webmail URL must not contain a user name.");
            return FALSE;
        }
    }
    gboolean has_to = FALSE;
    for (const char *p = template; *p; p++) {
        if (*p == '}') {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Webmail URL has an unmatched '}'.");
            return FALSE;
        }
        if (*p != '{') continue;
        const char *end = strchr(p + 1, '}');
        if (end == NULL) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Webmail URL has an unclosed '{'.");
            return FALSE;
        }
        size_t name_len = (size_t)(end - p - 1);
        gboolean known = FALSE;
        for (int i = 0; webmail_placeholders[i] != NULL; i++) {
            if (strlen(webmail_placeholders[i]) == name_len &&
                strncmp(p + 1, webmail_placeholders[i], name_len) == 0) {
                known = TRUE;
                if (strcmp(webmail_placeholders[i], "to") == 0) has_to = TRUE;
                break;
            }
        }
        if (!known) {
            char *name = g_strndup(p + 1, name_len);
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                        "Unknown placeholder {%s} in Webmail URL.", name);
            g_free(name);
            return FALSE;
        }
        p = end;
    }
    if (!has_to) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Webmail URL must contain {to}.");
        return FALSE;
    }
    return TRUE;
}

static char *mailto_unescape(const char *start, size_t len, gboolean allow_newlines,
                             GError **error) {
    GString *out = g_string_sized_new(len);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)start[i];
        if (c == '%') {
            if (i + 2 >= len) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                    "Invalid percent-encoding in mailto link.");
                g_string_free(out, TRUE);
                return NULL;
            }
            int hi = g_ascii_xdigit_value(start[i + 1]);
            int lo = g_ascii_xdigit_value(start[i + 2]);
            if (hi < 0 || lo < 0) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                    "Invalid percent-encoding in mailto link.");
                g_string_free(out, TRUE);
                return NULL;
            }
            c = (unsigned char)((hi << 4) | lo);
            i += 2;
        }
        if (c == 0) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "mailto link contains a NUL character.");
            g_string_free(out, TRUE);
            return NULL;
        }
        if (c < 0x20 || c == 0x7f) {
            gboolean line_break_ok =
                allow_newlines && (c == '\n' || c == '\r' || c == '\t');
            if (!line_break_ok) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                    "mailto link contains a control character.");
                g_string_free(out, TRUE);
                return NULL;
            }
        }
        g_string_append_c(out, (char)c);
    }
    return g_string_free(out, FALSE);
}

static gboolean mailto_address_valid(const char *addr, GError **error) {
    if (addr == NULL || addr[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Empty e-mail address in mailto link.");
        return FALSE;
    }
    size_t len = strlen(addr);
    if (len > 254) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "E-mail address in mailto link is too long.");
        return FALSE;
    }
    if (addr[0] == '-') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "E-mail address in mailto link must not start with '-'.");
        return FALSE;
    }
    const char *at = strchr(addr, '@');
    if (at == NULL || at == addr || at[1] == '\0' || strchr(at + 1, '@') != NULL) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                    "Invalid e-mail address in mailto link: %s", addr);
        return FALSE;
    }
    for (const char *p = addr; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c == 0x7f || c == '<' || c == '>' || c == '"' || c == '\\' ||
            c == ',' || c == '?' || c == '&' || c == '#') {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                        "Invalid character in e-mail address: %s", addr);
            return FALSE;
        }
    }
    return TRUE;
}

// Append a comma-separated address list from a header field (or the URI's
// address part) after percent-decoding and validating every address.
static gboolean mailto_append_addresses(char **dst, const char *value, GError **error) {
    if (value == NULL || value[0] == '\0') return TRUE;
    char **parts = g_strsplit(value, ",", -1);
    for (int i = 0; parts[i] != NULL; i++) {
        char *addr = g_strstrip(g_strdup(parts[i]));
        if (!mailto_address_valid(addr, error)) {
            g_free(addr);
            g_strfreev(parts);
            return FALSE;
        }
        if ((*dst)[0] != '\0') {
            char *joined = g_strconcat(*dst, ",", addr, NULL);
            g_free(*dst);
            *dst = joined;
        } else {
            g_free(*dst);
            *dst = g_strdup(addr);
        }
        g_free(addr);
    }
    g_strfreev(parts);
    return TRUE;
}

void desktop_mailto_clear(DesktopMailto *m) {
    if (m == NULL) return;
    g_free(m->to);
    g_free(m->cc);
    g_free(m->bcc);
    g_free(m->subject);
    g_free(m->body);
    memset(m, 0, sizeof *m);
}

gboolean desktop_mailto_parse(const char *uri, DesktopMailto *out, GError **error) {
    if (out != NULL) memset(out, 0, sizeof *out);
    if (uri == NULL || g_ascii_strncasecmp(uri, "mailto:", 7) != 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Not a mailto: link.");
        return FALSE;
    }
    const char *rest = uri + 7;
    if (strlen(rest) > 4096) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "mailto link is too long.");
        return FALSE;
    }
    for (const char *p = rest; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c == 0x7f) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "mailto link must not contain spaces or control characters.");
            return FALSE;
        }
    }

    DesktopMailto m;
    memset(&m, 0, sizeof m);
    m.to = g_strdup("");
    m.cc = g_strdup("");
    m.bcc = g_strdup("");
    m.subject = g_strdup("");
    m.body = g_strdup("");

    const char *q = strchr(rest, '?');
    size_t addr_len = q != NULL ? (size_t)(q - rest) : strlen(rest);
    size_t pos = 0;
    while (pos < addr_len) {
        size_t start = pos;
        while (pos < addr_len && rest[pos] != ',') pos++;
        size_t token_len = pos - start;
        if (token_len == 0) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Empty e-mail address in mailto link.");
            goto fail;
        }
        char *decoded = mailto_unescape(rest + start, token_len, FALSE, error);
        if (decoded == NULL) goto fail;
        if (!mailto_address_valid(decoded, error)) {
            g_free(decoded);
            goto fail;
        }
        if (m.to[0] != '\0') {
            char *joined = g_strconcat(m.to, ",", decoded, NULL);
            g_free(m.to);
            m.to = joined;
        } else {
            g_free(m.to);
            m.to = g_strdup(decoded);
        }
        g_free(decoded);
        if (pos < addr_len && rest[pos] == ',') {
            pos++;
            if (pos == addr_len) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                    "Empty e-mail address in mailto link.");
                goto fail;
            }
        }
    }

    if (q != NULL) {
        const char *p = q + 1;
        while (*p != '\0') {
            const char *amp = strchr(p, '&');
            size_t item_len = amp != NULL ? (size_t)(amp - p) : strlen(p);
            if (item_len > 0) {
                const char *eq = memchr(p, '=', item_len);
                size_t key_len = eq != NULL ? (size_t)(eq - p) : item_len;
                const char *val_start = eq != NULL ? eq + 1 : p + item_len;
                size_t val_len = eq != NULL ? item_len - key_len - 1 : 0;
                char *key = mailto_unescape(p, key_len, FALSE, error);
                if (key == NULL) goto fail;
                if (g_ascii_strcasecmp(key, "to") == 0 || g_ascii_strcasecmp(key, "cc") == 0 ||
                    g_ascii_strcasecmp(key, "bcc") == 0 || g_ascii_strcasecmp(key, "subject") == 0 ||
                    g_ascii_strcasecmp(key, "body") == 0) {
                    gboolean is_body = g_ascii_strcasecmp(key, "body") == 0;
                    gboolean is_subject = g_ascii_strcasecmp(key, "subject") == 0;
                    char *value = mailto_unescape(val_start, val_len, is_body, error);
                    if (value == NULL) {
                        g_free(key);
                        goto fail;
                    }
                    if (g_ascii_strcasecmp(key, "to") == 0 ||
                        g_ascii_strcasecmp(key, "cc") == 0 ||
                        g_ascii_strcasecmp(key, "bcc") == 0) {
                        char **dst = g_ascii_strcasecmp(key, "to") == 0
                                         ? &m.to
                                         : (g_ascii_strcasecmp(key, "cc") == 0 ? &m.cc : &m.bcc);
                        if (!mailto_append_addresses(dst, value, error)) {
                            g_free(value);
                            g_free(key);
                            goto fail;
                        }
                    } else if (is_subject) {
                        g_free(m.subject);
                        m.subject = g_strdup(value);
                    } else if (is_body) {
                        g_free(m.body);
                        m.body = g_strdup(value);
                    }
                    g_free(value);
                }
                g_free(key);
            }
            if (amp == NULL) break;
            p = amp + 1;
        }
    }

    if (out != NULL) {
        *out = m;
    } else {
        desktop_mailto_clear(&m);
    }
    return TRUE;

fail:
    desktop_mailto_clear(&m);
    return FALSE;
}

char *desktop_mailto_compose_url_parsed(const char *template, const DesktopMailto *mailto,
                                        GError **error) {
    if (!desktop_webmail_template_valid(template, error)) return NULL;
    if (mailto == NULL) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No mailto fields given.");
        return NULL;
    }
    const char *values[] = {
        mailto->to ? mailto->to : "",
        mailto->cc ? mailto->cc : "",
        mailto->bcc ? mailto->bcc : "",
        mailto->subject ? mailto->subject : "",
        mailto->body ? mailto->body : "",
    };
    const char *names[] = {"to", "cc", "bcc", "subject", "body"};
    GString *out = g_string_new(NULL);
    const char *p = template;
    while (*p != '\0') {
        if (*p == '{') {
            const char *end = strchr(p + 1, '}');
            if (end == NULL) break; // validation already rejected this
            size_t name_len = (size_t)(end - p - 1);
            for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
                if (strlen(names[i]) == name_len &&
                    strncmp(p + 1, names[i], name_len) == 0) {
                    char *escaped = g_uri_escape_string(values[i], NULL, FALSE);
                    g_string_append(out, escaped);
                    g_free(escaped);
                    break;
                }
            }
            p = end + 1;
            continue;
        }
        g_string_append_c(out, *p);
        p++;
    }
    return g_string_free(out, FALSE);
}

char *desktop_mailto_compose_url(const char *template, const char *uri, GError **error) {
    DesktopMailto mailto;
    if (!desktop_mailto_parse(uri, &mailto, error)) return NULL;
    char *url = desktop_mailto_compose_url_parsed(template, &mailto, error);
    desktop_mailto_clear(&mailto);
    return url;
}

char **desktop_mailto_xdg_email_argv(const char *uri) {
    char **argv = g_new0(char *, 3);
    argv[0] = g_strdup("xdg-email");
    argv[1] = g_strdup(uri != NULL ? uri : "");
    argv[2] = NULL;
    return argv;
}

gboolean desktop_mailto_launch_external(const char *uri, GError **error) {
    DesktopMailto mailto;
    if (!desktop_mailto_parse(uri, &mailto, error)) return FALSE;
    desktop_mailto_clear(&mailto);
    char **argv = desktop_mailto_xdg_email_argv(uri);
    GError *spawn_error = NULL;
    gboolean ok = g_spawn_async(NULL, argv, NULL,
                                G_SPAWN_DEFAULT | G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                                &spawn_error);
    g_strfreev(argv);
    if (!ok) {
        if (error != NULL) *error = spawn_error;
        else if (spawn_error != NULL) g_error_free(spawn_error);
        return FALSE;
    }
    return TRUE;
}

gboolean desktop_register_mailto(GError **error) {
    const char *const argv[] = {"xdg-mime", "default", DESKTOP_FILE_NAME, DESKTOP_MAILTO_MIME,
                                NULL};
    return run_command(argv, NULL, error);
}

char *desktop_current_mailto_handler(void) {
    char *out = NULL;
    if (query_mime_default(DESKTOP_MAILTO_MIME, &out)) {
        char *trimmed = g_strstrip(g_strdup(out));
        g_free(out);
        return trimmed;
    }
    g_free(out);
    return g_strdup("");
}

static void mimeapps_remove_ours(const char *path) {
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_file(file, path, G_KEY_FILE_KEEP_COMMENTS, NULL)) {
        g_key_file_free(file);
        return;
    }
    gboolean changed = FALSE;
    static const char *const groups[] = {"Default Applications", "Added Associations", NULL};
    for (int g = 0; groups[g] != NULL; g++) {
        char *value = g_key_file_get_string(file, groups[g], DESKTOP_MAILTO_MIME, NULL);
        if (value == NULL) continue;
        char **parts = g_strsplit(value, ";", -1);
        GString *keep = g_string_new(NULL);
        for (int i = 0; parts[i] != NULL; i++) {
            if (parts[i][0] == '\0' || strcmp(parts[i], DESKTOP_FILE_NAME) == 0) continue;
            g_string_append(keep, parts[i]);
            g_string_append_c(keep, ';');
        }
        if (strcmp(keep->str, value) != 0) {
            changed = TRUE;
            if (keep->len == 0)
                g_key_file_remove_key(file, groups[g], DESKTOP_MAILTO_MIME, NULL);
            else
                g_key_file_set_string(file, groups[g], DESKTOP_MAILTO_MIME, keep->str);
        }
        g_string_free(keep, TRUE);
        g_strfreev(parts);
        g_free(value);
    }
    if (changed) {
        gsize len = 0;
        char *data = g_key_file_to_data(file, &len, NULL);
        GError *write_error = NULL;
        if (!g_file_set_contents(path, data, (gssize)len, &write_error)) {
            g_warning("search: could not update %s: %s", path,
                      write_error != NULL ? write_error->message : "unknown error");
        }
        g_clear_error(&write_error);
        g_free(data);
    }
    g_key_file_free(file);
}

gboolean desktop_unregister_mailto(GError **error) {
    (void)error;
    char *config = g_build_filename(g_get_user_config_dir(), "mimeapps.list", NULL);
    char *shared = g_build_filename(g_get_user_data_dir(), "applications", "mimeapps.list", NULL);
    mimeapps_remove_ours(config);
    mimeapps_remove_ours(shared);
    g_free(config);
    g_free(shared);
    return TRUE;
}
