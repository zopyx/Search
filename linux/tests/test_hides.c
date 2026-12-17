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

    // What the hide picker saved, listed and removed again for "Hidden on This Site".
    Hides *list = hides_open(path);
    GPtrArray *selectors = hides_list(list, "example.com");
    EXPECT(selectors->len == 2, "two selectors listed");
    EXPECT(selectors->len == 2 && strcmp(g_ptr_array_index(selectors, 0), ".cookie-banner") == 0,
           "selectors keep their order");
    hides_selectors_free(selectors);
    EXPECT(hides_list(list, "nowhere.test")->len == 0, "nothing listed for another host");
    EXPECT(!hides_remove(list, "example.com", ".not-there"), "unknown selector not removed");
    EXPECT(hides_replace(list, "example.com", "#sidebar", ".alternate"), "selector edited");
    EXPECT(!hides_replace(list, "example.com", ".missing", ".other"), "unknown selector not edited");
    EXPECT(!hides_replace(list, "example.com", ".alternate", ".cookie-banner"),
           "duplicate replacement refused");
    EXPECT(hides_replace(list, "example.com", ".alternate", "#sidebar"), "selector edited back");
    EXPECT(hides_remove(list, "example.com", ".cookie-banner"), "selector removed");
    EXPECT(hides_count(list) == 2, "one selector gone");
    char *css3 = hides_css_for(list, "example.com");
    EXPECT(css3 != NULL && strstr(css3, ".cookie-banner") == NULL, "removed rule gone from css");
    EXPECT(css3 != NULL && strstr(css3, "#sidebar") != NULL, "other rule stays");
    g_free(css3);
    hides_free(list);

    Hides *after = hides_open(path);
    EXPECT(hides_count(after) == 2, "removal saved");
    hides_free(after);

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
