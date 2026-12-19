#include "updater.h"

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <nettle/eddsa.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static const char *TEST_PRIV_HEX =
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
static const char *OTHER_PRIV_HEX =
    "1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100";

static void hex_to_bytes32(const char *hex, guint8 out[32]) {
    for (int i = 0; i < 32; i++) {
        int hi = g_ascii_xdigit_value(hex[i * 2]);
        int lo = g_ascii_xdigit_value(hex[i * 2 + 1]);
        out[i] = (guint8)((hi << 4) | lo);
    }
}

static char *key_public_hex(const char *priv_hex) {
    guint8 seed[32], pub[32];
    hex_to_bytes32(priv_hex, seed);
    ed25519_sha512_public_key(pub, seed);
    GString *hex = g_string_new(NULL);
    for (int i = 0; i < 32; i++) g_string_append_printf(hex, "%02x", pub[i]);
    return g_string_free(hex, FALSE);
}

static char *sign_base64(const char *priv_hex, const char *message) {
    guint8 seed[32], pub[32], sig[64];
    hex_to_bytes32(priv_hex, seed);
    ed25519_sha512_public_key(pub, seed);
    ed25519_sha512_sign(pub, seed, strlen(message), (const uint8_t *)message, sig);
    return g_base64_encode(sig, sizeof sig);
}

static void test_versions(void) {
    EXPECT(updater_version_compare("0.0.1", "9.9.9") < 0, "0.0.1 older than 9.9.9");
    EXPECT(updater_version_compare("9.9.9", "0.0.1") > 0, "9.9.9 newer than 0.0.1");
    EXPECT(updater_version_compare("0.0.1", "0.0.1") == 0, "equal versions");
    EXPECT(updater_version_compare("1.0.0", "1.0") == 0, "missing patch equals zero");
    EXPECT(updater_version_compare("0.10.0", "0.9.9") > 0, "numeric, not lexical");
    EXPECT(updater_version_compare("2.0.0", "1.99.99") > 0, "major wins");
    EXPECT(updater_version_compare("1.2.3+build.5", "1.2.3") == 0, "build metadata ignored");
    EXPECT(updater_version_compare("1.0.0", "1.0.0-beta") > 0, "release beats prerelease");
    EXPECT(updater_version_compare("1.0.0-alpha", "1.0.0-beta") < 0, "prerelease names");
    EXPECT(updater_version_compare("1.0.0-alpha.2", "1.0.0-alpha.10") < 0, "numeric prerelease");
    EXPECT(updater_version_compare("1.0.0-1", "1.0.0-alpha") < 0, "numeric prerelease lower");
    EXPECT(updater_version_compare("v9.9.9", "0.0.1") > 0, "leading v accepted");
    EXPECT(updater_version_is_newer("9.9.9", "0.0.1"), "is_newer");
    EXPECT(!updater_version_is_newer("0.0.1", "0.0.1"), "same is not newer");

    EXPECT(updater_version_is_valid("1.2.3"), "valid version");
    EXPECT(updater_version_is_valid("1.2.3-rc.1+build"), "valid prerelease version");
    EXPECT(!updater_version_is_valid(""), "empty version invalid");
    EXPECT(!updater_version_is_valid("nope"), "text version invalid");
    EXPECT(!updater_version_is_valid(NULL), "NULL version invalid");
    EXPECT(!updater_version_is_prerelease("1.2.3"), "final is not prerelease");
    EXPECT(updater_version_is_prerelease("1.2.3-beta.1"), "suffix is prerelease");

    EXPECT(strcmp(updater_channel_name(UPDATE_CHANNEL_STABLE), "stable") == 0, "stable name");
    EXPECT(strcmp(updater_channel_name(UPDATE_CHANNEL_BETA), "beta") == 0, "beta name");
    EXPECT(updater_channel_from_name("beta") == UPDATE_CHANNEL_BETA, "beta parsed");
    EXPECT(updater_channel_from_name("BETA") == UPDATE_CHANNEL_BETA, "beta case-insensitive");
    EXPECT(updater_channel_from_name("stable") == UPDATE_CHANNEL_STABLE, "stable parsed");
    EXPECT(updater_channel_from_name("nonsense") == UPDATE_CHANNEL_STABLE, "unknown channel falls back");
    EXPECT(updater_channel_from_name(NULL) == UPDATE_CHANNEL_STABLE, "NULL channel falls back");

    char *v = updater_version_from_tag("linux-v1.2.3");
    EXPECT(g_strcmp0(v, "1.2.3") == 0, "linux tag version");
    g_free(v);
    v = updater_version_from_tag("linux-v9.9.9-rc.1");
    EXPECT(g_strcmp0(v, "9.9.9-rc.1") == 0, "linux prerelease tag");
    g_free(v);
    EXPECT(updater_version_from_tag("v1.2.3") == NULL, "mac tag ignored");
    EXPECT(updater_version_from_tag("linux-v") == NULL, "empty linux tag invalid");
    EXPECT(updater_version_from_tag("linux-vnope") == NULL, "non-version tag invalid");
    EXPECT(updater_version_from_tag(NULL) == NULL, "NULL tag invalid");

    v = updater_version_from_asset("search-linux-1.2.3-x86_64.tar.gz");
    EXPECT(g_strcmp0(v, "1.2.3") == 0, "version from asset name");
    g_free(v);
    v = updater_version_from_asset("/tmp/x/search-linux-9.9.9-rc.1-x86_64.tar.gz");
    EXPECT(g_strcmp0(v, "9.9.9-rc.1") == 0, "prerelease version from path");
    g_free(v);
    EXPECT(updater_version_from_asset("search-linux-1.2.3-arm64.tar.gz") == NULL, "arm64 asset rejected");
    EXPECT(updater_version_from_asset("other.tar.gz") == NULL, "other asset rejected");
    EXPECT(updater_version_from_asset(NULL) == NULL, "NULL asset rejected");
}

static const char *SAMPLE_JSON =
    "{\n"
    "  \"tag_name\": \"linux-v9.9.9\",\n"
    "  \"name\": \"Search for Linux 9.9.9\",\n"
    "  \"html_url\": \"https://github.com/zopyx/Search/releases/tag/linux-v9.9.9\",\n"
    "  \"body\": \"Line one\\nLine \\\"two\\\" \\u00e4\",\n"
    "  \"prerelease\": false,\n"
    "  \"draft\": false,\n"
    "  \"assets\": [\n"
    "    {\"name\": \"search-macos-9.9.9.zip\", \"browser_download_url\": \"https://example.com/mac.zip\", \"size\": 99},\n"
    "    {\"name\": \"search-linux-9.9.9-x86_64.tar.gz.sha256\", \"browser_download_url\": \"https://example.com/search-linux-9.9.9-x86_64.tar.gz.sha256\", \"size\": 90},\n"
    "    {\"name\": \"search-linux-9.9.9-x86_64.tar.gz.sha256.sig\", \"browser_download_url\": \"https://example.com/search-linux-9.9.9-x86_64.tar.gz.sha256.sig\", \"size\": 89},\n"
    "    {\"name\": \"search-linux-9.9.9-arm64.tar.gz\", \"browser_download_url\": \"https://example.com/arm64.tar.gz\", \"size\": 88},\n"
    "    {\"name\": \"search-linux-9.9.9-x86_64.tar.gz\", \"browser_download_url\": \"https://example.com/search-linux-9.9.9-x86_64.tar.gz\", \"size\": 12345}\n"
    "  ]\n"
    "}";

static void test_parse(void) {
    UpdateRelease *rel = updater_release_parse(SAMPLE_JSON, strlen(SAMPLE_JSON));
    EXPECT(rel != NULL, "sample release parses");
    if (rel != NULL) {
        EXPECT(g_strcmp0(rel->tag_name, "linux-v9.9.9") == 0, "tag");
        EXPECT(g_strcmp0(rel->version, "9.9.9") == 0, "version from tag");
        EXPECT(g_strcmp0(rel->name, "Search for Linux 9.9.9") == 0, "release name");
        EXPECT(g_strcmp0(rel->release_url,
                         "https://github.com/zopyx/Search/releases/tag/linux-v9.9.9") == 0,
               "release url");
        EXPECT(strstr(rel->notes, "Line one\nLine \"two\"") != NULL, "notes unescaped");
        EXPECT(strstr(rel->notes, "\xc3\xa4") != NULL, "unicode escape decoded");
        EXPECT(!rel->prerelease && !rel->draft, "stable flags parsed");
        EXPECT(g_strcmp0(rel->asset_name, "search-linux-9.9.9-x86_64.tar.gz") == 0,
               "x86_64 tarball selected");
        EXPECT(g_strcmp0(rel->asset_url,
                         "https://example.com/search-linux-9.9.9-x86_64.tar.gz") == 0,
               "tarball url selected");
        EXPECT(g_strcmp0(rel->checksum_name,
                         "search-linux-9.9.9-x86_64.tar.gz.sha256") == 0,
               "checksum asset selected");
        EXPECT(g_strcmp0(rel->checksum_url,
                         "https://example.com/search-linux-9.9.9-x86_64.tar.gz.sha256") == 0,
               "checksum url selected");
        EXPECT(g_strcmp0(rel->signature_name,
                         "search-linux-9.9.9-x86_64.tar.gz.sha256.sig") == 0,
               "signature asset selected");
        EXPECT(g_strcmp0(rel->signature_url,
                         "https://example.com/search-linux-9.9.9-x86_64.tar.gz.sha256.sig") == 0,
               "signature url selected");
        EXPECT(rel->asset_size == 12345, "asset size");
        updater_release_free(rel);
    }

    // Prefer the checksum that matches the selected tarball over another one.
    const char *two_checksums =
        "{\"tag_name\":\"linux-v1.0.0\",\"html_url\":\"https://example.com/r\","
        "\"assets\":["
        "{\"name\":\"other-x86_64.tar.gz.sha256\",\"browser_download_url\":\"https://example.com/other.sha256\"},"
        "{\"name\":\"search-linux-1.0.0-x86_64.tar.gz\",\"browser_download_url\":\"https://example.com/a.tar.gz\"},"
        "{\"name\":\"search-linux-1.0.0-x86_64.tar.gz.sha256\",\"browser_download_url\":\"https://example.com/a.tar.gz.sha256\"}"
        "]}";
    rel = updater_release_parse(two_checksums, strlen(two_checksums));
    EXPECT(rel != NULL, "release without name/body parses");
    if (rel != NULL) {
        EXPECT(g_strcmp0(rel->version, "1.0.0") == 0, "version without v");
        EXPECT(g_strcmp0(rel->checksum_url, "https://example.com/a.tar.gz.sha256") == 0,
               "matching checksum preferred");
        EXPECT(rel->signature_url == NULL, "missing signature stays NULL");
        EXPECT(rel->asset_size == 0, "missing size is zero");
        EXPECT(g_strcmp0(rel->name, "1.0.0") == 0, "name falls back to version");
        updater_release_free(rel);
    }

    // A tarball with another version in its name is not this release's asset,
    // even when it appears before the matching asset or is the only one.
    const char *decoy_asset =
        "{\"tag_name\":\"linux-v1.0.0\",\"assets\":["
        "{\"name\":\"search-linux-2.0.0-x86_64.tar.gz\",\"browser_download_url\":\"https://example.com/decoy.tar.gz\"},"
        "{\"name\":\"search-linux-1.0.0-x86_64.tar.gz\",\"browser_download_url\":\"https://example.com/a.tar.gz\"}"
        "]}";
    rel = updater_release_parse(decoy_asset, strlen(decoy_asset));
    EXPECT(rel != NULL && g_strcmp0(rel->asset_name, "search-linux-1.0.0-x86_64.tar.gz") == 0,
           "matching version asset preferred over decoy");
    if (rel != NULL) updater_release_free(rel);

    const char *mismatched_only =
        "{\"tag_name\":\"linux-v1.0.0\",\"assets\":["
        "{\"name\":\"search-linux-2.0.0-x86_64.tar.gz\",\"browser_download_url\":\"https://example.com/decoy.tar.gz\"},"
        "{\"name\":\"search-linux-2.0.0-x86_64.tar.gz.sha256\",\"browser_download_url\":\"https://example.com/decoy.tar.gz.sha256\"}"
        "]}";
    rel = updater_release_parse(mismatched_only, strlen(mismatched_only));
    EXPECT(rel != NULL && rel->asset_url == NULL && rel->checksum_url == NULL,
           "mismatched version assets rejected");
    if (rel != NULL) updater_release_free(rel);

    // Release without a Linux tag is not an update for this port.
    const char *mac = "{\"tag_name\":\"v1.0.30\",\"assets\":[]}";
    EXPECT(updater_release_parse(mac, strlen(mac)) == NULL, "mac release rejected");

    // Malformed or truncated JSON is rejected.
    const char *bad = "{\"tag_name\":\"linux-v9.9.9\",\"assets\":[";
    EXPECT(updater_release_parse(bad, strlen(bad)) == NULL, "truncated JSON rejected");
    EXPECT(updater_release_parse("not json", 8) == NULL, "garbage rejected");
    EXPECT(updater_release_parse("[]", 2) == NULL, "array root rejected");
    EXPECT(updater_release_parse(NULL, 0) == NULL, "NULL JSON rejected");

    // A release with a Linux tag but no asset still parses; URLs stay NULL.
    const char *no_asset = "{\"tag_name\":\"linux-v0.0.3\",\"html_url\":\"https://example.com/r\"}";
    rel = updater_release_parse(no_asset, strlen(no_asset));
    EXPECT(rel != NULL && rel->asset_url == NULL && rel->checksum_url == NULL,
           "release without assets");
    if (rel != NULL) updater_release_free(rel);
}

static const char *RELEASE_LIST_JSON =
    "["
    "{\"tag_name\":\"v2.0.0\",\"draft\":false,\"prerelease\":false,\"assets\":[]},"
    "{\"tag_name\":\"linux-v9.9.7\",\"draft\":true,\"prerelease\":false,\"assets\":[]},"
    "{\"tag_name\":\"linux-v9.9.10-beta.1\",\"draft\":false,\"prerelease\":true,\"assets\":[]},"
    "{\"tag_name\":\"linux-v9.9.8\",\"draft\":false,\"prerelease\":false,"
    "\"html_url\":\"https://example.com/v998\",\"assets\":[]},"
    "{\"tag_name\":\"linux-v9.9.9\",\"draft\":false,\"prerelease\":false,"
    "\"html_url\":\"https://example.com/v999\","
    "\"assets\":["
    "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz\",\"browser_download_url\":\"https://example.com/s.tar.gz\"},"
    "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz.sha256\",\"browser_download_url\":\"https://example.com/s.tar.gz.sha256\"},"
    "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz.sha256.sig\",\"browser_download_url\":\"https://example.com/s.tar.gz.sha256.sig\"}"
    "]}"
    "]";

static void test_policy_selection(void) {
    size_t len = strlen(RELEASE_LIST_JSON);
    char *err = NULL;

    // Stable channel (default): drafts, prereleases and Mac tags are skipped.
    UpdatePolicy stable = {UPDATE_CHANNEL_STABLE, NULL};
    UpdateRelease *rel = updater_select_release(RELEASE_LIST_JSON, len, &stable, "0.01.1", &err);
    EXPECT(rel != NULL, "stable release selected");
    EXPECT(err == NULL, "no error for valid list");
    if (rel != NULL) {
        EXPECT(g_strcmp0(rel->version, "9.9.9") == 0, "stable picks highest final release");
        EXPECT(rel->signature_url != NULL, "selected release keeps signature asset");
        updater_release_free(rel);
    }
    g_free(err);
    err = NULL;

    // Beta channel includes prereleases.
    UpdatePolicy beta = {UPDATE_CHANNEL_BETA, NULL};
    rel = updater_select_release(RELEASE_LIST_JSON, len, &beta, "0.01.1", &err);
    EXPECT(rel != NULL, "beta release selected");
    if (rel != NULL) {
        EXPECT(g_strcmp0(rel->version, "9.9.10-beta.1") == 0, "beta picks highest prerelease");
        updater_release_free(rel);
    }
    g_free(err);
    err = NULL;

    // Explicit target version pins the selection.
    UpdatePolicy pinned = {UPDATE_CHANNEL_STABLE, "9.9.8"};
    rel = updater_select_release(RELEASE_LIST_JSON, len, &pinned, "0.01.1", &err);
    EXPECT(rel != NULL && g_strcmp0(rel->version, "9.9.8") == 0, "target version selected");
    if (rel != NULL) updater_release_free(rel);
    g_free(err);
    err = NULL;

    // Pinned version equal to or older than current offers nothing.
    rel = updater_select_release(RELEASE_LIST_JSON, len, &pinned, "9.9.8", &err);
    EXPECT(rel == NULL && err == NULL, "pinned version equal to current offers nothing");
    rel = updater_select_release(RELEASE_LIST_JSON, len, &pinned, "9.9.9", &err);
    EXPECT(rel == NULL && err == NULL, "pinned older version offers nothing");

    // Target version that is a prerelease is skipped on the stable channel.
    UpdatePolicy pinned_beta = {UPDATE_CHANNEL_STABLE, "9.9.10-beta.1"};
    rel = updater_select_release(RELEASE_LIST_JSON, len, &pinned_beta, "0.01.1", &err);
    EXPECT(rel == NULL && err == NULL, "stable channel skips pinned prerelease");

    // Invalid target version is an error.
    UpdatePolicy bad = {UPDATE_CHANNEL_STABLE, "not-a-version"};
    rel = updater_select_release(RELEASE_LIST_JSON, len, &bad, "0.01.1", &err);
    EXPECT(rel == NULL && err != NULL && strstr(err, "target version") != NULL,
           "invalid target version reported");
    g_free(err);
    err = NULL;

    // Nothing newer than the current version: NULL without an error.
    rel = updater_select_release(RELEASE_LIST_JSON, len, &beta, "9.9.10", &err);
    EXPECT(rel == NULL && err == NULL, "up to date yields no release and no error");

    // A single release object works too (legacy /releases/latest response).
    rel = updater_select_release(SAMPLE_JSON, strlen(SAMPLE_JSON), &stable, "0.01.1", &err);
    EXPECT(rel != NULL && g_strcmp0(rel->version, "9.9.9") == 0, "single object selected");
    if (rel != NULL) updater_release_free(rel);
    g_free(err);
    err = NULL;

    // Malformed JSON is an error.
    rel = updater_select_release("{broken", 7, &stable, "0.01.1", &err);
    EXPECT(rel == NULL && err != NULL, "malformed list reported");
    g_free(err);
}

static void test_signatures(void) {
    // RFC 8032 test vector 1: empty message.
    const char *rfc_pub = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";
    static const guint8 rfc_sig[64] = {
        0xe5, 0x56, 0x43, 0x00, 0xc3, 0x60, 0xac, 0x72, 0x90, 0x86, 0xe2, 0xcc, 0x80, 0x6e, 0x82, 0x8a,
        0x84, 0x87, 0x7f, 0x1e, 0xb8, 0xe5, 0xd9, 0x74, 0xd8, 0x73, 0xe0, 0x65, 0x22, 0x49, 0x01, 0x55,
        0x5f, 0xb8, 0x82, 0x15, 0x90, 0xa3, 0x3b, 0xac, 0xc6, 0x1e, 0x39, 0x70, 0x1c, 0xf9, 0xb4, 0x6b,
        0xd2, 0x5b, 0xf5, 0xf0, 0x59, 0x5b, 0xbe, 0x24, 0x65, 0x51, 0x41, 0x43, 0x8e, 0x7a, 0x10, 0x0b,
    };
    char *rfc_b64 = g_base64_encode(rfc_sig, sizeof rfc_sig);
    EXPECT(updater_signature_verify(rfc_pub, "", 0, rfc_b64), "RFC 8032 vector verifies");
    EXPECT(!updater_signature_verify(rfc_pub, "x", 1, rfc_b64), "RFC 8032 vector rejects other message");
    g_free(rfc_b64);

    // Round trip with the test key over a checksum file.
    char *pub = key_public_hex(TEST_PRIV_HEX);
    const char *checksum =
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  search-linux-9.9.9-x86_64.tar.gz\n";
    char *sig = sign_base64(TEST_PRIV_HEX, checksum);
    EXPECT(updater_signature_verify(pub, checksum, strlen(checksum), sig), "signature verifies");
    char *sig_nl = g_strdup_printf("%s\n", sig);
    EXPECT(updater_signature_verify(pub, checksum, strlen(checksum), sig_nl),
           "signature with trailing newline verifies");
    g_free(sig_nl);
    EXPECT(!updater_signature_verify(pub, "tampered", 8, sig), "changed message rejected");

    char *other_pub = key_public_hex(OTHER_PRIV_HEX);
    EXPECT(!updater_signature_verify(other_pub, checksum, strlen(checksum), sig),
           "wrong key rejected");
    EXPECT(!updater_signature_verify("not-hex", checksum, strlen(checksum), sig),
           "bad key hex rejected");
    EXPECT(!updater_signature_verify(NULL, checksum, strlen(checksum), sig), "NULL key rejected");
    EXPECT(!updater_signature_verify(pub, checksum, strlen(checksum), NULL), "NULL signature rejected");
    EXPECT(!updater_signature_verify(pub, checksum, strlen(checksum), "AAAA"), "short signature rejected");
    EXPECT(!updater_signature_verify(pub, checksum, strlen(checksum), "!!!notbase64!!!"),
           "garbage signature rejected");
    EXPECT(strcmp(updater_signing_pubkey_hex(), UPDATER_SIGNING_PUBKEY_HEX) == 0,
           "embedded release key exposed");

    // File variant.
    char *dir = g_dir_make_tmp("search-sig-test-XXXXXX", NULL);
    char *sig_path = g_build_filename(dir, "checksum.sig", NULL);
    EXPECT(g_file_set_contents(sig_path, sig, -1, NULL), "signature file written");
    EXPECT(updater_signature_file_verify(pub, checksum, strlen(checksum), sig_path),
           "signature file verifies");
    EXPECT(!updater_signature_file_verify(pub, "other", 5, sig_path), "signature file rejects message");
    char *missing = g_build_filename(dir, "missing.sig", NULL);
    EXPECT(!updater_signature_file_verify(pub, checksum, strlen(checksum), missing),
           "missing signature file rejected");
    EXPECT(!updater_signature_file_verify(pub, checksum, strlen(checksum), NULL),
           "NULL signature path rejected");
    g_remove(missing);
    g_remove(sig_path);
    g_rmdir(dir);
    g_free(missing);
    g_free(sig_path);
    g_free(dir);
    g_free(sig);
    g_free(other_pub);
    g_free(pub);
}

static void test_checksum(void) {
    // SHA-256("abc")
    const char *abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    char *hash = updater_sha256_hex("abc", 3);
    EXPECT(g_strcmp0(hash, abc) == 0, "sha256 of abc");
    g_free(hash);
    EXPECT(updater_sha256_matches("abc", 3, abc), "sha256 matches");
    EXPECT(!updater_sha256_matches("abd", 3, abc), "sha256 differs");

    char *parsed = updater_checksum_parse("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  search.tar.gz\n");
    EXPECT(g_strcmp0(parsed, abc) == 0, "checksum parsed and lowercased");
    g_free(parsed);
    parsed = updater_checksum_parse("  *ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT(g_strcmp0(parsed, abc) == 0, "checksum with leading star");
    g_free(parsed);
    EXPECT(updater_checksum_parse("not-a-hash") == NULL, "bad checksum rejected");
    EXPECT(updater_checksum_parse("ba7816bf") == NULL, "short checksum rejected");
    EXPECT(updater_checksum_parse(NULL) == NULL, "NULL checksum rejected");
}

// ── local mock HTTP endpoint ───────────────────────────────────────────────

typedef struct {
    GSocketListener *listener;
    guint16 port;
    GThread *thread;
    gint requests;
    gint stop;
    char *release_json;
    char *tarball;
    gsize tarball_len;
    char *checksum_text;
    char *signature_text;
} MockServer;

static gpointer mock_thread(gpointer data) {
    MockServer *srv = data;
    for (;;) {
        GError *error = NULL;
        GSocketConnection *conn = g_socket_listener_accept(srv->listener, NULL, NULL, &error);
        if (conn == NULL) {
            if (error) g_error_free(error);
            break;
        }
        if (g_atomic_int_get(&srv->stop)) {
            g_object_unref(conn);
            break;
        }
        GInputStream *in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
        char buf[2048];
        gsize total = 0;
        while (total < sizeof(buf) - 1) {
            gssize n = g_input_stream_read(in, buf + total, sizeof(buf) - 1 - total, NULL, NULL);
            if (n <= 0) break;
            total += (gsize)n;
            buf[total] = '\0';
            if (strstr(buf, "\r\n\r\n") != NULL) break;
        }
        g_atomic_int_inc(&srv->requests);
        const char *body = "not found";
        gsize body_len = strlen(body);
        const char *type = "text/plain";
        if (strstr(buf, "/releases") != NULL || strstr(buf, " /latest ") != NULL) {
            body = srv->release_json;
            body_len = strlen(body);
            type = "application/json";
        } else if (strstr(buf, ".sha256.sig ") != NULL) {
            body = srv->signature_text ? srv->signature_text : "";
            body_len = strlen(body);
            type = "text/plain";
        } else if (strstr(buf, ".sha256 ") != NULL) {
            body = srv->checksum_text;
            body_len = strlen(body);
            type = "text/plain";
        } else if (strstr(buf, ".tar.gz ") != NULL) {
            body = srv->tarball;
            body_len = srv->tarball_len;
            type = "application/octet-stream";
        }
        char *header = g_strdup_printf("HTTP/1.1 200 OK\r\nContent-Type: %s\r\n"
                                       "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                                       type, body_len);
        GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
        gsize written = 0;
        g_output_stream_write_all(out, header, strlen(header), &written, NULL, NULL);
        g_output_stream_write_all(out, body, body_len, &written, NULL, NULL);
        g_output_stream_flush(out, NULL, NULL);
        g_free(header);
        g_io_stream_close(G_IO_STREAM(conn), NULL, NULL);
        g_object_unref(conn);
    }
    return NULL;
}

static MockServer *mock_start(char *release_json, const char *tarball, gsize tarball_len,
                              char *checksum_text, char *signature_text) {
    MockServer *server = g_new0(MockServer, 1);
    server->listener = g_socket_listener_new();
    GError *err = NULL;
    server->port = g_socket_listener_add_any_inet_port(server->listener, NULL, &err);
    if (server->port == 0) {
        if (err) g_error_free(err);
        fprintf(stderr, "FAIL listen\n");
        failures++;
        g_object_unref(server->listener);
        g_free(server->release_json);
        g_free(server->checksum_text);
        g_free(server->signature_text);
        g_free(server);
        return NULL;
    }
    server->release_json = release_json;
    server->tarball = (char *)tarball;
    server->tarball_len = tarball_len;
    server->checksum_text = checksum_text;
    server->signature_text = signature_text;
    server->thread = g_thread_new("mock-updater", mock_thread, server);
    return server;
}

static void mock_stop(MockServer *srv) {
    if (srv == NULL) return;
    if (srv->listener != NULL) {
        g_atomic_int_set(&srv->stop, 1);
        GSocketClient *client = g_socket_client_new();
        GError *error = NULL;
        GSocketConnection *wake = g_socket_client_connect_to_host(client, "127.0.0.1", srv->port,
                                                                  NULL, &error);
        if (wake != NULL) g_object_unref(wake);
        if (error) g_error_free(error);
        g_object_unref(client);
    }
    if (srv->thread != NULL) g_thread_join(srv->thread);
    if (srv->listener != NULL) {
        g_socket_listener_close(srv->listener);
        g_object_unref(srv->listener);
    }
    g_free(srv->release_json);
    g_free(srv->checksum_text);
    g_free(srv->signature_text);
    g_free(srv);
}

typedef struct {
    GMainLoop *loop;
    gboolean done;
    UpdateRelease *release;
    char *error;
    char *path;
} WaitCtx;

static gboolean quit_loop(gpointer data) {
    g_main_loop_quit((GMainLoop *)data);
    return G_SOURCE_REMOVE;
}

static void on_check(UpdateRelease *release, const char *error, gpointer data) {
    WaitCtx *ctx = data;
    ctx->done = TRUE;
    ctx->release = release;
    g_free(ctx->error);
    ctx->error = g_strdup(error ? error : "");
    if (ctx->loop) g_main_loop_quit(ctx->loop);
}

static void on_download(const char *path, const char *error, gpointer data) {
    WaitCtx *ctx = data;
    ctx->done = TRUE;
    g_free(ctx->path);
    ctx->path = g_strdup(path ? path : "");
    g_free(ctx->error);
    ctx->error = g_strdup(error ? error : "");
    if (ctx->loop) g_main_loop_quit(ctx->loop);
}

static void ctx_clear(WaitCtx *ctx) {
    if (ctx->release) updater_release_free(ctx->release);
    ctx->release = NULL;
    g_clear_pointer(&ctx->path, g_free);
    g_clear_pointer(&ctx->error, g_free);
    ctx->done = FALSE;
}

static void wait_done(WaitCtx *ctx) {
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    ctx->loop = loop;
    if (!ctx->done) {
        guint id = g_timeout_add(5000, quit_loop, loop);
        g_main_loop_run(loop);
        g_source_remove(id);
    }
    ctx->loop = NULL;
    g_main_loop_unref(loop);
}

static char *release_json_for_port(guint16 port, gboolean with_signature) {
    char *sig_asset = g_strdup("");
    if (with_signature) {
        g_free(sig_asset);
        sig_asset = g_strdup_printf(
            "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz.sha256.sig\","
            "\"browser_download_url\":\"http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz.sha256.sig\"},",
            port);
    }
    char *json = g_strdup_printf(
        "["
        "{\"tag_name\":\"linux-v9.9.10-beta.1\",\"prerelease\":true,\"draft\":false,"
        "\"html_url\":\"https://example.com/beta\",\"assets\":[]},"
        "{\"tag_name\":\"linux-v9.9.8\",\"prerelease\":false,\"draft\":false,"
        "\"html_url\":\"https://example.com/old\",\"assets\":[]},"
        "{\"tag_name\":\"linux-v9.9.9\",\"name\":\"Search for Linux 9.9.9\",\"prerelease\":false,"
        "\"draft\":false,\"html_url\":\"https://github.com/zopyx/Search/releases/tag/linux-v9.9.9\","
        "\"body\":\"Notes\",\"assets\":["
        "{\"name\":\"search-macos-9.9.9.zip\",\"browser_download_url\":\"http://127.0.0.1:%u/mac.zip\",\"size\":5},"
        "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz.sha256\",\"browser_download_url\":\"http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz.sha256\",\"size\":68},"
        "%s"
        "{\"name\":\"search-linux-9.9.9-x86_64.tar.gz\",\"browser_download_url\":\"http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz\",\"size\":17}"
        "]}"
        "]",
        port, port, sig_asset, port);
    g_free(sig_asset);
    return json;
}

static void test_mock_http(void) {
    const char *tarball_bytes = "fake tarball data";
    gsize tarball_len = strlen(tarball_bytes);
    char *sha = updater_sha256_hex(tarball_bytes, tarball_len);
    char *checksum = g_strdup_printf("%s  search-linux-9.9.9-x86_64.tar.gz\n", sha);
    char *pub = key_public_hex(TEST_PRIV_HEX);
    char *sig = sign_base64(TEST_PRIV_HEX, checksum);

    // Bind the server first, then build release JSON carrying its port.
    MockServer *server = mock_start(NULL, tarball_bytes, tarball_len, g_strdup(checksum),
                                    g_strdup(sig));
    if (server == NULL) {
        g_free(sha);
        g_free(checksum);
        g_free(sig);
        g_free(pub);
        return;
    }
    g_free(server->release_json);
    server->release_json = release_json_for_port(server->port, TRUE);

    char *api_url = g_strdup_printf("http://127.0.0.1:%u/releases?per_page=30", server->port);
    UpdateClient *client = update_client_new();
    update_client_set_allow_http_loopback(client, TRUE);
    update_client_set_signing_key_hex(client, pub);
    EXPECT(update_client_get_require_signature(client), "signature policy on by default");

    WaitCtx ctx = {0};
    update_client_check(client, api_url, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.done, "check callback fired");
    EXPECT(ctx.error == NULL || ctx.error[0] == '\0', "check has no error");
    EXPECT(ctx.release != NULL, "release parsed over HTTP");
    if (ctx.release != NULL) {
        EXPECT(g_strcmp0(ctx.release->version, "9.9.9") == 0,
               "stable channel skips the beta release in the list");
        EXPECT(updater_version_is_newer(ctx.release->version, updater_version()),
               "mock release is newer than this build");
        char *want_url = g_strdup_printf(
            "http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz", server->port);
        char *want_sha = g_strdup_printf(
            "http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz.sha256", server->port);
        char *want_sig = g_strdup_printf(
            "http://127.0.0.1:%u/search-linux-9.9.9-x86_64.tar.gz.sha256.sig", server->port);
        EXPECT(g_strcmp0(ctx.release->asset_url, want_url) == 0, "asset URL selected");
        EXPECT(g_strcmp0(ctx.release->checksum_url, want_sha) == 0, "checksum URL selected");
        EXPECT(g_strcmp0(ctx.release->signature_url, want_sig) == 0, "signature URL selected");
        g_free(want_url);
        g_free(want_sha);
        g_free(want_sig);
    }
    EXPECT(g_atomic_int_get(&server->requests) == 1, "one check request");
    ctx_clear(&ctx);

    // Beta channel offers the prerelease from the same list.
    UpdatePolicy beta_policy = {UPDATE_CHANNEL_BETA, NULL};
    update_client_check_policy(client, api_url, &beta_policy, updater_version(), on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL && g_strcmp0(ctx.release->version, "9.9.10-beta.1") == 0,
           "beta channel selects the prerelease over HTTP");
    ctx_clear(&ctx);
    EXPECT(g_atomic_int_get(&server->requests) == 2, "beta check request counted");

    // Re-check to get the stable release for the download tests.
    update_client_check(client, api_url, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL && g_strcmp0(ctx.release->version, "9.9.9") == 0,
           "stable release for download");
    EXPECT(g_atomic_int_get(&server->requests) == 3, "stable re-check request counted");

    // Download: checksum, signature, tarball; verified and saved.
    char *dir = g_dir_make_tmp("search-updater-test-XXXXXX", NULL);
    if (ctx.release != NULL) {
        UpdateRelease *rel = ctx.release;
        ctx.release = NULL;
        ctx_clear(&ctx);
        update_client_download(client, rel, dir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.done, "download callback fired");
        EXPECT(ctx.error == NULL || ctx.error[0] == '\0', "download has no error");
        EXPECT(ctx.path != NULL && ctx.path[0] != '\0', "download path reported");
        if (ctx.path != NULL && ctx.path[0] != '\0') {
            EXPECT(g_str_has_prefix(ctx.path, dir), "saved under destination dir");
            char *contents = NULL;
            gsize len = 0;
            EXPECT(g_file_get_contents(ctx.path, &contents, &len, NULL), "saved file readable");
            EXPECT(len == (gsize)tarball_len && contents != NULL &&
                       memcmp(contents, tarball_bytes, tarball_len) == 0,
                   "saved tarball content matches");
            EXPECT(updater_sha256_matches(contents ? contents : "", len, sha),
                   "saved tarball checksum matches");
            g_free(contents);
            g_remove(ctx.path);
        }
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    EXPECT(g_atomic_int_get(&server->requests) == 6, "checksum + signature + tarball requests");
    g_free(dir);
    ctx_clear(&ctx);
    update_client_free(client);
    g_free(api_url);
    mock_stop(server);

    // Bad signature (signed by another key): reject and leave no file behind.
    MockServer *badsig = mock_start(NULL, tarball_bytes, tarball_len, g_strdup(checksum),
                                    sign_base64(OTHER_PRIV_HEX, checksum));
    g_free(badsig->release_json);
    badsig->release_json = release_json_for_port(badsig->port, TRUE);
    char *bad_api = g_strdup_printf("http://127.0.0.1:%u/releases?per_page=30", badsig->port);
    UpdateClient *client2 = update_client_new();
    update_client_set_allow_http_loopback(client2, TRUE);
    update_client_set_signing_key_hex(client2, pub);
    update_client_check(client2, bad_api, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL, "bad-signature release parsed");
    if (ctx.release != NULL) {
        UpdateRelease *rel = ctx.release;
        ctx.release = NULL;
        ctx_clear(&ctx);
        char *bdir = g_dir_make_tmp("search-updater-badsig-XXXXXX", NULL);
        update_client_download(client2, rel, bdir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.error != NULL && strstr(ctx.error, "signature") != NULL,
               "invalid signature reported");
        EXPECT(ctx.path == NULL || ctx.path[0] == '\0', "no path on bad signature");
        char *expected_path = g_build_filename(bdir, "search-linux-9.9.9-x86_64.tar.gz", NULL);
        EXPECT(!g_file_test(expected_path, G_FILE_TEST_EXISTS), "bad signature saves nothing");
        g_free(expected_path);
        g_free(bdir);
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    update_client_free(client2);
    g_free(bad_api);
    mock_stop(badsig);

    // Unsigned release: refused while the signature policy is on, accepted
    // (SHA-256 only) when the policy is switched off.
    MockServer *unsigned_server = mock_start(NULL, tarball_bytes, tarball_len,
                                             g_strdup(checksum), NULL);
    g_free(unsigned_server->release_json);
    unsigned_server->release_json = release_json_for_port(unsigned_server->port, FALSE);
    char *unsigned_api = g_strdup_printf("http://127.0.0.1:%u/releases?per_page=30",
                                         unsigned_server->port);
    UpdateClient *client3 = update_client_new();
    update_client_set_allow_http_loopback(client3, TRUE);
    char *udir = g_dir_make_tmp("search-updater-unsigned-XXXXXX", NULL);
    update_client_check(client3, unsigned_api, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL && ctx.release->signature_url == NULL, "unsigned release parsed");
    if (ctx.release != NULL) {
        UpdateRelease *rel = ctx.release;
        ctx.release = NULL;
        ctx_clear(&ctx);
        update_client_download(client3, rel, udir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.error != NULL && strstr(ctx.error, "signed checksum") != NULL,
               "unsigned release refused by policy");
        EXPECT(ctx.path == NULL || ctx.path[0] == '\0', "unsigned refusal saves nothing");
        char *expected_path = g_build_filename(udir, "search-linux-9.9.9-x86_64.tar.gz", NULL);
        EXPECT(!g_file_test(expected_path, G_FILE_TEST_EXISTS), "no file on unsigned refusal");
        g_free(expected_path);

        // With the policy off, the same release verifies by SHA-256 only.
        update_client_set_require_signature(client3, FALSE);
        ctx_clear(&ctx);
        update_client_download(client3, rel, udir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.error == NULL || ctx.error[0] == '\0', "unsigned allowed with policy off");
        EXPECT(ctx.path != NULL && g_str_has_prefix(ctx.path, udir), "unsigned tarball saved");
        if (ctx.path != NULL && ctx.path[0] != '\0') g_remove(ctx.path);
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    update_client_free(client3);
    g_free(udir);
    g_free(unsigned_api);
    mock_stop(unsigned_server);

    // Signed checksum over a different hash: SHA-256 mismatch, nothing saved.
    MockServer *bad = mock_start(NULL, tarball_bytes, tarball_len, NULL, NULL);
    char *bad_checksum = g_strdup(
        "0000000000000000000000000000000000000000000000000000000000000000  search-linux-9.9.9-x86_64.tar.gz\n");
    g_free(bad->checksum_text);
    bad->checksum_text = g_strdup(bad_checksum);
    g_free(bad->signature_text);
    bad->signature_text = sign_base64(TEST_PRIV_HEX, bad_checksum);
    g_free(bad->release_json);
    bad->release_json = release_json_for_port(bad->port, TRUE);
    char *badsha_api = g_strdup_printf("http://127.0.0.1:%u/releases?per_page=30", bad->port);
    UpdateClient *client4 = update_client_new();
    update_client_set_allow_http_loopback(client4, TRUE);
    update_client_set_signing_key_hex(client4, pub);
    update_client_check(client4, badsha_api, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL, "bad server release parsed");
    if (ctx.release != NULL) {
        UpdateRelease *rel = ctx.release;
        ctx.release = NULL;
        ctx_clear(&ctx);
        char *bdir = g_dir_make_tmp("search-updater-badsha-XXXXXX", NULL);
        update_client_download(client4, rel, bdir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.error != NULL && strstr(ctx.error, "SHA-256 mismatch") != NULL,
               "mismatched checksum reported");
        EXPECT(ctx.path == NULL || ctx.path[0] == '\0', "no path on checksum mismatch");
        char *expected_path = g_build_filename(bdir, "search-linux-9.9.9-x86_64.tar.gz", NULL);
        EXPECT(!g_file_test(expected_path, G_FILE_TEST_EXISTS), "tampered file not saved");
        g_free(expected_path);
        g_free(bdir);
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    update_client_free(client4);
    g_free(badsha_api);
    mock_stop(bad);
    g_free(bad_checksum);

    // Plain HTTP loopback is refused unless explicitly allowed for tests.
    UpdateClient *strict = update_client_new();
    WaitCtx refused = {0};
    update_client_check(strict, unsigned_api, on_check, &refused);
    EXPECT(refused.done && refused.error != NULL && strstr(refused.error, "Unsafe") != NULL,
           "unsafe http refused");
    update_client_free(strict);

    g_free(sha);
    g_free(checksum);
    g_free(sig);
    g_free(pub);
    ctx_clear(&ctx);
}

// ── installation of a verified release tarball ─────────────────────────────

static gboolean make_release_tarball(const char *workdir, const char *version, gboolean with_bin,
                                     char **tarball_out) {
    char *top = g_strdup_printf("search-linux-%s-x86_64", version);
    char *topdir = g_build_filename(workdir, top, NULL);
    if (g_mkdir_with_parents(topdir, 0755) != 0) {
        g_free(top);
        g_free(topdir);
        return FALSE;
    }
    char *bin_path = g_build_filename(topdir, "search.bin", NULL);
    char *launcher_path = g_build_filename(topdir, "search", NULL);
    char *desktop_path = g_build_filename(topdir, "install-desktop.sh", NULL);
    char *update_path = g_build_filename(topdir, "install-update.sh", NULL);
    if (with_bin) g_file_set_contents(bin_path, "#!/bin/sh\necho search\n", -1, NULL);
    g_file_set_contents(launcher_path, "#!/bin/sh\nexec ./search.bin \"$@\"\n", -1, NULL);
    g_file_set_contents(desktop_path, "#!/bin/sh\necho desktop\n", -1, NULL);
    g_file_set_contents(update_path, "#!/bin/sh\necho update\n", -1, NULL);
    g_chmod(launcher_path, 0755);
    g_free(bin_path);
    g_free(launcher_path);
    g_free(desktop_path);
    g_free(update_path);
    char *tarball = g_strdup_printf("%s/search-linux-%s-x86_64.tar.gz", workdir, version);
    const char *argv[] = {"tar", "-czf", tarball, "-C", workdir, top, NULL};
    gint status = 0;
    gchar *out = NULL, *err_out = NULL;
    GError *spawn_error = NULL;
    gboolean spawned = g_spawn_sync(NULL, (gchar **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL,
                                    &out, &err_out, &status, &spawn_error);
    g_free(top);
    g_free(topdir);
    if (!spawned || !g_spawn_check_wait_status(status, NULL)) {
        fprintf(stderr, "tar failed: spawned=%d status=%d error=%s stderr=%s\n", spawned, status,
                spawn_error ? spawn_error->message : "none", err_out ? err_out : "");
        if (spawn_error != NULL) g_error_free(spawn_error);
        g_free(out);
        g_free(err_out);
        g_free(tarball);
        return FALSE;
    }
    g_free(out);
    g_free(err_out);
    *tarball_out = tarball;
    return TRUE;
}

static void remove_dir_tree(const char *path) {
    const char *argv[] = {"rm", "-rf", path, NULL};
    g_spawn_sync(NULL, (gchar **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, NULL,
                 NULL);
}

static void test_install(void) {
    char *work = g_dir_make_tmp("search-install-test-XXXXXX", NULL);
    char *root = g_build_filename(work, "install", NULL);
    char *v1 = NULL, *v2 = NULL, *v3 = NULL, *nobin = NULL;
    EXPECT(make_release_tarball(work, "1.2.3", TRUE, &v1), "tarball 1.2.3 created");
    EXPECT(make_release_tarball(work, "1.2.4", TRUE, &v2), "tarball 1.2.4 created");
    EXPECT(make_release_tarball(work, "1.2.5", TRUE, &v3), "tarball 1.2.5 created");
    EXPECT(make_release_tarball(work, "1.2.6", FALSE, &nobin), "tarball without bin created");

    if (v1 != NULL && v2 != NULL && v3 != NULL && nobin != NULL) {
        GError *error = NULL;
        char *launcher = NULL;
        gboolean first_ok = updater_install_tarball(v1, "1.2.3", root, &launcher, &error);
        if (!first_ok && error != NULL)
            fprintf(stderr, "install 1.2.3 error: %s\n", error->message);
        EXPECT(first_ok, "install 1.2.3");
        EXPECT(error == NULL, "no install error for 1.2.3");
        EXPECT(launcher != NULL && g_str_has_suffix(launcher, "current/search"),
               "launcher reported under current/");
        EXPECT(launcher != NULL && g_file_test(launcher, G_FILE_TEST_IS_REGULAR),
               "installed launcher exists");
        char *current = g_build_filename(root, "current", NULL);
        char *target = g_file_read_link(current, NULL);
        EXPECT(g_strcmp0(target, "versions/1.2.3") == 0, "current points at versions/1.2.3");
        char *installed_bin = g_build_filename(root, "versions", "1.2.3", "search.bin", NULL);
        EXPECT(g_file_test(installed_bin, G_FILE_TEST_IS_REGULAR), "installed search.bin exists");
        struct stat st;
        EXPECT(g_stat(installed_bin, &st) == 0 && (st.st_mode & S_IXUSR) != 0,
               "installed search.bin is executable");
        char *installed_update = g_build_filename(root, "versions", "1.2.3", "install-update.sh", NULL);
        EXPECT(g_stat(installed_update, &st) == 0 && (st.st_mode & S_IXUSR) != 0,
               "installed install-update.sh is executable");
        g_free(installed_update);
        char *bin_link = g_build_filename(root, "bin", "search", NULL);
        EXPECT(g_file_test(bin_link, G_FILE_TEST_IS_SYMLINK), "bin/search symlink created");
        EXPECT(g_file_test(bin_link, G_FILE_TEST_EXISTS), "bin/search resolves");
        g_free(bin_link);
        g_free(installed_bin);
        g_free(target);
        g_free(current);
        g_free(launcher);

        // Second version switches current and keeps the previous one.
        error = NULL;
        EXPECT(updater_install_tarball(v2, "1.2.4", root, NULL, &error), "install 1.2.4");
        EXPECT(error == NULL, "no install error for 1.2.4");
        current = g_build_filename(root, "current", NULL);
        target = g_file_read_link(current, NULL);
        EXPECT(g_strcmp0(target, "versions/1.2.4") == 0, "current switched to 1.2.4");
        char *keep_old = g_build_filename(root, "versions", "1.2.3", NULL);
        EXPECT(g_file_test(keep_old, G_FILE_TEST_IS_DIR), "previous version kept for rollback");
        g_free(keep_old);
        g_free(target);
        g_free(current);

        // Third version prunes the oldest, keeps the previous.
        error = NULL;
        EXPECT(updater_install_tarball(v3, "1.2.5", root, NULL, &error), "install 1.2.5");
        EXPECT(error == NULL, "no install error for 1.2.5");
        char *pruned = g_build_filename(root, "versions", "1.2.3", NULL);
        char *kept = g_build_filename(root, "versions", "1.2.4", NULL);
        char *newest = g_build_filename(root, "versions", "1.2.5", NULL);
        EXPECT(!g_file_test(pruned, G_FILE_TEST_EXISTS), "oldest version pruned");
        EXPECT(g_file_test(kept, G_FILE_TEST_IS_DIR), "previous version kept");
        EXPECT(g_file_test(newest, G_FILE_TEST_IS_DIR), "newest version installed");
        g_free(pruned);
        g_free(kept);
        g_free(newest);

        // A tarball without search.bin is refused.
        error = NULL;
        EXPECT(!updater_install_tarball(nobin, "1.2.6", root, NULL, &error),
               "tarball without search.bin refused");
        EXPECT(error != NULL && strstr(error->message, "search.bin") != NULL,
               "missing search.bin reported");
        g_clear_error(&error);

        // Unsafe version strings and missing tarballs are refused.
        error = NULL;
        EXPECT(!updater_install_tarball(v1, "../evil", root, NULL, &error), "unsafe version refused");
        g_clear_error(&error);
        error = NULL;
        EXPECT(!updater_install_tarball(v1, "", root, NULL, &error), "empty version refused");
        g_clear_error(&error);
        error = NULL;
        EXPECT(!updater_install_tarball("/nonexistent/file.tar.gz", "1.2.3", root, NULL, &error),
               "missing tarball refused");
        EXPECT(error != NULL, "missing tarball reported");
        g_clear_error(&error);
    }

    g_free(v1);
    g_free(v2);
    g_free(v3);
    g_free(nobin);
    g_free(root);
    remove_dir_tree(work);
    g_free(work);
}

int main(void) {
    test_versions();
    test_parse();
    test_policy_selection();
    test_signatures();
    test_checksum();
    test_mock_http();
    test_install();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("updater: all passed\n");
    return 0;
}
