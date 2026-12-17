#include "docview.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void) {
    EXPECT(docview_is_markdown_name("/tmp/README.md"), "md name");
    EXPECT(docview_is_markdown_name("https://x.test/a.MARKDOWN?raw=1"), "remote markdown name");
    EXPECT(!docview_is_markdown_name("/tmp/page.html"), "html not markdown");
    EXPECT(docview_is_archive_name("/tmp/a.zip"), "zip name");
    EXPECT(docview_is_archive_name("/tmp/a.tar.gz"), "tar.gz name");
    EXPECT(docview_is_archive_name("/tmp/a.tgz"), "tgz name");
    EXPECT(docview_is_pdf_name("file:///tmp/a.PDF"), "pdf name");

    char *page = docview_markdown_page("a <b>.md", "# Hi\n\n<script>x</script>", TRUE, "Ctrl+S saves", "/*js*/");
    EXPECT(strstr(page, "<title>a &lt;b&gt;.md</title>") != NULL, "escaped title");
    EXPECT(strstr(page, "<h1>Hi</h1>") != NULL, "rendered heading");
    EXPECT(strstr(page, "&lt;script&gt;x&lt;/script&gt;") != NULL, "script escaped in preview");
    EXPECT(strstr(page, "<script>/*js*/</script>") != NULL, "page script included");
    EXPECT(strstr(page, "edit-toggle") != NULL, "editor toggle");
    EXPECT(strstr(page, "Ctrl+S saves") != NULL, "status text");
    g_free(page);

    page = docview_text_page("t.txt", "<not html> & x", "Windows-1252", "");
    EXPECT(strstr(page, "&lt;not html&gt; &amp; x") != NULL, "text escaped");
    EXPECT(strstr(page, "Windows-1252") != NULL, "encoding shown");
    g_free(page);

    page = docview_message_page("Oops", "bad <thing>", TRUE, "");
    EXPECT(strstr(page, "bad &lt;thing&gt;") != NULL, "message escaped");
    EXPECT(strstr(page, "reload-btn") != NULL, "retry button");
    g_free(page);

    // Archive page includes unsafe/symlink markings for entries.
    char *dir = g_dir_make_tmp("search-docview-XXXXXX", NULL);
    EXPECT(dir != NULL, "temp dir");
    if (dir != NULL) {
        char *path = g_build_filename(dir, "x.tar", NULL);
        // Build a tiny TAR with one good file so archive_open can list it.
        guint8 block[1024];
        memset(block, 0, sizeof(block));
        memcpy(block, "hello.txt", 9);
        memcpy(block + 100, "0000644", 7);
        memcpy(block + 124, "00000000005", 11);
        block[156] = '0';
        memcpy(block + 257, "ustar", 5);
        unsigned sum = 0;
        memset(block + 148, ' ', 8);
        for (int i = 0; i < 512; i++) sum += block[i];
        snprintf((char *)block + 148, 8, "%06o", sum);
        memcpy(block + 512, "hello", 5);
        g_file_set_contents(path, (const char *)block, sizeof(block), NULL);
        GError *err = NULL;
        Archive *arc = archive_open(path, &err);
        EXPECT(arc != NULL, "tiny tar opens");
        if (arc != NULL) {
            page = docview_archive_page("x.tar", arc, "", "/*js*/");
            EXPECT(strstr(page, "hello.txt") != NULL, "archive entry listed");
            EXPECT(strstr(page, "extract-btn") != NULL, "extract button");
            g_free(page);
            archive_free(arc);
        }
        if (err) g_error_free(err);
        g_free(path);
        char *cmd = g_strdup_printf("rm -rf '%s'", dir);
        if (system(cmd) != 0) { /* best effort cleanup */ }
        g_free(cmd);
        g_free(dir);
    }

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("docview: all passed\n");
    return 0;
}
