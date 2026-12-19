# Search for Linux: updates, signatures and installation

The Linux port checks GitHub Releases (`zopyx/Search`, tags `linux-v*`) and
never installs or restarts silently. This page documents the update policy,
the verification chain, the release signing key and the installation paths.
For the consolidated status of the App Store/notarized updater and the other
macOS-only services, see [`macos-services.md`](macos-services.md).

## Update policy (channel and version)

Settings › Updates and `~/.config/search-linux/settings.ini`:

| key | values | default | meaning |
|---|---|---|---|
| `check-for-updates` | `true`/`false` | `true` | check at startup and on the interval |
| `update-interval-hours` | 1–168 | `24` | hours between automatic checks |
| `update-channel` | `stable`/`beta` | `stable` | stable: final releases only; beta: prereleases included |
| `update-target-version` | empty or `X.Y.Z` | empty | empty: newest release of the channel; an exact version pins the offer |
| `update-require-signature` | `true`/`false` | `true` | require the Ed25519-signed checksum (fail closed) |

The updater reads the GitHub release list
(`GET /repos/zopyx/Search/releases?per_page=30`), drops drafts and non-Linux
tags, filters by channel (`prerelease` flag or a `-suffix` in the version for
stable), honours an exact target version, and picks the highest version newer
than the running build. Only the asset named exactly
`search-linux-<version>-x86_64.tar.gz` for the release tag is accepted (another
version's tarball in the same release is ignored). An invalid target version
in `settings.ini` falls back to empty. `SEARCH_UPDATE_API` points checks at a
local server for tests (loopback HTTP only with `SEARCH_TESTING=1`).

## Verification chain

Every release publishes three assets:

- `search-linux-<version>-x86_64.tar.gz`
- `search-linux-<version>-x86_64.tar.gz.sha256` (`<hex>  <filename>`)
- `search-linux-<version>-x86_64.tar.gz.sha256.sig` — base64 of the 64-byte
  detached Ed25519 (RFC 8032) signature over the exact bytes of the `.sha256`
  file

A download fetches `.sha256`, then `.sha256.sig`, verifies the signature with
the release public key built into `linux/src/updater.h`
(`UPDATER_SIGNING_PUBKEY_HEX`, Ed25519, hex), parses the SHA-256 from the
signed checksum and only then fetches and checks the tarball. Nothing is saved
or installed when the signature is missing/invalid or the tarball's SHA-256
does not match. With **Require signed checksums** switched off the signature
step is skipped and the tarball is verified by SHA-256 alone.

## Release signing key

- Private key (Ed25519 PEM): kept outside the repository, on the release
  machine at `~/.config/search-linux-release-signing/ed25519.pem` (0600), and
  stored as the GitHub Actions secret `SEARCH_LINUX_SIGNING_KEY`.
- Public key: `UPDATER_SIGNING_PUBKEY_HEX` in `linux/src/updater.h`
  (`63c791ee3709ef0a8acb8e7a4758e49ed243f3cd9a4a1988179a851e0f034fd0`).
- `.github/workflows/linux-release.yml` refuses to publish a release when the
  secret is missing, when the secret does not match the embedded public key,
  or when the signature does not verify.

To rotate the key: generate a new key with
`openssl genpkey -algorithm ED25519`, derive its raw public key
(`openssl pkey -pubout -outform DER | tail -c 32 | od -An -tx1 -v | tr -d ' \n'`),
replace `UPDATER_SIGNING_PUBKEY_HEX`, commit, then set the new PEM as
`SEARCH_LINUX_SIGNING_KEY`.

## Installation paths

### In the app (verified install)

1. Banner or Settings › Updates › **Install Update**: downloads the release
   tarball to a temporary folder, verifies the signed checksum and SHA-256,
   extracts it with the built-in safe TAR reader
   (`src/archive.c`; unsafe paths/symlinks are refused) and installs it under
   `$XDG_DATA_HOME/search-linux/installed` (`~/.local/share/search-linux/installed`):
   - `versions/<version>/` — `search.bin`, `search`, `search.desktop`,
     `install-desktop.sh`, `install-update.sh`, `README.md`, `LICENSE`
   - `current` → `versions/<version>` (switched atomically)
   - `bin/search` → `../current/search`
   The previous version is kept for rollback; older versions are pruned.
2. **Relaunch** starts the installed launcher (`current/search`); without an
   installed update it restarts the same binary as before.
3. **Download Tarball** saves the verified tarball to the Downloads folder
   instead, for a manual install.

### Command line

```sh
# from an unpacked release tarball or a build tree
./search --verify-update search-linux-X.Y.Z-x86_64.tar.gz \
    search-linux-X.Y.Z-x86_64.tar.gz.sha256 \
    search-linux-X.Y.Z-x86_64.tar.gz.sha256.sig
./search --install-update search-linux-X.Y.Z-x86_64.tar.gz \
    search-linux-X.Y.Z-x86_64.tar.gz.sha256 \
    search-linux-X.Y.Z-x86_64.tar.gz.sha256.sig [--root DIR] [--version V]

# wrapper shipped in the tarball (defaults sha/sig to <tarball>.sha256[.sig])
./install-update.sh search-linux-X.Y.Z-x86_64.tar.gz [--root DIR]
./install-update.sh --verify search-linux-X.Y.Z-x86_64.tar.gz
```

Both paths use the same verification chain and embedded key as the app.

### Rollback and desktop entry

```sh
# back to the previous version
ln -sfn versions/<old-version> ~/.local/share/search-linux/installed/current
# register the desktop entry / default browser
~/.local/share/search-linux/installed/current/install-desktop.sh
```

Put `~/.local/share/search-linux/installed/bin` on `PATH` (or symlink
`bin/search` into `~/.local/bin`) to start the installed version.

## Tests

- `make -C linux test` includes `build/test_updater` (`tests/test_updater.c`):
  channel/target selection, release-list parsing, Ed25519 verification
  (RFC 8032 vector, round trip, wrong key/malformed signature), the mock HTTP
  chain (good signature, bad signature, unsigned release refused/off, signed
  checksum with wrong tarball hash) and tarball installation (symlink switch,
  pruning, refusal of invalid tarballs and version strings).
- `tests/ui_updater_xvfb.sh` drives the app under Xvfb against a local mock
  Releases API with a throw-away Ed25519 key (`SEARCH_UPDATE_PUBKEY`, honoured
  only with `SEARCH_TESTING=1`): download, Install Update into the user folder,
  Settings › Updates labels and switches, Check Now and Relaunch from the
  installed launcher.
