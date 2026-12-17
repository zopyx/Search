#include "importer.h"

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
    const char *html =
        "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
        "<DL><p>\n"
        "    <DT><A HREF=\"https://www.heise.de/\" ADD_DATE=\"1\">heise online</A>\n"
        "    <DT><A HREF=\"https://example.com/a?b=1&amp;c=2\">Example &amp; more</A>\n"
        "    <DT><A HREF='https://www.spiegel.de/' >DER SPIEGEL</a>\n"
        "    <DT><A HREF=\"javascript:void(0)\">bookmarklet</A>\n"
        "    <DT><A HREF=\"https://onkopedia.com/de\">Onkopedia</A>\n"
        "</DL><p>\n";
    GPtrArray *links = importer_bookmarks_html(html);
    EXPECT(links->len == 4, "four real links, bookmarklet skipped");
    if (links->len == 4) {
        ImportedLink *a = g_ptr_array_index(links, 0);
        EXPECT(strcmp(a->url, "https://www.heise.de/") == 0, "first url");
        EXPECT(strcmp(a->title, "heise online") == 0, "first title");
        ImportedLink *b = g_ptr_array_index(links, 1);
        EXPECT(strcmp(b->url, "https://example.com/a?b=1&c=2") == 0, "entities in url");
        EXPECT(strcmp(b->title, "Example & more") == 0, "entities in title");
        ImportedLink *c = g_ptr_array_index(links, 2);
        EXPECT(strcmp(c->url, "https://www.spiegel.de/") == 0, "single quoted href");
        ImportedLink *d = g_ptr_array_index(links, 3);
        EXPECT(strcmp(d->url, "https://onkopedia.com/de") == 0, "fourth url");
    }
    importer_links_free(links);

    // Folders: Netscape H3 + DL nesting.
    const char *nested =
        "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
        "<DL><p>\n"
        "  <DT><H3>Work</H3>\n"
        "  <DL><p>\n"
        "    <DT><A HREF=\"https://work.example/\">Work Home</A>\n"
        "    <DT><H3>Projects &amp; Plans</H3>\n"
        "    <DL><p>\n"
        "      <DT><A HREF=\"https://proj.example/\">Project</A>\n"
        "    </DL><p>\n"
        "    <DT><A HREF=\"https://work2.example/\">Work Two</A>\n"
        "  </DL><p>\n"
        "  <DT><A HREF=\"https://root.example/\">Root</A>\n"
        "</DL><p>\n";
    GPtrArray *tree = importer_bookmarks_html(nested);
    EXPECT(tree->len == 4, "nested tree links");
    if (tree->len == 4) {
        ImportedLink *w = g_ptr_array_index(tree, 0);
        EXPECT(strcmp(w->folder, "Work") == 0, "top folder path");
        ImportedLink *pr = g_ptr_array_index(tree, 1);
        EXPECT(strcmp(pr->folder, "Work/Projects & Plans") == 0, "nested folder path unescaped");
        ImportedLink *w2 = g_ptr_array_index(tree, 2);
        EXPECT(strcmp(w2->folder, "Work") == 0, "back to parent folder");
        ImportedLink *r = g_ptr_array_index(tree, 3);
        EXPECT(strcmp(r->folder, "") == 0, "root bookmark has empty folder");
    }
    importer_links_free(tree);

    EXPECT(importer_bookmarks_html("no bookmarks here")->len == 0, "plain text gives nothing");
    importer_links_free(importer_bookmarks_html("no bookmarks here"));
    EXPECT(importer_bookmarks_html(NULL)->len == 0, "null gives nothing");

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("importer: all passed\n");
    return 0;
}
