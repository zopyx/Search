// The local llama.cpp engine ("On this device"): Search starts a small
// program of its own (Engine/search-ai-engine.cpp, built by engine.sh), which
// runs the Qwen3 1.7B model on this machine and talks to Search over its
// standard input and output, one JSON object per line. Nothing about the page
// leaves the device.
//
// The macOS original (AIEngine.swift) takes the engine from a signed feed and
// checks its code signature and sandbox. Linux has no such feed and no code
// signature: the engine is built locally by ./engine.sh linux --install and
// kept under <data>/AI/Engine/<version>/search-ai-engine; the model is
// downloaded from the pinned address and checked against its pinned size and
// SHA-256 before it is used, and checked again every time the engine starts
// (on the very file descriptor the engine gets). It is stopped after five
// idle minutes, giving its memory back.
//
// Plain GLib + libsoup, no GTK: state, the pinned download and the streaming
// client run headless in the unit tests against a fake engine and a local
// HTTP server.
#ifndef SEARCH_AI_ENGINE_H
#define SEARCH_AI_ENGINE_H

#include <glib.h>

#define AI_ENGINE_MODEL_NAME "Qwen3 1.7B"
#define AI_ENGINE_MODEL_URL                                                                       \
    "https://huggingface.co/unsloth/Qwen3-1.7B-GGUF/resolve/d7f544eead698dbd1f15126ef60b45a1e1933222/" \
    "Qwen3-1.7B-Q4_K_M.gguf"
#define AI_ENGINE_MODEL_SHA256 "b139949c5bd74937ad8ed8c8cf3d9ffb1e99c866c823204dc42c0d91fa181897"
#define AI_ENGINE_MODEL_SIZE (1107409472LL)
#define AI_ENGINE_CONTEXT 8192

typedef enum {
    AI_ENGINE_ABSENT,      // model or engine missing
    AI_ENGINE_DOWNLOADING, // fetching the model
    AI_ENGINE_PREPARING,   // checking the model and starting the engine
    AI_ENGINE_READY,       // installed; the engine runs while it is needed
    AI_ENGINE_FAILED,      // last install/start failed (message says why)
} AiEngineState;

typedef struct AiEngine AiEngine;
typedef struct AiEngineStream AiEngineStream;

typedef void (*AiEngineChangeFunc)(AiEngine *engine, gpointer user_data);
typedef void (*AiEnginePieceFunc)(const char *piece, gpointer user_data);
typedef void (*AiEngineDoneFunc)(const char *error, gpointer user_data);

// data_root is the profile's data directory root (e.g. ~/.local/share/search-linux).
AiEngine *ai_engine_new(const char *data_root);
void ai_engine_free(AiEngine *engine);

// Test seam (macOS Store.testing): use this engine binary/model instead of
// the installed ones. model_size/sha256 NULL or <= 0 skip the pinned check;
// model_url replaces the download address. Only for tests.
void ai_engine_set_override(AiEngine *engine, const char *engine_path, const char *model_path,
                            gint64 model_size, const char *model_sha256, const char *model_url);

AiEngineState ai_engine_get_state(AiEngine *engine);
const char *ai_engine_message(AiEngine *engine); // human-readable state/error text
double ai_engine_progress(AiEngine *engine);     // 0..1 while downloading
gboolean ai_engine_model_installed(AiEngine *engine);
gboolean ai_engine_engine_installed(AiEngine *engine);
gint64 ai_engine_download_size(AiEngine *engine); // bytes still to download
gint64 ai_engine_installed_size(AiEngine *engine);
void ai_engine_refresh_state(AiEngine *engine);
void ai_engine_set_idle_seconds(AiEngine *engine, int seconds); // tests: 0 keeps it running

void ai_engine_set_change_func(AiEngine *engine, AiEngineChangeFunc func, gpointer user_data);
// Downloads the pinned model (size and SHA-256 checked as it arrives) and
// checks that the engine starts.
void ai_engine_install(AiEngine *engine);
void ai_engine_cancel_install(AiEngine *engine);
// Stops the engine and deletes the downloaded model. A locally built engine
// binary stays where it is installed.
void ai_engine_remove(AiEngine *engine);
void ai_engine_stop(AiEngine *engine);

// Streams an answer from the local engine: one request with the system
// message and the conversation (AiMessage* from ai.h: role/content). The
// callbacks run on the main context; `error` is NULL when the answer is
// complete. Cancel suppresses all further callbacks. Free the handle with
// ai_engine_stream_unref.
AiEngineStream *ai_engine_stream(AiEngine *engine, const char *system, GPtrArray *messages,
                                 AiEnginePieceFunc on_piece, AiEngineDoneFunc on_done,
                                 gpointer user_data);
void ai_engine_stream_cancel(AiEngineStream *stream);
void ai_engine_stream_unref(AiEngineStream *stream);

// Where the pinned model and the newest installed engine live.
char *ai_engine_model_path(AiEngine *engine);
char *ai_engine_engine_path(AiEngine *engine);
gboolean ai_engine_running(AiEngine *engine);

#endif
