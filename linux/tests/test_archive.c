#include "archive.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>
#include <glib/gstdio.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void put16(GByteArray *b, guint16 v) {
    guint8 x[2] = {(guint8)(v & 0xff), (guint8)((v >> 8) & 0xff)};
    g_byte_array_append(b, x, 2);
}

static void put32(GByteArray *b, guint32 v) {
    guint8 x[4] = {(guint8)(v & 0xff), (guint8)((v >> 8) & 0xff), (guint8)((v >> 16) & 0xff),
                   (guint8)((v >> 24) & 0xff)};
    g_byte_array_append(b, x, 4);
}

static guint8 *raw_deflate(const guint8 *in, gsize in_len, gsize *out_len) {
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return NULL;
    gsize cap = deflateBound(&z, (uLong)in_len) + 32;
    guint8 *out = g_malloc(cap);
    z.next_in = (Bytef *)in;
    z.avail_in = (uInt)in_len;
    z.next_out = out;
    z.avail_out = (uInt)cap;
    int ret = deflate(&z, Z_FINISH);
    *out_len = z.total_out;
    deflateEnd(&z);
    if (ret != Z_STREAM_END) {
        g_free(out);
        return NULL;
    }
    return out;
}

static void zip_add(GByteArray *zip, GByteArray *central, const char *name, const guint8 *data, gsize len,
                    guint method, guint32 ext_attr) {
    guint32 crc = (guint32)crc32(0L, Z_NULL, 0);
    crc = (guint32)crc32(crc, data, (uInt)len);
    guint8 *comp = NULL;
    gsize comp_len = len;
    if (method == 8) comp = raw_deflate(data, len, &comp_len);
    const guint8 *payload = comp ? comp : data;
    guint32 offset = zip->len;
    put32(zip, 0x04034b50u);
    put16(zip, 20);
    put16(zip, 0x0800); // UTF-8 names
    put16(zip, (guint16)method);
    put16(zip, 0);
    put16(zip, 0);
    put32(zip, crc);
    put32(zip, (guint32)comp_len);
    put32(zip, (guint32)len);
    put16(zip, (guint16)strlen(name));
    put16(zip, 0);
    g_byte_array_append(zip, (const guint8 *)name, (guint)strlen(name));
    if (comp_len) g_byte_array_append(zip, payload, (guint)comp_len);
    g_free(comp);

    put32(central, 0x02014b50u);
    put16(central, 0x031e);
    put16(central, 20);
    put16(central, 0x0800);
    put16(central, (guint16)method);
    put16(central, 0);
    put16(central, 0);
    put32(central, crc);
    put32(central, (guint32)comp_len);
    put32(central, (guint32)len);
    put16(central, (guint16)strlen(name));
    put16(central, 0);
    put16(central, 0);
    put16(central, 0);
    put16(central, 0);
    put32(central, ext_attr);
    put32(central, offset);
    g_byte_array_append(central, (const guint8 *)name, (guint)strlen(name));
}

static void zip_finish(GByteArray *zip, GByteArray *central, guint count) {
    guint32 cd_off = zip->len;
    g_byte_array_append(zip, central->data, central->len);
    put32(zip, 0x06054b50u);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, (guint16)count);
    put16(zip, (guint16)count);
    put32(zip, central->len);
    put32(zip, cd_off);
    put16(zip, 0);
}

static void write_bytes(const char *path, const guint8 *data, gsize len) {
    GError *err = NULL;
    EXPECT(g_file_set_contents(path, (const char *)data, (gssize)len, &err), "write test file");
    if (err) g_error_free(err);
}

static char *read_text(const char *path, gsize *len_out) {
    gchar *contents = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &contents, &len, NULL)) return NULL;
    if (len_out) *len_out = len;
    return contents;
}

static void tar_field(char *dst, gsize width, guint64 value) {
    for (gsize i = 0; i + 1 < width; i++) dst[i] = '0';
    for (gsize i = width - 1; i > 0; i--) {
        dst[i - 1] = (char)('0' + (value & 7));
        value >>= 3;
    }
    dst[width - 1] = '\0';
}

static void tar_header(guint8 *block, const char *name, guint64 size, char type, const char *link) {
    memset(block, 0, 512);
    strncpy((char *)block, name, 99);
    tar_field((char *)block + 100, 8, 0644);
    tar_field((char *)block + 124, 12, size);
    block[156] = (guint8)type;
    if (link) strncpy((char *)block + 157, link, 99);
    memcpy(block + 257, "ustar", 5);
    memcpy(block + 263, "00", 2);
    memset(block + 148, ' ', 8);
    unsigned sum = 0;
    for (int i = 0; i < 512; i++) sum += block[i];
    for (int i = 6; i >= 0; i--) {
        block[148 + i] = (guint8)('0' + (sum & 7));
        sum >>= 3;
    }
    block[155] = 0;
}

static void add_tar_entry(GByteArray *tar, const char *name, const char *data, char type, const char *link) {
    guint64 size = (type == '0' && data) ? strlen(data) : 0;
    guint8 block[512];
    tar_header(block, name, size, type, link);
    g_byte_array_append(tar, block, 512);
    if (size > 0) {
        g_byte_array_append(tar, (const guint8 *)data, (guint)size);
        gsize pad = (gsize)((512 - (size % 512)) % 512);
        for (gsize i = 0; i < pad; i++) g_byte_array_append(tar, (const guint8 *)"\0", 1);
    }
}

static void test_path_safety(void) {
    const char *bad[] = {"", "/etc/passwd", "../evil", "a/../b", "a/./b", "./a", "a//b",
                         "..", ".", "..\\evil", "a\\b", "C:/evil", "C:\\evil", "a/\001/b", NULL};
    for (int i = 0; bad[i]; i++) {
        if (bad[i][0] == '\0') continue;
        EXPECT(!archive_path_is_safe(bad[i]), "unsafe path rejected");
    }
    EXPECT(!archive_path_is_safe(NULL), "NULL path rejected");
    EXPECT(!archive_path_is_safe(""), "empty path rejected");
    const char *good[] = {"file.txt", "dir/file.txt", "dir/", "a/b/c", "with space/ok.txt", "ümlaut.txt", NULL};
    for (int i = 0; good[i]; i++) EXPECT(archive_path_is_safe(good[i]), "safe path accepted");

    char *dir = g_dir_make_tmp("search-archive-safe-XXXXXX", NULL);
    EXPECT(dir != NULL, "temp dir");
    if (dir == NULL) return;
    GError *err = NULL;
    char *target = archive_safe_target(dir, "dir/file.txt", &err);
    EXPECT(target != NULL && g_str_has_prefix(target, dir), "safe target inside dest");
    g_free(target);
    target = archive_safe_target(dir, "../outside.txt", &err);
    EXPECT(target == NULL && err != NULL, "safe target refuses traversal");
    g_clear_error(&err);
    g_free(dir);
}

static void test_zip(void) {
    char *dir = g_dir_make_tmp("search-archive-zip-XXXXXX", NULL);
    EXPECT(dir != NULL, "zip temp dir");
    if (dir == NULL) return;
    GByteArray *zip = g_byte_array_new();
    GByteArray *central = g_byte_array_new();
    const char *stored = "hello world\n";
    const char *deflate_src =
        "A line that compresses well. A line that compresses well. A line that compresses well.\n";
    zip_add(zip, central, "dir/", (const guint8 *)"", 0, 0, 0);
    zip_add(zip, central, "dir/hello.txt", (const guint8 *)stored, strlen(stored), 0, 0);
    zip_add(zip, central, "packed.txt", (const guint8 *)deflate_src, strlen(deflate_src), 8, 0);
    zip_add(zip, central, "empty.txt", (const guint8 *)"", 0, 8, 0);
    zip_finish(zip, central, 4);
    g_byte_array_free(central, TRUE);
    char *path = g_build_filename(dir, "sample.zip", NULL);
    write_bytes(path, zip->data, zip->len);
    g_byte_array_free(zip, TRUE);

    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "zip opens");
    if (arc == NULL) {
        if (err) fprintf(stderr, "open error: %s\n", err->message);
        g_clear_error(&err);
        g_free(path);
        g_free(dir);
        return;
    }
    EXPECT(archive_entry_count(arc) == 4, "zip entry count");
    const ArchiveEntry *e0 = archive_entry(arc, 0);
    EXPECT(e0 && e0->is_dir && strcmp(e0->name, "dir/") == 0, "zip dir entry");
    const ArchiveEntry *e1 = archive_entry(arc, 1);
    EXPECT(e1 && !e1->is_dir && e1->size == strlen(stored), "zip file entry");

    char *dest = g_build_filename(dir, "out", NULL);
    EXPECT(archive_extract(arc, dest, &err), "zip extracts");
    if (err) {
        fprintf(stderr, "extract error: %s\n", err->message);
        g_clear_error(&err);
    }
    char *p1 = g_build_filename(dest, "dir", "hello.txt", NULL);
    char *got1 = read_text(p1, NULL);
    EXPECT(got1 != NULL && strcmp(got1, stored) == 0, "stored entry content");
    g_free(got1);
    g_free(p1);
    char *p2 = g_build_filename(dest, "packed.txt", NULL);
    char *got2 = read_text(p2, NULL);
    EXPECT(got2 != NULL && strcmp(got2, deflate_src) == 0, "deflated entry content");
    g_free(got2);
    g_free(p2);
    char *p3 = g_build_filename(dest, "empty.txt", NULL);
    EXPECT(g_file_test(p3, G_FILE_TEST_IS_REGULAR), "empty deflated entry");
    g_free(p3);
    g_free(dest);

    // Symlink ZIP entries are listed but never created.
    GByteArray *zip2 = g_byte_array_new();
    GByteArray *central2 = g_byte_array_new();
    zip_add(zip2, central2, "link", (const guint8 *)"/etc/passwd", 11, 0, (guint32)(0120777u << 16));
    zip_finish(zip2, central2, 1);
    g_byte_array_free(central2, TRUE);
    char *path2 = g_build_filename(dir, "link.zip", NULL);
    write_bytes(path2, zip2->data, zip2->len);
    g_byte_array_free(zip2, TRUE);
    Archive *arc2 = archive_open(path2, &err);
    EXPECT(arc2 != NULL && archive_entry(arc2, 0)->is_symlink, "zip symlink marked");
    if (arc2) {
        char *dest2 = g_build_filename(dir, "out2", NULL);
        EXPECT(archive_extract(arc2, dest2, &err), "zip with symlink extracts skipping link");
        char *lp = g_build_filename(dest2, "link", NULL);
        EXPECT(!g_file_test(lp, G_FILE_TEST_EXISTS), "symlink not created");
        g_free(lp);
        g_free(dest2);
        archive_free(arc2);
    }
    g_clear_error(&err);
    g_free(path2);
    archive_free(arc);
    g_free(path);
    g_free(dir);
}

static void test_zip_traversal(void) {
    char *dir = g_dir_make_tmp("search-archive-badzip-XXXXXX", NULL);
    EXPECT(dir != NULL, "bad zip temp dir");
    if (dir == NULL) return;
    GByteArray *zip = g_byte_array_new();
    GByteArray *central = g_byte_array_new();
    zip_add(zip, central, "safe.txt", (const guint8 *)"safe", 4, 0, 0);
    zip_add(zip, central, "../escape.txt", (const guint8 *)"bad", 3, 0, 0);
    zip_finish(zip, central, 2);
    g_byte_array_free(central, TRUE);
    char *path = g_build_filename(dir, "bad.zip", NULL);
    write_bytes(path, zip->data, zip->len);
    g_byte_array_free(zip, TRUE);

    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "bad zip still lists");
    if (arc) {
        EXPECT(!archive_path_is_safe(archive_entry(arc, 1)->name), "traversal name unsafe");
        char *dest = g_build_filename(dir, "out", NULL);
        EXPECT(!archive_extract(arc, dest, &err), "traversal zip refused");
        EXPECT(err != NULL, "traversal extraction sets error");
        g_clear_error(&err);
        char *escape = g_build_filename(dir, "escape.txt", NULL);
        EXPECT(!g_file_test(escape, G_FILE_TEST_EXISTS), "nothing escaped the destination");
        g_free(escape);
        char *safe = g_build_filename(dest, "safe.txt", NULL);
        EXPECT(!g_file_test(safe, G_FILE_TEST_EXISTS), "nothing extracted from malicious archive");
        g_free(safe);
        g_free(dest);
        archive_free(arc);
    }
    g_clear_error(&err);
    g_free(path);
    g_free(dir);
}

static void test_tar_and_symlink_parent(void) {
    char *dir = g_dir_make_tmp("search-archive-tar-XXXXXX", NULL);
    EXPECT(dir != NULL, "tar temp dir");
    if (dir == NULL) return;
    GByteArray *tar = g_byte_array_new();
    add_tar_entry(tar, "sub/", NULL, '5', NULL);
    add_tar_entry(tar, "sub/file.txt", "tar content\n", '0', NULL);
    g_byte_array_append(tar, (const guint8 *)"\0", 1);
    for (int i = 0; i < 512; i++) g_byte_array_append(tar, (const guint8 *)"\0", 1);
    char *path = g_build_filename(dir, "sample.tar", NULL);
    write_bytes(path, tar->data, tar->len);

    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "tar opens");
    if (arc != NULL) {
        EXPECT(archive_entry_count(arc) == 2, "tar entry count");
        char *dest = g_build_filename(dir, "out", NULL);
        EXPECT(archive_extract(arc, dest, &err), "tar extracts");
        g_clear_error(&err);
        char *file = g_build_filename(dest, "sub", "file.txt", NULL);
        char *got = read_text(file, NULL);
        EXPECT(got != NULL && strcmp(got, "tar content\n") == 0, "tar file content");
        g_free(got);
        g_free(file);
        g_free(dest);
        archive_free(arc);
    }
    g_clear_error(&err);

    // Gzip-compressed TAR.
    gsize gz_len = 0;
    {
        z_stream z;
        memset(&z, 0, sizeof(z));
        EXPECT(deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK,
               "gzip init");
        gsize cap = deflateBound(&z, (uLong)tar->len) + 64;
        guint8 *out = g_malloc(cap);
        z.next_in = (Bytef *)tar->data;
        z.avail_in = (uInt)tar->len;
        z.next_out = out;
        z.avail_out = (uInt)cap;
        int ret = deflate(&z, Z_FINISH);
        gz_len = z.total_out;
        deflateEnd(&z);
        EXPECT(ret == Z_STREAM_END, "gzip deflate");
        char *gzpath = g_build_filename(dir, "sample.tar.gz", NULL);
        write_bytes(gzpath, out, gz_len);
        Archive *garc = archive_open(gzpath, &err);
        EXPECT(garc != NULL && archive_entry_count(garc) == 2, "gzip tar opens");
        if (garc) archive_free(garc);
        g_clear_error(&err);
        g_free(gzpath);
        g_free(out);
    }
    g_byte_array_free(tar, TRUE);
    g_free(path);

    // TAR with a symlink entry: never created during extraction.
    GByteArray *symtar = g_byte_array_new();
    add_tar_entry(symtar, "link", NULL, '2', "/etc/passwd");
    add_tar_entry(symtar, "real.txt", "real", '0', NULL);
    g_byte_array_append(symtar, (const guint8 *)"\0", 1);
    for (int i = 0; i < 512; i++) g_byte_array_append(symtar, (const guint8 *)"\0", 1);
    char *sympath = g_build_filename(dir, "sym.tar", NULL);
    write_bytes(sympath, symtar->data, symtar->len);
    Archive *sarc = archive_open(sympath, &err);
    EXPECT(sarc != NULL, "symlink tar opens");
    if (sarc != NULL) {
        EXPECT(archive_entry(sarc, 0)->is_symlink, "tar symlink marked");
        char *dest = g_build_filename(dir, "symout", NULL);
        EXPECT(archive_extract(sarc, dest, &err), "symlink tar extracts skipping link");
        g_clear_error(&err);
        char *lp = g_build_filename(dest, "link", NULL);
        EXPECT(!g_file_test(lp, G_FILE_TEST_EXISTS), "tar symlink not created");
        g_free(lp);
        g_free(dest);
        archive_free(sarc);
    }
    g_clear_error(&err);
    g_free(sympath);
    g_byte_array_free(symtar, TRUE);

    // A pre-existing symlink inside the destination must not be followed.
    char *outside = g_build_filename(dir, "outside", NULL);
    EXPECT(g_mkdir(outside, 0755) == 0, "outside dir");
    char *dest = g_build_filename(dir, "dest", NULL);
    EXPECT(g_mkdir(dest, 0755) == 0, "dest dir");
    char *link = g_build_filename(dest, "sub", NULL);
    EXPECT(symlink(outside, link) == 0, "plant symlink");
    GByteArray *evil = g_byte_array_new();
    GByteArray *ecentral = g_byte_array_new();
    zip_add(evil, ecentral, "sub/f.txt", (const guint8 *)"pwn", 3, 0, 0);
    zip_finish(evil, ecentral, 1);
    g_byte_array_free(ecentral, TRUE);
    char *evilpath = g_build_filename(dir, "evil.zip", NULL);
    write_bytes(evilpath, evil->data, evil->len);
    g_byte_array_free(evil, TRUE);
    Archive *earc = archive_open(evilpath, &err);
    EXPECT(earc != NULL, "evil zip opens");
    if (earc) {
        EXPECT(!archive_extract(earc, dest, &err), "symlinked parent refused");
        g_clear_error(&err);
        char *pwned = g_build_filename(outside, "f.txt", NULL);
        EXPECT(!g_file_test(pwned, G_FILE_TEST_EXISTS), "outside file untouched");
        g_free(pwned);
        archive_free(earc);
    }
    g_clear_error(&err);
    g_free(evilpath);
    g_free(link);
    g_free(dest);
    g_free(outside);
    g_free(dir);
}

int main(void) {
    test_path_safety();
    test_zip();
    test_zip_traversal();
    test_tar_and_symlink_parent();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("archive: all passed\n");
    return 0;
}
