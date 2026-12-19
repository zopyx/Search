#include "archive.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>
#include <nettle/aes.h>
#include <nettle/hmac.h>
#include <nettle/pbkdf2.h>
#include <nettle/sha1.h>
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

static void put64(GByteArray *b, guint64 v) {
    put32(b, (guint32)(v & 0xffffffffu));
    put32(b, (guint32)(v >> 32));
}

static guint32 crc_of(const guint8 *data, gsize len) {
    guint32 crc = (guint32)crc32(0L, Z_NULL, 0);
    return (guint32)crc32(crc, data, (uInt)len);
}

static void zip_add_ex(GByteArray *zip, GByteArray *central, const char *name, guint16 flags, guint method,
                       guint16 mod_time, guint32 crc, const guint8 *payload, gsize payload_len, guint64 uncomp_size,
                       const guint8 *extra, guint16 elen) {
    guint32 offset = zip->len;
    put32(zip, 0x04034b50u);
    put16(zip, 20);
    put16(zip, flags);
    put16(zip, (guint16)method);
    put16(zip, mod_time);
    put16(zip, 0);
    put32(zip, crc);
    put32(zip, (guint32)payload_len);
    put32(zip, (guint32)uncomp_size);
    put16(zip, (guint16)strlen(name));
    put16(zip, elen);
    g_byte_array_append(zip, (const guint8 *)name, (guint)strlen(name));
    if (elen) g_byte_array_append(zip, extra, elen);
    if (payload_len) g_byte_array_append(zip, payload, (guint)payload_len);

    put32(central, 0x02014b50u);
    put16(central, 0x031e);
    put16(central, 20);
    put16(central, flags);
    put16(central, (guint16)method);
    put16(central, mod_time);
    put16(central, 0);
    put32(central, crc);
    put32(central, (guint32)payload_len);
    put32(central, (guint32)uncomp_size);
    put16(central, (guint16)strlen(name));
    put16(central, elen);
    put16(central, 0);
    put16(central, 0);
    put16(central, 0);
    put32(central, 0);
    put32(central, offset);
    g_byte_array_append(central, (const guint8 *)name, (guint)strlen(name));
    if (elen) g_byte_array_append(central, extra, elen);
}

// Test-side ZipCrypto encryption, the exact inverse of the reader.
typedef struct {
    guint32 k0, k1, k2;
} TestZc;

static guint32 test_zc_table[256];
static gboolean test_zc_ready = FALSE;

static guint32 test_zc_crc(guint32 crc, guint8 c) {
    if (!test_zc_ready) {
        for (guint i = 0; i < 256; i++) {
            guint32 v = i;
            for (int k = 0; k < 8; k++) v = (v & 1) ? (0xEDB88320u ^ (v >> 1)) : (v >> 1);
            test_zc_table[i] = v;
        }
        test_zc_ready = TRUE;
    }
    return (crc >> 8) ^ test_zc_table[(crc ^ c) & 0xffu];
}

static void test_zc_update(TestZc *s, guint8 c) {
    s->k0 = test_zc_crc(s->k0, c);
    s->k1 = (s->k1 + (s->k0 & 0xffu)) * 134775813u + 1u;
    guint8 hi = (guint8)(s->k1 >> 24);
    s->k2 = test_zc_crc(s->k2, hi);
}

static guint8 test_zc_ks(const TestZc *s) {
    guint32 t = (s->k2 | 2u) & 0xffffu;
    return (guint8)((t * (t ^ 1u)) >> 8);
}

static guint8 *zipcrypto_encrypt(const guint8 *plain, gsize len, const char *password, guint32 crc,
                                 gboolean use_time, guint16 mod_time, gsize *out_len) {
    TestZc s = {0x12345678u, 0x23456789u, 0x34567890u};
    for (gsize i = 0; password[i] != '\0'; i++) test_zc_update(&s, (guint8)password[i]);
    guint8 header[12];
    for (int i = 0; i < 11; i++) header[i] = (guint8)(0x30 + i);
    header[11] = use_time ? (guint8)(mod_time >> 8) : (guint8)(crc >> 24);
    guint8 *out = g_malloc(12 + len);
    for (int i = 0; i < 12; i++) {
        out[i] = header[i] ^ test_zc_ks(&s);
        test_zc_update(&s, header[i]);
    }
    for (gsize i = 0; i < len; i++) {
        out[12 + i] = plain[i] ^ test_zc_ks(&s);
        test_zc_update(&s, plain[i]);
    }
    *out_len = 12 + len;
    return out;
}

static void zip_add_encrypted(GByteArray *zip, GByteArray *central, const char *name, const guint8 *data,
                              gsize len, guint method, guint16 mod_time, gboolean data_descriptor,
                              const char *password) {
    guint32 crc = crc_of(data, len);
    guint8 *comp = NULL;
    gsize comp_len = len;
    if (method == 8) comp = raw_deflate(data, len, &comp_len);
    const guint8 *payload = comp ? comp : data;
    gsize enc_len = 0;
    guint8 *enc = zipcrypto_encrypt(payload, comp_len, password, crc, data_descriptor, mod_time, &enc_len);
    guint16 flags = (guint16)(0x0800 | 1u | (data_descriptor ? 8u : 0u));
    zip_add_ex(zip, central, name, flags, method, mod_time, crc, enc, enc_len, len, NULL, 0);
    g_free(enc);
    g_free(comp);
}

// Test-side WinZip AES encryption (PBKDF2-HMAC-SHA1, AES-CTR, HMAC-SHA1/10).
static void test_aes_ctr(const guint8 *key, guint key_len, const guint8 *in, guint8 *out, gsize len) {
    struct aes128_ctx c128;
    struct aes192_ctx c192;
    struct aes256_ctx c256;
    if (key_len == 16)
        aes128_set_encrypt_key(&c128, key);
    else if (key_len == 24)
        aes192_set_encrypt_key(&c192, key);
    else
        aes256_set_encrypt_key(&c256, key);
    guint8 ks[16];
    for (gsize off = 0, blk = 1; off < len; off += 16, blk++) {
        guint8 ctr[16] = {0};
        for (int i = 0; i < 8; i++) ctr[i] = (guint8)((guint64)blk >> (8 * i));
        if (key_len == 16)
            aes128_encrypt(&c128, 16, ks, ctr);
        else if (key_len == 24)
            aes192_encrypt(&c192, 16, ks, ctr);
        else
            aes256_encrypt(&c256, 16, ks, ctr);
        gsize n = MIN((gsize)16, len - off);
        for (gsize i = 0; i < n; i++) out[off + i] = in[off + i] ^ ks[i];
    }
}

static guint8 *aes_zip_encrypt(const guint8 *plain, gsize len, const char *password, guint strength,
                               gsize *out_len) {
    guint key_len = strength == 1 ? 16 : strength == 2 ? 24 : 32;
    guint salt_len = strength == 1 ? 8 : strength == 2 ? 12 : 16;
    guint8 salt[16], derived[2 * 32 + 2];
    for (guint i = 0; i < salt_len; i++) salt[i] = (guint8)(0x40 + i);
    pbkdf2_hmac_sha1(strlen(password), (const guint8 *)password, 1000, salt_len, salt, 2 * key_len + 2,
                     derived);
    const guint8 *enc = derived;
    const guint8 *mac = derived + key_len;
    const guint8 *pv = derived + 2 * key_len;
    guint8 *out = g_malloc(salt_len + 2 + len + 10);
    memcpy(out, salt, salt_len);
    memcpy(out + salt_len, pv, 2);
    test_aes_ctr(enc, key_len, plain, out + salt_len + 2, len);
    struct hmac_sha1_ctx h;
    hmac_sha1_set_key(&h, key_len, mac);
    hmac_sha1_update(&h, len, out + salt_len + 2);
    guint8 digest[SHA1_DIGEST_SIZE];
    hmac_sha1_digest(&h, sizeof(digest), digest);
    memcpy(out + salt_len + 2 + len, digest, 10);
    *out_len = salt_len + 2 + len + 10;
    return out;
}

static void aes_extra_field(guint8 extra[11], guint16 version, guint strength, guint16 method) {
    extra[0] = 0x01;
    extra[1] = 0x99;
    extra[2] = 7;
    extra[3] = 0;
    extra[4] = (guint8)(version & 0xff);
    extra[5] = (guint8)(version >> 8);
    extra[6] = 'A';
    extra[7] = 'E';
    extra[8] = (guint8)strength;
    extra[9] = (guint8)(method & 0xff);
    extra[10] = (guint8)(method >> 8);
}

static void zip_add_aes(GByteArray *zip, GByteArray *central, const char *name, const guint8 *data, gsize len,
                        guint method, guint strength, guint16 version, const char *password) {
    guint32 crc = crc_of(data, len);
    guint8 *comp = NULL;
    gsize comp_len = len;
    if (method == 8) comp = raw_deflate(data, len, &comp_len);
    const guint8 *payload = comp ? comp : data;
    gsize enc_len = 0;
    guint8 *enc = aes_zip_encrypt(payload, comp_len, password, strength, &enc_len);
    guint8 extra[11];
    aes_extra_field(extra, version, strength, (guint16)method);
    zip_add_ex(zip, central, name, 0x0800 | 1u, 99, 0, version == 1 ? crc : 0, enc, enc_len, len, extra, 11);
    g_free(enc);
    g_free(comp);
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

static void test_zip64(void) {
    char *dir = g_dir_make_tmp("search-archive-zip64-XXXXXX", NULL);
    EXPECT(dir != NULL, "zip64 temp dir");
    if (dir == NULL) return;
    const char *content = "zip64 payload\n";
    gsize clen = strlen(content);
    guint32 crc = crc_of((const guint8 *)content, clen);
    guint32 nlen = (guint32)strlen("big.txt");
    GByteArray *zip = g_byte_array_new();
    GByteArray *central = g_byte_array_new();

    // Local header with the ZIP64 extra field (uncompressed and compressed size).
    put32(zip, 0x04034b50u);
    put16(zip, 45);
    put16(zip, 0x0800);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, 0);
    put32(zip, crc);
    put32(zip, 0xffffffffu);
    put32(zip, 0xffffffffu);
    put16(zip, (guint16)nlen);
    put16(zip, 20);
    g_byte_array_append(zip, (const guint8 *)"big.txt", nlen);
    put16(zip, 0x0001);
    put16(zip, 16);
    put64(zip, clen);
    put64(zip, clen);
    g_byte_array_append(zip, (const guint8 *)content, (guint)clen);

    // Central directory entry with the 64-bit sizes, offset and disk start.
    put32(central, 0x02014b50u);
    put16(central, 0x032d);
    put16(central, 45);
    put16(central, 0x0800);
    put16(central, 0);
    put16(central, 0);
    put16(central, 0);
    put32(central, crc);
    put32(central, 0xffffffffu);
    put32(central, 0xffffffffu);
    put16(central, (guint16)nlen);
    put16(central, 32);
    put16(central, 0);
    put16(central, 0xffff);
    put16(central, 0);
    put32(central, 0);
    put32(central, 0xffffffffu);
    g_byte_array_append(central, (const guint8 *)"big.txt", nlen);
    put16(central, 0x0001);
    put16(central, 28);
    put64(central, clen);
    put64(central, clen);
    put64(central, 0);
    put32(central, 0);

    guint64 cd_off = zip->len;
    guint64 cd_size = central->len;
    g_byte_array_append(zip, central->data, central->len);
    g_byte_array_free(central, TRUE);
    guint64 zoff = zip->len;
    put32(zip, 0x06064b50u);
    put64(zip, 44);
    put16(zip, 0x032d);
    put16(zip, 45);
    put32(zip, 0);
    put32(zip, 0);
    put64(zip, 1);
    put64(zip, 1);
    put64(zip, cd_size);
    put64(zip, cd_off);
    put32(zip, 0x07064b50u);
    put32(zip, 0);
    put64(zip, zoff);
    put32(zip, 1);
    put32(zip, 0x06054b50u);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, 0xffff);
    put16(zip, 0xffff);
    put32(zip, 0xffffffffu);
    put32(zip, 0xffffffffu);
    put16(zip, 0);

    char *path = g_build_filename(dir, "zip64.zip", NULL);
    write_bytes(path, zip->data, zip->len);
    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "zip64 opens");
    if (arc != NULL) {
        EXPECT(archive_entry_count(arc) == 1, "zip64 entry count");
        const ArchiveEntry *e = archive_entry(arc, 0);
        EXPECT(e != NULL && strcmp(e->name, "big.txt") == 0 && e->size == clen, "zip64 entry fields");
        char *dest = g_build_filename(dir, "out", NULL);
        EXPECT(archive_extract(arc, dest, &err), "zip64 extracts");
        g_clear_error(&err);
        char *file = g_build_filename(dest, "big.txt", NULL);
        char *got = read_text(file, NULL);
        EXPECT(got != NULL && strcmp(got, content) == 0, "zip64 content");
        g_free(got);
        g_free(file);
        g_free(dest);
        archive_free(arc);
    } else if (err != NULL) {
        fprintf(stderr, "zip64 open error: %s\n", err->message);
    }
    g_clear_error(&err);
    g_free(path);

    // A ZIP64 sentinel without the ZIP64 end record must be refused clearly.
    GByteArray *bad = g_byte_array_new();
    g_byte_array_append(bad, zip->data, (guint)zoff);
    put32(bad, 0x06054b50u);
    put16(bad, 0);
    put16(bad, 0);
    put16(bad, 0xffff);
    put16(bad, 0xffff);
    put32(bad, 0xffffffffu);
    put32(bad, 0xffffffffu);
    put16(bad, 0);
    char *badpath = g_build_filename(dir, "bad64.zip", NULL);
    write_bytes(badpath, bad->data, bad->len);
    g_byte_array_free(bad, TRUE);
    Archive *badarc = archive_open(badpath, &err);
    EXPECT(badarc == NULL, "zip64 without end record refused");
    EXPECT(err != NULL && strstr(err->message, "ZIP64") != NULL, "zip64 missing record error text");
    g_clear_error(&err);
    if (badarc != NULL) archive_free(badarc);
    g_free(badpath);
    g_byte_array_free(zip, TRUE);
    g_free(dir);
}

static void test_encrypted_zipcrypto(void) {
    char *dir = g_dir_make_tmp("search-archive-zc-XXXXXX", NULL);
    EXPECT(dir != NULL, "zipcrypto temp dir");
    if (dir == NULL) return;
    const char *stored = "secret stored content\n";
    const char *packed =
        "A line that compresses well. A line that compresses well. A line that compresses well.\n";
    GByteArray *zip = g_byte_array_new();
    GByteArray *central = g_byte_array_new();
    zip_add_encrypted(zip, central, "secret.txt", (const guint8 *)stored, strlen(stored), 0, 0, FALSE, "geheim");
    zip_add_encrypted(zip, central, "packed.txt", (const guint8 *)packed, strlen(packed), 8, 0x5678, TRUE,
                      "geheim");
    zip_finish(zip, central, 2);
    g_byte_array_free(central, TRUE);
    char *path = g_build_filename(dir, "zc.zip", NULL);
    write_bytes(path, zip->data, zip->len);
    g_byte_array_free(zip, TRUE);

    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "zipcrypto opens for listing");
    if (arc != NULL) {
        EXPECT(archive_is_encrypted(arc), "zipcrypto archive marked encrypted");
        EXPECT(archive_entry(arc, 0)->encrypted, "zipcrypto entry marked encrypted");
        char *dest = g_build_filename(dir, "out", NULL);
        EXPECT(!archive_extract(arc, dest, &err), "zipcrypto requires password");
        EXPECT(err != NULL && strstr(err->message, "password") != NULL, "zipcrypto password error text");
        g_clear_error(&err);
        archive_set_password(arc, "falsch");
        EXPECT(!archive_extract(arc, dest, &err), "zipcrypto wrong password refused");
        EXPECT(err != NULL && strstr(err->message, "password") != NULL, "zipcrypto wrong password error text");
        g_clear_error(&err);
        archive_set_password(arc, "geheim");
        EXPECT(archive_extract(arc, dest, &err), "zipcrypto extracts with password");
        g_clear_error(&err);
        char *f1 = g_build_filename(dest, "secret.txt", NULL);
        char *got1 = read_text(f1, NULL);
        EXPECT(got1 != NULL && strcmp(got1, stored) == 0, "zipcrypto stored content");
        g_free(got1);
        g_free(f1);
        char *f2 = g_build_filename(dest, "packed.txt", NULL);
        char *got2 = read_text(f2, NULL);
        EXPECT(got2 != NULL && strcmp(got2, packed) == 0, "zipcrypto deflated content");
        g_free(got2);
        g_free(f2);
        g_free(dest);
        archive_free(arc);
    } else if (err != NULL) {
        fprintf(stderr, "zipcrypto open error: %s\n", err->message);
    }
    g_clear_error(&err);
    g_free(path);
    g_free(dir);
}

static void test_encrypted_aes(void) {
    char *dir = g_dir_make_tmp("search-archive-aes-XXXXXX", NULL);
    EXPECT(dir != NULL, "aes temp dir");
    if (dir == NULL) return;
    const char *aes256 =
        "AES-256 secret line that compresses well. AES-256 secret line that compresses well.\n";
    const char *aes128 = "AES-128 stored line\n";
    GByteArray *zip = g_byte_array_new();
    GByteArray *central = g_byte_array_new();
    zip_add_aes(zip, central, "aes256.txt", (const guint8 *)aes256, strlen(aes256), 8, 3, 2, "pw-aes");
    zip_add_aes(zip, central, "aes128.txt", (const guint8 *)aes128, strlen(aes128), 0, 1, 1, "pw-aes");
    zip_finish(zip, central, 2);
    g_byte_array_free(central, TRUE);
    char *path = g_build_filename(dir, "aes.zip", NULL);
    write_bytes(path, zip->data, zip->len);
    g_byte_array_free(zip, TRUE);

    GError *err = NULL;
    Archive *arc = archive_open(path, &err);
    EXPECT(arc != NULL, "aes zip opens for listing");
    if (arc != NULL) {
        EXPECT(archive_is_encrypted(arc), "aes archive marked encrypted");
        EXPECT(archive_entry(arc, 0)->encrypted && archive_entry(arc, 1)->encrypted, "aes entries encrypted");
        char *dest = g_build_filename(dir, "out", NULL);
        EXPECT(!archive_extract(arc, dest, &err), "aes requires password");
        EXPECT(err != NULL && strstr(err->message, "password") != NULL, "aes password error text");
        g_clear_error(&err);
        archive_set_password(arc, "wrong");
        EXPECT(!archive_extract(arc, dest, &err), "aes wrong password refused");
        EXPECT(err != NULL && strstr(err->message, "password") != NULL, "aes wrong password error text");
        g_clear_error(&err);
        archive_set_password(arc, "pw-aes");
        EXPECT(archive_extract(arc, dest, &err), "aes extracts with password");
        if (err != NULL) fprintf(stderr, "aes extract error: %s\n", err->message);
        g_clear_error(&err);
        char *f1 = g_build_filename(dest, "aes256.txt", NULL);
        char *got1 = read_text(f1, NULL);
        EXPECT(got1 != NULL && strcmp(got1, aes256) == 0, "aes256 content");
        g_free(got1);
        g_free(f1);
        char *f2 = g_build_filename(dest, "aes128.txt", NULL);
        char *got2 = read_text(f2, NULL);
        EXPECT(got2 != NULL && strcmp(got2, aes128) == 0, "aes128 content");
        g_free(got2);
        g_free(f2);
        g_free(dest);
        archive_free(arc);
    } else if (err != NULL) {
        fprintf(stderr, "aes open error: %s\n", err->message);
    }
    g_clear_error(&err);
    g_free(path);
    g_free(dir);
}

int main(void) {
    test_path_safety();
    test_zip();
    test_zip_traversal();
    test_tar_and_symlink_parent();
    test_zip64();
    test_encrypted_zipcrypto();
    test_encrypted_aes();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("archive: all passed\n");
    return 0;
}
