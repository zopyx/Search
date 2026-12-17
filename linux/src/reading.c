#include "reading.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ── find indicator ──────────────────────────────────────────────────────────

void find_state_reset(FindState *state) {
    if (state == NULL) return;
    state->total = 0;
    state->current = 0;
}

void find_state_begin_search(FindState *state) {
    find_state_reset(state);
}

void find_state_set_total(FindState *state, guint total) {
    if (state == NULL) return;
    state->total = total;
    if (total == 0) {
        state->current = 0;
    } else if (state->current == 0 || state->current > total) {
        state->current = 1;
    }
}

void find_state_next(FindState *state) {
    if (state == NULL || state->total == 0) {
        if (state != NULL) state->current = 0;
        return;
    }
    if (state->current == 0 || state->current >= state->total) state->current = 1;
    else state->current++;
}

void find_state_prev(FindState *state) {
    if (state == NULL || state->total == 0) {
        if (state != NULL) state->current = 0;
        return;
    }
    if (state->current <= 1) state->current = state->total;
    else state->current--;
}

char *find_state_label(const FindState *state) {
    if (state == NULL || state->total == 0) return g_strdup("None");
    guint current = state->current ? state->current : 1;
    return g_strdup_printf("%u / %u", current, state->total);
}

double find_state_fraction(const FindState *state) {
    if (state == NULL || state->total == 0) return 0.0;
    guint current = state->current ? state->current : 1;
    return (double)current / (double)state->total;
}

// ── page outline ────────────────────────────────────────────────────────────

static void outline_item_free(gpointer data) {
    OutlineItem *item = data;
    if (item == NULL) return;
    g_free(item->title);
    g_free(item);
}

Outline *outline_parse(const char *text) {
    Outline *outline = g_new0(Outline, 1);
    outline->items = g_ptr_array_new_with_free_func(outline_item_free);
    if (text == NULL || text[0] == '\0') return outline;

    char *copy = g_strdup(text);
    char *saveptr = NULL;
    for (char *line = strtok_r(copy, "\n", &saveptr); line != NULL;
         line = strtok_r(NULL, "\n", &saveptr)) {
        g_strstrip(line);
        if (line[0] == '\0') continue;
        char *tabs[3] = {NULL, NULL, NULL};
        char *p = line;
        for (int i = 0; i < 2; i++) {
            char *tab = strchr(p, '\t');
            if (tab == NULL) break;
            *tab = '\0';
            tabs[i] = p;
            p = tab + 1;
        }
        if (tabs[0] == NULL || tabs[1] == NULL) continue;
        char *title = p;
        g_strstrip(title);
        if (title[0] == '\0') continue;
        char *end = NULL;
        long level = strtol(tabs[0], &end, 10);
        if (end == tabs[0] || *end != '\0' || level < 1 || level > 3) continue;
        long index = strtol(tabs[1], &end, 10);
        if (end == tabs[1] || *end != '\0' || index < 0 || index > 100000) continue;
        OutlineItem *item = g_new0(OutlineItem, 1);
        item->level = (int)level;
        item->index = (int)index;
        item->title = g_strdup(title);
        g_ptr_array_add(outline->items, item);
    }
    g_free(copy);
    return outline;
}

void outline_free(Outline *outline) {
    if (outline == NULL) return;
    g_ptr_array_unref(outline->items);
    g_free(outline);
}

guint outline_count(const Outline *outline) {
    return outline != NULL ? outline->items->len : 0;
}

const OutlineItem *outline_item(const Outline *outline, guint index) {
    if (outline == NULL || index >= outline->items->len) return NULL;
    return g_ptr_array_index(outline->items, index);
}

// ── scroll messages / reader options ────────────────────────────────────────

gboolean reading_parse_scroll(const char *text, int *x, int *y) {
    if (text == NULL || text[0] == '\0') return FALSE;
    long sx = 0, sy = 0;
    char extra = '\0';
    if (sscanf(text, "%ld,%ld%c", &sx, &sy, &extra) != 2) return FALSE;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (sx > 100000000) sx = 100000000;
    if (sy > 100000000) sy = 100000000;
    if (x != NULL) *x = (int)sx;
    if (y != NULL) *y = (int)sy;
    return TRUE;
}

static int clamp_int(int value, int lo, int hi, int fallback) {
    if (value == 0) return fallback;
    if (value < lo) return lo;
    if (value > hi) return hi;
    return value;
}

static const char *safe_reader_theme(const char *theme) {
    if (g_strcmp0(theme, "light") == 0) return "light";
    if (g_strcmp0(theme, "dark") == 0) return "dark";
    if (g_strcmp0(theme, "sepia") == 0) return "sepia";
    return "auto";
}

char *reading_reader_script(const char *reader_js, int font_size, int line_width, const char *theme) {
    int size = clamp_int(font_size, 14, 28, 19);
    int width = clamp_int(line_width, 480, 1200, 680);
    return g_strdup_printf(
        "window.__searchReaderOptions = {fontSize:%d,width:%d,theme:\"%s\"};\n%s",
        size, width, safe_reader_theme(theme), reader_js != NULL ? reader_js : "");
}

char *reading_reader_update_script(int font_size, int line_width, const char *theme) {
    int size = clamp_int(font_size, 14, 28, 19);
    int width = clamp_int(line_width, 480, 1200, 680);
    return g_strdup_printf(
        "(window.__searchApplyReaderOptions ? window.__searchApplyReaderOptions({fontSize:%d,width:%d,theme:\"%s\"}) : false)",
        size, width, safe_reader_theme(theme));
}
