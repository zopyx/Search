#include "filters.h"

#include <glib/gstdio.h>
#include <string.h>

static void compile_result_free(gpointer data) {
    FilterCompileResult *result = data;
    if (result == NULL) return;
    g_free(result->json);
    if (result->errors) g_ptr_array_unref(result->errors);
    g_free(result);
}

void filters_compile_result_free(FilterCompileResult *result) {
    compile_result_free(result);
}

void filters_entries_free(GPtrArray *entries) {
    if (entries) g_ptr_array_unref(entries);
}

static char *json_escape(const char *text) {
    GString *out = g_string_new(NULL);
    for (const char *p = text ? text : ""; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (c < 0x20) g_string_append_printf(out, "\\u%04x", c);
            else g_string_append_c(out, (char)c);
        }
    }
    return g_string_free(out, FALSE);
}

// Turns an Adblock pattern into a regex WebKit's content blocker accepts.
static char *pattern_to_regex(const char *pattern) {
    GString *out = g_string_new(NULL);
    const char *p = pattern;
    gboolean end_anchor = FALSE;
    size_t len = strlen(p);
    if (len > 0 && p[len - 1] == '|') {
        end_anchor = TRUE;
        len--;
    }
    gboolean start = TRUE;
    if (len >= 2 && p[0] == '|' && p[1] == '|') {
        g_string_append(out, "^https?://([^/]+\\.)?");
        p += 2;
        len -= 2;
        start = FALSE;
    } else if (len >= 1 && p[0] == '|') {
        g_string_append_c(out, '^');
        p++;
        len--;
        start = FALSE;
    }
    (void)start;
    for (size_t i = 0; i < len; i++) {
        char c = p[i];
        if (c == '*') {
            g_string_append(out, ".*");
        } else if (c == '^') {
            g_string_append(out, "[^a-zA-Z0-9_.%-]");
        } else if (strchr(".+?()[]{}|\\$", c) != NULL) {
            g_string_append_c(out, '\\');
            g_string_append_c(out, c);
        } else {
            g_string_append_c(out, c);
        }
    }
    if (end_anchor) g_string_append_c(out, '$');
    return g_string_free(out, FALSE);
}

static void append_string_array(GString *json, const char *key, GPtrArray *values) {
    g_string_append_printf(json, ",\"%s\":[", key);
    for (guint i = 0; i < values->len; i++) {
        char *escaped = json_escape(g_ptr_array_index(values, i));
        g_string_append_printf(json, "%s\"%s\"", i ? "," : "", escaped);
        g_free(escaped);
    }
    g_string_append_c(json, ']');
}

// Builds the WebKit rule for one line. On failure returns NULL and sets
// *error to a newly allocated message.
static char *compile_line(const char *line, char **error) {
    if (error) *error = NULL;
    char *trimmed = g_strstrip(g_strdup(line));
    if (trimmed[0] == '\0' || trimmed[0] == '!') {
        g_free(trimmed);
        return NULL;
    }
    if (trimmed[0] == '[') { // [Adblock Plus 2.0] header
        g_free(trimmed);
        return NULL;
    }

    // Cosmetic filters: domain##selector (simple hide rules only).
    if (strstr(trimmed, "#@#") || strstr(trimmed, "#?#") || strstr(trimmed, "#$#")) {
        if (error) *error = g_strdup("extended cosmetic filters are not supported");
        g_free(trimmed);
        return NULL;
    }
    char *hash = strstr(trimmed, "##");
    if (hash != NULL) {
        *hash = '\0';
        const char *selector = hash + 2;
        if (selector[0] == '\0') {
            if (error) *error = g_strdup("empty cosmetic selector");
            g_free(trimmed);
            return NULL;
        }
        char *url_filter;
        if (trimmed[0] == '\0') {
            url_filter = g_strdup(".*");
        } else {
            GString *re = g_string_new("^https?://([^/]+\\.)?(");
            char **domains = g_strsplit(trimmed, ",", -1);
            gboolean first = TRUE;
            for (int i = 0; domains[i]; i++) {
                char *domain = g_strstrip(domains[i]);
                if (domain[0] == '\0') continue;
                if (!first) g_string_append_c(re, '|');
                char *regex = pattern_to_regex(domain);
                g_string_append(re, regex);
                g_free(regex);
                first = FALSE;
            }
            g_strfreev(domains);
            if (first) {
                g_string_free(re, TRUE);
                if (error) *error = g_strdup("empty cosmetic domain");
                g_free(trimmed);
                return NULL;
            }
            g_string_append(re, ")[:/]");
            url_filter = g_string_free(re, FALSE);
        }
        char *esc_filter = json_escape(url_filter);
        char *esc_selector = json_escape(selector);
        char *rule = g_strdup_printf(
            "{\"trigger\":{\"url-filter\":\"%s\"},\"action\":{\"type\":\"css-display-none\",\"selector\":\"%s\"}}",
            esc_filter, esc_selector);
        g_free(esc_filter);
        g_free(esc_selector);
        g_free(url_filter);
        g_free(trimmed);
        return rule;
    }

    gboolean exception = FALSE;
    const char *body = trimmed;
    if (g_str_has_prefix(body, "@@")) {
        exception = TRUE;
        body += 2;
    }

    char *pattern = g_strdup(body);
    char *options = strchr(pattern, '$');
    if (options != NULL) {
        *options++ = '\0';
        options = g_strdup(options);
    }
    // The replacement above leaked the original pointer; keep it simple by
    // splitting with g_strsplit instead when options are present.
    if (options != NULL) {
        // pattern was split in-place; options points at a fresh copy.
    }

    gboolean case_sensitive = FALSE;
    GPtrArray *load_types = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *if_domains = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *unless_domains = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *resource_types = g_ptr_array_new_with_free_func(g_free);
    char **opts = options ? g_strsplit(options, ",", -1) : NULL;
    for (int i = 0; opts && opts[i]; i++) {
        char *opt = g_strstrip(opts[i]);
        if (opt[0] == '\0') continue;
        if (strcmp(opt, "third-party") == 0) {
            g_ptr_array_add(load_types, g_strdup("third-party"));
        } else if (strcmp(opt, "~third-party") == 0) {
            g_ptr_array_add(load_types, g_strdup("first-party"));
        } else if (strcmp(opt, "match-case") == 0) {
            case_sensitive = TRUE;
        } else if (g_str_has_prefix(opt, "domain=")) {
            char **domains = g_strsplit(opt + 7, "|", -1);
            for (int d = 0; domains[d]; d++) {
                char *domain = g_strstrip(domains[d]);
                if (domain[0] == '\0') continue;
                gboolean negate = domain[0] == '~';
                const char *name = negate ? domain + 1 : domain;
                if (name[0] == '\0') continue;
                char *entry = g_str_has_prefix(name, "*") ? g_strdup(name)
                                                          : g_strdup_printf("*%s", name);
                g_ptr_array_add(negate ? unless_domains : if_domains, entry);
            }
            g_strfreev(domains);
        } else {
            const char *mapped = NULL;
            if (strcmp(opt, "script") == 0) mapped = "script";
            else if (strcmp(opt, "image") == 0) mapped = "image";
            else if (strcmp(opt, "stylesheet") == 0) mapped = "style";
            else if (strcmp(opt, "font") == 0) mapped = "font";
            else if (strcmp(opt, "media") == 0) mapped = "media";
            else if (strcmp(opt, "document") == 0) mapped = "document";
            else if (strcmp(opt, "subdocument") == 0) mapped = "document";
            else if (strcmp(opt, "xmlhttprequest") == 0) mapped = "raw";
            else if (strcmp(opt, "popup") == 0) mapped = "popup";
            if (mapped == NULL) {
                if (error) *error = g_strdup_printf("unsupported option $%s", opt);
                break;
            }
            g_ptr_array_add(resource_types, g_strdup(mapped));
        }
    }
    gboolean bad_option = error && *error != NULL;
    if (opts) g_strfreev(opts);
    g_free(options);

    if (bad_option) {
        g_free(pattern);
        g_ptr_array_unref(load_types);
        g_ptr_array_unref(if_domains);
        g_ptr_array_unref(unless_domains);
        g_ptr_array_unref(resource_types);
        g_free(trimmed);
        return NULL;
    }

    if (pattern[0] == '\0') {
        if (error) *error = g_strdup("empty filter pattern");
        g_free(pattern);
        g_ptr_array_unref(load_types);
        g_ptr_array_unref(if_domains);
        g_ptr_array_unref(unless_domains);
        g_ptr_array_unref(resource_types);
        g_free(trimmed);
        return NULL;
    }

    char *regex = pattern_to_regex(pattern);
    char *escaped_regex = json_escape(regex);
    GString *json = g_string_new(NULL);
    g_string_append_printf(json, "{\"trigger\":{\"url-filter\":\"%s\"", escaped_regex);
    if (case_sensitive) g_string_append(json, ",\"url-filter-is-case-sensitive\":true");
    if (load_types->len) append_string_array(json, "load-type", load_types);
    if (if_domains->len) append_string_array(json, "if-domain", if_domains);
    if (unless_domains->len) append_string_array(json, "unless-domain", unless_domains);
    if (resource_types->len) append_string_array(json, "resource-type", resource_types);
    g_string_append(json, "},\"action\":{\"type\":\"");
    g_string_append(json, exception ? "ignore-previous-rules" : "block");
    g_string_append(json, "\"}}");

    g_free(escaped_regex);
    g_free(regex);
    g_free(pattern);
    g_ptr_array_unref(load_types);
    g_ptr_array_unref(if_domains);
    g_ptr_array_unref(unless_domains);
    g_ptr_array_unref(resource_types);
    g_free(trimmed);
    return g_string_free(json, FALSE);
}

FilterCompileResult *filters_compile(const char *text) {
    FilterCompileResult *result = g_new0(FilterCompileResult, 1);
    result->errors = g_ptr_array_new_with_free_func(g_free);
    GString *json = g_string_new("[");
    char **lines = g_strsplit(text ? text : "", "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char *line = lines[i];
        // Skip comments and blank lines without counting them as skipped.
        char *trimmed = g_strstrip(g_strdup(line));
        gboolean ignored = trimmed[0] == '\0' || trimmed[0] == '!' || trimmed[0] == '[';
        g_free(trimmed);
        if (ignored) continue;
        char *error = NULL;
        char *rule = compile_line(line, &error);
        if (rule != NULL) {
            if (result->accepted > 0) g_string_append_c(json, ',');
            g_string_append(json, rule);
            result->accepted++;
            g_free(rule);
        } else {
            result->skipped++;
            if (error != NULL) {
                char *msg = g_strdup_printf("Line %d: %s", i + 1, error);
                g_ptr_array_add(result->errors, msg);
                g_free(error);
            }
        }
    }
    g_strfreev(lines);
    g_string_append_c(json, ']');
    result->json = g_string_free(json, FALSE);
    return result;
}

// ── the saved custom rule list ──────────────────────────────────────────────

struct CustomFilters {
    char *path;
    GPtrArray *rules; // CustomRule*
};

static void custom_rule_free(gpointer data) {
    CustomRule *rule = data;
    if (rule == NULL) return;
    g_free(rule->text);
    g_free(rule);
}

CustomFilters *custom_filters_open(const char *path) {
    CustomFilters *filters = g_new0(CustomFilters, 1);
    filters->path = g_strdup(path);
    filters->rules = g_ptr_array_new_with_free_func(custom_rule_free);
    char *contents = NULL;
    if (g_file_get_contents(path, &contents, NULL, NULL)) {
        char **lines = g_strsplit(contents, "\n", -1);
        for (int i = 0; lines[i]; i++) {
            if (lines[i][0] == '\0') continue;
            const char *rest = lines[i];
            gboolean enabled = TRUE;
            if (lines[i][0] == '1' || lines[i][0] == '0') {
                if (lines[i][1] == '\t') {
                    enabled = lines[i][0] == '1';
                    rest = lines[i] + 2;
                }
            }
            char *rule_text = g_strstrip(g_strdup(rest));
            if (rule_text[0] == '\0') {
                g_free(rule_text);
                continue;
            }
            CustomRule *rule = g_new0(CustomRule, 1);
            rule->text = rule_text;
            rule->enabled = enabled;
            g_ptr_array_add(filters->rules, rule);
        }
        g_strfreev(lines);
        g_free(contents);
    }
    return filters;
}

void custom_filters_free(CustomFilters *filters) {
    if (filters == NULL) return;
    g_ptr_array_unref(filters->rules);
    g_free(filters->path);
    g_free(filters);
}

gboolean custom_filters_save(CustomFilters *filters, GError **error) {
    if (filters == NULL) return FALSE;
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < filters->rules->len; i++) {
        CustomRule *rule = g_ptr_array_index(filters->rules, i);
        g_string_append_printf(out, "%c\t%s\n", rule->enabled ? '1' : '0', rule->text);
    }
    char *dir = g_path_get_dirname(filters->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    gboolean ok = g_file_set_contents(filters->path, out->str, (gssize)out->len, error);
    if (ok) g_chmod(filters->path, 0600);
    g_string_free(out, TRUE);
    return ok;
}

gboolean custom_filters_add(CustomFilters *filters, const char *rule) {
    if (filters == NULL || rule == NULL) return FALSE;
    char *text = g_strstrip(g_strdup(rule));
    if (text[0] == '\0') {
        g_free(text);
        return FALSE;
    }
    for (guint i = 0; i < filters->rules->len; i++) {
        CustomRule *existing = g_ptr_array_index(filters->rules, i);
        if (strcmp(existing->text, text) == 0) {
            g_free(text);
            return FALSE;
        }
    }
    CustomRule *entry = g_new0(CustomRule, 1);
    entry->text = text;
    entry->enabled = TRUE;
    g_ptr_array_add(filters->rules, entry);
    return TRUE;
}

gboolean custom_filters_remove(CustomFilters *filters, guint index) {
    if (filters == NULL || index >= filters->rules->len) return FALSE;
    g_ptr_array_remove_index(filters->rules, index);
    return TRUE;
}

void custom_filters_set_enabled(CustomFilters *filters, guint index, gboolean enabled) {
    if (filters == NULL || index >= filters->rules->len) return;
    CustomRule *rule = g_ptr_array_index(filters->rules, index);
    rule->enabled = enabled;
}

guint custom_filters_count(const CustomFilters *filters) {
    return filters ? filters->rules->len : 0;
}

const char *custom_filters_rule(const CustomFilters *filters, guint index) {
    if (filters == NULL || index >= filters->rules->len) return NULL;
    CustomRule *rule = g_ptr_array_index(filters->rules, index);
    return rule->text;
}

gboolean custom_filters_rule_enabled(const CustomFilters *filters, guint index) {
    if (filters == NULL || index >= filters->rules->len) return FALSE;
    CustomRule *rule = g_ptr_array_index(filters->rules, index);
    return rule->enabled;
}

guint custom_filters_import_text(CustomFilters *filters, const char *text, GPtrArray *errors) {
    if (filters == NULL) return 0;
    guint added = 0;
    char **lines = g_strsplit(text ? text : "", "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char *line = g_strstrip(g_strdup(lines[i]));
        if (line[0] == '\0' || line[0] == '!' || line[0] == '[') {
            g_free(line);
            continue;
        }
        FilterCompileResult *probe = filters_compile(line);
        if (probe->accepted == 0) {
            if (errors) {
                const char *detail = "not a usable filter rule";
                if (probe->errors->len) {
                    detail = (const char *)g_ptr_array_index(probe->errors, 0);
                    if (g_str_has_prefix(detail, "Line 1: ")) detail += 8;
                }
                char *msg = g_strdup_printf("Line %d: %s", i + 1, detail);
                g_ptr_array_add(errors, msg);
            }
            filters_compile_result_free(probe);
            g_free(line);
            continue;
        }
        filters_compile_result_free(probe);
        if (custom_filters_add(filters, line)) added++;
        g_free(line);
    }
    g_strfreev(lines);
    return added;
}

FilterCompileResult *custom_filters_compile(const CustomFilters *filters) {
    GString *text = g_string_new(NULL);
    if (filters != NULL) {
        for (guint i = 0; i < filters->rules->len; i++) {
            CustomRule *rule = g_ptr_array_index(filters->rules, i);
            if (!rule->enabled) continue;
            g_string_append(text, rule->text);
            g_string_append_c(text, '\n');
        }
    }
    FilterCompileResult *result = filters_compile(text->str);
    g_string_free(text, TRUE);
    return result;
}
