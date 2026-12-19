#include "archive.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include <nettle/aes.h>
#include <nettle/hmac.h>
#include <nettle/pbkdf2.h>
#include <nettle/sha1.h>
#include <glib/gstdio.h>

#define ARCHIVE_MAX_BYTES (256u * 1024u * 1024u)
#define ARCHIVE_MAX_OUTPUT (1024u * 1024u * 1024u)

typedef struct {
    ArchiveEntry pub;
    guint method;       // 0 stored, 8 deflate (ZIP)
    gboolean from_tar;
    guint64 local_offset; // ZIP local header offset
    guint64 comp_size;
    guint64 data_offset;  // TAR data offset in tar bytes
    guint32 crc;
    guint16 flags;
    guint16 mod_time;
    gboolean encrypted;   // traditional ZipCrypto or WinZip AES
    gboolean aes;         // WinZip AES (method 99)
    guint16 aes_version;  // 1 = AE-1 (CRC present), 2 = AE-2 (CRC zero)
    guint aes_strength;   // 1 = 128, 2 = 192, 3 = 256 bit
} Entry;

struct Archive {
    gboolean zip;
    gboolean encrypted;
    char *password;
    GBytes *file_bytes;
    GBytes *tar_bytes;
    GPtrArray *entries; // Entry*
};

static Entry *entry_new(const char *name, guint64 size, gboolean is_dir, gboolean is_symlink) {
    Entry *e = g_new0(Entry, 1);
    e->pub.name = g_strdup(name ? name : "");
    e->pub.size = size;
    e->pub.is_dir = is_dir;
    e->pub.is_symlink = is_symlink;
    return e;
}

static void entry_free(gpointer data) {
    Entry *e = data;
    if (e == NULL) return;
    g_free(e->pub.name);
    g_free(e);
}

void archive_free(Archive *archive) {
    if (archive == NULL) return;
    if (archive->file_bytes) g_bytes_unref(archive->file_bytes);
    if (archive->tar_bytes) g_bytes_unref(archive->tar_bytes);
    if (archive->entries) g_ptr_array_unref(archive->entries);
    g_free(archive->password);
    g_free(archive);
}

gboolean archive_is_encrypted(const Archive *archive) {
    return archive != NULL && archive->encrypted;
}

void archive_set_password(Archive *archive, const char *password) {
    if (archive == NULL) return;
    g_free(archive->password);
    archive->password = g_strdup(password != NULL ? password : "");
}

guint archive_entry_count(const Archive *archive) {
    return archive && archive->entries ? archive->entries->len : 0;
}

const ArchiveEntry *archive_entry(const Archive *archive, guint index) {
    if (archive == NULL || archive->entries == NULL || index >= archive->entries->len) return NULL;
    Entry *e = g_ptr_array_index(archive->entries, index);
    return &e->pub;
}

static guint16 rd16(const guint8 *p) {
    return (guint16)(p[0] | ((guint16)p[1] << 8));
}

static guint32 rd32(const guint8 *p) {
    return (guint32)p[0] | ((guint32)p[1] << 8) | ((guint32)p[2] << 16) | ((guint32)p[3] << 24);
}

static guint64 rd64(const guint8 *p) {
    return (guint64)rd32(p) | ((guint64)rd32(p + 4) << 32);
}

static char *decode_name(const guint8 *raw, gsize len, gboolean utf8_flag) {
    if (memchr(raw, 0, len) != NULL) return NULL;
    if (utf8_flag || g_utf8_validate((const gchar *)raw, (gssize)len, NULL))
        return g_strndup((const gchar *)raw, len);
    char *out = g_convert((const gchar *)raw, (gssize)len, "UTF-8", "ISO-8859-1", NULL, NULL, NULL);
    if (out == NULL) out = g_strndup((const gchar *)raw, len);
    return out;
}

static gboolean parse_zip(Archive *arc, const guint8 *data, gsize len, GError **error) {
    if (len < 22) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "ZIP file is too short");
        return FALSE;
    }
    gsize min = len > 65557 ? len - 65557 : 0;
    gint64 eocd = -1;
    for (gsize pos = len - 22; ; pos--) {
        if (pos + 22 <= len && rd32(data + pos) == 0x06054b50u) {
            guint16 comment = rd16(data + pos + 20);
            if (pos + 22 + comment <= len) {
                eocd = (gint64)pos;
                break;
            }
        }
        if (pos == min) break;
    }
    if (eocd < 0) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "ZIP end record not found");
        return FALSE;
    }
    const guint8 *e = data + eocd;
    guint16 disk = rd16(e + 4), cd_disk = rd16(e + 6);
    guint64 count = rd16(e + 10);
    guint64 cd_size = rd32(e + 12), cd_off = rd32(e + 16);
    if (disk != 0 || cd_disk != 0) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "multi-disk ZIP archives are not supported");
        return FALSE;
    }
    // ZIP64: the locator sits directly before the classic end record and
    // points at the ZIP64 end record with 64-bit counts, size and offset.
    gboolean zip64_needed = count == 0xffffu || cd_size == 0xffffffffu || cd_off == 0xffffffffu;
    if (eocd >= 20 && rd32(data + eocd - 20) == 0x07064b50u) {
        const guint8 *loc = data + eocd - 20;
        guint32 loc_disk = rd32(loc + 4);
        guint64 zoff = rd64(loc + 8);
        guint32 loc_total = rd32(loc + 16);
        if (loc_disk != 0 || loc_total > 1) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "multi-disk ZIP64 archives are not supported");
            return FALSE;
        }
        if (zoff > len || len - zoff < 56 || rd32(data + zoff) != 0x06064b50u) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "corrupt ZIP64 end record");
            return FALSE;
        }
        const guint8 *z = data + zoff;
        guint32 z_disk = rd32(z + 16), z_cd_disk = rd32(z + 20);
        if (z_disk != 0 || z_cd_disk != 0) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "multi-disk ZIP64 archives are not supported");
            return FALSE;
        }
        count = rd64(z + 32);
        cd_size = rd64(z + 40);
        cd_off = rd64(z + 48);
    } else if (zip64_needed) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "ZIP64 end record not found");
        return FALSE;
    }
    if (cd_off > len || cd_size > len - cd_off) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "ZIP central directory out of range");
        return FALSE;
    }
    gsize pos = (gsize)cd_off, end = (gsize)(cd_off + cd_size);
    for (guint64 i = 0; i < count; i++) {
        if (pos + 46 > end || rd32(data + pos) != 0x02014b50u) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "corrupt ZIP central directory");
            return FALSE;
        }
        const guint8 *c = data + pos;
        guint16 flags = rd16(c + 8);
        guint method = rd16(c + 10);
        guint16 mod_time = rd16(c + 12);
        guint32 crc = rd32(c + 16);
        guint64 comp_size = rd32(c + 20);
        guint64 uncomp_size = rd32(c + 24);
        guint16 nlen = rd16(c + 28), elen = rd16(c + 30), clen = rd16(c + 32);
        guint16 disk_start = rd16(c + 34);
        guint32 attrs = rd32(c + 38);
        guint64 local_off = rd32(c + 42);
        if (pos + 46 + nlen + elen + clen > end) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated ZIP entry");
            return FALSE;
        }
        if (disk_start != 0 && disk_start != 0xffffu) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "multi-disk ZIP archives are not supported");
            return FALSE;
        }
        // Extra fields: 0x0001 carries the ZIP64 sizes/offset; 0x9901 marks
        // WinZip AES encryption (version, "AE", strength, real method).
        const guint8 *extra = c + 46 + nlen;
        gsize xpos = 0;
        gboolean has_aes = FALSE;
        guint16 aes_version = 0;
        guint aes_strength = 0;
        guint aes_method = 0;
        while (xpos + 4 <= elen) {
            guint16 id = rd16(extra + xpos), sz = rd16(extra + xpos + 2);
            if (xpos + 4 + sz > elen) break;
            const guint8 *x = extra + xpos + 4;
            if (id == 0x0001) {
                gsize xo = 0;
                if (uncomp_size == 0xffffffffu && xo + 8 <= sz) {
                    uncomp_size = rd64(x + xo);
                    xo += 8;
                }
                if (comp_size == 0xffffffffu && xo + 8 <= sz) {
                    comp_size = rd64(x + xo);
                    xo += 8;
                }
                if (local_off == 0xffffffffu && xo + 8 <= sz) {
                    local_off = rd64(x + xo);
                    xo += 8;
                }
                if (disk_start == 0xffffu && xo + 4 <= sz) {
                    if (rd32(x + xo) != 0) {
                        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                                    "multi-disk ZIP archives are not supported");
                        return FALSE;
                    }
                    xo += 4;
                }
            } else if (id == 0x9901 && sz >= 7) {
                aes_version = rd16(x);
                if (x[2] == 'A' && x[3] == 'E') {
                    aes_strength = x[4];
                    aes_method = rd16(x + 5);
                    has_aes = TRUE;
                }
            }
            xpos += 4 + sz;
        }
        char *name = decode_name(c + 46, nlen, (flags & (1u << 11)) != 0);
        if (name == NULL || name[0] == '\0') {
            g_free(name);
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "invalid ZIP entry name");
            return FALSE;
        }
        gboolean is_dir = name[strlen(name) - 1] == '/';
        guint32 unix_mode = attrs >> 16;
        gboolean is_symlink = !is_dir && S_ISLNK(unix_mode);
        gboolean encrypted = (flags & 1u) != 0;
        gboolean aes = FALSE;
        if (method == 99) {
            if (!has_aes || aes_strength < 1 || aes_strength > 3) {
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsupported AES ZIP entry %s", name);
                g_free(name);
                return FALSE;
            }
            aes = TRUE;
            encrypted = TRUE;
            method = aes_method;
        }
        if (encrypted) arc->encrypted = TRUE;
        Entry *ent = entry_new(name, uncomp_size, is_dir, is_symlink);
        ent->pub.encrypted = encrypted;
        ent->method = method;
        ent->from_tar = FALSE;
        ent->local_offset = local_off;
        ent->comp_size = comp_size;
        ent->crc = crc;
        ent->flags = flags;
        ent->mod_time = mod_time;
        ent->encrypted = encrypted;
        ent->aes = aes;
        ent->aes_version = aes_version;
        ent->aes_strength = aes_strength;
        g_ptr_array_add(arc->entries, ent);
        g_free(name);
        pos += 46 + nlen + elen + clen;
    }
    return TRUE;
}

static GByteArray *gunzip_data(const guint8 *in, gsize in_len, GError **error) {
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "zlib init failed");
        return NULL;
    }
    if (in_len > G_MAXUINT) {
        inflateEnd(&z);
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "compressed archive too large");
        return NULL;
    }
    z.next_in = (Bytef *)in;
    z.avail_in = (uInt)in_len;
    GByteArray *out = g_byte_array_new();
    guint8 chunk[65536];
    int ret;
    do {
        z.next_out = chunk;
        z.avail_out = sizeof(chunk);
        ret = inflate(&z, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&z);
            g_byte_array_free(out, TRUE);
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "corrupt gzip stream");
            return NULL;
        }
        gsize have = sizeof(chunk) - z.avail_out;
        if (out->len + have > ARCHIVE_MAX_BYTES) {
            inflateEnd(&z);
            g_byte_array_free(out, TRUE);
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "archive expands too large");
            return NULL;
        }
        g_byte_array_append(out, chunk, (guint)have);
    } while (ret != Z_STREAM_END);
    inflateEnd(&z);
    return out;
}

static guint64 parse_tar_num(const guint8 *field, gsize len) {
    if (len > 0 && (field[0] & 0x80)) {
        // GNU base-256 encoding.
        guint64 v = 0;
        for (gsize i = 1; i < len; i++) v = (v << 8) | field[i];
        return v;
    }
    guint64 v = 0;
    gsize i = 0;
    while (i < len && (field[i] == ' ' || field[i] == '\0')) i++;
    for (; i < len && field[i] >= '0' && field[i] <= '7'; i++) v = (v << 3) | (guint64)(field[i] - '0');
    return v;
}

static gboolean tar_checksum_ok(const guint8 *h) {
    guint64 stored = parse_tar_num(h + 148, 8);
    guint64 sum = 0;
    for (int i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? (guint8)' ' : h[i];
    return stored == sum;
}

static gboolean parse_tar(Archive *arc, const guint8 *data, gsize len, GError **error) {
    if (len < 512) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "not a TAR archive");
        return FALSE;
    }
    gsize pos = 0;
    char *longname = NULL;
    guint added = 0;
    while (pos + 512 <= len) {
        const guint8 *h = data + pos;
        gboolean zero = TRUE;
        for (int i = 0; i < 512; i++)
            if (h[i] != 0) {
                zero = FALSE;
                break;
            }
        if (zero) break;
        if (memcmp(h + 257, "ustar", 5) != 0 && !tar_checksum_ok(h)) {
            g_free(longname);
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "corrupt TAR header");
            return FALSE;
        }
        guint64 size = parse_tar_num(h + 124, 12);
        char type = (char)h[156];
        gsize data_off = pos + 512;
        if (size > ARCHIVE_MAX_BYTES || data_off + size > len) {
            g_free(longname);
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated TAR entry");
            return FALSE;
        }
        if (type == 'L') {
            g_free(longname);
            longname = g_strndup((const gchar *)data + data_off, (gsize)size);
            gsize skip = ((gsize)size + 511) & ~(gsize)511;
            pos = data_off + skip;
            continue;
        }
        if (type == 'x' || type == 'g' || type == 'K') {
            gsize skip = ((gsize)size + 511) & ~(gsize)511;
            pos = data_off + skip;
            continue;
        }
        char *name = NULL;
        if (longname != NULL && longname[0]) {
            name = g_strdup(longname);
        } else {
            char raw[256];
            gsize nlen = strnlen((const char *)h, 100);
            gsize plen = memcmp(h + 257, "ustar", 5) == 0 ? strnlen((const char *)h + 345, 155) : 0;
            if (plen > 0)
                g_snprintf(raw, sizeof(raw), "%.*s/%.*s", (int)plen, (const char *)h + 345, (int)nlen, (const char *)h);
            else
                g_snprintf(raw, sizeof(raw), "%.*s", (int)nlen, (const char *)h);
            name = g_strdup(raw);
        }
        g_free(longname);
        longname = NULL;
        gboolean is_dir = type == '5';
        gboolean is_symlink = type == '2' || type == '1';
        if (name != NULL && name[0] && (type == '0' || type == '\0' || type == '5' || type == '2' || type == '1' || type == '7')) {
            Entry *ent = entry_new(name, size, is_dir, is_symlink);
            ent->from_tar = TRUE;
            ent->data_offset = data_off;
            ent->method = 0;
            g_ptr_array_add(arc->entries, ent);
            added++;
        }
        g_free(name);
        gsize skip = ((gsize)size + 511) & ~(gsize)511;
        if (data_off + skip < data_off) break;
        pos = data_off + skip;
    }
    if (added == 0) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "empty or unsupported TAR archive");
        return FALSE;
    }
    return TRUE;
}

Archive *archive_open(const char *path, GError **error) {
    gchar *contents = NULL;
    gsize len = 0;
    if (path == NULL || path[0] == '\0') {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "no archive path");
        return NULL;
    }
    if (!g_file_get_contents(path, &contents, &len, error)) return NULL;
    if (len == 0 || len > ARCHIVE_MAX_BYTES) {
        g_free(contents);
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "archive is empty or too large");
        return NULL;
    }
    Archive *arc = g_new0(Archive, 1);
    arc->entries = g_ptr_array_new_with_free_func(entry_free);
    guint8 *data = (guint8 *)contents;
    gboolean is_zip = (len >= 4 && data[0] == 'P' && data[1] == 'K') || len >= 22;
    if (is_zip) {
        // Only treat as ZIP when the end record is actually present.
        gsize min = len > 65557 ? len - 65557 : 0;
        gboolean found_eocd = FALSE;
        for (gsize pos = len - 22; ; pos--) {
            if (pos + 22 <= len && rd32(data + pos) == 0x06054b50u) {
                found_eocd = TRUE;
                break;
            }
            if (pos == min) break;
        }
        if (found_eocd) {
            arc->zip = TRUE;
            arc->file_bytes = g_bytes_new_take(contents, len);
            GError *local = NULL;
            if (parse_zip(arc, data, len, &local)) return arc;
            archive_free(arc);
            if (local != NULL) {
                g_propagate_error(error, local);
            } else {
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "not a valid ZIP archive");
            }
            return NULL;
        }
    }
    if (len >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        GError *local = NULL;
        GByteArray *un = gunzip_data(data, len, &local);
        if (un == NULL) {
            archive_free(arc);
            g_free(contents);
            g_propagate_error(error, local);
            return NULL;
        }
        arc->file_bytes = g_bytes_new_take(contents, len);
        arc->tar_bytes = g_byte_array_free_to_bytes(un);
        if (parse_tar(arc, g_bytes_get_data(arc->tar_bytes, NULL), g_bytes_get_size(arc->tar_bytes), error)) return arc;
        archive_free(arc);
        return NULL;
    }
    arc->zip = FALSE;
    arc->file_bytes = g_bytes_new_take(contents, len);
    arc->tar_bytes = g_bytes_ref(arc->file_bytes);
    if (parse_tar(arc, data, len, error)) return arc;
    archive_free(arc);
    return NULL;
}

gboolean archive_path_is_safe(const char *entry_name) {
    if (entry_name == NULL || entry_name[0] == '\0') return FALSE;
    if (entry_name[0] == '/' || entry_name[0] == '\\') return FALSE;
    gsize len = strlen(entry_name);
    for (gsize i = 0; i < len; i++) {
        unsigned char c = (unsigned char)entry_name[i];
        if (c < 0x20 || c == 0x7f || c == '\\') return FALSE;
    }
    const char *p = entry_name;
    const char *end = entry_name + len;
    while (p < end) {
        const char *slash = memchr(p, '/', (gsize)(end - p));
        gsize clen = slash ? (gsize)(slash - p) : (gsize)(end - p);
        if (clen == 0) {
            // A single trailing slash marks a directory; empty components
            // elsewhere (leading slash or "a//b") are refused.
            if (slash && slash == end - 1) return TRUE;
            return FALSE;
        }
        if ((clen == 1 && p[0] == '.') || (clen == 2 && p[0] == '.' && p[1] == '.')) return FALSE;
        if (p == entry_name && memchr(p, ':', clen) != NULL) return FALSE; // C: drive
        if (!slash) break;
        p = slash + 1;
        if (p == end) return TRUE;
    }
    return TRUE;
}

char *archive_safe_target(const char *dest_dir, const char *entry_name, GError **error) {
    if (!archive_path_is_safe(entry_name)) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsafe archive path: %s", entry_name ? entry_name : "");
        return NULL;
    }
    if (dest_dir == NULL || dest_dir[0] == '\0') {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "no destination folder");
        return NULL;
    }
    gsize len = strlen(entry_name);
    while (len > 0 && entry_name[len - 1] == '/') len--;
    if (len == 0) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "empty archive path");
        return NULL;
    }
    char *rel = g_strndup(entry_name, len);
    char *base = g_canonicalize_filename(dest_dir, NULL);
    char *joined = g_build_filename(base, rel, NULL);
    char *canon = g_canonicalize_filename(joined, NULL);
    g_free(joined);
    g_free(rel);
    char *prefix = g_strdup_printf("%s%c", base, G_DIR_SEPARATOR);
    gboolean inside = strcmp(canon, base) == 0 || g_str_has_prefix(canon, prefix);
    g_free(prefix);
    g_free(base);
    if (!inside) {
        g_free(canon);
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "archive path escapes destination");
        return NULL;
    }
    return canon;
}

static gboolean ensure_dir(const char *path, GError **error) {
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (S_ISLNK(st.st_mode)) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "refusing symlinked folder %s", path);
            return FALSE;
        }
        if (!S_ISDIR(st.st_mode)) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_NOTDIR, "%s is not a folder", path);
            return FALSE;
        }
        return TRUE;
    }
    if (errno != ENOENT) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "cannot inspect %s", path);
        return FALSE;
    }
    if (g_mkdir(path, 0755) != 0 && errno != EEXIST) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "cannot create %s", path);
        return FALSE;
    }
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsafe folder %s", path);
        return FALSE;
    }
    return TRUE;
}

static gboolean ensure_parents(const char *base, const char *rel, GError **error) {
    char *copy = g_strdup(rel);
    char **parts = g_strsplit(copy, "/", -1);
    gboolean ok = TRUE;
    char *cur = g_strdup(base);
    for (guint i = 0; parts[i] != NULL; i++) {
        if (parts[i][0] == '\0') break;
        if (parts[i + 1] == NULL) break; // last component is the file/folder itself
        char *next = g_build_filename(cur, parts[i], NULL);
        g_free(cur);
        cur = next;
        if (!ensure_dir(cur, error)) {
            ok = FALSE;
            break;
        }
    }
    g_free(cur);
    g_strfreev(parts);
    g_free(copy);
    return ok;
}

static guint aes_salt_len(guint strength) {
    return strength == 1 ? 8 : strength == 2 ? 12 : 16;
}

static guint aes_key_len(guint strength) {
    return strength == 1 ? 16 : strength == 2 ? 24 : 32;
}

// WinZip AES uses AES-CTR with a 128-bit little-endian block counter that
// starts at 1 for every entry.
static void aes_ctr_crypt(const guint8 *key, guint key_len, const guint8 *in, guint8 *out, gsize len) {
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

static guint8 *aes_decrypt_entry(const guint8 *comp, gsize comp_len, const Entry *ent, const char *password,
                                 gsize *plain_len, GError **error) {
    guint key_len = aes_key_len(ent->aes_strength);
    guint salt_len = aes_salt_len(ent->aes_strength);
    if (comp_len < salt_len + 2 + 10) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated AES ZIP entry %s", ent->pub.name);
        return NULL;
    }
    const guint8 *salt = comp;
    const guint8 *pverify = comp + salt_len;
    gsize cipher_len = comp_len - salt_len - 2 - 10;
    const guint8 *cipher = comp + salt_len + 2;
    const guint8 *auth = cipher + cipher_len;
    guint8 derived[2 * 32 + 2];
    pbkdf2_hmac_sha1(strlen(password), (const guint8 *)password, 1000, salt_len, salt, 2 * key_len + 2,
                     derived);
    const guint8 *enc_key = derived;
    const guint8 *mac_key = derived + key_len;
    const guint8 *pv = derived + 2 * key_len;
    if (pv[0] != pverify[0] || pv[1] != pverify[1]) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_ACCES, "wrong password for encrypted ZIP entry %s",
                    ent->pub.name);
        return NULL;
    }
    struct hmac_sha1_ctx hctx;
    hmac_sha1_set_key(&hctx, key_len, mac_key);
    hmac_sha1_update(&hctx, cipher_len, cipher);
    guint8 digest[SHA1_DIGEST_SIZE];
    hmac_sha1_digest(&hctx, sizeof(digest), digest);
    if (memcmp(digest, auth, 10) != 0) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                    "wrong password or corrupt encrypted ZIP entry %s", ent->pub.name);
        return NULL;
    }
    guint8 *out = g_malloc(cipher_len + 1);
    aes_ctr_crypt(enc_key, key_len, cipher, out, cipher_len);
    out[cipher_len] = '\0';
    *plain_len = cipher_len;
    return out;
}

typedef struct {
    guint32 k0, k1, k2;
} ZipCryptoState;

// ZipCrypto updates its keys with the bare CRC-32 table step, not the
// complemented crc32() API result.
static guint32 zipcrypto_crc_table[256];
static gboolean zipcrypto_crc_ready = FALSE;

static void zipcrypto_init_crc(void) {
    if (zipcrypto_crc_ready) return;
    for (guint i = 0; i < 256; i++) {
        guint32 c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        zipcrypto_crc_table[i] = c;
    }
    zipcrypto_crc_ready = TRUE;
}

static guint32 zipcrypto_crc32_byte(guint32 crc, guint8 c) {
    return (crc >> 8) ^ zipcrypto_crc_table[(crc ^ c) & 0xffu];
}

static void zipcrypto_update(ZipCryptoState *s, guint8 c) {
    s->k0 = zipcrypto_crc32_byte(s->k0, c);
    s->k1 = (s->k1 + (s->k0 & 0xffu)) * 134775813u + 1u;
    guint8 hi = (guint8)(s->k1 >> 24);
    s->k2 = zipcrypto_crc32_byte(s->k2, hi);
}

static guint8 zipcrypto_keystream(const ZipCryptoState *s) {
    guint32 t = (s->k2 | 2u) & 0xffffu;
    return (guint8)((t * (t ^ 1u)) >> 8);
}

static guint8 *zipcrypto_decrypt(const guint8 *comp, gsize comp_len, const Entry *ent, const char *password,
                                 gsize *plain_len, GError **error) {
    if (comp_len < 12) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated encrypted ZIP entry %s", ent->pub.name);
        return NULL;
    }
    zipcrypto_init_crc();
    ZipCryptoState st = {0x12345678u, 0x23456789u, 0x34567890u};
    for (gsize i = 0; password[i] != '\0'; i++) zipcrypto_update(&st, (guint8)password[i]);
    guint8 header[12];
    for (int i = 0; i < 12; i++) {
        guint8 p = comp[i] ^ zipcrypto_keystream(&st);
        zipcrypto_update(&st, p);
        header[i] = p;
    }
    // The last header byte is the high CRC byte, or the high byte of the DOS
    // modification time when a data descriptor follows the entry.
    guint8 check = (ent->flags & 8u) ? (guint8)(ent->mod_time >> 8) : (guint8)(ent->crc >> 24);
    if (header[11] != check) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_ACCES, "wrong password for encrypted ZIP entry %s",
                    ent->pub.name);
        return NULL;
    }
    gsize n = comp_len - 12;
    guint8 *out = g_malloc(n + 1);
    for (gsize i = 0; i < n; i++) {
        guint8 p = comp[12 + i] ^ zipcrypto_keystream(&st);
        zipcrypto_update(&st, p);
        out[i] = p;
    }
    out[n] = '\0';
    *plain_len = n;
    return out;
}

static char *zip_decompress_payload(const Entry *ent, const guint8 *payload, gsize payload_len, gsize *out_len,
                                    GError **error) {
    if (ent->pub.size > ARCHIVE_MAX_BYTES) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "entry too large: %s", ent->pub.name);
        return NULL;
    }
    char *out = NULL;
    if (ent->method == 0) {
        if ((guint64)payload_len != ent->pub.size) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "stored ZIP size mismatch for %s", ent->pub.name);
            return NULL;
        }
        out = g_malloc((gsize)ent->pub.size + 1);
        if (ent->pub.size) memcpy(out, payload, (size_t)ent->pub.size);
        out[ent->pub.size] = '\0';
        *out_len = (gsize)ent->pub.size;
    } else if (ent->method == 8) {
        if (payload_len > G_MAXUINT || ent->pub.size > G_MAXUINT) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "ZIP entry too large for inflate");
            return NULL;
        }
        out = g_malloc((gsize)ent->pub.size + 1);
        out[ent->pub.size] = '\0';
        if (ent->pub.size == 0) {
            *out_len = 0;
        } else {
            z_stream z;
            memset(&z, 0, sizeof(z));
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
                g_free(out);
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "zlib init failed");
                return NULL;
            }
            z.next_in = (Bytef *)payload;
            z.avail_in = (uInt)payload_len;
            z.next_out = (Bytef *)out;
            z.avail_out = (uInt)ent->pub.size;
            int ret = inflate(&z, Z_FINISH);
            guint64 produced = z.total_out;
            inflateEnd(&z);
            if ((ret != Z_STREAM_END && !(ret == Z_OK && produced == ent->pub.size)) ||
                produced != ent->pub.size) {
                g_free(out);
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "corrupt deflate data for %s", ent->pub.name);
                return NULL;
            }
            *out_len = (gsize)ent->pub.size;
        }
    } else {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsupported ZIP method %u for %s", ent->method,
                    ent->pub.name);
        return NULL;
    }
    return out;
}

static char *zip_entry_data(const Archive *arc, const Entry *ent, gsize *out_len, GError **error) {
    const guint8 *data = g_bytes_get_data(arc->file_bytes, NULL);
    gsize len = g_bytes_get_size(arc->file_bytes);
    guint64 off = ent->local_offset;
    if (off > len || len - off < 30 || rd32(data + off) != 0x04034b50u) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "bad ZIP local header for %s", ent->pub.name);
        return NULL;
    }
    guint16 nlen = rd16(data + off + 26), elen = rd16(data + off + 28);
    guint64 start = off + 30 + nlen + elen;
    if (start > len || ent->comp_size > len - start) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated ZIP data for %s", ent->pub.name);
        return NULL;
    }
    if (ent->pub.size > ARCHIVE_MAX_BYTES) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "entry too large: %s", ent->pub.name);
        return NULL;
    }
    const guint8 *comp = data + start;
    gsize comp_len = (gsize)ent->comp_size;
    const guint8 *payload = comp;
    gsize payload_len = comp_len;
    gboolean check_crc = TRUE;
    guint8 *decrypted = NULL;
    if (ent->encrypted) {
        if (ent->flags & (1u << 6)) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsupported ZIP strong encryption for %s",
                        ent->pub.name);
            return NULL;
        }
        if (arc->password == NULL || arc->password[0] == '\0') {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_ACCES, "encrypted ZIP entry requires a password: %s",
                        ent->pub.name);
            return NULL;
        }
        if (ent->aes) {
            decrypted = aes_decrypt_entry(comp, comp_len, ent, arc->password, &payload_len, error);
            if (decrypted == NULL) return NULL;
            check_crc = ent->aes_version == 1;
        } else {
            decrypted = zipcrypto_decrypt(comp, comp_len, ent, arc->password, &payload_len, error);
            if (decrypted == NULL) return NULL;
        }
        payload = decrypted;
    }
    char *out = zip_decompress_payload(ent, payload, payload_len, out_len, error);
    g_free(decrypted);
    if (out == NULL) return NULL;
    if (check_crc) {
        guint32 crc = (guint32)crc32(0L, Z_NULL, 0);
        crc = (guint32)crc32(crc, (const Bytef *)out, (uInt)*out_len);
        if (crc != ent->crc) {
            g_free(out);
            if (ent->encrypted)
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "wrong password or CRC mismatch for %s",
                            ent->pub.name);
            else
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "CRC mismatch for %s", ent->pub.name);
            return NULL;
        }
    }
    return out;
}

gboolean archive_extract(Archive *archive, const char *dest_dir, GError **error) {
    if (archive == NULL || dest_dir == NULL || dest_dir[0] == '\0') {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "missing archive or destination");
        return FALSE;
    }
    if (g_mkdir_with_parents(dest_dir, 0755) != 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "cannot create %s", dest_dir);
        return FALSE;
    }
    // Refuse the whole archive before writing anything when an entry would
    // escape the destination; a malicious entry must not leave partial files.
    for (guint i = 0; i < archive->entries->len; i++) {
        Entry *ent = g_ptr_array_index(archive->entries, i);
        if (!archive_path_is_safe(ent->pub.name)) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsafe archive path: %s", ent->pub.name);
            return FALSE;
        }
    }
    char *base = g_canonicalize_filename(dest_dir, NULL);
    guint64 total = 0;
    gboolean ok = TRUE;
    for (guint i = 0; i < archive->entries->len && ok; i++) {
        Entry *ent = g_ptr_array_index(archive->entries, i);
        if (!archive_path_is_safe(ent->pub.name)) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "unsafe archive path: %s", ent->pub.name);
            ok = FALSE;
            break;
        }
        if (ent->pub.is_symlink) continue; // never create links from an archive
        gsize nlen = strlen(ent->pub.name);
        while (nlen > 0 && ent->pub.name[nlen - 1] == '/') nlen--;
        char *rel = g_strndup(ent->pub.name, nlen);
        char *target = archive_safe_target(base, ent->pub.name, error);
        if (target == NULL) {
            g_free(rel);
            ok = FALSE;
            break;
        }
        if (ent->pub.is_dir) {
            if (!ensure_dir(target, error)) ok = FALSE;
            g_free(target);
            g_free(rel);
            continue;
        }
        if (ent->pub.size > ARCHIVE_MAX_OUTPUT || total + ent->pub.size > ARCHIVE_MAX_OUTPUT) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "archive extraction exceeds size limit");
            g_free(target);
            g_free(rel);
            ok = FALSE;
            break;
        }
        if (!ensure_parents(base, rel, error)) {
            g_free(target);
            g_free(rel);
            ok = FALSE;
            break;
        }
        GError *local = NULL;
        gsize data_len = 0;
        char *data = NULL;
        if (ent->from_tar) {
            const guint8 *tar = g_bytes_get_data(archive->tar_bytes, NULL);
            gsize tlen = g_bytes_get_size(archive->tar_bytes);
            if (ent->data_offset + ent->pub.size > tlen) {
                g_set_error(&local, G_FILE_ERROR, G_FILE_ERROR_INVAL, "truncated TAR data for %s", ent->pub.name);
            } else {
                data = g_malloc((gsize)ent->pub.size + 1);
                if (ent->pub.size) memcpy(data, tar + ent->data_offset, (size_t)ent->pub.size);
                data[ent->pub.size] = '\0';
                data_len = (gsize)ent->pub.size;
            }
        } else {
            data = zip_entry_data(archive, ent, &data_len, &local);
        }
        if (data == NULL) {
            g_propagate_error(error, local);
            g_free(target);
            g_free(rel);
            ok = FALSE;
            break;
        }
        struct stat st;
        if (lstat(target, &st) == 0) {
            if (S_ISLNK(st.st_mode) || S_ISDIR(st.st_mode)) {
                g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "refusing to overwrite %s", target);
                g_free(data);
                g_free(target);
                g_free(rel);
                ok = FALSE;
                break;
            }
        }
        int fd = open(target, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
        if (fd < 0) {
            g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "cannot write %s", target);
            g_free(data);
            g_free(target);
            g_free(rel);
            ok = FALSE;
            break;
        }
        gsize written = 0;
        while (written < data_len) {
            ssize_t n = write(fd, data + written, data_len - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno), "write failed for %s", target);
                ok = FALSE;
                break;
            }
            written += (gsize)n;
        }
        close(fd);
        if (!ok) unlink(target);
        total += data_len;
        g_free(data);
        g_free(target);
        g_free(rel);
    }
    g_free(base);
    return ok;
}
