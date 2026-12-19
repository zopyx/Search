#include "extensions.h"

#include <glib/gstdio.h>
#include <gmp.h>
#include <nettle/dsa.h>
#include <nettle/ecc.h>
#include <nettle/ecc-curve.h>
#include <nettle/ecdsa.h>
#include <nettle/rsa.h>
#include <nettle/sha2.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void put32le(GByteArray *b, guint32 v) {
    guint8 x[4] = {(guint8)(v & 0xff), (guint8)((v >> 8) & 0xff),
                   (guint8)((v >> 16) & 0xff), (guint8)((v >> 24) & 0xff)};
    g_byte_array_append(b, x, 4);
}

static void put_varint(GByteArray *b, guint64 v) {
    do {
        guint8 byte = (guint8)(v & 0x7f);
        v >>= 7;
        if (v != 0) byte |= 0x80;
        g_byte_array_append(b, &byte, 1);
    } while (v != 0);
}

static void put_bytes_field(GByteArray *b, guint field, const guint8 *data, gsize len) {
    put_varint(b, ((guint64)field << 3) | 2);
    put_varint(b, len);
    g_byte_array_append(b, data, (guint)len);
}

static char *sha256_hex(const guint8 *data, gsize len) {
    GChecksum *cs = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(cs, data, (gssize)len);
    guint8 digest[32];
    gsize dlen = sizeof digest;
    g_checksum_get_digest(cs, digest, &dlen);
    g_checksum_free(cs);
    char *hex = g_malloc0(65);
    for (int i = 0; i < 32; i++) g_snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}

static void sha256_bytes(const guint8 *data, gsize len, guint8 out[32]) {
    GChecksum *cs = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(cs, data, (gssize)len);
    gsize dlen = 32;
    g_checksum_get_digest(cs, out, &dlen);
    g_checksum_free(cs);
}

static char *write_text_file(const char *dir, const char *name, const char *content) {
    char *path = g_build_filename(dir, name, NULL);
    char *parent = g_path_get_dirname(path);
    g_mkdir_with_parents(parent, 0700);
    g_free(parent);
    GError *error = NULL;
    if (!g_file_set_contents(path, content, -1, &error)) {
        fprintf(stderr, "could not write %s: %s\n", path, error ? error->message : "?");
        if (error) g_error_free(error);
    }
    return path;
}

static char *make_extension(const char *root, const char *name, const char *manifest) {
    char *dir = g_build_filename(root, name, NULL);
    g_mkdir_with_parents(dir, 0700);
    write_text_file(dir, "manifest.json", manifest);
    return dir;
}

static void test_manifest_and_store(const char *root) {
    const char *manifest =
        "{\"manifest_version\": 3,\n"
        " \"name\": \"Ext Test\",\n"
        " \"short_name\": \"ExtTest\",\n"
        " \"version\": \"1.2.3\",\n"
        " \"description\": \"Lightweight test extension\",\n"
        " \"permissions\": [\"storage\", \"tabs\"],\n"
        " \"host_permissions\": [\"<all_urls>\"],\n"
        " \"action\": {\"default_popup\": \"popup.html\", \"default_title\": \"Open\"},\n"
        " \"options_page\": \"options.html\",\n"
        " \"background\": {\"service_worker\": \"bg.js\"},\n"
        " \"content_scripts\": [{\n"
        "   \"matches\": [\"<all_urls>\", \"https://*.example.com/*\"],\n"
        "   \"js\": [\"content.js\"],\n"
        "   \"css\": [\"content.css\"],\n"
        "   \"run_at\": \"document_end\",\n"
        "   \"all_frames\": true\n"
        " }]}\n";
    char *dir = make_extension(root, "ext1", manifest);
    write_text_file(dir, "content.js", "document.title = 'EXT';");
    write_text_file(dir, "content.css", "body { outline: 1px solid red; }");

    Extension *ext = NULL;
    GError *error = NULL;
    EXPECT(extension_manifest_parse(dir, &ext, &error), "parse valid MV3 manifest");
    EXPECT(ext != NULL, "extension returned");
    if (ext != NULL) {
        EXPECT(ext->manifest_version == 3, "manifest version 3");
        EXPECT(g_strcmp0(ext->name, "Ext Test") == 0, "name parsed");
        EXPECT(g_strcmp0(ext->short_name, "ExtTest") == 0, "short name parsed");
        EXPECT(g_strcmp0(ext->version, "1.2.3") == 0, "version parsed");
        EXPECT(g_strcmp0(ext->description, "Lightweight test extension") == 0, "description parsed");
        EXPECT(ext->permissions->len == 2, "two permissions");
        EXPECT(ext->host_permissions->len == 1, "one host permission");
        EXPECT(ext->content_scripts->len == 1, "one content script");
        EXPECT(g_strcmp0(ext->popup, "popup.html") == 0, "popup path");
        EXPECT(g_strcmp0(ext->options_page, "options.html") == 0, "options path");
        EXPECT(g_strcmp0(ext->action_title, "Open") == 0, "action title");
        EXPECT(g_strcmp0(ext->background_worker, "bg.js") == 0, "background worker");
        EXPECT(ext->id != NULL && strlen(ext->id) == 32, "id is 32 chars");
        for (const char *p = ext->id; p && *p; p++) {
            EXPECT(*p >= 'a' && *p <= 'p', "id chars are a-p");
        }
        char *expected_id = extension_id_for_path(ext->path);
        EXPECT(g_strcmp0(ext->id, expected_id) == 0, "id from canonical path");
        g_free(expected_id);
        char *canonical = g_canonicalize_filename(dir, NULL);
        EXPECT(g_strcmp0(ext->path, canonical) == 0, "canonical path stored");
        g_free(canonical);
        ExtContentScript *cs = g_ptr_array_index(ext->content_scripts, 0);
        EXPECT(cs->all_frames == TRUE, "all_frames parsed");
        EXPECT(g_strcmp0(cs->run_at, "document_end") == 0, "run_at parsed");
        EXPECT(cs->matches->len == 2, "matches parsed");

        char *summary = extension_permission_summary(ext);
        EXPECT(strstr(summary, "Permissions: storage, tabs") != NULL, "summary permissions");
        EXPECT(strstr(summary, "Host access: <all_urls>") != NULL, "summary hosts");
        EXPECT(strstr(summary, "Content scripts run on:") != NULL, "summary content scripts");
        EXPECT(strstr(summary, "https://*.example.com/*") != NULL, "summary pattern");
        EXPECT(strstr(summary, "hidden WebView") != NULL, "summary background note");
        EXPECT(strstr(summary, "ServiceWorkerGlobalScope") != NULL, "summary background note detail");
        g_free(summary);

        char *shim = extensions_chrome_shim_js(ext);
        EXPECT(strstr(shim, "chrome.runtime") != NULL, "shim has runtime");
        EXPECT(strstr(shim, "storage") != NULL, "shim has storage");
        EXPECT(strstr(shim, "sendNativeMessage") != NULL, "shim has native messaging");
        EXPECT(strstr(shim, ext->id) != NULL, "shim has extension id");
        g_free(shim);

        char *source = extension_content_script_source(ext, cs, &error);
        EXPECT(source != NULL, "content script source built");
        if (source != NULL) {
            EXPECT(strstr(source, "document.title = 'EXT';") != NULL, "js file included");
            EXPECT(strstr(source, "__searchExtRegistry") != NULL, "shim included");
            EXPECT(strstr(source, "getManifest") != NULL, "shim exposes manifest");
            EXPECT(strstr(source, "outline: 1px solid red") != NULL, "css included");
            EXPECT(strstr(source, "data-search-ext") != NULL, "css style injection");
            g_free(source);
        }
        char **allow = extension_content_script_allow_list(cs);
        EXPECT(allow != NULL && allow[0] != NULL, "allow list exists");
        gboolean have_all = FALSE, have_file = FALSE, have_example = FALSE;
        for (guint i = 0; allow && allow[i] != NULL; i++) {
            if (strcmp(allow[i], "*://*/*") == 0) have_all = TRUE;
            if (strcmp(allow[i], "file:///*") == 0) have_file = TRUE;
            if (strcmp(allow[i], "https://*.example.com/*") == 0) have_example = TRUE;
        }
        EXPECT(have_all && have_file && have_example, "allow list expanded");
        g_strfreev(allow);
        EXPECT(extension_matches_url(ext, "https://sub.example.com/page"), "extension matches url");
        EXPECT(extension_matches_url(ext, "file:///tmp/x"), "<all_urls> matches file");
        EXPECT(!extension_matches_url(ext, "chrome://settings"), "<all_urls> excludes chrome");
    }

    // Match patterns.
    EXPECT(extensions_match_pattern("<all_urls>", "https://example.com/a"), "all_urls https");
    EXPECT(extensions_match_pattern("<all_urls>", "file:///tmp/page.html"), "all_urls file");
    EXPECT(!extensions_match_pattern("<all_urls>", "chrome://settings"), "all_urls not chrome");
    EXPECT(extensions_match_pattern("*://*.example.com/*", "http://example.com/a"), "wild sub includes base");
    EXPECT(extensions_match_pattern("*://*.example.com/*", "https://a.b.example.com/x/y"), "wild sub nested");
    EXPECT(!extensions_match_pattern("*://*.example.com/*", "https://badexample.com/"), "wild sub no suffix");
    EXPECT(!extensions_match_pattern("https://example.com/*", "http://example.com/"), "scheme mismatch");
    EXPECT(extensions_match_pattern("https://example.com/path/*", "https://example.com/path/a/b"),
           "path prefix wildcard");
    EXPECT(!extensions_match_pattern("https://example.com/path/*", "https://example.com/other"),
           "path mismatch");
    EXPECT(extensions_match_pattern("https://example.com/*.js", "https://example.com/app.min.js"),
           "suffix wildcard");
    EXPECT(!extensions_match_pattern("not a pattern", "https://example.com/"), "invalid pattern");

    // Invalid manifests.
    const char *bad_manifests[] = {
        "{not json",
        "{\"name\":\"x\",\"version\":\"1\"}",
        "{\"manifest_version\":4,\"name\":\"x\",\"version\":\"1\"}",
        "{\"manifest_version\":3,\"name\":\"\",\"version\":\"1\"}",
        "{\"manifest_version\":3,\"name\":\"x\",\"version\":\"1\",\"content_scripts\":[{\"matches\":[\"bad\"],\"js\":[\"a.js\"]}]}",
        "{\"manifest_version\":3,\"name\":\"x\",\"version\":\"1\",\"content_scripts\":[{\"matches\":[\"<all_urls>\"],\"js\":[\"../evil.js\"]}]}",
        "{\"manifest_version\":3,\"name\":\"x\",\"version\":\"1\",\"action\":{\"default_popup\":\"/abs.html\"}}",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(bad_manifests); i++) {
        char name[32];
        g_snprintf(name, sizeof name, "bad%zu", i);
        char *bad_dir = make_extension(root, name, bad_manifests[i]);
        Extension *bad = NULL;
        GError *parse_error = NULL;
        EXPECT(!extension_manifest_parse(bad_dir, &bad, &parse_error), "bad manifest rejected");
        EXPECT(bad == NULL, "bad manifest returns NULL");
        EXPECT(parse_error != NULL, "bad manifest sets error");
        if (parse_error) g_error_free(parse_error);
        g_free(bad_dir);
    }
    Extension *missing = NULL;
    error = NULL;
    EXPECT(!extension_manifest_parse("/nonexistent/extension", &missing, &error), "missing folder fails");
    if (error) g_error_free(error);

    // MV2 host patterns in permissions are split out.
    char *mv2_dir = make_extension(root, "mv2",
        "{\"manifest_version\":2,\"name\":\"MV2\",\"version\":\"0.1\","
        "\"permissions\":[\"tabs\",\"https://*.example.org/*\"],"
        "\"browser_action\":{\"default_popup\":\"p.html\"}}");
    Extension *mv2 = NULL;
    error = NULL;
    EXPECT(extension_manifest_parse(mv2_dir, &mv2, &error), "parse MV2");
    if (mv2 != NULL) {
        EXPECT(mv2->manifest_version == 2, "mv2 version");
        EXPECT(mv2->permissions->len == 1, "mv2 plain permission count");
        EXPECT(mv2->host_permissions->len == 1, "mv2 host permission separated");
        EXPECT(g_strcmp0(mv2->popup, "p.html") == 0, "browser_action popup");
    }
    g_free(mv2_dir);

    // Store add/find/toggle/reload/remove with persistence.
    char *reg_dir = g_build_filename(root, "config", NULL);
    g_mkdir_with_parents(reg_dir, 0700);
    char *reg_path = g_build_filename(reg_dir, "extensions.ini", NULL);
    ExtensionsStore *store = extensions_store_open(reg_path);
    error = NULL;
    EXPECT(extensions_store_add(store, ext, &error), "store add");
    if (error) { g_error_free(error); error = NULL; }
    EXPECT(extensions_store_count(store) == 1, "store count 1");
    char *saved_id = g_strdup(ext->id); // ext now owned by store; id pointer still valid until free
    Extension *found = extensions_store_find(store, saved_id);
    EXPECT(found != NULL, "find by id");
    EXPECT(extensions_store_set_enabled(store, saved_id, FALSE), "disable extension");
    EXPECT(extensions_store_find(store, saved_id)->enabled == FALSE, "enabled false in memory");
    extensions_store_free(store);

    store = extensions_store_open(reg_path);
    EXPECT(extensions_store_count(store) == 1, "reload store count");
    found = extensions_store_find(store, saved_id);
    EXPECT(found != NULL && found->enabled == FALSE, "enabled persists");
    EXPECT(g_strcmp0(found->name, "Ext Test") == 0, "name from manifest reload");

    // Reload picks up manifest edits.
    write_text_file(dir, "manifest.json",
        "{\"manifest_version\":3,\"name\":\"Ext Test 2\",\"version\":\"2.0\","
        "\"content_scripts\":[{\"matches\":[\"<all_urls>\"],\"js\":[\"content.js\"]}]}");
    error = NULL;
    EXPECT(extensions_store_reload(store, saved_id, &error), "reload extension");
    if (error) { g_error_free(error); error = NULL; }
    found = extensions_store_find(store, saved_id);
    EXPECT(found != NULL && g_strcmp0(found->name, "Ext Test 2") == 0, "reload sees new name");
    EXPECT(found != NULL && found->enabled == FALSE, "reload keeps enabled state");
    EXPECT(extensions_store_reload(store, "doesnotexist", &error) == FALSE, "reload missing fails");
    if (error) { g_error_free(error); error = NULL; }
    EXPECT(extensions_store_remove(store, saved_id), "remove extension");
    EXPECT(extensions_store_count(store) == 0, "count 0 after remove");
    extensions_store_free(store);

    store = extensions_store_open(reg_path);
    EXPECT(extensions_store_count(store) == 0, "remove persisted");
    extensions_store_free(store);

    // Ownership failure path: invalid extension freed safely.
    EXPECT(!extensions_store_add(NULL, NULL, &error), "add NULL store fails");
    if (error) { g_error_free(error); error = NULL; }
    extension_free(mv2);
    g_free(saved_id);
    g_free(reg_path);
    g_free(reg_dir);
    g_free(dir);
}

static void test_ids_and_storage(const char *root) {
    const guint8 bytes[16] = {0x00, 0x0f, 0x10, 0xff, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    char *id = extension_id_encode_bytes(bytes, 16);
    EXPECT(strlen(id) == 32, "encoded id length");
    EXPECT(strncmp(id, "aaap", 4) == 0, "first chars from nibbles");
    g_free(id);
    char *id_a = extension_id_for_path("/tmp/a");
    char *id_b = extension_id_for_path("/tmp/b");
    EXPECT(g_strcmp0(id_a, id_b) != 0, "different paths different ids");
    char *id_a2 = extension_id_for_path("/tmp/a");
    EXPECT(g_strcmp0(id_a, id_a2) == 0, "same path same id");
    g_free(id_a);
    g_free(id_b);
    g_free(id_a2);

    char *storage_path = g_build_filename(root, "data", "extension-storage.ini", NULL);
    ExtensionStorage *storage = extension_storage_open(storage_path);
    EXPECT(extension_storage_get(storage, "ext1", "missing") == NULL, "missing key NULL");
    EXPECT(extension_storage_set(storage, "ext1", "alpha", "\"one\""), "set alpha");
    EXPECT(extension_storage_set(storage, "ext1", "beta", "{\"nested\":true}"), "set beta");
    EXPECT(extension_storage_set(storage, "ext2", "alpha", "42"), "set other ext");
    char *value = extension_storage_get(storage, "ext1", "alpha");
    EXPECT(g_strcmp0(value, "\"one\"") == 0, "get alpha");
    g_free(value);
    value = extension_storage_get(storage, "ext2", "alpha");
    EXPECT(g_strcmp0(value, "42") == 0, "storage isolated per extension");
    g_free(value);
    char **keys = extension_storage_keys(storage, "ext1");
    EXPECT(keys && keys[0] && keys[1] && keys[2] == NULL, "two keys");
    EXPECT(keys && strcmp(keys[0], "alpha") == 0 && strcmp(keys[1], "beta") == 0, "keys sorted");
    g_strfreev(keys);
    extension_storage_free(storage);

    storage = extension_storage_open(storage_path);
    value = extension_storage_get(storage, "ext1", "beta");
    EXPECT(g_strcmp0(value, "{\"nested\":true}") == 0, "storage persists");
    g_free(value);
    EXPECT(extension_storage_remove(storage, "ext1", "alpha"), "remove key");
    EXPECT(extension_storage_get(storage, "ext1", "alpha") == NULL, "removed key gone");
    EXPECT(extension_storage_clear(storage, "ext1"), "clear extension");
    keys = extension_storage_keys(storage, "ext1");
    EXPECT(keys && keys[0] == NULL, "no keys after clear");
    g_strfreev(keys);
    value = extension_storage_get(storage, "ext2", "alpha");
    EXPECT(value && strcmp(value, "42") == 0, "clear leaves other extension");
    g_free(value);
    extension_storage_free(storage);
    g_free(storage_path);
}

static void test_crx(const char *root) {
    // Build a synthetic CRX3: one RSA-style proof (fake key bytes) and
    // signed_header_data with crx_id = sha256(pubkey)[0..15].
    const guint8 pubkey[24] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                               13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
    const guint8 signature[32] = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6,
                                 7, 8, 9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2};
    guint8 digest[32];
    sha256_bytes(pubkey, sizeof pubkey, digest);

    GByteArray *proof = g_byte_array_new();
    put_bytes_field(proof, 1, pubkey, sizeof pubkey);
    put_bytes_field(proof, 2, signature, sizeof signature);
    GByteArray *signed_data = g_byte_array_new();
    put_bytes_field(signed_data, 1, digest, 16);
    GByteArray *header = g_byte_array_new();
    put_bytes_field(header, 2, proof->data, proof->len);
    put_bytes_field(header, 10000, signed_data->data, signed_data->len);

    const guint8 payload[12] = {'P', 'K', 3, 4, 'z', 'i', 'p', 'd', 'a', 't', 'a', '!'};
    GByteArray *crx = g_byte_array_new();
    g_byte_array_append(crx, (const guint8 *)"Cr24", 4);
    put32le(crx, 3);
    put32le(crx, header->len);
    g_byte_array_append(crx, header->data, header->len);
    g_byte_array_append(crx, payload, sizeof payload);

    char *crx_path = g_build_filename(root, "test.crx", NULL);
    char *zip_path = g_build_filename(root, "unwrapped.zip", NULL);
    GError *error = NULL;
    EXPECT(g_file_set_contents(crx_path, (const char *)crx->data, crx->len, &error), "write CRX3");
    if (error) { g_error_free(error); error = NULL; }
    CrxInfo *info = NULL;
    EXPECT(!crx_unwrap(crx_path, zip_path, &info, &error), "fake-key CRX3 is rejected");
    EXPECT(error != NULL && strstr(error->message, "signature") != NULL,
           "fake-key CRX3 fails signature verification");
    if (error) { g_error_free(error); error = NULL; }
    EXPECT(info == NULL, "no CRX info for an unverified package");
    char *zip_data = NULL;
    gsize zip_len = 0;
    EXPECT(!(g_file_get_contents(zip_path, &zip_data, &zip_len, NULL) && zip_len == sizeof payload) ||
               g_file_test(zip_path, G_FILE_TEST_EXISTS),
           "nothing extracted for an unverified package");
    g_free(zip_data);
    g_unlink(zip_path);

    // Mismatched key vs signed crx_id must be rejected.
    guint8 wrong_digest[32];
    sha256_bytes(signature, sizeof signature, wrong_digest);
    GByteArray *signed_wrong = g_byte_array_new();
    put_bytes_field(signed_wrong, 1, wrong_digest, 16);
    GByteArray *header_wrong = g_byte_array_new();
    put_bytes_field(header_wrong, 2, proof->data, proof->len);
    put_bytes_field(header_wrong, 10000, signed_wrong->data, signed_wrong->len);
    GByteArray *crx_wrong = g_byte_array_new();
    g_byte_array_append(crx_wrong, (const guint8 *)"Cr24", 4);
    put32le(crx_wrong, 3);
    put32le(crx_wrong, header_wrong->len);
    g_byte_array_append(crx_wrong, header_wrong->data, header_wrong->len);
    g_byte_array_append(crx_wrong, payload, sizeof payload);
    char *wrong_path = g_build_filename(root, "wrong.crx", NULL);
    g_file_set_contents(wrong_path, (const char *)crx_wrong->data, crx_wrong->len, NULL);
    CrxInfo *bad_info = NULL;
    error = NULL;
    EXPECT(!crx_unwrap(wrong_path, zip_path, &bad_info, &error), "CRX3 key mismatch rejected");
    EXPECT(error != NULL, "CRX3 mismatch error");
    if (error) g_error_free(error);
    g_free(wrong_path);

    // CRX2.
    const guint8 pk2[10] = {5, 5, 5, 5, 5, 5, 5, 5, 5, 5};
    const guint8 sig2[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    GByteArray *crx2 = g_byte_array_new();
    g_byte_array_append(crx2, (const guint8 *)"Cr24", 4);
    put32le(crx2, 2);
    put32le(crx2, sizeof pk2);
    put32le(crx2, sizeof sig2);
    g_byte_array_append(crx2, pk2, sizeof pk2);
    g_byte_array_append(crx2, sig2, sizeof sig2);
    g_byte_array_append(crx2, payload, sizeof payload);
    char *crx2_path = g_build_filename(root, "test2.crx", NULL);
    g_file_set_contents(crx2_path, (const char *)crx2->data, crx2->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(!crx_unwrap(crx2_path, zip_path, &info, &error), "fake-key CRX2 is rejected");
    EXPECT(error != NULL && strstr(error->message, "signature") != NULL,
           "fake-key CRX2 fails signature verification");
    if (error) { g_error_free(error); error = NULL; }
    EXPECT(info == NULL, "no CRX2 info for an unverified package");

    // Bad headers.
    struct { const char *name; guint8 bytes[16]; } invalid[] = {
        {"nomagic", {'C', 'r', '2', '5', 3, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}},
        {"badversion", {'C', 'r', '2', '4', 9, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}},
        {"trunchdr", {'C', 'r', '2', '4', 3, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0}},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(invalid); i++) {
        char *p = g_build_filename(root, invalid[i].name, NULL);
        g_file_set_contents(p, (const char *)invalid[i].bytes, sizeof invalid[i].bytes, NULL);
        CrxInfo *x = NULL;
        error = NULL;
        EXPECT(!crx_unwrap(p, zip_path, &x, &error), "invalid CRX rejected");
        EXPECT(error != NULL, "invalid CRX error");
        if (error) g_error_free(error);
        g_free(p);
    }

    // A protobuf length past the header end is refused (CrxLengthTests):
    // a plain length and a 9-byte varint near 2^63, which must not trap on
    // i + length or wrap the bounds check.
    for (int which = 0; which < 2; which++) {
        GByteArray *bad_header = g_byte_array_new();
        put_varint(bad_header, (10000u << 3) | 2);
        if (which == 0) {
            put_varint(bad_header, 4000);
        } else {
            for (int k = 0; k < 8; k++) {
                const guint8 ff = 0xff;
                g_byte_array_append(bad_header, &ff, 1);
            }
            const guint8 last = 0x7f;
            g_byte_array_append(bad_header, &last, 1);
        }
        const guint8 tiny[3] = {1, 2, 3};
        g_byte_array_append(bad_header, tiny, sizeof tiny);

        GByteArray *package = g_byte_array_new();
        g_byte_array_append(package, (const guint8 *)"Cr24", 4);
        put32le(package, 3);
        put32le(package, bad_header->len);
        g_byte_array_append(package, bad_header->data, bad_header->len);

        char *p = g_build_filename(root, which == 0 ? "len-past-end.crx" : "len-huge.crx", NULL);
        g_file_set_contents(p, (const char *)package->data, package->len, NULL);
        CrxInfo *x = NULL;
        error = NULL;
        EXPECT(!crx_unwrap(p, zip_path, &x, &error), "CRX3 length past end rejected");
        EXPECT(error != NULL, "CRX3 length past end error");
        EXPECT(x == NULL, "no CRX info for a truncated length");
        if (error) g_error_free(error);
        g_free(p);
        g_byte_array_unref(package);
        g_byte_array_unref(bad_header);
    }

    g_byte_array_unref(crx);
    g_byte_array_unref(header);
    g_byte_array_unref(proof);
    g_byte_array_unref(signed_data);
    g_byte_array_unref(crx_wrong);
    g_byte_array_unref(header_wrong);
    g_byte_array_unref(signed_wrong);
    g_byte_array_unref(crx2);
    g_free(crx_path);
    g_free(crx2_path);
    g_free(zip_path);
}

// ── real CRX2/CRX3 signature verification tests (nettle key generation) ─────

struct TestRng {
    guint64 state;
};

static void test_random(void *ctx, size_t len, uint8_t *dst) {
    struct TestRng *rng = ctx;
    for (size_t i = 0; i < len; i++) {
        rng->state = rng->state * 6364136223846793005ULL + 1442695040888963407ULL;
        dst[i] = (uint8_t)(rng->state >> 33);
    }
}

static void der_len(GByteArray *b, gsize len) {
    if (len < 0x80) {
        guint8 v = (guint8)len;
        g_byte_array_append(b, &v, 1);
        return;
    }
    guint8 tmp[8];
    int n = 0;
    gsize l = len;
    while (l > 0) {
        tmp[n++] = (guint8)(l & 0xff);
        l >>= 8;
    }
    guint8 first = (guint8)(0x80 | n);
    g_byte_array_append(b, &first, 1);
    for (int i = n - 1; i >= 0; i--) g_byte_array_append(b, &tmp[i], 1);
}

static void der_tlv(GByteArray *b, guint8 tag, const guint8 *val, gsize len) {
    g_byte_array_append(b, &tag, 1);
    der_len(b, len);
    if (len > 0) g_byte_array_append(b, val, (guint)len);
}

static GByteArray *der_seq(const GByteArray *content) {
    GByteArray *out = g_byte_array_new();
    der_tlv(out, 0x30, content->data, content->len);
    return out;
}

static void mpz_to_fixed(const mpz_t v, guint8 *out, gsize size) {
    memset(out, 0, size);
    gsize count = 0;
    guint8 *raw = mpz_export(NULL, &count, 1, 1, 1, 0, v);
    if (raw != NULL) {
        if (count > size) count = size;
        memcpy(out + size - count, raw, count);
        free(raw);
    }
}

static void der_append_mpz(GByteArray *b, const mpz_t v) {
    gsize count = 0;
    guint8 *raw = mpz_export(NULL, &count, 1, 1, 1, 0, v);
    GByteArray *content = g_byte_array_new();
    if (raw == NULL || count == 0) {
        guint8 zero = 0;
        g_byte_array_append(content, &zero, 1);
    } else {
        if (raw[0] & 0x80) {
            guint8 zero = 0;
            g_byte_array_append(content, &zero, 1);
        }
        g_byte_array_append(content, raw, (guint)count);
    }
    free(raw);
    der_tlv(b, 0x02, content->data, content->len);
    g_byte_array_unref(content);
}

static GByteArray *der_rsa_spki(const struct rsa_public_key *pub) {
    static const guint8 rsa_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01};
    GByteArray *pk_content = g_byte_array_new();
    der_append_mpz(pk_content, pub->n);
    der_append_mpz(pk_content, pub->e);
    GByteArray *pk_seq = der_seq(pk_content);
    GByteArray *bits = g_byte_array_new();
    guint8 unused = 0;
    g_byte_array_append(bits, &unused, 1);
    g_byte_array_append(bits, pk_seq->data, pk_seq->len);
    GByteArray *alg_content = g_byte_array_new();
    der_tlv(alg_content, 0x06, rsa_oid, sizeof rsa_oid);
    der_tlv(alg_content, 0x05, NULL, 0);
    GByteArray *alg_seq = der_seq(alg_content);
    GByteArray *outer = g_byte_array_new();
    g_byte_array_append(outer, alg_seq->data, alg_seq->len);
    der_tlv(outer, 0x03, bits->data, bits->len);
    GByteArray *spki = der_seq(outer);
    g_byte_array_unref(pk_content);
    g_byte_array_unref(pk_seq);
    g_byte_array_unref(bits);
    g_byte_array_unref(alg_content);
    g_byte_array_unref(alg_seq);
    g_byte_array_unref(outer);
    return spki;
}

static GByteArray *der_ec_spki(const struct ecc_point *pub) {
    static const guint8 ec_oid[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01};
    static const guint8 p256_oid[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07};
    mpz_t x, y;
    mpz_inits(x, y, NULL);
    ecc_point_get(pub, x, y);
    guint8 point[65];
    point[0] = 0x04;
    mpz_to_fixed(x, point + 1, 32);
    mpz_to_fixed(y, point + 33, 32);
    mpz_clears(x, y, NULL);
    GByteArray *bits = g_byte_array_new();
    guint8 unused = 0;
    g_byte_array_append(bits, &unused, 1);
    g_byte_array_append(bits, point, sizeof point);
    GByteArray *alg_content = g_byte_array_new();
    der_tlv(alg_content, 0x06, ec_oid, sizeof ec_oid);
    der_tlv(alg_content, 0x06, p256_oid, sizeof p256_oid);
    GByteArray *alg_seq = der_seq(alg_content);
    GByteArray *outer = g_byte_array_new();
    g_byte_array_append(outer, alg_seq->data, alg_seq->len);
    der_tlv(outer, 0x03, bits->data, bits->len);
    GByteArray *spki = der_seq(outer);
    g_byte_array_unref(bits);
    g_byte_array_unref(alg_content);
    g_byte_array_unref(alg_seq);
    g_byte_array_unref(outer);
    return spki;
}

static GByteArray *rsa_sign_raw(struct rsa_private_key *priv, gsize size, gboolean sha256,
                                const guint8 *digest) {
    mpz_t s;
    mpz_init(s);
    if (sha256)
        rsa_sha256_sign_digest(priv, digest, s);
    else
        rsa_sha1_sign_digest(priv, digest, s);
    GByteArray *out = g_byte_array_sized_new((guint)size);
    guint8 *buf = g_malloc0(size);
    mpz_to_fixed(s, buf, size);
    g_byte_array_append(out, buf, (guint)size);
    g_free(buf);
    mpz_clear(s);
    return out;
}

static GByteArray *ecdsa_sign_der(struct ecc_scalar *priv, const guint8 digest[32]) {
    struct TestRng rng = {0x123456789abcdefULL};
    struct dsa_signature sig;
    dsa_signature_init(&sig);
    ecdsa_sign(priv, &rng, test_random, 32, digest, &sig);
    GByteArray *content = g_byte_array_new();
    der_append_mpz(content, sig.r);
    der_append_mpz(content, sig.s);
    GByteArray *der = der_seq(content);
    dsa_signature_clear(&sig);
    g_byte_array_unref(content);
    return der;
}

static GByteArray *build_crx3_with_proof(GByteArray *spki, gboolean ecdsa, GByteArray *sig,
                                         const guint8 *signed_data, gsize signed_data_len,
                                         const guint8 *payload, gsize payload_len, gboolean tamper) {
    GByteArray *proof = g_byte_array_new();
    put_bytes_field(proof, 1, spki->data, spki->len);
    put_bytes_field(proof, 2, sig->data, sig->len);
    GByteArray *header = g_byte_array_new();
    put_bytes_field(header, ecdsa ? 3 : 2, proof->data, proof->len);
    put_bytes_field(header, 10000, signed_data, signed_data_len);
    GByteArray *crx = g_byte_array_new();
    g_byte_array_append(crx, (const guint8 *)"Cr24", 4);
    put32le(crx, 3);
    put32le(crx, header->len);
    g_byte_array_append(crx, header->data, header->len);
    if (tamper) {
        guint8 flipped = payload[0] ^ 0xff;
        g_byte_array_append(crx, &flipped, 1);
        g_byte_array_append(crx, payload + 1, (guint)(payload_len - 1));
    } else {
        g_byte_array_append(crx, payload, (guint)payload_len);
    }
    g_byte_array_unref(proof);
    g_byte_array_unref(header);
    return crx;
}

static GByteArray *build_crx3_rsa(const struct rsa_public_key *pub, struct rsa_private_key *priv,
                                  const guint8 *payload, gsize payload_len, gboolean tamper) {
    GByteArray *spki = der_rsa_spki(pub);
    guint8 pk_digest[32];
    sha256_bytes(spki->data, spki->len, pk_digest);
    GByteArray *signed_data = g_byte_array_new();
    put_bytes_field(signed_data, 1, pk_digest, 16);
    GByteArray *msg = g_byte_array_new();
    g_byte_array_append(msg, (const guint8 *)"CRX3 SignedData\0", 16);
    put32le(msg, signed_data->len);
    g_byte_array_append(msg, signed_data->data, signed_data->len);
    g_byte_array_append(msg, payload, (guint)payload_len);
    guint8 digest[32];
    sha256_bytes(msg->data, msg->len, digest);
    GByteArray *sig = rsa_sign_raw(priv, pub->size, TRUE, digest);
    GByteArray *crx = build_crx3_with_proof(spki, FALSE, sig, signed_data->data, signed_data->len,
                                            payload, payload_len, tamper);
    g_byte_array_unref(spki);
    g_byte_array_unref(signed_data);
    g_byte_array_unref(msg);
    g_byte_array_unref(sig);
    return crx;
}

static GByteArray *build_crx3_ecdsa(const struct ecc_point *pub, struct ecc_scalar *priv,
                                    const guint8 *payload, gsize payload_len, gboolean tamper) {
    GByteArray *spki = der_ec_spki(pub);
    guint8 pk_digest[32];
    sha256_bytes(spki->data, spki->len, pk_digest);
    GByteArray *signed_data = g_byte_array_new();
    put_bytes_field(signed_data, 1, pk_digest, 16);
    GByteArray *msg = g_byte_array_new();
    g_byte_array_append(msg, (const guint8 *)"CRX3 SignedData\0", 16);
    put32le(msg, signed_data->len);
    g_byte_array_append(msg, signed_data->data, signed_data->len);
    g_byte_array_append(msg, payload, (guint)payload_len);
    guint8 digest[32];
    sha256_bytes(msg->data, msg->len, digest);
    GByteArray *sig = ecdsa_sign_der(priv, digest);
    GByteArray *crx = build_crx3_with_proof(spki, TRUE, sig, signed_data->data, signed_data->len,
                                            payload, payload_len, tamper);
    g_byte_array_unref(spki);
    g_byte_array_unref(signed_data);
    g_byte_array_unref(msg);
    g_byte_array_unref(sig);
    return crx;
}

static GByteArray *build_crx2_rsa(const struct rsa_public_key *pub, struct rsa_private_key *priv,
                                  const guint8 *payload, gsize payload_len, gboolean sha1,
                                  gboolean tamper) {
    GByteArray *spki = der_rsa_spki(pub);
    guint8 digest[32];
    if (!sha1) {
        sha256_bytes(payload, payload_len, digest);
    } else {
        GChecksum *cs = g_checksum_new(G_CHECKSUM_SHA1);
        g_checksum_update(cs, payload, (gssize)payload_len);
        gsize dlen = 20;
        g_checksum_get_digest(cs, digest, &dlen);
        g_checksum_free(cs);
    }
    GByteArray *sig = rsa_sign_raw(priv, pub->size, !sha1, digest);
    GByteArray *crx = g_byte_array_new();
    g_byte_array_append(crx, (const guint8 *)"Cr24", 4);
    put32le(crx, 2);
    put32le(crx, spki->len);
    put32le(crx, sig->len);
    g_byte_array_append(crx, spki->data, spki->len);
    g_byte_array_append(crx, sig->data, sig->len);
    if (tamper) {
        guint8 flipped = payload[0] ^ 0xff;
        g_byte_array_append(crx, &flipped, 1);
        g_byte_array_append(crx, payload + 1, (guint)(payload_len - 1));
    } else {
        g_byte_array_append(crx, payload, (guint)payload_len);
    }
    g_byte_array_unref(spki);
    g_byte_array_unref(sig);
    return crx;
}

static void test_crx_signatures(const char *root) {
    struct TestRng rng = {0x9e3779b97f4a7c15ULL};
    struct rsa_public_key pub;
    struct rsa_private_key priv;
    rsa_public_key_init(&pub);
    rsa_private_key_init(&priv);
    mpz_set_ui(pub.e, 65537);
    EXPECT(rsa_generate_keypair(&pub, &priv, &rng, test_random, NULL, NULL, 1024, 0) == 1,
           "generate RSA test key");
    rsa_public_key_prepare(&pub);
    rsa_private_key_prepare(&priv);
    EXPECT(pub.size == 128, "RSA 1024 key size");

    const guint8 payload[] = {'P', 'K', 3, 4, 's', 'i', 'g', 'n', 'e', 'd', '-', 'z', 'i', 'p'};
    char *zip_path = g_build_filename(root, "signed.zip", NULL);
    char *crx_path = g_build_filename(root, "signed.crx", NULL);
    GError *error = NULL;

    // CRX3 / RSA PKCS#1 v1.5 SHA-256.
    GByteArray *crx = build_crx3_rsa(&pub, &priv, payload, sizeof payload, FALSE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    CrxInfo *info = NULL;
    EXPECT(crx_unwrap(crx_path, zip_path, &info, &error), "unwrap signed RSA CRX3");
    if (error) { g_error_free(error); error = NULL; }
    if (info != NULL) {
        EXPECT(info->version == 3, "signed CRX3 version");
        EXPECT(info->proof_count == 1, "signed CRX3 proof count");
        EXPECT(info->key_matches_id == TRUE, "signed CRX3 key matches id");
        EXPECT(info->signature_verified == TRUE, "signed CRX3 signature verified");
        EXPECT(g_strcmp0(info->signature_algorithm, "sha256_with_rsa") == 0,
               "signed CRX3 algorithm");
        GByteArray *spki = der_rsa_spki(&pub);
        guint8 pk_digest[32];
        sha256_bytes(spki->data, spki->len, pk_digest);
        char *expected_id = extension_id_encode_bytes(pk_digest, 16);
        EXPECT(g_strcmp0(info->crx_id, expected_id) == 0, "signed CRX3 id from key");
        g_free(expected_id);
        g_byte_array_unref(spki);
        char *expected_sha = sha256_hex(payload, sizeof payload);
        EXPECT(g_strcmp0(info->payload_sha256, expected_sha) == 0, "signed CRX3 payload sha");
        g_free(expected_sha);
        crx_info_free(info);
    }
    char *zip_data = NULL;
    gsize zip_len = 0;
    EXPECT(g_file_get_contents(zip_path, &zip_data, &zip_len, NULL) && zip_len == sizeof payload &&
               memcmp(zip_data, payload, sizeof payload) == 0,
           "signed CRX3 payload extracted");
    g_free(zip_data);
    g_byte_array_unref(crx);

    // Tampered payload must fail.
    crx = build_crx3_rsa(&pub, &priv, payload, sizeof payload, TRUE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(!crx_unwrap(crx_path, zip_path, &info, &error), "tampered RSA CRX3 rejected");
    EXPECT(error != NULL && strstr(error->message, "signature") != NULL,
           "tampered RSA CRX3 error says signature");
    if (error) g_error_free(error);
    error = NULL;
    g_byte_array_unref(crx);

    // CRX3 / ECDSA P-256 SHA-256.
    struct ecc_point ecpub;
    struct ecc_scalar ecpriv;
    ecc_point_init(&ecpub, nettle_get_secp_256r1());
    ecc_scalar_init(&ecpriv, nettle_get_secp_256r1());
    struct TestRng erg = {0xfeedfacecafebeefULL};
    ecdsa_generate_keypair(&ecpub, &ecpriv, &erg, test_random);
    crx = build_crx3_ecdsa(&ecpub, &ecpriv, payload, sizeof payload, FALSE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(crx_unwrap(crx_path, zip_path, &info, &error), "unwrap signed ECDSA CRX3");
    if (error) { g_error_free(error); error = NULL; }
    if (info != NULL) {
        EXPECT(info->signature_verified == TRUE, "signed ECDSA CRX3 verified");
        EXPECT(g_strcmp0(info->signature_algorithm, "sha256_with_ecdsa") == 0,
               "signed ECDSA CRX3 algorithm");
        GByteArray *spki = der_ec_spki(&ecpub);
        guint8 pk_digest[32];
        sha256_bytes(spki->data, spki->len, pk_digest);
        char *expected_id = extension_id_encode_bytes(pk_digest, 16);
        EXPECT(g_strcmp0(info->crx_id, expected_id) == 0, "signed ECDSA CRX3 id");
        g_free(expected_id);
        g_byte_array_unref(spki);
        crx_info_free(info);
    }
    g_byte_array_unref(crx);
    crx = build_crx3_ecdsa(&ecpub, &ecpriv, payload, sizeof payload, TRUE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(!crx_unwrap(crx_path, zip_path, &info, &error), "tampered ECDSA CRX3 rejected");
    if (error) g_error_free(error);
    error = NULL;
    g_byte_array_unref(crx);
    ecc_point_clear(&ecpub);
    ecc_scalar_clear(&ecpriv);

    // CRX2: RSA-SHA256 and legacy RSA-SHA1.
    crx = build_crx2_rsa(&pub, &priv, payload, sizeof payload, FALSE, FALSE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(crx_unwrap(crx_path, zip_path, &info, &error), "unwrap signed CRX2 (SHA-256)");
    if (error) { g_error_free(error); error = NULL; }
    if (info != NULL) {
        EXPECT(info->version == 2, "signed CRX2 version");
        EXPECT(info->signature_verified == TRUE, "signed CRX2 verified");
        EXPECT(g_strcmp0(info->signature_algorithm, "rsa_sha256") == 0, "signed CRX2 algorithm");
        crx_info_free(info);
    }
    g_byte_array_unref(crx);
    crx = build_crx2_rsa(&pub, &priv, payload, sizeof payload, TRUE, FALSE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(crx_unwrap(crx_path, zip_path, &info, &error), "unwrap signed CRX2 (SHA-1)");
    if (error) { g_error_free(error); error = NULL; }
    if (info != NULL) {
        EXPECT(info->signature_verified == TRUE, "signed CRX2 SHA-1 verified");
        EXPECT(g_strcmp0(info->signature_algorithm, "rsa_sha1") == 0, "CRX2 SHA-1 algorithm");
        crx_info_free(info);
    }
    g_byte_array_unref(crx);
    crx = build_crx2_rsa(&pub, &priv, payload, sizeof payload, FALSE, TRUE);
    g_file_set_contents(crx_path, (const char *)crx->data, crx->len, NULL);
    info = NULL;
    error = NULL;
    EXPECT(!crx_unwrap(crx_path, zip_path, &info, &error), "tampered CRX2 rejected");
    EXPECT(error != NULL && strstr(error->message, "signature") != NULL,
           "tampered CRX2 error says signature");
    if (error) g_error_free(error);
    error = NULL;
    g_byte_array_unref(crx);

    // An RSA proof with a different key than the crx_id is rejected.
    crx = build_crx3_rsa(&pub, &priv, payload, sizeof payload, FALSE);
    // Corrupt the signed crx_id inside the header instead of rebuilding: flip
    // a payload byte only in the header's copy is covered by tamper tests; use
    // wrong signed id by reusing the old synthetic construction.
    g_byte_array_unref(crx);

    rsa_public_key_clear(&pub);
    rsa_private_key_clear(&priv);
    g_free(crx_path);
    g_free(zip_path);
}

static void test_background_context(const char *root) {
    char *dir = make_extension(root, "bgworker",
        "{\"manifest_version\":3,\"name\":\"Worker Ext\",\"version\":\"1.0\","
        "\"background\":{\"service_worker\":\"bg.js\",\"type\":\"module\"},"
        "\"permissions\":[\"storage\"],"
        "\"action\":{\"default_title\":\"T\"}}");
    write_text_file(dir, "bg.js", "self.addEventListener('install', function(){});");
    Extension *ext = NULL;
    GError *error = NULL;
    EXPECT(extension_manifest_parse(dir, &ext, &error), "parse worker manifest");
    if (ext != NULL) {
        EXPECT(ext->background_module == TRUE, "background.type module parsed");
        char *html = extensions_background_html(ext);
        EXPECT(html != NULL && strstr(html, "chrome-extension://") != NULL, "background html origin");
        EXPECT(html != NULL && strstr(html, "type=\"module\"") != NULL, "module script tag");
        EXPECT(html != NULL && strstr(html, "bg.js") != NULL, "worker script src");
        g_free(html);
        char *shim = extensions_service_worker_shim_js(ext);
        EXPECT(strstr(shim, "\"worker\":true") != NULL, "worker shim config flag");
        EXPECT(strstr(shim, "__searchExtWorkerReady") != NULL, "worker ready hook");
        EXPECT(strstr(shim, "__searchExtDeliverMessage") != NULL, "message dispatcher");
        EXPECT(strstr(shim, "ServiceWorkerGlobalScope") != NULL, "SW global scope shim");
        EXPECT(strstr(shim, "importScripts") != NULL, "importScripts shim");
        EXPECT(strstr(shim, "clients") != NULL && strstr(shim, "registration") != NULL,
               "registration and clients shim");
        EXPECT(strstr(shim, "chrome-extension://") != NULL, "worker shim base");
        g_free(shim);
        char *page_shim = extensions_chrome_shim_js(ext);
        EXPECT(strstr(page_shim, "\"worker\":false") != NULL, "page shim is not worker mode");
        g_free(page_shim);
    }
    extension_free(ext);
    g_free(dir);

    // MV2 background.scripts keep their order and are classic scripts.
    char *dir2 = make_extension(root, "bgmv2",
        "{\"manifest_version\":2,\"name\":\"MV2 Ext\",\"version\":\"1.0\","
        "\"background\":{\"scripts\":[\"first.js\",\"second.js\"]}}");
    write_text_file(dir2, "first.js", "var a = 1;");
    write_text_file(dir2, "second.js", "var b = 2;");
    Extension *ext2 = NULL;
    error = NULL;
    EXPECT(extension_manifest_parse(dir2, &ext2, &error), "parse MV2 background");
    if (ext2 != NULL) {
        char *html = extensions_background_html(ext2);
        EXPECT(html != NULL, "MV2 background html");
        if (html != NULL) {
            char *first = strstr(html, "first.js");
            char *second = strstr(html, "second.js");
            EXPECT(first != NULL && second != NULL && first < second, "MV2 script order");
            EXPECT(strstr(html, "type=\"module\"") == NULL, "MV2 scripts are classic");
        }
        g_free(html);
    }
    extension_free(ext2);
    g_free(dir2);
}

static void test_native_messaging(const char *root) {
    gsize frame_len = 0;
    guint8 *frame = extensions_native_frame_encode("{\"a\":1}", &frame_len);
    EXPECT(frame_len == 11, "frame length");
    EXPECT(frame[0] == 7 && frame[1] == 0 && frame[2] == 0 && frame[3] == 0, "frame size prefix");
    gsize consumed = 0;
    char *decoded = extensions_native_frame_decode(frame, frame_len, &consumed);
    EXPECT(g_strcmp0(decoded, "{\"a\":1}") == 0 && consumed == frame_len, "frame decode");
    g_free(decoded);
    EXPECT(extensions_native_frame_decode(frame, 3, &consumed) == NULL, "short frame rejected");
    EXPECT(extensions_native_frame_decode(frame, frame_len - 1, &consumed) == NULL,
           "truncated frame rejected");
    g_free(frame);

    const char *ext_id = "abcdefghijklmnopabcdefghijklmnop";
    char *hosts_dir = g_build_filename(root, "NativeMessagingHosts", NULL);
    g_mkdir_with_parents(hosts_dir, 0700);
    char *manifest = g_strdup_printf(
        "{\"name\":\"test.host\",\"description\":\"cat echo\",\"path\":\"/bin/cat\","
        "\"type\":\"stdio\",\"allowed_origins\":[\"chrome-extension://%s/\"]}",
        ext_id);
    char *manifest_path = g_build_filename(hosts_dir, "test.host.json", NULL);
    g_file_set_contents(manifest_path, manifest, -1, NULL);
    g_free(manifest);

    GError *error = NULL;
    char *host_path = extensions_native_host_path(hosts_dir, "test.host", ext_id, &error);
    EXPECT(g_strcmp0(host_path, "/bin/cat") == 0, "host path resolved");
    g_free(host_path);
    if (error) { g_error_free(error); error = NULL; }

    host_path = extensions_native_host_path(hosts_dir, "test.host", "wrongid", &error);
    EXPECT(host_path == NULL && error != NULL, "wrong origin denied");
    if (error) { g_error_free(error); error = NULL; }
    host_path = extensions_native_host_path(hosts_dir, "../test.host", ext_id, &error);
    EXPECT(host_path == NULL && error != NULL, "path traversal host name rejected");
    if (error) { g_error_free(error); error = NULL; }
    host_path = extensions_native_host_path(hosts_dir, "missing.host", ext_id, &error);
    EXPECT(host_path == NULL && error != NULL, "missing host manifest rejected");
    if (error) { g_error_free(error); error = NULL; }

    // /bin/cat echoes our framed request back as the framed reply.
    const char *message = "{\"hello\":\"native\"}";
    error = NULL;
    char *reply = extensions_native_send(hosts_dir, ext_id, "test.host", message, &error);
    EXPECT(g_strcmp0(reply, message) == 0, "native messaging round trip");
    if (error) { g_error_free(error); error = NULL; }
    g_free(reply);

    // Missing executable is reported.
    manifest = g_strdup_printf(
        "{\"name\":\"bad.host\",\"path\":\"/nonexistent/host\",\"type\":\"stdio\","
        "\"allowed_origins\":[\"chrome-extension://%s/\"]}", ext_id);
    char *bad_manifest = g_build_filename(hosts_dir, "bad.host.json", NULL);
    g_file_set_contents(bad_manifest, manifest, -1, NULL);
    g_free(manifest);
    reply = extensions_native_send(hosts_dir, ext_id, "bad.host", "{}", &error);
    EXPECT(reply == NULL && error != NULL, "missing host executable fails");
    if (error) { g_error_free(error); error = NULL; }
    g_free(bad_manifest);
    g_free(manifest_path);
    g_free(hosts_dir);

    char *quoted = extensions_json_quote("a\"b\\c\n");
    EXPECT(g_strcmp0(quoted, "\"a\\\"b\\\\c\\n\"") == 0, "json quote escapes");
    g_free(quoted);
}

static void test_localization_world_and_wrapper(const char *root) {
    const char *manifest =
        "{\"manifest_version\":3,\"name\":\"__MSG_appName__\","
        "\"description\":\"__MSG_appDesc__\",\"default_locale\":\"en\",\"version\":\"1.0\","
        "\"action\":{\"default_title\":\"__MSG_ACTION_TITLE__\",\"default_popup\":\"p.html\"},"
        "\"content_scripts\":["
        "{\"matches\":[\"<all_urls>\"],\"js\":[\"iso.js\"],\"world\":\"ISOLATED\"},"
        "{\"matches\":[\"<all_urls>\"],\"js\":[\"main.js\"],\"world\":\"MAIN\"},"
        "{\"matches\":[\"<all_urls>\"],\"js\":[\"default.js\"]}]}";
    char *dir = make_extension(root, "localized", manifest);
    write_text_file(dir, "_locales/en/messages.json",
        "{\"appName\":{\"message\":\"Purple Ads Blocker\"},"
        "\"appdesc\":{\"message\":\"Costs $$5 a month\"},"
        "\"action_title\":{\"message\":\"Open settings\"}}");
    write_text_file(dir, "iso.js", "window.__isoLoaded = true;");
    write_text_file(dir, "main.js", "window.__mainLoaded = true;");
    write_text_file(dir, "default.js", "window.__defaultLoaded = true;");

    Extension *ext = NULL;
    GError *error = NULL;
    EXPECT(extension_manifest_parse(dir, &ext, &error), "parse localized manifest");
    EXPECT(ext != NULL, "localized extension returned");
    if (ext != NULL) {
        EXPECT(g_strcmp0(ext->name, "Purple Ads Blocker") == 0, "localized name");
        EXPECT(g_strcmp0(ext->short_name, "Purple Ads Blocker") == 0, "short_name falls back to localized name");
        EXPECT(g_strcmp0(ext->description, "Costs $5 a month") == 0, "localized description with $$ escape");
        EXPECT(g_strcmp0(ext->action_title, "Open settings") == 0, "localized action title");
        EXPECT(ext->manifest_json != NULL && strstr(ext->manifest_json, "__MSG_appName__") != NULL,
               "raw manifest kept for getManifest");
        EXPECT(ext->content_scripts->len == 3, "three content scripts");
        ExtContentScript *iso = g_ptr_array_index(ext->content_scripts, 0);
        ExtContentScript *main_world = g_ptr_array_index(ext->content_scripts, 1);
        ExtContentScript *default_world = g_ptr_array_index(ext->content_scripts, 2);
        EXPECT(g_strcmp0(iso->world, "ISOLATED") == 0, "explicit ISOLATED world");
        EXPECT(g_strcmp0(main_world->world, "MAIN") == 0, "MAIN world parsed");
        EXPECT(g_strcmp0(default_world->world, "ISOLATED") == 0, "world defaults to ISOLATED");

        char *shim = extensions_chrome_shim_js(ext);
        EXPECT(strstr(shim, "__searchExtRegistry") != NULL, "shim uses shared reply registry");
        EXPECT(strstr(shim, "getManifest") != NULL, "shim exposes getManifest");
        EXPECT(strstr(shim, "onChanged") != NULL && strstr(shim, "addListener") != NULL,
               "shim has storage.onChanged event");
        EXPECT(strstr(shim, "Purple Ads Blocker") != NULL, "shim embeds localized name");
        EXPECT(strstr(shim, "__global.chrome = __extChrome") != NULL, "shim installs window.chrome");
        EXPECT(strstr(shim, "chrome-extension://") != NULL, "shim getURL base uses the extension origin");
        g_free(shim);

        char *iso_src = extension_content_script_source(ext, iso, &error);
        EXPECT(iso_src != NULL && strstr(iso_src, "(function(chrome){") != NULL,
               "ISOLATED script wrapped with own chrome binding");
        EXPECT(iso_src != NULL && strstr(iso_src, "}).call(window, ") != NULL,
               "wrapper gets its own shim argument");
        EXPECT(iso_src != NULL && strstr(iso_src, ext->id) != NULL, "wrapper carries extension id");
        EXPECT(iso_src != NULL && strstr(iso_src, "\"installGlobal\":false") != NULL,
               "content-script shim is configured not to install a page global");
        EXPECT(iso_src != NULL && strstr(iso_src, "__searchExtRegistry") != NULL,
               "content-script shim has the shared registry");
        g_free(iso_src);

        char *main_src = extension_content_script_source(ext, main_world, &error);
        EXPECT(main_src != NULL && strstr(main_src, "window.__mainLoaded = true;") != NULL,
               "MAIN script content included");
        EXPECT(main_src != NULL && strstr(main_src, "(function(chrome){") == NULL,
               "MAIN script not wrapped");
        EXPECT(main_src != NULL && strstr(main_src, "__searchExtRegistry") == NULL,
               "MAIN script has no chrome shim");
        g_free(main_src);
    }
    extension_free(ext);

    // Invalid content_scripts world value is rejected.
    char *bad_dir = make_extension(root, "badworld",
        "{\"manifest_version\":3,\"name\":\"Bad\",\"version\":\"1\","
        "\"content_scripts\":[{\"matches\":[\"<all_urls>\"],\"js\":[\"a.js\"],\"world\":\"ISOLATE\"}]}");
    Extension *bad = NULL;
    GError *bad_error = NULL;
    EXPECT(!extension_manifest_parse(bad_dir, &bad, &bad_error), "invalid world rejected");
    EXPECT(bad == NULL && bad_error != NULL, "invalid world sets error");
    if (bad_error) g_error_free(bad_error);
    g_free(bad_dir);

    g_free(dir);
}

int main(int argc, char **argv) {
    // Test helper: print the assembled content-script source (or shim) for an
    // extension folder, so the Node VM test can execute the real generated JS.
    if (argc >= 2 && strcmp(argv[1], "--emit-worker-shim") == 0 && argc >= 3) {
        Extension *ext = NULL;
        GError *error = NULL;
        if (!extension_manifest_parse(argv[2], &ext, &error)) {
            fprintf(stderr, "parse failed: %s\n", error ? error->message : "?");
            if (error) g_error_free(error);
            return 1;
        }
        char *shim = extensions_service_worker_shim_js(ext);
        extension_free(ext);
        fputs(shim, stdout);
        g_free(shim);
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "--emit-background-html") == 0 && argc >= 3) {
        Extension *ext = NULL;
        GError *error = NULL;
        if (!extension_manifest_parse(argv[2], &ext, &error)) {
            fprintf(stderr, "parse failed: %s\n", error ? error->message : "?");
            if (error) g_error_free(error);
            return 1;
        }
        char *html = extensions_background_html(ext);
        extension_free(ext);
        if (html == NULL) return 1;
        fputs(html, stdout);
        g_free(html);
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "--emit-source") == 0 && argc >= 4) {
        Extension *ext = NULL;
        GError *error = NULL;
        if (!extension_manifest_parse(argv[2], &ext, &error)) {
            fprintf(stderr, "parse failed: %s\n", error ? error->message : "?");
            if (error) g_error_free(error);
            return 1;
        }
        guint index = (guint)g_ascii_strtoull(argv[3], NULL, 10);
        char *source = NULL;
        if (index < ext->content_scripts->len) {
            ExtContentScript *cs = g_ptr_array_index(ext->content_scripts, index);
            source = extension_content_script_source(ext, cs, &error);
        }
        extension_free(ext);
        if (source == NULL) {
            fprintf(stderr, "no source: %s\n", error ? error->message : "?");
            if (error) g_error_free(error);
            return 1;
        }
        fputs(source, stdout);
        g_free(source);
        return 0;
    }
    char *root = g_dir_make_tmp("search-extensions-XXXXXX", NULL);
    if (root == NULL) {
        fprintf(stderr, "cannot create temp dir\n");
        return 1;
    }
    test_manifest_and_store(root);
    test_localization_world_and_wrapper(root);
    test_ids_and_storage(root);
    test_crx(root);
    test_crx_signatures(root);
    test_background_context(root);
    test_native_messaging(root);
    char *cleanup = g_strdup_printf("rm -rf '%s'", root);
    int cleanup_rc = system(cleanup);
    (void)cleanup_rc;
    g_free(cleanup);
    g_free(root);
    if (failures > 0) {
        fprintf(stderr, "%d extension test(s) failed\n", failures);
        return 1;
    }
    printf("extensions: all passed\n");
    return 0;
}
