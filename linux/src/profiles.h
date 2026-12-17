// Profiles: separate sets of settings, bookmarks, history, session and saved
// logins in one Search process. "Personal" keeps the legacy directories
// (~/.config/search-linux and ~/.local/share/search-linux); every other
// profile lives under profiles/<id>/ beneath them.
#ifndef SEARCH_PROFILES_H
#define SEARCH_PROFILES_H

#include <glib.h>

#define PROFILE_DEFAULT_ID "personal"

typedef struct {
    char *id;
    char *name;
} Profile;

typedef struct {
    GPtrArray *list;   // Profile*, in menu order
    char *active;      // id of the last active profile
    char *config_root; // ~/.config/search-linux
    char *data_root;   // ~/.local/share/search-linux
} Profiles;

// Opens (or creates the in-memory default of) profiles.ini under config_root.
// Personal always exists, even when no file has been written yet.
Profiles *profiles_open(const char *config_root, const char *data_root);
void profiles_free(Profiles *profiles);

Profile *profiles_find(Profiles *profiles, const char *id);
// The profile with `id`, adding a stub when an old file mentions it.
Profile *profiles_ensure(Profiles *profiles, const char *id, const char *name);
// Adds a new profile with a unique id derived from the name. Returns it.
Profile *profiles_add(Profiles *profiles, const char *name);
gboolean profiles_rename(Profiles *profiles, const char *id, const char *name);
// Personal cannot be deleted. The caller removes the profile's data itself.
gboolean profiles_delete(Profiles *profiles, const char *id);
void profiles_set_active(Profiles *profiles, const char *id);
gboolean profiles_save(Profiles *profiles);

// Config and data directories for a profile (existing, or ready to create).
// Personal is the root itself, so its files stay where they always were.
char *profile_config_dir(const Profiles *profiles, const char *id);
char *profile_data_dir(const Profiles *profiles, const char *id);
char *profile_config_path(const Profiles *profiles, const char *id, const char *name);
char *profile_data_path(const Profiles *profiles, const char *id, const char *name);

// Keyring namespace: "personal" for the default profile, else the profile id.
// secrets.c turns this into the libsecret schema name.
char *profile_keyring_namespace(const char *id);

#endif
