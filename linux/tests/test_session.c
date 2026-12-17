#include "session.h"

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

int main(void) {
    Session *s = session_new();
    guint work = session_space_add(s, "Work");
    guint home = session_space_add(s, "Personal");
    EXPECT(work == 0 && home == 1, "space indices");

    session_group_add(s, work, 1, "News", 2, TRUE);
    session_space_add_tab(s, work, "https://www.heise.de/", "heise online", 1);
    session_space_add_tab(s, work, "https://www.spiegel.de/", "DER SPIEGEL", 0);
    session_space_add_tab(s, home, "https://example.com/", "Example Domain", 0);
    session_set_active(s, (int)work, 1);
    session_pin_add(s, "https://www.onkopedia.com/de", "Onkopedia");
    session_pin_add(s, "https://www.onkopedia.com/de", "Onkopedia");
    session_closed_push(s, "https://www.google.com/", "Google");

    char *text = session_to_text(s);
    session_free(s);

    Session *back = session_from_text(text);
    g_free(text);
    EXPECT(back->spaces->len == 2, "two spaces");
    SessionSpace *w = g_ptr_array_index(back->spaces, 0);
    SessionSpace *h = g_ptr_array_index(back->spaces, 1);
    EXPECT(strcmp(w->name, "Work") == 0, "space name kept");
    EXPECT(strcmp(h->name, "Personal") == 0, "second space name kept");
    EXPECT(w->tabs->len == 2, "two tabs in work");
    EXPECT(h->tabs->len == 1, "one tab in personal");
    EXPECT(strcmp(((SessionPage *)g_ptr_array_index(w->tabs, 1))->url, "https://www.spiegel.de/") == 0, "url kept");
    EXPECT(strcmp(((SessionPage *)g_ptr_array_index(w->tabs, 1))->title, "DER SPIEGEL") == 0, "title kept");
    EXPECT(w->groups->len == 1, "one group in work");
    SessionGroup *g = g_ptr_array_index(w->groups, 0);
    EXPECT(g->id == 1, "group id kept");
    EXPECT(strcmp(g->name, "News") == 0, "group name kept");
    EXPECT(g->color == 2, "group color kept");
    EXPECT(g->collapsed == TRUE, "group collapsed kept");
    EXPECT(h->groups->len == 0, "no groups in personal");
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 0))->group == 1, "tab group id kept");
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 1))->group == 0, "ungrouped tab kept");
    EXPECT(back->active_space == 0, "active space kept");
    EXPECT(w->active == 1, "active tab kept");
    EXPECT(back->pins->len == 1, "pins deduplicated");
    EXPECT(back->closed->len == 1, "closed kept");

    session_pin_remove(back, "https://www.onkopedia.com/de");
    EXPECT(back->pins->len == 0, "pin removed");
    session_free(back);

    // Bad input gives an empty session, not a crash.
    Session *empty = session_from_text("not a key file");
    EXPECT(empty->spaces->len == 0, "bad text is empty");
    session_free(empty);
    Session *null = session_from_text(NULL);
    EXPECT(null->spaces->len == 0, "null text is empty");
    session_free(null);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("session: all passed\n");
    return 0;
}
