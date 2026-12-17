#include "textfile.h"

#include <string.h>

static char *convert_iconv(const char *from, const guint8 *data, gsize len, gsize offset, GError **error) {
    if (len < offset) {
        g_set_error(error, G_CONVERT_ERROR, G_CONVERT_ERROR_ILLEGAL_SEQUENCE, "truncated text");
        return NULL;
    }
    return g_convert((const gchar *)data + offset, (gssize)(len - offset), "UTF-8", from, NULL, NULL, error);
}

char *textfile_decode(const guint8 *data, gsize len, char **encoding_out, GError **error) {
    if (encoding_out) *encoding_out = NULL;
    if (data == NULL) data = (const guint8 *)"";
    if (len >= 4 && data[0] == 0xff && data[1] == 0xfe && data[2] == 0x00 && data[3] == 0x00) {
        char *out = convert_iconv("UTF-32LE", data, len, 4, error);
        if (out && encoding_out) *encoding_out = g_strdup("UTF-32 LE");
        return out;
    }
    if (len >= 4 && data[0] == 0x00 && data[1] == 0x00 && data[2] == 0xfe && data[3] == 0xff) {
        char *out = convert_iconv("UTF-32BE", data, len, 4, error);
        if (out && encoding_out) *encoding_out = g_strdup("UTF-32 BE");
        return out;
    }
    if (len >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf) {
        if (g_utf8_validate((const gchar *)data + 3, (gssize)(len - 3), NULL)) {
            if (encoding_out) *encoding_out = g_strdup("UTF-8");
            return g_strndup((const gchar *)data + 3, len - 3);
        }
        // Broken after a UTF-8 BOM: fall through to the lenient fallback.
    }
    if (len >= 2 && data[0] == 0xff && data[1] == 0xfe) {
        char *out = convert_iconv("UTF-16LE", data, len, 2, error);
        if (out && encoding_out) *encoding_out = g_strdup("UTF-16 LE");
        return out;
    }
    if (len >= 2 && data[0] == 0xfe && data[1] == 0xff) {
        char *out = convert_iconv("UTF-16BE", data, len, 2, error);
        if (out && encoding_out) *encoding_out = g_strdup("UTF-16 BE");
        return out;
    }
    if (g_utf8_validate((const gchar *)data, (gssize)len, NULL)) {
        if (encoding_out) *encoding_out = g_strdup("UTF-8");
        return g_strndup((const gchar *)data, len);
    }
    GError *local = NULL;
    char *out = g_convert((const gchar *)data, (gssize)len, "UTF-8", "WINDOWS-1252", NULL, NULL, &local);
    if (out != NULL) {
        if (encoding_out) *encoding_out = g_strdup("Windows-1252");
        return out;
    }
    if (local) g_error_free(local);
    out = g_convert((const gchar *)data, (gssize)len, "UTF-8", "ISO-8859-1", NULL, NULL, error);
    if (out && encoding_out) *encoding_out = g_strdup("ISO-8859-1");
    return out;
}

gboolean textfile_looks_binary(const guint8 *data, gsize len) {
    if (data == NULL || len == 0) return FALSE;
    if (len >= 2 && ((data[0] == 0xff && data[1] == 0xfe) || (data[0] == 0xfe && data[1] == 0xff) ||
                     (len >= 4 && data[0] == 0x00 && data[1] == 0x00 && data[2] == 0xfe && data[3] == 0xff)))
        return FALSE;
    gsize limit = len < 8192 ? len : 8192;
    gsize suspicious = 0;
    for (gsize i = 0; i < limit; i++) {
        guint8 c = data[i];
        if (c == 0) return TRUE;
        if (c < 0x09 || (c > 0x0d && c < 0x20)) suspicious++;
    }
    return suspicious * 10 > limit;
}

gboolean textfile_extension_supported(const char *path) {
    if (path == NULL) return FALSE;
    // README / LICENSE / Makefile without an extension.
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (g_ascii_strcasecmp(base, "README") == 0 || g_ascii_strcasecmp(base, "LICENSE") == 0 ||
        g_ascii_strcasecmp(base, "Makefile") == 0)
        return TRUE;
    const char *dot = strrchr(path, '.');
    if (dot == NULL || dot[1] == '\0') return FALSE;
    char *ext = g_ascii_strdown(dot + 1, -1);
    static const char *exts[] = {
        "txt", "text", "log", "csv", "tsv", "json", "yaml", "yml", "toml", "ini",
        "cfg", "conf", "xml", "css", "js", "ts", "c", "h", "cc", "cpp", "hpp",
        "py", "sh", "bash", "rs", "go", "java", "sql", "diff", "patch", "srt",
        "rst", "org", "tex", "makefile", "mk", "env", "gitignore", "license",
        NULL
    };
    gboolean ok = FALSE;
    for (int i = 0; exts[i]; i++)
        if (strcmp(ext, exts[i]) == 0) {
            ok = TRUE;
            break;
        }
    g_free(ext);
    return ok;
}
