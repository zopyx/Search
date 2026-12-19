// The shape of a browsing session: spaces, their tabs, pinned sites and the
// tabs closed last, so the next run can put them back. Plain data, no GTK, so
// it can be tested without a display. Stored as a key file in
// ~/.config/search-linux/session.ini.
#ifndef SEARCH_SESSION_H
#define SEARCH_SESSION_H

#include <glib.h>

typedef struct {
    char *url;
    char *title;
    int group;     // 0: not in a group
    int split;     // 0: not in a split view
    int split_pos; // 0-based pane position inside that split
    gboolean keep_awake; // tab / pin is never put to sleep
    char *folder;  // pins: folder name, empty for none
} SessionPage;

typedef struct {
    int id;
    char *name;
    int color;
    gboolean collapsed;
} SessionGroup;

typedef struct {
    int id;
    int count;        // panes in the split (2..4)
    double sizes[4];  // pane widths as fractions of the split's width
} SessionSplit;

typedef struct {
    char *name;
    int color;          // 0 none, 1 blue, 2 green, 3 orange, 4 red, 5 violet
    char *icon;         // optional icon/short name (Mac-compatible export field)
    char *gradient[3];  // "#RRGGBB" stops, 0 for none
    guint gradient_count;
    double gradient_angle; // CSS degrees, default 135
    gboolean gradient_grain;
    char *id;           // stable space id, names the space's own web session
    char *proxy;        // per-space proxy setting (see spaceproxy.h; NULL: browser-wide)
    GPtrArray *tabs;   // SessionPage*
    GPtrArray *groups; // SessionGroup*
    GPtrArray *splits; // SessionSplit*
    int active;
} SessionSpace;

// Size and (where the display server allows it) position of one browser
// window. One entry per window of the profile, oldest first.
typedef struct {
    int x;
    int y;
    int width;
    int height;
    gboolean has_position; // x/y are meaningful only on an X11 surface
} SessionWindow;

typedef struct {
    GPtrArray *spaces;  // SessionSpace*
    GPtrArray *pins;    // SessionPage*
    GPtrArray *closed;  // SessionPage*, most recently closed last
    GPtrArray *windows; // SessionWindow*
    int active_space;
} Session;

Session *session_new(void);
void session_free(Session *session);

guint session_space_add(Session *session, const char *name);
void session_space_set_name(Session *session, guint space, const char *name);
void session_space_set_color(Session *session, guint space, int color);
void session_space_set_icon(Session *session, guint space, const char *icon);
// Up to three "#RRGGBB" colours, CSS angle and optional grain; count 0 clears.
void session_space_set_gradient(Session *session, guint space, const char *const *colours, guint count,
                                double angle, gboolean grain);
// Stable id of a space (used for its own session data when it has a proxy).
void session_space_set_id(Session *session, guint space, const char *id);
// Per-space proxy setting: NULL/"" = browser-wide, "direct" or a proxy URI.
void session_space_set_proxy(Session *session, guint space, const char *proxy);
void session_space_add_tab(Session *session, guint space, const char *url, const char *title, int group);
void session_group_add(Session *session, guint space, int id, const char *name, int color, gboolean collapsed);
// Marks the tab added last in that space as a pane of split view `split`.
void session_tab_set_split(Session *session, guint space, int split);
// Marks the tab added last in that space with its pane position (0-based).
void session_tab_set_split_pos(Session *session, guint space, int pos);
// Marks the tab added last in that space as kept awake (never auto-slept).
void session_tab_set_keep_awake(Session *session, guint space, gboolean keep_awake);
// Remembers the pane widths of split `id` in that space.
void session_split_add(Session *session, guint space, int id, guint count, const double *sizes);
void session_set_active(Session *session, int space, int tab);
void session_pin_add(Session *session, const char *url, const char *title);
void session_pin_remove(Session *session, const char *url);
void session_pin_set_keep_awake(Session *session, const char *url, gboolean keep_awake);
void session_pin_set_folder(Session *session, const char *url, const char *folder);
void session_closed_push(Session *session, const char *url, const char *title);
// Remembers the geometry of one window of this profile (oldest window first).
guint session_window_add(Session *session, int x, int y, int width, int height, gboolean has_position);
// Clamps a window's size and position to a display area. Missing or
// non-positive sizes fall back to 1200x800; windows smaller than 400x300 grow
// to that minimum; a window larger than the area shrinks to it; and a saved
// position is moved back inside the area. A non-positive area skips the
// area-dependent checks (used when no monitor geometry is available).
void session_window_fit(SessionWindow *window, int area_x, int area_y, int area_width, int area_height);

char *session_to_text(Session *session);
Session *session_from_text(const char *text);

#endif
