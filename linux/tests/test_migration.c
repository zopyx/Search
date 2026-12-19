#include "migration.h"
#include "password_tools.h"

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

static char *read_fixture(const char *name) {
    char *path = g_build_filename("tests", "fixtures", name, NULL);
    char *data = NULL;
    if (!g_file_get_contents(path, &data, NULL, NULL)) {
        fprintf(stderr, "missing fixture %s\n", path);
        failures++;
    }
    g_free(path);
    return data;
}

static char *fixture_path(const char *name) {
    return g_build_filename("tests", "fixtures", name, NULL);
}

static gboolean links_contain(GPtrArray *links, const char *url, const char *folder) {
    for (guint i = 0; i < links->len; i++) {
        ImportedLink *l = g_ptr_array_index(links, i);
        if (strcmp(l->url, url) == 0 && (folder == NULL || strcmp(l->folder, folder) == 0)) return TRUE;
    }
    return FALSE;
}

static gboolean places_contain(GPtrArray *places, const char *url) {
    for (guint i = 0; i < places->len; i++) {
        ImportedPlace *p = g_ptr_array_index(places, i);
        if (strcmp(p->url, url) == 0) return TRUE;
    }
    return FALSE;
}

static char *read_fixture_len(const char *name, gsize *len) {
    char *path = g_build_filename("tests", "fixtures", name, NULL);
    char *data = NULL;
    if (!g_file_get_contents(path, &data, len, NULL)) {
        fprintf(stderr, "missing fixture %s\n", path);
        failures++;
    }
    g_free(path);
    return data;
}

static ImportedPlace *place_by_url(GPtrArray *places, const char *url) {
    for (guint i = 0; i < places->len; i++) {
        ImportedPlace *p = g_ptr_array_index(places, i);
        if (strcmp(p->url, url) == 0) return p;
    }
    return NULL;
}

int main(void) {
    GError *error = NULL;

    // Netscape HTML fixture, through the unified parser and detection.
    char *html = read_fixture("netscape_bookmarks.html");
    EXPECT(migration_detect("x.html", html, strlen(html)) == MIGRATION_BOOKMARKS_HTML,
           "detect netscape html");
    GPtrArray *links = migration_bookmarks_parse(MIGRATION_AUTO, "x.html", html, strlen(html), &error);
    EXPECT(error == NULL, "netscape parse no error");
    EXPECT(links != NULL && links->len == 3, "netscape three links");
    if (links != NULL && links->len == 3) {
        EXPECT(links_contain(links, "https://netscape.example/", ""), "netscape root link");
        EXPECT(links_contain(links, "https://news.example/story?a=1&b=2", "Reading"),
               "netscape folder + entities");
        EXPECT(links_contain(links, "https://deep.example/", "Reading/Deep"), "netscape nested folder");
    }
    importer_links_free(links);
    g_free(html);

    // Chrome/Chromium/Edge/Brave bookmarks JSON roots structure.
    char *chrome = read_fixture("chrome_bookmarks.json");
    EXPECT(migration_detect("Bookmarks", chrome, strlen(chrome)) == MIGRATION_BOOKMARKS_CHROME_JSON,
           "detect chrome json");
    links = migration_bookmarks_parse(MIGRATION_AUTO, "Bookmarks", chrome, strlen(chrome), &error);
    EXPECT(links != NULL && links->len == 3, "chrome three links");
    if (links != NULL && links->len == 3) {
        EXPECT(links_contain(links, "https://chrome.example/", "Bookmarks bar"), "chrome bar root");
        EXPECT(links_contain(links, "https://work.example/project", "Bookmarks bar/Work"),
               "chrome nested folder");
        EXPECT(links_contain(links, "https://other.example/", "Other bookmarks"), "chrome other root");
    }
    importer_links_free(links);
    g_free(chrome);

    // Firefox bookmarks JSON export.
    char *firefox = read_fixture("firefox_bookmarks.json");
    EXPECT(migration_detect("bookmarks.json", firefox, strlen(firefox)) == MIGRATION_BOOKMARKS_FIREFOX_JSON,
           "detect firefox json");
    links = migration_bookmarks_parse(MIGRATION_AUTO, "bookmarks.json", firefox, strlen(firefox), &error);
    EXPECT(links != NULL && links->len == 2, "firefox two bookmarks, separator skipped");
    if (links != NULL && links->len == 2) {
        EXPECT(links_contain(links, "https://firefox-menu.example/", "Bookmarks Menu"), "firefox menu");
        EXPECT(links_contain(links, "https://firefox-toolbar.example/tool", "Bookmarks Toolbar"),
               "firefox toolbar");
    }
    importer_links_free(links);
    g_free(firefox);

    // Safari Bookmarks.plist XML subset.
    char *plist = read_fixture("safari_bookmarks.plist");
    EXPECT(migration_detect("Bookmarks.plist", plist, strlen(plist)) == MIGRATION_BOOKMARKS_SAFARI_PLIST,
           "detect safari plist");
    links = migration_bookmarks_parse(MIGRATION_AUTO, "Bookmarks.plist", plist, strlen(plist), &error);
    EXPECT(links != NULL && links->len == 3, "safari three links");
    if (links != NULL && links->len == 3) {
        EXPECT(links_contain(links, "https://safari.example/", "Favorites"), "safari folder leaf");
        EXPECT(links_contain(links, "https://apple.example/plist", "Favorites/Reading List"),
               "safari nested folder");
        EXPECT(links_contain(links, "https://top-safari.example/", ""), "safari top leaf");
    }
    importer_links_free(links);
    g_free(plist);

    // History JSON (Search export shape).
    char *hist = read_fixture("history.json");
    EXPECT(migration_detect("history.json", hist, strlen(hist)) == MIGRATION_HISTORY_JSON,
           "detect history json");
    GPtrArray *places = migration_history_parse(MIGRATION_AUTO, "history.json", hist, strlen(hist), &error);
    EXPECT(places != NULL && places->len == 2, "history json two rows");
    if (places != NULL && places->len == 2) {
        ImportedPlace *first = g_ptr_array_index(places, 0);
        EXPECT(strcmp(first->url, "https://history.example/new") == 0, "history json url");
        EXPECT(first->time == 1700000300000000LL, "history json time_usec");
    }
    migration_places_free(places);
    g_free(hist);

    // SQLite history through the runtime libsqlite3 adapter.
    if (migration_sqlite_available()) {
        char *chrome_db = fixture_path("chrome_history.sqlite");
        places = migration_history_parse(MIGRATION_AUTO, chrome_db, NULL, 0, &error);
        EXPECT(error == NULL, "chrome sqlite no error");
        EXPECT(places != NULL && places->len == 2, "chrome history two rows");
        if (places != NULL && places->len == 2) {
            EXPECT(places_contain(places, "https://chrome.example/"), "chrome history url");
            gboolean saw_time = FALSE;
            for (guint i = 0; i < places->len; i++) {
                ImportedPlace *p = g_ptr_array_index(places, i);
                if (strcmp(p->url, "https://chrome.example/") == 0) {
                    EXPECT(p->time == 1700000000000000LL, "chrome WebKit epoch converted");
                    if (p->time == 1700000000000000LL) saw_time = TRUE;
                }
            }
            EXPECT(saw_time, "chrome time converted");
        }
        migration_places_free(places);
        g_free(chrome_db);

        char *ff_db = fixture_path("firefox_places.sqlite");
        places = migration_history_parse(MIGRATION_AUTO, ff_db, NULL, 0, &error);
        EXPECT(error == NULL, "firefox sqlite no error");
        EXPECT(places != NULL && places->len == 2, "firefox history two rows without javascript url");
        if (places != NULL) {
            EXPECT(places_contain(places, "https://firefox.example/"), "firefox history url");
            EXPECT(!places_contain(places, "javascript:void(0)"), "firefox javascript skipped");
        }
        migration_places_free(places);
        g_free(ff_db);
    } else {
        printf("migration: libsqlite3.so.0 missing, SQLite checks skipped\n");
    }

    // Password CSV fixture still parses with the existing importer.
    char *csv = read_fixture("passwords.csv");
    EXPECT(migration_detect("passwords.csv", csv, strlen(csv)) == MIGRATION_PASSWORDS_CSV,
           "detect password csv");
    PasswordImport *pim = password_import_csv(csv);
    EXPECT(pim->credentials->len == 2, "password csv two logins");
    EXPECT(pim->errors->len == 0, "password csv no errors");
    if (pim->credentials->len == 2) {
        ImportedCredential *c = g_ptr_array_index(pim->credentials, 0);
        EXPECT(strcmp(c->origin, "import.example.com") == 0, "password origin");
        EXPECT(strcmp(c->username, "impuser") == 0, "password username");
        EXPECT(strcmp(c->password, "p,a\"ss") == 0, "password quoted value");
    }
    password_import_free(pim);
    g_free(csv);

    // Settings transfer file detection.
    const char *ini = "[transfer]\nformat=search-settings\n[general]\nengine=bing\n";
    EXPECT(migration_detect("search-settings.ini", ini, strlen(ini)) == MIGRATION_SETTINGS_KEYS,
           "detect settings transfer");

    // Safari Bookmarks.plist saved as a binary plist (bplist00), as modern
    // macOS writes it: folders, leaves, non-ASCII titles and a bookmarklet
    // left out.
    gsize bin_len = 0;
    char *bin = read_fixture_len("safari_bookmarks_binary.plist", &bin_len);
    if (bin != NULL) {
        EXPECT(bin_len > 8 && memcmp(bin, "bplist00", 8) == 0, "binary plist fixture is bplist00");
        EXPECT(migration_detect("Bookmarks.plist", bin, bin_len) == MIGRATION_BOOKMARKS_SAFARI_PLIST,
               "detect safari binary plist");
        links = migration_bookmarks_parse(MIGRATION_AUTO, "Bookmarks.plist", bin, bin_len, &error);
        EXPECT(links != NULL && links->len == 3, "safari binary plist three links");
        if (links != NULL && links->len == 3) {
            EXPECT(links_contain(links, "https://safari.example/binary", "Favorites"),
                   "binary plist leaf");
            EXPECT(links_contain(links, "https://safari.example/deep", "Favorites/Größe & Pläne"),
                   "binary plist nested folder with non-ASCII title");
            EXPECT(links_contain(links, "https://safari.example/top", ""), "binary plist top leaf");
            EXPECT(!links_contain(links, "javascript:void(0)", NULL), "binary plist bookmarklet skipped");
        }
        importer_links_free(links);
        // Truncated and damaged binary plists give nothing, never a crash.
        links = migration_bookmarks_parse(MIGRATION_BOOKMARKS_SAFARI_PLIST, "x.plist", bin, 60, &error);
        EXPECT(links != NULL && links->len == 0, "truncated binary plist gives nothing");
        importer_links_free(links);
        char *junk = g_strdup(bin);
        junk[bin_len - 10] = 0x7f; // break an offset-table width in the trailer
        links = migration_bookmarks_parse(MIGRATION_BOOKMARKS_SAFARI_PLIST, "x.plist", junk, bin_len, &error);
        EXPECT(links != NULL && links->len == 0, "damaged binary plist gives nothing");
        importer_links_free(links);
        g_free(junk);
        g_free(bin);
    }
    // Safari History.db (SQLite) through the runtime libsqlite3 adapter.
    if (migration_sqlite_available()) {
        char *safari_db = fixture_path("safari_history.sqlite");
        EXPECT(migration_detect(safari_db, "SQLite format 3\0", 16) == MIGRATION_HISTORY_SAFARI_SQLITE,
               "detect safari history sqlite");
        places = migration_history_parse(MIGRATION_AUTO, safari_db, NULL, 0, &error);
        EXPECT(error == NULL, "safari sqlite no error");
        EXPECT(places != NULL && places->len == 2, "safari history two items");
        if (places != NULL && places->len == 2) {
            ImportedPlace *newer = place_by_url(places, "https://safari-history.example/old");
            EXPECT(newer != NULL && strcmp(newer->title, "Newer Title") == 0,
                   "safari history newest visit title");
            EXPECT(newer != NULL && newer->time == 1678307200000000LL,
                   "safari history Mac epoch converted");
            ImportedPlace *second = place_by_url(places, "https://safari-history.example/second");
            EXPECT(second != NULL && second->title[0] == '\0', "safari history empty title kept");
            EXPECT(second != NULL && second->time == 1668307200000000LL, "safari history second time");
        }
        migration_places_free(places);
        g_free(safari_db);
    }

    // Safari "Export Browsing Data" history JSON: redirect steps and failed
    // loads left out, url/title/time_usec kept.
    char *safari_hist = read_fixture("safari_history.json");
    EXPECT(migration_detect("history.json", safari_hist, strlen(safari_hist)) == MIGRATION_HISTORY_JSON,
           "detect safari export history json");
    places = migration_history_parse(MIGRATION_AUTO, "history.json", safari_hist, strlen(safari_hist), &error);
    EXPECT(places != NULL && places->len == 2, "safari export history two entries");
    if (places != NULL && places->len == 2) {
        EXPECT(places_contain(places, "https://safari-export.example/page"), "safari export page");
        EXPECT(place_by_url(places, "https://safari-export.example/page")->time == 1700000400000000LL,
               "safari export time_usec");
        EXPECT(places_contain(places, "https://safari-export.example/older"), "safari export older");
        EXPECT(!places_contain(places, "https://safari-export.example/redirect"),
               "safari export redirect step skipped");
        EXPECT(!places_contain(places, "https://safari-export.example/broken"),
               "safari export failed load skipped");
    }
    migration_places_free(places);
    g_free(safari_hist);

    // Safari's exported Passwords.csv (Export Browsing Data) uses the same CSV
    // importer; the keychain itself cannot be read on Linux.
    char *safari_csv = read_fixture("safari_passwords.csv");
    EXPECT(migration_detect("Passwords.csv", safari_csv, strlen(safari_csv)) == MIGRATION_PASSWORDS_CSV,
           "detect safari passwords csv");
    pim = password_import_csv(safari_csv);
    EXPECT(pim->credentials->len == 1, "safari csv one login");
    EXPECT(pim->errors->len == 0, "safari csv no errors");
    if (pim->credentials->len == 1) {
        ImportedCredential *c = g_ptr_array_index(pim->credentials, 0);
        EXPECT(strcmp(c->origin, "safari-login.example") == 0, "safari csv origin");
        EXPECT(strcmp(c->username, "safari-user") == 0, "safari csv username");
        EXPECT(strcmp(c->password, "s3cr3t!") == 0, "safari csv password");
    }
    password_import_free(pim);
    g_free(safari_csv);

    // Open tabs from a Chromium session file (SNSS): windows, order, the
    // selected entry, pins, groups, pruning, closed tabs and popup windows.
    gsize snss_len = 0;
    char *snss = read_fixture_len("chrome_session.snss", &snss_len);
    if (snss != NULL) {
        EXPECT(migration_detect("Session_1", snss, snss_len) == MIGRATION_TABS_CHROMIUM_SESSION,
               "detect chromium session");
        EXPECT(migration_kind_is_tabs(MIGRATION_TABS_CHROMIUM_SESSION), "tabs kind predicate");
        GPtrArray *tabs = migration_tabs_chromium_session(snss, snss_len);
        EXPECT(tabs != NULL && tabs->len == 6, "session six open tabs");
        if (tabs != NULL && tabs->len == 6) {
            ImportedTab *t0 = g_ptr_array_index(tabs, 0);
            EXPECT(strcmp(t0->url, "https://chrome-session.example/a") == 0, "tab 0 url");
            EXPECT(strcmp(t0->title, "Chrome Session A") == 0, "tab 0 title");
            EXPECT(!t0->pinned && t0->group == NULL, "tab 0 plain");
            ImportedTab *t1 = g_ptr_array_index(tabs, 1);
            EXPECT(strcmp(t1->url, "https://chrome-session.example/b") == 0, "tab 1 selected entry");
            EXPECT(strcmp(t1->title, "Chrome Session B") == 0, "tab 1 title");
            ImportedTab *t2 = g_ptr_array_index(tabs, 2);
            EXPECT(strcmp(t2->url, "https://chrome-session.example/pinned") == 0, "tab 2 url");
            EXPECT(t2->pinned && t2->group == NULL, "tab 2 pinned, never grouped");
            ImportedTab *t3 = g_ptr_array_index(tabs, 3);
            EXPECT(strcmp(t3->url, "https://chrome-session.example/grouped") == 0, "tab 3 url");
            EXPECT(t3->group != NULL && strcmp(t3->group, "Work") == 0, "tab 3 group name");
            ImportedTab *t4 = g_ptr_array_index(tabs, 4);
            EXPECT(strcmp(t4->url, "https://chrome-session.example/x2") == 0, "tab 4 entry after prune");
            EXPECT(strcmp(t4->title, "Two") == 0, "tab 4 title");
            ImportedTab *t5 = g_ptr_array_index(tabs, 5);
            EXPECT(strcmp(t5->url, "https://untitled.example/page") == 0, "tab 5 url");
            EXPECT(strcmp(t5->title, "untitled.example") == 0, "tab 5 title falls back to host");
        }
        gboolean saw_closed = FALSE, saw_popup = FALSE, saw_js = FALSE;
        for (guint i = 0; tabs != NULL && i < tabs->len; i++) {
            ImportedTab *t = g_ptr_array_index(tabs, i);
            if (strstr(t->url, "closed") != NULL) saw_closed = TRUE;
            if (strstr(t->url, "popup") != NULL) saw_popup = TRUE;
            if (strncmp(t->url, "javascript:", 11) == 0) saw_js = TRUE;
        }
        EXPECT(!saw_closed, "closed tab left out");
        EXPECT(!saw_popup, "popup window tab left out");
        EXPECT(!saw_js, "javascript page left out");
        migration_tabs_free(tabs);
        // Short and non-http inputs give nothing, never a crash.
        GPtrArray *short_tabs = migration_tabs_chromium_session(snss, 20);
        EXPECT(short_tabs->len == 0, "torn session gives nothing");
        migration_tabs_free(short_tabs);
        GPtrArray *junk_tabs = migration_tabs_chromium_session("not a session", 13);
        EXPECT(junk_tabs->len == 0, "non-session gives nothing");
        migration_tabs_free(junk_tabs);
        GPtrArray *null_tabs = migration_tabs_chromium_session(NULL, 0);
        EXPECT(null_tabs->len == 0, "null session gives nothing");
        migration_tabs_free(null_tabs);
        g_free(snss);
    }

    // Extension folders: a browser's Extensions/<id>/<version>/ tree (highest
    // version per id) and a single unpacked extension folder.
    EXPECT(migration_kind_is_extensions(MIGRATION_EXTENSIONS_DIR), "extensions kind predicate");
    char *ext_tree = fixture_path("extensions_tree");
    char **ext_dirs = migration_extension_dirs(ext_tree);
    guint ext_count = 0;
    while (ext_dirs != NULL && ext_dirs[ext_count] != NULL) ext_count++;
    EXPECT(ext_count == 2, "two extension folders in the tree");
    if (ext_count == 2) {
        EXPECT(g_str_has_suffix(ext_dirs[0], "abcabcabcabcabcabcabcabcabcabcab/1.10.0_0"),
               "highest version picked");
        EXPECT(g_str_has_suffix(ext_dirs[1], "defdefdefdefdefdefdefdefdefdefde/2.0.0_0"),
               "second extension picked");
    }
    g_strfreev(ext_dirs);
    g_free(ext_tree);
    char *ext_single = fixture_path("extension_single");
    ext_dirs = migration_extension_dirs(ext_single);
    ext_count = 0;
    while (ext_dirs != NULL && ext_dirs[ext_count] != NULL) ext_count++;
    EXPECT(ext_count == 1 && g_str_has_suffix(ext_dirs[0], "extension_single"),
           "single unpacked extension folder");
    g_strfreev(ext_dirs);
    g_free(ext_single);
    ext_dirs = migration_extension_dirs("/nonexistent/extensions");
    EXPECT(ext_dirs != NULL && ext_dirs[0] == NULL, "missing extension folder gives nothing");
    g_strfreev(ext_dirs);

    // Bundled What's New notes: newest section first and parsed.
    char *notes = NULL;
    EXPECT(g_file_get_contents("data/whatsnew.txt", &notes, NULL, NULL), "whatsnew bundled");
    if (notes != NULL) {
        GPtrArray *sections = whatsnew_sections_parse(notes);
        EXPECT(sections->len >= 2, "whatsnew sections parsed");
        if (sections->len >= 2) {
            WhatsNewSection *latest = g_ptr_array_index(sections, 0);
            EXPECT(strcmp(latest->version, "1.0.29") == 0, "whatsnew latest version");
            EXPECT(strstr(latest->title, "Import") != NULL, "whatsnew latest title");
            EXPECT(strstr(latest->body, "Import from other browsers") != NULL, "whatsnew latest body");
            WhatsNewSection *old = g_ptr_array_index(sections, 1);
            EXPECT(strcmp(old->version, "1.0.28") == 0, "whatsnew older section");
        }
        whatsnew_sections_free(sections);
        g_free(notes);
    }

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("migration: all passed\n");
    return 0;
}
