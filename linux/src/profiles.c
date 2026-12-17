#include "profiles.h"

#include <glib/gstdio.h>
#include <string.h>

static void profile_free(gpointer data) {
    Profile *p = data;
    g_free(p->id);
    g_free(p->name);
    g_free(p);
}

static gboolean is_default_id(const char *id) {
    return id == NULL || id[0] == '\0' || strcmp(id, PROFILE_DEFAULT_ID) == 0;
}

static void ensure_personal(Profiles *profiles) {
    if (profiles_find(profiles, PROFILE_DEFAULT_ID) != NULL) return;
    Profile *p = g_new0(Profile, 1);
    p->id = g_strdup(PROFILE_DEFAULT_ID);
    p->name = g_strdup("Personal");
    g_ptr_array_insert(profiles->list, 0, p);
}

static char *profiles_file(const Profiles *profiles) {
    return g_build_filename(profiles->config_root, "profiles.ini", NULL);
}

Profiles *profiles_open(const char *config_root, const char *data_root) {
    Profiles *profiles = g_new0(Profiles, 1);
    profiles->list = g_ptr_array_new_with_free_func(profile_free);
    profiles->config_root = g_strdup(config_root);
    profiles->data_root = g_strdup(data_root);
    profiles->active = g_strdup(PROFILE_DEFAULT_ID);

    GKeyFile *file = g_key_file_new();
    char *path = profiles_file(profiles);
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        char *active = g_key_file_get_string(file, "general", "active", NULL);
        if (active != NULL && active[0] != '\0') {
            g_free(profiles->active);
            profiles->active = active;
        } else {
            g_free(active);
        }
        gint count = g_key_file_get_integer(file, "general", "count", NULL);
        if (count < 0) count = 0;
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("profile%d", i);
            char *id = g_key_file_get_string(file, group, "id", NULL);
            char *name = g_key_file_get_string(file, group, "name", NULL);
            if (id != NULL && id[0] != '\0') {
                Profile *existing = profiles_find(profiles, id);
                if (existing != NULL) {
                    if (name != NULL && name[0] != '\0') {
                        g_free(existing->name);
                        existing->name = g_strdup(name);
                    }
                } else {
                    Profile *p = g_new0(Profile, 1);
                    p->id = g_strdup(id);
                    p->name = g_strdup(name && name[0] ? name : id);
                    g_ptr_array_add(profiles->list, p);
                }
            }
            g_free(id);
            g_free(name);
            g_free(group);
        }
    }
    if (error != NULL) g_error_free(error);
    g_free(path);
    g_key_file_free(file);

    ensure_personal(profiles);
    if (profiles_find(profiles, profiles->active) == NULL) {
        g_free(profiles->active);
        profiles->active = g_strdup(PROFILE_DEFAULT_ID);
    }
    return profiles;
}

void profiles_free(Profiles *profiles) {
    if (profiles == NULL) return;
    g_ptr_array_unref(profiles->list);
    g_free(profiles->active);
    g_free(profiles->config_root);
    g_free(profiles->data_root);
    g_free(profiles);
}

Profile *profiles_find(Profiles *profiles, const char *id) {
    if (profiles == NULL || id == NULL) return NULL;
    for (guint i = 0; i < profiles->list->len; i++) {
        Profile *p = g_ptr_array_index(profiles->list, i);
        if (strcmp(p->id, id) == 0) return p;
    }
    return NULL;
}

Profile *profiles_ensure(Profiles *profiles, const char *id, const char *name) {
    Profile *found = profiles_find(profiles, id);
    if (found != NULL) return found;
    Profile *p = g_new0(Profile, 1);
    p->id = g_strdup(id && id[0] ? id : PROFILE_DEFAULT_ID);
    p->name = g_strdup(name && name[0] ? name : p->id);
    g_ptr_array_add(profiles->list, p);
    return p;
}

static char *slug_for(const char *name) {
    GString *slug = g_string_new(NULL);
    for (const char *p = name ? name : ""; *p != '\0'; p++) {
        if (g_ascii_isalnum(*p)) {
            g_string_append_c(slug, (char)g_ascii_tolower(*p));
        } else if (slug->len > 0 && slug->str[slug->len - 1] != '-') {
            g_string_append_c(slug, '-');
        }
    }
    while (slug->len > 0 && slug->str[slug->len - 1] == '-')
        g_string_truncate(slug, slug->len - 1);
    if (slug->len == 0) g_string_append(slug, "profile");
    if (strcmp(slug->str, PROFILE_DEFAULT_ID) == 0) g_string_append(slug, "-2");
    return g_string_free(slug, FALSE);
}

Profile *profiles_add(Profiles *profiles, const char *name) {
    if (profiles == NULL) return NULL;
    char *clean = g_strstrip(g_strdup(name && name[0] ? name : "Profile"));
    char *base = slug_for(clean);
    char *id = g_strdup(base);
    for (int n = 2; profiles_find(profiles, id) != NULL; n++) {
        g_free(id);
        id = g_strdup_printf("%s-%d", base, n);
    }
    Profile *p = g_new0(Profile, 1);
    p->id = id;
    p->name = g_strdup(clean);
    g_ptr_array_add(profiles->list, p);
    profiles_save(profiles);
    g_free(base);
    g_free(clean);
    return p;
}

gboolean profiles_rename(Profiles *profiles, const char *id, const char *name) {
    if (profiles == NULL || is_default_id(id) || name == NULL) return FALSE;
    Profile *p = profiles_find(profiles, id);
    if (p == NULL) return FALSE;
    char *clean = g_strstrip(g_strdup(name));
    if (clean[0] == '\0') {
        g_free(clean);
        return FALSE;
    }
    g_free(p->name);
    p->name = clean;
    profiles_save(profiles);
    return TRUE;
}

gboolean profiles_delete(Profiles *profiles, const char *id) {
    if (profiles == NULL || is_default_id(id)) return FALSE;
    for (guint i = 0; i < profiles->list->len; i++) {
        Profile *p = g_ptr_array_index(profiles->list, i);
        if (strcmp(p->id, id) == 0) {
            if (strcmp(profiles->active, id) == 0) {
                g_free(profiles->active);
                profiles->active = g_strdup(PROFILE_DEFAULT_ID);
            }
            g_ptr_array_remove_index(profiles->list, i);
            profiles_save(profiles);
            return TRUE;
        }
    }
    return FALSE;
}

void profiles_set_active(Profiles *profiles, const char *id) {
    if (profiles == NULL || id == NULL || profiles_find(profiles, id) == NULL) return;
    g_free(profiles->active);
    profiles->active = g_strdup(id);
    profiles_save(profiles);
}

gboolean profiles_save(Profiles *profiles) {
    if (profiles == NULL) return FALSE;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, "general", "active", profiles->active ? profiles->active : PROFILE_DEFAULT_ID);
    g_key_file_set_integer(file, "general", "count", (gint)profiles->list->len);
    for (guint i = 0; i < profiles->list->len; i++) {
        Profile *p = g_ptr_array_index(profiles->list, i);
        char *group = g_strdup_printf("profile%u", i);
        g_key_file_set_string(file, group, "id", p->id);
        g_key_file_set_string(file, group, "name", p->name);
        g_free(group);
    }
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *path = profiles_file(profiles);
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    gboolean ok = g_file_set_contents(path, data, (gssize)len, &error);
    if (!ok && error != NULL) {
        g_warning("search: could not save profiles: %s", error->message);
        g_error_free(error);
    }
    if (ok) g_chmod(path, 0600);
    g_free(path);
    g_free(data);
    g_key_file_free(file);
    return ok;
}

char *profile_config_dir(const Profiles *profiles, const char *id) {
    const char *root = profiles != NULL && profiles->config_root != NULL ? profiles->config_root : "";
    if (is_default_id(id)) return g_strdup(root);
    return g_build_filename(root, "profiles", id, NULL);
}

char *profile_data_dir(const Profiles *profiles, const char *id) {
    const char *root = profiles != NULL && profiles->data_root != NULL ? profiles->data_root : "";
    if (is_default_id(id)) return g_strdup(root);
    return g_build_filename(root, "profiles", id, NULL);
}

char *profile_config_path(const Profiles *profiles, const char *id, const char *name) {
    char *dir = profile_config_dir(profiles, id);
    char *path = g_build_filename(dir, name, NULL);
    g_free(dir);
    return path;
}

char *profile_data_path(const Profiles *profiles, const char *id, const char *name) {
    char *dir = profile_data_dir(profiles, id);
    char *path = g_build_filename(dir, name, NULL);
    g_free(dir);
    return path;
}

char *profile_keyring_namespace(const char *id) {
    if (is_default_id(id)) return g_strdup("personal");
    return g_strdup(id);
}
