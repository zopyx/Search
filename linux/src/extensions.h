// Lightweight Chrome-style extension support for the Linux port.
//
// WebKitGTK 2.54 has a WebExtension API (WebKitWebExtension), but the local
// build has ENABLE_WK_WEB_EXTENSIONS=OFF, so webkit_web_extension_new()
// returns NULL and there is no public API to attach an extension to a
// WebKitWebView anyway. This module therefore implements a deliberately
// small loader of its own: manifest.json parsing, an installed-extension
// registry, Chrome match patterns, content-script assembly (injected by the
// UI through WebKitUserScript), a chrome.* shim backed by native message
// handlers (data/extension-shim.js), a ServiceWorkerGlobalScope-style
// background context, persistent storage, CRX2/CRX3 container parsing with
// cryptographic RSA/ECDSA signature verification (nettle) and one-shot native
// messaging.
//
// Plain GLib/GIO, no GTK or WebKit, so everything except the tiny DOM/UI
// glue is unit tested headless.
#ifndef SEARCH_EXTENSIONS_H
#define SEARCH_EXTENSIONS_H

#include <glib.h>

typedef struct {
    GPtrArray *matches;  // char* Chrome match patterns
    GPtrArray *js;       // char* relative script paths
    GPtrArray *css;      // char* relative stylesheet paths
    char *run_at;        // "document_start", "document_end" or "document_idle"
    char *world;         // "ISOLATED" (default) or "MAIN"
    gboolean all_frames;
} ExtContentScript;

typedef struct {
    char *id;            // 32 chars a-p (Chrome extension id shape)
    char *path;          // canonical absolute directory containing manifest.json
    char *name;
    char *short_name;
    char *version;
    char *description;
    int manifest_version; // 2 or 3
    gboolean enabled;
    GPtrArray *permissions;      // char*
    GPtrArray *host_permissions; // char* (Chrome match patterns)
    GPtrArray *content_scripts;  // ExtContentScript*
    char *popup;                 // relative path or NULL
    char *options_page;          // relative path or NULL
    char *action_title;          // default_title or NULL
    char *background_worker;     // service_worker path or NULL
    GPtrArray *background_scripts; // char* (MV2 background.scripts)
    gboolean background_module;  // background.type == "module"
    GHashTable *messages;        // lowercase i18n key -> message (owned)
    char *manifest_json;         // raw manifest.json text (for runtime.getManifest)
    gboolean from_crx;
    char *crx_note;              // explanation shown in the UI for CRX installs
    char *crx_id;                // crx id used for key-derived identity
} Extension;

void extension_free(Extension *extension);

// Parse <dir>/manifest.json. Fails on missing/invalid JSON, missing name,
// unsupported manifest_version, bad content_scripts and unsafe relative file
// paths ("..", absolute paths, backslashes). Sets extension->id from the
// canonical directory path (Chrome's unpacked id rule: SHA-256 of the path,
// first 16 bytes, a-p).
gboolean extension_manifest_parse(const char *dir, Extension **out, GError **error);

// JSON-quoted string literal ("..." with escapes), owned by the caller.
char *extensions_json_quote(const char *text);

// Chrome ids: each nibble of 16 bytes becomes 'a' + nibble.
char *extension_id_encode_bytes(const guint8 *bytes, gsize len);
char *extension_id_for_path(const char *path);
// Override the id (used for CRX installs keyed by the CRX public key).
void extension_set_id(Extension *extension, const char *id);

// Match patterns.
gboolean extensions_match_pattern(const char *pattern, const char *url);
gboolean extension_matches_url(const Extension *extension, const char *url);
// Patterns converted to WebKitUserScript allow-list syntax ("<all_urls>"
// expands to "*://*/*" and "file:///*").
char **extension_content_script_allow_list(const ExtContentScript *script);

// Human-readable permission list for the install dialog.
char *extension_permission_summary(const Extension *extension);

// JS/CSS assembly for a content script. The returned source is a wrapper
// "(function(chrome){...}).call(window, <shim factory>)" so every extension's
// script sees its own chrome.* object (id, getURL, storage) even when several
// extensions run on one page; the script files follow, CSS files are inserted
// as an extra <style> element. NULL with no error when the entry has neither
// js nor css.
char *extension_content_script_source(const Extension *extension, const ExtContentScript *script,
                                      GError **error);
// JS expression evaluating to the extension's chrome.* shim object (it also
// installs window.chrome when no shim is there yet).
char *extensions_chrome_shim_js(const Extension *extension);
// Same, without installing a global: the returned expression evaluates to the
// chrome.* shim object (used for chrome.scripting.executeScript isolated-like
// injection).
char *extensions_content_shim_js(const Extension *extension);
// Same, plus the ServiceWorkerGlobalScope shim (self.addEventListener for
// install/activate/message/fetch/alarm, registration, clients, skipWaiting,
// importScripts) used by the hidden background WebView.
char *extensions_service_worker_shim_js(const Extension *extension);
// HTML bootstrap for the background context: loads background.service_worker
// (or the MV2 background.scripts, in order) from chrome-extension://<id>/.
// NULL when the extension has no background.
char *extensions_background_html(const Extension *extension);
// Read a file inside the extension folder (same path rules as content_script
// assembly). Used for chrome.scripting.executeScript/insertCSS.
gboolean extension_read_file(const Extension *extension, const char *rel_path, char **out,
                             GError **error);

// Persistent chrome.storage.local backing store (keyfile with hex-encoded keys
// and base64 JSON values, one group per extension id).
typedef struct ExtensionStorage ExtensionStorage;
ExtensionStorage *extension_storage_open(const char *path);
void extension_storage_free(ExtensionStorage *storage);
char *extension_storage_get(ExtensionStorage *storage, const char *ext_id, const char *key);
gboolean extension_storage_set(ExtensionStorage *storage, const char *ext_id, const char *key,
                               const char *json);
gboolean extension_storage_remove(ExtensionStorage *storage, const char *ext_id, const char *key);
gboolean extension_storage_clear(ExtensionStorage *storage, const char *ext_id);
gboolean extension_storage_save(ExtensionStorage *storage, GError **error);
char **extension_storage_keys(ExtensionStorage *storage, const char *ext_id);

// Installed extensions registry (extensions.ini in the profile config dir).
typedef struct ExtensionsStore ExtensionsStore;
ExtensionsStore *extensions_store_open(const char *registry_path);
void extensions_store_free(ExtensionsStore *store);
guint extensions_store_count(const ExtensionsStore *store);
Extension *extensions_store_at(const ExtensionsStore *store, guint index);
Extension *extensions_store_find(const ExtensionsStore *store, const char *id);
// Takes ownership of extension on success and failure. Replaces an entry
// with the same id. Saves the registry.
gboolean extensions_store_add(ExtensionsStore *store, Extension *extension, GError **error);
gboolean extensions_store_remove(ExtensionsStore *store, const char *id);
gboolean extensions_store_set_enabled(ExtensionsStore *store, const char *id, gboolean enabled);
gboolean extensions_store_reload(ExtensionsStore *store, const char *id, GError **error);
gboolean extensions_store_save(ExtensionsStore *store, GError **error);

// CRX2/CRX3 container parsing and signature verification. Writes the ZIP
// payload to zip_out_path and reports the payload SHA-256, the key-derived
// crx id and whether a proof's public key hashes to that id. CRX3 proofs are
// verified cryptographically (RSA PKCS#1 v1.5 SHA-256 or ECDSA P-256 SHA-256
// over "CRX3 SignedData\0" || le32(len) || signed_header_data || zip); CRX2
// (legacy) is verified with RSA PKCS#1 v1.5 over the ZIP payload (SHA-256,
// falling back to SHA-1 for old packages). crx_unwrap rejects a package whose
// signature does not verify.
typedef struct {
    guint32 version;
    guint proof_count;
    gboolean key_matches_id;
    gboolean signature_verified;
    char *signature_algorithm; // "sha256_with_rsa", "sha256_with_ecdsa", "rsa_sha256", "rsa_sha1"
    char *crx_id;
    char *payload_sha256;
} CrxInfo;

gboolean crx_unwrap(const char *crx_path, const char *zip_out_path, CrxInfo **info, GError **error);
void crx_info_free(CrxInfo *info);

// Native messaging framing: 4-byte little-endian length then UTF-8 JSON.
guint8 *extensions_native_frame_encode(const char *json, gsize *out_len);
char *extensions_native_frame_decode(const guint8 *data, gsize len, gsize *consumed);
// Host manifest lookup under <hosts_dir>/<host>.json. Validates the host
// name, "type": "stdio", an absolute path and allowed_origins containing
// "chrome-extension://<ext_id>/". Returns the host executable path.
char *extensions_native_host_path(const char *hosts_dir, const char *host_name, const char *ext_id,
                                  GError **error);
// One-shot sendNativeMessage: spawns the host, writes one framed request,
// closes stdin and reads one framed reply.
char *extensions_native_send(const char *hosts_dir, const char *ext_id, const char *host_name,
                             const char *message_json, GError **error);

#endif
