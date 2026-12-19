# macOS-only services on Linux — consolidated status and alternatives

**Check date:** 2026-12-19
**Scope:** the Apple service families the README parity table marks **➖**:
iCloud sync, Handoff, Messages verification codes, Apple Passwords/Keychain,
AppleScript automation and the App Store/notarized updater, plus the related
Safari app extensions/Share extension row.

This note is the single reference for what is deliberately **not** available
on Linux, why, which Linux-native alternative exists, and which sub-points
were checked for portability. **No fake parity is implemented or promised:**
there is no synthetic iCloud sync, Handoff, passkey, AppleScript, App Store
or notarization layer, no hidden sync daemon and no placeholder toggle. Where
an Apple service is absent, the UI says so (Settings › Integration
“macOS-only services” and `search://about`) and the Linux alternative below
is used instead.

## Summary

| Apple service | macOS | Linux status | Linux-native alternative | Reference |
|---|---|---|---|---|
| iCloud sync | ✅ `ICloudSync.swift`, `Sync*.swift`, `SYNC.md` | ➖ Not available | Explicit export/import (bookmarks, spaces, settings, profile copy); folder sync is deliberately out of scope | [iCloud sync](#icloud-sync) · [`import-export.md`](import-export.md) |
| Handoff | ✅ `Handoff.swift` | ➖ Not available | Opening links/URLs from other desktop apps via `.desktop`, `xdg-mime`/`xdg-settings` and single-instance command-line forwarding; copy URL/title manually | [Handoff](#handoff) · [`linux/README.md`](../linux/README.md#app-integration-on-linux) |
| Messages verification codes | ✅ Messages / iCloud Keychain codes | ➖ Not available | Clipboard one-time-code offer and optional local TOTP codes in the system keyring | [Messages codes](#messages-verification-codes) · [`otp-sources.md`](otp-sources.md) |
| Apple Passwords / Keychain | ✅ Apple Passwords, Keychain, shared groups, passkeys | ➖ Not available | Local logins/autofill/TOTP in the desktop keyring via libsecret; CSV import; passkeys blocked by WebKitGTK | [Apple Passwords](#apple-passwords-and-keychain) · [`webauthn-status.md`](webauthn-status.md) |
| AppleScript automation | ✅ `Scripting.swift` / `Search.sdef` | ➖ Not available | Opt-in read-only JSON Unix-socket scripting API (`Script/script.sock`) and `linux/search-script` CLI | [AppleScript](#applescript-automation) · [`ai-agent-scripting.md`](ai-agent-scripting.md) |
| App Store / notarized updates | ✅ App Store, Office Commun signed updater, notarization | ➖ Not available | GitHub Releases updater with channel/target version, Ed25519-signed SHA-256 verification and verified user-local install | [App Store and updates](#app-store-and-notarized-updates) · [`linux-updates.md`](linux-updates.md) |
| Safari app extensions / Share extension | ✅ Safari extensions, share sheet | ➖ Not available | Port's own unpacked/CRX extension loader; share via file manager or copy/bookmark | [Safari extensions/Share](#safari-app-extensions-and-share-extension) · [`import-export.md`](import-export.md) |

## XDG / freedesktop integration (app integration on Linux)

The Mac app registers itself as the default browser, shares via iCloud and
Handoff, shows notifications and integrates with Apple services. On Linux the
freedesktop/XDG stack and GTK's `GApplication`/`GNotification` provide the
portable mappings; Apple-only services are documented as unavailable rather
than silently missing:

- **Default browser and `.desktop` entry** — `linux/search.desktop`
  (`app.searchbrowser.SearchLinux.desktop`), installed by
  `make -C linux install-desktop`, `install-desktop.sh`, or Settings ›
  Integration; registered for `x-scheme-handler/http`, `x-scheme-handler/https`,
  `text/html` and the `about`/`unknown` schemes via `xdg-mime`/`xdg-settings`
  (`src/desktop.c`).
- **Links from other applications** — single-instance `GtkApplication`
  (`app.searchbrowser.SearchLinux`) forwards a URL passed on the command line
  to the running window; this is the local equivalent of handing a link to
  Search, not Apple Handoff's cross-device continuation.
- **Mail (`mailto:`) links** — opt-in Settings › Integration handler (off by
  default) that adds `x-scheme-handler/mailto` while enabled and opens a
  validated webmail compose URL (Gmail/Outlook/Fastmail/custom) or falls back
  to `xdg-email`.
- **Download notifications** — `GNotification` through the `GtkApplication`
  (`download-notifications`, on by default); there is no “update available”
  desktop notification.
- **Settings › Integration** shows these controls, the current default-browser
  and mailto state, and an explicit “macOS-only services” row naming iCloud
  sync, Handoff, Messages verification codes, Apple Passwords/Keychain shared
  groups, the App Store and the Mac auto-updater.

Full details: [`linux/README.md` — App integration on Linux](../linux/README.md#app-integration-on-linux).

## iCloud sync

**macOS.** Sync with iCloud keeps open tabs, pins, spaces, bookmarks and a few
settings in the private CloudKit database of the person's own iCloud
(`iCloud.com.officecommun.search`, `CKSyncEngine`, end to end encrypted; see
[`SYNC.md`](../SYNC.md), `ICloudSync.swift`, `Sync*.swift`). The Mac also has a
Mac-only “Sync Macs through a folder” mode.

**Linux.** **Not available.** iCloud/CloudKit and Apple Account have no Linux
API or counterpart in the port. Folder sync is **deliberately out of scope**:
it would need a cross-platform on-disk protocol, merge rules for concurrent
edits and conflict resolution, which is a separate project. There is no hidden
sync daemon and no automatic conflict resolution. No sync toggle or simulated
sync state is shown.

**Linux alternative — explicit, local export/import:**

- **Bookmarks** — Export/Import Netscape HTML or copy `bookmarks.ini`
  (Bookmarks panel; `src/bookmarks.c`).
- **Spaces and layout** — Spaces export/import JSON (`src/spaces_export.c`) or
  copy the profile's `session.ini`.
- **Settings and shortcuts** — Export/Import Settings… on Settings › Advanced
  (`src/settings_transfer.c`).
- **Profiles** — copy `~/.config/search-linux/` and
  `~/.local/share/search-linux/` to move a profile manually.
- **Safari data** — Safari `Bookmarks.plist`, `History.db`/history JSON and
  `Passwords.csv` import; Safari's iCloud-synced open tabs (`CloudTabs.db`)
  are not importable (neither on the Mac app). Matrix:
  [`import-export.md`](import-export.md).

**Sub-points checked.** Explicit export/import is already portable and
implemented. Automatic folder sync would be a new cross-platform protocol and
is not part of this port. CloudKit/iCloud sync is not portable and is not
simulated.

**Code/tests/docs.** [`linux/README.md` — Folder sync / iCloud](../linux/README.md#folder-sync--icloud),
`linux/tests/test_bookmarks.c`, `test_spaces_export.c`,
`test_settings_transfer.c`, `test_migration.c`, `test_importer.c`,
`ui_import_export_xvfb.sh`.

## Handoff

**macOS.** `Handoff.swift` hands the address and title of the page in front to
macOS, which offers it to the person's iPhone, iPad and other Macs; private
tabs are never handed off.

**Linux.** **Not available.** There is no freedesktop cross-device
continuation protocol, and none is simulated. No Handoff switch or placeholder
UI exists.

**Linux alternative / portable sub-points:**

- Handing a link **from another desktop application to Search** is implemented
  through the `.desktop` handlers, `xdg-mime`/`xdg-settings` and single-instance
  command-line forwarding (`src/desktop.c`). This covers local link handover,
  not Handoff's device-to-device continuation.
- Sharing a page address/title is manual: copy the URL/bookmark it, or send it
  through another application. There is no share sheet.

**Code/tests/docs.** [`linux/README.md` — App integration on Linux](../linux/README.md#app-integration-on-linux),
`linux/tests/test_desktop.c`, `ui_integration_xvfb.sh`, `ui_mailto_xvfb.sh`.

## Messages verification codes

**macOS.** Verification codes from Messages (and iCloud Keychain) are offered
under focused one-time-code fields; the SMS must arrive in Messages on the
Mac. Search never reads conversations; the option is off unless enabled in
Settings › Passwords.

**Linux.** **Not available.** Apple Messages and iCloud Keychain codes are
macOS-only frameworks with no Linux counterpart. The UI says so in
`search://about`, Settings › Passwords and this note.

**Linux alternative — implemented:**

- **Clipboard one-time-code offer** — `password_otp_from_text()` in
  `src/password_tools.c` + `data/login.js`: recognises one-time-code fields
  (including German field hints), reads a bare 4–8 digit or grouped code, or a
  single code named in longer text (including 6–8 character alphanumeric
  tokens), rejects URLs/e-mails/dates/ambiguous numbers, shows a click-only
  “Use …” bar and never offers codes in private tabs.
- **Optional local TOTP codes** — `src/otp.c`, `src/otp_secrets.c`, Settings ›
  Passwords › **Authenticator codes**: RFC 6238/4226 (SHA-1/256/512, 6 or 8
  digits), `otpauth://totp/…` import and manual entry, secrets only in the
  desktop keyring (`app.searchbrowser.SearchLinux.TOTP`), per-site matching,
  recomputed at click time; `hotp://` and MD5 are refused. Nothing is
  auto-filled and private tabs never see codes.
- **Rejected alternatives:** SMS via ModemManager, notification-daemon
  scraping, phone sync or reading other apps' databases (privacy, fragility);
  see the decision table in [`otp-sources.md`](otp-sources.md).

**Sub-points checked.** Clipboard OTP and local TOTP are portable and already
implemented. The Apple Messages/iCloud code source is not portable and is not
faked; no SMS/notification scraping is done.

**Code/tests/docs.** [`otp-sources.md`](otp-sources.md),
`linux/tests/test_password_tools.c`, `test_otp.c`, `test_login_js.js`,
`ui_passwords_test.sh`.

## Apple Passwords and Keychain

**macOS.** Search saves and fills logins, addresses/cards and passkeys from
the macOS keychain / Apple Passwords, imports from other browsers, and can use
Apple Passwords shared groups and Messages codes.

**Linux.** **Apple Passwords, iCloud Keychain, shared groups and passkeys are
not available.** Local equivalents that exist:

- **Local passwords** — libsecret Secret Service storage
  (`src/secrets.c`), click-only “Sign in as”, save dialog after a successful
  sign-in, Settings › Passwords manager with search/edit/delete and a
  generator + entropy display. Passwords are never written to `settings.ini`
  or logs.
- **Import** — CSV import for Chrome/Edge/Brave/Arc and Safari
  `Passwords.csv` (`password_import_csv()`); Chromium Safe Storage and Safari
  keychain extraction are macOS-only (`SecItem`/keychain permissions), so the
  export CSV is the supported route (see [`import-export.md`](import-export.md)).
- **Autofill** — addresses and payment cards in the desktop keyring
  (`src/autofill.c`, `src/autofill_secrets.c`), click-only suggestion bar,
  Settings › Autofill; card data is never logged or auto-filled.
- **HTTP auth and client certificates** — Basic/Digest/Proxy auth and
  remembered certificate choices in the system keyring (`src/http_auth.c`,
  `src/http_auth_secrets.c`, `src/http_cert.c`, `src/http_cert_secrets.c`).
- **At-rest protection** — optional AES-256-GCM sealing of history, session,
  bookmarks and settings; see [`secure-input-and-at-rest.md`](secure-input-and-at-rest.md).

**Passkeys / WebAuthn are blocked by the platform.** WebKitGTK stable 2.54.5
is built with `ENABLE_WEB_AUTHN=OFF`; the 2.55 development series builds the
stack but has no public GTK/GLib WebAuthn API or platform authenticator and
its GLib `performRequest()` rejects every request with `NotSupportedError`
(“Not implemented.”). Sign-in stays on password, clipboard one-time code or
local TOTP code. **No fake WebAuthn shim is built** (no synthetic
`navigator.credentials`, no stored password masquerading as a passkey); the
full evidence is in [`webauthn-status.md`](webauthn-status.md).

**Sub-points checked.** Local save/fill, manager/generator, CSV import and
address/card autofill are portable and implemented. Shared groups, iCloud
Keychain sync, Safari/Chromium keychain extraction and passkeys are not
portable; they are documented honestly and not simulated.

**Code/tests/docs.** `linux/tests/test_password_tools.c`, `test_autofill.c`,
`test_http_auth.c`, `test_http_cert.c`, `test_atrest.c`, `test_otp.c`,
`ui_passwords_test.sh`, `ui_autofill_xvfb.sh`, `ui_security_xvfb.sh`,
`ui_secureinput_xvfb.sh`, `ui_http_auth_xvfb.sh`, `ui_http_client_cert_xvfb.sh`.

## AppleScript automation

**macOS.** A read-only AppleScript dictionary (`Scripting.swift`,
`Search.sdef`) lets apps allowed in System Settings › Privacy & Security ›
Automation read the address/title of tabs (never private tabs), the space and
profile names, and switch the profile in front.

**Linux.** **AppleScript itself is not available** — there is no
`NSAppleScript`, Automation permission prompt or AppleScript interpreter, and
none is simulated. The portable part is implemented as a JSON API on a
user-only Unix socket:

- **Setting:** Settings › Developer › **Scripting API**
  (`scripting-enabled=true`, off by default — switching it on is the grant,
  replacing the macOS Automation permission).
- **Socket:** `$XDG_CONFIG_HOME/search-linux/Script/script.sock`, folder 0700,
  socket 0600, same-uid peers only.
- **Requests:** one JSON object per line — `windows`, `tabs`, `profiles`,
  `current-profile`, `set-current-profile` and `version`; privacy rules mirror
  `Scripting.swift` (private tabs never listed; a window with a private tab in
  front reports no current tab/space/profile; URLs carry no userinfo;
  agent-owned tabs are never shown).
- **Client:** `linux/search-script` (`windows`, `tabs [--window ID]`,
  `current-tab`, `space`, `profile`, `profiles`, `current-profile`,
  `set-current-profile NAME`, `--json`, `--socket PATH`).

**Sub-points checked.** Read-only tab/window/profile queries and switching the
profile in front are portable and implemented. The AppleScript language,
Automation permission/trust store and computer-use agent verbs are not ported
(the latter are refused with `not_ported`); macOS AppleScript permission tests
stay marked `macos-only` in `linux/tests/TEST_PARITY.tsv`. Details:
[`ai-agent-scripting.md`](ai-agent-scripting.md).

**Code/tests/docs.** `linux/src/scripting.c`, `linux/search-script`,
`linux/tests/test_scripting.c`, `ui_scripting_xvfb.sh`.

## App Store and notarized updates

**macOS.** Search ships through the App Store and/or as an Office
Commun–signed, Developer ID–notarized app; the Mac auto-updater checks a
signed feed and installs updates for the next launch. `./build.sh release ship`
performs notarization/stapling with Apple credentials.

**Linux.** **Not available as on macOS:** there is no App Store client,
Developer ID/notarization, Office Commun feed or Sparkle appcast. The Linux
port has its own updater:

- Checks GitHub Releases (`zopyx/Search`, tags `linux-v*`) with a
  stable/beta channel, optional exact target version, configurable interval
  and a fail-closed “Require signed checksums” switch.
- Downloads `search-linux-<version>-x86_64.tar.gz`, its `.sha256` and
  `.sha256.sig`; verifies the Ed25519 (RFC 8032) signature against the release
  public key built into `linux/src/updater.h`, then verifies the tarball's
  SHA-256 before anything is saved or installed.
- **Install Update** unpacks the verified tarball with the built-in safe TAR
  reader into `$XDG_DATA_HOME/search-linux/installed/versions/<version>` with
  a `current` symlink, keeps the previous version for rollback and offers
  **Relaunch**; **Download Tarball** saves the verified tarball instead. It
  never installs or restarts silently.
- Command-line verification/install: `--verify-update`, `--install-update`,
  `install-update.sh`.

**Limits:** no ML-DSA release-feed signature (Ed25519 checksum signature
instead), no automatic background installation, no notarization. The release
signing key and rotation steps are in [`linux-updates.md`](linux-updates.md).

**Sub-points checked.** Signed update verification and verified user-local
installation are portable and implemented. App Store review/distribution and
notarization are not portable and are not simulated; there is no fake store or
notarization status.

**Code/tests/docs.** `linux/src/updater.c`, `linux/tests/test_updater.c`,
`ui_updater_xvfb.sh`.

## Safari app extensions and Share extension

**macOS.** WebKit's extension engine runs Safari/Chrome-style extensions, and
macOS provides a Share extension / share sheet.

**Linux.** **Not available:** WebKitGTK has no Safari extension model and
there is no share sheet. What exists instead:

- A lightweight extension loader (`src/extensions.c`) for unpacked folders and
  CRX2/CRX3 packages with verified RSA/ECDSA signatures, MV2/MV3 subset,
  `chrome-extension://` origin, hidden background-worker shim and expanded
  `chrome.*` shim. It is **not** a full WebKit extension engine (no
  `ENABLE_WK_WEB_EXTENSIONS`, no Service Worker/`FetchEvent` interception, no
  isolated worlds, no `webRequest`/`declarativeNetRequest`, no Chrome Web
  Store client/notifications/sidePanel). Safari App Extensions
  (`*.appex`/`NSExtension`) cannot be loaded at all.
- Sharing is manual: copy the URL, bookmark it, or use the file manager/page
  actions. No share sheet is simulated.

**Sub-points checked.** The unpacked/CRX extension loader is a portable subset
and already implemented; Safari extensions, Chrome Web Store install and a
share sheet are not portable and are documented as unavailable. Limits and
import matrix: [`import-export.md`](import-export.md) and
[`linux/README.md` — Extensions](../linux/README.md#extensions).

**Code/tests/docs.** `linux/tests/test_extensions.c`, `ui_extensions_xvfb.sh`.

## Portable sub-points — decision summary

| Service | Portable sub-point checked | Decision |
|---|---|---|
| iCloud sync | Explicit export/import (bookmarks HTML/INI, spaces JSON, settings transfer, profile copy) | ✅ already implemented; automatic folder sync out of scope; iCloud/CloudKit not portable |
| Handoff | Opening links from other desktop apps (`.desktop`, XDG, single instance) | ✅ implemented as local link handover; cross-device continuation not portable, no fake Handoff |
| Messages codes | Clipboard OTP offer; local TOTP in system keyring | ✅ implemented; Apple Messages/iCloud source not portable; SMS/notification scraping rejected |
| Apple Passwords | Local keyring save/fill, generator, CSV import, address/card autofill | ✅ implemented; shared groups, iCloud Keychain and Safari/Chromium keychain extraction not portable; passkeys blocked by WebKitGTK, no fake shim |
| AppleScript | Read-only JSON Unix-socket API + `linux/search-script` | ✅ implemented; AppleScript language, Automation permission and computer-use verbs not ported |
| App Store / updates | GitHub Releases policy, Ed25519-signed SHA-256, verified install/rollback | ✅ implemented; App Store/notarization not portable, no silent install |
| Safari extensions / Share | Unpacked/CRX extension loader | ✅ portable subset implemented; Safari extensions, Web Store client and share sheet not portable |

## Where the status is shown

- **Parity table:** [`README.md`](../README.md#feature-parity-macos-vs-linux)
  rows “iCloud sync”, “Handoff”, “Verification codes: Apple Messages / iCloud
  Keychain”, “Apple Passwords / Keychain shared groups”, “Safari app
  extensions / Share extension”, “AppleScript automation” and
  “App Store / notarized auto-update”.
- **Detailed Linux status:** [`linux/README.md` — macOS-only services and
  their Linux status](../linux/README.md#macos-only-services-and-their-linux-status)
  and “Folder sync / iCloud”.
- **In the app:** Settings › Integration “macOS-only services” and
  `search://about`; Settings › Passwords passkey/verification-code notes;
  Settings › Developer › Scripting API; Settings › Updates.
- **Reference notes:** [`webauthn-status.md`](webauthn-status.md),
  [`otp-sources.md`](otp-sources.md), [`ai-agent-scripting.md`](ai-agent-scripting.md),
  [`linux-updates.md`](linux-updates.md), [`import-export.md`](import-export.md),
  [`secure-input-and-at-rest.md`](secure-input-and-at-rest.md).

## Verification

This consolidation is **doc-only**; no application code or test was changed.
The Linux alternatives listed above are covered by the existing tests named in
each section. Documentation sanity checks run for this change:

- relative Markdown links in `README.md`, `linux/README.md` and `docs/*.md`
  resolve, including heading anchors in the new note;
- `python3 linux/tests/check_test_parity.py` (parity ledger unchanged);
- `git diff --check`.

Because no code changed, `make -C linux test` is not required by the card.
