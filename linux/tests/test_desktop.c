#include "desktop.h"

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
    // Keep XDG_CONFIG_HOME / XDG_DATA_HOME inside a temp tree for the
    // mimeapps.list checks below (set before GLib caches the directories).
    char *xdg_root = g_dir_make_tmp("search-desktop-xdg-XXXXXX", NULL);
    char *xdg_config = g_build_filename(xdg_root, "config", NULL);
    char *xdg_data = g_build_filename(xdg_root, "data", NULL);
    g_mkdir_with_parents(xdg_data, 0755);
    g_mkdir_with_parents(xdg_config, 0755);
    g_setenv("XDG_DATA_HOME", xdg_data, TRUE);
    g_setenv("XDG_CONFIG_HOME", xdg_config, TRUE);

    // Exec quoting: plain paths stay bare, spaces/quoting chars are wrapped,
    // and literal percent signs are doubled as the desktop spec requires.
    char *q = desktop_quote_exec("search");
    EXPECT(strcmp(q, "search") == 0, "plain exec path");
    g_free(q);

    q = desktop_quote_exec("/home/me/My Apps/search");
    EXPECT(strcmp(q, "\"/home/me/My Apps/search\"") == 0, "spaced exec path quoted");
    g_free(q);

    q = desktop_quote_exec("/tmp/a$b/search");
    EXPECT(strcmp(q, "\"/tmp/a\\$b/search\"") == 0, "dollar escaped when quoted");
    g_free(q);

    q = desktop_quote_exec("/tmp/100%/search");
    EXPECT(strcmp(q, "/tmp/100%%/search") == 0, "percent doubled");
    g_free(q);

    // Entry content has every required key and the MimeType line the task
    // registers (http/https/text/html).
    char *content = desktop_entry_content("/opt/Search App/search");
    EXPECT(content != NULL, "entry content");
    EXPECT(strstr(content, "[Desktop Entry]\n") == content, "desktop group first");
    EXPECT(strstr(content, "Type=Application\n") != NULL, "Type");
    EXPECT(strstr(content, "Name=Search\n") != NULL, "Name");
    EXPECT(strstr(content, "Exec=\"/opt/Search App/search\" %U\n") != NULL, "Exec quoted with %U");
    EXPECT(strstr(content, "MimeType=x-scheme-handler/http;x-scheme-handler/https;text/html;"
                           "x-scheme-handler/about;x-scheme-handler/unknown;\n") != NULL,
           "MimeType http/https/text/html plus xdg-settings' about/unknown");
    EXPECT(strstr(content, "Categories=Network;WebBrowser;\n") != NULL, "Categories");
    EXPECT(strstr(content, "X-GNOME-UsesNotifications=true\n") != NULL, "notifications hint");
    EXPECT(strstr(content, "Terminal=false\n") != NULL, "Terminal false");
    g_free(content);

    // The shipped template matches the generated entry for `search`.
    char *shipped = NULL;
    gsize shipped_len = 0;
    if (g_file_get_contents("search.desktop", &shipped, &shipped_len, NULL)) {
        char *expected = desktop_entry_content("search");
        EXPECT(strcmp(shipped, expected) == 0, "search.desktop matches generated content");
        g_free(expected);
        g_free(shipped);
    } else {
        fprintf(stderr, "FAIL could not read search.desktop\n");
        failures++;
    }

    // XDG data dir -> applications/<app id>.desktop.
    char *path = desktop_entry_path("/home/someone/.local/share");
    EXPECT(strcmp(path, "/home/someone/.local/share/applications/app.searchbrowser.SearchLinux.desktop") == 0,
           "entry path under XDG data home");
    g_free(path);
    path = desktop_entry_path("");
    EXPECT(g_str_has_suffix(path, "/applications/app.searchbrowser.SearchLinux.desktop"),
           "empty data home falls back to XDG");
    g_free(path);

    // Launcher resolution: sibling executable `search` wins over search.bin.
    char *dir = g_dir_make_tmp("search-desktop-XXXXXX", NULL);
    char *bin = g_build_filename(dir, "search.bin", NULL);
    char *launcher = g_build_filename(dir, "search", NULL);
    EXPECT(g_file_set_contents(bin, "bin", -1, NULL), "write fake binary");
    char *resolved = desktop_launcher_from_exe(bin);
    EXPECT(strcmp(resolved, bin) == 0, "no sibling launcher -> binary");
    g_free(resolved);
    EXPECT(g_file_set_contents(launcher, "#!/bin/sh\n", -1, NULL), "write fake launcher");
    g_chmod(launcher, 0755);
    resolved = desktop_launcher_from_exe(bin);
    EXPECT(strcmp(resolved, launcher) == 0, "executable sibling search wins");
    g_free(resolved);

    // Write/install into a temp data home: creates folders and exact content.
    char *data_home = g_build_filename(dir, "share", NULL);
    char *entry = desktop_entry_path(data_home);
    GError *error = NULL;
    EXPECT(desktop_write_entry(entry, launcher, &error), "write entry");
    EXPECT(error == NULL, "write entry leaves no error");
    char *read_back = NULL;
    gsize read_len = 0;
    EXPECT(g_file_get_contents(entry, &read_back, &read_len, NULL), "read installed entry");
    char *expected = desktop_entry_content(launcher);
    EXPECT(read_back != NULL && strcmp(read_back, expected) == 0, "installed entry matches content");
    g_free(expected);
    g_free(read_back);

    g_remove(entry);
    g_free(entry);
    g_remove(data_home);
    g_free(data_home);
    g_remove(launcher);
    g_remove(bin);
    g_rmdir(dir);
    g_free(launcher);
    g_free(bin);
    g_free(dir);

    // ── mailto / webmail handler ───────────────────────────────────────────
    // Opt-in registration: the default entry stays without mailto; the
    // include_mailto variant appends x-scheme-handler/mailto to MimeType.
    char *plain_entry = desktop_entry_content("search");
    EXPECT(strstr(plain_entry, "x-scheme-handler/mailto") == NULL,
           "default entry does not register mailto");
    g_free(plain_entry);
    char *mailto_entry = desktop_entry_content_for("search", TRUE);
    EXPECT(strstr(mailto_entry,
                  "MimeType=x-scheme-handler/http;x-scheme-handler/https;text/html;"
                  "x-scheme-handler/about;x-scheme-handler/unknown;"
                  "x-scheme-handler/mailto;\n") != NULL,
           "mailto entry registers x-scheme-handler/mailto");
    g_free(mailto_entry);

    char *mdir = g_dir_make_tmp("search-desktop-mailto-XXXXXX", NULL);
    char *mentry = g_build_filename(mdir, "app.searchbrowser.SearchLinux.desktop", NULL);
    GError *merror = NULL;
    EXPECT(desktop_write_entry_for(mentry, "search", TRUE, &merror), "write mailto entry");
    EXPECT(merror == NULL, "write mailto entry leaves no error");
    char *mread = NULL;
    gsize mlen = 0;
    EXPECT(g_file_get_contents(mentry, &mread, &mlen, NULL), "read mailto entry");
    EXPECT(mread != NULL && strstr(mread, "x-scheme-handler/mailto;") != NULL,
           "written mailto entry has the MIME type");
    g_free(mread);
    g_remove(mentry);
    g_free(mentry);
    g_rmdir(mdir);
    g_free(mdir);

    // Built-in providers.
    gsize provider_count = 0;
    const DesktopWebmailProvider *providers = desktop_webmail_providers(&provider_count);
    EXPECT(providers != NULL && provider_count >= 3, "webmail providers listed");
    EXPECT(desktop_webmail_template_for("gmail") != NULL, "gmail template");
    EXPECT(desktop_webmail_template_for("outlook") != NULL, "outlook template");
    EXPECT(desktop_webmail_template_for("fastmail") != NULL, "fastmail template");
    EXPECT(desktop_webmail_template_for("nope") == NULL, "unknown provider returns NULL");
    for (gsize i = 0; i < provider_count; i++) {
        GError *perr = NULL;
        EXPECT(desktop_webmail_template_valid(providers[i].template, &perr),
               "provider template valid");
        EXPECT(perr == NULL, "provider template leaves no error");
        g_clear_error(&perr);
    }

    // Template validation.
    GError *err = NULL;
    EXPECT(desktop_webmail_template_valid("https://mail.example.com/compose?to={to}", &err),
           "custom template valid");
    g_clear_error(&err);
    EXPECT(desktop_webmail_template_valid("http://127.0.0.1:8080/compose?to={to}", &err),
           "http template valid");
    g_clear_error(&err);
    EXPECT(desktop_webmail_template_valid(
               "https://mail.example.com/c?to={to}&cc={cc}&subject={subject}&body={body}", &err),
           "all placeholders valid");
    g_clear_error(&err);
    const char *bad_templates[] = {
        "",
        "javascript:alert(1)?to={to}",
        "file:///tmp/x?to={to}",
        "ftp://example.com/?to={to}",
        "https://example.com/compose",
        "https://example.com/?x={subject}",
        "https://example.com/?to={to}&x={from}",
        "https://example.com/?to={to",
        "https://example.com/?to={to}}",
        "https://example.com/?to={to} has space",
        "https:///to={to}",
        "https://user@example.com/?to={to}",
        NULL,
    };
    for (int i = 0; bad_templates[i] != NULL; i++) {
        err = NULL;
        EXPECT(!desktop_webmail_template_valid(bad_templates[i], &err),
               "invalid template rejected");
        EXPECT(err != NULL, "invalid template sets an error");
        g_clear_error(&err);
    }

    // mailto: parsing (RFC 6068) with percent-decoding.
    DesktopMailto msg;
    err = NULL;
    EXPECT(desktop_mailto_parse("mailto:user@example.com?subject=Hello%20World&body=Line%201%0ALine%202",
                                &msg, &err),
           "parse basic mailto");
    EXPECT(err == NULL, "parse basic leaves no error");
    EXPECT(strcmp(msg.to, "user@example.com") == 0, "parse to");
    EXPECT(strcmp(msg.subject, "Hello World") == 0, "parse subject");
    EXPECT(strcmp(msg.body, "Line 1\nLine 2") == 0, "parse body with line break");
    EXPECT(strcmp(msg.cc, "") == 0 && strcmp(msg.bcc, "") == 0, "missing cc/bcc empty");
    desktop_mailto_clear(&msg);

    EXPECT(desktop_mailto_parse("mailto:a@example.com,b@example.com?cc=c@example.com"
                                "&bcc=d@example.com&to=e@example.com",
                                &msg, &err),
           "parse address list and headers");
    EXPECT(strcmp(msg.to, "a@example.com,b@example.com,e@example.com") == 0, "parse to list");
    EXPECT(strcmp(msg.cc, "c@example.com") == 0, "parse cc");
    EXPECT(strcmp(msg.bcc, "d@example.com") == 0, "parse bcc");
    desktop_mailto_clear(&msg);

    EXPECT(desktop_mailto_parse("MAILTO:?subject=Only%20Subject", &msg, &err),
           "parse empty address with subject");
    EXPECT(strcmp(msg.to, "") == 0, "empty to allowed");
    EXPECT(strcmp(msg.subject, "Only Subject") == 0, "uppercase scheme parsed");
    desktop_mailto_clear(&msg);

    EXPECT(desktop_mailto_parse("mailto:user@example.com?subject=Hi&charset=utf-8&x-unknown=1",
                                &msg, &err),
           "unknown header fields ignored");
    EXPECT(strcmp(msg.subject, "Hi") == 0, "known field kept with unknown ones");
    desktop_mailto_clear(&msg);

    const char *bad_mailtos[] = {
        "https://example.com/",
        "mailto:not-an-email",
        "mailto:user@",
        "mailto:@example.com",
        "mailto:a@@b.example",
        "mailto:-x@example.com",
        "mailto:user@example.com ",
        "mailto: user@example.com",
        "mailto:a@example.com,,b@example.com",
        "mailto:user@example.com?subject=Bad%ZZ",
        "mailto:user@example.com?subject=Bad%0D%0ABcc:evil@example.com",
        "mailto:user@example.com?subject=Bad%00Value",
        "mailto:user@example.com?cc=not-an-email",
        "mailto:user@example.com?subject=%0A",
        NULL,
    };
    for (int i = 0; bad_mailtos[i] != NULL; i++) {
        err = NULL;
        EXPECT(!desktop_mailto_parse(bad_mailtos[i], &msg, &err), "invalid mailto rejected");
        EXPECT(err != NULL, "invalid mailto sets an error");
        g_clear_error(&err);
    }

    // Compose URL: values percent-encoded, placeholders substituted only.
    err = NULL;
    char *compose = desktop_mailto_compose_url(
        desktop_webmail_template_for("gmail"),
        "mailto:user@example.com?subject=Hello%20World&body=a%26b%2Bc", &err);
    EXPECT(compose != NULL && err == NULL, "compose URL built");
    EXPECT(compose != NULL &&
               strcmp(compose,
                      "https://mail.google.com/mail/?view=cm&fs=1&to=user%40example.com"
                      "&su=Hello%20World&body=a%26b%2Bc") == 0,
           "gmail compose URL exact");
    g_free(compose);

    compose = desktop_mailto_compose_url(
        "http://127.0.0.1:9/compose?to={to}&cc={cc}&bcc={bcc}&subject={subject}&body={body}",
        "mailto:a@b.example?cc=c@d.example&bcc=e@f.example&subject=S%20ub&body=B%0Ady", &err);
    EXPECT(compose != NULL &&
               strcmp(compose,
                      "http://127.0.0.1:9/compose?to=a%40b.example&cc=c%40d.example"
                      "&bcc=e%40f.example&subject=S%20ub&body=B%0Ady") == 0,
           "custom template substitutes every placeholder");
    g_free(compose);

    err = NULL;
    compose = desktop_mailto_compose_url("javascript:alert(1)?to={to}", "mailto:a@b.example", &err);
    EXPECT(compose == NULL, "invalid template yields no compose URL");
    EXPECT(err != NULL, "invalid template compose sets an error");
    g_clear_error(&err);

    // xdg-email argv and spawn: a fake xdg-email in PATH records the URI.
    char **argv = desktop_mailto_xdg_email_argv("mailto:a@b.example?subject=Hi");
    EXPECT(argv != NULL && strcmp(argv[0], "xdg-email") == 0 &&
               strcmp(argv[1], "mailto:a@b.example?subject=Hi") == 0 && argv[2] == NULL,
           "xdg-email argv");
    g_strfreev(argv);

    char *fakedir = g_dir_make_tmp("search-fake-bin-XXXXXX", NULL);
    char *fake = g_build_filename(fakedir, "xdg-email", NULL);
    char *logpath = g_build_filename(fakedir, "email.log", NULL);
    g_setenv("SEARCH_FAKE_EMAIL_LOG", logpath, TRUE);
    g_file_set_contents(fake,
                        "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$SEARCH_FAKE_EMAIL_LOG\"\n", -1,
                        NULL);
    g_chmod(fake, 0755);
    char *old_path = g_strdup(g_getenv("PATH"));
    char *new_path = g_strdup_printf("%s:%s", fakedir, old_path ? old_path : "");
    g_setenv("PATH", new_path, TRUE);
    err = NULL;
    EXPECT(desktop_mailto_launch_external("mailto:fallback@example.com?subject=Fallback", &err),
           "external mail launch spawns xdg-email");
    EXPECT(err == NULL, "external launch leaves no error");
    gboolean logged = FALSE;
    char *logtext = NULL;
    for (int i = 0; i < 100; i++) {
        if (g_file_get_contents(logpath, &logtext, NULL, NULL) && logtext[0] != '\0') {
            logged = TRUE;
            break;
        }
        g_usleep(20000);
    }
    EXPECT(logged && logtext != NULL &&
               g_str_has_prefix(logtext, "mailto:fallback@example.com?subject=Fallback\n"),
           "xdg-email received the mailto URI");
    g_free(logtext);
    err = NULL;
    EXPECT(!desktop_mailto_launch_external("mailto:not-an-email", &err),
           "invalid mailto is not passed to xdg-email");
    EXPECT(err != NULL, "invalid external launch sets an error");
    g_clear_error(&err);
    g_setenv("PATH", old_path ? old_path : "", TRUE);
    g_free(new_path);
    g_free(old_path);
    g_remove(logpath);
    g_remove(fake);
    g_rmdir(fakedir);
    g_free(logpath);
    g_free(fake);
    g_free(fakedir);

    // Register / query / unregister with a fake xdg-mime.
    char *xdir = g_dir_make_tmp("search-fake-xdg-XXXXXX", NULL);
    char *xbin = g_build_filename(xdir, "xdg-mime", NULL);
    char *xlog = g_build_filename(xdir, "xdg-mime.log", NULL);
    g_setenv("SEARCH_FAKE_XDG_LOG", xlog, TRUE);
    g_file_set_contents(xbin,
                        "#!/bin/sh\n"
                        "printf '%s\\n' \"$*\" >> \"$SEARCH_FAKE_XDG_LOG\"\n"
                        "if [ \"$1\" = query ]; then echo app.searchbrowser.SearchLinux.desktop; fi\n",
                        -1, NULL);
    g_chmod(xbin, 0755);
    old_path = g_strdup(g_getenv("PATH"));
    new_path = g_strdup_printf("%s:%s", xdir, old_path ? old_path : "");
    g_setenv("PATH", new_path, TRUE);
    err = NULL;
    EXPECT(desktop_register_mailto(&err), "register mailto");
    EXPECT(err == NULL, "register mailto leaves no error");
    char *handler = desktop_current_mailto_handler();
    EXPECT(strcmp(handler, DESKTOP_FILE_NAME) == 0, "mailto handler query");
    g_free(handler);
    char *xlogtext = NULL;
    EXPECT(g_file_get_contents(xlog, &xlogtext, NULL, NULL), "read fake xdg-mime log");
    EXPECT(xlogtext != NULL &&
               strstr(xlogtext, "default app.searchbrowser.SearchLinux.desktop "
                                "x-scheme-handler/mailto\n") != NULL,
           "xdg-mime default called for mailto");
    g_free(xlogtext);
    g_setenv("PATH", old_path ? old_path : "", TRUE);
    g_free(new_path);
    g_free(old_path);
    g_remove(xlog);
    g_remove(xbin);
    g_rmdir(xdir);
    g_free(xlog);
    g_free(xbin);
    g_free(xdir);

    // Unregister removes only our entry from both mimeapps.list groups.
    g_mkdir_with_parents(xdg_config, 0755);
    char *appdir = g_build_filename(xdg_data, "applications", NULL);
    g_mkdir_with_parents(appdir, 0755);
    g_free(appdir);
    char *mimeapps = g_build_filename(xdg_config, "mimeapps.list", NULL);
    g_file_set_contents(mimeapps,
                        "[Default Applications]\n"
                        "x-scheme-handler/mailto=other.desktop;app.searchbrowser.SearchLinux.desktop;\n"
                        "[Added Associations]\n"
                        "x-scheme-handler/mailto=app.searchbrowser.SearchLinux.desktop;other.desktop;\n",
                        -1, NULL);
    err = NULL;
    EXPECT(desktop_unregister_mailto(&err), "unregister mailto succeeds");
    EXPECT(err == NULL, "unregister mailto leaves no error");
    char *after = NULL;
    EXPECT(g_file_get_contents(mimeapps, &after, NULL, NULL), "read mimeapps after unregister");
    EXPECT(after != NULL && strstr(after, "other.desktop;") != NULL, "other handler kept");
    EXPECT(after != NULL && strstr(after, DESKTOP_FILE_NAME) == NULL,
           "our mailto default removed from mimeapps.list");
    g_free(after);
    g_file_set_contents(mimeapps,
                        "[Default Applications]\n"
                        "x-scheme-handler/mailto=app.searchbrowser.SearchLinux.desktop\n",
                        -1, NULL);
    EXPECT(desktop_unregister_mailto(&err), "unregister mailto only entry");
    after = NULL;
    EXPECT(g_file_get_contents(mimeapps, &after, NULL, NULL), "read mimeapps after removal");
    EXPECT(after != NULL && strstr(after, "x-scheme-handler/mailto") == NULL,
           "sole mailto key removed entirely");
    g_free(after);
    g_remove(mimeapps);
    g_free(mimeapps);
    g_free(xdg_config);
    g_free(xdg_data);
    g_free(xdg_root);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("desktop: all passed\n");
    return 0;
}
