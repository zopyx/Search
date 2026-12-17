#include "markdown.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void contains(const char *html, const char *needle, const char *what) {
    if (html == NULL || strstr(html, needle) == NULL) {
        fprintf(stderr, "FAIL %s: missing %s in:\n%s\n", what, needle, html ? html : "(null)");
        failures++;
    }
}

static void excludes(const char *html, const char *needle, const char *what) {
    if (html != NULL && strstr(html, needle) != NULL) {
        fprintf(stderr, "FAIL %s: unexpected %s in:\n%s\n", what, needle, html);
        failures++;
    }
}

int main(void) {
    char *h = markdown_render("# Title\n\nHello **bold** and *italic* and `code`.\n\n"
                              "- one\n- two\n\n1. first\n2. second\n\n> quoted\n\n---\n\n"
                              "```c\nint x = 1 < 2 && 3 > 2;\n```\n");
    contains(h, "<h1>Title</h1>", "heading");
    contains(h, "<strong>bold</strong>", "bold");
    contains(h, "<em>italic</em>", "italic");
    contains(h, "<code>code</code>", "inline code");
    contains(h, "<ul>", "list open");
    contains(h, "<li>one</li>", "list item");
    contains(h, "<ol>", "ordered list");
    contains(h, "<li>first</li>", "ordered item");
    contains(h, "<blockquote>", "blockquote");
    contains(h, "<hr>", "rule");
    contains(h, "<pre><code>int x = 1 &lt; 2 &amp;&amp; 3 &gt; 2;", "fenced code escaped");
    g_free(h);

    // Raw HTML is escaped, never emitted as tags; dangerous links are not
    // turned into anchors.
    h = markdown_render("<script>alert(1)</script>\n\n"
                        "[bad](javascript:alert(1)) [data](data:text/html,x) "
                        "[ok](https://example.com/?a=1&b=2) [rel](other.md)\n\n"
                        "<img src=x onerror=alert(1)>");
    contains(h, "&lt;script&gt;alert(1)&lt;/script&gt;", "raw script escaped");
    excludes(h, "<script>", "no script tag");
    contains(h, "&lt;img src=x onerror=alert(1)&gt;", "raw img escaped");
    excludes(h, "<a href=\"javascript", "no javascript href");
    excludes(h, "href=\"data:", "no data href");
    contains(h, "<a href=\"https://example.com/?a=1&amp;b=2\">ok</a>", "safe link escaped");
    contains(h, "<a href=\"other.md\">rel</a>", "relative link");
    g_free(h);

    h = markdown_render("**a** [x](https://x.test/\"onmouseover=\"x) ![alt](file:///tmp/pic.png)");
    contains(h, "<a href=\"https://x.test/&quot;onmouseover=&quot;x\">x</a>", "attribute escaped");
    contains(h, "<img src=\"file:///tmp/pic.png\" alt=\"alt\">", "image");
    g_free(h);

    h = markdown_render("line one\nline two\n\n&#60;not a tag&#62;");
    contains(h, "line one\nline two", "paragraph newline kept");
    contains(h, "&amp;#60;", "entity source escaped");
    g_free(h);

    EXPECT(markdown_url_is_safe("https://example.com/x"), "https safe");
    EXPECT(markdown_url_is_safe("http://example.com"), "http safe");
    EXPECT(markdown_url_is_safe("mailto:a@b.c"), "mailto safe");
    EXPECT(markdown_url_is_safe("file:///tmp/a.md"), "file safe");
    EXPECT(markdown_url_is_safe("relative/path.md"), "relative safe");
    EXPECT(!markdown_url_is_safe("javascript:alert(1)"), "javascript unsafe");
    EXPECT(!markdown_url_is_safe("JavaScript:alert(1)"), "javascript case unsafe");
    EXPECT(!markdown_url_is_safe("data:text/html,x"), "data unsafe");
    EXPECT(!markdown_url_is_safe("vbscript:x"), "vbscript unsafe");
    EXPECT(!markdown_url_is_safe("//evil.example/x"), "protocol relative unsafe");
    EXPECT(!markdown_url_is_safe("  java\nscript:x"), "control char unsafe");
    EXPECT(!markdown_url_is_safe(""), "empty unsafe");

    h = markdown_render(NULL);
    EXPECT(h != NULL && strcmp(h, "") == 0, "NULL renders empty");
    g_free(h);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("markdown: all passed\n");
    return 0;
}
