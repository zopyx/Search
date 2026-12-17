// The AI add-on: page reading for a model, prompt construction, the request
// and response JSON, and an OpenAI-compatible chat endpoint over libsoup.
//
// Local-first and opt-in: nothing here runs until the person turns AI on in
// Settings › AI and asks about a page. The API key is never put in the
// address or a log line; errors are stripped of it before they reach the UI.
//
// Plain GLib + libsoup so the prompt/JSON logic and the streaming client run
// headless in the unit tests against a local mock server.
#ifndef SEARCH_AI_H
#define SEARCH_AI_H

#include <glib.h>

#define AI_DEFAULT_ENDPOINT "http://127.0.0.1:11434/v1"
#define AI_DEFAULT_MODEL "qwen3:1.7b"
// About 6,000 tokens: the start and the end of a longer page are kept.
#define AI_PAGE_LIMIT 24000
// Longer than any answer about a page needs.
#define AI_ANSWER_LIMIT 16000

typedef enum {
    AI_ASK_SUMMARY,
    AI_ASK_QUESTION,
    AI_ASK_DRAFT,
} AiAskKind;

typedef struct {
    char *title;
    char *url; // without query, fragment or userinfo
    char *text;
    GPtrArray *links; // char*, visible http(s) links on the page
    gboolean cut;     // the page was too long: its middle was left out
    gboolean addressed; // the page has words addressed to an AI
} AiPageRead;

typedef struct {
    char *role; // "user" or "assistant"
    char *content;
} AiMessage;

// JSON string quoting (including the surrounding quotes), control characters,
// quotes, backslashes and U+2028/U+2029 escaped; UTF-8 passes through.
char *ai_json_quote(const char *text);

// Whether an endpoint address may be contacted: https, or plain http on the
// loopback interface only, and never with userinfo in the address.
gboolean ai_url_allowed(const char *url);
gboolean ai_endpoint_is_local(const char *endpoint);
// "scheme://host[:port]" for keyring lookups; NULL for an invalid endpoint.
char *ai_endpoint_id(const char *endpoint);
// The chat completions URL for an OpenAI-compatible endpoint (base URL or the
// full /chat/completions URL). Uses AI_DEFAULT_ENDPOINT when empty.
char *ai_chat_url(const char *endpoint);
// The page address without query, fragment or userinfo, at most 300 chars.
char *ai_clean_url(const char *url);

// Whether text looks written to steer a model rather than a reader.
gboolean ai_addresses_ai(const char *text);

// Shapes a page read for the model: cleans the URL, truncates a long page to
// its start and end, detects addressed-AI text. Takes copies of everything.
AiPageRead *ai_page_read_new(const char *title, const char *url, const char *text, GPtrArray *links);
void ai_page_read_free(AiPageRead *read);

// The instructions sent as the system message, and the first message of a
// conversation about the page, with the page fenced by a fresh marker.
const char *ai_system_prompt(void);
char *ai_new_fence(void);
char *ai_opening_prompt(const AiPageRead *read, AiAskKind ask, const char *question, const char *fence);

AiMessage *ai_message_new(const char *role, const char *content);
void ai_message_free(AiMessage *message);
GPtrArray *ai_messages_new(void); // free func ai_message_free

// OpenAI chat completions request body with model, stream, temperature,
// max_tokens and system + conversation messages.
char *ai_build_request_json(const char *model, const char *system, GPtrArray *messages, gboolean stream);

// Parsers. ai_parse_chat_response reads choices[0].message.content (plain
// response); ai_parse_stream_data reads choices[0].delta.content from one SSE
// "data:" JSON object. Both report a provider error message as a GError.
char *ai_parse_chat_response(const char *json, gsize len, GError **error);
char *ai_parse_stream_data(const char *json, gsize len, GError **error);
// The error.message inside a provider JSON body, or NULL.
char *ai_parse_error_message(const char *json, gsize len);

// Removes every occurrence of key from text ([redacted]); NULL text -> "".
char *ai_redact(const char *text, const char *key);
// A readable error for a non-2xx response, with any echoed key removed.
char *ai_error_text(guint status, const char *body, gsize len, const char *key);

// ── streaming HTTP client ───────────────────────────────────────────────────

typedef struct AiStream AiStream;
typedef void (*AiStreamPieceFunc)(const char *piece, gpointer user_data);
typedef void (*AiStreamDoneFunc)(const char *error, gpointer user_data); // error NULL on success

// POSTs request_json to the endpoint's chat completions URL. Server-sent
// events yield text pieces as they arrive; a plain JSON response is read as a
// whole and delivered as one piece. The callbacks run on the main context and
// never receive the API key. ai_stream_cancel stops the request and suppresses
// callbacks; free the handle with ai_stream_unref.
AiStream *ai_stream_start(const char *endpoint, const char *request_json, const char *api_key,
                          AiStreamPieceFunc on_piece, AiStreamDoneFunc on_done, gpointer user_data);
void ai_stream_cancel(AiStream *stream);
void ai_stream_unref(AiStream *stream);

#endif
