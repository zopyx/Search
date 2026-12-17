#include "profiles.h"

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
    char *config_root = g_dir_make_tmp("search-profiles-config-XXXXXX", NULL);
    char *data_root = g_dir_make_tmp("search-profiles-data-XXXXXX", NULL);
    EXPECT(config_root != NULL && data_root != NULL, "temp roots made");

    Profiles *p = profiles_open(config_root, data_root);
    EXPECT(p->list->len == 1, "only Personal at first");
    Profile *personal = profiles_find(p, PROFILE_DEFAULT_ID);
    EXPECT(personal != NULL && strcmp(personal->name, "Personal") == 0, "Personal exists");
    EXPECT(strcmp(p->active, PROFILE_DEFAULT_ID) == 0, "Personal active by default");

    // Personal stays in the legacy directories; another profile is nested.
    char *personal_settings = profile_config_path(p, PROFILE_DEFAULT_ID, "settings.ini");
    char *personal_history = profile_data_path(p, PROFILE_DEFAULT_ID, "history.jsonl");
    char *work_settings = profile_config_path(p, "work", "settings.ini");
    char *work_history = profile_data_path(p, "work", "history.jsonl");
    char *want_personal = g_build_filename(config_root, "settings.ini", NULL);
    char *want_personal_data = g_build_filename(data_root, "history.jsonl", NULL);
    char *want_work = g_build_filename(config_root, "profiles", "work", "settings.ini", NULL);
    char *want_work_data = g_build_filename(data_root, "profiles", "work", "history.jsonl", NULL);
    EXPECT(strcmp(personal_settings, want_personal) == 0, "personal config keeps legacy path");
    EXPECT(strcmp(personal_history, want_personal_data) == 0, "personal data keeps legacy path");
    EXPECT(strcmp(work_settings, want_work) == 0, "profile config nested under profiles/id");
    EXPECT(strcmp(work_history, want_work_data) == 0, "profile data nested under profiles/id");
    g_free(personal_settings);
    g_free(personal_history);
    g_free(work_settings);
    g_free(work_history);
    g_free(want_personal);
    g_free(want_personal_data);
    g_free(want_work);
    g_free(want_work_data);

    char *ns_personal = profile_keyring_namespace(NULL);
    char *ns_default = profile_keyring_namespace(PROFILE_DEFAULT_ID);
    char *ns_work = profile_keyring_namespace("work");
    EXPECT(strcmp(ns_personal, "personal") == 0, "NULL keyring namespace is personal");
    EXPECT(strcmp(ns_default, "personal") == 0, "Personal keyring namespace");
    EXPECT(strcmp(ns_work, "work") == 0, "profile keyring namespace id");
    g_free(ns_personal);
    g_free(ns_default);
    g_free(ns_work);

    Profile *work = profiles_add(p, "Work");
    EXPECT(work != NULL && strcmp(work->id, "work") == 0, "Work profile slug id");
    EXPECT(p->list->len == 2, "two profiles");
    Profile *work2 = profiles_add(p, "Work");
    EXPECT(work2 != NULL && strcmp(work2->id, "work-2") == 0, "duplicate profile gets unique id");
    EXPECT(profiles_add(p, "Privat")->id != NULL, "non-ascii falls back to profile id");
    EXPECT(profiles_rename(p, "work", "Office"), "rename profile");
    EXPECT(strcmp(profiles_find(p, "work")->name, "Office") == 0, "rename applied");
    EXPECT(!profiles_rename(p, PROFILE_DEFAULT_ID, "Nope"), "Personal cannot be renamed");
    profiles_set_active(p, "work");
    EXPECT(profiles_save(p), "profiles saved");

    // profiles.ini lands under the config root, not inside a profile.
    char *file = g_build_filename(config_root, "profiles.ini", NULL);
    EXPECT(g_file_test(file, G_FILE_TEST_EXISTS), "profiles.ini written");
    g_free(file);

    Profiles *again = profiles_open(config_root, data_root);
    EXPECT(again->list->len == 4, "profiles reloaded");
    EXPECT(profiles_find(again, "work") != NULL, "work reloaded");
    EXPECT(strcmp(profiles_find(again, "work")->name, "Office") == 0, "renamed profile reloaded");
    EXPECT(strcmp(again->active, "work") == 0, "active profile reloaded");

    EXPECT(!profiles_delete(again, PROFILE_DEFAULT_ID), "Personal cannot be deleted");
    EXPECT(profiles_delete(again, "work"), "other profile deleted");
    EXPECT(strcmp(again->active, PROFILE_DEFAULT_ID) == 0, "deleting active returns to Personal");
    EXPECT(profiles_find(again, "work") == NULL, "deleted profile gone");

    profiles_free(again);
    profiles_free(p);
    g_free(config_root);
    g_free(data_root);
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("profiles: all passed\n");
    return 0;
}
