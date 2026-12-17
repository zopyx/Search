#include "translate.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void test_languages(void) {
    gsize count = 0;
    const TranslateLanguage *langs = translate_languages(&count);
    EXPECT(langs != NULL && count >= 9, "at least nine languages");
    const char *needed[] = {"en", "de", "fr", "es", "it", "nl", "pl", "ru", "zh-CN"};
    for (gsize i = 0; i < G_N_ELEMENTS(needed); i++) {
        EXPECT(translate_language_known(needed[i]), "required language known");
    }
    EXPECT(strcmp(translate_language_code_for_name("German"), "de") == 0, "name to code");
    EXPECT(strcmp(translate_language_code_for_name("english"), "en") == 0, "case-insensitive name");
    EXPECT(translate_language_code_for_name("Klingon") == NULL, "unknown name");
    EXPECT(strcmp(translate_language_name("zh-CN"), "Chinese") == 0, "code to name");
    EXPECT(strcmp(translate_language_name("xx"), "xx") == 0, "unknown code fallback");
}

static void test_json_quote(void) {
    char *q = translate_json_quote("He said \"hi\"\n\\path\t");
    EXPECT(strcmp(q, "\"He said \\\"hi\\\"\\n\\\\path\\t\"") == 0, "quote escapes");
    g_free(q);
    q = translate_json_quote("a\x01" "b");
    EXPECT(strcmp(q, "\"a\\u0001b\"") == 0, "control escape");
    g_free(q);
    q = translate_json_quote("Grüße \xe2\x80\xa8 x");
    EXPECT(strcmp(q, "\"Grüße \\u2028 x\"") == 0, "utf8 kept, line separator escaped");
    g_free(q);
    q = translate_json_quote(NULL);
    EXPECT(strcmp(q, "\"\"") == 0, "null quotes empty");
    g_free(q);
}

static void check_chunks(const char *text, gsize max) {
    GPtrArray *chunks = translate_chunk_text(text, max);
    EXPECT(chunks != NULL && chunks->len > 0, "chunks returned");
    GString *joined = g_string_new(NULL);
    for (guint i = 0; i < chunks->len; i++) {
        const char *c = g_ptr_array_index(chunks, i);
        EXPECT(strlen(c) <= max, "chunk within max bytes");
        EXPECT(g_utf8_validate(c, -1, NULL), "chunk is valid utf8");
        g_string_append(joined, c);
    }
    EXPECT(strcmp(joined->str, text) == 0, "chunks rejoin to original");
    g_string_free(joined, TRUE);
    translate_chunks_free(chunks);
}

static void test_chunking(void) {
    GPtrArray *one = translate_chunk_text("Hello world", 100);
    EXPECT(one->len == 1 && strcmp(g_ptr_array_index(one, 0), "Hello world") == 0, "short text single chunk");
    translate_chunks_free(one);

    check_chunks("First sentence. Second sentence! Third question? And a longer ending here.", 28);
    check_chunks("Line one\nLine two\nLine three\nLine four", 18);
    check_chunks("one two three four five six seven eight nine ten", 12);
    check_chunks("Grüße aus München: schöne 🌍 Welt in mehreren Teilen 🌍🌍", 13);
    check_chunks("Supercalifragilisticexpialidocious", 7);
    check_chunks("", 10);

    GPtrArray *empty = translate_chunk_text(NULL, 10);
    EXPECT(empty->len == 1 && strcmp(g_ptr_array_index(empty, 0), "") == 0, "null text empty chunk");
    translate_chunks_free(empty);
}

static void test_google_parser(void) {
    GError *error = NULL;
    const char *simple = "[[[\"Hallo Welt\",\"Hello world\",null,null,10]],null,\"en\"]";
    char *out = translate_parse_google_response(simple, strlen(simple), &error);
    EXPECT(error == NULL, "simple parse no error");
    EXPECT(out && strcmp(out, "Hallo Welt") == 0, "simple parse result");
    g_free(out);

    const char *multi =
        "[[[\"Hallo \",\"Hello \",null,null,10],[\"Welt\",\"world\",null,null,10]],null,\"en\",null,null,null,1.0,[]]";
    out = translate_parse_google_response(multi, strlen(multi), &error);
    EXPECT(error == NULL && out && strcmp(out, "Hallo Welt") == 0, "segments concatenated");
    g_free(out);

    const char *escaped =
        "[[[\"Line \\\"one\\\"\\nzwei \\u00e4 \\ud83d\\ude00 \\/\",\"x\",null,null,10]]]";
    out = translate_parse_google_response(escaped, strlen(escaped), &error);
    EXPECT(error == NULL, "escape parse no error");
    EXPECT(out && strcmp(out, "Line \"one\"\nzwei \xc3\xa4 \xf0\x9f\x98\x80 /") == 0, "escapes decoded");
    g_free(out);

    const char *empty = "[[]]";
    out = translate_parse_google_response(empty, strlen(empty), &error);
    EXPECT(error == NULL && out && out[0] == '\0', "empty segment list");
    g_free(out);

    const char *bad[] = {"", "not json", "{\"error\":\"nope\"}", "[[[\"x\"]", "[[\"oops\"]]", "[[[\"x\",]]]"};
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++) {
        g_clear_error(&error);
        out = translate_parse_google_response(bad[i], strlen(bad[i]), &error);
        EXPECT(out == NULL && error != NULL, "malformed response rejected");
        g_free(out);
    }
    g_clear_error(&error);
}

static void test_string_array_parser(void) {
    GError *error = NULL;
    const char *sample = "[\"Hello\",\"Gr\\u00fc\\u00dfe\",\"a\\\"b\",\"x\\ny\",\"\"]";
    GPtrArray *arr = translate_parse_string_array(sample, strlen(sample), &error);
    EXPECT(error == NULL && arr != NULL, "array parsed");
    if (arr) {
        EXPECT(arr->len == 5, "array length");
        EXPECT(strcmp(g_ptr_array_index(arr, 0), "Hello") == 0, "array item 0");
        EXPECT(strcmp(g_ptr_array_index(arr, 1), "Gr\xc3\xbc\xc3\x9f" "e") == 0, "array unicode");
        EXPECT(strcmp(g_ptr_array_index(arr, 2), "a\"b") == 0, "array quote");
        EXPECT(strcmp(g_ptr_array_index(arr, 3), "x\ny") == 0, "array newline");
        EXPECT(strcmp(g_ptr_array_index(arr, 4), "") == 0, "array empty string");
        translate_string_array_free(arr);
    }

    arr = translate_parse_string_array("[]", 2, &error);
    EXPECT(error == NULL && arr != NULL && arr->len == 0, "empty array");
    translate_string_array_free(arr);

    const char *bad[] = {"", "{}", "[\"x\",]", "[\"x\"", "[\"x\"] trailing", "[1]"};
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++) {
        g_clear_error(&error);
        arr = translate_parse_string_array(bad[i], strlen(bad[i]), &error);
        EXPECT(arr == NULL && error != NULL, "malformed string array rejected");
        translate_string_array_free(arr);
    }
    g_clear_error(&error);
}

static void test_url_building(void) {
    char *url = translate_build_url(NULL, "de", "Hello world & more");
    EXPECT(url && strstr(url, "tl=de") != NULL, "default endpoint has language");
    EXPECT(url && strstr(url, "q=Hello%20world%20%26%20more") != NULL, "default endpoint encodes text");
    EXPECT(url && strstr(url, "https://translate.googleapis.com/translate_a/single?") != NULL, "default endpoint host");
    g_free(url);

    url = translate_build_url("http://127.0.0.1:9000/translate?tl={lang}&q={q}", "fr", "Hi there");
    EXPECT(url && strcmp(url, "http://127.0.0.1:9000/translate?tl=fr&q=Hi%20there") == 0, "template substitution");
    g_free(url);

    url = translate_build_url("http://localhost/translate", "de", "Hi");
    EXPECT(url && strcmp(url, "http://localhost/translate?q=Hi&tl=de") == 0, "endpoint without placeholders");
    g_free(url);

    url = translate_build_url("http://localhost/t?key=1", "es", "Hola");
    EXPECT(url && strcmp(url, "http://localhost/t?key=1&q=Hola&tl=es") == 0, "endpoint existing query");
    g_free(url);

    url = translate_build_url("", "it", "Ciao");
    EXPECT(url && strstr(url, "https://translate.googleapis.com/translate_a/single?") != NULL &&
               strstr(url, "tl=it") != NULL,
           "empty endpoint falls back");
    g_free(url);

    url = translate_build_url("http://localhost/t?q={q}", "nl", "a+b");
    EXPECT(url && strcmp(url, "http://localhost/t?q=a%2Bb&tl=nl") == 0, "plus encoded and missing tl appended");
    g_free(url);
}

static void test_cache(void) {
    TranslateCache *cache = translate_cache_new();
    EXPECT(translate_cache_lookup(cache, "de", "Hello") == NULL, "empty cache miss");
    translate_cache_insert(cache, "de", "Hello", "Hallo");
    EXPECT(strcmp(translate_cache_lookup(cache, "de", "Hello"), "Hallo") == 0, "cache hit");
    EXPECT(translate_cache_lookup(cache, "fr", "Hello") == NULL, "different target misses");
    EXPECT(translate_cache_lookup(cache, "de", "Other") == NULL, "different text misses");
    translate_cache_insert(cache, "de", "Hello", "Hi");
    EXPECT(strcmp(translate_cache_lookup(cache, "de", "Hello"), "Hi") == 0, "cache overwrite");
    translate_cache_insert(cache, "fr", "Hello", "Bonjour");
    EXPECT(strcmp(translate_cache_lookup(cache, "fr", "Hello"), "Bonjour") == 0, "second target stored");
    translate_cache_free(cache);
    translate_cache_free(NULL);
}

int main(void) {
    test_languages();
    test_json_quote();
    test_chunking();
    test_google_parser();
    test_string_array_parser();
    test_url_building();
    test_cache();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("translate: all passed\n");
    return 0;
}
