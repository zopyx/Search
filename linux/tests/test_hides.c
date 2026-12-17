#include "hides.h"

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
    char *dir = g_dir_make_tmp("search-hides-XXXXXX", NULL);
    char *path = g_build_filename(dir, "hides.ini", NULL);

    Hides *h = hides_open(path);
    EXPECT(hides_count(h) == 0, "empty at start");
    EXPECT(hides_css_for(h, "example.com") == NULL, "no css at start");

    EXPECT(hides_add(h, "example.com", ".cookie-banner") == TRUE, "add selector");
    EXPECT(hides_add(h, "example.com", ".cookie-banner") == FALSE, "duplicate not added");
    EXPECT(hides_add(h, "example.com", "#sidebar") == TRUE, "second selector");
    EXPECT(hides_add(h, "heise.de", ".ads") == TRUE, "other host");
    EXPECT(hides_count(h) == 3, "three selectors");

    char *css = hides_css_for(h, "example.com");
    EXPECT(css != NULL, "css exists");
    if (css) {
        EXPECT(strstr(css, ".cookie-banner { display: none !important; }") != NULL, "banner rule");
        EXPECT(strstr(css, "#sidebar { display: none !important; }") != NULL, "sidebar rule");
        EXPECT(strstr(css, ".ads") == NULL, "other host not included");
    }
    g_free(css);
    EXPECT(hides_css_for(h, "unrelated.org") == NULL, "no rules for other host");
    hides_free(h);

    // Saved and read back.
    Hides *again = hides_open(path);
    EXPECT(hides_count(again) == 3, "persisted");
    char *css2 = hides_css_for(again, "heise.de");
    EXPECT(css2 && strstr(css2, ".ads") != NULL, "persisted rule");
    g_free(css2);
    hides_free(again);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("hides: all passed\n");
    return 0;
}
