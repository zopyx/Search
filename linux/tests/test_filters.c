#include "filters.h"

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

static gboolean contains(const char *haystack, const char *needle) {
    return haystack != NULL && strstr(haystack, needle) != NULL;
}

int main(void) {
    // Basic network rules, comments, header and anchors.
    FilterCompileResult *r = filters_compile(
        "! a comment\n"
        "\n"
        "[Adblock Plus 2.0]\n"
        "||ads.example.com^\n"
        "|https://tracker.test/pixel.js|\n"
        "banner*.gif\n");
    EXPECT(r->accepted == 3, "three rules accepted");
    EXPECT(r->skipped == 0, "nothing skipped");
    EXPECT(r->errors->len == 0, "no errors");
    EXPECT(contains(r->json, "\"url-filter\":\"^https?://([^/]+\\\\.)?ads\\\\.example\\\\.com[^a-zA-Z0-9_.%-]\""),
           "domain anchor compiled");
    EXPECT(contains(r->json, "\"url-filter\":\"^https://tracker\\\\.test/pixel\\\\.js$\""),
           "start and end anchors compiled");
    EXPECT(contains(r->json, "\"url-filter\":\"banner.*\\\\.gif\""), "wildcard compiled");
    EXPECT(contains(r->json, "\"type\":\"block\""), "block action");
    filters_compile_result_free(r);

    // Options: third-party, domain and resource type.
    r = filters_compile("||cdn.example.com^$third-party,script,domain=shop.test|~other.test\n");
    EXPECT(r->accepted == 1, "option rule accepted");
    EXPECT(contains(r->json, "\"load-type\":[\"third-party\"]"), "third-party mapped");
    EXPECT(contains(r->json, "\"resource-type\":[\"script\"]"), "script mapped");
    EXPECT(contains(r->json, "\"if-domain\":[\"*shop.test\"]"), "if-domain mapped");
    EXPECT(contains(r->json, "\"unless-domain\":[\"*other.test\"]"), "unless-domain mapped");
    filters_compile_result_free(r);

    // Exception rules become ignore-previous-rules.
    r = filters_compile("@@||good.example.com/allowed/*\n");
    EXPECT(r->accepted == 1, "exception accepted");
    EXPECT(contains(r->json, "\"type\":\"ignore-previous-rules\""), "exception action");
    EXPECT(contains(r->json, "/allowed/.*"), "exception pattern");
    filters_compile_result_free(r);

    // Cosmetic hide rules.
    r = filters_compile("example.com##.ad-banner\n##.sponsored\n");
    EXPECT(r->accepted == 2, "cosmetic rules accepted");
    EXPECT(contains(r->json, "\"type\":\"css-display-none\""), "css action");
    EXPECT(contains(r->json, "\"selector\":\".ad-banner\""), "selector kept");
    EXPECT(contains(r->json, "\"url-filter\":\".*\""), "global cosmetic");
    EXPECT(contains(r->json, "example\\\\.com"), "cosmetic domain");
    filters_compile_result_free(r);

    // Unsupported syntax gives errors and is skipped, not compiled.
    r = filters_compile("||bad.example.com^$bogus\n||good.example.com^\n"
                        "example.com#?#.ext\n[Adblock Plus 2.0]\n");
    EXPECT(r->accepted == 1, "only valid rule accepted");
    EXPECT(r->skipped == 2, "two lines skipped");
    EXPECT(r->errors->len == 2, "two errors reported");
    EXPECT(contains((const char *)g_ptr_array_index(r->errors, 0), "Line 1"), "line number in error");
    EXPECT(contains((const char *)g_ptr_array_index(r->errors, 0), "unsupported option"), "option error");
    EXPECT(contains(r->json, "good\\\\.example\\\\.com"), "valid rule still compiled");
    EXPECT(!contains(r->json, "bad\\\\.example\\\\.com"), "bad rule left out");
    filters_compile_result_free(r);

    // Empty input is an empty JSON array.
    r = filters_compile("");
    EXPECT(r->accepted == 0, "empty input accepted zero");
    EXPECT(strcmp(r->json, "[]") == 0, "empty json array");
    filters_compile_result_free(r);

    // Saved rule list: add, disable, compile, save and reopen.
    char *dir = g_dir_make_tmp("search-filters-XXXXXX", NULL);
    char *path = g_build_filename(dir, "custom-filters.txt", NULL);
    CustomFilters *f = custom_filters_open(path);
    EXPECT(custom_filters_count(f) == 0, "new list is empty");
    EXPECT(custom_filters_add(f, "||ads.example.com^"), "add first rule");
    EXPECT(custom_filters_add(f, "||tracker.example.com^"), "add second rule");
    EXPECT(!custom_filters_add(f, "||ads.example.com^"), "duplicate refused");
    EXPECT(!custom_filters_add(f, "   "), "blank refused");
    EXPECT(custom_filters_count(f) == 2, "two rules");
    custom_filters_set_enabled(f, 1, FALSE);

    r = custom_filters_compile(f);
    EXPECT(r->accepted == 1, "only enabled rule compiled");
    EXPECT(contains(r->json, "ads\\\\.example\\\\.com"), "enabled rule present");
    EXPECT(!contains(r->json, "tracker\\\\.example\\\\.com"), "disabled rule absent");
    filters_compile_result_free(r);

    GError *error = NULL;
    EXPECT(custom_filters_save(f, &error), "save rules");
    if (error) g_error_free(error);
    custom_filters_free(f);

    CustomFilters *again = custom_filters_open(path);
    EXPECT(custom_filters_count(again) == 2, "rules reloaded");
    EXPECT(custom_filters_rule_enabled(again, 0) == TRUE, "first stays enabled");
    EXPECT(custom_filters_rule_enabled(again, 1) == FALSE, "second stays disabled");
    EXPECT(strcmp(custom_filters_rule(again, 0), "||ads.example.com^") == 0, "rule text kept");
    EXPECT(custom_filters_remove(again, 0), "remove rule");
    EXPECT(custom_filters_count(again) == 1, "one left after remove");

    // Importing a list skips comments and reports bad lines.
    GPtrArray *errors = g_ptr_array_new_with_free_func(g_free);
    guint added = custom_filters_import_text(again,
                                             "! list header\n"
                                             "[Adblock Plus 2.0]\n"
                                             "||imported.example.com^\n"
                                             "||bad.example.com^$nonsense\n",
                                             errors);
    EXPECT(added == 1, "one imported rule");
    EXPECT(custom_filters_count(again) == 2, "import appended");
    EXPECT(errors->len == 1, "one import error");
    EXPECT(contains((const char *)g_ptr_array_index(errors, 0), "Line 4"), "import error line number");
    g_ptr_array_unref(errors);
    custom_filters_free(again);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("filters: all passed\n");
    return 0;
}
