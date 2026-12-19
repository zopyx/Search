# WebAuthn / Passkeys on Linux — status note

**Check date:** 2026-12-19 (initial check 2026-12-18, re-checked unchanged)
**Status:** **not feasible today — watch upstream; no fake implementation**

This note is the reference for the Linux port's passkey/WebAuthn limitation. It records
the checked WebKitGTK versions, build flags and public API state. No WebAuthn logic was
changed and no passkey UI or code path is simulated.

## Result in one sentence

WebKitGTK can be built with WebAuthn in the current 2.55 development series, but as of
2.55.2 it has **no public GLib/GTK WebAuthn API, no platform authenticator/transport,
and rejects every request with `NotSupportedError`**; the latest stable release, 2.54.5,
is still built with `ENABLE_WEB_AUTHN=OFF`. Therefore Search for Linux cannot offer real
passkeys today and **no fake passkey implementation will be built**.

## Checked versions

| Version | Role at check date | WebAuthn build state | Public API |
|---|---|---|---|
| WebKitGTK 2.54.5 | latest stable (released 2026-12-14) | `ENABLE_WEB_AUTHN=OFF` (`Source/cmake/WebKitFeatures.cmake` default; no GTK override) | none |
| WebKitGTK 2.55.1 / 2.55.2 | unstable, first releases toward 2.56 (2026-12-02 / 2026-12-18) | `ENABLE_WEB_AUTHN=ON` by default on GTK/WPE, but `WebAuthenticationEnabled` defaults to `false` at runtime | none |
| WebKitGTK 2.52.6 | `.sysroot` fallback and Ubuntu 26.04 system package | `ENABLE_WEB_AUTHN=OFF` | none |
| WebKit main / `webkitgtk-2.55.2` | current upstream source | build flag ON, runtime pref OFF, `glib/WebAuthenticatorCoordinatorProxyGLib.cpp` is a stub | none |

No 2.56 release exists as of 2026-12-18; 2.55.x is the development branch leading to
2.56. Stable distributions currently ship 2.52/2.54 (Ubuntu 26.04: 2.52.6, Debian
unstable/testing: 2.54.4, Fedora 44: 2.54.3), all on the old side of the WebAuthn build
change and without a GLib WebAuthn backend or public API.

## Repository check (Search for Linux)

- The build prefers a local WebKitGTK **2.54.5** (`../../WebKit-deps/install`), falls
  back to the unpacked `.sysroot` (2.52.6), and otherwise uses the system
  `webkitgtk-6.0` pkg-config package (`linux/Makefile`). CI installs
  `libwebkitgtk-6.0-dev` on Ubuntu 24.04 (`.github/workflows/linux.yml`). README
  requirement: Ubuntu 24.04+ or a distribution with WebKitGTK 6.0.
- The local WebKitGTK 2.54.5 build has `ENABLE_WEB_AUTHN:BOOL=OFF` in
  `../../WebKit/WebKitBuild/GTK/CMakeCache.txt` (line 812); no Search build script or
  packaging step sets `ENABLE_WEB_AUTHN`.
- `linux/src` contains **no WebAuthn/Passkey API calls**: the only references are the
  static "not available on Linux" texts in `linux/src/main.c`, `linux/src/internal.c`
  and their German translation in `linux/src/i18n.c`.
  `webkit_web_context_*` is used only for the default context and the `search://` URI
  scheme.
- Neither the local 2.54.5 headers (87 files in
  `../../WebKit-deps/install/include/webkitgtk-6.0/webkit/`) nor the `.sysroot` 2.52.6
  headers (86 files), nor the exported symbols of either local
  `libwebkitgtk-6.0.so.4`, contain `WebAuthn`, `Passkey`, `PublicKeyCredential` or
  `WebAuthenticator`.

## Upstream evidence

1. **2.54.x is built without WebAuthn.**
   `Source/cmake/WebKitFeatures.cmake` (also in 2.54.5) defines:
   `WEBKIT_OPTION_DEFINE(ENABLE_WEB_AUTHN "Toggle Web AuthN support" PRIVATE OFF)`.
   Only `OptionsMac.cmake` and `OptionsIOS.cmake` override it to `ON`. `OptionsGTK.cmake`
   in 2.52.6, 2.54.0 … 2.54.5 has no `ENABLE_WEB_AUTHN` entry.
   https://github.com/WebKit/WebKit/blob/webkitgtk-2.54.5/Source/cmake/WebKitFeatures.cmake#L316

2. **2.54.x release notes mention no WebAuthn.** The `.news` files for 2.54.0 through
   2.54.5 and the 2.54.0/2.54.5 announcements contain no WebAuthn/WebAuthentication API
   item. https://webkitgtk.org/2026/09/16/webkitgtk2.54.0-released.html ,
   https://webkitgtk.org/2026/12/14/webkitgtk2.54.5-released.html

3. **2.55.x turns the build option ON, but only as a stub.**
   Commit `7d8e3d4a7ae0` / `327730@main` (2026-11-25, bug 322346, "[GLib] Allow building
   Webauthn support") sets `WEBKIT_OPTION_DEFAULT_PORT_VALUE(ENABLE_WEB_AUTHN PRIVATE ON)`
   in `OptionsGTK.cmake` (line 140) and `OptionsWPE.cmake` (line 95). It also adds
   `Source/WebKit/UIProcess/WebAuthentication/glib/WebAuthenticatorCoordinatorProxyGLib.cpp`.
   In 2.55.1 and 2.55.2 that file's `performRequest()` rejects every request with
   `ExceptionCode::NotSupportedError, "Not implemented."`; `isUserVerifyingPlatformAuthenticatorAvailable()`,
   `isConditionalMediationAvailable()` and all `getClientCapabilities()` entries return
   `false`. https://github.com/WebKit/WebKit/commit/7d8e3d4a7ae0 ,
   https://bugs.webkit.org/show_bug.cgi?id=322346 ,
   https://github.com/WebKit/WebKit/blob/webkitgtk-2.55.2/Source/WebKit/UIProcess/WebAuthentication/glib/WebAuthenticatorCoordinatorProxyGLib.cpp

4. **The feature stays off at runtime on GTK/WPE.**
   `WTF/Scripts/Preferences/UnifiedWebPreferences.yaml` sets
   `WebAuthenticationEnabled` to `false` for `PLATFORM(GTK) || PLATFORM(WPE)`
   (`status: embedder`), so even a 2.55 build does not expose the feature to pages unless
   an embedder turns it on — and there is no public GTK/GLib API to do that or to supply
   a passkey provider. https://github.com/WebKit/WebKit/blob/main/Source/WTF/Scripts/Preferences/UnifiedWebPreferences.yaml

5. **No public GLib/GTK API.** In 2.55.2 and main there is no `WebKitWebAuthn*`,
   `WebKitWebAuthenticationRequest*`, `WebKitPublicKeyCredential*`, or
   `WebKitPasskey*` header; `WebKitWebView.h.in`, `WebKitWebContext.h.in` and
   `WebKitSettings.h.in` contain no WebAuthn/passkey symbols. The API directory
   `Source/WebKit/UIProcess/API/glib/` has no WebAuthn header. The
   `WebAuthenticationEnabled` preference is internal (`status: embedder`), not a
   `WebKitSettings` property.

6. **Upstream work is still pending.**
   - Bug 205350 "[WPE][GTK] Support WebAuthn" is still open (`NEW`); comments point to
     the linux-credentials/credentialsd portal API as the likely backend and state that
     nobody has implemented the platform side yet.
     https://bugs.webkit.org/show_bug.cgi?id=205350
   - Bug 320957 "FIDO cross-device (hybrid / caBLE v2) WebAuthn transport for the GTK & WPE
     ports" (open, `NEW`, 2026-08-03) describes a proposed stacked series that would add a
     GLib HID backend, hybrid transport, and a public GTK API
     (`WebKitWebAuthenticationRequest`). It is not merged and no such API exists in
     2.55.2 or main. https://bugs.webkit.org/show_bug.cgi?id=320957
   - The 2.55.1 and 2.55.2 release notes list no WebAuthn feature or passkey API
     (2.55.1 adds Global Privacy Control API, not WebAuthn).
     https://webkitgtk.org/2026/12/02/webkitgtk2.55.1-released.html , https://webkitgtk.org/releases/webkitgtk-2.55.2.tar.xz.news

## Recommendation

**Not feasible today / watch upstream.** Keep Passkeys/WebAuthn marked as unavailable on
Linux, keep the password/one-time-code fallback, and do not advertise or simulate
passkeys. **No fake WebAuthn implementation will be built** (no synthetic
`navigator.credentials` shim, no stored-password masquerading as a passkey).

Re-check this note when one of these happens:
- WebKitGTK adds a public GTK/GLib WebAuthn/platform-authenticator API (track bug 205350
  and bug 320957, and watch WebKitGTK release notes);
- a stable WebKitGTK release newer than 2.54.x (e.g. 2.56) actually ships a working GLib
  backend beyond the `NotSupportedError` stub;
- the app raises its WebKitGTK minimum version;
- WebKitGTK gains a public WebExtensions API (would also affect issues #8/#9/#23).

## Related places

- `linux/README.md` — "Passkeys and verification codes" section (links here),
  "Still to port" and the macOS-services table.
- `docs/macos-services.md` — consolidated status of all macOS-only services
  and their Linux alternatives.
- `README.md` — feature parity table row "Passkeys / WebAuthn" and the intro
  list of macOS-only services.
- `linux/src/main.c` — Settings › Passwords, row "Passkeys (WebAuthn)".
- `linux/src/internal.c` — `search://about`.

All three user-facing places use the same statement (2.54.5 built without
WebAuthn, 2.55 development series has no public GTK/GLib API and rejects every
request, sign in with password or clipboard one-time code) and the same
fallback; there is no passkey toggle or placeholder UI.

## Issue tracking

Checked 2026-12-18: issues
[#8](https://github.com/zopyx/Search/issues/8) (1Password extension),
[#9](https://github.com/zopyx/Search/issues/9) (Bitwarden extension) and
[#23](https://github.com/zopyx/Search/issues/23) (Dashlane popup) are all
closed as `not planned` with the labels `upstream`, `linux-not-applicable`,
`linux-limitation`. The closure reason — the Linux port does not run WebKit's
WebExtensions engine (no usable public WebExtensions API in WebKitGTK,
`ENABLE_WK_WEB_EXTENSIONS=OFF`) — still holds and is independent of WebAuthn.
Password-manager passkey flows would need either that extension engine plus a
WebAuthn-capable WebKitGTK, or a native browser passkey backend; neither
exists. Each issue carries a closure comment from 2026-12-17 naming the
missing WebExtensions engine and pointing to the README (none links to this
note directly, none mentions WebAuthn); no issue was reopened and no
implementation was started. Re-checked 2026-12-19: all three are still closed
as `not planned` with the same labels.

## Re-checks

- **2026-12-19 — no change.** webkitgtk.org lists 2.54.5 as newest stable and
  2.55.2 as newest development release (no 2.54.6 or 2.55.3); the WebKit tags
  stop at `webkitgtk-2.55.2`; 2.55.2 still sets `ENABLE_WEB_AUTHN ON` in
  `Source/cmake/OptionsGTK.cmake` line 140 and its
  `WebAuthenticatorCoordinatorProxyGLib.cpp` `performRequest()` still answers
  `NotSupportedError "Not implemented."`; the GLib API directory still holds
  only the HTTP `WebKitAuthenticationRequest`/`WebKitCredential` headers; bugs
  205350 and 320957 are still `NEW`; issues #8/#9/#23 remain closed as
  `not planned`.

