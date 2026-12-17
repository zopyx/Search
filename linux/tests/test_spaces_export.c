#include "spaces_export.h"

#include <glib/gstdio.h>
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

static const char *grad_a[] = {"#ff5f6d", "#ffc371"};

int main(void) {
    Session *s = session_new();
    guint work = session_space_add(s, "Work");
    session_space_set_color(s, work, 4);
    session_space_set_icon(s, work, "briefcase");
    session_space_set_gradient(s, work, grad_a, 2, 90.0, TRUE);
    session_group_add(s, work, 3, "News", 0, FALSE);
    session_space_add_tab(s, work, "https://example.com/a?x=1&y=2", "Example \"A\"", 3);
    session_space_add_tab(s, work, "https://example.org/b", "Plain", 0);
    guint home = session_space_add(s, "Personal");
    session_space_set_color(s, home, 2);
    session_space_add_tab(s, home, "https://home.example/", "Home", 0);
    session_pin_add(s, "https://pinned.example/", "Pinned");
    session_pin_add(s, "https://other.example/", "Other");

    char *json = spaces_export_json(s, "Office", "2026-12-17T12:00:00Z");
    EXPECT(json != NULL, "export produced JSON");
    EXPECT(strstr(json, "\"format\": \"search-spaces\"") != NULL, "format marker");
    EXPECT(strstr(json, "\"version\": 1") != NULL, "version marker");
    EXPECT(strstr(json, "\"exported\": \"2026-12-17T12:00:00Z\"") != NULL, "exported time");
    EXPECT(strstr(json, "\"name\": \"Office\"") != NULL, "profile name");
    EXPECT(strstr(json, "\"colour\": 4") != NULL, "space colour");
    EXPECT(strstr(json, "\"gradient\"") != NULL, "gradient object");
    EXPECT(strstr(json, "\"#ff5f6d\"") != NULL, "gradient colour");
    EXPECT(strstr(json, "\"angle\": 90") != NULL, "gradient angle");
    EXPECT(strstr(json, "\"grain\": true") != NULL, "gradient grain");
    EXPECT(strstr(json, "Example \\\"A\\\"") != NULL, "title escaping");

    char *pname = NULL;
    GError *error = NULL;
    Session *back = spaces_import_json(json, &pname, &error);
    EXPECT(back != NULL && error == NULL, "import parses exported JSON");
    EXPECT(g_strcmp0(pname, "Office") == 0, "profile name roundtrip");
    if (back != NULL) {
        EXPECT(back->spaces->len == 2, "two spaces roundtrip");
        SessionSpace *w = g_ptr_array_index(back->spaces, 0);
        SessionSpace *h = g_ptr_array_index(back->spaces, 1);
        EXPECT(strcmp(w->name, "Work") == 0, "space name roundtrip");
        EXPECT(w->color == 4, "space color roundtrip");
        EXPECT(g_strcmp0(w->icon, "briefcase") == 0, "space icon roundtrip");
        EXPECT(w->gradient_count == 2, "gradient count roundtrip");
        EXPECT(g_strcmp0(w->gradient[0], "#ff5f6d") == 0, "gradient start roundtrip");
        EXPECT(g_strcmp0(w->gradient[1], "#ffc371") == 0, "gradient end roundtrip");
        EXPECT(fabs(w->gradient_angle - 90.0) < 0.001, "gradient angle roundtrip");
        EXPECT(w->gradient_grain == TRUE, "gradient grain roundtrip");
        EXPECT(w->groups->len == 1, "group count roundtrip");
        SessionGroup *g = g_ptr_array_index(w->groups, 0);
        EXPECT(g->id == 3 && strcmp(g->name, "News") == 0, "group roundtrip");
        EXPECT(w->tabs->len == 2, "tabs roundtrip");
        SessionPage *t0 = g_ptr_array_index(w->tabs, 0);
        EXPECT(strcmp(t0->url, "https://example.com/a?x=1&y=2") == 0, "tab url roundtrip");
        EXPECT(strcmp(t0->title, "Example \"A\"") == 0, "tab title escaped roundtrip");
        EXPECT(t0->group == 3, "tab group reference roundtrip");
        EXPECT(((SessionPage *)g_ptr_array_index(w->tabs, 1))->group == 0, "ungrouped tab roundtrip");
        EXPECT(strcmp(h->name, "Personal") == 0, "second space roundtrip");
        EXPECT(h->color == 2, "second space color roundtrip");
        EXPECT(h->gradient_count == 0, "no gradient roundtrip");
        EXPECT(back->pins->len == 2, "pins roundtrip");
        EXPECT(strcmp(((SessionPage *)g_ptr_array_index(back->pins, 0))->url,
                      "https://pinned.example/") == 0, "first pin roundtrip");
        session_free(back);
    }
    g_free(pname);
    g_free(json);

    // File write and read.
    char *dir = g_dir_make_tmp("search-spaces-XXXXXX", NULL);
    char *path = g_build_filename(dir, "spaces.json", NULL);
    error = NULL;
    EXPECT(spaces_export_write_file(s, "Office", path, &error), "export file written");
    if (error) {
        fprintf(stderr, "  export error: %s\n", error->message);
        g_error_free(error);
    }
    char *read_name = NULL;
    error = NULL;
    Session *from_file = spaces_import_file(path, &read_name, &error);
    EXPECT(from_file != NULL, "import file read");
    EXPECT(g_strcmp0(read_name, "Office") == 0, "file profile name");
    if (from_file != NULL) {
        EXPECT(from_file->spaces->len == 2, "file spaces");
        session_free(from_file);
    }
    if (error) {
        fprintf(stderr, "  import error: %s\n", error->message);
        g_error_free(error);
    }
    g_free(read_name);
    g_free(path);
    g_free(dir);

    // Bad files fail cleanly.
    error = NULL;
    Session *bad = spaces_import_json("{ not json", NULL, &error);
    EXPECT(bad == NULL && error != NULL, "malformed JSON rejected");
    if (error) g_error_free(error);
    error = NULL;
    Session *other = spaces_import_json("{\"format\":\"something-else\",\"profiles\":[]}", NULL, &error);
    EXPECT(other == NULL && error != NULL, "wrong format rejected");
    if (error) g_error_free(error);

    session_free(s);
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("spaces_export: all passed\n");
    return 0;
}
