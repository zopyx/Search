#include "ai.h"
#include "ai_engine.h"
#include "jsonx.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static char *write_file(const char *path, const char *content) {
    FILE *f = fopen(path, "wb");
    if (f == NULL) return NULL;
    fputs(content, f);
    fclose(f);
    return g_strdup(path);
}

static char *sha256_hex(const char *data) {
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(sum, (const guchar *)data, (gssize)strlen(data));
    guint8 raw[32];
    gsize len = sizeof raw;
    g_checksum_get_digest(sum, raw, &len);
    GString *hex = g_string_new(NULL);
    for (guint i = 0; i < len; i++) g_string_append_printf(hex, "%02x", raw[i]);
    g_checksum_free(sum);
    return g_string_free(hex, FALSE);
}

typedef struct {
    AiEngine *engine;
    GString *text;
    char *error;
    int done;
} Collect;

static void on_piece(const char *piece, gpointer data) {
    Collect *c = data;
    g_string_append(c->text, piece);
}

static void on_done(const char *error, gpointer data) {
    Collect *c = data;
    c->done = 1;
    g_free(c->error);
    c->error = g_strdup(error);
}

static void pump(int ms) {
    gint64 end = g_get_monotonic_time() + (gint64)ms * 1000;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
        g_usleep(2000);
    }
}

static gboolean wait_until(gboolean (*cond)(Collect *), Collect *c, int ms) {
    gint64 end = g_get_monotonic_time() + (gint64)ms * 1000;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
        if (cond != NULL && cond(c)) return TRUE;
        g_usleep(2000);
    }
    return cond != NULL && cond(c);
}

static gboolean collect_done(Collect *c) {
    return c->done != 0;
}

static GPtrArray *messages_with(const char *text) {
    GPtrArray *messages = ai_messages_new();
    g_ptr_array_add(messages, ai_message_new("user", text));
    return messages;
}

static void test_jsonx(void) {
    GError *error = NULL;
    const char *sample = "{\"a\":1,\"b\":[\"x\\u00e4y\",true,null],\"c\":{\"d\":-2.5}}";
    Jsonx *v = jsonx_parse(sample, strlen(sample), &error);
    EXPECT(v != NULL && error == NULL, "jsonx parses object");
    EXPECT(jsonx_int(v, "a", 0) == 1, "jsonx int");
    Jsonx *b = jsonx_get(v, "b");
    EXPECT(jsonx_len(b) == 3, "jsonx array length");
    EXPECT(g_strcmp0(jsonx_as_string(jsonx_at(b, 0)), "x\xc3\xa4y") == 0, "jsonx \\u escape");
    EXPECT(jsonx_as_bool(jsonx_at(b, 1), FALSE) == TRUE, "jsonx bool");
    EXPECT(jsonx_is_null(jsonx_at(b, 2)), "jsonx null");
    EXPECT(jsonx_double(jsonx_get(v, "c"), "d", 0) == -2.5, "jsonx nested double");
    jsonx_free(v);
    EXPECT(jsonx_parse("{bad", 4, &error) == NULL && error != NULL, "jsonx rejects bad input");
    if (error) g_error_free(error);
    char *q = jsonx_quote("a\"b\n\xe2\x80\xa8");
    EXPECT(strcmp(q, "\"a\\\"b\\n\\u2028\"") == 0, "jsonx quote");
    g_free(q);
}

static void test_stream_and_cancel(const char *engine_path, const char *dir) {
    char *model = g_build_filename(dir, "model.gguf", NULL);
    write_file(model, "MODELDATA-123456");
    char *sha = sha256_hex("MODELDATA-123456");

    AiEngine *engine = ai_engine_new(dir);
    EXPECT(ai_engine_get_state(engine) == AI_ENGINE_ABSENT, "absent before install");
    EXPECT(!ai_engine_engine_installed(engine), "no installed engine");
    EXPECT(ai_engine_download_size(engine) == AI_ENGINE_MODEL_SIZE, "pinned download size");

    ai_engine_set_override(engine, engine_path, model, 16, sha, NULL);
    EXPECT(ai_engine_get_state(engine) == AI_ENGINE_READY, "ready with override model+engine");
    EXPECT(ai_engine_model_installed(engine), "model installed");
    EXPECT(!ai_engine_running(engine), "not running until asked");

    Collect c = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *messages = messages_with("What is this page about?");
    AiEngineStream *stream =
        ai_engine_stream(engine, "Be brief.", messages, on_piece, on_done, &c);
    EXPECT(stream != NULL, "stream handle");
    EXPECT(wait_until(collect_done, &c, 5000), "stream finished");
    EXPECT(c.error == NULL, "no stream error");
    EXPECT(strcmp(c.text->str, "Local answer: What is this page about?") == 0, "answer text");
    EXPECT(ai_engine_running(engine), "engine left running");
    ai_engine_stream_unref(stream);
    g_ptr_array_free(messages, TRUE);

    // Cancel mid-answer: no callbacks afterwards, the engine keeps working.
    Collect cancelled = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *longm = messages_with("This is a long question that will be cancelled partway");
    AiEngineStream *slow =
        ai_engine_stream(engine, "s", longm, on_piece, on_done, &cancelled);
    pump(15);
    ai_engine_stream_cancel(slow);
    gsize at_cancel = cancelled.text->len;
    pump(150);
    EXPECT(!cancelled.done, "cancelled stream got no done");
    EXPECT(cancelled.text->len == at_cancel, "no pieces after cancel");
    ai_engine_stream_unref(slow);
    g_ptr_array_free(longm, TRUE);

    Collect again = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *m2 = messages_with("Second question");
    AiEngineStream *s2 = ai_engine_stream(engine, "s", m2, on_piece, on_done, &again);
    EXPECT(wait_until(collect_done, &again, 5000), "second stream finished");
    EXPECT(strcmp(again.text->str, "Local answer: Second question") == 0, "second answer");
    ai_engine_stream_unref(s2);
    g_ptr_array_free(m2, TRUE);

    // An error from the engine is passed on and ends only that answer.
    Collect err = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *m3 = messages_with("__error__");
    AiEngineStream *s3 = ai_engine_stream(engine, "s", m3, on_piece, on_done, &err);
    EXPECT(wait_until(collect_done, &err, 5000), "error stream finished");
    EXPECT(err.error != NULL && strstr(err.error, "stopped partway") != NULL, "engine error text");
    ai_engine_stream_unref(s3);
    g_ptr_array_free(m3, TRUE);

    // A dead engine fails the answer and comes back for the next one.
    Collect crash = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *m4 = messages_with("__crash__");
    AiEngineStream *s4 = ai_engine_stream(engine, "s", m4, on_piece, on_done, &crash);
    EXPECT(wait_until(collect_done, &crash, 5000), "crash ends stream");
    EXPECT(crash.error != NULL && strstr(crash.error, "engine stopped") != NULL, "crash error");
    ai_engine_stream_unref(s4);
    g_ptr_array_free(m4, TRUE);
    EXPECT(!ai_engine_running(engine), "dead engine not running");
    Collect restart = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *m5 = messages_with("After crash");
    AiEngineStream *s5 = ai_engine_stream(engine, "s", m5, on_piece, on_done, &restart);
    EXPECT(wait_until(collect_done, &restart, 5000), "restart answered");
    EXPECT(restart.error == NULL && strstr(restart.text->str, "After crash") != NULL,
           "restart answer");
    ai_engine_stream_unref(s5);
    g_ptr_array_free(m5, TRUE);

    // Idle: the engine goes after its idle time.
    ai_engine_set_idle_seconds(engine, 1);
    ai_engine_stream_unref(NULL);
    Collect idle = {engine, g_string_new(NULL), NULL, 0};
    GPtrArray *m6 = messages_with("Then rest");
    AiEngineStream *s6 = ai_engine_stream(engine, "s", m6, on_piece, on_done, &idle);
    EXPECT(wait_until(collect_done, &idle, 5000), "idle test answer");
    ai_engine_stream_unref(s6);
    g_ptr_array_free(m6, TRUE);
    pump(2400);
    EXPECT(!ai_engine_running(engine), "engine stopped after idle time");
    g_free(idle.error);

    // Wrong checksum: the engine is not given a model that isn't the pinned one.
    AiEngine *bad = ai_engine_new(dir);
    ai_engine_set_override(bad, engine_path, model, 16,
                           "0000000000000000000000000000000000000000000000000000000000000000", NULL);
    Collect badc = {bad, g_string_new(NULL), NULL, 0};
    GPtrArray *mb = messages_with("Hello");
    AiEngineStream *sb = ai_engine_stream(bad, "s", mb, on_piece, on_done, &badc);
    EXPECT(wait_until(collect_done, &badc, 5000), "bad model fails");
    EXPECT(badc.error != NULL && strstr(badc.error, "isn't the one Search expects") != NULL,
           "bad model error text");
    ai_engine_stream_unref(sb);
    g_ptr_array_free(mb, TRUE);
    ai_engine_free(bad);

    // Remove: stops and deletes the model.
    ai_engine_remove(engine);
    EXPECT(ai_engine_get_state(engine) == AI_ENGINE_ABSENT, "absent after remove");
    EXPECT(!g_file_test(model, G_FILE_TEST_EXISTS), "model removed");
    EXPECT(!ai_engine_running(engine), "engine stopped by remove");
    ai_engine_free(engine);

    g_string_free(c.text, TRUE);
    g_free(c.error);
    g_string_free(cancelled.text, TRUE);
    g_free(cancelled.error);
    g_string_free(again.text, TRUE);
    g_free(again.error);
    g_string_free(err.text, TRUE);
    g_free(err.error);
    g_string_free(crash.text, TRUE);
    g_free(crash.error);
    g_string_free(restart.text, TRUE);
    g_free(restart.error);
    g_string_free(idle.text, TRUE);
    g_string_free(badc.text, TRUE);
    g_free(badc.error);
    g_free(model);
    g_free(sha);
}

static void test_install_without_engine(const char *dir) {
    AiEngine *engine = ai_engine_new(dir);
    // No engine installed and no override: install fails before downloading.
    ai_engine_install(engine);
    EXPECT(ai_engine_get_state(engine) == AI_ENGINE_FAILED, "install fails without engine");
    EXPECT(strstr(ai_engine_message(engine), "engine.sh linux --install") != NULL,
           "install failure explains the engine");
    ai_engine_free(engine);
}

// --download URL SIZE SHA: downloads a (tiny) model from URL through the same
// path the real model takes, then checks it and starts the fake engine.
static int test_download(const char *engine_path, const char *dir, const char *url,
                         gint64 size, const char *sha) {
    char *model = g_build_filename(dir, "downloads", "model.gguf", NULL);
    AiEngine *engine = ai_engine_new(dir);
    ai_engine_set_idle_seconds(engine, 0);
    ai_engine_set_override(engine, engine_path, model, size, sha, url);
    EXPECT(ai_engine_get_state(engine) == AI_ENGINE_ABSENT, "download starts absent");
    ai_engine_install(engine);
    gint64 end = g_get_monotonic_time() + 8 * 1000000;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
        AiEngineState st = ai_engine_get_state(engine);
        if (st == AI_ENGINE_READY || st == AI_ENGINE_FAILED) break;
        g_usleep(5000);
    }
    AiEngineState st = ai_engine_get_state(engine);
    if (strcmp(sha, "bad") == 0) {
        EXPECT(st == AI_ENGINE_FAILED, "bad download hash fails");
        EXPECT(strstr(ai_engine_message(engine), "isn't the one Search expects") != NULL,
               "bad download hash message");
        EXPECT(!g_file_test(model, G_FILE_TEST_EXISTS), "bad download not kept");
    } else if (strcmp(sha, "missing") == 0) {
        EXPECT(st == AI_ENGINE_FAILED, "404 download fails");
        EXPECT(strstr(ai_engine_message(engine), "HTTP 404") != NULL, "404 download message");
        EXPECT(!g_file_test(model, G_FILE_TEST_EXISTS), "failed download not kept");
    } else {
        EXPECT(st == AI_ENGINE_READY, "download reaches ready");
        EXPECT(g_file_test(model, G_FILE_TEST_EXISTS), "downloaded model kept");
        EXPECT(ai_engine_running(engine), "engine started after download");
        EXPECT(ai_engine_download_size(engine) == 0, "nothing left to download");
        Collect c = {engine, g_string_new(NULL), NULL, 0};
        GPtrArray *m = messages_with("Downloaded model");
        AiEngineStream *s = ai_engine_stream(engine, "s", m, on_piece, on_done, &c);
        EXPECT(wait_until(collect_done, &c, 5000), "download engine answered");
        EXPECT(c.error == NULL && strstr(c.text->str, "Downloaded model") != NULL,
               "download engine answer");
        ai_engine_stream_unref(s);
        g_ptr_array_free(m, TRUE);
        g_string_free(c.text, TRUE);
        g_free(c.error);
    }
    ai_engine_free(engine);
    g_free(model);
    return failures == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    const char *engine_path = g_getenv("SEARCH_FAKE_ENGINE");
    if (engine_path == NULL || engine_path[0] == '\0') {
        fprintf(stderr, "SEARCH_FAKE_ENGINE not set\n");
        return 2;
    }
    char *dir = g_dir_make_tmp("search-ai-engine-test-XXXXXX", NULL);
    if (dir == NULL) return 2;
    if (argc >= 2 && strcmp(argv[1], "--download") == 0) {
        if (argc < 5) return 2;
        int rc = test_download(engine_path, dir, argv[2], g_ascii_strtoll(argv[3], NULL, 10),
                               argv[4]);
        char *model_dir = g_build_filename(dir, "downloads", NULL);
        rmdir(model_dir);
        g_free(model_dir);
        rmdir(dir);
        g_free(dir);
        return rc;
    }
    test_jsonx();
    test_stream_and_cancel(engine_path, dir);
    char *empty = g_build_filename(dir, "empty", NULL);
    g_mkdir_with_parents(empty, 0700);
    test_install_without_engine(empty);
    g_free(empty);
    char *model = g_build_filename(dir, "model.gguf", NULL);
    unlink(model);
    g_free(model);
    rmdir(dir);
    g_free(dir);
    if (failures != 0) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ai_engine: all passed\n");
    return 0;
}
