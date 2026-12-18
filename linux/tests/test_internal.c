#include "internal.h"
#include "updater.h"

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
    char *esc = internal_html_escape("<a href=\"x\">Tom & 'Jerry'</a>");
    EXPECT(strcmp(esc, "&lt;a href=&quot;x&quot;&gt;Tom &amp; &#39;Jerry&#39;&lt;/a&gt;") == 0, "escape");
    g_free(esc);

    PageLink links[2] = {
        {"heise <online>", "https://www.heise.de/"},
        {"Example & more", "https://example.com/?a=1&b=2"},
    };
    char *page = internal_page("history", links, 2);
    EXPECT(strstr(page, "<title>History</title>") != NULL, "title");
    EXPECT(strstr(page, "https://www.heise.de/") != NULL, "link href");
    EXPECT(strstr(page, "heise &lt;online&gt;") != NULL, "escaped title");
    EXPECT(strstr(page, "https://example.com/?a=1&amp;b=2") != NULL, "escaped href");
    EXPECT(strstr(page, "prefers-color-scheme: dark") != NULL, "dark mode");
    g_free(page);

    char *empty = internal_page("bookmarks", NULL, 0);
    EXPECT(strstr(empty, "Nothing here yet.") != NULL, "empty state");
    g_free(empty);

    char *none = internal_page("nonsense", NULL, 0);
    EXPECT(strstr(none, "Not found") != NULL, "unknown page");
    g_free(none);

    char *about = internal_page("about", NULL, 0);
    EXPECT(strstr(about, "GTK 4 and WebKitGTK 6.0") != NULL, "about text");
    char want_version[64];
    snprintf(want_version, sizeof want_version, "Version %s", SEARCH_LINUX_VERSION);
    EXPECT(strstr(about, want_version) != NULL, "about version");
    EXPECT(strstr(about, "github.com/zopyx/Search/releases") != NULL, "about releases link");
    EXPECT(strstr(about, "Passkeys (WebAuthn) are not available on Linux") != NULL, "about passkey note");
    EXPECT(strstr(about, "macOS-only services are not available on Linux") != NULL, "about macOS services note");
    EXPECT(strstr(about, "iCloud sync") != NULL && strstr(about, "App Store") != NULL &&
           strstr(about, "Handoff") != NULL && strstr(about, "Apple Passwords") != NULL,
           "about names Apple-only services");
    EXPECT(strstr(about, "xdg-mime and xdg-settings") != NULL, "about desktop integration note");
    EXPECT(strstr(about, "Andreas Jung") != NULL, "about author");
    EXPECT(strstr(about, "andreas@andreas-jung.com") != NULL, "about author email");
    EXPECT(strstr(about, "www.andreas-jung.com") != NULL, "about author website");
    EXPECT(strstr(about, "human assistance by AI") != NULL, "about AI assistance note");
    g_free(about);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("internal: all passed\n");
    return 0;
}
