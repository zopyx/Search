#include "session.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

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
    session_space_set_color(s, work, 4);
    session_space_set_icon(s, work, "briefcase");
    session_space_set_id(s, work, "space-work-id");
    session_space_set_proxy(s, work, "socks5://127.0.0.1:1080");
    const char *grad[2] = {"#ff0000", "#00ff00"};
    session_space_set_gradient(s, work, grad, 2, 90.0, TRUE);
    session_space_add_tab(s, work, "https://www.heise.de/", "heise online", 1);
    session_space_add_tab(s, work, "https://www.spiegel.de/", "DER SPIEGEL", 0);
    session_tab_set_keep_awake(s, work, TRUE);
    session_tab_set_split(s, work, 7);
    session_tab_set_split_pos(s, work, 1);
    double split_sizes[4] = { 0.35, 0.65, 0.0, 0.0 };
    session_split_add(s, work, 7, 2, split_sizes);
    session_space_add_tab(s, home, "https://example.com/", "Example Domain", 0);
    session_set_active(s, (int)work, 1);
    session_pin_add(s, "https://www.onkopedia.com/de", "Onkopedia");
    session_pin_add(s, "https://www.onkopedia.com/de", "Onkopedia");
    session_pin_set_keep_awake(s, "https://www.onkopedia.com/de", TRUE);
    session_pin_set_folder(s, "https://www.onkopedia.com/de", "Medical");
    session_pin_add(s, "https://news.ycombinator.com/", "Hacker News");
    session_closed_push(s, "https://www.google.com/", "Google");
    session_window_add(s, 120, 80, 900, 640, TRUE);
    session_window_add(s, 0, 0, 700, 500, FALSE);

    char *text = session_to_text(s);
    session_free(s);

    Session *back = session_from_text(text);
    g_free(text);
    EXPECT(back->spaces->len == 2, "two spaces");
    SessionSpace *w = g_ptr_array_index(back->spaces, 0);
    SessionSpace *h = g_ptr_array_index(back->spaces, 1);
    EXPECT(strcmp(w->name, "Work") == 0, "space name kept");
    EXPECT(w->color == 4, "space color kept");
    EXPECT(g_strcmp0(w->icon, "briefcase") == 0, "space icon kept");
    EXPECT(w->gradient_count == 2, "space gradient count kept");
    EXPECT(g_strcmp0(w->gradient[0], "#ff0000") == 0, "space gradient start kept");
    EXPECT(g_strcmp0(w->gradient[1], "#00ff00") == 0, "space gradient end kept");
    EXPECT(w->gradient_angle == 90.0, "space gradient angle kept");
    EXPECT(w->gradient_grain == TRUE, "space gradient grain kept");
    EXPECT(g_strcmp0(w->id, "space-work-id") == 0, "space id kept");
    EXPECT(g_strcmp0(w->proxy, "socks5://127.0.0.1:1080") == 0, "space proxy kept");
    EXPECT(h->id == NULL, "space without id stays NULL");
    EXPECT(h->proxy == NULL, "space without proxy stays NULL");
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
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 1))->split == 7, "tab split id kept");
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 1))->split_pos == 1, "tab split position kept");
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 1))->keep_awake == TRUE, "tab keep awake kept");
    EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 0))->keep_awake == FALSE, "tab sleep default kept");
    EXPECT(w->splits->len == 1, "one split in work");
    SessionSplit *split = g_ptr_array_index(w->splits, 0);
    EXPECT(split->id == 7, "split id kept");
    EXPECT(split->count == 2, "split pane count kept");
    EXPECT(fabs(split->sizes[0] - 0.35) < 0.0001, "first pane size kept");
    EXPECT(fabs(split->sizes[1] - 0.65) < 0.0001, "second pane size kept");
    EXPECT(h->splits->len == 0, "no splits in personal");
    EXPECT(back->active_space == 0, "active space kept");
    EXPECT(w->active == 1, "active tab kept");
    EXPECT(back->pins->len == 2, "pins deduplicated");
    SessionPage *pin0 = g_ptr_array_index(back->pins, 0);
    SessionPage *pin1 = g_ptr_array_index(back->pins, 1);
    EXPECT(pin0->keep_awake == TRUE, "pin keep awake kept");
    EXPECT(strcmp(pin0->folder, "Medical") == 0, "pin folder kept");
    EXPECT(pin1->keep_awake == FALSE, "pin sleep default kept");
    EXPECT(pin1->folder != NULL && pin1->folder[0] == '\0', "pin folder empty default");
    EXPECT(back->closed->len == 1, "closed kept");
    EXPECT(back->windows->len == 2, "two windows kept");
    SessionWindow *win0 = g_ptr_array_index(back->windows, 0);
    SessionWindow *win1 = g_ptr_array_index(back->windows, 1);
    EXPECT(win0->has_position == TRUE, "window position flag kept");
    EXPECT(win0->x == 120 && win0->y == 80, "window position kept");
    EXPECT(win0->width == 900 && win0->height == 640, "window size kept");
    EXPECT(win1->has_position == FALSE, "window without position flag kept");
    EXPECT(win1->width == 700 && win1->height == 500, "second window size kept");

    // Clamping and fallbacks: saved geometry may point off-screen or be
    // smaller/larger than the display.
    SessionWindow fit = { -50, -40, 300, 200, TRUE };
    session_window_fit(&fit, 0, 0, 1400, 900);
    EXPECT(fit.width == 400 && fit.height == 300, "tiny window grows to minimum");
    EXPECT(fit.x == 0 && fit.y == 0, "negative position clamps to area origin");
    fit = (SessionWindow){ 5000, 4000, 5000, 4000, TRUE };
    session_window_fit(&fit, 0, 0, 1400, 900);
    EXPECT(fit.width == 1400 && fit.height == 900, "oversized window shrinks to area");
    EXPECT(fit.x == 0 && fit.y == 0, "far off-screen position clamps inside");
    fit = (SessionWindow){ 1300, 850, 600, 500, TRUE };
    session_window_fit(&fit, 0, 0, 1400, 900);
    EXPECT(fit.x == 800 && fit.y == 400, "partly off-screen window moves inside");
    fit = (SessionWindow){ -20, -10, 800, 600, TRUE };
    session_window_fit(&fit, 100, 50, 1000, 700);
    EXPECT(fit.x == 100 && fit.y == 50, "monitor origin offsets respected");
    fit = (SessionWindow){ 0, 0, 0, 0, FALSE };
    session_window_fit(&fit, 0, 0, 1400, 900);
    EXPECT(fit.width == 1200 && fit.height == 800, "missing size falls back to default");
    fit = (SessionWindow){ -100, -100, 50, 40, FALSE };
    session_window_fit(&fit, 0, 0, 1400, 900);
    EXPECT(fit.width == 400 && fit.height == 300, "tiny window grows even without position");

    session_pin_remove(back, "https://www.onkopedia.com/de");
    EXPECT(back->pins->len == 1, "pin removed");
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
