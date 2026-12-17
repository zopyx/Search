// Ad blocking rules: an Adblock Plus syntax parser that compiles a subset to
// WebKit content-rule JSON, plus the lists and per-site exceptions saved in
// ~/.config/search-linux/adblock.ini. Plain GLib, no WebKit or GTK, so the
// parser, compiler and exception matching are unit tested headless.
#ifndef SEARCH_ADBLOCK_H
#define SEARCH_ADBLOCK_H

#include <glib.h>

// A single filter list larger than this is refused or truncated, so a bad or
// hostile subscription cannot exhaust memory or WebKit's compiler.
#define ADBLOCK_MAX_SOURCE_BYTES (4u * 1024u * 1024u)

typedef struct {
    guint rules;       // rule objects compiled from this list
    guint skipped;     // lines that were unsupported or above a safety cap
    guint bytes;       // source bytes read (after the source cap)
    guint blocks;      // network block rules
    guint cosmetics;   // css-display-none rules
    guint exceptions;  // ignore-previous-rules rules
    gboolean capped;   // a safety cap was hit (rule count, size, length)
} AdblockStats;

typedef struct AdblockCompiler AdblockCompiler;

// Compiles one or more lists into a single WebKit content-rule list. Defaults:
// 150,000 rules, 512-byte regex filters, 4,096-byte selectors.
AdblockCompiler *adblock_compiler_new(void);
AdblockCompiler *adblock_compiler_new_with_limits(guint max_rules, guint max_regex, guint max_selector);
void adblock_compiler_free(AdblockCompiler *compiler);

// Adds the rules of one Adblock Plus syntax source to the compiler. Fills
// stats for this source alone (rules and skipped lines from it).
gboolean adblock_compiler_add(AdblockCompiler *compiler, const char *text, AdblockStats *stats);

// The combined JSON array of WebKit content rules, in the order WebKit needs
// (cosmetic rules and network blocks before the exceptions that ignore them).
char *adblock_compiler_to_json(const AdblockCompiler *compiler);
guint adblock_compiler_rule_count(const AdblockCompiler *compiler);

// Convenience for one source: compiled JSON (caller frees) or NULL when it
// holds no usable rules.
char *adblock_compile(const char *text, AdblockStats *stats);

typedef struct Adblock Adblock;

typedef struct {
    char *id;       // stable id: "base", "media" or "user-<hash>"
    char *title;    // what Settings shows
    char *source;   // "builtin:base", a URL, or a local file path
    gboolean builtin;
    gboolean enabled;
    guint rules;    // last compile result
    guint skipped;
    gint64 updated; // microseconds since the epoch, 0 if never
    char *error;    // last fetch/compile problem, NULL when fine
} AdblockList;

// Lists and paused sites, persisted in the key file at path.
Adblock *adblock_open(const char *path);
void adblock_free(Adblock *adblock);

AdblockList *adblock_list_add(Adblock *adblock, const char *id, const char *title, const char *source,
                              gboolean builtin);
AdblockList *adblock_list_find(const Adblock *adblock, const char *id);
guint adblock_list_count(const Adblock *adblock);
AdblockList *adblock_list_at(const Adblock *adblock, guint index);
gboolean adblock_list_remove(Adblock *adblock, const char *id);
gboolean adblock_list_set_enabled(Adblock *adblock, const char *id, gboolean enabled);
void adblock_list_set_result(Adblock *adblock, const char *id, guint rules, guint skipped, gint64 updated,
                             const char *error);
gboolean adblock_save(Adblock *adblock);

// The stable id for a user list source (URL or path).
char *adblock_source_id(const char *source);
gboolean adblock_source_is_url(const char *source);

// The host in typed text, lower case, without www., a port or a trailing dot,
// or NULL when the text names no site.
char *adblock_normalize_host(const char *text);

// Per-site exceptions: blocking is off for that host and its subdomains.
gboolean adblock_pause(Adblock *adblock, const char *host);
gboolean adblock_resume(Adblock *adblock, const char *host);
gboolean adblock_is_paused(const Adblock *adblock, const char *host);
GPtrArray *adblock_paused_list(const Adblock *adblock); // char*, free with g_ptr_array_unref

#endif
