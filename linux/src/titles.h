// Tab-title tidying: whitespace trimming, unread counters, noisy site
// suffixes such as " - YouTube" and a UTF-8 safe length limit.
#ifndef SEARCH_TITLES_H
#define SEARCH_TITLES_H

#include <glib.h>

// Longest title kept by titles_tidy(), in Unicode characters.
#define TITLES_DEFAULT_MAX 64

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

// The full TidyTitles pass: strip noise, trim and limit to
// TITLES_DEFAULT_MAX. Never returns NULL and always produces valid UTF-8.
char *titles_tidy(const char *title);

#endif
