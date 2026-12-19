#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "ai_engine.h"

#include "ai.h"
#include "jsonx.h"

#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <libsoup/soup.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define AI_ENGINE_READY_TIMEOUT 120 // seconds the engine may take to load the model
#define AI_ENGINE_IDLE_SECONDS 300  // stopped five minutes after the last question
#define AI_ENGINE_MAX_LINE (4 * 1024 * 1024)

struct AiEngineStream {
    AiEngine *engine;
    guint id;
    gboolean done;
    gboolean cancelled;
    gboolean sent;
    char *pending; // request line waiting for the engine to be ready
    AiEnginePieceFunc on_piece;
    AiEngineDoneFunc on_done;
    gpointer user_data;
    int refs;
};

typedef struct {
    AiEngine *engine;
    AiEngineStream *stream; // holds a reference
} Waiter;

typedef struct {
    char *model_path;
    gint64 size;
    char *sha256;
} HashJob;

typedef struct {
    AiEngine *engine;
    guint gen;
} DownloadCtx;

struct AiEngine {
    char *data_root;
    // Test overrides (see ai_engine_set_override).
    char *ov_engine;
    char *ov_model;
    gint64 ov_size;
    char *ov_sha;
    char *ov_url;

    AiEngineState state;
    char *message;
    double progress;
    AiEngineChangeFunc change;
    gpointer change_data;

    // The running engine, if any.
    GPid pid;
    gint to_engine;   // write end of the engine's stdin
    gint from_engine; // read end of the engine's stdout
    guint watch;
    guint ready_timeout;
    gboolean ready;
    gboolean starting;
    GString *carry;
    guint next_id;
    GHashTable *streams; // GUINT_TO_POINTER(id) -> AiEngineStream* (owns a reference)
    GPtrArray *waiters;  // Waiter*
    guint idle_source;
    int idle_seconds;

    // Model download while state == AI_ENGINE_DOWNLOADING.
    SoupSession *soup;
    SoupMessage *msg;
    GCancellable *cancel;
    GInputStream *in;
    gint out_fd;
    char *part_path;
    GChecksum *checksum;
    gint64 got;
    guint download_gen;
    gboolean download_active;
};

// ── small helpers ───────────────────────────────────────────────────────────

static void engine_notify(AiEngine *engine) {
    if (engine->change != NULL) engine->change(engine, engine->change_data);
}

static void set_message(AiEngine *engine, const char *text) {
    g_free(engine->message);
    engine->message = g_strdup(text ? text : "");
}

static void stream_unref(AiEngineStream *stream);

static void stream_free(AiEngineStream *stream) {
    if (stream == NULL) return;
    g_free(stream->pending);
    g_free(stream);
}

static AiEngineStream *stream_ref(AiEngineStream *stream) {
    if (stream != NULL) stream->refs++;
    return stream;
}

static void stream_unref(AiEngineStream *stream) {
    if (stream == NULL) return;
    if (--stream->refs == 0) stream_free(stream);
}

char *ai_engine_model_path(AiEngine *engine) {
    if (engine->ov_model != NULL && engine->ov_model[0] != '\0') return g_strdup(engine->ov_model);
    char *dir = g_build_filename(engine->data_root, "AI", "Models", NULL);
    char *name = g_strdup_printf("%s.gguf", AI_ENGINE_MODEL_SHA256);
    char *path = g_build_filename(dir, name, NULL);
    g_free(dir);
    g_free(name);
    return path;
}

char *ai_engine_engine_path(AiEngine *engine) {
    if (engine->ov_engine != NULL && engine->ov_engine[0] != '\0') return g_strdup(engine->ov_engine);
    char *dir = g_build_filename(engine->data_root, "AI", "Engine", NULL);
    GDir *scan = g_dir_open(dir, 0, NULL);
    int best = -1;
    if (scan != NULL) {
        const char *name;
        while ((name = g_dir_read_name(scan)) != NULL) {
            char *end = NULL;
            long version = strtol(name, &end, 10);
            if (end == name || (end != NULL && *end != '\0') || version < 0 || version > 1000000)
                continue;
            char *candidate = g_build_filename(dir, name, "search-ai-engine", NULL);
            gboolean ok = g_file_test(candidate, G_FILE_TEST_IS_REGULAR) &&
                          access(candidate, X_OK) == 0;
            g_free(candidate);
            if (ok && version > best) best = (int)version;
        }
        g_dir_close(scan);
    }
    g_free(dir);
    if (best < 0) return NULL;
    char *vdir = g_strdup_printf("%d", best);
    char *base = g_build_filename(engine->data_root, "AI", "Engine", vdir, NULL);
    char *path = g_build_filename(base, "search-ai-engine", NULL);
    g_free(vdir);
    g_free(base);
    return path;
}

static gint64 expected_model_size(AiEngine *engine) {
    return engine->ov_model != NULL ? engine->ov_size : AI_ENGINE_MODEL_SIZE;
}

static const char *expected_model_sha(AiEngine *engine) {
    if (engine->ov_model != NULL) return engine->ov_sha;
    return AI_ENGINE_MODEL_SHA256;
}

static const char *expected_model_url(AiEngine *engine) {
    if (engine->ov_url != NULL && engine->ov_url[0]) return engine->ov_url;
    return AI_ENGINE_MODEL_URL;
}

gboolean ai_engine_engine_installed(AiEngine *engine) {
    char *path = ai_engine_engine_path(engine);
    gboolean ok = path != NULL && g_file_test(path, G_FILE_TEST_IS_REGULAR) &&
                  access(path, X_OK) == 0;
    g_free(path);
    return ok;
}

gboolean ai_engine_model_installed(AiEngine *engine) {
    char *path = ai_engine_model_path(engine);
    struct stat st;
    gboolean ok = stat(path, &st) == 0 && S_ISREG(st.st_mode);
    gint64 size = expected_model_size(engine);
    if (ok && size > 0 && (gint64)st.st_size != size) ok = FALSE;
    g_free(path);
    return ok;
}

gint64 ai_engine_download_size(AiEngine *engine) {
    if (ai_engine_model_installed(engine)) return 0;
    gint64 size = expected_model_size(engine);
    return size > 0 ? size : 0;
}

static gint64 dir_size(const char *path) {
    gint64 total = 0;
    GDir *dir = g_dir_open(path, 0, NULL);
    if (dir != NULL) {
        const char *name;
        while ((name = g_dir_read_name(dir)) != NULL) {
            char *child = g_build_filename(path, name, NULL);
            struct stat st;
            if (stat(child, &st) == 0) {
                if (S_ISDIR(st.st_mode)) total += dir_size(child);
                else total += (gint64)st.st_size;
            }
            g_free(child);
        }
        g_dir_close(dir);
    }
    return total;
}

gint64 ai_engine_installed_size(AiEngine *engine) {
    char *path = ai_engine_model_path(engine);
    struct stat st;
    gint64 total = 0;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) total += (gint64)st.st_size;
    g_free(path);
    char *ai = g_build_filename(engine->data_root, "AI", NULL);
    total += dir_size(ai);
    g_free(ai);
    return total;
}

AiEngineState ai_engine_get_state(AiEngine *engine) {
    return engine != NULL ? engine->state : AI_ENGINE_ABSENT;
}

const char *ai_engine_message(AiEngine *engine) {
    return engine != NULL && engine->message != NULL ? engine->message : "";
}

double ai_engine_progress(AiEngine *engine) {
    return engine != NULL ? engine->progress : 0.0;
}

gboolean ai_engine_running(AiEngine *engine) {
    return engine != NULL && engine->pid > 0 && engine->ready;
}

void ai_engine_refresh_state(AiEngine *engine) {
    if (engine == NULL) return;
    if (engine->state == AI_ENGINE_DOWNLOADING || engine->state == AI_ENGINE_PREPARING) return;
    if (ai_engine_engine_installed(engine) && ai_engine_model_installed(engine)) {
        engine->state = AI_ENGINE_READY;
        set_message(engine, "Ready to run on this device");
    } else if (ai_engine_model_installed(engine)) {
        engine->state = AI_ENGINE_ABSENT;
        set_message(engine, "The engine isn't installed");
    } else {
        engine->state = AI_ENGINE_ABSENT;
        set_message(engine, "The model isn't downloaded yet");
    }
    engine->progress = 0.0;
    engine_notify(engine);
}

AiEngine *ai_engine_new(const char *data_root) {
    // The engine may die while an answer is being written; writing to its
    // pipe must fail with EPIPE instead of taking Search down.
    signal(SIGPIPE, SIG_IGN);
    AiEngine *engine = g_new0(AiEngine, 1);
    engine->data_root = g_strdup(data_root != NULL ? data_root : "");
    engine->streams = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                            (GDestroyNotify)stream_unref);
    engine->waiters = g_ptr_array_new();
    engine->idle_seconds = AI_ENGINE_IDLE_SECONDS;
    engine->to_engine = -1;
    engine->from_engine = -1;
    engine->out_fd = -1;
    engine->state = AI_ENGINE_ABSENT;
    ai_engine_refresh_state(engine);
    return engine;
}

void ai_engine_set_override(AiEngine *engine, const char *engine_path, const char *model_path,
                            gint64 model_size, const char *model_sha256, const char *model_url) {
    if (engine == NULL) return;
    g_free(engine->ov_engine);
    engine->ov_engine = g_strdup(engine_path);
    g_free(engine->ov_model);
    engine->ov_model = g_strdup(model_path);
    engine->ov_size = model_size;
    g_free(engine->ov_sha);
    engine->ov_sha = g_strdup(model_sha256);
    g_free(engine->ov_url);
    engine->ov_url = g_strdup(model_url);
    if (engine->state != AI_ENGINE_DOWNLOADING && engine->state != AI_ENGINE_PREPARING) {
        engine->state = AI_ENGINE_ABSENT;
        set_message(engine, "");
        ai_engine_refresh_state(engine);
    }
}

void ai_engine_set_change_func(AiEngine *engine, AiEngineChangeFunc func, gpointer user_data) {
    if (engine == NULL) return;
    engine->change = func;
    engine->change_data = user_data;
}

void ai_engine_set_idle_seconds(AiEngine *engine, int seconds) {
    if (engine != NULL) engine->idle_seconds = seconds;
}

// ── model check (hashes off the main thread: the model is a gigabyte) ───────

static void hash_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancellable) {
    (void)source;
    HashJob *job = data;
    if (g_task_return_error_if_cancelled(task)) return;
    int fd = open(job->model_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                                "The model isn't the one Search expects. Remove it in Settings › AI and download it again.");
        return;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        (job->size > 0 && (gint64)st.st_size != job->size)) {
        close(fd);
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
                                "The model isn't the one Search expects. Remove it in Settings › AI and download it again.");
        return;
    }
    if (job->sha256 != NULL && job->sha256[0] != '\0') {
        GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
        guint8 *buffer = g_malloc(1 << 20);
        gboolean ok = TRUE;
        off_t offset = 0;
        while (TRUE) {
            if (g_cancellable_is_cancelled(cancellable)) {
                ok = FALSE;
                g_task_return_error_if_cancelled(task);
                break;
            }
            ssize_t n = pread(fd, buffer, 1 << 20, offset);
            if (n < 0) {
                if (errno == EINTR) continue;
                ok = FALSE;
                g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
                                        "The model couldn't be read. Remove it in Settings › AI and download it again.");
                break;
            }
            if (n == 0) break;
            g_checksum_update(sum, buffer, n);
            offset += n;
        }
        g_free(buffer);
        if (ok) {
            guint8 raw[32];
            gsize raw_len = sizeof raw;
            g_checksum_get_digest(sum, raw, &raw_len);
            GString *hex = g_string_new(NULL);
            for (guint i = 0; i < raw_len; i++) g_string_append_printf(hex, "%02x", raw[i]);
            if (g_ascii_strcasecmp(hex->str, job->sha256) != 0) {
                ok = FALSE;
                g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
                                        "The model isn't the one Search expects. Remove it in Settings › AI and download it again.");
            }
            g_string_free(hex, TRUE);
        }
        g_checksum_free(sum);
        if (!ok) {
            close(fd);
            return;
        }
    }
    g_task_return_pointer(task, GINT_TO_POINTER(fd), NULL);
}

static void hash_job_free(gpointer data) {
    HashJob *job = data;
    if (job == NULL) return;
    g_free(job->model_path);
    g_free(job->sha256);
    g_free(job);
}

// ── talking to the engine ───────────────────────────────────────────────────

static void engine_ended(AiEngine *engine, const char *why);

static gboolean write_all(int fd, const char *data, gsize len) {
    gsize off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return FALSE;
        }
        if (n == 0) return FALSE;
        off += (gsize)n;
    }
    return TRUE;
}

static void engine_send_line(AiEngine *engine, const char *line) {
    if (engine == NULL || engine->to_engine < 0) return;
    GString *buf = g_string_new(line ? line : "");
    g_string_append_c(buf, '\n');
    gboolean ok = write_all(engine->to_engine, buf->str, buf->len);
    g_string_free(buf, TRUE);
    if (!ok) engine_ended(engine, "The engine stopped.");
}

static gboolean idle_stop(gpointer data) {
    AiEngine *engine = data;
    engine->idle_source = 0;
    if (g_hash_table_size(engine->streams) > 0) return G_SOURCE_REMOVE;
    ai_engine_stop(engine);
    return G_SOURCE_REMOVE;
}

static void idle_touch(AiEngine *engine) {
    if (engine->idle_source != 0) {
        g_source_remove(engine->idle_source);
        engine->idle_source = 0;
    }
    if (engine->idle_seconds > 0 && engine->pid > 0) {
        engine->idle_source =
            g_timeout_add_seconds((guint)engine->idle_seconds, (GSourceFunc)idle_stop, engine);
    }
}

// Calls on_done and releases the stream's place in the active table.
static void stream_finish(AiEngine *engine, AiEngineStream *stream, const char *error,
                          gboolean notify) {
    if (stream == NULL || stream->done) return;
    stream->done = TRUE;
    AiEngineStream *held = stream_ref(stream);
    if (g_hash_table_lookup(engine->streams, GUINT_TO_POINTER(stream->id)) == stream)
        g_hash_table_remove(engine->streams, GUINT_TO_POINTER(stream->id));
    if (stream->pending != NULL) {
        g_free(stream->pending);
        stream->pending = NULL;
    }
    if (notify && !stream->cancelled && stream->on_done != NULL) stream->on_done(error, stream->user_data);
    if (g_hash_table_size(engine->streams) == 0 && engine->pid > 0) idle_touch(engine);
    stream_unref(held);
}

static void resolve_waiters(AiEngine *engine, const char *error) {
    GPtrArray *list = engine->waiters;
    engine->waiters = g_ptr_array_new();
    for (guint i = 0; i < list->len; i++) {
        Waiter *w = g_ptr_array_index(list, i);
        AiEngineStream *stream = w->stream;
        if (error != NULL) {
            if (stream != NULL && !stream->cancelled) {
                if (stream->pending != NULL) {
                    g_free(stream->pending);
                    stream->pending = NULL;
                }
                stream_finish(engine, stream, error, TRUE);
            }
        } else if (stream != NULL && !stream->cancelled && !stream->done && !stream->sent &&
                   stream->pending != NULL) {
            char *line = g_strdup(stream->pending);
            g_free(stream->pending);
            stream->pending = NULL;
            stream->sent = TRUE;
            engine_send_line(engine, line);
            g_free(line);
        }
        stream_unref(stream);
        g_free(w);
    }
    g_ptr_array_free(list, TRUE);
}

static void engine_failed_start(AiEngine *engine, const char *why) {
    engine->starting = FALSE;
    if (engine->state == AI_ENGINE_PREPARING) {
        engine->state = AI_ENGINE_FAILED;
        set_message(engine, why);
        engine_notify(engine);
    }
    resolve_waiters(engine, why);
}

static void engine_ready(AiEngine *engine) {
    engine->ready = TRUE;
    engine->starting = FALSE;
    if (engine->ready_timeout != 0) {
        g_source_remove(engine->ready_timeout);
        engine->ready_timeout = 0;
    }
    if (engine->state == AI_ENGINE_PREPARING) {
        engine->state = AI_ENGINE_READY;
        set_message(engine, "Ready to run on this device");
    }
    engine_notify(engine);
    resolve_waiters(engine, NULL);
    if (g_hash_table_size(engine->streams) == 0) idle_touch(engine);
}

static gboolean on_engine_ready_timeout(gpointer data) {
    AiEngine *engine = data;
    engine->ready_timeout = 0;
    if (engine->pid > 0 && !engine->ready) engine_ended(engine, "The engine didn't start.");
    return G_SOURCE_REMOVE;
}

void ai_engine_stop(AiEngine *engine) {
    if (engine == NULL) return;
    if (engine->idle_source != 0) {
        g_source_remove(engine->idle_source);
        engine->idle_source = 0;
    }
    engine_ended(engine, "The engine stopped.");
}

static void engine_ended(AiEngine *engine, const char *why) {
    if (engine->watch != 0) {
        g_source_remove(engine->watch);
        engine->watch = 0;
    }
    if (engine->ready_timeout != 0) {
        g_source_remove(engine->ready_timeout);
        engine->ready_timeout = 0;
    }
    if (engine->from_engine >= 0) {
        close(engine->from_engine);
        engine->from_engine = -1;
    }
    if (engine->to_engine >= 0) {
        close(engine->to_engine);
        engine->to_engine = -1;
    }
    if (engine->pid > 0) {
        kill(engine->pid, SIGKILL);
        int status = 0;
        waitpid(engine->pid, &status, 0);
        g_spawn_close_pid(engine->pid);
        engine->pid = 0;
    }
    gboolean was_ready = engine->ready;
    engine->ready = FALSE;
    if (engine->carry != NULL) g_string_truncate(engine->carry, 0);
    gboolean prepare_failed = engine->state == AI_ENGINE_PREPARING;
    if (engine->starting || prepare_failed) {
        engine->starting = FALSE;
        if (prepare_failed) {
            engine->state = AI_ENGINE_FAILED;
            set_message(engine, why);
            engine_notify(engine);
        }
    } else if (was_ready) {
        engine->state = (ai_engine_engine_installed(engine) && ai_engine_model_installed(engine))
                            ? AI_ENGINE_READY
                            : AI_ENGINE_ABSENT;
        set_message(engine, engine->state == AI_ENGINE_READY ? "Ready to run on this device"
                                                             : "The model isn't downloaded yet");
        engine_notify(engine);
    }
    resolve_waiters(engine, why);
    // Fail every answer still waiting on this engine run.
    GHashTableIter iter;
    gpointer key, value;
    GPtrArray *ids = g_ptr_array_new();
    g_hash_table_iter_init(&iter, engine->streams);
    while (g_hash_table_iter_next(&iter, &key, &value)) g_ptr_array_add(ids, key);
    for (guint i = 0; i < ids->len; i++) {
        guint id = GPOINTER_TO_UINT(g_ptr_array_index(ids, i));
        AiEngineStream *stream = g_hash_table_lookup(engine->streams, GUINT_TO_POINTER(id));
        if (stream != NULL) stream_finish(engine, stream, why, TRUE);
    }
    g_ptr_array_free(ids, TRUE);
}

// ── the engine process ──────────────────────────────────────────────────────

static gboolean on_engine_readable(GIOChannel *channel, GIOCondition cond, gpointer data) {
    (void)channel;
    AiEngine *engine = data;
    char buf[65536];
    gboolean eof = FALSE;
    while (engine->pid > 0) {
        ssize_t n = read(engine->from_engine, buf, sizeof buf);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            eof = TRUE;
            break;
        }
        if (n == 0) {
            eof = TRUE;
            break;
        }
        g_string_append_len(engine->carry, buf, n);
        if (engine->carry->len > AI_ENGINE_MAX_LINE) {
            engine->watch = 0;
            engine_ended(engine, "The engine sent too much.");
            return G_SOURCE_REMOVE;
        }
        gsize start = 0;
        char *nl;
        while ((nl = memchr(engine->carry->str + start, '\n', engine->carry->len - start)) != NULL) {
            gsize line_len = (gsize)(nl - (engine->carry->str + start));
            char *line = g_strndup(engine->carry->str + start, line_len);
            start += line_len + 1;
            GError *error = NULL;
            Jsonx *msg = jsonx_parse(line, strlen(line), &error);
            if (error != NULL) g_error_free(error);
            g_free(line);
            if (msg == NULL || jsonx_type(msg) != JSONX_OBJECT) {
                if (msg != NULL) jsonx_free(msg);
                continue;
            }
            const char *top_error = jsonx_string(msg, "error");
            int id = jsonx_int(msg, "id", -1);
            if (jsonx_bool(msg, "ready", FALSE)) {
                engine_ready(engine);
            } else if (id >= 0) {
                AiEngineStream *stream =
                    g_hash_table_lookup(engine->streams, GUINT_TO_POINTER((guint)id));
                const char *piece = jsonx_string(msg, "piece");
                if (stream != NULL && piece != NULL) {
                    if (!stream->cancelled && !stream->done && stream->on_piece != NULL)
                        stream->on_piece(piece, stream->user_data);
                } else if (top_error != NULL) {
                    if (stream != NULL) stream_finish(engine, stream, top_error, TRUE);
                } else if (jsonx_bool(msg, "done", FALSE)) {
                    if (stream != NULL) stream_finish(engine, stream, NULL, TRUE);
                }
            } else if (top_error != NULL) {
                char *why = g_strdup(top_error);
                jsonx_free(msg);
                engine->watch = 0;
                engine_ended(engine, why);
                g_free(why);
                return G_SOURCE_REMOVE;
            }
            jsonx_free(msg);
            if (engine->pid == 0) break; // engine_ended ran (e.g. from a callback)
        }
        if (engine->pid == 0) return G_SOURCE_REMOVE;
        if (start > 0) g_string_erase(engine->carry, 0, (gssize)start);
        if ((cond & (G_IO_HUP | G_IO_ERR)) != 0 && engine->carry->len == 0) {
            eof = TRUE;
            break;
        }
    }
    if (eof) {
        engine->watch = 0;
        engine_ended(engine, "The engine stopped.");
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean spawn_engine(AiEngine *engine, const char *engine_path, int model_fd,
                             char **why) {
    const char *argv[] = {engine_path, "--context", "8192", NULL};
    const char *envp[] = {NULL};
    const gint source_fds[] = {model_fd};
    const gint target_fds[] = {3};
    GPid pid = 0;
    gint to_child = -1, from_child = -1;
    GError *error = NULL;
    gboolean ok = g_spawn_async_with_pipes_and_fds(
        NULL, argv, envp, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, -1, -1, -1, source_fds,
        target_fds, 1, &pid, &to_child, &from_child, NULL, &error);
    if (!ok) {
        *why = g_strdup("The engine couldn't be started.");
        if (error != NULL) {
            g_warning("search: could not start AI engine: %s", error->message);
            g_error_free(error);
        }
        return FALSE;
    }
    engine->pid = pid;
    engine->to_engine = to_child;
    engine->from_engine = from_child;
    fcntl(engine->to_engine, F_SETFL, fcntl(engine->to_engine, F_GETFL, 0) | O_NONBLOCK);
    fcntl(engine->from_engine, F_SETFL, fcntl(engine->from_engine, F_GETFL, 0) | O_NONBLOCK);
    engine->ready = FALSE;
    if (engine->carry == NULL) engine->carry = g_string_new(NULL);
    else g_string_truncate(engine->carry, 0);
    GIOChannel *channel = g_io_channel_unix_new(engine->from_engine);
    g_io_channel_set_encoding(channel, NULL, NULL);
    g_io_channel_set_buffered(channel, FALSE);
    engine->watch =
        g_io_add_watch(channel, G_IO_IN | G_IO_HUP | G_IO_ERR, on_engine_readable, engine);
    g_io_channel_unref(channel);
    engine->ready_timeout =
        g_timeout_add_seconds(AI_ENGINE_READY_TIMEOUT, on_engine_ready_timeout, engine);
    return TRUE;
}

static void on_hash_finished(GObject *source, GAsyncResult *res, gpointer data) {
    (void)source;
    AiEngine *engine = data;
    GError *error = NULL;
    gpointer result = g_task_propagate_pointer(G_TASK(res), &error);
    if (error != NULL) {
        char *why = g_strdup(error->message);
        g_error_free(error);
        engine_failed_start(engine, why);
        g_free(why);
        return;
    }
    int fd = GPOINTER_TO_INT(result);
    char *engine_path = ai_engine_engine_path(engine);
    char *why = NULL;
    if (engine_path == NULL || !g_file_test(engine_path, G_FILE_TEST_IS_REGULAR) ||
        access(engine_path, X_OK) != 0) {
        why = g_strdup("The engine isn't installed. Build it with ./engine.sh linux --install.");
    }
    if (why == NULL && !spawn_engine(engine, engine_path, fd, &why)) {
        if (why == NULL) why = g_strdup("The engine couldn't be started.");
    }
    close(fd);
    g_free(engine_path);
    if (why != NULL) {
        engine_failed_start(engine, why);
        g_free(why);
    }
}

static void launch_engine(AiEngine *engine) {
    engine->starting = TRUE;
    if (engine->state != AI_ENGINE_PREPARING) {
        engine->state = AI_ENGINE_PREPARING;
        set_message(engine, "Starting the engine…");
        engine_notify(engine);
    }
    char *engine_path = ai_engine_engine_path(engine);
    if (engine_path == NULL || !g_file_test(engine_path, G_FILE_TEST_IS_REGULAR) ||
        access(engine_path, X_OK) != 0) {
        g_free(engine_path);
        engine_failed_start(engine,
                            "The engine isn't installed. Build it with ./engine.sh linux --install.");
        return;
    }
    g_free(engine_path);
    HashJob *job = g_new0(HashJob, 1);
    job->model_path = ai_engine_model_path(engine);
    job->size = expected_model_size(engine);
    job->sha256 = g_strdup(expected_model_sha(engine));
    GTask *task = g_task_new(NULL, NULL, on_hash_finished, engine);
    g_task_set_task_data(task, job, hash_job_free);
    g_task_run_in_thread(task, hash_thread);
    g_object_unref(task);
}

// ── streams ─────────────────────────────────────────────────────────────────

static char *build_request_line(guint id, const char *system, GPtrArray *messages) {
    GString *out = g_string_new(NULL);
    g_string_append_printf(out, "{\"id\":%u,\"max_tokens\":768,\"temperature\":0.2", id);
    if (system != NULL) {
        g_string_append(out, ",\"system\":");
        jsonx_append_quoted(out, system);
    }
    g_string_append(out, ",\"messages\":[");
    for (guint i = 0; messages != NULL && i < messages->len; i++) {
        AiMessage *message = g_ptr_array_index(messages, i);
        if (message == NULL) continue;
        if (i > 0) g_string_append_c(out, ',');
        g_string_append(out, "{\"role\":");
        jsonx_append_quoted(out, message->role != NULL ? message->role : "user");
        g_string_append(out, ",\"content\":");
        jsonx_append_quoted(out, message->content != NULL ? message->content : "");
        g_string_append_c(out, '}');
    }
    g_string_append(out, "]}");
    return g_string_free(out, FALSE);
}

AiEngineStream *ai_engine_stream(AiEngine *engine, const char *system, GPtrArray *messages,
                                 AiEnginePieceFunc on_piece, AiEngineDoneFunc on_done,
                                 gpointer user_data) {
    if (engine == NULL) return NULL;
    AiEngineStream *stream = g_new0(AiEngineStream, 1);
    stream->engine = engine;
    stream->id = ++engine->next_id;
    stream->on_piece = on_piece;
    stream->on_done = on_done;
    stream->user_data = user_data;
    stream->refs = 1; // the caller's handle
    stream->pending = build_request_line(stream->id, system, messages);
    g_hash_table_insert(engine->streams, GUINT_TO_POINTER(stream->id), stream_ref(stream));
    if (engine->ready && engine->pid > 0) {
        stream->sent = TRUE;
        char *line = g_strdup(stream->pending);
        g_free(stream->pending);
        stream->pending = NULL;
        if (engine->idle_source != 0) {
            g_source_remove(engine->idle_source);
            engine->idle_source = 0;
        }
        engine_send_line(engine, line);
        g_free(line);
        return stream;
    }
    Waiter *w = g_new0(Waiter, 1);
    w->engine = engine;
    w->stream = stream_ref(stream);
    g_ptr_array_add(engine->waiters, w);
    if (!engine->starting && engine->pid == 0) launch_engine(engine);
    return stream;
}

void ai_engine_stream_cancel(AiEngineStream *stream) {
    if (stream == NULL || stream->done || stream->cancelled) return;
    stream->cancelled = TRUE;
    AiEngineStream *held = stream_ref(stream);
    if (g_hash_table_lookup(stream->engine->streams, GUINT_TO_POINTER(stream->id)) == stream)
        g_hash_table_remove(stream->engine->streams, GUINT_TO_POINTER(stream->id));
    if (stream->sent && stream->engine->to_engine >= 0) {
        char stop[64];
        g_snprintf(stop, sizeof stop, "{\"stop\":%u}", stream->id);
        engine_send_line(stream->engine, stop);
    }
    if (stream->pending != NULL) {
        g_free(stream->pending);
        stream->pending = NULL;
    }
    AiEngine *engine = stream->engine;
    if (g_hash_table_size(engine->streams) == 0 && engine->pid > 0) idle_touch(engine);
    stream_unref(held);
}

void ai_engine_stream_unref(AiEngineStream *stream) {
    stream_unref(stream);
}

// ── the model download ──────────────────────────────────────────────────────

static void download_cleanup(AiEngine *engine, gboolean remove_part) {
    if (engine->cancel != NULL) {
        g_cancellable_cancel(engine->cancel);
        g_clear_object(&engine->cancel);
    }
    if (engine->in != NULL) {
        g_input_stream_close(engine->in, NULL, NULL);
        g_clear_object(&engine->in);
    }
    if (engine->out_fd >= 0) {
        close(engine->out_fd);
        engine->out_fd = -1;
    }
    if (engine->msg != NULL) g_clear_object(&engine->msg);
    if (engine->checksum != NULL) {
        g_checksum_free(engine->checksum);
        engine->checksum = NULL;
    }
    if (remove_part && engine->part_path != NULL) unlink(engine->part_path);
    g_clear_pointer(&engine->part_path, g_free);
    engine->got = 0;
    engine->download_active = FALSE;
}

static void download_failed(AiEngine *engine, const char *message) {
    download_cleanup(engine, TRUE);
    engine->state = AI_ENGINE_FAILED;
    engine->progress = 0.0;
    set_message(engine, message);
    engine_notify(engine);
}

static void on_download_read(GObject *source, GAsyncResult *res, gpointer data);
static void on_download_send(GObject *source, GAsyncResult *res, gpointer data);
static void engine_prepare_after_install(AiEngine *engine);

static void on_download_read(GObject *source, GAsyncResult *res, gpointer data) {
    DownloadCtx *ctx = data;
    AiEngine *engine = ctx->engine;
    guint gen = ctx->gen;
    g_free(ctx);
    if (!engine->download_active || engine->download_gen != gen) {
        return;
    }
    GError *error = NULL;
    GBytes *bytes = g_input_stream_read_bytes_finish(G_INPUT_STREAM(source), res, &error);
    if (error != NULL) {
        gboolean cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        g_error_free(error);
        if (cancelled) {
            download_cleanup(engine, TRUE);
            engine->progress = 0.0;
            ai_engine_refresh_state(engine);
        } else {
            download_failed(engine, "The model couldn't be downloaded.");
        }
        return;
    }
    gsize len = 0;
    const char *data_ptr = g_bytes_get_data(bytes, &len);
    if (len == 0) {
        g_bytes_unref(bytes);
        // Complete: check size and SHA-256 before the file gets its real name.
        gint64 expected = expected_model_size(engine);
        const char *want_sha = expected_model_sha(engine);
        gboolean ok = expected <= 0 || engine->got == expected;
        if (ok && want_sha != NULL && want_sha[0] != '\0' && engine->checksum != NULL) {
            guint8 raw[32];
            gsize raw_len = sizeof raw;
            g_checksum_get_digest(engine->checksum, raw, &raw_len);
            GString *hex = g_string_new(NULL);
            for (guint i = 0; i < raw_len; i++) g_string_append_printf(hex, "%02x", raw[i]);
            ok = g_ascii_strcasecmp(hex->str, want_sha) == 0;
            g_string_free(hex, TRUE);
        }
        if (!ok) {
            download_failed(engine, "The model isn't the one Search expects.");
            return;
        }
        if (engine->in != NULL) {
            g_input_stream_close(engine->in, NULL, NULL);
            g_clear_object(&engine->in);
        }
        if (engine->out_fd >= 0) {
            close(engine->out_fd);
            engine->out_fd = -1;
        }
        char *part = g_strdup(engine->part_path);
        char *final = ai_engine_model_path(engine);
        gboolean renamed = rename(part, final) == 0;
        g_free(part);
        g_free(final);
        g_clear_object(&engine->msg);
        g_clear_pointer(&engine->part_path, g_free);
        if (engine->checksum != NULL) {
            g_checksum_free(engine->checksum);
            engine->checksum = NULL;
        }
        if (engine->cancel != NULL) g_clear_object(&engine->cancel);
        engine->download_active = FALSE;
        engine->got = 0;
        if (!renamed) {
            download_failed(engine, "The model couldn't be saved.");
            return;
        }
        // Check that the engine starts with the model before calling it ready.
        engine->progress = 1.0;
        engine_prepare_after_install(engine);
        return;
    }
    gboolean ok = write_all(engine->out_fd, data_ptr, len);
    if (!ok) {
        g_bytes_unref(bytes);
        download_failed(engine, "The model couldn't be saved.");
        return;
    }
    g_checksum_update(engine->checksum, (const guchar *)data_ptr, (gssize)len);
    engine->got += (gint64)len;
    g_bytes_unref(bytes);
    gint64 expected = expected_model_size(engine);
    engine->progress = expected > 0 ? MIN(1.0, (double)engine->got / (double)expected) : 0.0;
    engine_notify(engine);
    if (!engine->download_active || engine->download_gen != gen) return;
    DownloadCtx *next = g_new0(DownloadCtx, 1);
    next->engine = engine;
    next->gen = gen;
    g_input_stream_read_bytes_async(engine->in, 65536, G_PRIORITY_DEFAULT, engine->cancel,
                                    on_download_read, next);
}

static void on_download_send(GObject *source, GAsyncResult *res, gpointer data) {
    DownloadCtx *ctx = data;
    AiEngine *engine = ctx->engine;
    guint gen = ctx->gen;
    g_free(ctx);
    if (!engine->download_active || engine->download_gen != gen) return;
    GError *error = NULL;
    GInputStream *in = soup_session_send_finish(SOUP_SESSION(source), res, &error);
    if (error != NULL) {
        gboolean cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
        g_error_free(error);
        if (cancelled) {
            download_cleanup(engine, TRUE);
            engine->progress = 0.0;
            ai_engine_refresh_state(engine);
        } else {
            download_failed(engine, "The model couldn't be downloaded.");
        }
        return;
    }
    guint status = soup_message_get_status(engine->msg);
    if (status < 200 || status >= 300) {
        g_object_unref(in);
        char *msg = g_strdup_printf("The model couldn't be downloaded (HTTP %u).", status);
        download_failed(engine, msg);
        g_free(msg);
        return;
    }
    char *model = ai_engine_model_path(engine);
    engine->part_path = g_strconcat(model, ".part", NULL);
    g_free(model);
    char *parent = g_path_get_dirname(engine->part_path);
    g_mkdir_with_parents(parent, 0700);
    g_free(parent);
    engine->out_fd = open(engine->part_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (engine->out_fd < 0) {
        g_object_unref(in);
        download_failed(engine, "The model couldn't be saved.");
        return;
    }
    engine->in = in;
    engine->checksum = g_checksum_new(G_CHECKSUM_SHA256);
    DownloadCtx *next = g_new0(DownloadCtx, 1);
    next->engine = engine;
    next->gen = gen;
    g_input_stream_read_bytes_async(engine->in, 65536, G_PRIORITY_DEFAULT, engine->cancel,
                                    on_download_read, next);
}

// ── installing ──────────────────────────────────────────────────────────────

static void engine_prepare_after_install(AiEngine *engine) {
    if (!ai_engine_engine_installed(engine)) {
        engine->state = AI_ENGINE_FAILED;
        engine->progress = 0.0;
        set_message(engine, "The engine isn't installed. Build it with ./engine.sh linux --install.");
        engine_notify(engine);
        return;
    }
    if (engine->ready && engine->pid > 0) {
        engine->state = AI_ENGINE_READY;
        engine->progress = 0.0;
        set_message(engine, "Ready to run on this device");
        engine_notify(engine);
        return;
    }
    engine->state = AI_ENGINE_PREPARING;
    set_message(engine, "Starting the engine…");
    engine_notify(engine);
    // The engine is started now, so a broken model or engine shows up here
    // and not on the first page; engine_ready() sets READY once it answers.
    if (!engine->starting && engine->pid == 0) launch_engine(engine);
}

void ai_engine_install(AiEngine *engine) {
    if (engine == NULL) return;
    if (engine->download_active || engine->starting || engine->state == AI_ENGINE_PREPARING) return;
    if (!ai_engine_engine_installed(engine)) {
        engine->state = AI_ENGINE_FAILED;
        engine->progress = 0.0;
        set_message(engine, "The engine isn't installed. Build it with ./engine.sh linux --install.");
        engine_notify(engine);
        return;
    }
    if (ai_engine_model_installed(engine)) {
        engine_prepare_after_install(engine);
        return;
    }
    // Download the pinned model.
    engine->download_gen++;
    engine->download_active = TRUE;
    engine->state = AI_ENGINE_DOWNLOADING;
    engine->progress = 0.0;
    set_message(engine, "Downloading the model…");
    engine_notify(engine);
    engine->soup = soup_session_new_with_options("max-conns", 1u, NULL);
    engine->cancel = g_cancellable_new();
    soup_session_set_timeout(engine->soup, 0);
    engine->msg = soup_message_new("GET", expected_model_url(engine));
    if (engine->msg == NULL) {
        download_failed(engine, "The model couldn't be downloaded.");
        return;
    }
    DownloadCtx *ctx = g_new0(DownloadCtx, 1);
    ctx->engine = engine;
    ctx->gen = engine->download_gen;
    soup_session_send_async(engine->soup, engine->msg, G_PRIORITY_DEFAULT, engine->cancel,
                            on_download_send, ctx);
}

void ai_engine_cancel_install(AiEngine *engine) {
    if (engine == NULL || !engine->download_active) return;
    engine->download_gen++;
    download_cleanup(engine, TRUE);
    engine->progress = 0.0;
    ai_engine_refresh_state(engine);
}

void ai_engine_remove(AiEngine *engine) {
    if (engine == NULL) return;
    engine->download_gen++;
    download_cleanup(engine, TRUE);
    if (engine->idle_source != 0) {
        g_source_remove(engine->idle_source);
        engine->idle_source = 0;
    }
    if (engine->pid > 0 || engine->ready || engine->starting) engine_ended(engine, "Removed.");
    char *model = ai_engine_model_path(engine);
    unlink(model);
    g_free(model);
    char *dir = g_build_filename(engine->data_root, "AI", "Models", NULL);
    rmdir(dir);
    g_free(dir);
    engine->state = AI_ENGINE_ABSENT;
    engine->progress = 0.0;
    ai_engine_refresh_state(engine);
}

void ai_engine_free(AiEngine *engine) {
    if (engine == NULL) return;
    engine->change = NULL;
    engine->download_gen++;
    download_cleanup(engine, TRUE);
    if (engine->soup != NULL) g_clear_object(&engine->soup);
    if (engine->idle_source != 0) {
        g_source_remove(engine->idle_source);
        engine->idle_source = 0;
    }
    if (engine->pid > 0 || engine->ready || engine->starting) engine_ended(engine, "Search closed.");
    // Free waiters (normally empty at this point).
    for (guint i = 0; i < engine->waiters->len; i++) {
        Waiter *w = g_ptr_array_index(engine->waiters, i);
        stream_unref(w->stream);
        g_free(w);
    }
    g_ptr_array_free(engine->waiters, TRUE);
    g_hash_table_destroy(engine->streams);
    if (engine->carry != NULL) g_string_free(engine->carry, TRUE);
    g_free(engine->data_root);
    g_free(engine->ov_engine);
    g_free(engine->ov_model);
    g_free(engine->ov_sha);
    g_free(engine->ov_url);
    g_free(engine->message);
    g_free(engine);
}
