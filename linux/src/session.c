#include "session.h"

#include <string.h>

static void page_free(gpointer data) {
    SessionPage *p = data;
    g_free(p->url);
    g_free(p->title);
    g_free(p->folder);
    g_free(p);
}

static SessionPage *page_new(const char *url, const char *title) {
    SessionPage *p = g_new0(SessionPage, 1);
    p->url = g_strdup(url);
    p->title = g_strdup(title ? title : "");
    p->folder = g_strdup("");
    return p;
}

static void group_free(gpointer data) {
    SessionGroup *g = data;
    g_free(g->name);
    g_free(g);
}

static void split_free(gpointer data) {
    g_free(data);
}

static void window_free(gpointer data) {
    g_free(data);
}

static void space_free(gpointer data) {
    SessionSpace *s = data;
    g_free(s->name);
    g_free(s->icon);
    for (guint i = 0; i < 3; i++) g_free(s->gradient[i]);
    g_free(s->id);
    g_free(s->proxy);
    g_ptr_array_unref(s->tabs);
    g_ptr_array_unref(s->groups);
    g_ptr_array_unref(s->splits);
    g_free(s);
}

Session *session_new(void) {
    Session *s = g_new0(Session, 1);
    s->spaces = g_ptr_array_new_with_free_func(space_free);
    s->pins = g_ptr_array_new_with_free_func(page_free);
    s->closed = g_ptr_array_new_with_free_func(page_free);
    s->windows = g_ptr_array_new_with_free_func(window_free);
    return s;
}

void session_free(Session *session) {
    if (session == NULL) return;
    g_ptr_array_unref(session->spaces);
    g_ptr_array_unref(session->pins);
    g_ptr_array_unref(session->closed);
    g_ptr_array_unref(session->windows);
    g_free(session);
}

guint session_space_add(Session *session, const char *name) {
    SessionSpace *space = g_new0(SessionSpace, 1);
    space->name = g_strdup(name);
    space->gradient_angle = 135.0;
    space->tabs = g_ptr_array_new_with_free_func(page_free);
    space->groups = g_ptr_array_new_with_free_func(group_free);
    space->splits = g_ptr_array_new_with_free_func(split_free);
    g_ptr_array_add(session->spaces, space);
    return session->spaces->len - 1;
}

void session_tab_set_split(Session *session, guint space, int split) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    if (s->tabs->len == 0) return;
    SessionPage *p = g_ptr_array_index(s->tabs, s->tabs->len - 1);
    p->split = split;
}

void session_tab_set_split_pos(Session *session, guint space, int pos) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    if (s->tabs->len == 0) return;
    SessionPage *p = g_ptr_array_index(s->tabs, s->tabs->len - 1);
    p->split_pos = pos > 0 ? pos : 0;
}

void session_tab_set_keep_awake(Session *session, guint space, gboolean keep_awake) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    if (s->tabs->len == 0) return;
    SessionPage *p = g_ptr_array_index(s->tabs, s->tabs->len - 1);
    p->keep_awake = keep_awake;
}

void session_split_add(Session *session, guint space, int id, guint count, const double *sizes) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    SessionSplit *sp = g_new0(SessionSplit, 1);
    sp->id = id;
    if (count > 4) count = 4;
    sp->count = (int)count;
    for (guint i = 0; i < count; i++) sp->sizes[i] = sizes ? sizes[i] : 0.0;
    g_ptr_array_add(s->splits, sp);
}

void session_group_add(Session *session, guint space, int id, const char *name, int color, gboolean collapsed) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    SessionGroup *g = g_new0(SessionGroup, 1);
    g->id = id;
    g->name = g_strdup(name ? name : "Group");
    g->color = color;
    g->collapsed = collapsed;
    g_ptr_array_add(s->groups, g);
}

void session_space_set_name(Session *session, guint space, const char *name) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    g_free(s->name);
    s->name = g_strdup(name);
}

void session_space_set_color(Session *session, guint space, int color) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    s->color = color;
}

void session_space_set_icon(Session *session, guint space, const char *icon) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    g_free(s->icon);
    s->icon = g_strdup(icon && icon[0] ? icon : NULL);
}

void session_space_set_gradient(Session *session, guint space, const char *const *colours, guint count,
                                double angle, gboolean grain) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    for (guint i = 0; i < 3; i++) {
        g_free(s->gradient[i]);
        s->gradient[i] = NULL;
    }
    if (count > 3) count = 3;
    s->gradient_count = count;
    s->gradient_angle = angle;
    s->gradient_grain = grain;
    for (guint i = 0; i < count; i++) {
        if (colours != NULL && colours[i] != NULL && colours[i][0]) s->gradient[i] = g_strdup(colours[i]);
        else s->gradient_count--;
    }
}

void session_space_set_id(Session *session, guint space, const char *id) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    g_free(s->id);
    s->id = id != NULL && id[0] != '\0' ? g_strdup(id) : NULL;
}

void session_space_set_proxy(Session *session, guint space, const char *proxy) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    g_free(s->proxy);
    s->proxy = proxy != NULL && proxy[0] != '\0' ? g_strdup(proxy) : NULL;
}

void session_space_add_tab(Session *session, guint space, const char *url, const char *title, int group) {
    if (space >= session->spaces->len) return;
    SessionSpace *s = g_ptr_array_index(session->spaces, space);
    SessionPage *p = page_new(url ? url : "", title);
    p->group = group;
    g_ptr_array_add(s->tabs, p);
}

void session_set_active(Session *session, int space, int tab) {
    if (space >= 0 && (guint)space < session->spaces->len) {
        session->active_space = space;
        SessionSpace *s = g_ptr_array_index(session->spaces, (guint)space);
        s->active = tab;
    }
}

void session_pin_add(Session *session, const char *url, const char *title) {
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        if (strcmp(p->url, url) == 0) {
            g_free(p->title);
            p->title = g_strdup(title ? title : "");
            return;
        }
    }
    g_ptr_array_add(session->pins, page_new(url, title));
}

void session_pin_remove(Session *session, const char *url) {
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        if (strcmp(p->url, url) == 0) {
            g_ptr_array_remove_index(session->pins, i);
            return;
        }
    }
}

void session_pin_set_keep_awake(Session *session, const char *url, gboolean keep_awake) {
    if (url == NULL) return;
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        if (strcmp(p->url, url) == 0) {
            p->keep_awake = keep_awake;
            return;
        }
    }
}

void session_pin_set_folder(Session *session, const char *url, const char *folder) {
    if (url == NULL) return;
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        if (strcmp(p->url, url) == 0) {
            g_free(p->folder);
            p->folder = g_strdup(folder ? folder : "");
            return;
        }
    }
}

void session_closed_push(Session *session, const char *url, const char *title) {
    if (url == NULL || url[0] == '\0') return;
    g_ptr_array_add(session->closed, page_new(url, title));
    if (session->closed->len > 20) g_ptr_array_remove_index(session->closed, 0);
}

guint session_window_add(Session *session, int x, int y, int width, int height, gboolean has_position) {
    SessionWindow *w = g_new0(SessionWindow, 1);
    w->x = x;
    w->y = y;
    w->width = width;
    w->height = height;
    w->has_position = has_position;
    g_ptr_array_add(session->windows, w);
    return session->windows->len - 1;
}

void session_window_fit(SessionWindow *window, int area_x, int area_y, int area_width, int area_height) {
    if (window == NULL) return;
    const int default_width = 1200;
    const int default_height = 800;
    const int min_width = 400;
    const int min_height = 300;
    if (window->width <= 0) window->width = default_width;
    if (window->height <= 0) window->height = default_height;
    if (window->width < min_width) window->width = min_width;
    if (window->height < min_height) window->height = min_height;
    if (area_width <= 0 || area_height <= 0) return;
    if (window->width > area_width) window->width = area_width;
    if (window->height > area_height) window->height = area_height;
    // Also turn a too-small area into a sane window: never larger than the
    // area, even when the area is below the normal minimum.
    if (window->width < 1) window->width = 1;
    if (window->height < 1) window->height = 1;
    if (!window->has_position) return;
    gint64 ax = area_x;
    gint64 ay = area_y;
    gint64 aw = area_width;
    gint64 ah = area_height;
    gint64 x = window->x;
    gint64 y = window->y;
    if (x < ax) x = ax;
    if (y < ay) y = ay;
    if (x + window->width > ax + aw) x = ax + aw - window->width;
    if (y + window->height > ay + ah) y = ay + ah - window->height;
    if (x < ax) x = ax;
    if (y < ay) y = ay;
    window->x = (int)x;
    window->y = (int)y;
}

char *session_to_text(Session *session) {
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "session", "active-space", session->active_space);
    g_key_file_set_integer(file, "session", "space-count", (gint)session->spaces->len);
    g_key_file_set_integer(file, "session", "pin-count", (gint)session->pins->len);
    g_key_file_set_integer(file, "session", "closed-count", (gint)session->closed->len);
    g_key_file_set_integer(file, "session", "window-count", (gint)session->windows->len);

    for (guint i = 0; i < session->windows->len; i++) {
        SessionWindow *w = g_ptr_array_index(session->windows, i);
        char *group = g_strdup_printf("window%u", i);
        g_key_file_set_integer(file, group, "width", w->width);
        g_key_file_set_integer(file, group, "height", w->height);
        if (w->has_position) {
            g_key_file_set_integer(file, group, "x", w->x);
            g_key_file_set_integer(file, group, "y", w->y);
        }
        g_free(group);
    }

    for (guint i = 0; i < session->spaces->len; i++) {
        SessionSpace *s = g_ptr_array_index(session->spaces, i);
        char *group = g_strdup_printf("space%u", i);
        g_key_file_set_string(file, group, "name", s->name ? s->name : "");
        g_key_file_set_integer(file, group, "color", s->color);
        if (s->icon != NULL) g_key_file_set_string(file, group, "icon", s->icon);
        if (s->id != NULL && s->id[0] != '\0') g_key_file_set_string(file, group, "id", s->id);
        if (s->proxy != NULL && s->proxy[0] != '\0') g_key_file_set_string(file, group, "proxy", s->proxy);
        if (s->gradient_count > 0) {
            g_key_file_set_integer(file, group, "gradient-count", (gint)s->gradient_count);
            g_key_file_set_double(file, group, "gradient-angle", s->gradient_angle);
            g_key_file_set_boolean(file, group, "gradient-grain", s->gradient_grain);
            for (guint k = 0; k < s->gradient_count && k < 3; k++) {
                char key[16];
                g_snprintf(key, sizeof key, "gradient%d", k);
                g_key_file_set_string(file, group, key, s->gradient[k] ? s->gradient[k] : "");
            }
        }
        g_key_file_set_integer(file, group, "active", s->active);
        g_key_file_set_integer(file, group, "tab-count", (gint)s->tabs->len);
        g_key_file_set_integer(file, group, "group-count", (gint)s->groups->len);
        g_key_file_set_integer(file, group, "split-count", (gint)s->splits->len);
        g_free(group);
        for (guint j = 0; j < s->tabs->len; j++) {
            SessionPage *p = g_ptr_array_index(s->tabs, j);
            char *tab = g_strdup_printf("space%u-tab%u", i, j);
            g_key_file_set_string(file, tab, "url", p->url);
            g_key_file_set_string(file, tab, "title", p->title);
            g_key_file_set_integer(file, tab, "group", p->group);
            g_key_file_set_integer(file, tab, "split", p->split);
            g_key_file_set_integer(file, tab, "split-pos", p->split_pos);
            g_key_file_set_boolean(file, tab, "keep-awake", p->keep_awake);
            g_free(tab);
        }
        for (guint j = 0; j < s->splits->len; j++) {
            SessionSplit *sp = g_ptr_array_index(s->splits, j);
            char *spl = g_strdup_printf("space%u-split%u", i, j);
            g_key_file_set_integer(file, spl, "id", sp->id);
            g_key_file_set_integer(file, spl, "count", sp->count);
            for (int k = 0; k < sp->count && k < 4; k++) {
                char key[16];
                g_snprintf(key, sizeof key, "size%d", k);
                g_key_file_set_double(file, spl, key, sp->sizes[k]);
            }
            g_free(spl);
        }
        for (guint j = 0; j < s->groups->len; j++) {
            SessionGroup *g = g_ptr_array_index(s->groups, j);
            char *grp = g_strdup_printf("space%u-group%u", i, j);
            g_key_file_set_integer(file, grp, "id", g->id);
            g_key_file_set_string(file, grp, "name", g->name);
            g_key_file_set_integer(file, grp, "color", g->color);
            g_key_file_set_boolean(file, grp, "collapsed", g->collapsed);
            g_free(grp);
        }
    }
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        char *group = g_strdup_printf("pin%u", i);
        g_key_file_set_string(file, group, "url", p->url);
        g_key_file_set_string(file, group, "title", p->title);
        g_key_file_set_boolean(file, group, "keep-awake", p->keep_awake);
        g_key_file_set_string(file, group, "folder", p->folder ? p->folder : "");
        g_free(group);
    }
    for (guint i = 0; i < session->closed->len; i++) {
        SessionPage *p = g_ptr_array_index(session->closed, i);
        char *group = g_strdup_printf("closed%u", i);
        g_key_file_set_string(file, group, "url", p->url);
        g_key_file_set_string(file, group, "title", p->title);
        g_free(group);
    }
    char *text = g_key_file_to_data(file, NULL, NULL);
    g_key_file_free(file);
    return text;
}

Session *session_from_text(const char *text) {
    Session *session = session_new();
    if (text == NULL) return session;
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_data(file, text, -1, G_KEY_FILE_NONE, NULL)) {
        g_key_file_free(file);
        return session;
    }
    gint space_count = g_key_file_get_integer(file, "session", "space-count", NULL);
    if (space_count < 0) space_count = 0;
    for (gint i = 0; i < space_count; i++) {
        char *group = g_strdup_printf("space%d", i);
        char *name = g_key_file_get_string(file, group, "name", NULL);
        guint at = session_space_add(session, name && name[0] ? name : "Space");
        g_free(name);
        gint color = g_key_file_get_integer(file, group, "color", NULL);
        if (color != 0) session_space_set_color(session, at, color);
        char *icon = g_key_file_get_string(file, group, "icon", NULL);
        if (icon != NULL && icon[0]) session_space_set_icon(session, at, icon);
        g_free(icon);
        char *space_id = g_key_file_get_string(file, group, "id", NULL);
        if (space_id != NULL && space_id[0]) session_space_set_id(session, at, space_id);
        g_free(space_id);
        char *space_proxy = g_key_file_get_string(file, group, "proxy", NULL);
        if (space_proxy != NULL && space_proxy[0]) session_space_set_proxy(session, at, space_proxy);
        g_free(space_proxy);
        gint gradient_count = g_key_file_get_integer(file, group, "gradient-count", NULL);
        if (gradient_count > 0) {
            if (gradient_count > 3) gradient_count = 3;
            char *colours[3] = {0};
            gint got = 0;
            for (gint k = 0; k < gradient_count; k++) {
                char key[16];
                g_snprintf(key, sizeof key, "gradient%d", k);
                char *c = g_key_file_get_string(file, group, key, NULL);
                if (c != NULL && c[0]) colours[got++] = c;
                else g_free(c);
            }
            double angle = g_key_file_get_double(file, group, "gradient-angle", NULL);
            if (angle <= 0.0) angle = 135.0;
            gboolean grain = g_key_file_get_boolean(file, group, "gradient-grain", NULL);
            if (got >= 2) session_space_set_gradient(session, at, (const char *const *)colours, (guint)got,
                                                     angle, grain);
            for (gint k = 0; k < got; k++) g_free(colours[k]);
        }
        gint tab_count = g_key_file_get_integer(file, group, "tab-count", NULL);
        if (tab_count < 0) tab_count = 0;
        for (gint j = 0; j < tab_count; j++) {
            char *tab = g_strdup_printf("space%d-tab%d", i, j);
            char *url = g_key_file_get_string(file, tab, "url", NULL);
            char *title = g_key_file_get_string(file, tab, "title", NULL);
            gint tab_group = g_key_file_get_integer(file, tab, "group", NULL);
            gint tab_split = g_key_file_get_integer(file, tab, "split", NULL);
            gint tab_split_pos = g_key_file_get_integer(file, tab, "split-pos", NULL);
            gboolean tab_keep_awake = g_key_file_get_boolean(file, tab, "keep-awake", NULL);
            if (url && url[0]) {
                session_space_add_tab(session, at, url, title, tab_group);
                if (tab_split > 0) {
                    session_tab_set_split(session, at, tab_split);
                    session_tab_set_split_pos(session, at, tab_split_pos);
                }
                if (tab_keep_awake) session_tab_set_keep_awake(session, at, TRUE);
            }
            g_free(url);
            g_free(title);
            g_free(tab);
        }
        gint group_count = g_key_file_get_integer(file, group, "group-count", NULL);
        if (group_count < 0) group_count = 0;
        for (gint j = 0; j < group_count; j++) {
            char *grp = g_strdup_printf("space%d-group%d", i, j);
            gint id = g_key_file_get_integer(file, grp, "id", NULL);
            char *name = g_key_file_get_string(file, grp, "name", NULL);
            gint color = g_key_file_get_integer(file, grp, "color", NULL);
            gboolean collapsed = g_key_file_get_boolean(file, grp, "collapsed", NULL);
            session_group_add(session, at, id, name && name[0] ? name : "Group", color, collapsed);
            g_free(name);
            g_free(grp);
        }
        gint split_count = g_key_file_get_integer(file, group, "split-count", NULL);
        if (split_count < 0) split_count = 0;
        for (gint j = 0; j < split_count; j++) {
            char *spl = g_strdup_printf("space%d-split%d", i, j);
            gint id = g_key_file_get_integer(file, spl, "id", NULL);
            gint count = g_key_file_get_integer(file, spl, "count", NULL);
            if (count < 2) count = 2;
            if (count > 4) count = 4;
            double sizes[4] = {0};
            for (gint k = 0; k < count; k++) {
                char key[16];
                g_snprintf(key, sizeof key, "size%d", k);
                sizes[k] = g_key_file_get_double(file, spl, key, NULL);
            }
            if (id > 0) session_split_add(session, at, id, (guint)count, sizes);
            g_free(spl);
        }
        gint active = g_key_file_get_integer(file, group, "active", NULL);
        SessionSpace *s = g_ptr_array_index(session->spaces, at);
        s->active = active;
        g_free(group);
    }
    gint pins = g_key_file_get_integer(file, "session", "pin-count", NULL);
    for (gint i = 0; i < pins; i++) {
        char *group = g_strdup_printf("pin%d", i);
        char *url = g_key_file_get_string(file, group, "url", NULL);
        char *title = g_key_file_get_string(file, group, "title", NULL);
        gboolean keep_awake = g_key_file_get_boolean(file, group, "keep-awake", NULL);
        char *folder = g_key_file_get_string(file, group, "folder", NULL);
        if (url && url[0]) {
            session_pin_add(session, url, title);
            if (keep_awake) session_pin_set_keep_awake(session, url, TRUE);
            if (folder && folder[0]) session_pin_set_folder(session, url, folder);
        }
        g_free(url);
        g_free(title);
        g_free(folder);
        g_free(group);
    }
    gint closed = g_key_file_get_integer(file, "session", "closed-count", NULL);
    for (gint i = 0; i < closed; i++) {
        char *group = g_strdup_printf("closed%d", i);
        char *url = g_key_file_get_string(file, group, "url", NULL);
        char *title = g_key_file_get_string(file, group, "title", NULL);
        session_closed_push(session, url, title);
        g_free(url);
        g_free(title);
        g_free(group);
    }
    gint window_count = g_key_file_get_integer(file, "session", "window-count", NULL);
    if (window_count < 0) window_count = 0;
    for (gint i = 0; i < window_count; i++) {
        char *group = g_strdup_printf("window%d", i);
        gint width = g_key_file_get_integer(file, group, "width", NULL);
        gint height = g_key_file_get_integer(file, group, "height", NULL);
        gboolean has_position = g_key_file_has_key(file, group, "x", NULL) &&
                                g_key_file_has_key(file, group, "y", NULL);
        gint x = has_position ? g_key_file_get_integer(file, group, "x", NULL) : 0;
        gint y = has_position ? g_key_file_get_integer(file, group, "y", NULL) : 0;
        session_window_add(session, x, y, width, height, has_position);
        g_free(group);
    }
    gint active_space = g_key_file_get_integer(file, "session", "active-space", NULL);
    session->active_space = active_space;
    g_key_file_free(file);
    return session;
}
