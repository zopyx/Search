// Page translation: the languages offered, chunking of long text, the
// Google Translate (unofficial gtx endpoint) response parser, safe JSON/JS
// quoting and an in-memory cache of already translated strings.
//
// Plain GLib only, so chunking/parsing/caching run headless in the tests.
// The network request itself lives in main.c (libsoup3 async).
#ifndef SEARCH_TRANSLATE_H
#define SEARCH_TRANSLATE_H

#include <glib.h>

#define TRANSLATE_DEFAULT_TARGET "en"
#define TRANSLATE_DEFAULT_ENDPOINT \
    "https://translate.googleapis.com/translate_a/single?client=gtx&sl=auto&tl={lang}&dt=t&q={q}"
#define TRANSLATE_DEFAULT_CHUNK_BYTES 1800

typedef struct {
    const char *code; // "en", "de", ...
    const char *name; // "English", "German", ...
} TranslateLanguage;

// The languages offered in the context menu and Settings, in menu order.
const TranslateLanguage *translate_languages(gsize *count);

// Known target language code for a display name; NULL when unknown.
const char *translate_language_code_for_name(const char *name);
// Display name for a code, falling back to the code itself; never NULL.
const char *translate_language_name(const char *code);
// Whether a code is one of the offered languages.
gboolean translate_language_known(const char *code);

// Build the request URL from a template with {lang} and {q}. An endpoint
// without those placeholders gets tl= and q= appended as query parameters.
// An empty/NULL endpoint uses TRANSLATE_DEFAULT_ENDPOINT.
char *translate_build_url(const char *endpoint, const char *target, const char *text);

// Split text into contiguous chunks of at most max_bytes bytes (0 uses
// TRANSLATE_DEFAULT_CHUNK_BYTES), preferring newlines, sentence ends and
// whitespace, and never cutting inside a UTF-8 sequence. Joining the chunks
// yields the original text.
GPtrArray *translate_chunk_text(const char *text, gsize max_bytes);
void translate_chunks_free(GPtrArray *chunks);

// Parse the Google gtx response:
//   [[["translated","original",null,null,10],["more","..."],...],null,"en",...]
// and return the concatenated translated segments. Returns NULL and sets
// error on malformed JSON or an unexpected response shape.
char *translate_parse_google_response(const char *json, gsize len, GError **error);

// Parse a JSON array of strings (what the page script's collect() returns).
// Returns a GPtrArray of newly allocated strings; NULL and error on malformed
// input. translate_string_array_free frees it.
GPtrArray *translate_parse_string_array(const char *json, gsize len, GError **error);
void translate_string_array_free(GPtrArray *strings);

// Quote a UTF-8 string as a JavaScript/JSON string literal including the
// surrounding double quotes. Control characters, quotes, backslashes and the
// line separators U+2028/U+2029 are escaped; UTF-8 passes through.
char *translate_json_quote(const char *text);

// In-memory cache keyed by target language + source text. Duplicate strings
// on a page or across pages only hit the backend once.
typedef struct TranslateCache TranslateCache;
TranslateCache *translate_cache_new(void);
void translate_cache_free(TranslateCache *cache);
const char *translate_cache_lookup(TranslateCache *cache, const char *target, const char *text);
void translate_cache_insert(TranslateCache *cache, const char *target, const char *text, const char *translation);

#endif
