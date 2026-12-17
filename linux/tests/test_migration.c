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
