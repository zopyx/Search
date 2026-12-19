# Verification codes / OTP on Linux — sources and decision

**Check date:** 2026-12-19
**Status:** clipboard code offer hardened + optional local TOTP source (system keyring)
**Non-goal:** Apple Messages / iCloud verification codes (macOS-only, not promised)

This note records which Linux-native sources for verification codes are realistic
for the port, what was implemented, and what stays out of scope. It is the
reference for the README parity row "Verification codes / one-time codes".
The consolidated status of Messages codes and the other macOS-only services is
in [`macos-services.md`](macos-services.md).

## Starting point

Before this change the port only offered a 4–8 digit code found on the clipboard
when an `autocomplete="one-time-code"`-like field was focused (`password_otp_from_text()`
in `linux/src/password_tools.c`, `linux/data/login.js`, the "Use …" bar in
`linux/src/main.c`). There was no Messages integration (impossible on Linux) and
no other local OTP source.

## Candidates

| Source | Effort | Dependencies | Privacy / security | Benefit | Decision |
|---|---|---|---|---|---|
| Clipboard code offer (hardened) | low | none (GTK clipboard) | only read when an OTP field is focused, only shown to the user, never auto-filled, never in private tabs | covers SMS/email/password-manager codes that the user copies | **implemented** |
| Local TOTP authenticator codes (RFC 6238) | medium | GLib (`GHmac`), libsecret (already linked), otpauth:// parser | secrets only in the desktop keyring (Secret Service), never in settings/logs, computed offline, shown only for the matching site | real 2FA login without a phone or Apple device | **implemented** (optional, opt-in by adding an entry) |
| Secret Service / keyring as storage | — | libsecret / D-Bus (already used for passwords, autofill, HTTP auth) | system-encrypted keyring, per-profile schema | required storage for TOTP secrets | **implemented** (`otp_secrets.c`, schema `app.searchbrowser.SearchLinux.TOTP`) |
| Manual paste / typing | none | none | — | always works | kept as fallback (field stays editable) |
| Apple Messages / iCloud Keychain codes | — | macOS-only frameworks | — | — | **not possible on Linux, not promised** |
| Reading SMS via ModemManager, phone sync or notification daemons | high | ModemManager / D-Bus notification scraping, device-specific | broad access to unrelated messages and notifications, fragile, hard to gate | overlapping with clipboard/TOTP | **rejected** (privacy, fragility) |
| Browser-profile/authenticator-app database scraping | high | parsing third-party formats | reads other apps' secrets | none beyond TOTP storage | **rejected** |

## What was implemented

### 1. Hardened clipboard detection (`password_tools.c`)

`password_otp_from_text()` now accepts:

- a bare 4–8 digit code, as before;
- a bare grouped code (`123 456`, `123-456`, `1234 5678`), separators dropped;
- in longer text that names a code (`code`, `verification`, `verify`, `OTP`,
  `passcode`, `one-time`, `2FA`, `MFA`, `authenticator`, German
  `Bestätigungscode` / `Einmalcode` / `Sicherheitscode` / `Verifizierungscode`,
  and a standalone `TAN`), exactly one standalone code:
  - 4–8 digits, single or equal-group formatted, or
  - a 6–8 character alphanumeric token with at least two digits and two letters.

False alarms are reduced: URLs and email addresses are refused, other 4+ digit
numbers make the text ambiguous (dates, phone numbers, pairs of codes), numbers
next to a currency symbol or `%` are ignored, and numbers joined by `-`/`/`
(date/range shapes) are refused. The offer still only appears on a focused
one-time-code field, never auto-fills, and never appears in private tabs.
`data/login.js` additionally recognises German field hints (`bestätigungscode`,
`einmalcode`, `einmalpasswort`, `sicherheitscode`, `verifizier*`, standalone `tan`).

### 2. Optional local TOTP source (`otp.c`, `otp_secrets.c`)

- TOTP/HOTP generator per RFC 6238 / RFC 4226 (SHA-1, SHA-256, SHA-512 via
  GLib `GHmac`; 6 or 8 digits; period 1–3600 s, default 30 s), verified against
  the RFC 4226 and RFC 6238 test vectors (`tests/test_otp.c`).
- `otpauth://totp/…` URI import (label, `issuer`, `secret`, `digits`, `period`,
  `algorithm`), plus manual entry of service, account and Base32 secret.
  `otpauth://hotp/…` (counter-based) is refused; MD5/unknown algorithms refused.
- Secrets are stored only in the desktop keyring through libsecret (per-profile
  schema `app.searchbrowser.SearchLinux.TOTP`), as a base64 single-line payload;
  nothing is written to settings files and secrets are never logged. Error
  messages never echo the secret.
- Settings › Passwords adds an **Authenticator codes** section (list, Delete,
  Add Authenticator Code…). When a one-time-code field is focused, entries whose
  issuer/service or account domain matches the page host appear in the bar as
  "Use 123456 (Issuer)"; the code is recomputed at click time, so a bar left
  open over a period boundary never fills a stale code. Private tabs never see
  codes.
- Degradation: without a Secret Service the list is simply empty, saving reports
  "Could not save the code to the system keyring." and nothing crashes.

## Limits / non-goals

- **No Apple Messages or iCloud integration.** SMS codes that only arrive in
  Messages on a Mac are not available on Linux; the UI says so in
  `search://about`, Settings › Passwords and the README.
- No reading of SMS, notification daemons, phone sync or other apps' databases.
- No auto-fill: every code needs a click in the bar; private tabs offer none.
- No sync of TOTP entries between machines (export/import of credentials is
  unaffected).
- No HOTP/counter codes, no push/passkey OTP. Passkeys (WebAuthn) remain
  unavailable on WebKitGTK — see [`webauthn-status.md`](webauthn-status.md).

## Tests

- `linux/tests/test_password_tools.c` — clipboard heuristic positive/negative
  cases (grouped, alphanumeric, German wording, currency, dates, TAN word
  boundaries, ambiguity).
- `linux/tests/test_login_js.js` — German OTP field hints reported, plain fields not.
- `linux/tests/test_otp.c` — Base32, RFC 4226 HOTP vectors, RFC 6238 TOTP
  vectors (SHA-1/256/512), period/digit validation, `otpauth://` parsing and
  refusals, store round trip, host matching (exact/brand/email/phishing shapes),
  keyring degradation without a running Secret Service.
- `linux/tests/test_i18n_coverage.py` — all new UI strings have German entries.
