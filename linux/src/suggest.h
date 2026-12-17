// Live suggestions from the chosen search engine, the way
// Sources/Search/EngineSuggest.swift does it: plain words only, never in a
// private tab, and off unless Settings turns them on.
#ifndef SEARCH_SUGGEST_H
#define SEARCH_SUGGEST_H

#include <glib.h>

#include "settings.h"

#define SUGGEST_MAX 8
#define SUGGEST_DEBOUNCE_MS 200

// Where each engine answers, as OpenSearch JSON ["words", ["one", ...]].
// NULL for an engine with no usable endpoint.
const char *suggest_endpoint_for_engine(Engine engine);

// Whether these words may leave the machine: no addresses, hosts, paths,
// email addresses, long pastes or key-like tokens.
gboolean suggest_sendable(const char *typed);
gboolean suggest_secret_like(const char *token);

// The request URL for `words` using `endpoint_template` (with %s), or NULL
// when the template is not https (or loopback http when allowed for tests).
char *suggest_query_url(const char *words, const char *endpoint_template,
                        gboolean allow_http_loopback);

// The suggestions in an OpenSearch/JSON answer: trimmed, deduplicated,
// without what was typed, at most `limit` (never more than SUGGEST_MAX).
GPtrArray *suggest_parse(const char *data, gsize len, const char *asked, guint limit);

// A completion row, from history, bookmarks or the search engine.
typedef enum {
    SUGGEST_SOURCE_HISTORY,
    SUGGEST_SOURCE_BOOKMARK,
    SUGGEST_SOURCE_ENGINE,
} SuggestSource;

typedef struct {
    char *text; // URL for local rows, the suggested words for an engine row
    char *title;
    SuggestSource source;
} SuggestRow;

SuggestRow *suggest_row_new(const char *text, const char *title, SuggestSource source);
void suggest_row_free(gpointer row);
// An empty GPtrArray of SuggestRow*, freed with g_ptr_array_unref().
GPtrArray *suggest_rows_new(void);

// Merge local rows (history first, then bookmarks) with engine words, rank
// them and return at most `limit` rows. The input arrays are not owned.
GPtrArray *suggest_merge(const char *typed, GPtrArray *history, GPtrArray *bookmarks,
                         GPtrArray *engine_words, guint limit);

// Async fetcher: debounce, one request at a time, the previous one cancelled.
typedef struct SuggestClient SuggestClient;
// `words` are the trimmed words that were asked; ownership of the returned
// array (char*) passes to the callback.
typedef void (*SuggestCallback)(GPtrArray *words, const char *asked, gpointer data);

SuggestClient *suggest_client_new(void);
void suggest_client_free(SuggestClient *client);
void suggest_client_set_debounce_ms(SuggestClient *client, guint ms);
void suggest_client_set_allow_http_loopback(SuggestClient *client, gboolean allow);
void suggest_client_set_proxy(SuggestClient *client, const char *proxy);
void suggest_client_ask(SuggestClient *client, const char *words,
                        const char *endpoint_template, SuggestCallback callback,
                        gpointer data);
void suggest_client_cancel(SuggestClient *client);

#endif
