#include "tabstate.h"

#include <string.h>

typedef struct {
    int id;
    gint64 last_active_us;
    gboolean active;
    gboolean keep_awake;
    gboolean sleeping;
    int unread;
    char *title;
} TabEntry;

struct TabState {
    GPtrArray *tabs; // TabEntry*
};

static void entry_free(gpointer data) {
    TabEntry *e = data;
    g_free(e->title);
    g_free(e);
}

TabState *tabstate_new(void) {
    TabState *state = g_new0(TabState, 1);
    state->tabs = g_ptr_array_new_with_free_func(entry_free);
    return state;
}

void tabstate_free(TabState *state) {
    if (state == NULL) return;
    g_ptr_array_unref(state->tabs);
    g_free(state);
}

static TabEntry *find_entry(TabState *state, int id) {
    if (state == NULL) return NULL;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (e->id == id) return e;
    }
    return NULL;
}

void tabstate_add(TabState *state, int id, const char *title, gboolean keep_awake, gint64 now_us) {
    if (state == NULL) return;
    TabEntry *existing = find_entry(state, id);
    if (existing != NULL) {
        g_free(existing->title);
        existing->title = g_strdup(title ? title : "");
        existing->keep_awake = keep_awake;
        existing->last_active_us = now_us;
        return;
    }
    TabEntry *e = g_new0(TabEntry, 1);
    e->id = id;
    e->last_active_us = now_us;
    e->keep_awake = keep_awake;
    e->title = g_strdup(title ? title : "");
    g_ptr_array_add(state->tabs, e);
}

void tabstate_remove(TabState *state, int id) {
    if (state == NULL) return;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (e->id == id) {
            g_ptr_array_remove_index(state->tabs, i);
            return;
        }
    }
}

void tabstate_activate(TabState *state, int id, gint64 now_us) {
    if (state == NULL) return;
    TabEntry *target = find_entry(state, id);
    if (target == NULL) return;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (e == target) continue;
        if (e->active) {
            e->active = FALSE;
            e->last_active_us = now_us;
        }
    }
    target->active = TRUE;
    target->last_active_us = now_us;
    target->unread = 0;
}

int tabstate_active(TabState *state) {
    if (state == NULL) return 0;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (e->active) return e->id;
    }
    return 0;
}

void tabstate_set_keep_awake(TabState *state, int id, gboolean keep_awake) {
    TabEntry *e = find_entry(state, id);
    if (e != NULL) e->keep_awake = keep_awake;
}

gboolean tabstate_keep_awake(TabState *state, int id) {
    TabEntry *e = find_entry(state, id);
    return e != NULL && e->keep_awake;
}

void tabstate_set_sleeping(TabState *state, int id, gboolean sleeping) {
    TabEntry *e = find_entry(state, id);
    if (e != NULL) e->sleeping = sleeping;
}

gboolean tabstate_sleeping(TabState *state, int id) {
    TabEntry *e = find_entry(state, id);
    return e != NULL && e->sleeping;
}

guint tabstate_loaded_count(TabState *state) {
    if (state == NULL) return 0;
    guint count = 0;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (!e->sleeping) count++;
    }
    return count;
}

int tabstate_unread(TabState *state, int id) {
    TabEntry *e = find_entry(state, id);
    return e != NULL ? e->unread : 0;
}

gboolean tabstate_note_title(TabState *state, int id, const char *title) {
    TabEntry *e = find_entry(state, id);
    if (e == NULL) return FALSE;
    const char *next = title ? title : "";
    if (next[0] == '\0') return FALSE;
    if (strcmp(e->title, next) == 0) return FALSE;
    g_free(e->title);
    e->title = g_strdup(next);
    if (e->active) {
        e->unread = 0;
        return TRUE;
    }
    if (next[0] != '\0') {
        if (e->unread < 99) e->unread++;
    }
    return TRUE;
}

void tabstate_clear_unread(TabState *state, int id) {
    TabEntry *e = find_entry(state, id);
    if (e != NULL) e->unread = 0;
}

static gint compare_idle(gconstpointer a, gconstpointer b) {
    const TabEntry *ea = *(const TabEntry *const *)a;
    const TabEntry *eb = *(const TabEntry *const *)b;
    if (ea->last_active_us < eb->last_active_us) return -1;
    if (ea->last_active_us > eb->last_active_us) return 1;
    return ea->id < eb->id ? -1 : (ea->id > eb->id ? 1 : 0);
}

GArray *tabstate_due_sleep(TabState *state, gint64 now_us, guint minutes, guint max_tabs) {
    GArray *due = g_array_new(FALSE, FALSE, sizeof(int));
    if (state == NULL) return due;

    GPtrArray *oldest = g_ptr_array_new();
    gint64 threshold = (gint64)minutes * 60 * G_USEC_PER_SEC;
    for (guint i = 0; i < state->tabs->len; i++) {
        TabEntry *e = g_ptr_array_index(state->tabs, i);
        if (e->active || e->keep_awake || e->sleeping) continue;
        gint64 idle = now_us - e->last_active_us;
        if (minutes > 0 && idle >= threshold) {
            int id = e->id;
            g_array_append_val(due, id);
        } else {
            g_ptr_array_add(oldest, e);
        }
    }

    guint loaded = tabstate_loaded_count(state);
    if (max_tabs > 0 && loaded > max_tabs) {
        g_ptr_array_sort(oldest, compare_idle);
        guint excess = loaded - max_tabs;
        for (guint i = 0; i < oldest->len && excess > 0; i++) {
            TabEntry *e = g_ptr_array_index(oldest, i);
            int id = e->id;
            g_array_append_val(due, id);
            excess--;
        }
    }
    g_ptr_array_unref(oldest);
    return due;
}
