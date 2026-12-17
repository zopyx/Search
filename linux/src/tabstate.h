// Tab state that lives outside the widgets: when an inactive tab was last
// looked at, whether it may be unloaded to save memory, whether it is asleep
// right now, and how many title changes happened while it was in the
// background. Plain GLib, no GTK, so the sleep/keep-awake/unread rules can be
// tested without a display.
#ifndef SEARCH_TABSTATE_H
#define SEARCH_TABSTATE_H

#include <glib.h>

typedef struct TabState TabState;

TabState *tabstate_new(void);
void tabstate_free(TabState *state);

// Adds an entry for a tab (id is the caller's opaque tab number).
void tabstate_add(TabState *state, int id, const char *title, gboolean keep_awake, gint64 now_us);
void tabstate_remove(TabState *state, int id);

// Makes `id` the one active tab: clears its unread count and starts its idle
// clock. The previously active tab starts idling at `now_us`.
void tabstate_activate(TabState *state, int id, gint64 now_us);
int tabstate_active(TabState *state);

void tabstate_set_keep_awake(TabState *state, int id, gboolean keep_awake);
gboolean tabstate_keep_awake(TabState *state, int id);

void tabstate_set_sleeping(TabState *state, int id, gboolean sleeping);
gboolean tabstate_sleeping(TabState *state, int id);
guint tabstate_loaded_count(TabState *state);

int tabstate_unread(TabState *state, int id);
// Notes a page title for a tab. A changed, non-empty title on an inactive tab
// adds one unread mark; returns TRUE when the stored title changed.
gboolean tabstate_note_title(TabState *state, int id, const char *title);
void tabstate_clear_unread(TabState *state, int id);

// Picks tabs that should be put to sleep now. A tab is chosen when it is
// inactive, not kept awake and not already asleep, and either
//   - it has been idle for at least `minutes` (0 disables the time rule), or
//   - more than `max_tabs` tabs are loaded (0 disables the count rule); the
//     oldest inactive candidates are chosen until the loaded count fits.
// Returns a GArray of int tab ids, oldest idle first; free with g_array_free().
GArray *tabstate_due_sleep(TabState *state, gint64 now_us, guint minutes, guint max_tabs);

#endif
