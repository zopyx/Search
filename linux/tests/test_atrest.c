#include "atrest.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static mode_t mode_of(const char *path) {
    GStatBuf st;
    if (g_stat(path, &st) != 0) return 0;
    return st.st_mode & 0777;
}

static gboolean contains_bytes(const guint8 *hay, gsize hay_len, const char *needle, gsize needle_len) {
    if (needle_len == 0) return TRUE;
    if (hay_len < needle_len) return FALSE;
    for (gsize i = 0; i + needle_len <= hay_len; i++) {
        if (memcmp(hay + i, needle, needle_len) == 0) return TRUE;
    }
    return FALSE;
}

static guint8 *copy_bytes(const guint8 *data, gsize len) {
    guint8 *copy = g_malloc(len);
    memcpy(copy, data, len);
    return copy;
}

int main(void) {
    char *dir = g_dir_make_tmp("search-atrest-XXXXXX", NULL);
    EXPECT(dir != NULL, "temp dir");

    guint8 key[ATREST_KEY_SIZE];
    for (guint i = 0; i < ATREST_KEY_SIZE; i++) key[i] = (guint8)(i * 7 + 3);
    guint8 other[ATREST_KEY_SIZE];
    memcpy(other, key, sizeof key);
    other[0] ^= 0xff;

    // ── AES-256-GCM buffer round trip ─────────────────────────────────────
    const char *message = "https://example.com/private?q=secret\n";
    guint8 *sealed = NULL;
    gsize sealed_len = 0;
    GError *error = NULL;
    EXPECT(atrest_encrypt_data(key, (const guint8 *)message, strlen(message), &sealed, &sealed_len, &error),
           "encrypt buffer");
    EXPECT(error == NULL, "no encrypt error");
    EXPECT(atrest_is_encrypted(sealed, sealed_len), "sealed buffer has header");
    EXPECT(sealed_len == ATREST_HEADER_SIZE + ATREST_NONCE_SIZE + strlen(message) + ATREST_TAG_SIZE,
           "sealed length includes header, nonce and tag");
    EXPECT(sealed_len > strlen(message), "sealed buffer at least as long as plain");
    EXPECT(!contains_bytes(sealed, sealed_len, message, strlen(message)), "plaintext not in sealed buffer");

    guint8 *opened = NULL;
    gsize opened_len = 0;
    EXPECT(atrest_decrypt_data(key, sealed, sealed_len, &opened, &opened_len, &error), "decrypt buffer");
    EXPECT(opened_len == strlen(message), "decrypted length");
    EXPECT(opened != NULL && memcmp(opened, message, opened_len) == 0, "decrypted content matches");
    g_free(opened);

    // A second seal with the same key uses a fresh nonce.
    guint8 *sealed2 = NULL;
    gsize sealed2_len = 0;
    EXPECT(atrest_encrypt_data(key, (const guint8 *)message, strlen(message), &sealed2, &sealed2_len, NULL),
           "encrypt again");
    EXPECT(sealed2_len == sealed_len, "same sealed length");
    EXPECT(memcmp(sealed + ATREST_HEADER_SIZE, sealed2 + ATREST_HEADER_SIZE, ATREST_NONCE_SIZE) != 0,
           "random nonce differs");
    EXPECT(memcmp(sealed, sealed2, sealed_len) != 0, "ciphertext differs");
    g_free(sealed2);

    // Wrong key is rejected.
    opened = NULL;
    opened_len = 0;
    EXPECT(!atrest_decrypt_data(other, sealed, sealed_len, &opened, &opened_len, NULL), "wrong key rejected");
    EXPECT(opened == NULL, "no plaintext on wrong key");

    // Tampering with header, nonce, ciphertext or tag is rejected.
    guint8 *copy = copy_bytes(sealed, sealed_len);
    copy[0] ^= 0x01;
    opened = NULL;
    EXPECT(!atrest_decrypt_data(key, copy, sealed_len, &opened, &opened_len, NULL), "tampered header rejected");
    g_free(opened);
    g_free(copy);

    copy = copy_bytes(sealed, sealed_len);
    copy[ATREST_HEADER_SIZE + 1] ^= 0x01;
    opened = NULL;
    EXPECT(!atrest_decrypt_data(key, copy, sealed_len, &opened, &opened_len, NULL), "tampered nonce rejected");
    g_free(opened);
    g_free(copy);

    copy = copy_bytes(sealed, sealed_len);
    copy[ATREST_HEADER_SIZE + ATREST_NONCE_SIZE] ^= 0x01;
    opened = NULL;
    EXPECT(!atrest_decrypt_data(key, copy, sealed_len, &opened, &opened_len, NULL), "tampered cipher rejected");
    g_free(opened);
    g_free(copy);

    copy = copy_bytes(sealed, sealed_len);
    copy[sealed_len - 1] ^= 0x01;
    opened = NULL;
    EXPECT(!atrest_decrypt_data(key, copy, sealed_len, &opened, &opened_len, NULL), "tampered tag rejected");
    g_free(opened);
    g_free(copy);

    // Truncated input is rejected.
    opened = NULL;
    EXPECT(!atrest_decrypt_data(key, sealed, sealed_len - 1, &opened, &opened_len, NULL),
           "truncated sealed buffer rejected");
    g_free(opened);

    // Empty plaintext still round-trips.
    guint8 *empty_sealed = NULL;
    gsize empty_sealed_len = 0;
    EXPECT(atrest_encrypt_data(key, (const guint8 *)"", 0, &empty_sealed, &empty_sealed_len, NULL),
           "encrypt empty");
    opened = NULL;
    opened_len = 99;
    EXPECT(atrest_decrypt_data(key, empty_sealed, empty_sealed_len, &opened, &opened_len, NULL),
           "decrypt empty");
    EXPECT(opened_len == 0, "empty decrypt length");
    g_free(opened);
    g_free(empty_sealed);

    // ── Key file ───────────────────────────────────────────────────────────
    char *keyfile = g_build_filename(dir, "config", "atrest.key", NULL);
    guint8 loaded[ATREST_KEY_SIZE];
    gboolean created = FALSE;
    EXPECT(atrest_key_load_or_create(keyfile, loaded, &created, &error), "create key file");
    EXPECT(created == TRUE, "key file created flag");
    EXPECT(memcmp(loaded, key, ATREST_KEY_SIZE) != 0, "generated key is random");
    EXPECT(mode_of(keyfile) == 0600, "key file mode 0600");

    guint8 again[ATREST_KEY_SIZE];
    created = TRUE;
    EXPECT(atrest_key_load_or_create(keyfile, again, &created, &error), "reload key file");
    EXPECT(created == FALSE, "key file loaded not recreated");
    EXPECT(memcmp(loaded, again, ATREST_KEY_SIZE) == 0, "key file round trip");

    // Loose permissions are tightened on load.
    g_chmod(keyfile, 0644);
    EXPECT(atrest_key_load_or_create(keyfile, again, NULL, NULL), "reload loose key file");
    EXPECT(mode_of(keyfile) == 0600, "key file mode tightened");
    GStatBuf key_st;
    EXPECT(g_stat(keyfile, &key_st) == 0 && key_st.st_size == ATREST_KEY_SIZE, "key file is 32 bytes");

    // Base64 transport for libsecret.
    char *b64 = atrest_key_to_base64(key);
    guint8 parsed[ATREST_KEY_SIZE];
    EXPECT(atrest_key_from_base64(b64, parsed), "key base64 decode");
    EXPECT(memcmp(parsed, key, ATREST_KEY_SIZE) == 0, "key base64 round trip");
    EXPECT(!atrest_key_from_base64("too-short", parsed), "bad base64 rejected");
    EXPECT(!atrest_key_from_base64(NULL, parsed), "NULL base64 rejected");
    g_free(b64);

    // ── Sealed text files ──────────────────────────────────────────────────
    char *datadir = g_path_get_dirname(keyfile);
    char *history_path = g_build_filename(dir, "data", "history.jsonl", NULL);
    EXPECT(atrest_write_text(history_path, message, -1, key, TRUE, &error), "write sealed file");
    EXPECT(mode_of(history_path) == 0600, "sealed file mode 0600");
    char *raw = NULL;
    gsize raw_len = 0;
    EXPECT(g_file_get_contents(history_path, &raw, &raw_len, NULL), "read sealed raw");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "file starts with sealed header");
    EXPECT(atrest_file_is_encrypted(history_path), "sealed file detected by path");
    EXPECT(strstr(raw, "example.com") == NULL, "sealed file hides url");
    g_free(raw);

    char *text = NULL;
    gsize text_len = 0;
    EXPECT(atrest_read_text(history_path, key, TRUE, &text, &text_len, &error), "read sealed file");
    EXPECT(text != NULL && strcmp(text, message) == 0, "sealed file round trip");
    g_free(text);

    EXPECT(!atrest_read_text(history_path, NULL, TRUE, &text, &text_len, NULL), "sealed file needs key");
    EXPECT(!atrest_read_text(history_path, other, TRUE, &text, &text_len, NULL), "sealed file wrong key");
    EXPECT(!atrest_read_text(history_path, key, FALSE, &text, &text_len, NULL), "sealed file needs decrypt flag");

    // Plain files load unchanged even when decryption is on (migration).
    char *plain_path = g_build_filename(dir, "data", "session.ini", NULL);
    EXPECT(atrest_write_text(plain_path, "[session]\n", -1, NULL, FALSE, &error), "write plain file");
    EXPECT(mode_of(plain_path) == 0600, "plain file mode 0600");
    EXPECT(atrest_read_text(plain_path, key, TRUE, &text, &text_len, &error), "read legacy plain file");
    EXPECT(text != NULL && strcmp(text, "[session]\n") == 0, "legacy plain content");
    g_free(text);
    char *peek_raw = NULL;
    gsize peek_raw_len = 0;
    EXPECT(g_file_get_contents(plain_path, &peek_raw, &peek_raw_len, NULL), "read plain raw");
    EXPECT(!atrest_is_encrypted((const guint8 *)peek_raw, peek_raw_len), "plain file not marked encrypted");
    EXPECT(!atrest_file_is_encrypted(plain_path), "plain file not detected as sealed");
    EXPECT(!atrest_file_is_encrypted(NULL), "NULL path not sealed");
    char *missing_path = g_build_filename(dir, "data", "does-not-exist.ini", NULL);
    EXPECT(!atrest_file_is_encrypted(missing_path), "missing file not sealed");
    g_free(missing_path);
    g_free(peek_raw);

    // ── Permission hardening ───────────────────────────────────────────────
    char *tree = g_build_filename(dir, "tree", NULL);
    char *sub = g_build_filename(tree, "sub", NULL);
    EXPECT(g_mkdir_with_parents(sub, 0755) == 0, "make tree");
    char *file1 = g_build_filename(tree, "a.txt", NULL);
    char *file2 = g_build_filename(sub, "b.txt", NULL);
    EXPECT(g_file_set_contents(file1, "a", -1, NULL), "write a");
    EXPECT(g_file_set_contents(file2, "b", -1, NULL), "write b");
    g_chmod(tree, 0755);
    g_chmod(sub, 0755);
    g_chmod(file1, 0644);
    g_chmod(file2, 0644);
    atrest_secure_tree(tree);
    EXPECT(mode_of(tree) == 0700, "tree dir 0700");
    EXPECT(mode_of(sub) == 0700, "subdir 0700");
    EXPECT(mode_of(file1) == 0600, "tree file 0600");
    EXPECT(mode_of(file2) == 0600, "subdir file 0600");

    // Cleanup.
    g_remove(file1);
    g_remove(file2);
    g_rmdir(sub);
    g_rmdir(tree);
    g_remove(history_path);
    g_remove(plain_path);
    g_remove(keyfile);
    g_rmdir(datadir);
    g_rmdir(dir);
    g_free(file1);
    g_free(file2);
    g_free(sub);
    g_free(tree);
    g_free(plain_path);
    g_free(history_path);
    g_free(datadir);
    g_free(keyfile);
    g_free(sealed);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("atrest: all passed\n");
    return 0;
}
