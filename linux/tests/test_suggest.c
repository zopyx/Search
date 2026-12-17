#include "suggest.h"

#include <gio/gio.h>
#include <glib.h>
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

static void expect_word(GPtrArray *words, guint index, const char *expected) {
    const char *got = index < words->len ? g_ptr_array_index(words, index) : NULL;
    if (g_strcmp0(got, expected) != 0) {
        fprintf(stderr, "FAIL word %u: got %s, want %s\n", index, got ? got : "(null)", expected);
        failures++;
    }
}

static void test_endpoints(void) {
    Engine engines[] = {ENGINE_GOOGLE, ENGINE_DUCKDUCKGO, ENGINE_BING, ENGINE_ECOSIA,
                        ENGINE_STARTPAGE, ENGINE_KAGI, ENGINE_BRAVE, ENGINE_QWANT};
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint i = 0; i < G_N_ELEMENTS(engines); i++) {
        const char *endpoint = suggest_endpoint_for_engine(engines[i]);
        EXPECT(endpoint != NULL, "endpoint exists");
        if (endpoint) {
            EXPECT(g_str_has_prefix(endpoint, "https://"), "endpoint is https");
            EXPECT(strstr(endpoint, "%s") != NULL, "endpoint has %s");
            EXPECT(!g_hash_table_contains(seen, endpoint), "endpoint is unique");
            g_hash_table_add(seen, (gpointer)endpoint);
        }
    }
    EXPECT(g_hash_table_size(seen) == 8, "all eight engines have an endpoint");
    g_hash_table_unref(seen);

    // Only https, except a loopback test endpoint.
    char *url = suggest_query_url("a b", "https://example.com/s?q=%s", FALSE);
    EXPECT(g_strcmp0(url, "https://example.com/s?q=a%20b") == 0, "https url built");
    g_free(url);
    url = suggest_query_url("a b", "http://example.com/s?q=%s", TRUE);
    EXPECT(url == NULL, "plain http refused even in tests");
    g_free(url);
    url = suggest_query_url("a b", "http://127.0.0.1:8123/s?q=%s", TRUE);
    EXPECT(g_strcmp0(url, "http://127.0.0.1:8123/s?q=a%20b") == 0, "loopback http allowed in tests");
    g_free(url);
}

static void test_privacy(void) {
    const char *allowed[] = {"coffee", "hello world", "c++ tutorial", "weather in berlin",
                             "1.2.3", "grüße", "a-b_c", "what is 2+2", NULL};
    for (int i = 0; allowed[i]; i++) {
        if (!suggest_sendable(allowed[i])) {
            fprintf(stderr, "FAIL should be sendable: %s\n", allowed[i]);
            failures++;
        }
    }
    const char *blocked[] = {"https://example.com", "example.com", "localhost:3000",
                             "/etc/passwd",          "~/notes.txt", "./run.sh",
                             "../secret",            "C:\\Users\\me",
                             "user@example.com",     "mail me@example.com",
                             "abc123def456",         "123456789",
                             "4111-1111-1111-1111",  "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345",
                             "javascript:alert(1)",  "line\nbreak",
                             "this is a much too long query that should never be sent to any search engine because it is pasted text", NULL};
    for (int i = 0; blocked[i]; i++) {
        if (suggest_sendable(blocked[i])) {
            fprintf(stderr, "FAIL should be blocked: %s\n", blocked[i]);
            failures++;
        }
    }
    EXPECT(!suggest_sendable(NULL), "null is not sendable");
    EXPECT(!suggest_sendable("   "), "blank is not sendable");
    EXPECT(suggest_secret_like("abc123def456"), "mixed 12 chars secret-like");
    EXPECT(!suggest_secret_like("coffee"), "plain word not secret-like");
}

static void test_parse(void) {
    const char *google = "[\"coffee\",[\" coffee \",\"coffee shop\",\"Coffee Shop\",\"coffee\","
                         "\"\",\"coffee mug\",\"a\\nb\",\"a \\\"b\\\"\",\"caf\\u00e9\",\"coffee cake\"]]";
    GPtrArray *words = suggest_parse(google, strlen(google), "coffee", 8);
    EXPECT(words->len == 5, "open search parse count");
    expect_word(words, 0, "coffee shop");
    expect_word(words, 1, "coffee mug");
    expect_word(words, 2, "a \"b\"");
    expect_word(words, 3, "caf\xc3\xa9");
    expect_word(words, 4, "coffee cake");
    g_ptr_array_unref(words);

    words = suggest_parse(google, strlen(google), "coffee", 2);
    EXPECT(words->len == 2, "respects limit");
    g_ptr_array_unref(words);

    const char *phrases = "[{\"phrase\":\"coffee shop\"},{\"phrase\":\"coffee mug\"},{\"phrase\":\"coffee\"}]";
    words = suggest_parse(phrases, strlen(phrases), "coffee", 8);
    EXPECT(words->len == 2, "phrase list parse");
    expect_word(words, 0, "coffee shop");
    expect_word(words, 1, "coffee mug");
    g_ptr_array_unref(words);

    const char *broken = "{\"nope\":true}";
    words = suggest_parse(broken, strlen(broken), "coffee", 8);
    EXPECT(words->len == 0, "malformed json is empty");
    g_ptr_array_unref(words);

    words = suggest_parse("[\"x\",", 5, "x", 8);
    EXPECT(words->len == 0, "truncated json is empty");
    g_ptr_array_unref(words);
}

static void add_row(GPtrArray *rows, const char *text, const char *title, SuggestSource source) {
    g_ptr_array_add(rows, suggest_row_new(text, title, source));
}

static void test_merge(void) {
    GPtrArray *history = suggest_rows_new();
    add_row(history, "https://coffee.example/", "Coffee Shop", SUGGEST_SOURCE_HISTORY);
    add_row(history, "https://news.example/coffee", "News", SUGGEST_SOURCE_HISTORY);
    GPtrArray *bookmarks = suggest_rows_new();
    add_row(bookmarks, "https://example.com/coffee", "coffee", SUGGEST_SOURCE_BOOKMARK);
    add_row(bookmarks, "https://coffee.example/shop", "Coffee Shop", SUGGEST_SOURCE_BOOKMARK);
    GPtrArray *engine = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(engine, g_strdup("coffee shop"));
    g_ptr_array_add(engine, g_strdup("Coffee Shop"));
    g_ptr_array_add(engine, g_strdup("shop coffee"));
    g_ptr_array_add(engine, g_strdup("coffee"));

    GPtrArray *merged = suggest_merge("coffee", history, bookmarks, engine, 6);
    EXPECT(merged->len == 6, "merge keeps six");
    const char *expected[] = {"https://example.com/coffee", "https://coffee.example/",
                              "https://coffee.example/shop", "coffee shop",
                              "https://news.example/coffee", "shop coffee"};
    for (guint i = 0; i < 6 && i < merged->len; i++) {
        SuggestRow *row = g_ptr_array_index(merged, i);
        if (g_strcmp0(row->text, expected[i]) != 0) {
            fprintf(stderr, "FAIL merge row %u: got %s, want %s\n", i, row->text, expected[i]);
            failures++;
        }
    }
    SuggestRow *engine_row = merged->len > 3 ? g_ptr_array_index(merged, 3) : NULL;
    EXPECT(engine_row != NULL && engine_row->source == SUGGEST_SOURCE_ENGINE, "engine row marked");
    g_ptr_array_unref(merged);

    merged = suggest_merge("coffee", history, bookmarks, engine, 4);
    EXPECT(merged->len == 4, "merge respects limit");
    g_ptr_array_unref(merged);

    merged = suggest_merge("coffee", history, NULL, NULL, 8);
    EXPECT(merged->len == 2, "merge without engine");
    g_ptr_array_unref(merged);

    // A typo still ranks below an exact/prefix match.
    GPtrArray *typo_rows = suggest_rows_new();
    add_row(typo_rows, "https://cofee.example/exact", "Cofee Shop", SUGGEST_SOURCE_HISTORY);
    add_row(typo_rows, "https://example.com/coffee", "Coffee", SUGGEST_SOURCE_HISTORY);
    merged = suggest_merge("cofee", typo_rows, NULL, NULL, 8);
    EXPECT(merged->len == 2, "merge keeps typo row");
    if (merged->len == 2) {
        SuggestRow *first = g_ptr_array_index(merged, 0);
        EXPECT(g_strcmp0(first->text, "https://cofee.example/exact") == 0, "prefix beats typo");
    }
    g_ptr_array_unref(merged);
    g_ptr_array_unref(typo_rows);

    g_ptr_array_unref(history);
    g_ptr_array_unref(bookmarks);
    g_ptr_array_unref(engine);
}

// ── local mock HTTP endpoint ────────────────────────────────────────────────

typedef struct {
    GSocketListener *listener;
    guint16 port;
    GThread *thread;
    gint requests;
    gint delay_ms;
    gint stop;
} MockServer;

static const char *MOCK_BODY =
    "[\"q\",[\"coffee shop\",\"coffee mug\",\"coffee table\",\"coffee break\","
    "\"coffee bean\",\"coffee machine\",\"coffee grinder\",\"coffee cake\",\"coffee ninth\"]]";

static gpointer mock_thread(gpointer data) {
    MockServer *srv = data;
    for (;;) {
        GError *error = NULL;
        GSocketConnection *conn = g_socket_listener_accept(srv->listener, NULL, NULL, &error);
        if (conn == NULL) {
            if (error != NULL) g_error_free(error);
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
        if (srv->delay_ms > 0) g_usleep((gulong)srv->delay_ms * 1000);
        char *header = g_strdup_printf("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                       "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                                       strlen(MOCK_BODY));
        GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
        gsize written = 0;
        g_output_stream_write_all(out, header, strlen(header), &written, NULL, NULL);
        g_output_stream_write_all(out, MOCK_BODY, strlen(MOCK_BODY), &written, NULL, NULL);
        g_output_stream_flush(out, NULL, NULL);
        g_free(header);
        g_io_stream_close(G_IO_STREAM(conn), NULL, NULL);
        g_object_unref(conn);
    }
    return NULL;
}

static MockServer *mock_start(gint delay_ms) {
    MockServer *srv = g_new0(MockServer, 1);
    srv->listener = g_socket_listener_new();
    srv->delay_ms = delay_ms;
    GError *error = NULL;
    srv->port = g_socket_listener_add_any_inet_port(srv->listener, NULL, &error);
    if (srv->port == 0) {
        fprintf(stderr, "FAIL mock server listen: %s\n", error ? error->message : "unknown");
        if (error) g_error_free(error);
        failures++;
        return srv;
    }
    srv->thread = g_thread_new("mock-suggest", mock_thread, srv);
    return srv;
}

static void mock_stop(MockServer *srv) {
    if (srv == NULL) return;
    if (srv->listener != NULL) {
        g_atomic_int_set(&srv->stop, 1);
        // Wake the accept loop so the thread notices the stop flag.
        GSocketClient *client = g_socket_client_new();
        GError *error = NULL;
        GSocketConnection *wake = g_socket_client_connect_to_host(client, "127.0.0.1", srv->port, NULL, &error);
        if (wake != NULL) g_object_unref(wake);
        if (error != NULL) g_error_free(error);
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
    gboolean fired;
} Timeout;

static gboolean on_timeout(gpointer data) {
    Timeout *t = data;
    t->fired = TRUE;
    g_main_loop_quit(t->loop);
    return G_SOURCE_REMOVE;
}

static void run_for(guint ms) {
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    Timeout t = {loop, FALSE};
    g_timeout_add(ms, on_timeout, &t);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
}

typedef struct {
    GMainLoop *loop;
    int calls;
    char *asked;
    GPtrArray *words;
} CallbackCtx;

static void on_words(GPtrArray *words, const char *asked, gpointer data) {
    CallbackCtx *ctx = data;
    ctx->calls++;
    g_free(ctx->asked);
    ctx->asked = g_strdup(asked);
    if (ctx->words != NULL) g_ptr_array_unref(ctx->words);
    ctx->words = words;
    if (ctx->loop != NULL) g_main_loop_quit(ctx->loop);
}

static void wait_callback(CallbackCtx *ctx) {
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    ctx->loop = loop;
    Timeout t = {loop, FALSE};
    guint id = g_timeout_add(3000, on_timeout, &t);
    g_main_loop_run(loop);
    if (!t.fired) g_source_remove(id);
    ctx->loop = NULL;
    g_main_loop_unref(loop);
}

static void ctx_clear(CallbackCtx *ctx) {
    ctx->calls = 0;
    g_clear_pointer(&ctx->asked, g_free);
    if (ctx->words != NULL) {
        g_ptr_array_unref(ctx->words);
        ctx->words = NULL;
    }
}

typedef struct {
    SuggestClient *client;
    const char *endpoint;
    CallbackCtx *ctx;
} SecondAsk;

static gboolean ask_second(gpointer data) {
    SecondAsk *second = data;
    suggest_client_ask(second->client, "coffee", second->endpoint, on_words, second->ctx);
    return G_SOURCE_REMOVE;
}

static void test_mock_http(void) {
    MockServer *srv = mock_start(0);
    if (srv->port == 0) {
        mock_stop(srv);
        return;
    }
    char *endpoint = g_strdup_printf("http://127.0.0.1:%u/suggest?q=%%s", srv->port);
    SuggestClient *client = suggest_client_new();
    suggest_client_set_debounce_ms(client, 30);
    suggest_client_set_allow_http_loopback(client, TRUE);

    CallbackCtx ctx = {0};
    // Two quick questions: only the last one is sent.
    suggest_client_ask(client, "tea", endpoint, on_words, &ctx);
    suggest_client_ask(client, "coffee", endpoint, on_words, &ctx);
    wait_callback(&ctx);
    EXPECT(ctx.calls == 1, "debounce sent one question");
    EXPECT(g_strcmp0(ctx.asked, "coffee") == 0, "last question won");
    EXPECT(ctx.words != NULL && ctx.words->len == 8, "mock answer parsed, max eight");
    if (ctx.words != NULL && ctx.words->len > 0) {
        expect_word(ctx.words, 0, "coffee shop");
    }
    EXPECT(g_atomic_int_get(&srv->requests) == 1, "one request reached mock server");
    run_for(120);
    EXPECT(ctx.calls == 1, "no late second callback");

    // Private-looking text never reaches the server.
    ctx_clear(&ctx);
    suggest_client_ask(client, "user@example.com", endpoint, on_words, &ctx);
    run_for(160);
    EXPECT(ctx.calls == 0, "email not sent");
    EXPECT(g_atomic_int_get(&srv->requests) == 1, "no request for email");
    suggest_client_ask(client, "/etc/passwd", endpoint, on_words, &ctx);
    run_for(160);
    EXPECT(g_atomic_int_get(&srv->requests) == 1, "no request for path");
    suggest_client_cancel(client);
    suggest_client_free(client);
    g_free(endpoint);
    mock_stop(srv);

    // In-flight request is cancelled when a new question starts.
    MockServer *slow = mock_start(200);
    if (slow->port == 0) {
        mock_stop(slow);
        return;
    }
    endpoint = g_strdup_printf("http://127.0.0.1:%u/suggest?q=%%s", slow->port);
    SuggestClient *client2 = suggest_client_new();
    suggest_client_set_debounce_ms(client2, 0);
    suggest_client_set_allow_http_loopback(client2, TRUE);
    CallbackCtx ctx2 = {0};
    suggest_client_ask(client2, "slowquery", endpoint, on_words, &ctx2);
    SecondAsk second = {client2, endpoint, &ctx2};
    g_timeout_add(30, ask_second, &second);
    wait_callback(&ctx2);
    EXPECT(ctx2.calls == 1, "only latest in-flight answer delivered");
    EXPECT(g_strcmp0(ctx2.asked, "coffee") == 0, "in-flight cancel kept latest");
    run_for(450);
    EXPECT(ctx2.calls == 1, "cancelled answer stays dropped");
    suggest_client_cancel(client2);
    suggest_client_free(client2);
    ctx_clear(&ctx2);
    g_free(endpoint);
    mock_stop(slow);
    // ctx / ctx2 words are freed by ctx_clear only for ctx2; clear ctx too.
    ctx_clear(&ctx);
}

int main(void) {
    test_endpoints();
    test_privacy();
    test_parse();
    test_merge();
    test_mock_http();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("suggest: all passed\n");
    return 0;
}
