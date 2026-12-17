#include "suggest.h"

#include "address.h"
#include "omnibox.h"

#include <libsoup/soup.h>
#include <string.h>

const char *suggest_endpoint_for_engine(Engine engine) {
    switch (engine) {
    case ENGINE_GOOGLE:
        return "https://suggestqueries.google.com/complete/search?client=firefox&q=%s";
    case ENGINE_DUCKDUCKGO:
        return "https://duckduckgo.com/ac/?q=%s&type=list";
    case ENGINE_BING:
        return "https://www.bing.com/osjson.aspx?query=%s";
    case ENGINE_ECOSIA:
        return "https://ac.ecosia.org/autocomplete?q=%s&type=list";
    case ENGINE_STARTPAGE:
        return "https://www.startpage.com/osuggestions?q=%s";
    case ENGINE_KAGI:
        return "https://kagi.com/api/autosuggest?q=%s";
    case ENGINE_BRAVE:
        return "https://search.brave.com/api/suggest?q=%s";
    case ENGINE_QWANT:
        return "https://api.qwant.com/api/suggest/?q=%s&client=opensearch";
    }
    return NULL;
}

// ── privacy filter ──────────────────────────────────────────────────────────

static gboolean token_has_alpha(const char *token) {
    for (const char *p = token; *p; p++) {
        if (g_ascii_isalpha(*p)) return TRUE;
    }
    return FALSE;
}

gboolean suggest_secret_like(const char *token) {
    if (token == NULL) return FALSE;
    glong chars = g_utf8_strlen(token, -1);
    gboolean letters = FALSE, digits = FALSE;
    gboolean ascii_key = TRUE;
    for (const char *p = token; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (g_ascii_isalpha(c)) letters = TRUE;
        if (g_ascii_isdigit(c)) digits = TRUE;
        if (!(g_ascii_isalnum(c) || c == '+' || c == '/' || c == '=' || c == '_' || c == '-')) {
            ascii_key = FALSE;
        }
        if (c >= 0x80) ascii_key = FALSE;
    }
    // A long run mixing letters and digits: a password, token or code.
    if (chars >= 12 && letters && digits) return TRUE;
    // A long number or numbered run: a card, phone or account.
    if (chars >= 9 && digits) {
        gboolean digits_dashes = TRUE;
        for (const char *p = token; *p; p++) {
            if (!g_ascii_isdigit(*p) && *p != '-') {
                digits_dashes = FALSE;
                break;
            }
        }
        if (digits_dashes) return TRUE;
    }
    // Long and unbroken in the alphabet keys are written in.
    if (chars >= 24 && ascii_key) return TRUE;
    return FALSE;
}

// A scheme at the start of a token: mailto:x, javascript:..., localhost:3000.
static gboolean scheme_token(const char *token) {
    if (token == NULL || !g_ascii_isalpha(token[0])) return FALSE;
    const char *colon = strchr(token, ':');
    if (colon == NULL || colon == token || colon[1] == '\0') return FALSE;
    for (const char *p = token; p < colon; p++) {
        if (!(g_ascii_isalnum(*p) || *p == '+' || *p == '-' || *p == '.')) return FALSE;
    }
    return TRUE;
}

static gboolean has_host_like_token(const char *token) {
    if (strchr(token, '.') == NULL) return FALSE;
    // 1.2.3 is still a search; example.com or node.js is not sent.
    return token_has_alpha(token);
}

gboolean suggest_sendable(const char *typed) {
    if (typed == NULL) return FALSE;
    char *text = g_strstrip(g_strdup(typed));
    gboolean ok = TRUE;
    if (text[0] == '\0' || g_utf8_strlen(text, -1) > 80 || strchr(text, '\n') || strchr(text, '\r')) {
        ok = FALSE;
    }
    if (!ok) {
        g_free(text);
        return FALSE;
    }

    char **tokens = g_strsplit_set(text, " \t", -1);
    const char *first = NULL;
    for (int i = 0; tokens[i]; i++) {
        if (tokens[i][0] != '\0') {
            first = tokens[i];
            break;
        }
    }
    if (first == NULL || scheme_token(first)) ok = FALSE;
    if (ok && (first[0] == '/' || first[0] == '~' || g_str_has_prefix(first, "./") ||
               g_str_has_prefix(first, "../") || strchr(text, '\\') != NULL)) {
        ok = FALSE;
    }
    for (int i = 0; ok && tokens[i]; i++) {
        const char *token = tokens[i];
        if (token[0] == '\0') continue;
        // Paths, URLs, email addresses, host-like names, key-like strings.
        if (strchr(token, '/') || strchr(token, '\\') || strchr(token, '@') ||
            strstr(token, "://") || has_host_like_token(token) || suggest_secret_like(token)) {
            ok = FALSE;
        }
    }
    g_strfreev(tokens);
    g_free(text);
    return ok;
}

// ── URL and parsing ─────────────────────────────────────────────────────────

char *suggest_query_url(const char *words, const char *endpoint_template,
                        gboolean allow_http_loopback) {
    if (words == NULL || endpoint_template == NULL) return NULL;
    const char *mark = strstr(endpoint_template, "%s");
    if (mark == NULL) return NULL;
    char *escaped = address_escape_words(words);
    GString *out = g_string_new(NULL);
    g_string_append_len(out, endpoint_template, (gssize)(mark - endpoint_template));
    g_string_append(out, escaped);
    g_string_append(out, mark + 2);
    g_free(escaped);
    char *url = g_string_free(out, FALSE);

    gboolean allowed = g_str_has_prefix(url, "https://");
    if (!allowed && allow_http_loopback) {
        const char *host = NULL;
        if (g_ascii_strncasecmp(url, "http://127.0.0.1", 16) == 0) host = url + 16;
        else if (g_ascii_strncasecmp(url, "http://localhost", 16) == 0) host = url + 16;
        if (host != NULL && (*host == '\0' || *host == ':' || *host == '/' || *host == '?')) {
            allowed = TRUE;
        }
    }
    if (!allowed) {
        g_free(url);
        return NULL;
    }
    return url;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static const char *skip_json_string(const char *p) {
    if (*p != '"') return p;
    p++;
    while (*p) {
        if (*p == '\\' && p[1]) {
            p += 2;
            continue;
        }
        if (*p == '"') return p + 1;
        p++;
    }
    return p;
}

static const char *skip_json_value(const char *p) {
    p = skip_ws(p);
    if (*p == '"') return skip_json_string(p);
    if (*p == '[' || *p == '{') {
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                p = skip_json_string(p);
                continue;
            }
            if (*p == '[' || *p == '{') {
                depth++;
            } else if (*p == ']' || *p == '}') {
                depth--;
                p++;
                if (depth <= 0) return p;
                continue;
            }
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != ']' && *p != '}') p++;
    return p;
}

static void append_utf8(GString *out, gunichar c) {
    char buf[6];
    int n = g_unichar_to_utf8(c, buf);
    g_string_append_len(out, buf, n);
}

static gboolean read_hex4(const char *p, gunichar *value) {
    gunichar v = 0;
    for (int i = 0; i < 4; i++) {
        if (!g_ascii_isxdigit(p[i])) return FALSE;
        v = v * 16 + (gunichar)g_ascii_xdigit_value(p[i]);
    }
    *value = v;
    return TRUE;
}

// Parses a JSON string at *pp (which points to '"') and advances past it.
static char *parse_json_string(const char **pp) {
    const char *p = *pp;
    if (*p != '"') return NULL;
    p++;
    GString *out = g_string_new(NULL);
    while (*p && *p != '"') {
        if (*p != '\\') {
            g_string_append_c(out, *p++);
            continue;
        }
        p++;
        switch (*p) {
        case '"': g_string_append_c(out, '"'); p++; break;
        case '\\': g_string_append_c(out, '\\'); p++; break;
        case '/': g_string_append_c(out, '/'); p++; break;
        case 'b': g_string_append_c(out, '\b'); p++; break;
        case 'f': g_string_append_c(out, '\f'); p++; break;
        case 'n': g_string_append_c(out, '\n'); p++; break;
        case 'r': g_string_append_c(out, '\r'); p++; break;
        case 't': g_string_append_c(out, '\t'); p++; break;
        case 'u': {
            gunichar v = 0;
            if (!read_hex4(p + 1, &v)) {
                g_string_free(out, TRUE);
                return NULL;
            }
            p += 5;
            if (v >= 0xD800 && v <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                gunichar low = 0;
                if (read_hex4(p + 2, &low) && low >= 0xDC00 && low <= 0xDFFF) {
                    v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                    p += 6;
                }
            }
            append_utf8(out, v);
            break;
        }
        default:
            // Unknown escape: keep the escaped character.
            if (*p) g_string_append_c(out, *p++);
            break;
        }
    }
    if (*p != '"') {
        g_string_free(out, TRUE);
        return NULL;
    }
    *pp = p + 1;
    return g_string_free(out, FALSE);
}

static void add_word(GPtrArray *out, GHashTable *seen, const char *raw, guint limit) {
    if (out->len >= limit) return;
    char *clean = g_strstrip(g_strdup(raw));
    if (clean[0] == '\0' || strchr(clean, '\n') || strchr(clean, '\r') ||
        g_utf8_strlen(clean, -1) > 200) {
        g_free(clean);
        return;
    }
    char *key = g_utf8_strdown(clean, -1);
    if (!g_hash_table_contains(seen, key)) {
        g_hash_table_add(seen, key);
        g_ptr_array_add(out, clean);
    } else {
        g_free(key);
        g_free(clean);
    }
}

static void parse_string_array(const char *p, GPtrArray *out, GHashTable *seen, guint limit) {
    if (*p != '[') return;
    p++;
    while (*p && out->len < limit) {
        p = skip_ws(p);
        if (*p == ']' || *p == '\0') break;
        if (*p == '"') {
            char *s = parse_json_string(&p);
            if (s == NULL) break;
            add_word(out, seen, s, limit);
            g_free(s);
        } else {
            const char *next = skip_json_value(p);
            if (next == p) break;
            p = next;
        }
        p = skip_ws(p);
        if (*p == ',') {
            p++;
            continue;
        }
        break;
    }
}

GPtrArray *suggest_parse(const char *data, gsize len, const char *asked, guint limit) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    if (data == NULL || limit == 0) return out;
    if (limit > SUGGEST_MAX) limit = SUGGEST_MAX;
    char *json = g_strndup(data, len);
    char *trimmed = g_strstrip(g_strdup(asked ? asked : ""));
    char *asked_lower = g_utf8_strdown(trimmed, -1);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_hash_table_add(seen, asked_lower);
    g_free(trimmed);

    gboolean parsed = FALSE;
    const char *p = skip_ws(json);
    if (*p == '[') {
        p++;
        p = skip_ws(p);
        if (*p == '"') {
            // OpenSearch: ["what was asked", ["one", "two"]]
            const char *after_first = skip_ws(skip_json_value(p));
            if (*after_first == ',') {
                after_first = skip_ws(after_first + 1);
                if (*after_first == '[') {
                    parse_string_array(after_first, out, seen, limit);
                    parsed = TRUE;
                }
            }
        }
    }
    if (!parsed) {
        // DuckDuckGo's older shape: [{"phrase": "..."}, ...]
        const char *q = json;
        while (out->len < limit && (q = strstr(q, "\"phrase\"")) != NULL) {
            q += strlen("\"phrase\"");
            q = skip_ws(q);
            if (*q != ':') continue;
            q = skip_ws(q + 1);
            if (*q != '"') continue;
            char *s = parse_json_string(&q);
            if (s != NULL) {
                add_word(out, seen, s, limit);
                g_free(s);
            }
        }
    }
    g_hash_table_unref(seen);
    g_free(json);
    return out;
}

// ── merging and ranking ─────────────────────────────────────────────────────

SuggestRow *suggest_row_new(const char *text, const char *title, SuggestSource source) {
    SuggestRow *row = g_new0(SuggestRow, 1);
    row->text = g_strdup(text ? text : "");
    row->title = g_strdup(title ? title : "");
    row->source = source;
    return row;
}

void suggest_row_free(gpointer data) {
    SuggestRow *row = data;
    if (row == NULL) return;
    g_free(row->text);
    g_free(row->title);
    g_free(row);
}

GPtrArray *suggest_rows_new(void) {
    return g_ptr_array_new_with_free_func(suggest_row_free);
}

typedef struct {
    char *text;
    char *title;
    char *lower;
    SuggestSource source;
    int score;
    guint order;
} MergeCandidate;

static void candidate_free(gpointer data) {
    MergeCandidate *c = data;
    if (c == NULL) return;
    g_free(c->text);
    g_free(c->title);
    g_free(c->lower);
    g_free(c);
}

static int local_score(const char *typed_lower, const char *text, const char *title,
                       SuggestSource source) {
    int score;
    char *text_lower = g_utf8_strdown(text ? text : "", -1);
    char *title_lower = g_utf8_strdown(title ? title : "", -1);
    if ((typed_lower[0] != '\0' && strcmp(text_lower, typed_lower) == 0) ||
        (typed_lower[0] != '\0' && strcmp(title_lower, typed_lower) == 0)) {
        score = 95;
    } else if (typed_lower[0] != '\0' &&
               (g_str_has_prefix(text_lower, typed_lower) ||
                g_str_has_prefix(title_lower, typed_lower))) {
        score = 75;
    } else if (typed_lower[0] == '\0') {
        score = 45;
    } else {
        // Exact words and words with a forgiven typo rank below prefix
        // matches but above unrelated rows.
        int fuzzy = fuzzy_match_score(typed_lower, text_lower);
        int by_title = fuzzy_match_score(typed_lower, title_lower);
        if (fuzzy < 0) fuzzy = by_title;
        else if (by_title > fuzzy) fuzzy = by_title;
        if (fuzzy < 0) score = 20;
        else score = fuzzy > 0 ? 44 : 36;
    }
    g_free(text_lower);
    g_free(title_lower);
    return score + (source == SUGGEST_SOURCE_HISTORY ? 3 : 2);
}

static int engine_score(const char *typed_lower, const char *word) {
    if (typed_lower[0] == '\0') return 40;
    char *lower = g_utf8_strdown(word ? word : "", -1);
    int score = g_str_has_prefix(lower, typed_lower) ? 65 : 40;
    g_free(lower);
    return score;
}

static int compare_candidate(gconstpointer a, gconstpointer b) {
    const MergeCandidate *ca = *(const MergeCandidate *const *)a;
    const MergeCandidate *cb = *(const MergeCandidate *const *)b;
    if (ca->score != cb->score) return cb->score - ca->score;
    if (ca->order < cb->order) return -1;
    if (ca->order > cb->order) return 1;
    return 0;
}

static void add_local_candidates(GPtrArray *cands, const char *typed_lower, GPtrArray *rows,
                                 SuggestSource source, guint *order) {
    if (rows == NULL) return;
    for (guint i = 0; i < rows->len; i++) {
        SuggestRow *row = g_ptr_array_index(rows, i);
        if (row == NULL || row->text == NULL || row->text[0] == '\0') continue;
        MergeCandidate *c = g_new0(MergeCandidate, 1);
        c->text = g_strdup(row->text);
        c->title = g_strdup(row->title ? row->title : "");
        c->lower = g_utf8_strdown(c->text, -1);
        c->source = source;
        c->score = local_score(typed_lower, c->text, c->title, source);
        c->order = (*order)++;
        g_ptr_array_add(cands, c);
    }
}

GPtrArray *suggest_merge(const char *typed, GPtrArray *history, GPtrArray *bookmarks,
                         GPtrArray *engine_words, guint limit) {
    GPtrArray *result = suggest_rows_new();
    if (limit == 0) return result;
    char *trimmed = g_strstrip(g_strdup(typed ? typed : ""));
    char *typed_lower = g_utf8_strdown(trimmed, -1);
    g_free(trimmed);

    GPtrArray *cands = g_ptr_array_new_with_free_func(candidate_free);
    guint order = 0;
    add_local_candidates(cands, typed_lower, history, SUGGEST_SOURCE_HISTORY, &order);
    add_local_candidates(cands, typed_lower, bookmarks, SUGGEST_SOURCE_BOOKMARK, &order);
    if (engine_words != NULL) {
        for (guint i = 0; i < engine_words->len; i++) {
            const char *word = g_ptr_array_index(engine_words, i);
            if (word == NULL || word[0] == '\0') continue;
            char *lower = g_utf8_strdown(word, -1);
            if (strcmp(lower, typed_lower) == 0) {
                g_free(lower);
                continue;
            }
            MergeCandidate *c = g_new0(MergeCandidate, 1);
            c->text = g_strdup(word);
            c->title = g_strdup("");
            c->lower = lower;
            c->source = SUGGEST_SOURCE_ENGINE;
            c->score = engine_score(typed_lower, word);
            c->order = order++;
            g_ptr_array_add(cands, c);
        }
    }

    g_ptr_array_sort(cands, compare_candidate);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < cands->len && result->len < limit; i++) {
        MergeCandidate *c = g_ptr_array_index(cands, i);
        if (g_hash_table_contains(seen, c->lower)) continue;
        g_hash_table_add(seen, g_strdup(c->lower));
        g_ptr_array_add(result, suggest_row_new(c->text, c->title, c->source));
    }
    g_hash_table_unref(seen);
    g_ptr_array_unref(cands);
    g_free(typed_lower);
    return result;
}

// ── async client ────────────────────────────────────────────────────────────

typedef struct SuggestRequest {
    SuggestClient *client;
    SoupMessage *message;
    GCancellable *cancellable;
    char *words;
    SuggestCallback callback;
    gpointer data;
    guint generation;
    gboolean cancelled;
} SuggestRequest;

struct SuggestClient {
    SoupSession *session;
    GProxyResolver *resolver;
    guint debounce_ms;
    gboolean allow_http_loopback;
    guint generation;
    guint debounce_id;
    guint parse_limit;
    char *pending_words;
    char *pending_endpoint;
    SuggestCallback pending_callback;
    gpointer pending_data;
    SuggestRequest *current;
};

SuggestClient *suggest_client_new(void) {
    SuggestClient *client = g_new0(SuggestClient, 1);
    client->session = soup_session_new();
    soup_session_set_user_agent(client->session, "Search/1.0 (Linux)");
    soup_session_set_timeout(client->session, 2);
    soup_session_set_idle_timeout(client->session, 2);
    client->debounce_ms = SUGGEST_DEBOUNCE_MS;
    client->parse_limit = SUGGEST_MAX;
    return client;
}

void suggest_client_cancel(SuggestClient *client) {
    if (client == NULL) return;
    client->generation++;
    if (client->debounce_id != 0) {
        g_source_remove(client->debounce_id);
        client->debounce_id = 0;
    }
    g_clear_pointer(&client->pending_words, g_free);
    g_clear_pointer(&client->pending_endpoint, g_free);
    client->pending_callback = NULL;
    client->pending_data = NULL;
    if (client->current != NULL) {
        client->current->cancelled = TRUE;
        g_cancellable_cancel(client->current->cancellable);
        client->current = NULL;
    }
}

void suggest_client_free(SuggestClient *client) {
    if (client == NULL) return;
    SuggestRequest *current = client->current;
    suggest_client_cancel(client);
    if (current != NULL) current->client = NULL;
    if (client->resolver != NULL) g_object_unref(client->resolver);
    if (client->session != NULL) g_object_unref(client->session);
    g_free(client);
}

void suggest_client_set_debounce_ms(SuggestClient *client, guint ms) {
    if (client != NULL) client->debounce_ms = ms;
}

void suggest_client_set_allow_http_loopback(SuggestClient *client, gboolean allow) {
    if (client != NULL) client->allow_http_loopback = allow;
}

void suggest_client_set_proxy(SuggestClient *client, const char *proxy) {
    if (client == NULL) return;
    char *trimmed = g_strstrip(g_strdup(proxy ? proxy : ""));
    if (trimmed[0] == '\0') {
        GProxyResolver *fallback = g_proxy_resolver_get_default();
        soup_session_set_proxy_resolver(client->session, fallback);
        if (client->resolver != NULL) {
            g_object_unref(client->resolver);
            client->resolver = NULL;
        }
    } else {
        GProxyResolver *resolver = g_simple_proxy_resolver_new(trimmed, NULL);
        if (resolver != NULL) {
            soup_session_set_proxy_resolver(client->session, resolver);
            if (client->resolver != NULL) g_object_unref(client->resolver);
            client->resolver = resolver;
        }
    }
    g_free(trimmed);
}

static void on_response(GObject *source, GAsyncResult *res, gpointer data) {
    SuggestRequest *req = data;
    SuggestClient *client = req->client;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &error);

    gboolean stale = req->cancelled || client == NULL || client->generation != req->generation;
    if (client != NULL && client->current == req) client->current = NULL;
    if (bytes != NULL && error == NULL && !stale) {
        if (soup_message_get_status(req->message) == SOUP_STATUS_OK) {
            gsize len = 0;
            const char *body = g_bytes_get_data(bytes, &len);
            GPtrArray *words = suggest_parse(body, len, req->words, client->parse_limit);
            if (req->callback != NULL) req->callback(words, req->words, req->data);
        }
    }
    if (bytes != NULL) g_bytes_unref(bytes);
    if (error != NULL) g_error_free(error);
    g_object_unref(req->message);
    g_object_unref(req->cancellable);
    g_free(req->words);
    g_free(req);
}

static gboolean on_debounce(gpointer data) {
    SuggestClient *client = data;
    client->debounce_id = 0;
    char *words = g_steal_pointer(&client->pending_words);
    char *endpoint = g_steal_pointer(&client->pending_endpoint);
    SuggestCallback callback = client->pending_callback;
    gpointer callback_data = client->pending_data;
    client->pending_callback = NULL;
    client->pending_data = NULL;
    if (words == NULL || endpoint == NULL || callback == NULL) {
        g_free(words);
        g_free(endpoint);
        return G_SOURCE_REMOVE;
    }
    char *url = suggest_query_url(words, endpoint, client->allow_http_loopback);
    g_free(endpoint);
    if (url == NULL) {
        g_free(words);
        return G_SOURCE_REMOVE;
    }
    SoupMessage *message = soup_message_new("GET", url);
    g_free(url);
    if (message == NULL) {
        g_free(words);
        return G_SOURCE_REMOVE;
    }
    SoupMessageHeaders *headers = soup_message_get_request_headers(message);
    soup_message_headers_replace(headers, "Accept", "application/json, text/javascript;q=0.9");
    soup_message_add_flags(message, SOUP_MESSAGE_NO_REDIRECT);

    SuggestRequest *req = g_new0(SuggestRequest, 1);
    req->client = client;
    req->message = message;
    req->cancellable = g_cancellable_new();
    req->words = words;
    req->callback = callback;
    req->data = callback_data;
    req->generation = client->generation;
    client->current = req;
    soup_session_send_and_read_async(client->session, message, G_PRIORITY_DEFAULT,
                                     req->cancellable, on_response, req);
    return G_SOURCE_REMOVE;
}

void suggest_client_ask(SuggestClient *client, const char *words,
                        const char *endpoint_template, SuggestCallback callback,
                        gpointer data) {
    if (client == NULL || callback == NULL) return;
    suggest_client_cancel(client);
    if (words == NULL || endpoint_template == NULL) return;
    char *trimmed = g_strstrip(g_strdup(words));
    if (!suggest_sendable(trimmed)) {
        g_free(trimmed);
        return;
    }
    client->pending_words = trimmed;
    client->pending_endpoint = g_strdup(endpoint_template);
    client->pending_callback = callback;
    client->pending_data = data;
    client->debounce_id = g_timeout_add(client->debounce_ms, on_debounce, client);
}
