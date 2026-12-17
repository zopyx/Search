#include "tabstate.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static gboolean has_id(GArray *ids, int id) {
    for (guint i = 0; i < ids->len; i++) {
        if (g_array_index(ids, int, i) == id) return TRUE;
    }
    return FALSE;
}

#define NOW (1000LL * G_USEC_PER_SEC)
#define MIN_US (60LL * G_USEC_PER_SEC)

int main(void) {
    TabState *st = tabstate_new();
    tabstate_add(st, 1, "One", FALSE, NOW);
    tabstate_add(st, 2, "Two", FALSE, NOW);
    tabstate_add(st, 3, "Three", FALSE, NOW);
    EXPECT(tabstate_loaded_count(st) == 3, "three loaded tabs");

    // Nothing is due while the idle time has not passed.
    GArray *due = tabstate_due_sleep(st, NOW + 29 * MIN_US, 30, 0);
    EXPECT(due->len == 0, "no sleep before idle threshold");
    g_array_free(due, TRUE);

    // The active tab is never put to sleep; the other two are after 30 min.
    tabstate_activate(st, 1, NOW);
    due = tabstate_due_sleep(st, NOW + 30 * MIN_US, 30, 0);
    EXPECT(!has_id(due, 1), "active tab never sleeps");
    EXPECT(has_id(due, 2) && has_id(due, 3), "inactive tabs sleep after minutes");
    g_array_free(due, TRUE);

    // Keep awake prevents sleeping for that tab only.
    tabstate_set_keep_awake(st, 2, TRUE);
    EXPECT(tabstate_keep_awake(st, 2), "keep awake stored");
    due = tabstate_due_sleep(st, NOW + 31 * MIN_US, 30, 0);
    EXPECT(!has_id(due, 2), "kept-awake tab does not sleep");
    EXPECT(has_id(due, 3), "other tab still sleeps");
    g_array_free(due, TRUE);

    // Marking a tab asleep lowers the loaded count and stops it being due.
    tabstate_set_sleeping(st, 3, TRUE);
    EXPECT(tabstate_sleeping(st, 3), "tab marked asleep");
    EXPECT(tabstate_loaded_count(st) == 2, "loaded count drops when asleep");
    due = tabstate_due_sleep(st, NOW + 32 * MIN_US, 30, 0);
    EXPECT(due->len == 0, "asleep tab not selected again");
    g_array_free(due, TRUE);

    // Waking resets sleeping flag.
    tabstate_set_sleeping(st, 3, FALSE);
    EXPECT(tabstate_loaded_count(st) == 3, "loaded count rises when awake");

    // Unread badge: title changes on inactive tabs count, active does not,
    // repeated titles do not, and activating clears.
    tabstate_activate(st, 1, NOW);
    EXPECT(tabstate_note_title(st, 1, "One changed"), "active title returns changed");
    EXPECT(tabstate_unread(st, 1) == 0, "active tab never unread");
    EXPECT(tabstate_note_title(st, 2, "Two updated"), "inactive title changed");
    EXPECT(tabstate_unread(st, 2) == 1, "inactive title change counts one");
    EXPECT(!tabstate_note_title(st, 2, "Two updated"), "same title is not a change");
    EXPECT(tabstate_unread(st, 2) == 1, "same title keeps count");
    EXPECT(tabstate_note_title(st, 2, "Two again"), "second title change");
    EXPECT(tabstate_unread(st, 2) == 2, "second title change counts two");
    EXPECT(!tabstate_note_title(st, 2, ""), "empty title ignored");
    EXPECT(tabstate_unread(st, 2) == 2, "empty title does not count");
    tabstate_activate(st, 2, NOW + 1 * MIN_US);
    EXPECT(tabstate_unread(st, 2) == 0, "activation clears unread");
    EXPECT(tabstate_active(st) == 2, "active tab recorded");

    // Manual unread clear works for background tabs.
    tabstate_note_title(st, 3, "Three updated");
    EXPECT(tabstate_unread(st, 3) == 1, "third tab unread");
    tabstate_clear_unread(st, 3);
    EXPECT(tabstate_unread(st, 3) == 0, "manual clear works");

    // Many-tabs rule: with max_tabs=2 and 3 loaded, the oldest inactive tab
    // goes to sleep even below the minute threshold.
    TabState *many = tabstate_new();
    tabstate_add(many, 10, "A", FALSE, NOW);
    tabstate_add(many, 11, "B", FALSE, NOW + 1 * MIN_US);
    tabstate_add(many, 12, "C", FALSE, NOW + 2 * MIN_US);
    tabstate_activate(many, 12, NOW + 2 * MIN_US);
    due = tabstate_due_sleep(many, NOW + 3 * MIN_US, 30, 2);
    EXPECT(due->len == 1, "one tab over the limit sleeps");
    EXPECT(has_id(due, 10), "oldest inactive tab sleeps first");
    EXPECT(!has_id(due, 12), "active tab not chosen by limit");
    g_array_free(due, TRUE);
    tabstate_set_sleeping(many, 10, TRUE);
    due = tabstate_due_sleep(many, NOW + 3 * MIN_US, 30, 2);
    EXPECT(due->len == 0, "limit satisfied after one sleeps");
    g_array_free(due, TRUE);
    tabstate_free(many);

    tabstate_remove(st, 3);
    EXPECT(tabstate_loaded_count(st) == 2, "remove drops entry");
    tabstate_free(st);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("tabsleep: all passed\n");
    return 0;
}
