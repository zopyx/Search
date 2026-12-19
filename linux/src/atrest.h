// At-rest encryption and private file permissions for Search's own data.
//
// History (history.jsonl), the session (session.ini, which also holds the
// closed tabs), bookmarks (bookmarks.ini) and the settings (settings.ini) can
// be sealed with AES-256-GCM through the system's Nettle library. The 256-bit
// key lives in the desktop keyring (libsecret) and falls back to a 0600 key
// file when no keyring service is available. Existing plain-text files are
// still read, so enabling the setting migrates them on the next save without
// losing anything.
#ifndef SEARCH_ATREST_H
#define SEARCH_ATREST_H

#include <glib.h>

#define ATREST_KEY_SIZE 32
#define ATREST_HEADER_SIZE 8
#define ATREST_NONCE_SIZE 12
#define ATREST_TAG_SIZE 16

// TRUE when the buffer starts with the sealed-file header.
gboolean atrest_is_encrypted(const guint8 *data, gsize len);
// TRUE when the file exists and starts with the sealed-file header.
gboolean atrest_file_is_encrypted(const char *path);

// Seal/open a buffer. The output is allocated with g_malloc and must be freed.
// Layout: 8-byte magic "SRCHATR1", 12-byte random nonce, ciphertext, 16-byte
// GCM tag. The magic is authenticated as additional data.
gboolean atrest_encrypt_data(const guint8 key[ATREST_KEY_SIZE], const guint8 *plain, gsize plain_len,
                             guint8 **out, gsize *out_len, GError **error);
gboolean atrest_decrypt_data(const guint8 key[ATREST_KEY_SIZE], const guint8 *data, gsize data_len,
                             guint8 **out, gsize *out_len, GError **error);

// Read a text file. Sealed files are decrypted with key (an error if key is
// NULL or the tag does not verify); plain files are returned unchanged even
// when decrypt_if_encrypted is TRUE, which lets old files migrate on save.
gboolean atrest_read_text(const char *path, const guint8 key[ATREST_KEY_SIZE],
                          gboolean decrypt_if_encrypted, char **out, gsize *len, GError **error);

// Write a text file with 0600 permissions, optionally sealed. The key may be
// NULL when encrypt is FALSE.
gboolean atrest_write_text(const char *path, const char *text, gssize len,
                           const guint8 key[ATREST_KEY_SIZE], gboolean encrypt, GError **error);

// 32 random bytes from /dev/urandom. Key files are raw bytes, mode 0600.
gboolean atrest_key_generate(guint8 key[ATREST_KEY_SIZE], GError **error);
gboolean atrest_key_load_or_create(const char *keyfile, guint8 key[ATREST_KEY_SIZE],
                                   gboolean *created, GError **error);
gboolean atrest_key_save_file(const char *keyfile, const guint8 key[ATREST_KEY_SIZE], GError **error);

// Keyring transport: standard base64 of the 32 key bytes.
char *atrest_key_to_base64(const guint8 key[ATREST_KEY_SIZE]);
gboolean atrest_key_from_base64(const char *base64, guint8 key[ATREST_KEY_SIZE]);

// Permissions: files 0600, directories 0700.
gboolean atrest_chmod_private(const char *path);
gboolean atrest_mkdir_private(const char *path);
// Recursively harden a config/data tree (symlinks are left alone).
void atrest_secure_tree(const char *root);

#endif
