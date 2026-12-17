#include "adblock.h"

#include <glib/gstdio.h>
#include <string.h>

#define ADBLOCK_MAX_LINES 200000u
#define ADBLOCK_MAX_PATTERN 4096u
#define ADBLOCK_DEFAULT_MAX_RULES 150000u
#define ADBLOCK_DEFAULT_MAX_REGEX 512u
#define ADBLOCK_DEFAULT_MAX_SELECTOR 4096u

enum {
    KIND_GENERIC = 0,
    KIND_GENERIC_EXCEPTION,
    KIND_SITE,
    KIND_COSMETIC_EXCEPTION,
    KIND_BLOCK,
    KIND_EXCEPTION,
    KIND_COUNT,
};

typedef struct {
    gboolean case_sensitive;
    int load_type; // 0 none, 1 third-party, 2 first-party
    const char *types[16];
    guint ntypes;
    GPtrArray *if_domains;      // char*
    GPtrArray *unless_domains;  // char*
    GPtrArray *top_urls;        // char*
    gboolean top_url;
} Cond;

struct AdblockCompiler {
    guint max_rules;
    guint max_regex;
    guint max_selector;
    GPtrArray *kinds[KIND_COUNT]; // char* JSON rule objects
    guint rule_count;
    gboolean capped;
};

// ── small helpers ───────────────────────────────────────────────────────────

static void json_escape_append(GString *out, const char *text) {
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) {
        switch (*p) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (*p < 0x20) g_string_append_printf(out, "\\u%04x", *p);
            else g_string_append_c(out, (char)*p);
            break;
        }
    }
}

static void json_string(GString *out, const char *text) {
    g_string_append_c(out, '"');
    json_escape_append(out, text);
    g_string_append_c(out, '"');
}

static void json_string_array(GString *out, const char *key, GPtrArray *values) {
    if (values == NULL || values->len == 0) return;
    g_string_append_printf(out, ",\"%s\":[", key);
    for (guint i = 0; i < values->len; i++) {
        if (i > 0) g_string_append_c(out, ',');
        json_string(out, g_ptr_array_index(values, i));
    }
    g_string_append_c(out, ']');
}

static gboolean valid_host(const char *host) {
    if (host == NULL || host[0] == '\0') return FALSE;
    gsize len = strlen(host);
    if (host[0] == '.' || host[len - 1] == '.' || strstr(host, "..") != NULL) return FALSE;
    for (const unsigned char *p = (const unsigned char *)host; *p; p++) {
        if (!(g_ascii_isalnum(*p) || *p == '.' || *p == '-' || *p == '_')) return FALSE;
    }
    return TRUE;
}

static gboolean contains_ci(const char *haystack, const char *needle) {
    char *lower = g_ascii_strdown(haystack, -1);
    gboolean found = strstr(lower, needle) != NULL;
    g_free(lower);
    return found;
}

static void free_domains(GPtrArray *ifd, GPtrArray *unlessd) {
    if (ifd) g_ptr_array_unref(ifd);
    if (unlessd) g_ptr_array_unref(unlessd);
}

static gboolean parse_domains(const char *text, char separator, GPtrArray **out_if, GPtrArray **out_unless) {
    *out_if = NULL;
    *out_unless = NULL;
    if (text == NULL || text[0] == '\0') return FALSE;
    char sep[2] = {separator, '\0'};
    char **items = g_strsplit(text, sep, -1);
    GPtrArray *ifd = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *unlessd = g_ptr_array_new_with_free_func(g_free);
    gboolean ok = items != NULL;
    for (guint i = 0; ok && items[i] != NULL; i++) {
        char *item = g_strstrip(items[i]);
        if (item[0] == '\0') {
            ok = FALSE;
            break;
        }
        gboolean negated = item[0] == '~';
        const char *host = negated ? item + 1 : item;
        char *lower = g_ascii_strdown(host, -1);
        if (!valid_host(lower)) {
            g_free(lower);
            ok = FALSE;
            break;
        }
        GString *dom = g_string_new("*"); // WebKit's "*" covers the domain and subdomains.
        g_string_append(dom, lower);
        g_free(lower);
        g_ptr_array_add(negated ? unlessd : ifd, g_string_free(dom, FALSE));
    }
    g_strfreev(items);
    if (!ok || (ifd->len > 0 && unlessd->len > 0) || (ifd->len == 0 && unlessd->len == 0)) {
        free_domains(ifd, unlessd);
        return FALSE;
    }
    *out_if = ifd->len > 0 ? ifd : NULL;
    *out_unless = unlessd->len > 0 ? unlessd : NULL;
    if (ifd->len == 0) g_ptr_array_unref(ifd);
    if (unlessd->len == 0) g_ptr_array_unref(unlessd);
    return TRUE;
}

// ── JSON rule builders ──────────────────────────────────────────────────────

static char *build_trigger_json(Cond *cond, const char *url_filter) {
    GString *g = g_string_new("{\"url-filter\":");
    json_string(g, url_filter);
    if (cond->case_sensitive)
        g_string_append_printf(g, ",\"%s\":true",
                               cond->top_url ? "top-url-filter-is-case-sensitive"
                                             : "url-filter-is-case-sensitive");
    if (cond->load_type == 1) g_string_append(g, ",\"load-type\":[\"third-party\"]");
    else if (cond->load_type == 2) g_string_append(g, ",\"load-type\":[\"first-party\"]");
    if (cond->ntypes > 0) {
        g_string_append(g, ",\"resource-type\":[");
        for (guint i = 0; i < cond->ntypes; i++) {
            if (i > 0) g_string_append_c(g, ',');
            json_string(g, cond->types[i]);
        }
        g_string_append_c(g, ']');
    }
    json_string_array(g, "if-domain", cond->if_domains);
    json_string_array(g, "unless-domain", cond->unless_domains);
    json_string_array(g, "if-top-url", cond->top_urls);
    g_string_append_c(g, '}');
    return g_string_free(g, FALSE);
}

static char *build_rule_json(Cond *cond, const char *url_filter, const char *action) {
    char *trigger = build_trigger_json(cond, url_filter);
    GString *g = g_string_new("{\"trigger\":");
    g_string_append(g, trigger);
    g_free(trigger);
    g_string_append(g, ",\"action\":{\"type\":");
    json_string(g, action);
    g_string_append(g, "}}");
    return g_string_free(g, FALSE);
}

static char *build_cosmetic_json(const char *selector, GPtrArray *ifd, GPtrArray *unlessd) {
    Cond cond;
    memset(&cond, 0, sizeof(cond));
    cond.if_domains = ifd;
    cond.unless_domains = unlessd;
    char *trigger = build_trigger_json(&cond, ".*");
    GString *g = g_string_new("{\"trigger\":");
    g_string_append(g, trigger);
    g_free(trigger);
    g_string_append(g, ",\"action\":{\"type\":\"css-display-none\",\"selector\":");
    json_string(g, selector);
    g_string_append(g, "}}");
    return g_string_free(g, FALSE);
}

// ── compiler ────────────────────────────────────────────────────────────────

AdblockCompiler *adblock_compiler_new_with_limits(guint max_rules, guint max_regex, guint max_selector) {
    AdblockCompiler *c = g_new0(AdblockCompiler, 1);
    c->max_rules = max_rules ? max_rules : ADBLOCK_DEFAULT_MAX_RULES;
    c->max_regex = max_regex ? max_regex : ADBLOCK_DEFAULT_MAX_REGEX;
    c->max_selector = max_selector ? max_selector : ADBLOCK_DEFAULT_MAX_SELECTOR;
    for (int i = 0; i < KIND_COUNT; i++)
        c->kinds[i] = g_ptr_array_new_with_free_func(g_free);
    return c;
}

AdblockCompiler *adblock_compiler_new(void) {
    return adblock_compiler_new_with_limits(ADBLOCK_DEFAULT_MAX_RULES, ADBLOCK_DEFAULT_MAX_REGEX,
                                            ADBLOCK_DEFAULT_MAX_SELECTOR);
}

void adblock_compiler_free(AdblockCompiler *c) {
    if (c == NULL) return;
    for (int i = 0; i < KIND_COUNT; i++) g_ptr_array_unref(c->kinds[i]);
    g_free(c);
}

guint adblock_compiler_rule_count(const AdblockCompiler *c) {
    return c ? c->rule_count : 0;
}

static void append_rule(AdblockCompiler *c, int kind, char *json, AdblockStats *stats) {
    if (c->rule_count >= c->max_rules) {
        c->capped = TRUE;
        if (stats) {
            stats->skipped++;
            stats->capped = TRUE;
        }
        g_free(json);
        return;
    }
    g_ptr_array_add(c->kinds[kind], json);
    c->rule_count++;
    if (stats == NULL) return;
    stats->rules++;
    if (kind == KIND_BLOCK) stats->blocks++;
    else if (kind == KIND_EXCEPTION || kind == KIND_GENERIC_EXCEPTION || kind == KIND_COSMETIC_EXCEPTION)
        stats->exceptions++;
    else stats->cosmetics++;
}

static gboolean add_type(Cond *cond, const char *type) {
    for (guint i = 0; i < cond->ntypes; i++) {
        if (strcmp(cond->types[i], type) == 0) return TRUE;
    }
    if (cond->ntypes >= G_N_ELEMENTS(cond->types)) return FALSE;
    cond->types[cond->ntypes++] = type;
    return TRUE;
}

static gboolean add_type_option(Cond *cond, const char *option) {
    if (strcmp(option, "script") == 0) return add_type(cond, "script");
    if (strcmp(option, "image") == 0) return add_type(cond, "image");
    if (strcmp(option, "stylesheet") == 0) return add_type(cond, "style-sheet");
    if (strcmp(option, "font") == 0) return add_type(cond, "font");
    if (strcmp(option, "media") == 0) return add_type(cond, "media");
    if (strcmp(option, "xmlhttprequest") == 0 || strcmp(option, "xhr") == 0) {
        return add_type(cond, "raw") && add_type(cond, "fetch");
    }
    if (strcmp(option, "subdocument") == 0) return add_type(cond, "child-document");
    if (strcmp(option, "popup") == 0) return add_type(cond, "popup");
    if (strcmp(option, "websocket") == 0) return add_type(cond, "websocket");
    if (strcmp(option, "other") == 0) return add_type(cond, "other");
    if (strcmp(option, "ping") == 0) return add_type(cond, "ping");
    return FALSE;
}

static void clear_cond(Cond *cond) {
    free_domains(cond->if_domains, cond->unless_domains);
    if (cond->top_urls) g_ptr_array_unref(cond->top_urls);
    memset(cond, 0, sizeof(*cond));
}

static gboolean parse_options(const char *options, gboolean exception, Cond *cond, int *scope) {
    memset(cond, 0, sizeof(*cond));
    *scope = -1;
    if (options == NULL) return TRUE;
    char **parts = g_strsplit(options, ",", -1);
    gboolean ok = parts != NULL;
    for (guint i = 0; ok && parts[i] != NULL; i++) {
        char *option = g_ascii_strdown(parts[i], -1);
        if (option[0] == '\0') {
            ok = FALSE;
        } else if (strcmp(option, "third-party") == 0 || strcmp(option, "3p") == 0) {
            if (cond->load_type != 0) ok = FALSE;
            else cond->load_type = 1;
        } else if (strcmp(option, "~third-party") == 0 || strcmp(option, "1p") == 0) {
            if (cond->load_type != 0) ok = FALSE;
            else cond->load_type = 2;
        } else if (strcmp(option, "match-case") == 0) {
            cond->case_sensitive = TRUE;
        } else if (strcmp(option, "important") == 0) {
            // same action as block; accepted for compatibility
        } else if (strcmp(option, "document") == 0 || strcmp(option, "elemhide") == 0 ||
                   strcmp(option, "generichide") == 0) {
            if (!exception || *scope != -1) {
                ok = FALSE;
            } else if (strcmp(option, "document") == 0) {
                *scope = KIND_EXCEPTION;
            } else if (strcmp(option, "elemhide") == 0) {
                *scope = KIND_COSMETIC_EXCEPTION;
            } else {
                *scope = KIND_GENERIC_EXCEPTION;
            }
        } else if (g_str_has_prefix(option, "domain=")) {
            if (cond->if_domains != NULL || cond->unless_domains != NULL) {
                ok = FALSE;
            } else if (!parse_domains(option + 7, '|', &cond->if_domains, &cond->unless_domains)) {
                ok = FALSE;
            }
        } else if (!add_type_option(cond, option)) {
            ok = FALSE;
        }
        g_free(option);
    }
    g_strfreev(parts);
    if (!ok) clear_cond(cond);
    return ok;
}

// A conservative regular-expression subset: anchors at the ends only, literal
// escapes, simple character classes and quantifiers; no groups, alternation,
// look-around or back-references. WebKit itself compiles the expression.
static gboolean supported_regex(const char *regex, guint max_len) {
    gsize len = strlen(regex);
    if (len == 0 || len > max_len) return FALSE;
    for (const unsigned char *p = (const unsigned char *)regex; *p; p++) {
        if (*p < 32 || *p > 126) return FALSE;
    }
    gsize i = regex[0] == '^' ? 1 : 0;
    gsize end = len;
    if (end > i && regex[end - 1] == '$') end--;
    if (i >= end) return FALSE;
    while (i < end) {
        char c = regex[i];
        if (c == '\\') {
            if (i + 1 >= end) return FALSE;
            if (strchr("\\./[]{}()*+?$^\\-|", regex[i + 1]) == NULL) return FALSE;
            i += 2;
        } else if (c == '[') {
            i++;
            if (i < end && regex[i] == '^') i++;
            gsize start = i;
            while (i < end && regex[i] != ']') {
                if (regex[i] == '\\') {
                    if (i + 1 >= end) return FALSE;
                    i += 2;
                } else {
                    unsigned char ch = (unsigned char)regex[i];
                    if (!(g_ascii_isalnum(ch) || strchr("_.:/?=&%#@-", ch) != NULL)) return FALSE;
                    i++;
                }
            }
            if (i >= end || i == start) return FALSE;
            i++; // closing ]
        } else if (strchr("[]\\(){}|^$*+?", c) != NULL) {
            return FALSE;
        } else {
            i++;
        }
        if (i < end && (regex[i] == '?' || regex[i] == '+' || regex[i] == '*')) i++;
    }
    GError *error = NULL;
    GRegex *compiled = g_regex_new(regex, 0, 0, &error);
    if (compiled == NULL) {
        if (error) g_error_free(error);
        return FALSE;
    }
    g_regex_unref(compiled);
    return TRUE;
}

static gboolean add_pattern(GPtrArray *out, GString *pattern) {
    if (pattern->len == 0 || pattern->len > ADBLOCK_MAX_PATTERN) return FALSE;
    g_ptr_array_add(out, g_strdup(pattern->str));
    g_string_free(pattern, TRUE);
    return TRUE;
}

static gboolean patterns_for_filter(const char *filter, gboolean exception, guint max_regex, GPtrArray **out) {
    *out = NULL;
    if (filter == NULL || filter[0] == '\0') return FALSE;
    for (const unsigned char *p = (const unsigned char *)filter; *p; p++) {
        if (*p < 32 || *p > 126) return FALSE;
    }
    GPtrArray *patterns = g_ptr_array_new_with_free_func(g_free);
    gsize filter_len = strlen(filter);
    if (filter_len > 2 && filter[0] == '/' && filter[filter_len - 1] == '/') {
        char *regex = g_strndup(filter + 1, filter_len - 2);
        gboolean ok = supported_regex(regex, max_regex);
        if (ok) g_ptr_array_add(patterns, g_strdup(regex));
        g_free(regex);
        if (!ok) {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
        *out = patterns;
        return TRUE;
    }

    const char *rest = filter;
    gboolean domain_anchor = FALSE;
    gboolean start_anchor = FALSE;
    gsize host_len = 0;
    if (rest[0] == '|' && rest[1] == '|') {
        domain_anchor = TRUE;
        rest += 2;
        const char *h = rest;
        while (*h && (g_ascii_isalnum((unsigned char)*h) || strchr(".-_*", *h) != NULL)) h++;
        host_len = (gsize)(h - rest);
        if (host_len == 0) {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
        char *host = g_strndup(rest, host_len);
        gboolean has_alnum = FALSE;
        for (char *q = host; *q; q++) {
            if (g_ascii_isalnum((unsigned char)*q)) has_alnum = TRUE;
            if (*q == '*') *q = 'x';
        }
        gboolean ok = has_alnum && valid_host(host);
        g_free(host);
        if (!ok) {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
    } else if (rest[0] == '|') {
        start_anchor = TRUE;
        rest++;
    }

    gsize original_len = strlen(rest);
    gboolean domain_only = domain_anchor && original_len == host_len + 1 && rest[host_len] == '^';
    gboolean anchor_end = original_len > 0 && rest[original_len - 1] == '|';
    gsize rest_len = original_len - (anchor_end ? 1 : 0);
    gboolean trailing_separator = rest_len > 0 && rest[rest_len - 1] == '^';
    if (trailing_separator) rest_len--;
    for (gsize i = 0; i < rest_len; i++) {
        if (rest[i] == '|') {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
    }
    gboolean has_content = FALSE;
    for (gsize i = 0; i < rest_len; i++) {
        if (rest[i] != '*' && rest[i] != '^') {
            has_content = TRUE;
            break;
        }
    }
    if (!has_content) {
        g_ptr_array_unref(patterns);
        return FALSE;
    }

    GString *pattern = g_string_new(NULL);
    if (domain_anchor) {
        // A whole-domain block gets the short pattern WebKit matches fastest;
        // an exception keeps the exact form so credentials cannot match.
        if (domain_only && !exception)
            g_string_append(pattern, "^[a-z]+://([^/?#]*[.@])?");
        else
            g_string_append(pattern, "^[a-z][a-z0-9+.\\-]*://([^/?#@]+@)?([^/:?#@]+\\.)?");
    } else if (start_anchor) {
        g_string_append_c(pattern, '^');
    }
    const char *separator = "[^A-Za-z0-9_.%\\-]";
    gboolean previous_star = FALSE;
    for (gsize i = 0; i < rest_len; i++) {
        char c = rest[i];
        if (c == '*') {
            if (!previous_star) {
                if (i < host_len) g_string_append(pattern, "[^/:?#@]*");
                else g_string_append(pattern, ".*");
            }
            previous_star = TRUE;
            continue;
        }
        previous_star = FALSE;
        if (c == '^') {
            g_string_append(pattern, separator);
        } else {
            if (strchr("\\.[]{}()+?$", c) != NULL) g_string_append_c(pattern, '\\');
            g_string_append_c(pattern, c);
        }
    }
    if (domain_only) {
        g_string_append(pattern, exception ? "(:[0-9]+)?[/?#]" : "[/:]");
        if (pattern->len > ADBLOCK_MAX_PATTERN) {
            g_string_free(pattern, TRUE);
            g_ptr_array_unref(patterns);
            return FALSE;
        }
        g_ptr_array_add(patterns, g_string_free(pattern, FALSE));
        *out = patterns;
        return TRUE;
    }
    const char *end = anchor_end ? "$" : "";
    if (trailing_separator) {
        GString *first = g_string_new(pattern->str);
        g_string_append(first, separator);
        g_string_append(first, end);
        GString *second = g_string_new(pattern->str);
        g_string_append(second, "$");
        g_string_free(pattern, TRUE);
        if (!add_pattern(patterns, first) || !add_pattern(patterns, second)) {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
    } else {
        g_string_append(pattern, end);
        if (!add_pattern(patterns, pattern)) {
            g_ptr_array_unref(patterns);
            return FALSE;
        }
    }
    *out = patterns;
    return TRUE;
}

static gboolean supported_selector(const char *selector, guint max_selector) {
    gsize len = strlen(selector);
    if (len == 0 || len > max_selector) return FALSE;
    if (g_str_has_prefix(selector, "+js") || g_str_has_prefix(selector, "^")) return FALSE;
    static const char *unsupported[] = {
        ":has-text(", ":contains(", ":matches-", ":upward(", ":xpath(",
        ":min-text-length(", ":watch-attr(", ":remove(", ":style(",
        ":nth-ancestor(", ":contains-", ":-abp-",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(unsupported); i++) {
        if (contains_ci(selector, unsupported[i])) return FALSE;
    }
    return TRUE;
}

static gboolean is_unsupported_cosmetic(const char *line) {
    static const char *markers[] = {"#@#", "#?#", "#$#", "#%#", "#@?#", "#@$#", "#@%"};
    for (gsize i = 0; i < G_N_ELEMENTS(markers); i++) {
        if (strstr(line, markers[i]) != NULL) return TRUE;
    }
    return FALSE;
}

static void flush_generic(AdblockCompiler *c, GPtrArray *generic, AdblockStats *stats) {
    if (generic == NULL || generic->len == 0) return;
    GString *joined = g_string_new(NULL);
    for (guint i = 0; i < generic->len; i++) {
        if (i > 0) g_string_append(joined, ", ");
        g_string_append(joined, g_ptr_array_index(generic, i));
    }
    char *json = build_cosmetic_json(joined->str, NULL, NULL);
    g_string_free(joined, TRUE);
    append_rule(c, KIND_GENERIC, json, stats);
    g_ptr_array_set_size(generic, 0);
}

static void parse_cosmetic_line(AdblockCompiler *c, const char *line, const char *hash, GPtrArray *generic,
                                AdblockStats *stats) {
    char *sites = g_strndup(line, (gsize)(hash - line));
    char *selector = g_strdup(hash + 2);
    g_strstrip(selector);
    if (!supported_selector(selector, c->max_selector)) {
        if (stats) {
            stats->skipped++;
            if (strlen(selector) > c->max_selector) stats->capped = TRUE;
        }
        g_free(sites);
        g_free(selector);
        return;
    }
    if (sites[0] == '\0') {
        gsize combined = 0;
        for (guint i = 0; i < generic->len; i++)
            combined += strlen(g_ptr_array_index(generic, i)) + 2;
        combined += strlen(selector);
        if (generic->len >= 1000 || combined > (gsize)c->max_selector * 4) flush_generic(c, generic, stats);
        g_ptr_array_add(generic, g_strdup(selector));
    } else {
        GPtrArray *ifd = NULL;
        GPtrArray *unlessd = NULL;
        if (!parse_domains(sites, ',', &ifd, &unlessd)) {
            if (stats) stats->skipped++;
        } else {
            char *json = build_cosmetic_json(selector, ifd, unlessd);
            append_rule(c, KIND_SITE, json, stats);
        }
        free_domains(ifd, unlessd);
    }
    g_free(sites);
    g_free(selector);
}

static void parse_network_line(AdblockCompiler *c, const char *line, AdblockStats *stats) {
    gboolean exception = line[0] == '@' && line[1] == '@';
    const char *filter = exception ? line + 2 : line;
    if (filter[0] == '\0') {
        if (stats) stats->skipped++;
        return;
    }
    const char *dollar = NULL;
    if (filter[0] == '/') {
        const char *last = strrchr(filter, '/');
        if (last != NULL && last[1] == '$') dollar = last + 1;
    } else {
        dollar = strchr(filter, '$');
    }
    char *pattern = g_strndup(filter, dollar ? (gsize)(dollar - filter) : strlen(filter));
    Cond cond;
    int scope = -1;
    gboolean ok = TRUE;
    if (dollar != NULL) ok = parse_options(dollar + 1, exception, &cond, &scope);
    else memset(&cond, 0, sizeof(cond));
    if (!ok) {
        g_free(pattern);
        if (stats) stats->skipped++;
        return;
    }
    GPtrArray *patterns = NULL;
    gsize pattern_len = strlen(pattern);
    gboolean overlong_regex = pattern_len > 2 && pattern[0] == '/' && pattern[pattern_len - 1] == '/' &&
                              pattern_len - 2 > c->max_regex;
    if (stats && (overlong_regex || pattern_len > ADBLOCK_MAX_PATTERN)) stats->capped = TRUE;
    if (!patterns_for_filter(pattern, exception, c->max_regex, &patterns)) {
        clear_cond(&cond);
        g_free(pattern);
        if (stats) stats->skipped++;
        return;
    }
    g_free(pattern);
    const char *action = exception ? "ignore-previous-rules" : "block";
    if (scope != -1) {
        if (cond.ntypes > 0 || cond.if_domains != NULL || cond.unless_domains != NULL || cond.load_type != 0) {
            g_ptr_array_unref(patterns);
            clear_cond(&cond);
            if (stats) stats->skipped++;
            return;
        }
        cond.top_url = TRUE;
        cond.top_urls = patterns; // ownership moves into cond
        char *json = build_rule_json(&cond, ".*", action);
        append_rule(c, scope, json, stats);
    } else {
        int kind = exception ? KIND_EXCEPTION : KIND_BLOCK;
        for (guint i = 0; i < patterns->len; i++) {
            char *json = build_rule_json(&cond, g_ptr_array_index(patterns, i), action);
            append_rule(c, kind, json, stats);
        }
        g_ptr_array_unref(patterns);
    }
    clear_cond(&cond);
}

gboolean adblock_compiler_add(AdblockCompiler *c, const char *text, AdblockStats *stats) {
    if (stats) memset(stats, 0, sizeof(*stats));
    if (c == NULL || text == NULL) return FALSE;
    gsize bytes = strlen(text);
    if (bytes > ADBLOCK_MAX_SOURCE_BYTES) {
        bytes = ADBLOCK_MAX_SOURCE_BYTES;
        c->capped = TRUE;
        if (stats) stats->capped = TRUE;
    }
    if (stats) stats->bytes = (guint)bytes;
    char *copy = g_strndup(text, bytes);
    GPtrArray *generic = g_ptr_array_new_with_free_func(g_free);
    guint line_count = 0;
    char *p = copy;
    while (p != NULL && *p != '\0') {
        if (++line_count > ADBLOCK_MAX_LINES) {
            c->capped = TRUE;
            if (stats) {
                stats->skipped++;
                stats->capped = TRUE;
            }
            break;
        }
        char *newline = strchr(p, '\n');
        if (newline != NULL) *newline = '\0';
        char *line = g_strstrip(p);
        if (line[0] != '\0' && line[0] != '!' &&
            !(line[0] == '[' && g_ascii_strncasecmp(line, "[adblock", 8) == 0)) {
            if (is_unsupported_cosmetic(line)) {
                if (stats) stats->skipped++;
            } else {
                char *hash = strstr(line, "##");
                if (hash != NULL) {
                    parse_cosmetic_line(c, line, hash, generic, stats);
                } else {
                    parse_network_line(c, line, stats);
                }
            }
        }
        if (newline == NULL) break;
        p = newline + 1;
    }
    flush_generic(c, generic, stats);
    g_ptr_array_unref(generic);
    g_free(copy);
    return TRUE;
}

char *adblock_compiler_to_json(const AdblockCompiler *c) {
    if (c == NULL) return g_strdup("[]");
    GString *g = g_string_new("[");
    gboolean first = TRUE;
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        GPtrArray *rules = c->kinds[kind];
        for (guint i = 0; i < rules->len; i++) {
            if (!first) g_string_append_c(g, ',');
            first = FALSE;
            g_string_append(g, g_ptr_array_index(rules, i));
        }
    }
    g_string_append_c(g, ']');
    return g_string_free(g, FALSE);
}

char *adblock_compile(const char *text, AdblockStats *stats) {
    AdblockCompiler *c = adblock_compiler_new();
    adblock_compiler_add(c, text, stats);
    char *json = c->rule_count > 0 ? adblock_compiler_to_json(c) : NULL;
    adblock_compiler_free(c);
    return json;
}

// ── lists and per-site exceptions ───────────────────────────────────────────

typedef AdblockList ListEntry;

struct Adblock {
    char *path;
    GPtrArray *lists;  // ListEntry*
    GPtrArray *paused; // char*
};

static void list_entry_free(gpointer data) {
    ListEntry *e = data;
    g_free(e->id);
    g_free(e->title);
    g_free(e->source);
    g_free(e->error);
    g_free(e);
}

static ListEntry *find_entry(const Adblock *ab, const char *id) {
    if (ab == NULL || id == NULL) return NULL;
    for (guint i = 0; i < ab->lists->len; i++) {
        ListEntry *e = g_ptr_array_index(ab->lists, i);
        if (strcmp(e->id, id) == 0) return e;
    }
    return NULL;
}

gboolean adblock_save(Adblock *ab) {
    if (ab == NULL) return FALSE;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "lists", "count", (gint)ab->lists->len);
    for (guint i = 0; i < ab->lists->len; i++) {
        ListEntry *e = g_ptr_array_index(ab->lists, i);
        char *group = g_strdup_printf("list%u", i);
        g_key_file_set_string(file, group, "id", e->id);
        g_key_file_set_string(file, group, "title", e->title ? e->title : "");
        g_key_file_set_string(file, group, "source", e->source ? e->source : "");
        g_key_file_set_boolean(file, group, "builtin", e->builtin);
        g_key_file_set_boolean(file, group, "enabled", e->enabled);
        g_key_file_set_integer(file, group, "rules", (gint)e->rules);
        g_key_file_set_integer(file, group, "skipped", (gint)e->skipped);
        g_key_file_set_int64(file, group, "updated", e->updated);
        g_key_file_set_string(file, group, "error", e->error ? e->error : "");
        g_free(group);
    }
    g_key_file_set_integer(file, "paused", "count", (gint)ab->paused->len);
    for (guint i = 0; i < ab->paused->len; i++) {
        char *key = g_strdup_printf("host%u", i);
        g_key_file_set_string(file, "paused", key, g_ptr_array_index(ab->paused, i));
        g_free(key);
    }
    char *data = g_key_file_to_data(file, NULL, NULL);
    char *dir = g_path_get_dirname(ab->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    gboolean ok = TRUE;
    if (!g_file_set_contents(ab->path, data, -1, &error)) {
        g_warning("search: could not save adblock settings to %s: %s", ab->path, error->message);
        g_error_free(error);
        ok = FALSE;
    } else {
        g_chmod(ab->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
    return ok;
}

Adblock *adblock_open(const char *path) {
    Adblock *ab = g_new0(Adblock, 1);
    ab->path = g_strdup(path);
    ab->lists = g_ptr_array_new_with_free_func(list_entry_free);
    ab->paused = g_ptr_array_new_with_free_func(g_free);

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        gint count = g_key_file_get_integer(file, "lists", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("list%d", i);
            char *id = g_key_file_get_string(file, group, "id", NULL);
            if (id && id[0]) {
                ListEntry *e = g_new0(ListEntry, 1);
                e->id = id;
                e->title = g_key_file_get_string(file, group, "title", NULL);
                if (e->title == NULL) e->title = g_strdup(e->id);
                e->source = g_key_file_get_string(file, group, "source", NULL);
                if (e->source == NULL) e->source = g_strdup("");
                GError *e2 = NULL;
                e->builtin = g_key_file_get_boolean(file, group, "builtin", &e2);
                if (e2) { g_error_free(e2); e2 = NULL; e->builtin = FALSE; }
                e->enabled = g_key_file_get_boolean(file, group, "enabled", &e2);
                if (e2) { g_error_free(e2); e2 = NULL; e->enabled = TRUE; }
                e->rules = (guint)MAX(0, g_key_file_get_integer(file, group, "rules", NULL));
                e->skipped = (guint)MAX(0, g_key_file_get_integer(file, group, "skipped", NULL));
                e->updated = g_key_file_get_int64(file, group, "updated", NULL);
                char *err = g_key_file_get_string(file, group, "error", NULL);
                if (err && err[0]) e->error = err;
                else g_free(err);
                g_ptr_array_add(ab->lists, e);
            } else {
                g_free(id);
            }
            g_free(group);
        }
        count = g_key_file_get_integer(file, "paused", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *key = g_strdup_printf("host%d", i);
            char *host = g_key_file_get_string(file, "paused", key, NULL);
            g_free(key);
            char *norm = adblock_normalize_host(host);
            if (norm != NULL) g_ptr_array_add(ab->paused, norm);
            g_free(host);
        }
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return ab;
}

void adblock_free(Adblock *ab) {
    if (ab == NULL) return;
    g_ptr_array_unref(ab->lists);
    g_ptr_array_unref(ab->paused);
    g_free(ab->path);
    g_free(ab);
}

char *adblock_source_id(const char *source) {
    if (source == NULL) return NULL;
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, source, -1);
    char *id = g_strdup_printf("user-%s", hash ? hash : "x");
    if (strlen(id) > 17) id[17] = '\0';
    g_free(hash);
    return id;
}

gboolean adblock_source_is_url(const char *source) {
    return source != NULL &&
           (g_str_has_prefix(source, "https://") || g_str_has_prefix(source, "http://"));
}

AdblockList *adblock_list_add(Adblock *ab, const char *id, const char *title, const char *source,
                              gboolean builtin) {
    if (ab == NULL || id == NULL || id[0] == '\0') return NULL;
    ListEntry *existing = find_entry(ab, id);
    if (existing != NULL) {
        // Built-ins and saved lists may be registered again at startup; keep
        // the saved metadata but update the label/source if empty.
        if ((existing->title == NULL || existing->title[0] == '\0') && title)
            existing->title = g_strdup(title);
        if ((existing->source == NULL || existing->source[0] == '\0') && source)
            existing->source = g_strdup(source);
        return existing;
    }
    ListEntry *e = g_new0(ListEntry, 1);
    e->id = g_strdup(id);
    e->title = g_strdup(title ? title : id);
    e->source = g_strdup(source ? source : "");
    e->builtin = builtin;
    e->enabled = TRUE;
    g_ptr_array_add(ab->lists, e);
    adblock_save(ab);
    return e;
}

AdblockList *adblock_list_find(const Adblock *ab, const char *id) {
    return find_entry(ab, id);
}

guint adblock_list_count(const Adblock *ab) {
    return ab ? ab->lists->len : 0;
}

AdblockList *adblock_list_at(const Adblock *ab, guint index) {
    if (ab == NULL || index >= ab->lists->len) return NULL;
    return g_ptr_array_index(ab->lists, index);
}

gboolean adblock_list_remove(Adblock *ab, const char *id) {
    if (ab == NULL || id == NULL) return FALSE;
    for (guint i = 0; i < ab->lists->len; i++) {
        ListEntry *e = g_ptr_array_index(ab->lists, i);
        if (strcmp(e->id, id) != 0) continue;
        if (e->builtin) return FALSE;
        g_ptr_array_remove_index(ab->lists, i);
        adblock_save(ab);
        return TRUE;
    }
    return FALSE;
}

gboolean adblock_list_set_enabled(Adblock *ab, const char *id, gboolean enabled) {
    ListEntry *e = find_entry(ab, id);
    if (e == NULL) return FALSE;
    if (e->enabled == enabled) return TRUE;
    e->enabled = enabled;
    adblock_save(ab);
    return TRUE;
}

void adblock_list_set_result(Adblock *ab, const char *id, guint rules, guint skipped, gint64 updated,
                             const char *error) {
    ListEntry *e = find_entry(ab, id);
    if (e == NULL) return;
    e->rules = rules;
    e->skipped = skipped;
    if (updated > 0) e->updated = updated;
    g_free(e->error);
    e->error = (error && error[0]) ? g_strdup(error) : NULL;
    adblock_save(ab);
}

char *adblock_normalize_host(const char *text) {
    if (text == NULL) return NULL;
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0] == '\0') {
        g_free(trimmed);
        return NULL;
    }
    char *lower = g_ascii_strdown(trimmed, -1);
    g_free(trimmed);
    GString *url = g_string_new(NULL);
    if (strstr(lower, "://") == NULL) g_string_append(url, "http://");
    g_string_append(url, lower);
    g_free(lower);
    GUri *uri = g_uri_parse(url->str, G_URI_FLAGS_NONE, NULL);
    g_string_free(url, TRUE);
    if (uri == NULL) return NULL;
    const char *raw_host = g_uri_get_host(uri);
    char *host = raw_host ? g_strdup(raw_host) : NULL;
    g_uri_unref(uri);
    if (host == NULL || host[0] == '\0') {
        g_free(host);
        return NULL;
    }
    if (g_str_has_prefix(host, "*.")) memmove(host, host + 2, strlen(host) - 1);
    gsize len = strlen(host);
    while (len > 0 && host[len - 1] == '.') host[--len] = '\0';
    if (g_str_has_prefix(host, "www.") && strchr(host + 4, '.') != NULL)
        memmove(host, host + 4, strlen(host + 4) + 1);
    if (!valid_host(host)) {
        g_free(host);
        return NULL;
    }
    return host;
}

static gboolean site_matches(const char *site, const char *host) {
    if (site == NULL || host == NULL) return FALSE;
    if (strcmp(site, host) == 0) return TRUE;
    if (strchr(site, '.') == NULL) return FALSE;
    gsize hlen = strlen(host);
    gsize slen = strlen(site);
    return hlen > slen && host[hlen - slen - 1] == '.' && g_str_has_suffix(host, site);
}

gboolean adblock_is_paused(const Adblock *ab, const char *host) {
    if (ab == NULL || host == NULL) return FALSE;
    char *trimmed = g_strstrip(g_strdup(host));
    char *lower = g_ascii_strdown(trimmed, -1);
    g_free(trimmed);
    gsize len = strlen(lower);
    while (len > 0 && lower[len - 1] == '.') lower[--len] = '\0';
    if (g_str_has_prefix(lower, "www.") && strchr(lower + 4, '.') != NULL)
        memmove(lower, lower + 4, strlen(lower + 4) + 1);
    gboolean paused = FALSE;
    for (guint i = 0; i < ab->paused->len; i++) {
        if (site_matches(g_ptr_array_index(ab->paused, i), lower)) {
            paused = TRUE;
            break;
        }
    }
    g_free(lower);
    return paused;
}

gboolean adblock_pause(Adblock *ab, const char *host) {
    if (ab == NULL) return FALSE;
    char *norm = adblock_normalize_host(host);
    if (norm == NULL) return FALSE;
    for (guint i = 0; i < ab->paused->len; i++) {
        if (strcmp(g_ptr_array_index(ab->paused, i), norm) == 0) {
            g_free(norm);
            return FALSE;
        }
    }
    g_ptr_array_add(ab->paused, norm);
    adblock_save(ab);
    return TRUE;
}

gboolean adblock_resume(Adblock *ab, const char *host) {
    if (ab == NULL) return FALSE;
    char *norm = adblock_normalize_host(host);
    if (norm == NULL) return FALSE;
    gboolean removed = FALSE;
    for (gint i = (gint)ab->paused->len - 1; i >= 0; i--) {
        const char *site = g_ptr_array_index(ab->paused, (guint)i);
        if (strcmp(site, norm) == 0 || site_matches(site, norm)) {
            g_ptr_array_remove_index(ab->paused, (guint)i);
            removed = TRUE;
        }
    }
    g_free(norm);
    if (removed) adblock_save(ab);
    return removed;
}

GPtrArray *adblock_paused_list(const Adblock *ab) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    if (ab == NULL) return out;
    for (guint i = 0; i < ab->paused->len; i++)
        g_ptr_array_add(out, g_strdup(g_ptr_array_index(ab->paused, i)));
    return out;
}
