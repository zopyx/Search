// Linux update checks against GitHub Releases (zopyx/Search, tags linux-v*).
// No automatic installation: a check only reports a newer release and the
// x86_64 tarball/checksum URLs; a download is opt-in and verified with SHA-256.
#ifndef SEARCH_UPDATER_H
#define SEARCH_UPDATER_H

#include <glib.h>

#define SEARCH_LINUX_VERSION "0.01.1"
#define UPDATER_LATEST_API_URL "https://api.github.com/repos/zopyx/Search/releases/latest"
#define UPDATER_RELEASES_URL "https://github.com/zopyx/Search/releases"

const char *updater_version(void);

typedef struct {
    char *tag_name;       // "linux-v0.0.2"
    char *version;        // "0.0.2" (the linux-v prefix removed)
    char *name;           // release title
    char *release_url;    // GitHub release page (html_url)
    char *notes;          // release body
    char *asset_name;     // x86_64 tar.gz name, may be NULL
    char *asset_url;      // browser_download_url for asset_name
    char *checksum_name;  // matching .sha256 asset name, may be NULL
    char *checksum_url;   // browser_download_url for checksum_name
    guint64 asset_size;
} UpdateRelease;

void updater_release_free(UpdateRelease *release);

// Semver-ish comparison: major.minor.patch, optional leading "v", optional
// prerelease and build metadata. Returns <0, 0 or >0.
int updater_version_compare(const char *a, const char *b);
gboolean updater_version_is_newer(const char *candidate, const char *current);
// "linux-v1.2.3" -> newly allocated "1.2.3"; NULL for other tags/bad versions.
char *updater_version_from_tag(const char *tag);

// Parses a GitHub "latest release" JSON document. Returns NULL for invalid
// JSON or a release tag that is not linux-v<version>.
UpdateRelease *updater_release_parse(const char *json, gsize len);

// SHA-256 helpers. The checksum file is "hex  filename"; parse returns a
// lowercase 64-character hex string or NULL.
char *updater_checksum_parse(const char *text);
char *updater_sha256_hex(const void *data, gsize len);
gboolean updater_sha256_matches(const void *data, gsize len, const char *expected_hex);

typedef struct UpdateClient UpdateClient;
// Ownership of `release` passes to the callback; `error` is NULL on success.
typedef void (*UpdateCheckCallback)(UpdateRelease *release, const char *error, gpointer data);
// `path` is the saved tarball on success, `error` is NULL on success.
typedef void (*UpdateDownloadCallback)(const char *path, const char *error, gpointer data);

UpdateClient *update_client_new(void);
void update_client_free(UpdateClient *client);
void update_client_set_allow_http_loopback(UpdateClient *client, gboolean allow);
void update_client_set_proxy(UpdateClient *client, const char *proxy);
void update_client_cancel(UpdateClient *client);

// Async GET + parse of the release JSON (with Accept/User-Agent headers).
void update_client_check(UpdateClient *client, const char *api_url,
                         UpdateCheckCallback callback, gpointer data);

// Async fetch of the release's .sha256 asset and x86_64 tarball into dest_dir.
// Saves the tarball only when its SHA-256 matches; reports the saved path.
void update_client_download(UpdateClient *client, const UpdateRelease *release,
                            const char *dest_dir, UpdateDownloadCallback callback, gpointer data);

#endif
