#include "reading.h"

#include <glib/gstdio.h>
#include <math.h>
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
    // Find indicator: 0/N, next/prev wrap, reset on a new query.
    FindState fs;
    find_state_reset(&fs);
    char *label = find_state_label(&fs);
    EXPECT(g_strcmp0(label, "None") == 0, "empty find label");
    g_free(label);
    EXPECT(fabs(find_state_fraction(&fs)) < 0.001, "empty fraction is 0");

    find_state_begin_search(&fs);
    find_state_set_total(&fs, 5);
    label = find_state_label(&fs);
    EXPECT(g_strcmp0(label, "1 / 5") == 0, "first match after search");
    g_free(label);
    find_state_next(&fs);
    EXPECT(fs.current == 2, "next goes to 2");
    find_state_next(&fs);
    find_state_next(&fs);
    find_state_next(&fs);
    EXPECT(fs.current == 5, "fifth match");
    find_state_next(&fs);
    EXPECT(fs.current == 1, "next wraps to 1");
    find_state_prev(&fs);
    EXPECT(fs.current == 5, "previous wraps to total");
    find_state_prev(&fs);
    EXPECT(fs.current == 4, "previous goes back");
    EXPECT(fabs(find_state_fraction(&fs) - 0.8) < 0.001, "fraction 4/5");
    find_state_set_total(&fs, 2);
    EXPECT(fs.current == 1, "count shrink keeps current in range");
    find_state_set_total(&fs, 0);
    label = find_state_label(&fs);
    EXPECT(g_strcmp0(label, "None") == 0, "zero matches is None");
    g_free(label);
    find_state_next(&fs);
    EXPECT(fs.current == 0, "next on empty stays 0");

    // Outline parsing: tabs separate level/index/text, junk is ignored.
    const char *raw = "1\t0\tTitle\n2\t3\t  Section one  \n3\t4\tSub\n"
                      "9\t5\tBad level\n2\tx\tBad index\nmissing tabs\n\n";
    Outline *outline = outline_parse(raw);
    EXPECT(outline_count(outline) == 3, "three valid headings");
    const OutlineItem *it = outline_item(outline, 0);
    EXPECT(it != NULL && it->level == 1 && it->index == 0 && strcmp(it->title, "Title") == 0,
           "h1 parsed");
    it = outline_item(outline, 1);
    EXPECT(it != NULL && it->level == 2 && it->index == 3 && strcmp(it->title, "Section one") == 0,
           "title trimmed");
    it = outline_item(outline, 2);
    EXPECT(it != NULL && it->level == 3 && it->index == 4, "h3 parsed");
    EXPECT(outline_item(outline, 3) == NULL, "out of range is NULL");
    outline_free(outline);
    outline = outline_parse("");
    EXPECT(outline_count(outline) == 0, "empty outline");
    outline_free(outline);
    outline_free(NULL);

    // Scroll messages.
    int x = -1, y = -1;
    EXPECT(reading_parse_scroll("120,340", &x, &y) && x == 120 && y == 340, "scroll x,y");
    EXPECT(reading_parse_scroll("-4,7", &x, &y) && x == 0 && y == 7, "negative clamps to 0");
    EXPECT(!reading_parse_scroll("nonsense", &x, &y), "junk scroll rejected");
    EXPECT(!reading_parse_scroll("12,34,56", &x, &y), "trailing junk rejected");
    EXPECT(!reading_parse_scroll("", &x, &y), "empty scroll rejected");

    // Reader option preambles clamp values and keep the theme whitelisted.
    char *script = reading_reader_script("/*js*/", 4, 99999, "sepia");
    EXPECT(strstr(script, "fontSize:14") != NULL, "font clamped low");
    EXPECT(strstr(script, "width:1200") != NULL, "width clamped high");
    EXPECT(strstr(script, "theme:\"sepia\"") != NULL, "theme kept");
    EXPECT(strstr(script, "/*js*/") != NULL, "reader js included");
    g_free(script);
    script = reading_reader_update_script(21, 860, "nope\"");
    EXPECT(strstr(script, "fontSize:21") != NULL, "update size");
    EXPECT(strstr(script, "width:860") != NULL, "update width");
    EXPECT(strstr(script, "theme:\"auto\"") != NULL, "bad theme becomes auto");
    g_free(script);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("reading: all passed\n");
    return 0;
}
