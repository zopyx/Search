// ZIP and TAR archive listing and safe extraction. Parsing is done here (ZIP
// central directory, TAR ustar/GNU long names, gzip TAR through zlib) instead
// of shelling out to unzip/tar, so every entry name is validated before any
// path is created: absolute paths, "..", backslashes, drive letters, symlinks
// and writes through pre-existing symlinked parents are refused/skipped.
// Plain GLib + zlib + nettle (AES/HMAC/PBKDF2 for WinZip AES), so listing,
// decryption and path safety are unit tested headless.
#ifndef SEARCH_ARCHIVE_H
#define SEARCH_ARCHIVE_H

#include <glib.h>

typedef struct {
    char *name;
    guint64 size;
    gboolean is_dir;
    gboolean is_symlink;
    gboolean encrypted;
} ArchiveEntry;

typedef struct Archive Archive;

// Opens a ZIP, TAR, or gzip-compressed TAR (.tar.gz/.tgz) file and reads its
// entry table. Returns NULL and sets error when it is not a supported archive.
Archive *archive_open(const char *path, GError **error);
void archive_free(Archive *archive);
guint archive_entry_count(const Archive *archive);
const ArchiveEntry *archive_entry(const Archive *archive, guint index);

// TRUE when an entry name is a relative path with no ".", "..", empty, or
// backslash components and no control characters. Used by listing tests and
// before every extraction.
gboolean archive_path_is_safe(const char *entry_name);

// Resolve entry_name under dest_dir and verify the result stays inside
// dest_dir. Returns NULL and sets error for unsafe names.
char *archive_safe_target(const char *dest_dir, const char *entry_name, GError **error);

// Extract regular files and directories into dest_dir (created when missing).
// Entries with unsafe paths or symlinks are skipped with an error if the
// archive contains any unsafe path; nothing outside dest_dir is written.
// Encrypted ZIP entries (traditional ZipCrypto or WinZip AES) need a password
// set with archive_set_password() first.
gboolean archive_extract(Archive *archive, const char *dest_dir, GError **error);

// TRUE when any ZIP entry is encrypted. Encrypted archives can still be listed
// without a password; extraction requires archive_set_password().
gboolean archive_is_encrypted(const Archive *archive);

// Password used to decrypt encrypted ZIP entries during extraction.
void archive_set_password(Archive *archive, const char *password);

#endif
