# Forms hardening / secure input / at-rest encryption on Linux

**Check date:** 2026-12-19
**Status:** implemented (SecureInput counterpart, optional at-rest sealing of
bookmarks and settings, further Mac hardening points checked)
**Reference for the README parity row:** "Forms hardening / secure input"

This note records what the macOS app does for form security and secrets, what
the Linux port does instead, and where the platform leaves no true equivalent.
It covers `linux/src/secureinput.c`, `linux/src/atrest.c`,
`linux/src/bookmarks.c`, `linux/src/settings.c`, `linux/data/login.js` and
the Settings › Security page.

## 1. macOS Secure Event Input (`Sources/Search/SecureInput.swift`)

While a secure text field or a WebKit password field has focus, macOS WebKit
enables **Secure Event Input**, which keeps other processes from receiving
keyboard events through event taps. `SecureInput.swift` only makes sure the
process-local refcount is balanced again when the field loses focus or its
view is hidden, detached, minimised, or left in a background tab/agent room
(issue #1911).

## 2. Linux counterpart (`linux/src/secureinput.c` + `main.c` + `login.js`)

`login.js` reports `{type:"secure", active:true/false}` when a password input
gets or loses focus (also on page hide, window blur/focus, visibility change);
no value is ever sent. It is injected into private tabs as well — password
offers and saves stay gated by `privacy_offer_passwords()`.

`secureinput.c` holds the state machine. A *claim* is a tab whose page has a
focused password field. Secure input is **wanted** only while the claiming
holder is the active tab of a visible, active window; everything else releases
the hold immediately:

- password field blurred, or focus moved to a plain field;
- tab switched away, closed, slept, or its view rebuilt (`SecureInput.resign`);
- window hidden, minimised, or deactivated;
- Settings or another modal dialog of the app takes the input (`#1911`
  analogue: a hidden/off-screen field never keeps the hold);
- app exit.

`secure_input_release_if_unfocused()` mirrors the macOS drain and also retries a
grab that failed earlier. Transitions are logged as
`search: secure input active|released (…)`.

### OS layer

| Session | Mechanism | Notes |
|---|---|---|
| Wayland | Compositor input isolation | Only the focused client receives keyboard events; holding the state is all the port needs. Reported as `Wayland compositor`. |
| X11 | `XGrabKeyboard` on the app window while a password field has focus | Same mechanism as xterm's "Secure Keyboard". `owner_events=True`, `GrabModeAsync`, released on every state above. `libX11.so.6` is loaded lazily via `GModule`, so there is no new build dependency. Reported as `X11 keyboard grab`. |
| other | none | Status text says so; password-field hardening still applies. |

**Limits (honest):** on X11 a client-side grab only suppresses key delivery to
other X11 clients through the core protocol. `XRecord`/`XInput2` raw-event
listeners, kernel-level keyloggers and screen capture cannot be blocked by a
normal client — no Linux browser can fully reproduce macOS Secure Event Input
on X11. Link peeks are previews without `login.js`, so a password field inside
a peek does not engage secure input. On Wayland the isolation comes from the
compositor, not from the port.

## 3. At-rest encryption (`linux/src/atrest.c`)

AES-256-GCM (Nettle), random 12-byte nonce, 16-byte tag, `SRCHATR1` header
authenticated as additional data. 256-bit key in the desktop keyring
(libsecret schema `app.searchbrowser.SearchLinux.VaultKey`, per-profile suffix
for other profiles) or a 32-byte `atrest.key` file with mode 0600 when no
Secret Service runs. Config/data folders are 0700, files 0600.

The one switch **Settings › Security › Encrypt browser data at rest** seals:

| File | Content |
|---|---|
| `history.jsonl` | browsing history |
| `session.ini` | spaces, tabs, pins, **closed tabs** |
| `bookmarks.ini` | bookmarks, folders, order |
| `settings.ini` | preferences themselves |

Details:

- Legacy plain files are read unchanged and sealed when the switch is turned
  on; turning it off rewrites all four files as plain text (mode 0600).
- `settings.ini` is self-describing: at startup the file is sniffed for the
  `SRCHATR1` header, an existing key is loaded (never created) and the file is
  decrypted before parsing. A sealed `settings.ini` that cannot be unlocked
  leaves defaults **locked**: `settings_save()` refuses to overwrite it, so
  the ciphertext is never replaced by plaintext. `settings_save()` also
  refuses to write when `encrypt-at-rest=true` but no key is loaded.
- The key never appears in `settings.ini`; it lives only in memory, the
  keyring or the 0600 key file.
- Changing the switch, importing/resetting settings (`Settings transfer`
  import, unified Import, Reset All Settings) goes through
  `app_apply_atrest()`, which re-seals or unseals all four files
  consistently.
- Bookmark/history/session files that are sealed but opened without the right
  key yield an empty store (like history before) and an explicit warning;
  `settings.ini` is the exception that stays locked instead of being
  overwritten.

## 4. Further Mac hardening points checked

| Mac feature | Linux assessment / equivalent |
|---|---|
| Keychain / Apple Passwords | libsecret Secret Service (`secrets.c`, `autofill_secrets.c`, `otp_secrets.c`, `http_auth_secrets.c`, `http_cert_secrets.c`, vault key). Passwords never in `settings.ini`, never logged. |
| Password-field hardening | `data/login.js`/`data/autofill.js`: `autocomplete=current-password`/form `off`, `autocapitalize=off`, `autocorrect=off`, `spellcheck=false`, no value logging, no autofill on page load. |
| Vault `FillProof` (Touch ID / device-owner authentication before filling, idea 993) | No portable Linux biometric prompt. Equivalent user-presence gate: fills happen only on an explicit click in the "Sign in as" bar, never automatically; private tabs never offer passwords/OTP/autofill. Not a biometric proof — documented limit. |
| App Sandbox / entitlements | macOS-only (`Search.entitlements`). Linux uses the WebKitGTK process sandbox; the launcher runs helper processes under bubblewrap where the system layout requires it. |
| Secure Event Input (#1911) | Section 2: state machine + X11 keyboard grab / Wayland isolation, with the X11 raw-listener limitation. |
| Clipboard/OTP offers | OTP field focus only, click-only fill, private tabs excluded (`docs/otp-sources.md`). |

## 5. Verification

- `linux/tests/test_secureinput.c` — state machine: grab/release balance,
  blur, tab switch (`resign`), deactivate, hide/minimise, modal/other window,
  leaked-hold drain, retry after failed grab, Wayland and none backends.
  Covers the scenarios of `SecureInputReleaseTests.swift`.
- `linux/tests/test_login_js.js` — `secure` messages on password focus/blur,
  visibility change, window blur/focus; no value logged.
- `linux/tests/test_settings.c` — sealed `settings.ini`: round trip with key,
  locked without/wrong key (file not overwritten), unseal, no plaintext
  downgrade without key, legacy plain `encrypt-at-rest=true` migration.
- `linux/tests/test_bookmarks.c` — sealed `bookmarks.ini` round trip,
  plaintext hidden, mode 0600, wrong/missing key yields empty, unseal,
  migration on next save.
- `linux/tests/test_atrest.c` — header sniffing by path.
- `linux/tests/ui_security_xvfb.sh` — Settings › Security: toggle seals
  settings/bookmarks/history/session, restart decrypts all of them (bookmarks
  page shows the sealed bookmark), toggle off writes all files back as plain
  text (0600).
- `linux/tests/ui_secureinput_xvfb.sh` — real X11 run with
  `tests/secure_input_test_page.html`: password focus activates the X11
  keyboard grab (typing still reaches the field), plain field blur releases,
  tab switch (`Ctrl+T`) releases, opening Settings releases.
