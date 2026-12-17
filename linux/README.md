# Search for Linux

A Linux port of Search: a row of tabs down the left, the page taking the rest
of the window, no toolbar, and one field.

It is written in C against **GTK 4** for the frame and **WebKitGTK 6.0** for
the pages. WebKit is the engine the Mac app uses too (`WKWebView` there,
`WebKitWebView` here); the Mac's SwiftUI/AppKit interface does not carry over,
so the frame is rebuilt in GTK.

## What it does

- **Main menu** (`☰` at the top of the column, or `F10` / `Alt`): File, Edit, View,
  Tabs, Bookmarks, History, Window and Help as a `GtkPopoverMenu` built from a
  `GMenuModel` (`src/menu.c`). Entries carry their keys, view options are
  checkboxes/radios (sidebar, appearance, ad blocking, session restore) and
  entries disable when they cannot apply (reader/hide/print only on web pages,
  back/forward only when the page can go there, split view only with two tabs,
  bookmark toggle only on web pages). With the sidebar hidden the same menu
  stays available as a floating button over the page.
- **Tabs in a column** on the left: the open tab marked, close button on hover,
  favicon (letter until the site's icon arrives), `+ New tab` under the last
  row. Right-click a row for **Pin Tab** / **Close Tab**.
- **Spaces**: chips at the top of the column, each its own set of tabs. `+`
  adds one, right-click a chip to rename or delete it. Every space keeps its
  tabs across restarts.
- **Pinned sites**: their letter in a row above the tabs; clicking goes to the
  open tab for the site or opens it; right-click to unpin. Pinned sites are
  shared by all spaces.
- **One field**: a new tab shows it in the middle, `Ctrl+L` opens it over the
  page with the current address. Words are a search (engine from Settings,
  Google by default), otherwise the same rules as `Sources/Search/Address.swift`:
  `https://` unless the host is local (`localhost`, `*.local`, `*.lan`,
  private ranges, `127.0.0.1`, `0.0.0.0`, `[::1]`), a path that exists opens as
  `file://`, a dotted thing with a numeric TLD or an email is a search.
- **History** and **bookmarks** in `~/.local/share/search-linux/history.jsonl`
  and `~/.config/search-linux/bookmarks.ini`; the field completes from both;
  `Ctrl+D` toggles a bookmark for the page.
- **Panels** sliding over the right (bookmarks, history, downloads) with a
  filter box; bookmarks can be removed there.
- **Tab switcher** (`Ctrl+K`): type to filter open tabs across spaces, Enter or
  click to switch.
- **Find in page** (`Ctrl+F`): match count, Enter next, Shift+Enter previous,
  Esc closes.
- **Reader mode** (`Ctrl+Shift+R`): extracts the article (`data/reader.js`),
  toggling again reloads the page.
- **Zoom** per tab: `Ctrl+=` / `Ctrl+-` / `Ctrl+0`, remembered per site in
  `~/.config/search-linux/zooms.ini`.
- **Internal pages**: `search://history`, `search://bookmarks`,
  `search://downloads` and `search://about` as pages of their own (typed in
  the field), light and dark.
- **Downloads**: attachments go to the XDG download folder and show progress in
  the downloads panel (`Ctrl+J`).
- **Tracker/ad blocking** on by default: a content-blocker list of common ad
  and tracker hosts (`data/trackers.json`) compiled by WebKit into
  `~/.local/share/search-linux/filters/`; toggle in Settings.
- **Session restore** on by default: spaces, their tabs (restored lazily — only
  the active tab loads at start), pins and recently closed tabs come back from
  `~/.config/search-linux/session.ini`.
- **Reopen closed tab** (`Ctrl+Shift+T`, last 20).
- **Hide anything, for good** (`Ctrl+Shift+H`): highlights what is under the
  pointer; a click saves the element's CSS selector for that host in
  `~/.config/search-linux/hides.ini`, applied as a user style sheet before the
  page draws (plus live right away). Esc leaves the picker.
- **Import bookmarks**: reads another browser's HTML export (Chrome, Firefox,
  Safari, Arc), adds the links and opens the bookmarks panel. It has no default
  key (the Mac's import has none either); assign one in Settings › Keyboard &
  Mouse › Shortcuts if wanted (`Ctrl+Shift+I` is the Web Inspector).
- **Tab groups**: right-click a tab → **New Group**; the group gets a header in
  the column, click it to collapse or expand, right-click the header to rename
  or delete. Groups persist in the session.
- **Split View**: right-click a tab → **Open in Split View**, or drag a tab onto
  the page; up to four panes side by side, drag a tab onto the page to add it,
  close a pane to leave the split.
- **Web Inspector / Developer Mode**: WebKitGTK's Web Inspector is on by default
  (**Settings › Developer › Web Inspector**, stored in `settings.ini`):
  WebKit developer extras are enabled on every page, so **Inspect Element** is
  on every page's right-click menu — on links (after Search's link entries and
  a separator) and on any element or page content, as on the Mac. **View › Web
  Inspector** (`Ctrl+Shift+I`) toggles it, **View › Inspect Element**
  (`Ctrl+Alt+C`) opens it, and **View › JavaScript Console** (`Ctrl+Shift+J`)
  opens the inspector for the console. **View › Developer Mode**
  (`Ctrl+Alt+Shift+I`) switches Developer Mode per site, remembered in
  `~/.config/search-linux/devmode.ini`; local sites (`localhost`, `127.0.0.0/8`,
  `::1`, `.localhost`, `.test`) start in Developer Mode unless the setting in
  Settings › Developer turns that off. The same page shows WebKitGTK version,
  default user agent and the active site's Developer Mode state.
- **Link menu** (right-click a link): **Open Link in New Tab**, **Open Link in
  Private Tab**, **Open Link in Split View**, **Copy Link Address**, then a
  separator and **Inspect Element**; elsewhere the WebKit page menu (Back/
  Forward/Stop/Reload, …) appears with **Inspect Element** on any page
  right-click.
- **Private tabs**: an ephemeral WebKit network session (no cookies, cache or
  storage kept), never written to history or the saved session, no password
  offer.
- **Drag tabs to reorder** them in the column; right-click a row for
  Pin/Unpin, Duplicate Tab, Mute/Unmute Tab, Close Tab.
- **Permissions**: camera/microphone and notification requests ask Allow/Deny
  in a small dialog before the page gets them.
- **Addresses on the command line**: `./search heise.de spiegel.de` opens them
  as tabs (also how a link from another program gets here).
- **Settings** (`Ctrl+,`), three pages: *General* — search engine (Google,
  DuckDuckGo, Bing, Ecosia, Startpage, Kagi, Brave, Qwant), theme
  (system/light/dark), ad blocking, session restore, proxy (empty follows the
  desktop's own); *Keyboard & Mouse* — the **Shortcuts** editor (see below),
  the **space number keys** option and the **link peek modifier**; *Developer*
  — **Web Inspector** (developer extras + Inspect Element everywhere),
  **Developer Mode on local sites**, and diagnostics (WebKitGTK version,
  default User-Agent, active site's Developer Mode). All persist in
  `~/.config/search-linux/settings.ini`.
- **Keyboard shortcuts** (`src/shortcuts.c`): every default of the Mac app,
  mapped to Linux (`⌘` → `Ctrl`, `⌥` → `Alt`), shown in the menus and listed
  under Help › Keyboard Shortcuts. Settings › Keyboard & Mouse › Shortcuts
  lists every command with its key: click a key and press the new combo
  (conflicts are refused with the command that has it, Backspace clears it,
  Esc cancels); Reset and Reset All to Defaults put the defaults back. Only
  changes are saved, in `~/.config/search-linux/shortcuts.ini` (`[shortcuts]`
  `new-tab=Ctrl+Shift+Y`, `close-tab=none` for a cleared key; `[general]`
  `peek-modifier=` and `space-numbers-on-ctrl=`). The menu entries print the
  key in force and the handler matches the same table, so a recorded key
  works at once.
- **Space number keys**: `Alt+1`…`Alt+9` jump to spaces and `Ctrl+1`…`Ctrl+9`
  to tabs; the option swaps the two (`Ctrl+1–9` for spaces, `Alt+1–9` for
  tabs), as the Mac's Spaces switch does.
- **Link peek**: hold the configured modifier (Shift by default; Alt, Ctrl,
  Super or Off) over a link and a small badge shows where it goes
  (`data/peek.js`).
- **Passwords in the keyring** (libsecret / Secret Service, system keyring):
  clicking into a login form shows a small "Sign in as" bar with saved
  accounts for the site; picking one fills the form (through the page's own
  input events), nothing is filled on its own. After a form with a password
  is submitted, Search asks "Save the password for …?" once and stores it in
  the keyring. Passkeys and one-time codes are not ported.
- **Light or dark**, the same greys `Design.swift` uses; links that ask for a
  new window open a tab.

## Keys

Every shortcut below is a default of the Mac app (`Sources/Search/Shortcuts.swift`),
mapped to Linux: `⌘` → `Ctrl`, `⌥` → `Alt`. All of them are editable in
Settings › Keyboard & Mouse › Shortcuts (stored in
`~/.config/search-linux/shortcuts.ini`); the menus print whatever key is in force.

| Key | Does |
|---|---|
| `Ctrl+N` / `Ctrl+T` | New window / new tab |
| `Ctrl+Shift+N` | New private tab |
| `Ctrl+Shift+T` | Reopen closed tab |
| `Ctrl+W` / `Ctrl+Shift+W` | Close tab / close window |
| `Ctrl+L` | Edit the address (Enter goes, Esc closes the field) |
| `Ctrl+O` | Open a local file in a new tab |
| `Ctrl+R` / `Ctrl+Alt+R` / `Ctrl+Shift+R` | Reload / reload from origin / reader mode |
| `Ctrl+[` / `Ctrl+]` | Back / forward (`Alt+←` / `Alt+→` stay as aliases) |
| `Ctrl+Shift+[` / `Ctrl+Shift+]` | Previous / next tab (`Ctrl+Shift+Tab` stays as alias) |
| `Ctrl+Tab` | Tab switcher (`Ctrl+K` opens the filterable switcher too) |
| `Alt+1` … `Alt+9` | Jump to space (see Space number keys; `Ctrl+1–9` with the option) |
| `Ctrl+1` … `Ctrl+9` | Jump to tab (see Space number keys; `Alt+1–9` with the option) |
| `Ctrl+Shift+D` | Duplicate tab |
| `Ctrl+Shift+C` | Copy address |
| `Ctrl+Shift+V` | Paste and go |
| `Ctrl+Alt+W` | Close the focused pane of a split view |
| `Ctrl+Alt+←` / `Ctrl+Alt+→` | Focus the left / right pane |
| `Ctrl+F` / `Ctrl+G` / `Ctrl+Shift+G` | Find in page / next / previous |
| `Ctrl+D` | Bookmark the page |
| `Ctrl+Shift+B` / `Ctrl+Y` / `Ctrl+J` | Bookmarks / history / downloads panel |
| `Ctrl+Shift+H` | Hide an element on this site for good (click it, Esc cancels) |
| `Ctrl+Shift+U` | Hidden on This Site… — list what is hidden here, Show Again |
| `Ctrl+Shift+I` | Web Inspector (toggle) |
| `Ctrl+Shift+J` | JavaScript Console (opens the inspector) |
| `Ctrl+Alt+C` | Inspect Element (opens the inspector) |
| `Ctrl+Alt+Shift+I` | Developer Mode for this site |
| `Ctrl+S` / `Ctrl+Shift+S` | Hide the sidebar / show the sidebar |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | Zoom in / out / reset |
| `Ctrl+Alt+N` | Open the active tab in split view |
| `Ctrl+P` | Print |
| `F10` / `Alt` | Open the main menu |
| `F11` | Full screen |
| `Ctrl+,` | Settings |
| `Ctrl+Q` | Quit |

The Edit entries (`Ctrl+Z/X/C/V/A`, `Ctrl+Shift+Z`, `Ctrl+Alt+Shift+V` for
paste-and-match-style) stand aside while the caret is in a text field, as in
the Mac app. The Mac's `⇧⌘P` (float video), `⌥⌘L` (passwords window) and
`⌘D` duplicate-tab has no Linux counterpart yet — floating video and the
passwords window are still to port, and Duplicate Tab here is
`Ctrl+Shift+D` because `Ctrl+D` bookmarks the page.

## Building

```sh
cd linux
./setup-dev.sh     # once: unpack GTK 4 + WebKitGTK + libsecret headers into .sysroot
make               # ./search.bin, started by ./search
make test          # address, history, settings, bookmarks, session logic
./search           # start it
```

`setup-dev.sh` needs no root: it fetches the `-dev` packages with
`apt-get download` and unpacks them under `linux/.sysroot` (about 155 MB),
because a desktop usually has the GTK/WebKit runtime but not the headers.
On a distribution where the `-dev` packages are installed, `make` works with
a `pkg-config`-based build instead — the Makefile paths are the only thing
to change.

The `./search` launcher starts `./search.bin` directly when the system has
`/usr/lib/x86_64-linux-gnu/webkitgtk-6.0/` (the normal case). Where WebKitGTK
6.0 only lives in `.sysroot` (this repo's dev setup), it starts the browser
under `bwrap` with that folder made visible at the path WebKit's helper
processes are looked up from, because the path is compiled in and cannot be
pointed elsewhere. In that branch WebKit's own sandbox is switched off (a
nested user namespace is refused here), and `LD_LIBRARY_PATH` carries the
WebKit libraries to the helpers.

## Files

| | |
|---|---|
| `src/main.c` | Window, column, spaces, pins, tabs, field, find, panels, switcher, downloads, ad blocking, settings, session, menu wiring |
| `src/menu.c` | The main menu table: entries, keys, enable/tick rules, `GMenuModel` |
| `src/address.c` | Typed text → URL or search (`Address.swift`, `Engine.swift`) |
| `src/history.c` | History file, JSON-lines, suggestions |
| `src/bookmarks.c` | Bookmarks key file |
| `src/settings.c` | Settings key file, search engines (`Engine.swift`) |
| `src/devmode.c` | Developer Mode per site: local-host rules, `devmode.ini` |
| `src/shortcuts.c` | Shortcut table (defaults from the menu), combo parser, conflicts, `shortcuts.ini` |
| `src/session.c` | Session model: spaces, tabs, pins, closed tabs |
| `src/hides.c` | Per-host hidden-element rules |
| `src/importer.c` | Bookmarks HTML export parser |
| `src/secrets.c` | Saved passwords in the system keyring (libsecret) |
| `data/login.js` | Login form detection and filling |
| `src/internal.c` | `search://` pages as HTML |
| `src/zoom.c` | Zoom levels remembered per site |
| `data/hide-picker.js` | Element picker for "hide for good" |
| `data/peek.js` | Link peek badge under the configured modifier |
| `data/style.css` | Colours and spacing (`Design.swift`) |
| `data/reader.js` | Reader mode extraction |
| `data/trackers.json` | Tracker/ad blocking list |
| `tests/` | Unit tests for the logic modules |

## Still to port

- Passkeys (WebAuthn) and one-time codes from authenticators.
- WebKitGTK's public Web Inspector API exposes only show/close/attach/detach:
  the JavaScript Console key opens the inspector without focusing Console, and
  View › Inspect Element opens the inspector (element picking from the menu is
  not exposed); right-click Inspect Element inspects the clicked element.
  Inspector colour skinning (Chrome/dark colours) and the floating Dev Mode
  bar are not ported; the Developer Mode setting and per-site state are.
- Spaces import (from another Search profile).
- Picture-in-picture, page translation, theme wallpapers.
- Settings and spaces as internal pages (Settings is a dialog, spaces are
  chips in the column).
- Extensions (WebKitGTK has no extension model like Safari's), iCloud sync,
  Handoff, Messages verification codes, Apple Passwords, the Mac auto-updater:
  no Linux counterpart.

## WebKit from source

The port runs on a locally built WebKitGTK 2.54.5 when one is installed in
`../../WebKit-deps/install` (sibling of this checkout); the Makefile and
`./search` detect it automatically and use it instead of `.sysroot`:

    git clone --depth 1 --branch webkitgtk-2.54.5 https://github.com/WebKit/WebKit.git ../WebKit
    # dev packages (GTK 4, GStreamer base/bad, ICU, libsoup 3, ...) unpacked into
    # ../WebKit-deps/sysroot; pkg-config wrapper rewriting prefixes to it
    cmake -S ../WebKit -B ../WebKit/WebKitBuild/GTK -GNinja -DPORT=GTK -DUSE_GTK4=ON \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=$(cd ../.. && pwd)/WebKit-deps/install \
      -DENABLE_VIDEO=ON -DENABLE_WEB_AUDIO=ON \
      -DENABLE_DOCUMENTATION=OFF -DENABLE_INTROSPECTION=OFF \
      -DENABLE_MINIBROWSER=OFF -DENABLE_WEBDRIVER=OFF -DENABLE_API_TESTS=OFF \
      -DENABLE_SPEECH_SYNTHESIS=OFF -DENABLE_GAMEPAD=OFF \
      -DENABLE_DEVELOPER_MODE=OFF -DUSE_LIBBACKTRACE=OFF \
      -DCMAKE_SHARED_LINKER_FLAGS=-L../WebKit-deps/sysroot/usr/lib/x86_64-linux-gnu
    ninja -C ../WebKit/WebKitBuild/GTK install

The built library is linked with video and audio (GStreamer) enabled; its
helper processes come from `WebKit-deps/install/libexec/webkitgtk-6.0`, so
no bubblewrap overlay is needed (`./search` sets `LD_LIBRARY_PATH`).

## CI and releases

- `.github/workflows/linux.yml` builds and tests the port on Ubuntu 24.04
  (system `libgtk-4-dev`, `libwebkitgtk-6.0-dev`, `libsecret-1-dev`) and runs
  a headless smoke start under Xvfb.
- `.github/workflows/linux-release.yml` builds a stripped tarball on tags
  `linux-v*` (or via manual dispatch) and publishes it with a SHA-256
  checksum as a GitHub release.
- The Makefile uses `.sysroot` when present (no root needed); without it, it
  builds against the system's development packages through pkg-config.
