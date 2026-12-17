// Reading tools: the find-match indicator state, page-outline parsing and the
// small JavaScript option preambles for reader mode. Plain GLib, no GTK, so
// the arithmetic/parsing half is tested headless.
#ifndef SEARCH_READING_H
#define SEARCH_READING_H

#include <glib.h>

// ── find indicator ──────────────────────────────────────────────────────────

typedef struct {
    guint total;
    guint current; // 1-based while total > 0, 0 when there are no matches
} FindState;

void find_state_reset(FindState *state);
// A new query: the next counted-matches event starts again at match 1.
void find_state_begin_search(FindState *state);
void find_state_set_total(FindState *state, guint total);
void find_state_next(FindState *state);
void find_state_prev(FindState *state);
// "3 / 17", "None" with no matches; caller owns the string.
char *find_state_label(const FindState *state);
// Where the current match sits down the page, 0.0..1.0 (0 when empty).
double find_state_fraction(const FindState *state);

// ── page outline ────────────────────────────────────────────────────────────

typedef struct {
    int level; // 1..3 (h1..h3)
    int index; // heading index in the page, for jump-to-heading
    char *title;
} OutlineItem;

typedef struct {
    GPtrArray *items; // OutlineItem*
} Outline;

// Parse the line format produced by data/outline.js:
// "level<TAB>index<TAB>title" one heading per line.
Outline *outline_parse(const char *text);
void outline_free(Outline *outline);
guint outline_count(const Outline *outline);
const OutlineItem *outline_item(const Outline *outline, guint index);

// ── scroll messages / reader options ────────────────────────────────────────

// Parse "x,y" from data/scroll.js. Negative numbers clamp to 0.
gboolean reading_parse_scroll(const char *text, int *x, int *y);

// reader.js preceded by window.__searchReaderOptions = {...}; caller owns it.
char *reading_reader_script(const char *reader_js, int font_size, int line_width, const char *theme);
// Script that applies changed options to an already active reader.
char *reading_reader_update_script(int font_size, int line_width, const char *theme);

#endif
