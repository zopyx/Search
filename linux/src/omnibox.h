// The parts of the address field that are not about where a single string
// points: keyword shortcuts, typo-tolerant matching, e-mail domain slips,
// Clean Link, international domains and command words.
// Pure glib, no GTK, so the tests run headless.
#ifndef SEARCH_OMNIBOX_H
#define SEARCH_OMNIBOX_H

#include <glib.h>

// ── keywords (@word words) ──────────────────────────────────────────────────

typedef struct {
    char *word;     // what follows the @, e.g. "yt"
    char *template; // an http(s) address with %s once
} Keyword;

typedef struct KeywordBook KeywordBook;

KeywordBook *keyword_book_open(const char *path);
void keyword_book_free(KeywordBook *book);
guint keyword_book_count(const KeywordBook *book);
const Keyword *keyword_book_get(const KeywordBook *book, guint index);

// Adds https:// when a site's search address was typed without a scheme.
char *keyword_normalize_template(const char *typed);
gboolean keyword_template_valid(const char *template);
char *keyword_name_from_template(const char *template);

// NULL when the pair can be saved, else a line the Settings page can show.
const char *keyword_book_problem(const KeywordBook *book, const char *word, const char *template);
gboolean keyword_book_add(KeywordBook *book, const char *word, const char *template);
gboolean keyword_book_remove(KeywordBook *book, const char *word);
void keyword_book_save(KeywordBook *book);

// "@word some words" -> the site's search URL. NULL when `typed` is not a
// saved keyword with words after it. The matched keyword's own spelling is
// copied to *matched_word when that pointer is not NULL.
char *keyword_expand(const char *typed, const KeywordBook *book, char **matched_word);

// ── e-mail domain typos ─────────────────────────────────────────────────────

// Damerau-Levenshtein (optimal string alignment) distance.
int email_typo_distance(const char *a, const char *b);
// "name@gmial.com" -> "name@gmail.com"; NULL when nothing is likely wrong.
char *email_typo_suggest(const char *email);

// ── Clean Link ──────────────────────────────────────────────────────────────

// The address without tracking parameters (utm_*, fbclid, gclid, ...), or a
// copy of the same address when nothing was removed or it carries a
// signature. Never touches the fragment or the order of what is kept.
char *clean_link(const char *url);

// ── international domains ───────────────────────────────────────────────────

gboolean idn_is_international(const char *host);
gboolean idn_label_safe(const char *label);
// Unicode form of a punycode host when every label is safe to show, else NULL.
char *idn_display_host(const char *host);
// ASCII/punycode form of a host, lowercased; NULL when it is not a host.
char *idn_ascii_host(const char *host);
// A URL with its host shown in Unicode when that is safe, else a copy.
char *idn_display_url(const char *url);

// ── fuzzy matching ──────────────────────────────────────────────────────────

// Edit distance of `word` against a word of `text` that starts with it:
// 1 when every typed word is found as typed, 0 when one needed a typo
// forgiven, -1 when one is not there. Case-insensitive.
int fuzzy_match_score(const char *typed, const char *text);
// "dwn" for "downloads": the letters in order, starting with the first.
gboolean fuzzy_abbreviates(const char *typed, const char *word);

// ── omnibox commands ────────────────────────────────────────────────────────

typedef struct {
    const char *id;      // the menu action id the command runs
    const char *title;   // shown in the completion list
    const char *aliases; // '|'-separated words that name it exactly
} OmniCommand;

const OmniCommand *omnibox_commands(gsize *count);
const OmniCommand *omnibox_command_find(const char *id);
// The action id typed whole or as the beginnings of its words ("priv tab",
// "hide el"), or NULL for anything that should still be searched or opened.
const char *omnibox_command_match(const char *typed);
// Up to `limit` matching ids, in table order, for the completion popup.
GPtrArray *omnibox_command_suggest(const char *typed, guint limit);

#endif
