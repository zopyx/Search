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

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("desktop: all passed\n");
    return 0;
}
