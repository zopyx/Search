// Tab-title tidying: whitespace trimming, unread counters, noisy site
// suffixes such as " - YouTube" and a UTF-8 safe length limit.
#ifndef SEARCH_TITLES_H
#define SEARCH_TITLES_H

#include <glib.h>

// A page title longer than this is worth tidying (TidyTitles.shortEnough).
#define TITLES_SHORT_ENOUGH 24

// Longest tidied title, in Unicode characters (TidyTitles.longest).
#define TITLES_LONGEST 48
#define TITLES_DEFAULT_MAX TITLES_LONGEST

// Validates the text as UTF-8, collapses every run of whitespace into one
// space and trims the ends. Never returns NULL; NULL becomes "".
char *titles_trim(const char *title);

// Removes the visual noise at the start of a title: bullets and unread
// counters such as "(3) ", "● " or "[12] ", followed by a known site suffix
// after a spaced separator (e.g. " - YouTube", " | GitHub"). The result is
// trimmed again. Never returns NULL.
char *titles_strip_noise(const char *title);

// Cuts a title to at most max_chars Unicode characters, preferring a word
// boundary, and appends an ellipsis when it was shortened. UTF-8 safe.
char *titles_limit(const char *title, int max_chars);

// The title without its leading whitespace, bullets and unread counters such
// as "(3) ", "[12] • " or "(99+) " (TidyTitles.plain). A title that is only
// a counter ("(3)") comes back unchanged. Never returns NULL.
char *titles_plain(const char *title);

// Where a page is on the web, for a title request: "host/path", with the
// path cut to 80 characters and query/fragment left out. Empty for anything
// that is not http/https or has no host (TidyTitles.place). Never NULL.
char *titles_place(const char *url);

// Validates and shortens a title answer (TidyTitles.clean): keeps the first
// line, drops a "Short title:" prefix, trims whitespace and quotes, removes
// trailing full stops, cuts to TITLES_LONGEST at a word boundary with an
// ellipsis, and rejects an answer that is not at most three quarters of the
// original title's length. Never returns NULL.
char *titles_clean_answer(const char *answer, const char *title);

// The full TidyTitles pass: strip noise, trim and limit to
// TITLES_DEFAULT_MAX. Never returns NULL and always produces valid UTF-8.
char *titles_tidy(const char *title);

#endif
