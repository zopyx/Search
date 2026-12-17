#include "updater.h"

#include <gio/gio.h>
#include <glib.h>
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

static void test_versions(void) {
    EXPECT(updater_version_compare("0.0.1", "0.0.2") < 0, "0.0.1 older than 0.0.2");
    EXPECT(updater_version_compare("0.0.2", "0.0.1") > 0, "0.0.2 newer than 0.0.1");
    EXPECT(updater_version_compare("0.0.1", "0.0.1") == 0, "equal versions");
    EXPECT(updater_version_compare("1.0.0", "1.0") == 0, "missing patch equals zero");
    EXPECT(updater_version_compare("0.10.0", "0.9.9") > 0, "numeric, not lexical");
    EXPECT(updater_version_compare("2.0.0", "1.99.99") > 0, "major wins");
    EXPECT(updater_version_compare("1.2.3+build.5", "1.2.3") == 0, "build metadata ignored");
    EXPECT(updater_version_compare("1.0.0", "1.0.0-beta") > 0, "release beats prerelease");
    EXPECT(updater_version_compare("1.0.0-alpha", "1.0.0-beta") < 0, "prerelease names");
    EXPECT(updater_version_compare("1.0.0-alpha.2", "1.0.0-alpha.10") < 0, "numeric prerelease");
    EXPECT(updater_version_compare("1.0.0-1", "1.0.0-alpha") < 0, "numeric prerelease lower");
    EXPECT(updater_version_compare("v0.0.2", "0.0.1") > 0, "leading v accepted");
    EXPECT(updater_version_is_newer("0.0.2", "0.0.1"), "is_newer");
    EXPECT(!updater_version_is_newer("0.0.1", "0.0.1"), "same is not newer");

    char *v = updater_version_from_tag("linux-v1.2.3");
    EXPECT(g_strcmp0(v, "1.2.3") == 0, "linux tag version");
    g_free(v);
    v = updater_version_from_tag("linux-v0.0.2-rc.1");
    EXPECT(g_strcmp0(v, "0.0.2-rc.1") == 0, "linux prerelease tag");
    g_free(v);
    EXPECT(updater_version_from_tag("v1.2.3") == NULL, "mac tag ignored");
    EXPECT(updater_version_from_tag("linux-v") == NULL, "empty linux tag invalid");
    EXPECT(updater_version_from_tag("linux-vnope") == NULL, "non-version tag invalid");
    EXPECT(updater_version_from_tag(NULL) == NULL, "NULL tag invalid");
}

static const char *SAMPLE_JSON =
    "{\n"
    "  \"tag_name\": \"linux-v0.0.2\",\n"
    "  \"name\": \"Search for Linux 0.0.2\",\n"
    "  \"html_url\": \"https://github.com/zopyx/Search/releases/tag/linux-v0.0.2\",\n"
    "  \"body\": \"Line one\\nLine \\\"two\\\" \\u00e4\",\n"
    "  \"assets\": [\n"
    "    {\"name\": \"search-macos-0.0.2.zip\", \"browser_download_url\": \"https://example.com/mac.zip\", \"size\": 99},\n"
    "    {\"name\": \"search-linux-0.0.2-x86_64.tar.gz.sha256\", \"browser_download_url\": \"https://example.com/search-linux-0.0.2-x86_64.tar.gz.sha256\", \"size\": 90},\n"
    "    {\"name\": \"search-linux-0.0.2-arm64.tar.gz\", \"browser_download_url\": \"https://example.com/arm64.tar.gz\", \"size\": 88},\n"
    "    {\"name\": \"search-linux-0.0.2-x86_64.tar.gz\", \"browser_download_url\": \"https://example.com/search-linux-0.0.2-x86_64.tar.gz\", \"size\": 12345}\n"
    "  ]\n"
    "}";

static void test_parse(void) {
    UpdateRelease *rel = updater_release_parse(SAMPLE_JSON, strlen(SAMPLE_JSON));
    EXPECT(rel != NULL, "sample release parses");
    if (rel != NULL) {
        EXPECT(g_strcmp0(rel->tag_name, "linux-v0.0.2") == 0, "tag");
        EXPECT(g_strcmp0(rel->version, "0.0.2") == 0, "version from tag");
        EXPECT(g_strcmp0(rel->name, "Search for Linux 0.0.2") == 0, "release name");
        EXPECT(g_strcmp0(rel->release_url,
                         "https://github.com/zopyx/Search/releases/tag/linux-v0.0.2") == 0,
               "release url");
        EXPECT(strstr(rel->notes, "Line one\nLine \"two\"") != NULL, "notes unescaped");
        EXPECT(strstr(rel->notes, "\xc3\xa4") != NULL, "unicode escape decoded");
        EXPECT(g_strcmp0(rel->asset_name, "search-linux-0.0.2-x86_64.tar.gz") == 0,
               "x86_64 tarball selected");
        EXPECT(g_strcmp0(rel->asset_url,
                         "https://example.com/search-linux-0.0.2-x86_64.tar.gz") == 0,
               "tarball url selected");
        EXPECT(g_strcmp0(rel->checksum_name,
                         "search-linux-0.0.2-x86_64.tar.gz.sha256") == 0,
               "checksum asset selected");
        EXPECT(g_strcmp0(rel->checksum_url,
                         "https://example.com/search-linux-0.0.2-x86_64.tar.gz.sha256") == 0,
               "checksum url selected");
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
        EXPECT(rel->asset_size == 0, "missing size is zero");
        EXPECT(g_strcmp0(rel->name, "1.0.0") == 0, "name falls back to version");
        updater_release_free(rel);
    }

    // Release without a Linux tag is not an update for this port.
    const char *mac = "{\"tag_name\":\"v1.0.30\",\"assets\":[]}";
    EXPECT(updater_release_parse(mac, strlen(mac)) == NULL, "mac release rejected");

    // Malformed or truncated JSON is rejected.
    const char *bad = "{\"tag_name\":\"linux-v0.0.2\",\"assets\":[";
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
        if (strstr(buf, " /latest ") != NULL) {
            body = srv->release_json;
            body_len = strlen(body);
            type = "application/json";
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

static char *release_json_for_port(guint16 port) {
    return g_strdup_printf(
        "{\"tag_name\":\"linux-v0.0.2\",\"name\":\"Search for Linux 0.0.2\","
        "\"html_url\":\"https://github.com/zopyx/Search/releases/tag/linux-v0.0.2\","
        "\"body\":\"Notes\",\"assets\":["
        "{\"name\":\"search-macos-0.0.2.zip\",\"browser_download_url\":\"http://127.0.0.1:%u/mac.zip\",\"size\":5},"
        "{\"name\":\"search-linux-0.0.2-x86_64.tar.gz.sha256\",\"browser_download_url\":\"http://127.0.0.1:%u/search-linux-0.0.2-x86_64.tar.gz.sha256\",\"size\":68},"
        "{\"name\":\"search-linux-0.0.2-x86_64.tar.gz\",\"browser_download_url\":\"http://127.0.0.1:%u/search-linux-0.0.2-x86_64.tar.gz\",\"size\":17}"
        "]}",
        port, port, port);
}

static void test_mock_http(void) {
    const char *tarball_bytes = "fake tarball data";
    gsize tarball_len = strlen(tarball_bytes);
    char *sha = updater_sha256_hex(tarball_bytes, tarball_len);
    char *checksum = g_strdup_printf("%s  search-linux-0.0.2-x86_64.tar.gz\n", sha);

    // Bind the server first, then build release JSON carrying its port.
    MockServer *server = g_new0(MockServer, 1);
    server->listener = g_socket_listener_new();
    GError *err = NULL;
    server->port = g_socket_listener_add_any_inet_port(server->listener, NULL, &err);
    if (server->port == 0) {
        if (err) g_error_free(err);
        fprintf(stderr, "FAIL listen\n");
        failures++;
        g_object_unref(server->listener);
        g_free(server);
        g_free(sha);
        g_free(checksum);
        return;
    }
    server->release_json = release_json_for_port(server->port);
    server->tarball = (char *)tarball_bytes;
    server->tarball_len = tarball_len;
    server->checksum_text = checksum;
    server->thread = g_thread_new("mock-updater", mock_thread, server);

    char *api_url = g_strdup_printf("http://127.0.0.1:%u/latest", server->port);
    UpdateClient *client = update_client_new();
    update_client_set_allow_http_loopback(client, TRUE);

    WaitCtx ctx = {0};
    update_client_check(client, api_url, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.done, "check callback fired");
    EXPECT(ctx.error == NULL || ctx.error[0] == '\0', "check has no error");
    EXPECT(ctx.release != NULL, "release parsed over HTTP");
    if (ctx.release != NULL) {
        EXPECT(g_strcmp0(ctx.release->version, "0.0.2") == 0, "mock release version");
        EXPECT(updater_version_is_newer(ctx.release->version, updater_version()),
               "mock release is newer than this build");
        char *want_url = g_strdup_printf(
            "http://127.0.0.1:%u/search-linux-0.0.2-x86_64.tar.gz", server->port);
        char *want_sha = g_strdup_printf(
            "http://127.0.0.1:%u/search-linux-0.0.2-x86_64.tar.gz.sha256", server->port);
        EXPECT(g_strcmp0(ctx.release->asset_url, want_url) == 0, "asset URL selected");
        EXPECT(g_strcmp0(ctx.release->checksum_url, want_sha) == 0, "checksum URL selected");
        g_free(want_url);
        g_free(want_sha);
    }
    EXPECT(g_atomic_int_get(&server->requests) == 1, "one check request");

    // Download the tarball and verify it lands in the destination folder.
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
            // Remove the good copy so the tampered run can check the name is absent.
            g_remove(ctx.path);
        }
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    EXPECT(g_atomic_int_get(&server->requests) == 3, "checksum + tarball requests");

    // Tampered checksum: fail and leave no file behind.
    MockServer *bad = g_new0(MockServer, 1);
    bad->listener = g_socket_listener_new();
    bad->port = g_socket_listener_add_any_inet_port(bad->listener, NULL, NULL);
    char *bad_checksum = g_strdup(
        "0000000000000000000000000000000000000000000000000000000000000000  search-linux-0.0.2-x86_64.tar.gz\n");
    bad->release_json = release_json_for_port(bad->port);
    bad->tarball = (char *)tarball_bytes;
    bad->tarball_len = tarball_len;
    bad->checksum_text = bad_checksum;
    bad->thread = g_thread_new("mock-updater-bad", mock_thread, bad);
    char *bad_api = g_strdup_printf("http://127.0.0.1:%u/latest", bad->port);
    update_client_check(client, bad_api, on_check, &ctx);
    wait_done(&ctx);
    EXPECT(ctx.release != NULL, "bad server release parsed");
    if (ctx.release != NULL) {
        UpdateRelease *rel = ctx.release;
        ctx.release = NULL;
        ctx_clear(&ctx);
        update_client_download(client, rel, dir, on_download, &ctx);
        wait_done(&ctx);
        EXPECT(ctx.error != NULL && strstr(ctx.error, "SHA-256 mismatch") != NULL,
               "mismatched checksum reported");
        EXPECT(ctx.path == NULL || ctx.path[0] == '\0', "no path on checksum mismatch");
        char *expected_path = g_build_filename(dir, "search-linux-0.0.2-x86_64.tar.gz", NULL);
        EXPECT(!g_file_test(expected_path, G_FILE_TEST_EXISTS), "tampered file not saved");
        g_free(expected_path);
        ctx_clear(&ctx);
        updater_release_free(rel);
    }
    g_free(bad_api);
    mock_stop(bad);
    g_free(bad_checksum);

    // Plain HTTP loopback is refused unless explicitly allowed for tests.
    UpdateClient *strict = update_client_new();
    WaitCtx refused = {0};
    update_client_check(strict, api_url, on_check, &refused);
    EXPECT(refused.done && refused.error != NULL && strstr(refused.error, "Unsafe") != NULL,
           "unsafe http refused");
    update_client_free(strict);

    update_client_free(client);
    g_free(api_url);
    mock_stop(server);
    g_free(sha);
    g_free(checksum);
    g_free(dir);
    ctx_clear(&ctx);
}

int main(void) {
    test_versions();
    test_parse();
    test_checksum();
    test_mock_http();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("updater: all passed\n");
    return 0;
}
