#include "atrest.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib/gstdio.h>
#include <gio/gio.h>
#include <nettle/gcm.h>

static const guint8 ATREST_MAGIC[ATREST_HEADER_SIZE] = {'S', 'R', 'C', 'H', 'A', 'T', 'R', '1'};

static gboolean fail(GError **error, GIOErrorEnum code, const char *message) {
    g_set_error_literal(error, G_IO_ERROR, code, message);
    return FALSE;
}

gboolean atrest_is_encrypted(const guint8 *data, gsize len) {
    if (data == NULL || len < ATREST_HEADER_SIZE + ATREST_NONCE_SIZE + ATREST_TAG_SIZE) return FALSE;
    return memcmp(data, ATREST_MAGIC, ATREST_HEADER_SIZE) == 0;
}

gboolean atrest_file_is_encrypted(const char *path) {
    if (path == NULL || path[0] == '\0') return FALSE;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return FALSE;
    guint8 header[ATREST_HEADER_SIZE];
    gsize done = 0;
    while (done < sizeof header) {
        ssize_t n = read(fd, header + done, sizeof header - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        done += (gsize)n;
    }
    close(fd);
    return done == sizeof header && memcmp(header, ATREST_MAGIC, sizeof header) == 0;
}

static gboolean random_bytes(guint8 *out, gsize len) {
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return FALSE;
    gboolean ok = TRUE;
    gsize done = 0;
    while (done < len) {
        ssize_t n = read(fd, out + done, len - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = FALSE;
            break;
        }
        if (n == 0) {
            ok = FALSE;
            break;
        }
        done += (gsize)n;
    }
    close(fd);
    return ok;
}

gboolean atrest_key_generate(guint8 key[ATREST_KEY_SIZE], GError **error) {
    if (!random_bytes(key, ATREST_KEY_SIZE))
        return fail(error, G_IO_ERROR_FAILED, "Could not read random bytes for the encryption key.");
    return TRUE;
}

char *atrest_key_to_base64(const guint8 key[ATREST_KEY_SIZE]) {
    return g_base64_encode(key, ATREST_KEY_SIZE);
}

gboolean atrest_key_from_base64(const char *base64, guint8 key[ATREST_KEY_SIZE]) {
    if (base64 == NULL || base64[0] == '\0') return FALSE;
    gsize len = 0;
    guint8 *decoded = g_base64_decode(base64, &len);
    if (decoded == NULL || len != ATREST_KEY_SIZE) {
        g_free(decoded);
        return FALSE;
    }
    memcpy(key, decoded, ATREST_KEY_SIZE);
    g_free(decoded);
    return TRUE;
}

static gboolean write_private(const char *path, const guint8 *data, gsize len, GError **error) {
    char *dir = g_path_get_dirname(path);
    if (g_mkdir_with_parents(dir, 0700) != 0) {
        char *msg = g_strdup_printf("Could not create %s: %s", dir, g_strerror(errno));
        g_free(dir);
        g_set_error_literal(error, G_IO_ERROR, g_io_error_from_errno(errno), msg);
        g_free(msg);
        return FALSE;
    }
    g_chmod(dir, 0700);
    g_free(dir);

    // g_mkstemp creates the temporary file with mode 0600, so the contents are
    // never readable by other users, not even between create and chmod.
    char *tmpl = g_strdup_printf("%s.XXXXXX", path);
    int fd = g_mkstemp(tmpl);
    if (fd < 0) {
        g_set_error(error, G_IO_ERROR, g_io_error_from_errno(errno),
                    "Could not create a temporary file next to %s.", path);
        g_free(tmpl);
        return FALSE;
    }
    gboolean ok = TRUE;
    gsize done = 0;
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = FALSE;
            break;
        }
        done += (gsize)n;
    }
    if (close(fd) != 0) ok = FALSE;
    if (ok) {
        g_chmod(tmpl, 0600);
        if (g_rename(tmpl, path) != 0) ok = FALSE;
    }
    if (!ok) {
        int saved = errno;
        if (g_unlink(tmpl) != 0) {
            // Best effort cleanup of the temporary file.
        }
        g_set_error(error, G_IO_ERROR, g_io_error_from_errno(saved),
                    "Could not write %s: %s", path, g_strerror(saved));
    } else {
        g_chmod(path, 0600);
    }
    g_free(tmpl);
    return ok;
}

gboolean atrest_chmod_private(const char *path) {
    if (path == NULL) return FALSE;
    return g_chmod(path, 0600) == 0;
}

gboolean atrest_mkdir_private(const char *path) {
    if (path == NULL) return FALSE;
    if (g_mkdir_with_parents(path, 0700) != 0) return FALSE;
    return g_chmod(path, 0700) == 0;
}

static void secure_tree_dir(const char *dir) {
    GDir *handle = g_dir_open(dir, 0, NULL);
    if (handle == NULL) return;
    const char *name;
    while ((name = g_dir_read_name(handle)) != NULL) {
        char *child = g_build_filename(dir, name, NULL);
        GStatBuf st;
        if (g_lstat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                g_chmod(child, 0700);
                secure_tree_dir(child);
            } else if (S_ISREG(st.st_mode)) {
                g_chmod(child, 0600);
            }
        }
        g_free(child);
    }
    g_dir_close(handle);
}

void atrest_secure_tree(const char *root) {
    if (root == NULL || root[0] == '\0') return;
    GStatBuf st;
    if (g_lstat(root, &st) != 0) return; // nothing created yet
    if (S_ISDIR(st.st_mode)) {
        g_chmod(root, 0700);
        secure_tree_dir(root);
    } else if (S_ISREG(st.st_mode)) {
        g_chmod(root, 0600);
    }
}

gboolean atrest_key_save_file(const char *keyfile, const guint8 key[ATREST_KEY_SIZE], GError **error) {
    if (keyfile == NULL || keyfile[0] == '\0' || key == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "No key file path.");
    return write_private(keyfile, key, ATREST_KEY_SIZE, error);
}

gboolean atrest_key_load_or_create(const char *keyfile, guint8 key[ATREST_KEY_SIZE],
                                   gboolean *created, GError **error) {
    if (created != NULL) *created = FALSE;
    if (keyfile == NULL || keyfile[0] == '\0' || key == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "No key file path.");

    GStatBuf st;
    if (g_stat(keyfile, &st) == 0) {
        if (!S_ISREG(st.st_mode) || st.st_size != ATREST_KEY_SIZE)
            return fail(error, G_IO_ERROR_INVALID_DATA,
                        "The encryption key file has the wrong size or type.");
        char *contents = NULL;
        gsize len = 0;
        if (!g_file_get_contents(keyfile, &contents, &len, error)) return FALSE;
        if (len != ATREST_KEY_SIZE) {
            g_free(contents);
            return fail(error, G_IO_ERROR_INVALID_DATA, "The encryption key file is truncated.");
        }
        memcpy(key, contents, ATREST_KEY_SIZE);
        g_free(contents);
        g_chmod(keyfile, 0600);
        return TRUE;
    }

    if (!atrest_key_generate(key, error)) return FALSE;
    if (!atrest_key_save_file(keyfile, key, error)) return FALSE;
    if (created != NULL) *created = TRUE;
    return TRUE;
}

static gboolean gcm_seal(const guint8 key[ATREST_KEY_SIZE], const guint8 nonce[ATREST_NONCE_SIZE],
                         const guint8 *plain, gsize len, guint8 *cipher, guint8 tag[ATREST_TAG_SIZE]) {
    struct gcm_aes256_ctx ctx;
    gcm_aes256_set_key(&ctx, key);
    gcm_aes256_set_iv(&ctx, ATREST_NONCE_SIZE, nonce);
    gcm_aes256_update(&ctx, ATREST_HEADER_SIZE, ATREST_MAGIC);
    if (len > 0) gcm_aes256_encrypt(&ctx, len, cipher, plain);
    gcm_aes256_digest(&ctx, ATREST_TAG_SIZE, tag);
    return TRUE;
}

static gboolean gcm_open(const guint8 key[ATREST_KEY_SIZE], const guint8 nonce[ATREST_NONCE_SIZE],
                         const guint8 *cipher, gsize len, const guint8 tag[ATREST_TAG_SIZE],
                         guint8 *plain) {
    struct gcm_aes256_ctx ctx;
    guint8 check[ATREST_TAG_SIZE];
    gcm_aes256_set_key(&ctx, key);
    gcm_aes256_set_iv(&ctx, ATREST_NONCE_SIZE, nonce);
    gcm_aes256_update(&ctx, ATREST_HEADER_SIZE, ATREST_MAGIC);
    if (len > 0) gcm_aes256_decrypt(&ctx, len, plain, cipher);
    gcm_aes256_digest(&ctx, ATREST_TAG_SIZE, check);
    guint8 diff = 0;
    for (gsize i = 0; i < ATREST_TAG_SIZE; i++) diff |= (guint8)(check[i] ^ tag[i]);
    return diff == 0;
}

gboolean atrest_encrypt_data(const guint8 key[ATREST_KEY_SIZE], const guint8 *plain, gsize plain_len,
                             guint8 **out, gsize *out_len, GError **error) {
    if (key == NULL || out == NULL || out_len == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "Invalid encryption arguments.");
    if (plain_len > G_MAXSIZE - ATREST_HEADER_SIZE - ATREST_NONCE_SIZE - ATREST_TAG_SIZE)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "Input is too large to encrypt.");

    gsize total = ATREST_HEADER_SIZE + ATREST_NONCE_SIZE + plain_len + ATREST_TAG_SIZE;
    guint8 *buf = g_malloc(total);
    memcpy(buf, ATREST_MAGIC, ATREST_HEADER_SIZE);
    guint8 *nonce = buf + ATREST_HEADER_SIZE;
    if (!random_bytes(nonce, ATREST_NONCE_SIZE)) {
        g_free(buf);
        return fail(error, G_IO_ERROR_FAILED, "Could not generate a nonce.");
    }
    guint8 *cipher = nonce + ATREST_NONCE_SIZE;
    guint8 *tag = cipher + plain_len;
    gcm_seal(key, nonce, plain ? plain : (const guint8 *)"", plain_len, cipher, tag);
    *out = buf;
    *out_len = total;
    return TRUE;
}

gboolean atrest_decrypt_data(const guint8 key[ATREST_KEY_SIZE], const guint8 *data, gsize data_len,
                             guint8 **out, gsize *out_len, GError **error) {
    if (key == NULL || data == NULL || out == NULL || out_len == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "Invalid decryption arguments.");
    if (!atrest_is_encrypted(data, data_len))
        return fail(error, G_IO_ERROR_INVALID_DATA, "The file is not in the encrypted format.");

    const guint8 *nonce = data + ATREST_HEADER_SIZE;
    const guint8 *cipher = nonce + ATREST_NONCE_SIZE;
    gsize cipher_len = data_len - ATREST_HEADER_SIZE - ATREST_NONCE_SIZE - ATREST_TAG_SIZE;
    const guint8 *tag = cipher + cipher_len;
    guint8 *plain = g_malloc(cipher_len > 0 ? cipher_len : 1);
    if (!gcm_open(key, nonce, cipher, cipher_len, tag, plain)) {
        // Wipe the unauthenticated plaintext before freeing it.
        if (cipher_len > 0) memset(plain, 0, cipher_len);
        g_free(plain);
        return fail(error, G_IO_ERROR_PERMISSION_DENIED,
                    "Could not decrypt: wrong key or the file was modified.");
    }
    *out = plain;
    *out_len = cipher_len;
    return TRUE;
}

gboolean atrest_read_text(const char *path, const guint8 key[ATREST_KEY_SIZE],
                          gboolean decrypt_if_encrypted, char **out, gsize *len, GError **error) {
    if (path == NULL || out == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "No file path.");
    char *contents = NULL;
    gsize contents_len = 0;
    if (!g_file_get_contents(path, &contents, &contents_len, error)) return FALSE;

    if (atrest_is_encrypted((const guint8 *)contents, contents_len)) {
        if (!decrypt_if_encrypted || key == NULL) {
            g_free(contents);
            return fail(error, G_IO_ERROR_PERMISSION_DENIED,
                        "The file is encrypted; enable at-rest encryption and unlock the key first.");
        }
        guint8 *plain = NULL;
        gsize plain_len = 0;
        if (!atrest_decrypt_data(key, (const guint8 *)contents, contents_len, &plain, &plain_len, error)) {
            g_free(contents);
            return FALSE;
        }
        g_free(contents);
        if (plain == NULL) {
            plain = g_malloc(1);
            plain_len = 0;
        } else {
            plain = g_realloc(plain, plain_len + 1);
        }
        plain[plain_len] = '\0';
        *out = (char *)plain;
        if (len != NULL) *len = plain_len;
        return TRUE;
    }

    // Plain text: this includes legacy files written before encryption was
    // switched on. They load unchanged and are sealed on the next save.
    *out = contents;
    if (len != NULL) *len = contents_len;
    return TRUE;
}

gboolean atrest_write_text(const char *path, const char *text, gssize len,
                           const guint8 key[ATREST_KEY_SIZE], gboolean encrypt, GError **error) {
    if (path == NULL || text == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "No file path.");
    gsize plain_len = len < 0 ? strlen(text) : (gsize)len;
    if (!encrypt) {
        return write_private(path, (const guint8 *)text, plain_len, error);
    }
    if (key == NULL)
        return fail(error, G_IO_ERROR_INVALID_ARGUMENT, "No encryption key.");
    guint8 *sealed = NULL;
    gsize sealed_len = 0;
    if (!atrest_encrypt_data(key, (const guint8 *)text, plain_len, &sealed, &sealed_len, error))
        return FALSE;
    gboolean ok = write_private(path, sealed, sealed_len, error);
    g_free(sealed);
    return ok;
}
