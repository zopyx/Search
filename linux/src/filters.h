// Custom content filter rules: an experimental subset of Adblock syntax
// compiled to the JSON rule list WebKit's content blocker takes, and the
// user's own rule list stored in ~/.config/search-linux/custom-filters.txt.
#ifndef SEARCH_FILTERS_H
#define SEARCH_FILTERS_H

#include <glib.h>

typedef struct {
    char *json;        // the compiled WebKit content blocker rule array
    GPtrArray *errors; // char* messages, one per rejected line
    guint accepted;    // rules that went into json
    guint skipped;     // lines rejected
} FilterCompileResult;

FilterCompileResult *filters_compile(const char *text);
void filters_compile_result_free(FilterCompileResult *result);

typedef struct {
    char *text;
    gboolean enabled;
} CustomRule;

typedef struct CustomFilters CustomFilters;

CustomFilters *custom_filters_open(const char *path);
void custom_filters_free(CustomFilters *filters);

gboolean custom_filters_save(CustomFilters *filters, GError **error);
gboolean custom_filters_add(CustomFilters *filters, const char *rule);
gboolean custom_filters_remove(CustomFilters *filters, guint index);
void custom_filters_set_enabled(CustomFilters *filters, guint index, gboolean enabled);
guint custom_filters_count(const CustomFilters *filters);
const char *custom_filters_rule(const CustomFilters *filters, guint index);
gboolean custom_filters_rule_enabled(const CustomFilters *filters, guint index);

// Adds every valid non-comment line of an Adblock-style list. Lines that do
// not compile are left out and reported in `errors` (char*, caller frees with
// g_ptr_array_unref after setting a free func or filters_entries_free).
guint custom_filters_import_text(CustomFilters *filters, const char *text, GPtrArray *errors);

// Compiles the enabled rules; result->errors holds parse errors and
// result->json the rule list ("[]" when nothing is enabled).
FilterCompileResult *custom_filters_compile(const CustomFilters *filters);

void filters_entries_free(GPtrArray *entries);

#endif
