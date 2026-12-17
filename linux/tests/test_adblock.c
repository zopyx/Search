#include "adblock.h"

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

static gboolean has(const char *json, const char *needle) {
    return json != NULL && strstr(json, needle) != NULL;
}

static gboolean before(const char *json, const char *a, const char *b) {
    if (json == NULL) return FALSE;
    const char *pa = strstr(json, a);
    const char *pb = strstr(json, b);
    return pa != NULL && pb != NULL && pa < pb;
}

int main(void) {
    // ── parser and compiler: network rules ──────────────────────────────
    AdblockStats st;
    char *json = adblock_compile(
        "! comment\n"
        "[Adblock Plus 2.0]\n"
        "||ads.example.com^\n"
        "||tracker.test^$third-party\n"
        "||first.test^$~third-party,script,match-case\n"
        "@@||allowed.test^\n"
        "||scoped.test^$domain=news.example.com|~bad.news.example.com\n"
        "adserver\n"
        "|https://start.test/path\n"
        "||end.test^|\n"
        "||whole.test^\n"
        "@@||whole.test^\n",
        &st);
    EXPECT(json != NULL, "compiled network rules");
    EXPECT(st.rules == 10, "network rule count");
    EXPECT(st.blocks == 8, "block count");
    EXPECT(st.exceptions == 2, "exception count");
    EXPECT(has(json, "\"url-filter\":\"^[a-z]+://([^/?#]*[.@])?ads\\\\.example\\\\.com[/:]\""),
           "domain anchor compiled to short pattern");
    EXPECT(has(json, "\"load-type\":[\"third-party\"]"), "third-party option");
    EXPECT(has(json, "\"load-type\":[\"first-party\"]"), "first-party option");
    EXPECT(has(json, "\"url-filter-is-case-sensitive\":true"), "match-case option");
    EXPECT(has(json, "\"resource-type\":[\"script\"]"), "script type option");
    EXPECT(has(json, "\"action\":{\"type\":\"ignore-previous-rules\"}"), "exception action");
    EXPECT(has(json, "\"url-filter\":\"adserver\""), "plain substring rule");
    EXPECT(has(json, "\"url-filter\":\"^https://start\\\\.test/path\""), "start anchor and escaping");
    EXPECT(has(json, "\"url-filter\":\"adserver\""), "substring kept as substring");
    EXPECT(has(json, "whole\\\\.test"), "anchor end kept");
    // A single WebKit trigger can only carry one condition; a mixed
    // domain list is skipped, not mangled into something broader.
    EXPECT(!has(json, "scoped\\\\.test"), "mixed include/exclude domains skipped");
    EXPECT(st.skipped >= 1, "skipped mixed domain option");
    g_free(json);

    // ── regex subset and options ────────────────────────────────────────
    json = adblock_compile(
        "/banner[0-9]+\\.gif/\n"
        "/^https?://[a-z]+/ad\\.js$/\n"
        "/(?=lookahead)/\n"
        "/foo|bar/\n"
        "/\\1backref/\n"
        "||wild.test/a*b^\n"
        "||opt.test^$domain=site.test\n"
        "||neg.test^$domain=~site.test\n"
        "||badopt.test^$redirect=noop.js\n"
        "||casetest^$match-case\n"
        "@@||frames.test^$subdocument\n"
        "@@||top.test^$document\n",
        &st);
    EXPECT(has(json, "\"url-filter\":\"banner[0-9]+\\\\.gif\""), "safe regex kept");
    EXPECT(has(json, "\"url-filter\":\"^https?://[a-z]+/ad\\\\.js$\""), "anchored safe regex kept");
    EXPECT(!has(json, "lookahead"), "lookaround regex skipped");
    EXPECT(!has(json, "foo|bar"), "alternation regex skipped");
    EXPECT(!has(json, "backref"), "backreference regex skipped");
    EXPECT(has(json, "wild\\\\.test/a.*b[^A-Za-z0-9_.%\\\\-]"), "wildcard and separator");
    EXPECT(has(json, "\"if-domain\":[\"*site.test\"]"), "domain include option");
    EXPECT(has(json, "\"unless-domain\":[\"*site.test\"]"), "domain exclude option");
    EXPECT(!has(json, "badopt"), "unknown option skipped");
    EXPECT(has(json, "\"url-filter-is-case-sensitive\":true"), "case option");
    EXPECT(has(json, "\"resource-type\":[\"child-document\"]"), "subdocument maps to child-document");
    EXPECT(has(json, "\"if-top-url\":[\"^[a-z][a-z0-9+.\\\\-]*://([^/?#@]+@)?([^/:?#@]+\\\\.)?top\\\\.test(:[0-9]+)?[/?#]\"]"),
           "document exception scoped with if-top-url");
    EXPECT(has(json, "\"action\":{\"type\":\"ignore-previous-rules\"}"), "document exception action");
    g_free(json);

    // ── cosmetic rules, exceptions and ordering ─────────────────────────
    json = adblock_compile(
        "##.ad-box\n"
        "##.ad-banner\n"
        "example.com##.site-ad\n"
        "example.com,news.example.com##.wide-ad\n"
        "@@||example.com^$elemhide\n"
        "@@||example.com^$generichide\n"
        "||tracker.test^\n"
        "@@||tracker.test^\n"
        "example.com#@#.site-ad\n"
        "example.com##:has-text(Sponsored)\n"
        "example.com##.ok:has(> .inner)\n",
        &st);
    EXPECT(has(json, "\"selector\":\".ad-box, .ad-banner\""), "generic selectors combined");
    EXPECT(has(json, "\"selector\":\".site-ad\""), "site selector");
    EXPECT(has(json, "\"if-domain\":[\"*example.com\",\"*news.example.com\"]"), "cosmetic domain list");
    EXPECT(has(json, "\"if-store\"") == FALSE, "no bogus trigger key");
    EXPECT(has(json, "\"selector\":\".ok:has(> .inner)\""), "CSS :has selector kept");
    EXPECT(has(json, "\"top-url-filter-is-case-sensitive\":true") == FALSE, "not case sensitive by default");
    EXPECT(has(json, "\"if-top-url\":[\"^[a-z][a-z0-9+.\\\\-]*://([^/?#@]+@)?([^/:?#@]+\\\\.)?example\\\\.com(:[0-9]+)?[/?#]\"]"),
           "elemhide/generichide scoped");
    EXPECT(st.exceptions == 3, "scoped exceptions counted");
    EXPECT(st.skipped >= 2, "unsupported cosmetic skipped");
    // Cosmetic exceptions run before network blocks so they only turn off
    // hiding, not ad blocking; network exceptions come after network blocks.
    EXPECT(before(json, "\"selector\":\".ad-box, .ad-banner\"", "\"selector\":\".site-ad\""),
           "generic cosmetics before site cosmetics");
    EXPECT(before(json, "\"selector\":\".site-ad\"", "\"action\":{\"type\":\"block\"}"),
           "cosmetic rules before network blocks");
    const char *first_block = strstr(json, "\"action\":{\"type\":\"block\"}");
    EXPECT(first_block != NULL && strstr(first_block, "\"action\":{\"type\":\"ignore-previous-rules\"}") != NULL,
           "network exception after network block");
    const char *tracker_pos = strstr(json, "tracker\\\\.test[/:]");
    const char *last_exc = NULL;
    for (const char *q = json; (q = strstr(q, "\"action\":{\"type\":\"ignore-previous-rules\"}")) != NULL; q++)
        last_exc = q;
    EXPECT(tracker_pos != NULL && last_exc != NULL && tracker_pos < last_exc,
           "exception follows the rule it ignores");
    g_free(json);

    // ── multiple lists in one compiler ──────────────────────────────────
    AdblockCompiler *comp = adblock_compiler_new();
    AdblockStats s1, s2, s3;
    adblock_compiler_add(comp, "||one.test^\n##.one-ad\n", &s1);
    adblock_compiler_add(comp, "@@||doubleclick.net^$document\n||two.test^$third-party\n", &s2);
    adblock_compiler_add(comp, "! only comments\n", &s3);
    EXPECT(s1.rules == 2 && s1.blocks == 1 && s1.cosmetics == 1, "first list stats");
    EXPECT(s2.rules == 2 && s2.blocks == 1 && s2.exceptions == 1, "second list stats");
    EXPECT(s3.rules == 0 && s3.skipped == 0, "empty list stats");
    EXPECT(adblock_compiler_rule_count(comp) == 4, "combined count");
    char *combined = adblock_compiler_to_json(comp);
    EXPECT(before(combined, "one\\\\.test", "ignore-previous-rules"), "combined exception last");
    EXPECT(has(combined, "\"if-top-url\":[\"^[a-z][a-z0-9+.\\\\-]*://([^/?#@]+@)?([^/:?#@]+\\\\.)?doubleclick\\\\.net(:[0-9]+)?[/?#]\"]"),
           "combined document exception");
    EXPECT(combined[0] == '[' && combined[strlen(combined) - 1] == ']', "combined is a JSON array");
    g_free(combined);
    adblock_compiler_free(comp);

    // ── safety caps ─────────────────────────────────────────────────────
    comp = adblock_compiler_new_with_limits(2, 16, 8);
    const char *many = "||a.test^\n||b.test^\n||c.test^\n||d.test^\n";
    adblock_compiler_add(comp, many, &st);
    EXPECT(st.rules == 2, "rule cap enforced");
    EXPECT(st.skipped == 2, "rules over cap skipped");
    EXPECT(st.capped == TRUE, "rule cap flagged");
    g_free(adblock_compiler_to_json(comp));
    adblock_compiler_free(comp);

    comp = adblock_compiler_new_with_limits(100, 16, 8);
    adblock_compiler_add(comp, "/abcdefghijklmnopq/\n||ok.test^\n", &st);
    EXPECT(st.rules == 1, "overlong regex dropped");
    EXPECT(st.capped == TRUE, "regex length cap flagged");
    adblock_compiler_add(comp, "example.com##.selector-is-too-long\n##.ok\n", &st);
    EXPECT(st.capped == TRUE, "selector cap flagged");
    EXPECT(has(adblock_compiler_to_json(comp), ".selector-is-too-long") == FALSE, "overlong selector dropped");
    g_free(adblock_compiler_to_json(comp));
    adblock_compiler_free(comp);

    // A source larger than the byte cap is truncated at the cap.
    gsize big_len = ADBLOCK_MAX_SOURCE_BYTES + 100;
    char *big = g_malloc(big_len + 1);
    memset(big, '!', big_len);
    big[big_len - 1] = '\n';
    big[big_len] = '\0';
    adblock_compile(big, &st);
    EXPECT(st.bytes == ADBLOCK_MAX_SOURCE_BYTES, "source byte cap");
    EXPECT(st.capped == TRUE, "source cap flagged");
    g_free(big);

    // ── list store and per-site exceptions ──────────────────────────────
    char *dir = g_dir_make_tmp("search-adblock-XXXXXX", NULL);
    char *path = g_build_filename(dir, "adblock.ini", NULL);
    Adblock *ab = adblock_open(path);
    EXPECT(adblock_list_count(ab) == 0, "no lists at start");
    EXPECT(adblock_normalize_host("https://www.Example.com/path") != NULL &&
               strcmp(adblock_normalize_host("https://www.Example.com/path"), "example.com") == 0,
           "normalize URL host with www");
    char *h1 = adblock_normalize_host("  *.Example.COM. ");
    EXPECT(h1 != NULL && strcmp(h1, "example.com") == 0, "normalize wildcard and dots");
    g_free(h1);
    EXPECT(adblock_normalize_host("not a host") == NULL, "reject spaces");
    EXPECT(adblock_normalize_host("a..b") == NULL, "reject empty label");
    EXPECT(adblock_normalize_host("https://") == NULL, "reject empty host");
    EXPECT(adblock_normalize_host("localhost") != NULL &&
               strcmp(adblock_normalize_host("localhost"), "localhost") == 0,
           "single label host kept");

    AdblockList *base = adblock_list_add(ab, "base", "Built-in", "builtin:base", TRUE);
    EXPECT(base != NULL && base->builtin && base->enabled, "builtin list");
    char *uid = adblock_source_id("https://lists.example/filters.txt");
    EXPECT(uid != NULL && g_str_has_prefix(uid, "user-"), "user list id");
    char *uid2 = adblock_source_id("https://lists.example/filters.txt");
    EXPECT(strcmp(uid, uid2) == 0, "user list id stable");
    char *uid3 = adblock_source_id("https://other.example/filters.txt");
    EXPECT(strcmp(uid, uid3) != 0, "user list id differs by source");
    AdblockList *custom = adblock_list_add(ab, uid, "Custom", "https://lists.example/filters.txt", FALSE);
    EXPECT(custom != NULL && !custom->builtin, "custom list");
    EXPECT(adblock_source_is_url(custom->source), "url source");
    EXPECT(!adblock_source_is_url("/tmp/filters.txt"), "local source");
    adblock_list_set_result(ab, uid, 42, 3, 1234567, "network down");
    adblock_list_set_enabled(ab, uid, FALSE);
    EXPECT(adblock_list_remove(ab, "base") == FALSE, "builtin cannot be removed");
    EXPECT(adblock_pause(ab, "https://www.Example.com/page") == TRUE, "pause site");
    EXPECT(adblock_pause(ab, "example.com") == FALSE, "duplicate pause ignored");
    EXPECT(adblock_is_paused(ab, "example.com"), "site paused");
    EXPECT(adblock_is_paused(ab, "news.example.com"), "subdomain paused");
    EXPECT(!adblock_is_paused(ab, "notexample.com"), "suffix boundary respected");
    EXPECT(adblock_pause(ab, "localhost") == TRUE, "pause single label");
    EXPECT(adblock_is_paused(ab, "localhost"), "single label matches itself");
    EXPECT(!adblock_is_paused(ab, "sub.localhost"), "single label not a suffix rule");
    adblock_free(ab);

    Adblock *again = adblock_open(path);
    EXPECT(adblock_list_count(again) == 2, "lists persisted");
    AdblockList *saved = adblock_list_find(again, uid);
    EXPECT(saved != NULL, "custom list loaded");
    EXPECT(saved && saved->rules == 42 && saved->skipped == 3 && saved->updated == 1234567,
           "list result persisted");
    EXPECT(saved && saved->error != NULL && strcmp(saved->error, "network down") == 0, "list error persisted");
    EXPECT(saved && !saved->enabled, "enabled persisted");
    EXPECT(adblock_is_paused(again, "news.example.com"), "paused sites persisted");
    {
        GPtrArray *paused = adblock_paused_list(again);
        EXPECT(paused->len == 2, "paused list count");
        g_ptr_array_unref(paused);
    }
    EXPECT(adblock_resume(again, "news.example.com") == TRUE, "resume covered subdomain removes site");
    EXPECT(!adblock_is_paused(again, "example.com"), "site no longer paused");
    EXPECT(adblock_list_remove(again, uid) == TRUE, "custom list removed");
    EXPECT(adblock_list_count(again) == 1, "only builtin remains");
    adblock_free(again);

    Adblock *after = adblock_open(path);
    EXPECT(adblock_list_find(after, uid) == NULL, "removal persisted");
    EXPECT(adblock_is_paused(after, "localhost"), "other paused site kept");
    adblock_free(after);

    g_free(uid);
    g_free(uid2);
    g_free(uid3);
    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("adblock: all passed\n");
    return 0;
}
