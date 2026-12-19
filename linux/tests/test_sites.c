#include "sites.h"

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
    char *dir = g_dir_make_tmp("search-sites-XXXXXX", NULL);
    char *path = g_build_filename(dir, "sites.ini", NULL);

    // Names round-trip and unknown decisions fall back to Ask.
    EXPECT(strcmp(sites_permission_name(SITE_PERMISSION_MEDIA), "media") == 0, "media name");
    EXPECT(strcmp(sites_permission_name(SITE_PERMISSION_NOTIFICATION), "notifications") == 0,
           "notifications name");
    SitePermission parsed = SITE_PERMISSION_COUNT;
    EXPECT(sites_permission_from_name("media", &parsed) && parsed == SITE_PERMISSION_MEDIA,
           "media parsed");
    EXPECT(!sites_permission_from_name("bogus", &parsed), "unknown permission rejected");
    EXPECT(strcmp(sites_decision_name(SITE_DECISION_ALLOW), "allow") == 0, "allow name");
    EXPECT(sites_decision_from_name("deny") == SITE_DECISION_DENY, "deny parsed");
    EXPECT(sites_decision_from_name("") == SITE_DECISION_ASK, "empty is ask");
    EXPECT(sites_decision_from_name("whatever") == SITE_DECISION_ASK, "unknown is ask");

    Sites *sites = sites_open(path);
    EXPECT(sites_permission(sites, "example.com", SITE_PERMISSION_MEDIA) == SITE_DECISION_ASK,
           "no decision at start");
    EXPECT(sites_adblock(sites, "example.com", TRUE) == TRUE, "follows global on");
    EXPECT(sites_adblock(sites, "example.com", FALSE) == FALSE, "follows global off");
    EXPECT(sites_entries(sites)->len == 0, "no entries at start");
    EXPECT(!sites_has_exceptions(sites, "example.com"), "no exception at start");

    // Decisions are stored per host and permission.
    sites_set_permission(sites, "example.com", SITE_PERMISSION_MEDIA, SITE_DECISION_ALLOW);
    sites_set_permission(sites, "example.com", SITE_PERMISSION_NOTIFICATION, SITE_DECISION_DENY);
    sites_set_permission(sites, "heise.de", SITE_PERMISSION_NOTIFICATION, SITE_DECISION_ALLOW);
    EXPECT(sites_permission(sites, "example.com", SITE_PERMISSION_MEDIA) == SITE_DECISION_ALLOW,
           "media allowed");
    EXPECT(sites_permission(sites, "example.com", SITE_PERMISSION_NOTIFICATION) == SITE_DECISION_DENY,
           "notifications denied");
    EXPECT(sites_permission(sites, "heise.de", SITE_PERMISSION_MEDIA) == SITE_DECISION_ASK,
           "other permission stays ask");
    EXPECT(sites_has_exceptions(sites, "example.com"), "exception listed");

    // Per-site adblock overrides the global switch both ways.
    sites_set_adblock(sites, "example.com", FALSE);
    EXPECT(sites_adblock(sites, "example.com", TRUE) == FALSE, "site disables blocking");
    EXPECT(sites_adblock(sites, "other.test", TRUE) == TRUE, "other site follows global");
    gboolean enabled = TRUE;
    EXPECT(sites_adblock_overridden(sites, "example.com", &enabled) && enabled == FALSE,
           "override reported");
    EXPECT(!sites_adblock_overridden(sites, "other.test", &enabled), "no override elsewhere");
    sites_set_adblock(sites, "heise.de", TRUE);
    EXPECT(sites_adblock(sites, "heise.de", FALSE) == TRUE, "site keeps blocking when global off");

    // Per-site dark-page overrides the global setting both ways.
    EXPECT(sites_darken(sites, "example.com", TRUE) == TRUE, "dark follows global on");
    EXPECT(sites_darken(sites, "example.com", FALSE) == FALSE, "dark follows global off");
    sites_set_darken(sites, "example.com", TRUE);
    EXPECT(sites_darken(sites, "example.com", FALSE) == TRUE, "site forces dark on");
    sites_set_darken(sites, "heise.de", FALSE);
    EXPECT(sites_darken(sites, "heise.de", TRUE) == FALSE, "site forces dark off");
    gboolean dark_on = FALSE;
    EXPECT(sites_darken_overridden(sites, "example.com", &dark_on) && dark_on == TRUE,
           "dark override reported");
    EXPECT(!sites_darken_overridden(sites, "other.test", &dark_on), "no dark override elsewhere");

    // Reach Servers on This Computer is off for every site by default and
    // only stored when switched on.
    EXPECT(sites_reach_local(sites, "smith.langchain.com") == FALSE, "reach off by default");
    sites_set_reach_local(sites, "smith.langchain.com", TRUE);
    EXPECT(sites_reach_local(sites, "smith.langchain.com") == TRUE, "reach stored on");
    EXPECT(sites_reach_local(sites, "other.test") == FALSE, "reach stays off elsewhere");
    sites_set_reach_local(sites, "off.test", TRUE);
    sites_set_reach_local(sites, "off.test", FALSE);
    EXPECT(!sites_has_exceptions(sites, "off.test"), "reach off drops an empty host");
    sites_set_adblock(sites, "smith.langchain.com", FALSE);
    EXPECT(sites_reach_local(sites, "smith.langchain.com") == TRUE, "reach survives other settings");

    // Saved and read back.
    sites_free(sites);
    Sites *again = sites_open(path);
    EXPECT(sites_permission(again, "example.com", SITE_PERMISSION_MEDIA) == SITE_DECISION_ALLOW,
           "media persisted");
    EXPECT(sites_permission(again, "example.com", SITE_PERMISSION_NOTIFICATION) == SITE_DECISION_DENY,
           "notification persisted");
    EXPECT(sites_adblock(again, "example.com", TRUE) == FALSE, "adblock off persisted");
    EXPECT(sites_adblock(again, "heise.de", TRUE) == TRUE, "adblock on persisted");
    EXPECT(sites_darken(again, "example.com", FALSE) == TRUE, "dark on persisted");
    EXPECT(sites_darken(again, "heise.de", TRUE) == FALSE, "dark off persisted");
    EXPECT(sites_reach_local(again, "smith.langchain.com") == TRUE, "reach persisted");
    EXPECT(sites_reach_local(again, "example.com") == FALSE, "no reach elsewhere");
    GPtrArray *entries = sites_entries(again);
    EXPECT(entries->len == 3, "three hosts listed");
    if (entries->len == 3) {
        SiteEntry *example = g_ptr_array_index(entries, 0);
        SiteEntry *heise = g_ptr_array_index(entries, 1);
        SiteEntry *lang = g_ptr_array_index(entries, 2);
        EXPECT(strcmp(example->host, "example.com") == 0, "first entry");
        EXPECT(strcmp(heise->host, "heise.de") == 0, "entries sorted");
        EXPECT(strcmp(lang->host, "smith.langchain.com") == 0, "last entry");
        EXPECT(lang->has_reach_local && lang->reach_local, "entry carries reach");
        EXPECT(!lang->adblock && lang->has_adblock, "entry carries adblock");
        EXPECT(example->has_darken && example->darken, "entry carries dark mode");
        EXPECT(heise->permissions[SITE_PERMISSION_NOTIFICATION] == SITE_DECISION_ALLOW,
               "entry carries permission");
    }
    sites_entries_free(entries);

    // Resetting a permission leaves the rest; resetting the host removes it.
    sites_reset_permissions(again, "example.com");
    EXPECT(sites_permission(again, "example.com", SITE_PERMISSION_MEDIA) == SITE_DECISION_ASK,
           "permissions reset");
    EXPECT(sites_has_exceptions(again, "example.com"), "adblock override keeps the host");
    sites_reset_adblock(again, "example.com");
    sites_reset_darken(again, "example.com");
    EXPECT(!sites_has_exceptions(again, "example.com"), "host dropped when empty");
    sites_reset_host(again, "smith.langchain.com");
    EXPECT(!sites_has_exceptions(again, "smith.langchain.com"), "reset host drops reach");
    sites_reset_host(again, "heise.de");
    EXPECT(!sites_has_exceptions(again, "heise.de"), "reset host removes it");
    sites_free(again);

    Sites *empty = sites_open(path);
    EXPECT(sites_entries(empty)->len == 0, "resets persisted");
    // Setting a permission back to Ask also drops the host when nothing else is stored.
    sites_set_permission(empty, "ask.test", SITE_PERMISSION_MEDIA, SITE_DECISION_ALLOW);
    sites_set_permission(empty, "ask.test", SITE_PERMISSION_MEDIA, SITE_DECISION_ASK);
    EXPECT(!sites_has_exceptions(empty, "ask.test"), "ask drops empty host");
    sites_free(empty);

    // A damaged file is handled without crashing; valid parts survive.
    g_file_set_contents(path,
                        "[sites]\ncount=2\n\n[site0]\nhost=good.test\nmedia=allow\n"
                        "notifications=bogus\nadblock=false\n\n"
                        "[site1]\nhost=\nmedia=allow\n",
                        -1, NULL);
    Sites *parsed_file = sites_open(path);
    EXPECT(sites_permission(parsed_file, "good.test", SITE_PERMISSION_MEDIA) == SITE_DECISION_ALLOW,
           "good decision read");
    EXPECT(sites_permission(parsed_file, "good.test", SITE_PERMISSION_NOTIFICATION) == SITE_DECISION_ASK,
           "junk decision becomes ask");
    EXPECT(sites_adblock(parsed_file, "good.test", TRUE) == FALSE, "adblock read");
    EXPECT(sites_entries(parsed_file)->len == 1, "empty host skipped");
    sites_free(parsed_file);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("sites: all passed\n");
    return 0;
}
