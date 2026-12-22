# Search for Linux

**Search for Linux** is an AI-based port of the macOS browser [Search](https://github.com/driceroland/Search) by [Office Commun](https://officecommun.com) — a small, fast, quiet web browser with its tabs down the left and a page taking the rest of the window.

The Linux port has been accomplished with human assistance by AI by [Andreas Jung](https://www.andreas-jung.com) · [andreas@andreas-jung.com](mailto:andreas@andreas-jung.com). It is written in C against **GTK 4** and **WebKitGTK 6.0** (the same WebKit engine, built locally with video and audio); the code lives in [`linux/`](linux/).

![Search, with its tabs down the left and a page taking the rest of the window](.github/screenshot.png)

**[Download for Linux →](https://github.com/zopyx/Search/releases)** · prebuilt x86_64 tarballs (tags `linux-v*`) with an Ed25519-signed SHA-256 checksum · [update policy, signatures and installation](docs/linux-updates.md) · [upstream macOS download](https://searchbrowser.app)

### Build and run (Linux)

- **Requirements (Ubuntu 24.04+ or a distribution with WebKitGTK 6.0):** `libgtk-4-dev`, `libwebkitgtk-6.0-dev` (runtime: `libwebkitgtk-6.0-4`), `libsecret-1-dev`, GStreamer plugins for video/audio.
- **Build:** `make -C linux` and run `./linux/search`; tests: `make -C linux test` or the full quality gate `make -C linux test-all`. See [`linux/README.md`](linux/README.md) for the full feature list, shortcuts, configuration paths, and how to build WebKitGTK 2.54.5 from source.
- **Parity:** browser features are ported progressively (tabs/spaces/pins/split view, bookmarks bar and folders, history/downloads, reader, site card, passwords/autofill, privacy & ad-block lists, live suggestions, DevTools/Inspect Element everywhere, Google page translation, themes, profiles, multiple windows, Markdown/archives, picture-in-picture float window with media keys (MPRIS), HTML5 video fullscreen, …). macOS-only Apple services are not available and are not simulated: iCloud sync (explicit export/import instead; folder sync out of scope), Handoff (local link handover via `.desktop`/XDG instead), Messages verification codes (clipboard OTP and local TOTP instead), Apple Passwords/Keychain shared groups and Passkeys/WebAuthn (WebKitGTK has no public WebAuthn API yet), AppleScript automation (replaced by the read-only Unix-socket scripting API and `linux/search-script`), and the App Store/notarized updater (GitHub Releases with an Ed25519-signed SHA-256 checksum and verified user-local install instead). The consolidated status, portable sub-points checked and links to the existing notes are in [`docs/macos-services.md`](docs/macos-services.md); see also [`docs/webauthn-status.md`](docs/webauthn-status.md), [`docs/otp-sources.md`](docs/otp-sources.md), [`docs/ai-agent-scripting.md`](docs/ai-agent-scripting.md) and [`docs/linux-updates.md`](docs/linux-updates.md). The full Chrome extension engine is not available either (the Linux port has a lighter loader — see the parity table). Updates come from GitHub Releases with a stable/beta channel and optional target version, an Ed25519-signed SHA-256 checksum verified against the built-in release key, and a verified user-local install; see [`docs/linux-updates.md`](docs/linux-updates.md).

### Upstream macOS browser

The original **Search for macOS** by Office Commun is available at [searchbrowser.app](https://searchbrowser.app) (macOS 14 or later, free, 10–11 MB download) or with [Homebrew](https://brew.sh): `brew install --cask search-browser`. Installed it from `driceroland/tap/search` before? Nothing to change: both casks install the same signed app, and Search updates itself.

#### Test suites and parity

<!-- test-badges:start -->
[![Linux port CI](https://github.com/zopyx/Search/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/zopyx/Search/actions/workflows/linux.yml)
[![Test parity CI](https://github.com/zopyx/Search/actions/workflows/test-parity.yml/badge.svg?branch=main)](https://github.com/zopyx/Search/actions/workflows/test-parity.yml)
[![macOS original tests: 1032 files](https://img.shields.io/badge/macOS_original_tests-1032_files-007ec6)](linux/tests/TEST_OVERVIEW.md)
[![XCTest functions: 3369](https://img.shields.io/badge/XCTest_functions-3369-007ec6)](linux/tests/TEST_OVERVIEW.md)
[![Linux tests: 112 files](https://img.shields.io/badge/Linux_tests-112_files-44cc11)](linux/tests/TEST_OVERVIEW.md)
[![Linux-specific tests: 66](https://img.shields.io/badge/Linux--specific_tests-66-44cc11)](linux/tests/TEST_OVERVIEW.md)
[![Ported from macOS: 46 test files](https://img.shields.io/badge/Ported_from_macOS-46_test_files-1f9d55)](linux/tests/TEST_OVERVIEW.md)
[![Tests passing: 112/112](https://img.shields.io/badge/Tests_passing-112%2F112-44cc11)](linux/tests/TEST_OVERVIEW.md)
[![UI tests passing: 44/44](https://img.shields.io/badge/UI_tests_passing-44%2F44-44cc11)](linux/tests/TEST_OVERVIEW.md)
[![Parity tracked: 160/1032](https://img.shields.io/badge/Parity_tracked-160%2F1032-dfb317)](linux/tests/TEST_OVERVIEW.md)
[![C unit coverage: 85.4%](https://img.shields.io/badge/C_unit_coverage-85.4%25-44cc11)](linux/tests/TEST_OVERVIEW.md)
<!-- test-badges:end -->

Badges and counts are generated by `python3 linux/tests/test_overview.py --write`; the full table lives in [`linux/tests/TEST_OVERVIEW.md`](linux/tests/TEST_OVERVIEW.md). The coverage badge is C unit-test line coverage measured with gcov by `make -C linux coverage` (report in `linux/build/coverage/report/summary.txt`, snapshot in `linux/tests/COVERAGE.json`); JS, Python and Xvfb UI line coverage are not measured (UI coverage stays separately reported as passing Xvfb scenarios). The quality gate is `make -C linux test-all`.

#### Feature parity: macOS vs. Linux

Legend: ✅ implemented · 🟡 partial (see notes) · ❌ not ported yet (in progress, see branch) · ➖ macOS-only / not available on Linux.

| Feature | macOS (Search) | Linux port | Notes |
|---|---|---|---|
| Main menu bar (File/Edit/View/Tabs/Bookmarks/History/Window/Help) | ✅ native menu bar | ✅ | `☰` hamburger (default) or standard menu bar (Settings › Appearance › Standard menu bar); `GtkPopoverMenu`/`GtkPopoverMenuBar`/`GMenu`, `F10`; entries enable/tick from context |
| Keyboard shortcuts + editor | ✅ full macOS key map, Settings editor | ✅ | Mac defaults mapped to Ctrl/Alt, editable in Settings › Keyboard & Mouse › Shortcuts |
| One-field address bar / omnibox | ✅ history completion, engine suggestions | ✅ | History/books/suggestions completion, IDN, email-typo, fuzzy, clean links, `@keyword`, commands |
| Tabs, Spaces, pins, session restore | ✅ | ✅ | Lazy restore, spaces, pins, closed tabs, drag reorder, duplicate/mute |
| Private tabs | ✅ dedicated cookie jar, nothing kept | ✅ | Ephemeral `WebKitNetworkSession`, Ctrl+Shift+N, excluded from history/session/passwords |
| Split View (up to 4 panes) | ✅ drag dividers, focus outline, shortcuts | ✅ | Draggable `GtkPaned` dividers, focus outline, Ctrl+Alt+N/Shift+N, Ctrl+Alt+←/→, pane size in session |
| Tab groups | ✅ groups, headers, rename/delete | ✅ | Group header/collapse, New/Move/Leave Group, persisted |
| Tab memory / Keep Site Awake | ✅ | ✅ | Sleep after idle/limit, restore URL+scroll+history; per-tab/pin Keep Awake. WebKitGTK runs one web process per tab (blank page ~190 MB) and keeps a closed/slept tab's process cached for up to 5 minutes; see "Memory and CPU" in [`linux/README.md`](linux/README.md) (issue #18) |
| Scrolling / browsing speed | ✅ smooth wheel scrolling, 60 Hz or 120 Hz pages (Settings › Browsing › Advanced) | 🟡 | WebKitGTK defaults (smooth wheel scrolling, hardware acceleration) are on; frame rate follows the monitor refresh (no 120 Hz override, WebKitGTK cannot exceed the display); measured 60–62 fps on an 80,008-element long-chat page, identical to a bare WebKitGTK window, ~240,000 elements drops a few frames in both; page scripts do not rescan the DOM every 250 ms or every second (media detection cached, issues #15, #18, #19) |
| Peek / hover tab previews | ✅ | ✅ | Delayed WebKit snapshot popover on tab rows (pins: tooltip/folder only) |
| Peek at a link | ✅ panel, nested peeks, stays with tab | ✅ | Modified click or middle-click opens the link in a `GtkOverlay` panel with a `WebKitWebView`; nested peek stack, Escape/outside click/× closes only the innermost, tab-bound stacks hide/pause/restore with their tab, Keep as Tab; Settings › Keyboard & Mouse › Peek at a link (Off, Shift/Ctrl/Alt-click, Middle-click, Alt+Shift, Alt+Ctrl); opt-in Mission Control for peeks (Every Peek): whole-window overview grouped by owner tab with WebKit snapshots, pick/close/Close all peeks, media paused while open; `ui_link_peek_xvfb.sh` |
| Unread badges, tab offers | ✅ | ✅ | Unread dot/count on background tabs; clicking the tab you are on turns its row (or its tab across the top) into an address field with the offers list under it: matching open tabs and pins first (relevance ranking in `taboffers.c`), then bookmarks/history, commands and a search row; ↑/↓ walk, Return takes the picked row or goes where what was typed points, Ctrl+Return opens it in a new tab behind (Ctrl+Shift+Return in front), Escape cancels, clicking elsewhere keeps what was typed (`test_taboffers.c`, `ui_tab_offers_xvfb.sh`) |
| Pinned folders / live folders | ✅ | ✅ | Named pin folders, collapsible headers, Keep Awake persisted; session restore adds pins in one pass and rebuilds the pinned box once (1500 pins/300 folders ready with the window, issue #17; `ui_many_pins_xvfb.sh`) |
| Sidebar layouts / tabs across the top / icons only | ✅ | ✅ | Layout sidebar/top, compact icons-only strip (hover-× on every tile after 0.5 s), configurable buttons; top layout hides sidebar |
| What's playing | ✅ | ✅ | JS media bridge: Play/Pause/Mute/go to tab in sidebar foot |
| YouTube Shorts / video quality (issue #22) | ✅ (upstream #2278: blurry Shorts, the ad blocker reworks player data) | ✅ | Measured in WebKitGTK 2.54.5 with the port's settings: YouTube's ladder goes to 1080×1920 (VP9 + Opus over MSE) and the port plays 1080p at 30 fps with 0 dropped frames; the level YouTube picks follows the player box and matches Chrome at the same viewport (480p for a 430×764 Shorts player, 720p at scale 2, 360p on the watch page); no player-data rewriting, content rules only; see "YouTube Shorts and video quality" in [`linux/README.md`](linux/README.md) |
| In-browser video calls / WebRTC (issue #25) | ✅ Meet, Telemost, Teams, Zoom web calls | ❌ | WebKitGTK 2.54.5 (local build, `ENABLE_WEB_RTC=OFF`) and the prebuilt 2.52.6 in `.sysroot` have no `RTCPeerConnection` (`RTC=undefined Rtp=undefined Data=undefined GUM=true` in the real app), so WebRTC calls cannot start; Telemost's client checks `window.RTCPeerConnection` itself. Platform limit of the WebKitGTK build/package. Port-side: `data/pip.js` no longer rescans the whole document four times a second on shadow-DOM pages (30k-element call-like page: 3.6 % → 1.5 % WebProcess CPU, bare WebKitGTK 1.7 %); see "In-browser video calls" in [`linux/README.md`](linux/README.md) |
| Bookmarks bar + folders + manager | ✅ | ✅ | Bar (titles/icons), folders, context menus, manager, HTML/INI export/import; drag a bookmark to reorder it on the bar or in the manager, drop it onto a folder to move it in, ↑/↓ buttons too (`test_bookmarks.c`, `ui_bookmarks_reorder_xvfb.sh`) |
| Bookmarks import from browsers | ✅ Chrome/Arc/Firefox/Zen/Safari etc. | 🟡 | Netscape HTML + folders; Chrome/Edge/Brave `Bookmarks` JSON, Firefox `bookmarks.json`, Safari `Bookmarks.plist` (XML or binary plist); Arc/Zen native formats not read (`test_migration.c`, [`docs/import-export.md`](docs/import-export.md)) |
| History panel / cleanup / export | ✅ searchable, export, clear | ✅ | Delete entry/host/all, HTML/JSON export, time-range clear |
| Downloads panel | ✅ speed, ask-save, duplicate warn, open/show, screenshots | ✅ | Speed, cancel/resume/retry, open/show/remove, duplicate warn, save dialogs; Screenshots section at the top of the panel listing Search's own captures and, with Settings › Downloads › Show screenshots in Downloads, the desktop screenshot folder (newest first, Open/Show/remove, live folder monitor + listing poll; drag onto a page not ported; `test_screenshots.c`, `ui_downloads_xvfb.sh`) |
| Site card / per-site settings | ✅ | ✅ | ⓘ button/View › Site Settings: per-site adblock, permissions, hide rules, clear site data |
| Site permissions management | ✅ | ✅ | Camera/mic/notifications remembered per host; geolocation uses generic dialog |
| Passwords: save/fill keyring | ✅ macOS Keychain/Apple Passwords | ✅ | libsecret Secret Service, click-only “Sign in as”, save dialog, keyring store |
| Passwords: manager/import/generator | ✅ Chrome/Arc/… import, generator | ✅ | Settings › Passwords, search/edit/delete, generator+entropy, CSV import (Chrome/Edge/Brave/Arc and Safari exports); keychain extraction from Chromium/Safari is macOS-only — use the CSV export (`docs/import-export.md`); shared/Apple sign-ins not applicable |
| Passkeys / WebAuthn | ✅ Apple Passwords | ❌ | No public WebAuthn API in WebKitGTK: stable 2.54.5 is built with `ENABLE_WEB_AUTHN=OFF`; 2.55.x builds the stack but the GLib entry (`performRequest`) rejects every request with `NotSupportedError` ("Not implemented.") and there is no GTK/GLib API or platform authenticator. Sign-in stays on password, clipboard one-time code or local TOTP code; no fake implementation — see [`docs/webauthn-status.md`](docs/webauthn-status.md) |
| Verification codes / one-time codes | ✅ Messages codes | 🟡 | Clipboard OTP offer (grouped and alphanumeric codes, German wording; click to fill) plus optional local TOTP codes (RFC 6238) kept in the system keyring, with otpauth:// import and per-site matching (`test_password_tools.c`, `test_otp.c`); no Apple Messages/iCloud integration on Linux — see [`docs/otp-sources.md`](docs/otp-sources.md) |
| Autofill addresses / payment cards | ✅ | ✅ | Keyring storage, field detection, click-only suggestion bar, Settings › Autofill; no capture prompt yet |
| Forms hardening / secure input | ✅ SecureInput/Vault | ✅ | Secure-input counterpart (`secureinput.c` + `login.js`): password-field focus holds an X11 keyboard grab (`XGrabKeyboard`, xterm-style) or relies on Wayland compositor isolation, released on blur/tab switch/window deactivate/minimise/modal dialog/sleep/close (SecureInput #1911 cases; `test_secureinput.c`, `ui_secureinput_xvfb.sh`); X11 XRecord/XInput2 raw listeners cannot be blocked by a client and link peeks do not engage it. Optional at-rest sealing (AES-256-GCM, Nettle, keyring key or 0600 `atrest.key`) now covers history.jsonl, session.ini (closed tabs), bookmarks.ini and settings.ini (self-describing header, locked instead of overwritten when the key is missing), 0600/0700 hardening, Settings › Security status incl. secure input, password-field hardening (autocomplete/spellcheck off, never logged); Touch ID-style fill proof has no Linux equivalent (click-only fill bar, private tabs excluded) — see [`docs/secure-input-and-at-rest.md`](docs/secure-input-and-at-rest.md) |
| Privacy: clear browsing data | ✅ | ✅ | History/cache/cookies/site data/downloads, time ranges, confirmation |
| Popup blocker | ✅ | ✅ | Toggle + “Popup blocked” bar with show blocked popups; a window the page asks for on a click or key (Google/Apple sign-in, Claude) opens at once as a tab with its opener and session kept; no per-site allow list |
| Custom filters / filter lists | ✅ EasyList/uBlock style + updates | ✅ | ABP subset parser → WebKit content rules; local/URL lists, pause per site, diagnostics |
| Ad blocker (network level) | ✅ pre-network, YouTube/SoundCloud JS | ✅ | ABP lists compiled to content rules, YouTube/SoundCloud rules; per-site pause; no hit counters |
| Google Sheets / Docs editors (issue #20) | ✅ (upstream #2366 open: "An error occurred" card after Return) | ✅ | Checked on Linux: Return in a cell commits its same-origin `…/bind?…&TYPE=xmlhttp` XHR (200) with default settings; the reported console line is WebKit's content-blocker failure and neither the built-in lists nor EasyList/EasyPrivacy match `docs.google.com`; signed-in repro not possible here; see "Google Sheets" in [`linux/README.md`](linux/README.md) |
| Live search suggestions | ✅ opt-in, privacy filtered | ✅ | libsoup async, 8 engines, debounce/cancel, privacy filter, off in private |
| Hide anything for good | ✅ | ✅ | Picker + per-host CSS selectors, applied before paint; edit/show-again in site card |
| Reader mode | ✅ typography, source, theme | ✅ | Options (size/width/theme/source), safe HTML, reload |
| Page outline / find rail / scroll memory / wheel zoom / autoscroll | ✅ | ✅ | Outline panel Ctrl+Shift+O, find count+rail, per-tab scroll memory (live tabs), Ctrl+Wheel zoom, AutoScroll |
| Translate page | ✅ Apple Translation framework | ✅ | Google Translate endpoint (configurable), “Translate to…”, in-place text nodes, Show Original, cache |
| DevTools / Web Inspector | ✅ | ✅ | Developer extras, View/context Inspect Element everywhere, Ctrl+Shift+I/J/C, Developer Mode; no Chrome color skin |
| Reach Servers on This Computer (issue #28) | ✅ https site opt-in to local http servers (WKURLSchemeHandler) | ✅ | Site card **Local network › Reach Servers on This Computer** (https site in Developer Mode, off by default, `reach-local` in `sites.ini`); `fetch`/XHR/EventSource to `localhost`, `127.0.0.0/8`, `[::1]` go through a secure, CORS-enabled `searchlocal://` scheme proxied with libsoup3: CORS preflight sent by Search, streaming responses, no cookies, redirects to other servers refused; WebSockets/workers/CSP limits not covered; `test_reach_local.c`, `test_reach_local_js.js`, `ui_reach_local_xvfb.sh`; see "Reach Servers on This Computer" in [`linux/README.md`](linux/README.md) |
| Take Take Take chessboard / WebGPU (issue #29) | ❌ WebGPU unavailable in Safari 18.6 (WebKit enables it by default only from macOS 26) | ❌ | taketaketake.com renders its chessboard with WebGPU (TypeGPU); the real app on `/daily-puzzles/177` shows the site's "GPU-Schachbrett nicht verfügbar" fallback. `navigator.gpu` is `undefined` in WebKitGTK 2.54.5 and 2.52.6; WebKit's WebGPU is Cocoa-only (`ENABLE_WEBGPU` defaults to `PLATFORM(COCOA)`, the WebGPU target links Metal/ObjC++), and enabling the WebGPU feature only yields `navigator.gpu === null`. Platform limit of WebKitGTK; see "Take Take Take / WebGPU" in [`linux/README.md`](linux/README.md) |
| Small window / More Spaces shortcut (issue #30) | ✅ ⇧⌘O in a small window opens the other-spaces list (upstream #2641) | ❌ | Linux port has no small windows (Little Arc): external links open a tab in the normal browser window, with no Open-in pill, chevron or More Spaces list; the shortcut table (built from `menu.c`) has no such command and `Ctrl+Shift+O` is View › Page Outline (verified in the real app under Xvfb: Outline opens, no spaces menu). The upstream fix lives in macOS `Little.swift` and needs the whole small-window feature first; see "Small window / More Spaces shortcut (issue #30)" in [`linux/README.md`](linux/README.md) |
| Floating new tab after the last tab closes (issue #31) | ✅ with New tab in a floating field on, closing the last page leaves only the field, no extra New Tab tile (upstream #2642) | ❌ | Linux port has no **New tab in a floating field** setting (`newtab.floating`): Settings › Tabs holds only Restore tabs and spaces and Settings search for "floating" finds nothing; `Ctrl+T` always opens a new blank tab as an ordinary column/top-strip row (field in the middle of the New Tab page) and `Ctrl+L` only shows the field at the top of the page, opens no tab (verified in the real app under Xvfb). The upstream fix's hidden placeholder row (`Tab.isFloatingPlaceholder`, `Browser.hiddenRowIDs`) has no Linux counterpart and needs the floating new-tab field first; see "Floating new tab after the last tab closes (issue #31)" in [`linux/README.md`](linux/README.md) |
| Tab dragged out into a window without pins (issue #32) | ✅ option "Tabs dragged out open in a window without pins", Window › Hide/Show Pins in This Window, per-window choice in windows.json (upstream proposal #2627) | ❌ | Linux port has no tab tear-off / Window › Move to New Window (tab row drag only reorders within its space: `on_row_drag_prepare`/`on_row_drop`) and no shared tabs or pins between windows (#734, #2180): Window menu = Minimize, Zoom only; tab row menu has no Move to New Window or Hide Pins; Settings › Tabs holds only Restore tabs and spaces and Settings search for "pins"/"dragged out"/"same tabs" finds nothing (verified in the real app under Xvfb). `Ctrl+N` already opens a fresh Personal space with one New Tab and no pins; see "Window without pins for dragged-out tabs (issue #32)" in [`linux/README.md`](linux/README.md) |
| AI / Agent / MCP / Scripting | ✅ local AI engine, page questions, MCP | 🟡 | Opt-in AI panel (Summarize/Ask/Draft, SSE), Settings › AI + keyring, **local llama.cpp engine** ("Run on this device": pinned Qwen3 1.7B model downloaded with SHA-256 check, `Engine/search-ai-engine.cpp` built by `./engine.sh linux --install`, idle stop), local `linux/search-mcp` stdio server with AI tools **and browser tools** (`browser_status`, `list_tabs`, `open_tab`, `read_page`, `navigate`, `back`, `forward`, `close_tab`, `disconnect`), **agent.sock/AgentControl core** (Settings › Developer › "Let coding agents use Search", user-only socket, in-window Allow / Don't Allow + "see my open tabs" consent, agent-owned tabs never selected/in the session, read-only access to the person's tabs). **Not ported** (documented in [`docs/ai-agent-scripting.md`](docs/ai-agent-scripting.md)): macOS computer-use verbs (click, type, press, scroll, wait_for, outline, screenshot), code-signature "Always allow" trust store, AppleScript/Automation permission (replaced by a read-only Unix-socket **scripting API** + `linux/search-script`), Anthropic/Gemini wire formats and provider sign-in |
| Picture-in-Picture / media keys | ✅ always-on-top video window | ✅ | Float window with live frames, Play/Pause/Mute/Seek, MPRIS media keys, HTML5 video fullscreen in-window; Wayland always-on-top limited to transient parent |
| Chrome extensions | ✅ WebKit extension engine + shims | 🟡 | Lightweight loader: unpacked + CRX2/CRX3 containers with cryptographically verified RSA/ECDSA signatures (nettle), MV2/MV3 subset, `chrome-extension://<id>/` origin via WebKit URI scheme, hidden background WebView with ServiceWorkerGlobalScope-style shim (`self.addEventListener`, `registration`, `clients`, `importScripts`), expanded `chrome.*` shim (`storage`/`tabs`/`windows`/`scripting`/`alarms`/`action`/`i18n`/`runtime` messaging), content scripts (`_locales` `__MSG_*`, `world: MAIN`/`ISOLATED`), popup/options, one-shot native messaging; no real WebKit extension engine (WebKitGTK `ENABLE_WK_WEB_EXTENSIONS=OFF`), no engine-scheduled Service Worker/`FetchEvent` interception, no isolated worlds, `webRequest`/`declarativeNetRequest`, notifications/sidePanel or Chrome Web Store client |
| Extensions on Twitch: 7TV + BTTV + Purple Ads Blocker + Previews (issue #27) | ✅ (macOS 15.4 WebKit extension engine; upstream #2620, 1.0.29/macOS 27.3) | 🟡 | No crash/slowdown reproduced in the Linux port on live Twitch with all four real CRX3 packages (45 s + channel switching alive, 1.8–2.2 GB WebProcess RSS with and without extensions); fixed the port's multi-extension interference (per-extension `chrome` wrapper, real `getManifest`, `storage.onChanged`, `__MSG_*` localization, MAIN world unwrapped, namespaced reply routing); loader now serves `chrome-extension://` resources, runs background workers as a shimmed hidden WebView and verifies CRX signatures; platform limit remains: no real WebKit Service Worker engine/fetch interception or declarativeNetRequest rules; see "Chrome extensions on Twitch" in [`linux/README.md`](linux/README.md) |
| Profiles | ✅ | ✅ | Profile switcher, separate config/data/keyring namespace |
| Multiple windows | ✅ | ✅ | Ctrl+N / Ctrl+Shift+W, shared profile stores; per-window size/position saved in each profile's `session.ini`, clamped to the monitor and restored at startup (Wayland restores size only) |
| Spaces extras (colours, gradients, export) | ✅ | ✅ | Space Settings colour/gradient/icon, Spaces export/import JSON |
| Themes / new-tab background | ✅ murals, sticker packs, gradients, own image | ✅ | Colour/gradient/mural CSS presets, ten code-drawn sticker packs (`data/stickers.js`: canvas scatter with die-cut edges, density/scale, 10 packs, `search://newtab`), own image (copied to config) |
| Darken light pages | ✅ per-site toggle | ✅ | Global setting plus per-site override in Site Settings (both ways); CSS filter limits (cross-origin frames, fixed elements) |
| Settings: multi-page, search, transfer, reset | ✅ ~40 sections | ✅ | Sidebar pages, live search, export/import settings+shortcuts, reset; some Mac-only sections absent |
| Omnibox commands / keywords / clean links | ✅ | ✅ | `@keyword` searches, `priv tab`, `hide el`, fuzzy, email typo, CleanLink open/copy, IDN; **Go to selected address** in the page right-click menu (top of the selection menu; on a link after Copy Clean Link; `go-to-selection` setting; `src/gotoselection.c`, `data/selection.js`, `test_gotoselection.c`, `test_selection_js.js`, `ui_goto_selection_xvfb.sh`) |
| Local files: Markdown preview/editor | ✅ local + remote | ✅ | Safe Markdown renderer, Edit/Ctrl+S save, remote fetch/reload |
| Text viewer / archives / PDF | ✅ | ✅ | Encoding detection, ZIP/TAR list + safe extract, ZIP64, encrypted ZIPs (ZipCrypto, WinZip AES with password prompt), PDF via WebKit; no multi-disk/PKWARE strong encryption, 7z/RAR |
| Import / export / welcome / what's new | ✅ all browsers + passwords + extensions | ✅ | Import dialog (Netscape, Chrome/Edge/Brave JSON, Firefox JSON, Safari `Bookmarks.plist` XML or binary plist, Chrome History/Firefox `places.sqlite`/Safari `History.db` SQLite, Search or Safari-export history JSON, password CSV incl. Safari, spaces/settings), open tabs from Chrome/Chromium/Edge/Brave session files (SNSS) into a new space, unpacked Chrome-style extension folders, Export menu incl. Folder, Welcome/What's New; keychain password extraction, Safari extension import, Safari-export ZIP and Arc/Zen session formats are not supported (`docs/import-export.md`) |
| Auto-updater / About / relaunch | ✅ signed Office Commun updates | ✅ | Version 0.02.0 in About, update policy (stable/beta channel, exact target version, interval), Ed25519-signed SHA-256 checksum verified against the embedded release key, verified user-local install (`~/.local/share/search-linux/installed`, rollback kept) or tarball download to Downloads, Relaunch, Settings › Updates; `docs/linux-updates.md`; no silent install and no ML-DSA release-feed signature (Ed25519 checksum signature instead) |
| HTTP auth / proxy auth / client certificates | ✅ | ✅ | Basic/Digest/Proxy auth dialog + libsecret remember, PEM/PKCS#12 client certs + PIN; certificate choices remembered per site in the system keyring (libsecret `...HTTPCert`), stored-certificate picker enumeration/forget, silent reuse after restart, graceful fallback when the keyring or certificate file is unavailable (`test_http_cert.c`, `ui_http_client_cert_xvfb.sh`) |
| Per-space proxy (issue #26) | 🟡 browser-wide only; per-space asked for in upstream #2619 | ✅ | Space Settings › Proxy: Use browser setting / Direct / Custom (`http://host:port`, `socks5://host:port`); an overridden space keeps its own `WebKitNetworkSession` (own cookies/sign-ins under `<profile data>/spaces/<space-id>`), fails closed when the proxy is unreachable or the stored value is invalid, and rebinds live tabs on change; `test_spaceproxy.c`, `ui_space_proxy_xvfb.sh`; see "Per-space proxy" in [`linux/README.md`](linux/README.md) |
| DNS retry / captive portal | ✅ | ✅ | Friendly error page + native Retry, DNS retries 1/3/8 s, captive-portal probe + banner/Open Login Page; always on after failed loads |
| Fullscreen / motion / scrollbar / transparency polish | ✅ | ✅ | F11/Esc fullscreen + sidebar hide, reduce motion, scrollbar system/overlay/hidden, glass CSS when composited with in-app backdrop blur for glass panels over pages on GTK 4.22+, pointer lock, screenshot to Downloads + notification, desktop screenshot folder watcher/list in Downloads (Settings › Downloads › Show screenshots in Downloads); no backdrop blur of the desktop or other windows behind the window |
| Default browser / `.desktop` / desktop notifications / single instance | ✅ system integration | ✅ | `search.desktop` + installer/`make install-desktop`, xdg-mime/xdg-settings, Settings › Integration, GApplication single instance + URL forwarding, download notifications; opt-in mailto/webmail handler (Settings › Integration, `x-scheme-handler/mailto` registered only while enabled, validated Gmail/Outlook/Fastmail/custom compose URL templates, `xdg-email` fallback) |
| Accessibility / high contrast / i18n / TidyTitles | ✅ | ✅ | Settings › Accessibility (high contrast text, larger roomier tabs, reduced motion, visible focus rings, TidyTitles), accessible labels/focus; full English/German UI (catalogue, GTK wrapper, German GMenu, `SEARCH_LANG`/locale selection, issue #4). TidyTitles is rule-based on Linux (trimming, unread counters, noisy site suffixes, 48-character limit, own title kept for history/search/window, private tabs untouched; `src/titles.c`, `test_titles.c`, `ui_a11y_tidy_xvfb.sh`) instead of Apple Intelligence's on-device model |
| iCloud sync | ✅ iCloud (`ICloudSync.swift`, `SYNC.md`) | ➖ | No Linux counterpart: iCloud/CloudKit has no Linux API and folder sync is deliberately out of scope. Move data with explicit local export/import — bookmarks HTML/INI, spaces JSON or `session.ini`, settings transfer, profile directory copy — see [`docs/macos-services.md`](docs/macos-services.md#icloud-sync), [`linux/README.md`](linux/README.md#folder-sync--icloud) and [`docs/import-export.md`](docs/import-export.md) |
| Handoff | ✅ `Handoff.swift` | ➖ | No freedesktop cross-device equivalent; not simulated. Local link handover from other desktop apps is implemented with the `.desktop` entry, `xdg-mime`/`xdg-settings` and single-instance command-line forwarding — see [`docs/macos-services.md`](docs/macos-services.md#handoff) and [`linux/README.md`](linux/README.md#app-integration-on-linux) |
| Verification codes: Apple Messages / iCloud Keychain | ✅ Messages codes | ➖ | Apple Messages/iCloud code source is macOS-only; no Linux API and not simulated. Use the clipboard OTP offer and optional local TOTP codes in the system keyring (row “Verification codes / one-time codes” above) — see [`docs/otp-sources.md`](docs/otp-sources.md) and [`docs/macos-services.md`](docs/macos-services.md#messages-verification-codes) |
| Apple Passwords / Keychain shared groups | ✅ Apple Passwords / iCloud Keychain | ➖ | Shared groups and iCloud Keychain sync have no counterpart; local logins, autofill addresses/cards and TOTP live in the desktop keyring through libsecret Secret Service. Chromium/Safari keychain extraction is macOS-only — use the password CSV export ([`docs/import-export.md`](docs/import-export.md)); passkeys remain unavailable on WebKitGTK — see [`docs/webauthn-status.md`](docs/webauthn-status.md), [`docs/secure-input-and-at-rest.md`](docs/secure-input-and-at-rest.md) and [`docs/macos-services.md`](docs/macos-services.md#apple-passwords-and-keychain) |
| Safari app extensions / Share extension | ✅ Safari extensions, share sheet | ➖ | WebKitGTK has no Safari extension model and there is no share sheet; not simulated. Extensions load through the port's unpacked/CRX loader (row “Chrome extensions” above), and sharing is manual via copy/bookmark or the file manager — see [`docs/macos-services.md`](docs/macos-services.md#safari-app-extensions-and-share-extension) and [`docs/import-export.md`](docs/import-export.md) |
| AppleScript automation | ✅ `Search.sdef` / `Scripting.swift` | ➖ | AppleScript and the Automation permission do not exist on Linux; replaced by the opt-in read-only JSON Unix-socket scripting API (`Script/script.sock`) with the `linux/search-script` CLI (Settings › Developer grants access). Settings are edited in Settings › General…Advanced (`settings.ini`) — see [`docs/ai-agent-scripting.md`](docs/ai-agent-scripting.md) and [`docs/macos-services.md`](docs/macos-services.md#applescript-automation) |
| App Store / notarized auto-update | ✅ App Store, Office Commun signed updater, notarization | ➖ | No Linux equivalent; not simulated. GitHub Releases updater with stable/beta channel, exact target version, Ed25519-signed SHA-256 checksum verified against the built-in release key, verified user-local install with rollback and Relaunch; never silent — see [`docs/linux-updates.md`](docs/linux-updates.md) and [`docs/macos-services.md`](docs/macos-services.md#app-store-and-notarized-updates) |

_Tracked as 33 cards on the local Kanban board `search-linux-parity`; all 33 cards are implemented, remaining gaps are noted per row._

---

## What it is

Search is a browser with nothing in the way. A row of tabs — down the left, or across the top if you prefer — and the page. There is no toolbar, no start page, no sidebar of suggestions, no account to sign into, nothing that wants your attention. You type an address or a few words in one field and you are on the page.

It uses **WebKit**, the engine already inside every Mac (it is what Safari runs on). The app takes up about 19 MB on Apple silicon and 21 MB on Intel Macs. There is no second copy of Chromium to download, update and keep in memory.

It was built by a design studio that spends its whole day in a browser and was tired of the ones that had become products. This one is a tool.

## What it does

- **One field.** Type an address to open a page or a few words to search. Search completes addresses from your history. To see suggestions as you type, turn on **Suggestions from your search engine** in Settings.
- **Tabs that stay out of the way.** Pin the pages you keep open all day and they shrink to a letter or their icon. Tabs from your last session come back instantly and cost nothing until you click them. `⌘K` lists your open tabs by name.
- **Keep an important site running.** Enable Keep selected sites awake in Settings › Tabs, then choose Keep This Site Awake in the site card. It prevents sleeping and automatic closure, even under memory pressure, at the cost of more memory. Private choices last only in that tab; manual closing still works.
- **Up to four pages side by side.** Drag a tab onto a page or press `⌥⌘N` to split it. Choose Tabs › Add Page to Split View to add another pane. Drag a divider to resize the panes. The outline shows which page receives keyboard commands.
- **Reading mode.** `⇧⌘R` strips a page down to the article.
- **Hide anything, for good.** `⇧⌘H`, then click a cookie banner, a newsletter overlay, a rail of "related" nonsense — it goes, and it is still gone on that site next time, before the page has drawn a single frame.
- **An ad blocker that runs before the page.** Third-party trackers and ad networks are stopped at the network level, so there is nothing to render and nothing to slow down. On by default, off per site if something breaks.
- **Video that follows you.** `⇧⌘P` lifts the video out of the page into a small window that stays above everything, including other apps.
- **Passwords, in your keychain.** Search offers to save a sign-in once it has actually worked, and offers your saved accounts, and the Mac's passkeys for the site, under the field when you click it — the way Safari does, never filling anything on its own. Everything lives in the macOS keychain, encrypted by the system, readable only by Search. Bring yours in from Chrome, Arc, Dia, Brave or Edge in one click; nothing leaves the Mac. Keep them in Apple's Passwords app instead? Turn it on in Settings › Passwords and its accounts and verification codes come up under their box too.
- **Verification codes from Messages.** Focus the verification field in a regular HTTPS tab. If macOS offers a recent code, click it to fill the field or press Esc to dismiss the suggestion. A site can mask a code with dots, just like a password; an explicit `one-time-code` field still gets code suggestions. Off unless you turn it on in **Settings › Passwords › Fill in sign-ins › Offer codes from Messages**. For SMS, the text must arrive in Messages on your Mac. Search doesn’t read your conversations.
- **Light, dark, or the Mac's own.** The frame and the pages follow.
- **A wall behind the blank tab, if you like.** Settings › Themes paints it with a scenic mural, a pack of stickers, a colour, a gradient or a picture of your own, in light and dark, drawn once and kept so it costs nothing while you browse. Off until you choose one.
- **Bookmarks, history and downloads.** Each has a searchable panel. Choose Bookmarks › Show Bookmarks, press `⌘Y` for history or `⇧⌘J` for downloads.
- **Chrome extensions, without Chrome.** Paste a Chrome Web Store link in Settings › Extensions, or open the extension's page in Search and press Add. It runs on WebKit's own extension engine — the one Safari uses — and where Chrome has APIs WebKit doesn't (bookmarks, history, downloads, side panel, offscreen documents, fonts, notifications, speech, OAuth sign-in), Search fills them in itself. They live behind the puzzle button; pin the ones you use often. Building your own? Load its folder as an unpacked extension and press Reload after each change, as in Chrome's developer mode. macOS 15.4 or later.
- **Updates itself, quietly.** Search checks for updates at launch and about once an hour while open. When it downloads an update, it verifies that Office Commun signed it and installs it for the next launch. Nothing restarts on its own.

## What it doesn't do

On purpose:

- No extension you have to install to feel at home. Blocking ads, hiding clutter, reading mode, picture-in-picture and passwords are built in; extensions are there for everything else.
- No account and no cloud of ours. Your history and passwords are on your Mac and nowhere else. Sync with iCloud keeps your open tabs, pins, spaces, bookmarks and a few settings in your own iCloud, end to end encrypted: on for a new install once you leave the welcome, where its switch is, and off for a Search you had before until you turn it on.
- No telemetry, no analytics, no crash reports sent anywhere. The table below covers optional features such as search suggestions, iCloud sync and Handoff.

## Privacy, concretely

| What | Where it is | Who can read it |
|---|---|---|
| Passwords | The macOS login keychain, as ordinary keychain items tagged `Search` | Search, signed by Office Commun. Any other app triggers the system's permission dialog. |
| History, bookmarks, open tabs, hidden elements | Small JSON files in `~/Library/Application Support/Search/` | You. |
| Cookies and site data | WebKit's own store for the app | The sites that set them, as in any browser. |
| Extensions | Unpacked in `~/Library/Application Support/Search/Extensions/`, their data in WebKit's extension store. With **Separate extensions by profile** on, other profiles use their own stores and folders under `ProfileExtensions/`. | Each extension, within the permissions you accepted when adding it. |
| News by email, the iPhone beta | Only if you type your email and press Join or Ask (the What's New card, the welcome, Settings › About): one HTTPS POST to searchbrowser.app with the address, where you pressed (`app-whats-new`, `app-welcome`, `app-settings`), which Mac download you have and, if ticked, that you want the iPhone beta. Your Mac keeps two yes/no flags, never the address. See `OptIn.swift`. | Office Commun, to send those emails through Resend; every one has a link to stop them, and hello@searchbrowser.app removes the address. |
| Sync with iCloud | While it is on (Settings › General; on for a new install from the moment you leave the welcome, off for a Search you had before until you turn it on): open tabs, pins, spaces, bookmarks, your search engine (and its suggestions address) and look, in Search's own zone of your private iCloud database, their contents end to end encrypted. Never private tabs, history, passwords, cookies or sign-ins. See `SYNC.md` and `ICloudSync.swift`. | You, on your devices signed in to your Apple Account. Not Office Commun: there is no server of ours. |
| Handoff | While it is on (Settings › General; on for a new install from the moment you leave the welcome, off for a Search you had before until you turn it on): the address and title of the page in front, handed to macOS, which offers it to your iPhone, iPad and other Macs. Never a private tab. See `Handoff.swift`. | Your devices signed in to your Apple Account, through Apple's Handoff. |
| Search suggestions | Off by default. When enabled, Search sends partial searches as you type, except in private tabs. It filters out text that looks like a web address, file path, email address or secret key. See [EngineSuggest.swift](Sources/Search/EngineSuggest.swift). | Your search engine’s suggestions service. |

A **private tab** (`⇧⌘N`) has its own cookie jar and leaves nothing behind when it closes.

Apps you allow in System Settings › Privacy & Security › Automation can read the address and title of your tabs with AppleScript, a small window's page included, and the name of the space and profile each window is in; private tabs are never shown, and a window with one in front shows neither name.

## Keyboard

These are the defaults. You can change menu shortcuts in Settings › Keyboard & Mouse › Shortcuts.

| | |
|---|---|
| `⌘N` new window · `⇧⌘W` close window | `⇧⌘N` new private tab |
| `⌘L` address · `⌘K` switch tab · `⌘T` new tab · `⌘W` close · `⇧⌘T` reopen | `⌘[` `⌘]` back, forward · `⇧⌘[` `⇧⌘]` previous, next tab · `⌘1`–`⌘9` jump |
| `⇧⌘S` tabs down the left or across the top · `⌘S` fold the sidebar away · `⇧⌘B` bookmark this page | `⇧⌘R` reading mode · `⇧⌘P` float the video · `⇧⌘H` hide something · `⇧⌘U` what is hidden here |
| `⌘F` find · `⌘D` duplicate tab · `⇧⌘C` copy address · `⇧⌘V` paste and go | `⌘Y` history · `⇧⌘J` downloads · `⌘,` settings · `⌥⌘L` passwords |

Space keys (Control+1–9 by default) and the modifier used to peek at a link can be changed in Settings › Shortcuts while those features are enabled.

`⌘R` reloads the page; `⌥⌘R` reloads it from origin, checking everything cached with the site again, as Safari's Reload Page From Origin, which is also in a right-click on the reload button.

Hold Control and press `Tab` to move through the tab switcher. Add Shift to go back. On a page, `Tab` moves between links and form fields.

In Split View, `⌃⌘←` and `⌃⌘→` move focus left and right. `⌘W` closes the focused tab. Press `⌥⌘N` again or choose Tabs › Separate Split Tabs to keep all the pages open as separate tabs.

---

## For developers

### Why the source is here

So anyone can read exactly what a browser handling their passwords and history is doing, build it themselves, or fix something that bothers them. The browser has about 169,000 lines of Swift in [Sources/Search](Sources/Search), with one file per concern and no dependencies beyond what Apple ships with macOS.

### Building it

- macOS 14 or later, Xcode 16 / Swift 6 toolchain
- `swift build --product Search` builds the browser. `swift run Search` builds and launches it from the Swift package.
- `./build.sh` — assembles a real, double-clickable `Search.app` in `build/`, ad-hoc signed so it runs on your own Mac. `SEARCH_DEV=1 ./build.sh` makes it a dev build, on a yellow icon and named for its branch (`Search-split-view` from `claude/split-view-4a6927`), so it's never mistaken for an installed Search or for another worktree's build; `SEARCH_FEATURE=name` picks the name. It shares the installed app's settings and its bundle id, so while both run, a link from another app may land in either.

A build you make yourself won't be notarized or carry Office Commun's Developer ID, so the first launch needs a right-click → Open (or an allow in System Settings → Privacy & Security). That's expected — it's the same thing that happens with any app that isn't from the App Store or a notarized DMG. Your own build also keeps its passwords apart from a signed Search's: the keychain tells the two apart by their signatures.

`./build.sh release dmg` also makes `Search.dmg` / `Search.zip`. `./build.sh release ship` additionally notarizes and staples — that step needs a Developer ID certificate and Apple credentials, so it only really does anything for Office Commun's own releases.

### Building the Linux port

The Linux port lives in [`linux/`](linux/) and is independent of the Swift package:

```sh
# system development packages (Ubuntu 24.04+)
sudo apt-get install build-essential pkg-config libgtk-4-dev libwebkitgtk-6.0-dev libsecret-1-dev

make -C linux          # builds linux/search.bin
make -C linux test     # headless unit tests
./linux/search         # starts the browser (launcher beside search.bin)
```

Without root/`-dev` packages, `linux/setup-dev.sh` unpacks the needed headers and libraries into `linux/.sysroot` (the Makefile uses it automatically). A locally built WebKitGTK 2.54.5 with video/audio in `../WebKit-deps/install` takes precedence when present; see [`linux/README.md`](linux/README.md#webkit-from-source).

The GitHub workflows build/test both paths: `.github/workflows/linux.yml` runs on every push to `linux/**`, and `.github/workflows/linux-release.yml` publishes `search-linux-<version>-x86_64.tar.gz` on tags `linux-v*` or manual dispatch.

### How it's put together

- **SwiftUI** for everything drawn, **AppKit** for the handful of things SwiftUI doesn't reach on macOS (the window's title bar, dragging the window by an empty part of the tab row), **WKWebView** for pages.
- One `Tab` per page. Search creates web views lazily so it can restore a session without loading every page at launch. WebKit can share a content process across pages.
- The ad blocker is a `WKContentRuleList` compiled once at launch and enforced inside WebKit's networking, before a request is made — zero cost at run time, unlike a JavaScript blocker.
- Hidden elements are a per-site list of selectors injected as a stylesheet at document start, so nothing is ever seen appearing and vanishing.
- Every colour is a light/dark pair in `Design.swift`, resolved by the window's appearance; nothing else in the code knows which mode it is in.
- Extensions run on `WKWebExtension` (macOS 15.4+). `Crx.swift` fetches an extension from the Chrome Web Store's public update address and checks the CRX3 signature against the extension's id before anything is unpacked. `Extensions.swift` is the browser's side of WebKit's contract — tabs, the window, permissions, popups. `ExtensionShims.swift` adds, at install, a small script to the extension's worker, pages and content scripts: it defines the Chrome APIs WebKit lacks — `userScripts`, `privacy`, `browsingData`, `sessions`, the old FileSystem API and more — as calls answered natively by Search, and mends the places where WebKit behaves differently from Chrome: replies from pages that don't answer, listeners added after a worker starts, workers WebKit loses track of, members and constants it leaves out. Extension pages are served from `chrome-extension://<id>/`, the address they have in Chrome, so servers and sites recognise them. `./bench ext-*` drives all of it from the shell against a test run. `ExtensionNative.swift` speaks Chrome's native messaging to hosts registered in Chrome's `NativeMessagingHosts` folders.
- `Sources/Search/` is one file per concern: `Vault.swift` is the keychain, `Shield.swift` the ad blocker, `Curtain.swift` the hidden elements, `Session.swift` what comes back at launch, `Updater.swift` the update, `Bench.swift` the test socket, and so on. There's no framework of its own to learn first.

### Testing it without closing it

Turn on **Settings › About › Developer › Let a script drive Search** and click **Copy Token**. Paste the token when the shell's `read` waits for input, then press Return. A fresh token is needed after restarting Search or turning the bench off and on. Test runs (`./bench --test` or `./bench --world NAME`) use their own sockets and need no token.

```sh
read -rs SEARCH_BENCH_TOKEN
export SEARCH_BENCH_TOKEN
tab_id=$(./bench open https://example.com)
./bench wait "$tab_id"                # until it has loaded
./bench text "$tab_id"                # the page's text
./bench shot "$tab_id" out.png        # a picture of it
./bench click "$tab_id" a             # follow the link on example.com
./bench probe                         # the window's state: open panels, a modal, every window
./bench close "$tab_id"               # leave other bench tabs open
```

Bench tabs are never selected for you, never enter the session or the history, and go when the script says so. It is how this browser is tested while somebody is using it.

An agent can drive an isolated copy of Search through `./bench-mcp`, an MCP server over the same socket. Run `./build.sh` from the repository root first, then register the server with your client:

```sh
claude mcp add search-bench -- "$PWD/bench-mcp"
codex mcp add search-bench -- "$PWD/bench-mcp"
agy mcp add --type stdio search-bench "$PWD/bench-mcp"
```

Each session starts this checkout's `build/Search.app` hidden, in a test world of its own, and wipes that world when it closes; the browser you use is never in reach. Its tools read a page as roles and names, or as an outline of its sections to open one at a time, click with real mouse events, type and check what the field holds, and wait on a condition, and a handle that has gone stale or a button that is covered is an error, never a guess. `python3 Tests/bench_mcp.py` checks it end to end.

To let an agent use the Search you have open instead, turn on Settings › About › Developer › Let coding agents use Search, and give it `./search-mcp`: `claude mcp add search -- "$PWD/search-mcp"`. Search asks you in the window each time one connects, shows a pill with Stop while it is there, and keeps it to tabs of its own; the rules are in `Sources/Search/AgentControl.swift`, and `python3 Tests/agent_control.py` checks them in a hidden probe.

`python3 Tests/split_view.py`, after `./build.sh`, checks Split View through the app's own model in a hidden test run with its own settings and files, all removed afterwards. It never makes or shows a window; what can only be seen (dragging onto a page's edge, the divider under the pointer, the motion) is checked by hand on a release candidate.

### Contributing

If a new or waking tab sometimes stays blank for several seconds, [check for a delay in automatic proxy discovery](CONTRIBUTING.md#a-tab-sometimes-stays-blank-for-several-seconds).

Issues and pull requests are genuinely welcome — see [CONTRIBUTING.md](CONTRIBUTING.md) for how this is reviewed and what tends to get merged. The short version: small changes, no new dependencies, nothing that phones home. Found a security problem? Please report it privately, as [SECURITY.md](SECURITY.md) says.

### License

MIT — see [LICENSE](LICENSE). Do what you want with the code. "Search" and the app icon are Office Commun's; please rename a fork before distributing it under another name.
