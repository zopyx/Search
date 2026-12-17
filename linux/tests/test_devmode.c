#include "devmode.h"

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

static void expect_host(const char *uri, const char *wanted) {
    char *host = devmode_host_of(uri);
    if (g_strcmp0(host, wanted) != 0) {
        fprintf(stderr, "  host(%s) = %s, wanted %s\n", uri ? uri : "(null)",
                host ? host : "(null)", wanted ? wanted : "(null)");
        EXPECT(FALSE, "host of URI");
    }
    g_free(host);
}

int main(void) {
    expect_host("https://LocalHost:8080/page", "localhost");
    expect_host("http://[::1]:3000/", "::1");
    expect_host("https://Example.COM./a", "example.com");
    expect_host("https://sub.localhost/x", "sub.localhost");
    expect_host("file:///tmp/page.html", NULL);
    expect_host("search://about", NULL);
    expect_host("ftp://example.com/x", NULL);
    expect_host("http:///no-host", NULL);
    expect_host(NULL, NULL);

    EXPECT(devmode_is_local_host("localhost"), "localhost is local");
    EXPECT(devmode_is_local_host("LocalHost"), "host case is ignored");
    EXPECT(devmode_is_local_host("sub.localhost"), ".localhost is local");
    EXPECT(devmode_is_local_host("app.test"), ".test is local");
    EXPECT(devmode_is_local_host("127.0.0.1"), "127.0.0.1 is local");
    EXPECT(devmode_is_local_host("127.255.0.9"), "127/8 is local");
    EXPECT(!devmode_is_local_host("127.0.0.256"), "octet above 255 is not local");
    EXPECT(!devmode_is_local_host("127.1"), "short 127 form is not local");
    EXPECT(!devmode_is_local_host("128.0.0.1"), "128.0.0.1 is not local");
    EXPECT(!devmode_is_local_host("example.com"), "example.com is not local");
    EXPECT(devmode_is_local_host("::1"), "::1 is local");
    EXPECT(devmode_is_local_host("[::1]"), "bracketed ::1 is local");
    EXPECT(devmode_is_local_host("0.0.0.0"), "0.0.0.0 is local");
    EXPECT(devmode_is_local_uri("http://localhost:8000/a"), "local URI");
    EXPECT(!devmode_is_local_uri("https://example.com"), "public URI");

    char *dir = g_dir_make_tmp("search-devmode-XXXXXX", NULL);
    char *path = g_build_filename(dir, "devmode.ini", NULL);
    DevMode *dm = devmode_open(path);

    // Local sites on by themselves; any other site off.
    EXPECT(devmode_is_on(dm, "http://localhost:8000/", TRUE), "localhost on by itself");
    EXPECT(!devmode_is_on(dm, "http://localhost:8000/", FALSE), "localhost off when local off");
    EXPECT(!devmode_is_on(dm, "https://example.com/", TRUE), "public site off by itself");
    EXPECT(!devmode_is_on(dm, "search://about", TRUE), "internal page not in developer mode");

    // Turning a local site off by hand sticks across restarts.
    devmode_set(dm, "http://localhost:8000/", FALSE, TRUE);
    EXPECT(!devmode_is_on(dm, "http://localhost:8000/any", TRUE), "localhost turned off");
    devmode_save(dm);
    devmode_free(dm);
    dm = devmode_open(path);
    EXPECT(!devmode_is_on(dm, "http://localhost:9000/", TRUE), "off choice restored");

    // Turning a public site on sticks; turning it back off forgets it.
    EXPECT(devmode_toggle(dm, "https://example.com/", TRUE), "toggle turns example.com on");
    EXPECT(devmode_is_on(dm, "https://example.com/deep", TRUE), "example.com on");
    devmode_save(dm);
    devmode_free(dm);
    dm = devmode_open(path);
    EXPECT(devmode_is_on(dm, "https://example.com/deep", TRUE), "on choice restored");
    devmode_set(dm, "https://example.com/deep", FALSE, TRUE);
    EXPECT(!devmode_is_on(dm, "https://example.com/", TRUE), "example.com off again");
    devmode_save(dm);
    devmode_free(dm);

    // The override that says "off" for localhost stays; the one matching the
    // default (none for example.com) is gone from the file.
    GKeyFile *file = g_key_file_new();
    EXPECT(g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL), "devmode.ini exists");
    EXPECT(g_key_file_has_key(file, "sites", "localhost", NULL), "localhost override saved");
    EXPECT(!g_key_file_has_key(file, "sites", "example.com", NULL), "default choice not saved");
    g_key_file_free(file);

    // Setting a local site back on removes the override.
    dm = devmode_open(path);
    devmode_set(dm, "http://localhost:8000/", TRUE, TRUE);
    devmode_save(dm);
    devmode_free(dm);
    file = g_key_file_new();
    EXPECT(g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL), "devmode.ini readable");
    EXPECT(!g_key_file_has_key(file, "sites", "localhost", NULL), "localhost back to default");
    g_key_file_free(file);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("devmode: all passed\n");
    return 0;
}
