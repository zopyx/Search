#include "textfile.h"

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

int main(void) {
    char *enc = NULL;
    GError *err = NULL;

    const char *utf8 = "Grüße aus München\nline 2\n";
    char *out = textfile_decode((const guint8 *)utf8, strlen(utf8), &enc, &err);
    EXPECT(out != NULL && strcmp(out, utf8) == 0, "utf-8 kept");
    EXPECT(g_strcmp0(enc, "UTF-8") == 0, "utf-8 label");
    g_free(out);
    g_free(enc);
    enc = NULL;

    const guint8 bom_utf8[] = {0xef, 0xbb, 0xbf, 'H', 'i', '\n'};
    out = textfile_decode(bom_utf8, sizeof(bom_utf8), &enc, &err);
    EXPECT(out != NULL && strcmp(out, "Hi\n") == 0, "utf-8 BOM stripped");
    g_free(out);
    g_free(enc);
    enc = NULL;

    const guint8 utf16le[] = {0xff, 0xfe, 'H', 0x00, 'i', 0x00, 0xfc, 0x00, '\n', 0x00};
    out = textfile_decode(utf16le, sizeof(utf16le), &enc, &err);
    EXPECT(out != NULL && strcmp(out, "Hiü\n") == 0, "utf-16 LE");
    EXPECT(g_strcmp0(enc, "UTF-16 LE") == 0, "utf-16 LE label");
    g_free(out);
    g_free(enc);
    enc = NULL;

    const guint8 utf16be[] = {0xfe, 0xff, 0x00, 'H', 0x00, 'i'};
    out = textfile_decode(utf16be, sizeof(utf16be), &enc, &err);
    EXPECT(out != NULL && strcmp(out, "Hi") == 0, "utf-16 BE");
    EXPECT(g_strcmp0(enc, "UTF-16 BE") == 0, "utf-16 BE label");
    g_free(out);
    g_free(enc);
    enc = NULL;

    // 0xfc alone is invalid UTF-8; cp1252 maps it to ü.
    const guint8 cp1252[] = {'G', 'r', 0xfc, 0xdf, 'e'};
    out = textfile_decode(cp1252, sizeof(cp1252), &enc, &err);
    EXPECT(out != NULL && strcmp(out, "Grüße") == 0, "cp1252 fallback");
    EXPECT(g_strcmp0(enc, "Windows-1252") == 0, "cp1252 label");
    g_free(out);
    g_free(enc);
    enc = NULL;

    EXPECT(textfile_looks_binary((const guint8 *)"\x00\x01\x02", 3), "NUL binary");
    const guint8 png[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00};
    EXPECT(textfile_looks_binary(png, sizeof(png)), "png binary");
    EXPECT(!textfile_looks_binary((const guint8 *)utf8, strlen(utf8)), "text not binary");
    EXPECT(!textfile_looks_binary(utf16le, sizeof(utf16le)), "utf16 BOM not binary");

    EXPECT(textfile_extension_supported("/tmp/a.txt"), "txt supported");
    EXPECT(textfile_extension_supported("/tmp/README"), "README supported");
    EXPECT(textfile_extension_supported("/tmp/a.MD.json"), "uppercase ext supported");
    EXPECT(!textfile_extension_supported("/tmp/page.html"), "html stays WebKit");
    EXPECT(!textfile_extension_supported("/tmp/photo.png"), "png not text");

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("textfile: all passed\n");
    return 0;
}
