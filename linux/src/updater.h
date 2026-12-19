// Linux update checks against GitHub Releases (zopyx/Search, tags linux-v*).
// Policy: release channel (stable or beta) and an optional pinned target
// version; the release list is selected on the client instead of trusting
// GitHub's "latest" endpoint. Verification: the release's .sha256 asset is
// signed with Ed25519 by the Search release key (signature asset
// "<checksum>.sig"), the signature is checked against the key embedded here,
// then the tarball is checked against the signed SHA-256. Installation:
// verified tarballs can be installed into a user-local directory (safe TAR
// extraction, atomic "current" switch) and started with Relaunch; nothing is
// installed or restarted silently.
#ifndef SEARCH_UPDATER_H
#define SEARCH_UPDATER_H

#include <glib.h>

#define SEARCH_LINUX_VERSION "0.01.1"
#define UPDATER_LATEST_API_URL "https://api.github.com/repos/zopyx/Search/releases/latest"
#define UPDATER_RELEASES_API_URL "https://api.github.com/repos/zopyx/Search/releases?per_page=30"
#define UPDATER_RELEASES_URL "https://github.com/zopyx/Search/releases"

// Ed25519 public key (32 bytes, hex) of the Search for Linux release signing
// key. .github/workflows/linux-release.yml signs the .sha256 asset with the
// private half (GitHub secret SEARCH_LINUX_SIGNING_KEY). The matching private
// key is kept out of the repository; see docs/linux-updates.md.
#define UPDATER_SIGNING_PUBKEY_HEX \
    "63c791ee3709ef0a8acb8e7a4758e49ed243f3cd9a4a1988179a851e0f034fd0"

typedef enum {
    UPDATE_CHANNEL_STABLE, // releases without a prerelease flag/suffix (default)
    UPDATE_CHANNEL_BETA,   // prereleases included
} UpdateChannel;

const char *updater_channel_name(UpdateChannel channel);
UpdateChannel updater_channel_from_name(const char *name);
const char *updater_signing_pubkey_hex(void);

// Which releases may be offered: channel and an optional exact target version
// (NULL or "" = newest release of the channel).
typedef struct {
    UpdateChannel channel;
    const char *target_version;
} UpdatePolicy;

const char *updater_version(void);

typedef struct {
    char *tag_name;       // "linux-v0.0.2"
    char *version;        // "0.0.2" (the linux-v prefix removed)
    char *name;           // release title
    char *release_url;    // GitHub release page (html_url)
    char *notes;          // release body
    gboolean prerelease;  // GitHub prerelease flag
    gboolean draft;       // GitHub draft flag
    char *asset_name;     // x86_64 tar.gz name, may be NULL
    char *asset_url;      // browser_download_url for asset_name
    char *checksum_name;  // matching .sha256 asset name, may be NULL
    char *checksum_url;   // browser_download_url for checksum_name
    char *signature_name; // detached Ed25519 signature of the checksum, may be NULL
    char *signature_url;  // browser_download_url for signature_name
    guint64 asset_size;
} UpdateRelease;

void updater_release_free(UpdateRelease *release);

// Semver-ish comparison: major.minor.patch, optional leading "v", optional
// prerelease and build metadata. Returns <0, 0 or >0.
int updater_version_compare(const char *a, const char *b);
gboolean updater_version_is_newer(const char *candidate, const char *current);
gboolean updater_version_is_valid(const char *version);
gboolean updater_version_is_prerelease(const char *version);
// "linux-v1.2.3" -> newly allocated "1.2.3"; NULL for other tags/bad versions.
char *updater_version_from_tag(const char *tag);
// "search-linux-1.2.3-x86_64.tar.gz" -> newly allocated "1.2.3"; NULL otherwise.
char *updater_version_from_asset(const char *asset_name);

// Parses a single GitHub release JSON object. Returns NULL for invalid JSON or
// a release tag that is not linux-v<version>.
UpdateRelease *updater_release_parse(const char *json, gsize len);
// Parses a GitHub release list (JSON array of release objects, or a single
// object). Non-Linux tags are skipped. NULL for malformed JSON.
GPtrArray *updater_release_list_parse(const char *json, gsize len);
void updater_release_list_free(GPtrArray *list);
// Picks the release to offer for `policy`: skips drafts, filters by channel
// (stable excludes prereleases), honours an exact policy->target_version, and
// ignores releases that are not newer than current_version. Sets *error only
// for malformed input; returns NULL with *error untouched when nothing is
// eligible.
UpdateRelease *updater_select_release(const char *json, gsize len,
                                      const UpdatePolicy *policy,
                                      const char *current_version, char **error);

// SHA-256 helpers. The checksum file is "hex  filename"; parse returns a
// lowercase 64-character hex string or NULL.
char *updater_checksum_parse(const char *text);
char *updater_sha256_hex(const void *data, gsize len);
gboolean updater_sha256_matches(const void *data, gsize len, const char *expected_hex);

// Detached Ed25519 (RFC 8032) signature helpers. `signature_text` is the
// base64 text of the 64-byte signature (trailing whitespace allowed);
// `pubkey_hex` is 64 hex characters. Returns FALSE for a bad key, malformed
// signature or a signature that does not verify.
gboolean updater_signature_verify(const char *pubkey_hex, const void *message,
                                  gsize message_len, const char *signature_text);
gboolean updater_signature_file_verify(const char *pubkey_hex, const void *message,
                                       gsize message_len, const char *signature_path);

// User-local installation: $XDG_DATA_HOME/search-linux/installed.
char *updater_default_install_root(void);
// Extracts the verified release tarball (TAR or .tar.gz, one top-level
// folder with search.bin and search) into root/versions/<version>, switches
// root/current to it atomically and refreshes root/bin/search. Keeps the
// previous version for rollback. Returns the launcher path in
// *installed_launcher when not NULL.
gboolean updater_install_tarball(const char *tarball_path, const char *version,
                                 const char *install_root, char **installed_launcher,
                                 GError **error);

typedef struct UpdateClient UpdateClient;
// Ownership of `release` passes to the callback; `error` is NULL on success.
// A successful check with nothing to offer reports release NULL, error NULL.
typedef void (*UpdateCheckCallback)(UpdateRelease *release, const char *error, gpointer data);
// `path` is the saved tarball on success, `error` is NULL on success.
typedef void (*UpdateDownloadCallback)(const char *path, const char *error, gpointer data);

UpdateClient *update_client_new(void);
void update_client_free(UpdateClient *client);
void update_client_set_allow_http_loopback(UpdateClient *client, gboolean allow);
void update_client_set_proxy(UpdateClient *client, const char *proxy);
void update_client_cancel(UpdateClient *client);
// Signature policy: on by default. With it on, a download requires a .sig
// asset that verifies against the release key (or the key set for tests);
// off accepts an unsigned checksum (SHA-256 only).
void update_client_set_require_signature(UpdateClient *client, gboolean require);
gboolean update_client_get_require_signature(const UpdateClient *client);
void update_client_set_signing_key_hex(UpdateClient *client, const char *pubkey_hex);

// Async GET of the release list + policy selection (with Accept/User-Agent).
void update_client_check(UpdateClient *client, const char *api_url,
                         UpdateCheckCallback callback, gpointer data);
void update_client_check_policy(UpdateClient *client, const char *api_url,
                                const UpdatePolicy *policy, const char *current_version,
                                UpdateCheckCallback callback, gpointer data);

// Async fetch of the release's .sha256 asset, its signature (when the
// signature policy is on), and the x86_64 tarball into dest_dir. Saves the
// tarball only when the signature and SHA-256 are valid; reports the path.
void update_client_download(UpdateClient *client, const UpdateRelease *release,
                            const char *dest_dir, UpdateDownloadCallback callback, gpointer data);

#endif
