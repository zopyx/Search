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

// ── built-in lists never block Google's editors (issue #20) ─────────────────
//
// The console line in that report ("XMLHttpRequest cannot load .../bind?...
// due to access control checks") is what WebKit logs when a content-blocker
// rule blocks the request (CachedResourceLoader.cpp: "Resource blocked by
// content blocker", ResourceError::Type::AccessControl). The default
// settings put docs.google.com through the ad-block filter, so the built-in
// lists must not match a first-party request to Google's editors.
static gboolean json_rule_blocks_url(const char *rule, const char *url) {
    const char *action = strstr(rule, "\"action\":{\"type\":\"");
    if (action == NULL) return FALSE;
    action += strlen("\"action\":{\"type\":\"");
    if (strncmp(action, "block\"", 6) != 0) return FALSE;
    // Conditions the shipped lists use to scope their rules: a third-party
    // rule never applies to a first-party docs.google.com request, and a
    // domain-scoped rule only to the sites it names.
    if (strstr(rule, "\"load-type\":[\"third-party\"]") != NULL) return FALSE;
    if (strstr(rule, "\"if-domain\"") != NULL || strstr(rule, "\"if-top-url\"") != NULL ||
        strstr(rule, "\"unless-domain\"") != NULL || strstr(rule, "\"unless-top-url\"") != NULL)
        return FALSE;
    if (strstr(rule, "\"resource-type\"") != NULL && strstr(rule, "xmlhttprequest") == NULL) return FALSE;
    const char *filter = strstr(rule, "\"url-filter\":\"");
    if (filter == NULL) return FALSE;
    filter += strlen("\"url-filter\":\"");
    GString *pattern = g_string_new(NULL);
    while (*filter != '\0' && *filter != '"') {
        if (*filter == '\\' && filter[1] != '\0') filter++;
        g_string_append_c(pattern, *filter++);
    }
    gboolean case_sensitive = strstr(rule, "\"url-filter-is-case-sensitive\":true") != NULL;
    GError *error = NULL;
    GRegex *re = g_regex_new(pattern->str, case_sensitive ? 0 : G_REGEX_CASELESS, 0, &error);
    g_string_free(pattern, TRUE);
    if (re == NULL) {
        // A filter this check cannot compile is not silently called harmless.
        g_clear_error(&error);
        return TRUE;
    }
    gboolean matched = g_regex_match(re, url, 0, NULL);
    g_regex_unref(re);
    return matched;
}

static gboolean builtin_lists_block(const char *json, const char *url) {
    if (json == NULL) return FALSE;
    int depth = 0;
    gboolean in_string = FALSE, escaped = FALSE;
    const char *start = NULL;
    for (const char *p = json; *p != '\0'; p++) {
        char c = *p;
        if (in_string) {
            if (escaped) escaped = FALSE;
            else if (c == '\\') escaped = TRUE;
            else if (c == '"') in_string = FALSE;
            continue;
        }
        if (c == '"') in_string = TRUE;
        else if (c == '{') {
            if (depth == 0) start = p;
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0 && start != NULL) {
                char *rule = g_strndup(start, (gsize)(p - start + 1));
                gboolean blocked = json_rule_blocks_url(rule, url);
                g_free(rule);
                if (blocked) return TRUE;
                start = NULL;
            }
        }
    }
    return FALSE;
}

// ── built-in lists keep YouTube's page, player API and video stream (issue #22) ──
//
// The macOS app reworks YouTube's player data to take the ads out, which is
// what costs the quality ladder there. The Linux port only compiles ABP rules
// into WebKit content rules: they must keep the page, the player API calls,
// the thumbnails and the googlevideo.com videoplayback stream untouched, and
// may only block YouTube's own ad paths.
//
// Evaluated as a first-party request on www.youtube.com: the rules that do
// block there are domain-scoped to YouTube (youtube.com##/, $domain=youtube.com)
// on purpose, so unlike the Sheets check those rules count here.
static gboolean yt_domain_covers(const char *pattern, const char *host) {
    const char *p = pattern;
    if (*p == '*') p++;
    size_t pl = strlen(p), hl = strlen(host);
    if (pl == 0 || hl < pl) return FALSE;
    if (g_ascii_strcasecmp(host + (hl - pl), p) != 0) return FALSE;
    return hl == pl || host[hl - pl - 1] == '.';
}

static gboolean json_rule_blocks_site(const char *rule, const char *url, const char *site) {
    const char *action = strstr(rule, "\"action\":{\"type\":\"");
    if (action == NULL) return FALSE;
    action += strlen("\"action\":{\"type\":\"");
    if (strncmp(action, "block\"", 6) != 0) return FALSE;
    // First-party requests only: a third-party rule never applies.
    if (strstr(rule, "\"load-type\":[\"third-party\"]") != NULL) return FALSE;
    if (strstr(rule, "\"unless-domain\"") != NULL || strstr(rule, "\"unless-top-url\"") != NULL) return FALSE;
    const char *ifdom = strstr(rule, "\"if-domain\":[");
    if (ifdom != NULL) {
        const char *end = strchr(ifdom, ']');
        if (end == NULL) return FALSE;
        gboolean covers = FALSE;
        const char *q = ifdom;
        while (q < end) {
            const char *open = strchr(q, '"');
            if (open == NULL || open > end) break;
            const char *close = strchr(open + 1, '"');
            if (close == NULL || close > end) break;
            char *dom = g_strndup(open + 1, (gsize)(close - open - 1));
            if (yt_domain_covers(dom, site)) covers = TRUE;
            g_free(dom);
            q = close + 1;
        }
        if (!covers) return FALSE;
    }
    const char *filter = strstr(rule, "\"url-filter\":\"");
    if (filter == NULL) return FALSE;
    filter += strlen("\"url-filter\":\"");
    GString *pattern = g_string_new(NULL);
    while (*filter != '\0' && *filter != '"') {
        if (*filter == '\\' && filter[1] != '\0') filter++;
        g_string_append_c(pattern, *filter++);
    }
    gboolean case_sensitive = strstr(rule, "\"url-filter-is-case-sensitive\":true") != NULL;
    GError *error = NULL;
    GRegex *re = g_regex_new(pattern->str, case_sensitive ? 0 : G_REGEX_CASELESS, 0, &error);
    g_string_free(pattern, TRUE);
    if (re == NULL) {
        g_clear_error(&error);
        return TRUE; // a filter this check cannot compile is not called harmless
    }
    gboolean matched = g_regex_match(re, url, 0, NULL);
    g_regex_unref(re);
    return matched;
}

// True when any network block rule for `site` matches `url`. Cosmetic rules
// (no url-filter) are ignored here; the selector checks inspect JSON directly.
static gboolean json_has_matching_block_rule(const char *json, const char *url, const char *site) {
    if (json == NULL) return FALSE;
    int depth = 0;
    gboolean in_string = FALSE, escaped = FALSE;
    const char *start = NULL;
    for (const char *p = json; *p != '\0'; p++) {
        char c = *p;
        if (in_string) {
            if (escaped) escaped = FALSE;
            else if (c == '\\') escaped = TRUE;
            else if (c == '"') in_string = FALSE;
            continue;
        }
        if (c == '"') in_string = TRUE;
        else if (c == '{') {
            if (depth == 0) start = p;
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0 && start != NULL) {
                char *rule = g_strndup(start, (gsize)(p - start + 1));
                gboolean blocked = json_rule_blocks_site(rule, url, site);
                g_free(rule);
                if (blocked) return TRUE;
                start = NULL;
            }
        }
    }
    return FALSE;
}

static gboolean builtin_lists_block_youtube(const char *json, const char *url) {
    return json_has_matching_block_rule(json, url, "www.youtube.com");
}

// The top-level JSON rule object that contains `needle`, or NULL.
static char *json_rule_with(const char *json, const char *needle) {
    if (json == NULL || needle == NULL) return NULL;
    int depth = 0;
    gboolean in_string = FALSE, escaped = FALSE;
    const char *start = NULL;
    for (const char *p = json; *p != '\0'; p++) {
        char c = *p;
        if (in_string) {
            if (escaped) escaped = FALSE;
            else if (c == '\\') escaped = TRUE;
            else if (c == '"') in_string = FALSE;
            continue;
        }
        if (c == '"') in_string = TRUE;
        else if (c == '{') {
            if (depth == 0) start = p;
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0 && start != NULL) {
                char *rule = g_strndup(start, (gsize)(p - start + 1));
                if (strstr(rule, needle) != NULL) return rule;
                g_free(rule);
                start = NULL;
            }
        }
    }
    return NULL;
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

    // ── the built-in lists leave Google's editors alone (issue #20) ─────
    {
        gchar *base_text = NULL, *media_text = NULL;
        gsize base_len = 0, media_len = 0;
        gboolean read_base = g_file_get_contents("data/adblock-base.txt", &base_text, &base_len, NULL);
        gboolean read_media = g_file_get_contents("data/adblock-media.txt", &media_text, &media_len, NULL);
        EXPECT(read_base && read_media, "built-in filter lists read from data/");
        if (read_base && read_media) {
            AdblockCompiler *builtin = adblock_compiler_new();
            AdblockStats bst;
            adblock_compiler_add(builtin, base_text, &bst);
            EXPECT(bst.blocks > 0, "built-in lists compile network block rules");
            adblock_compiler_add(builtin, media_text, &bst);
            char *builtin_json = adblock_compiler_to_json(builtin);
            const char *sheet = "1AbCdEfGhIjKlMnOpQrStUvWxYz1234567890";
            char *urls[] = {
                g_strdup("https://docs.google.com/"),
                g_strdup_printf("https://docs.google.com/spreadsheets/d/%s/edit", sheet),
                g_strdup_printf("https://docs.google.com/spreadsheets/d/%s/bind?id=%s&params=true"
                                "&cross=false&VER=8&lsq=123&uid=0&TYPE=xmlhttp&zx=abc&t=2",
                                sheet, sheet),
                NULL
            };
            for (int i = 0; urls[i] != NULL; i++) {
                char *what = g_strdup_printf("built-in lists do not block %s", urls[i]);
                EXPECT(!builtin_lists_block(builtin_json, urls[i]), what);
                g_free(what);
                g_free(urls[i]);
            }
            g_free(builtin_json);
            adblock_compiler_free(builtin);
        }
        g_free(base_text);
        g_free(media_text);
    }

    // ── the built-in lists keep YouTube's player and video stream (issue #22) ──
    {
        gchar *base_text = NULL, *media_text = NULL;
        gsize base_len = 0, media_len = 0;
        gboolean read_base = g_file_get_contents("data/adblock-base.txt", &base_text, &base_len, NULL);
        gboolean read_media = g_file_get_contents("data/adblock-media.txt", &media_text, &media_len, NULL);
        EXPECT(read_base && read_media, "built-in filter lists read for the YouTube check");
        if (read_base && read_media) {
            AdblockCompiler *builtin = adblock_compiler_new();
            AdblockStats bst;
            adblock_compiler_add(builtin, base_text, &bst);
            adblock_compiler_add(builtin, media_text, &bst);
            char *builtin_json = adblock_compiler_to_json(builtin);
            // What Shorts needs: the page, the player API, the thumbnails and
            // the videoplayback stream (itag 248 = 1080p VP9 at the time of
            // the measurement), plus YouTube's normal playback statistics.
            const char *kept[] = {
                "https://www.youtube.com/shorts/Cc7fAnCKB9A",
                "https://www.youtube.com/watch?v=Cc7fAnCKB9A",
                "https://www.youtube.com/youtubei/v1/player?key=AIzaTest&prettyPrint=false",
                "https://www.youtube.com/youtubei/v1/next?key=AIzaTest",
                "https://www.youtube.com/youtubei/v1/reel/reel_item_watch?key=AIzaTest",
                "https://www.youtube.com/api/stats/qoe?cpn=abc&el=adunit&event=video_format",
                "https://www.youtube.com/s/player/abc/player_ias.vflset/en_US/base.js",
                "https://i.ytimg.com/vi/Cc7fAnCKB9A/hq720.jpg",
                "https://rr1---sn-4g5e6ns6.googlevideo.com/videoplayback?expire=1&itag=248&mime=video%2Fwebm",
                "https://rr1---sn-4g5e6ns6.googlevideo.com/videoplayback?expire=1&itag=140&mime=audio%2Fmp4",
                NULL
            };
            for (int i = 0; kept[i] != NULL; i++) {
                char *what = g_strdup_printf("built-in lists do not block %s", kept[i]);
                EXPECT(!builtin_lists_block_youtube(builtin_json, kept[i]), what);
                g_free(what);
            }
            // The ad paths stay blocked (the guard is not a no-op).
            const char *blocked[] = {
                "https://www.youtube.com/api/stats/ads?ad_type=1",
                "https://www.youtube.com/youtubei/v1/player/ad_break?key=AIzaTest",
                "https://www.youtube.com/get_midroll_info?cpn=abc",
                "https://www.youtube.com/pagead/adview?ai=1",
                "https://www.youtube.com/ptracking?video_id=abc",
                "https://www.youtube.com/api/stats/qoe?adformat=1&event=m",
                NULL
            };
            for (int i = 0; blocked[i] != NULL; i++) {
                char *what = g_strdup_printf("built-in lists still block %s", blocked[i]);
                EXPECT(builtin_lists_block_youtube(builtin_json, blocked[i]), what);
                g_free(what);
            }
            g_free(builtin_json);
            adblock_compiler_free(builtin);
        }
        g_free(base_text);
        g_free(media_text);
    }

    // ── SoundCloud audio ads and banners, first-party scoped ────────────
    {
        gchar *base_text = NULL, *media_text = NULL;
        gsize base_len = 0, media_len = 0;
        gboolean read_base = g_file_get_contents("data/adblock-base.txt", &base_text, &base_len, NULL);
        gboolean read_media = g_file_get_contents("data/adblock-media.txt", &media_text, &media_len, NULL);
        EXPECT(read_base && read_media, "built-in filter lists read for SoundCloud");
        if (read_base && read_media) {
            AdblockCompiler *builtin = adblock_compiler_new();
            AdblockStats bst;
            adblock_compiler_add(builtin, base_text, &bst);
            adblock_compiler_add(builtin, media_text, &bst);
            char *builtin_json = adblock_compiler_to_json(builtin);
            const char *blocked_api[] = {
                "https://api-v2.soundcloud.com/audio-ads?client_id=x&track_urn=soundcloud%3Atracks%3A1",
                "https://api-v2.soundcloud.com/audio-ads",
                NULL
            };
            for (int i = 0; blocked_api[i] != NULL; i++) {
                char *what = g_strdup_printf("SoundCloud audio ads blocked %s", blocked_api[i]);
                EXPECT(json_has_matching_block_rule(builtin_json, blocked_api[i], "soundcloud.com"), what);
                g_free(what);
            }
            const char *kept_api[] = {
                "https://api-v2.soundcloud.com/tracks/123/streams?client_id=x",
                "https://api-v2.soundcloud.com/media/soundcloud:tracks:1/abc/stream/hls",
                "https://cf-hls-media.sndcdn.com/media/0/30000/abc.m4s",
                "https://api-v2.soundcloud.com/stream?promoted_playlist=true",
                "https://api-v2.soundcloud.com/me/play-history",
                "https://api-v2.soundcloud.com/search?q=audio-ads",
                "https://example.com/audio-ads",
                "https://api-v2.soundcloud.com.evil.test/audio-ads",
                "https://api.soundcloud.com/audio-ads",
                NULL
            };
            for (int i = 0; kept_api[i] != NULL; i++) {
                char *what = g_strdup_printf("SoundCloud audio API kept %s", kept_api[i]);
                EXPECT(!json_has_matching_block_rule(builtin_json, kept_api[i], "soundcloud.com"), what);
                g_free(what);
            }
            const char *scoped_ads[] = {
                "https://synchrobox.adswizz.com/register2.php",
                "https://cdn.adswizz.com/adswizz/js/SynchroClient2.js",
                "https://htlbid.com/v3/soundcloud.com/htlbid.js",
                NULL
            };
            for (int i = 0; scoped_ads[i] != NULL; i++) {
                char *what = g_strdup_printf("SoundCloud ad service blocked on soundcloud.com %s", scoped_ads[i]);
                EXPECT(json_has_matching_block_rule(builtin_json, scoped_ads[i], "soundcloud.com"), what);
                g_free(what);
                what = g_strdup_printf("SoundCloud ad service untouched off site %s", scoped_ads[i]);
                EXPECT(!json_has_matching_block_rule(builtin_json, scoped_ads[i], "example.com"), what);
                g_free(what);
            }
            const char *kept_scoped[] = {
                "https://notadswizz.com/x",
                "https://a-v2.sndcdn.com/assets/0-f09975a1.js",
                "https://api-v2.soundcloud.com/tracks/1/streams",
                NULL
            };
            for (int i = 0; kept_scoped[i] != NULL; i++) {
                char *what = g_strdup_printf("SoundCloud scoped rule leaves %s", kept_scoped[i]);
                EXPECT(!json_has_matching_block_rule(builtin_json, kept_scoped[i], "soundcloud.com"), what);
                g_free(what);
            }
            char *banner = json_rule_with(builtin_json, "\"selector\":\".bannerAd\"");
            EXPECT(banner != NULL, "SoundCloud banner selector compiled");
            EXPECT(banner != NULL && has(banner, "\"if-domain\":[\"*soundcloud.com\"]"),
                   "SoundCloud banner rule only on soundcloud.com");
            g_free(banner);
            g_free(builtin_json);
            adblock_compiler_free(builtin);
        }
        g_free(base_text);
        g_free(media_text);
    }

    // ── Reddit promoted posts hidden by a reddit.com-scoped cosmetic rule ──
    {
        gchar *base_text = NULL, *media_text = NULL;
        gsize base_len = 0, media_len = 0;
        gboolean read_base = g_file_get_contents("data/adblock-base.txt", &base_text, &base_len, NULL);
        gboolean read_media = g_file_get_contents("data/adblock-media.txt", &media_text, &media_len, NULL);
        EXPECT(read_base && read_media, "built-in filter lists read for Reddit");
        if (read_base && read_media) {
            AdblockCompiler *builtin = adblock_compiler_new();
            AdblockStats bst;
            adblock_compiler_add(builtin, base_text, &bst);
            adblock_compiler_add(builtin, media_text, &bst);
            char *builtin_json = adblock_compiler_to_json(builtin);
            char *rule = json_rule_with(builtin_json, "\"selector\":\"shreddit-ad-post");
            EXPECT(rule != NULL, "Reddit promoted selector compiled");
            if (rule != NULL) {
                EXPECT(has(rule, "shreddit-comments-page-ad") && has(rule, "shreddit-sidebar-ad") &&
                           has(rule, "shreddit-dynamic-ad-link") && has(rule, "comment-tree-ad") &&
                           has(rule, ".promotedlink"),
                       "Reddit promoted selector covers every ad element");
                EXPECT(!has(rule, "shreddit-post,") && !has(rule, ".advert-note") && !has(rule, "shreddit-comment,"),
                       "Reddit promoted selector leaves normal posts and look-alike classes");
                EXPECT(has(rule, "\"if-domain\":[\"*reddit.com\"]"), "Reddit promoted rule only on reddit.com");
                EXPECT(!has(rule, "example.com"), "Reddit promoted rule not scoped to other sites");
            }
            g_free(rule);
            g_free(builtin_json);
            adblock_compiler_free(builtin);
        }
        g_free(base_text);
        g_free(media_text);
    }

    // ── YouTube home sponsored tiles, banners and masthead ───────────────
    {
        gchar *base_text = NULL, *media_text = NULL;
        gsize base_len = 0, media_len = 0;
        gboolean read_base = g_file_get_contents("data/adblock-base.txt", &base_text, &base_len, NULL);
        gboolean read_media = g_file_get_contents("data/adblock-media.txt", &media_text, &media_len, NULL);
        EXPECT(read_base && read_media, "built-in filter lists read for YouTube home");
        if (read_base && read_media) {
            AdblockCompiler *builtin = adblock_compiler_new();
            AdblockStats bst;
            adblock_compiler_add(builtin, base_text, &bst);
            adblock_compiler_add(builtin, media_text, &bst);
            char *builtin_json = adblock_compiler_to_json(builtin);
            char *rule = json_rule_with(builtin_json, "\"selector\":\"ytd-rich-item-renderer:has(");
            EXPECT(rule != NULL, "YouTube home sponsored tile selector compiled");
            if (rule != NULL) {
                EXPECT(has(rule, "ytd-ad-slot-renderer") && has(rule, "ytd-in-feed-ad-layout-renderer") &&
                           has(rule, "ytd-rich-section-renderer:has(") && has(rule, "#masthead-ad") &&
                           has(rule, "ytd-promoted-sparkles-web-renderer"),
                       "YouTube home sponsored selector covers tiles, banners and masthead");
                EXPECT(has(rule, "\"if-domain\":[\"*youtube.com\"]"), "YouTube home cosmetic rule scoped to youtube.com");
                EXPECT(!has(rule, "ytd-rich-item-renderer.normal"), "YouTube home rule does not match normal tiles");
            }
            g_free(rule);
            g_free(builtin_json);
            adblock_compiler_free(builtin);
        }
        g_free(base_text);
        g_free(media_text);
    }

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("adblock: all passed\n");
    return 0;
}
