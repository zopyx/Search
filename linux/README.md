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
  row. Right-click a row for **Pin Tab**, **Keep Awake**, **Duplicate Tab**,
  **Duplicate in Private Tab**, **Open in Split View**, **Move to Group** /
  **New Group…**, **Remove from Group**, **Mute Tab** and **Close Tab**.
  Inactive tabs show a blue `●` or number for title changes they saw while in
  the background; the badge clears when the tab is activated. Clicking the
  tab you are on turns its row (or its tab across the top) into an address
  field; typing raises the list of offers under it — the open tabs and pins
  that answer to what was typed first (`src/taboffers.c`), then bookmarks and
  history, commands and a search row. ↓/↑ walk the list, Return takes the
  picked row or goes where what was typed points, Ctrl+Return opens it in a
  new tab behind (Ctrl+Shift+Return in front), Escape leaves the tab as it
  was, and clicking elsewhere keeps what was typed.
- **Tab memory (sleeping tabs)**: inactive tabs are unloaded after the idle
  time in Settings › General (30 minutes by default) or when more than the
  configured number of tabs (12 by default) are loaded, whichever comes first.
  A sleeping tab shows `zZ` and dims its title; clicking it wakes it, reloads
  its URL and restores its scroll position and back/forward history. **Keep
  Awake** in a tab's (or pinned site's) right-click menu prevents it from
  being unloaded; the choice is saved in the session. Private tabs, tabs in a
  split view and tabs that are still loading are not unloaded automatically.
  Settings › General has the enable toggle, minutes and loaded-tab limit.
- **Hover preview**: rest the pointer on a tab row for about half a second and
  a small popover shows a WebKit snapshot thumbnail of the page with its title
  and address (or says that the tab is sleeping); it hides as the pointer
  leaves the row.
- **Sidebar & Tabs layouts** (Settings › Sidebar & Tabs, also View ›
  **Tabs Across the Top** / **Compact Sidebar**): the default sidebar on the
  left can be folded to a narrow **icons-only** strip with favicons/letters
  (button in the sidebar header, `⇤`/`⇥`), and the alternative **tabs across
  the top** layout shows a horizontal tab strip with back/forward/reload on the
  left, tabs in the middle and the menu on the right (the sidebar is hidden).
  Both choices persist in `settings.ini` (`layout=sidebar|top`,
  `sidebar-icons-only=true|false`). Sidebar buttons are configurable —
  **New tab**, **Bookmarks**, **Downloads** and **Profile** (the profile
  button opens a small local-profile dialog with Settings and New Private Tab)
  — via checkboxes on the same Settings page (`sidebar-newtab`,
  `sidebar-bookmarks`, `sidebar-downloads`, `sidebar-profile`). **High-contrast
  tab titles** and **Roomier tabs** switch CSS classes on the window
  (`.high-contrast-tabs`, `.roomy-tabs` in `data/style.css`, with
  `@define-color` values for the contrast colours); the same switches also
  live on Settings › Accessibility.
- **Accessibility** (Settings › Accessibility): high-contrast text (stronger
  colours for tab titles, headings and hints, `.high-contrast-tabs`), larger
  roomier tabs (`.roomy-tabs`), reduced motion (turns off GTK animations and
  adds `.reduced-motion`), visible focus rings (`.focus-rings`, an outline and
  ring around the focused control via `:focus-visible`, switchable with
  `.no-focus-rings`) and **Tidy tab titles**. TidyTitles trims whitespace,
  strips unread counters and noisy site suffixes such as ` - YouTube` or
  ` | GitHub`, and shortens very long titles to 64 characters, UTF-8 safely
  (`src/titles.c`); the real page title stays in `tab->name` for history,
  sessions and the window title, and only the tab/top-strip label changes.
  Persisted in `settings.ini` as `high-contrast-tabs`, `roomy-tabs`,
  `reduced-motion`, `focus-rings` and `tidy-titles`. Keyboard focus reaches
  the sidebar buttons, tab close buttons, top tabs, menus, panels, dialogs and
  popovers; icon-only buttons and tab rows carry accessible labels through
  `gtk_accessible_update_property()` (GTK 4 `GtkAccessible`) and tooltips, and
  settings rows label their controls from the heading/hint.
- **Internationalisation / German UI**: the UI strings are written in English
  in the sources; `src/i18n.c` holds a gettext-like `i18n_tr()` wrapper with a
  built-in English/German catalogue (906 entries: every menu label and section
  title, Settings page titles/descriptions, settings rows and hints, dialogs,
  buttons, tooltips, placeholders and file-filter names, plus the option
  labels of the dropdowns). `src/i18n_gtk.h`, included by `src/main.c` after
  the GTK headers, sends widget text (`gtk_label_new`,
  `gtk_button_new_with_label`, `gtk_window_set_title`,
  `gtk_widget_set_tooltip_text`, placeholders, filter names, dropdown strings)
  through `i18n_tr()`, and `src/menu.c` translates its table when it builds
  the GMenu, so the whole menu structure is German. Strings without a
  catalogue entry stay English. `main()` picks the language from `SEARCH_LANG`
  when set (`en`, `de`; an unsupported value means English); otherwise the
  desktop locale decides in the usual order (`LC_ALL`, `LC_MESSAGES`,
  `LANGUAGE`, `LANG`): `de*` selects German, every other locale (including
  `C`/`POSIX`) keeps English. The Settings search matches both the English and
  the German text (`g_utf8_strdown` for umlauts). UI tests pin
  `SEARCH_LANG=en` because their assertions use the English strings. Not
  translated yet: the static HTML pages (`search://about`, the History/
  Bookmarks/Downloads pages rendered by `src/internal.c`), the network error
  page (`src/neterror.c`) and formatted status messages built with
  `g_strdup_printf`/`g_string_append_printf`; the welcome and What's New
  panels are GTK dialogs and are German. All string handling uses GLib UTF-8
  APIs (`g_utf8_*`), so splitting, truncation and display never cut a multibyte
  character. Guard tests: `tests/test_i18n.c` (catalogue, locale fallback,
  German GMenu and menu bar) and `tests/test_i18n_coverage.py` (every
  user-visible literal in `src/main.c`, `src/menu.c` and
  `src/settings_index.c` has a catalogue entry).
- **What's playing**: a small panel at the foot of the sidebar lists tabs
  whose page has an `<audio>`/`<video>` element (or media session metadata).
  An injected page script (`data/media.js`) reports title, playing and muted
  state to the GTK side over a `searchmedia` message handler; its title
  activates the tab and its **Play/Pause** and **Mute/Unmute** buttons talk
  back to the page's media elements over JavaScript. Hidden while the sidebar
  is folded to icons or hidden. The script caches the page's media elements
  and scans the document only after a `MutationObserver` saw media added or
  removed — the old inline script queried the whole document every second in
  every tab, about 1.25 % CPU per heavy page (`tests/test_media_js.js`, issue
  #18).
- **Picture-in-Picture** (`Ctrl+Shift+P`, View › **Float Video (Picture in
  Picture)**): lifts the active tab's `<video>` (or its `<audio>` when there is
  no video) into a small floating GTK 4 window that stays above other windows
  (on X11 via `_NET_WM_STATE_ABOVE`; on Wayland the transient parent keeps it
  with the browser). `data/pip.js` detects the active media and reports title,
  host, playing/muted, time, duration and the video's rect over the
  `searchpip` message handler; while the window is open it also streams about
  8 fps of the video as base64 RGBA canvas frames. The window shows the live
  frames with **Play/Pause**, **Mute/Unmute**, a seek slider with time,
  **Back to Tab** and **Close**; audio-only media shows a ♪ placeholder with
  the same controls, and a YouTube ad with a Skip Ad button adds **Skip Ad**.
  A cross-origin video taints the canvas, so the window then falls back to
  cropping a WebKit snapshot of the video's rect, and to a control-only
  placeholder ("controls still work") when even that snapshot is blank. The
  page never leaves its tab, so the playback position is kept. So that the
  video frames can be read into a canvas, Search starts WebKitGTK with its CPU
  video sink (`WEBKIT_GST_DISABLE_GL_SINK=1`); set `SEARCH_GL_VIDEO_SINK=1` to
  keep the GL sink and use the snapshot/control fallbacks instead. The 250 ms
  media tick keeps its last DOM scan and repeats it only when a
  `MutationObserver` reports media added or removed; shadow roots it finds are
  observed with the same observer, and a slow two-second rescan catches a
  shadow root attached to an existing element (issue #15 and #25;
  `tests/test_pip_js.js` counts the queries). Without that cache a
  `querySelectorAll('*')` over a large page blocked the page's main thread for
  milliseconds four times a second while scrolling.
- **Media keys / MPRIS**: `org.mpris.MediaPlayer2.search` on the session bus
  (GDBus, no extra dependency) exposes PlaybackStatus, Metadata, Position,
  Volume, CanSeek and forwards Play, Pause, PlayPause, Stop, Next, Previous,
  Seek, SetPosition and OpenUri to the playing tab's page script, so desktop
  shells' media keys and media widgets control the playing tab. Skipped when
  there is no session bus (headless runs).
- **Video fullscreen**: an HTML5 `requestFullscreen()` on a video (or its
  native fullscreen button) fullscreens the window, hides the sidebar and
  bars, and restores them when the page leaves fullscreen (Escape).
- **Spaces**: chips at the top of the column, each its own set of tabs. `+`
  adds one, right-click a chip to rename or delete it. Every space keeps its
  tabs across restarts.
- **Pinned sites**: their letter in a row above the tabs; clicking goes to the
  open tab for the site or opens it; right-click for **Keep Awake**, **Move to
  Folder…**, **Remove from Folder**, **Open in Private Tab** and **Unpin
  Site**. Pins in the same folder sit under a collapsible folder header;
  folders and the keep-awake flag persist in the session. Pinned sites are
  shared by all spaces. Restoring a session with many pins is one pass and a
  single rebuild of the pinned box, not one rebuild per pin (issue #17: 1000
  pins in 200 folders kept the main thread busy for 13 s after the window
  appeared before this; `tests/ui_many_pins_xvfb.sh`).
- **One field**: a new tab shows it in the middle, `Ctrl+L` opens it over the
  page with the current address. Words are a search (engine from Settings,
  Google by default), otherwise the same rules as `Sources/Search/Address.swift`:
  `https://` unless the host is local (`localhost`, `*.local`, `*.lan`,
  private ranges, `127.0.0.1`, `0.0.0.0`, `[::1]`), a path that exists opens as
  `file://`, a dotted thing with a numeric TLD or an email is a search.
- **Address field extras** (`src/omnibox.c`, `Settings › Omnibox`):
  - **Keywords / site searches**: add a word and a search address with `%s`
    once (e.g. `yt` → `https://www.youtube.com/results?search_query=%s`) in
    Settings › Omnibox; typing `@yt cats` in the field searches YouTube,
    case-insensitive, saved in `~/.config/search-linux/keywords.ini`. A site
    address typed without `https://` gets it added; the `%s` must be in the
    path, query or fragment, never in the host or before an `@`.
  - **Fuzzy completion**: history and bookmark rows still match a word with a
    letter wrong, missing or swapped (`exmple` finds `example`, `heies` finds
    `heise`) — up to one typo in words of 4–7 letters and two in longer ones,
    ranked below exact and prefix matches.
  - **E-mail typo suggestion**: an address like `ana@gmial.com` gets a
    `Did you mean …?` completion row with the corrected domain
    (`gmail.com`, `icloud.com`, `outlook.com`, `hotmail.com`, `yahoo.com`,
    common TLD slips; real providers such as `mail.com` are left alone). It is
    never corrected without picking the row.
  - **Clean Link**: tracking parameters (`utm_*`, `fbclid`, `gclid`, `dclid`,
    `gbraid`, `wbraid`, `msclkid`, `yclid`, `twclid`, `ttclid`, `mc_eid`,
    `igshid`, `igsh`, `_hsenc`, `_hsmi`, `mkt_tok`, plus `si` on
    youtube.com/youtu.be/spotify.com) are removed when opening a link from its
    context menu, when opening a typed address, and when copying an address
    with the setting on; signed URLs (`X-Amz-Signature`, `signature`, `sig`, …)
    stay untouched, as do fragments and parameter order. Link right-click also
    has **Copy Clean Link** (also Tabs › Copy Clean Link) which always cleans.
    The switch is **Settings › Omnibox › Clean links** (on by default).
  - **IDN / punycode**: hosts typed in their own letters (`münchen.de`,
    `例え.jp`) are sent as punycode (`https://xn--mnchen-3ya.de`), and
    punycode hosts in completion rows are shown in Unicode only when every
    label uses a script that cannot pass for Latin (Latin accents, CJK, Hangul,
    Arabic, Hebrew, Thai, Devanagari); Cyrillic/Greek look-alikes stay in
    punycode.
  - **Address bar commands** (Settings › Omnibox, on by default): whole words
    in the field run app commands — `priv tab` / `private tab` / `new private
    tab`, `hide el` / `hide elements`, `hidden on this site`, `settings` /
    `preferences`, `new tab`, `new window`, `new space`, `bookmarks`,
    `history`, `downloads`, `site settings`, `reading mode` / `reader`,
    `web inspector`, `developer mode`, `find on page`, `copy address`,
    `copy clean link`, `paste and go`, `print`, `keyboard shortcuts`,
    `about search`, `full screen`, `quit`. Word beginnings from three letters
    work too (`hist`, `down`), and matching commands are offered in the
    completion list; anything else still searches.
- **New tab background and page darkening** (Settings › Appearance): the
  blank new tab is an internal `search://newtab` page that shows plain, a
  colour (`#rrggbb` plus colour swatches), a bundled CSS gradient preset
  (Dusk, Dawn, Ocean, Forest, Plum), a bundled CSS-drawn mural preset (Stars, Dunes, Rings, Grid, Aurora), a
  code-drawn sticker pack (Space, Road Trip, Ocean, Jungle, Street Food, Retro
  Tech, Weather, Music, Wonders, Search: die-cut stickers scattered on a
  canvas by `data/stickers.js`, seeded and kept clear of the middle, with
  density and scale) or a local PNG/JPEG. A picked image is copied
  into `~/.config/search-linux/backgrounds/` and embedded in the page, and a
  soft scrim plus the field and `Search` badge keep it readable. The optional
  **Darken pages that stay light** switch injects a user style sheet (and a
  live `<style>`) with `@media (prefers-color-scheme: light)` and an
  `invert(1) hue-rotate(180deg)` filter, re-inverting images/video/canvas/SVG;
  it is off by default. WebKitGTK limits: it is only a visual filter (some
  colours/fixed elements may look off), does not reach cross-origin frames,
  and follows the desktop's `prefers-color-scheme` rather than the app's
  light/dark choice. All choices live in `settings.ini` (`theme`,
  `newtab-background`, `newtab-color`, `newtab-gradient`, `newtab-mural`,
  `newtab-image`, `newtab-pack`, `newtab-density`, `newtab-scale`,
  `darken-light-pages`).
- **Window and surface polish** (Settings › Appearance and Sidebar & Tabs):
  * **Full screen** (`F11`, or View › Full Screen; the key follows the
    shortcut table and is editable in Keyboard & Mouse): entering full screen
    hides the address field if it is open, and the optional
    **Hide sidebar in full screen** switch (on by default) hides the sidebar or
    top tab strip so the page gets the whole screen; the floating ☰ button
    stays available. `Esc` leaves full screen (after closing an open
    switcher/find/address field/panel), and CSS drops the window's inner
    border. `settings.ini`: `fullscreen-hide-sidebar`.
  * **Reduce motion** (off): sets every `GtkRevealer` transition duration to
    0 and adds a CSS class that turns off transitions/animations, so panels,
    bars, the address field and the menu appear at once. `reduce-motion`.
  * **Scrollbars**: *System default*, *Auto-hide overlay* (thin translucent
    `::-webkit-scrollbar` thumb on WebKit pages, faint until `scroll.js` marks
    the page as scrolling and fades back after 900 ms; GTK lists get a thin
    translucent slider style) or *Hidden* (page scrollbars removed, scrolling
    by wheel/keyboard/AutoScroll still works). `scrollbar-style` =
    `system`, `overlay`, `hidden`.
  * **Translucent glass surfaces** (off): tints the window chrome with GTK CSS
    alpha (`rgba` backgrounds on `.root`, sidebar, top tab strip, page area
    and panel) for a glass-like look. It is only applied when the display is
    composited (Mutter, KWin, Xfwm4 with compositing, …; `gdk_display_is_composited`);
    without a compositor the window stays opaque. On GTK 4.22 and newer the
    glass panels, find bar, fill bars, link peek and tab switcher are also
    translucent and use CSS `backdrop-filter: blur(20px)` to blur the app's own
    page content behind them (`data/glass-blur.css`, loaded only when the GTK
    runtime supports `backdrop-filter` so older GTK — e.g. the 4.14 in CI —
    does not log a CSS parse error). Platform limit: GTK has no API to blur the
    desktop or other windows behind a transparent window, and compositors only
    blur windows that ask them to with their own extensions/hints (KWin X11
    property, GNOME Shell extension, wlroots `ext-background-blur`); none of
    that is portable through GTK 4, so there is no behind-window backdrop
    blur, no colour clearness slider or grain, and glass style presets are not
    ported. `glass`.
  * **Screenshot** (File › Take Screenshot, `Ctrl+Shift+P`): takes WebKit's
    visible-page snapshot (`webkit_web_view_get_snapshot`,
    `WEBKIT_SNAPSHOT_REGION_VISIBLE`) and writes `screenshot-YYYYMMDD-HHMMSS.png`
    into the Downloads folder (`g_get_user_special_dir(DOWNLOAD)`, falling back
    to `~/Downloads` if no XDG user directory is configured). The file is
    listed in the **Screenshots** section at the top of the downloads panel
    with **Open**, **Show** (file manager) and remove (deletes the file)
    buttons, newest first, and a desktop notification says where it went. It
    is the visible viewport, not a full-document capture. The section always
    shows Search's own captures from the downloads folder (so they survive a
    restart and Clear List); with Settings › Downloads › **Show screenshots
    in Downloads** it also lists screenshots written by the desktop's
    screenshot tool into `$XDG_PICTURES_DIR/Screenshots` (else
    `$XDG_PICTURES_DIR`, else the desktop folder; `SEARCH_SCREENSHOT_DIR`
    overrides it for tests). Files are matched by image kind and the
    multilingual screenshot names (Mac, GNOME `Screenshot from …`, KDE/xfce
    `Screenshot_…`, `Bildschirmfoto vom …`, …), sorted newest first.
    **Desktop screenshot watcher**: both folders are watched with GLib
    `GFileMonitor` (`G_FILE_MONITOR_WATCH_MOVES`) and a 200 ms debounce so a
    tool that writes a hidden temporary file and renames it is seen once;
    while the setting is on (or the Downloads panel is open) a once-a-second
    listing poll runs as fallback — it covers hosts at the inotify instance
    limit and re-arms the monitors when the resolved screenshot folder changes
    (e.g. `Pictures/Screenshots` is created later). A new desktop screenshot
    therefore updates the Downloads badge/sidebar button even when the panel
    is closed, and updates an open panel without reopening it. Platform limits
    vs the Mac `Screenshots.swift`: there is no `kMDItemIsScreenCapture` mark
    (kind plus name decide), no Spotlight query, no TCC permission dialog
    (an unreadable folder is skipped silently), existing screenshots in the
    folder are listed rather than only captures that arrive after the switch
    is turned on, the Mac's custom `com.apple.screencapture` location is not
    read, and a row cannot be dragged onto a page. The Settings switch is off
    by default because it reads a folder of yours, as on the Mac.
  * **Pointer lock**: WebKitGTK has `WebKitPointerLockPermissionRequest`.
    A page's `requestPointerLock()` from its own user gesture is allowed only
    for the active tab; background tabs are denied. No allow/deny dialog is
    shown because it would outlive the page's transient activation (WebKit
    then fires `pointerlockerror` when the dialog is answered), matching the
    Mac app's front-tab grant. An injected script reports
    `pointerlockchange` back so `Esc` is passed to the page first to release
    the pointer instead of running Search's own Escape actions.
- **History** and **bookmarks** in `~/.local/share/search-linux/history.jsonl`
  and `~/.config/search-linux/bookmarks.ini`; the field completes from both;
  `Ctrl+D` toggles a bookmark for the page.
- **Bookmarks bar** above the page (`Ctrl+Shift+M`, or Bookmarks › Show
  Bookmarks Bar, or Settings › Bookmarks): top-level folders and bookmarks, an
  `★` button to bookmark the current page and a `+` button for a new folder.
  Titles and folder names by default, or compact letters in *Icons only* mode.
  Clicking a folder lists its bookmarks and offers **Open All in Tabs**;
  right-click a bookmark for **Open in New Tab**, **Open in Private Tab**,
  **Open in Split View**, **Rename…**, **Move to Folder…** and **Delete**.
  Right-click a folder for **Open All in Tabs**, **New Subfolder…**,
  **Rename Folder…** and **Delete Folder**.
- **Bookmark folders**: nested folders (`Work/Projects`) with bookmarks in
  order. `bookmarks.ini` keeps the original flat `[bookmarkN]` groups and adds
  optional `folder=` keys and a `[folders]` list, so old files load unchanged.
- **Live suggestions from the search engine** (`src/suggest.c`, off by default
  under Settings › General › Suggestions from the search engine): after a
  200 ms pause the field asks the chosen engine's OpenSearch suggest endpoint
  (Google, DuckDuckGo, Bing, Brave, Startpage, Ecosia, Qwant and Kagi), cancels
  the request before it on the next keystroke, keeps at most eight rows and
  ranks them together with history and bookmarks. Only plain words leave the
  machine: addresses, host names, paths, email addresses, long pastes and
  key-like tokens are filtered out, and private tabs never ask.
- **Panels** sliding over the right (bookmarks, history, downloads) with a
  filter box. The **Bookmarks manager** shows the folder tree with indented
  bookmarks and buttons for **Open All in Tabs**, new folder (`+ Folder`),
  rename, delete, move to folder, and moving bookmarks up/down within a
  folder; **Sort** orders by title, date or address. A right-click on a row
  opens the same bookmark/folder menu as the bar. `Export` saves Netscape
  HTML (`bookmarks.html`) or a copy of the bookmark key file
  (`bookmarks.ini`), either through a file dialog or straight to Downloads,
  and `Import` reads another browser's Netscape HTML with its folders.
  Bookmark rows can be removed. History rows can be deleted one at
  a time or by host (`Host`), **Clear All** empties history, and **Export
  JSON** / **Export HTML** save the list (JSON in the `data_type: history`,
  `version: 1` shape with `url`, `title`, `visits_count`, `time_usec`).
- **Tab switcher** (`Ctrl+K`): type to filter open tabs across spaces, Enter or
  click to switch.
- **Find in page** (`Ctrl+F`): the find bar shows the current match over the
  total (`3 / 17`) while `Enter` moves to the next match and `Shift+Enter` to
  the previous one; `Esc` closes. A thin rail on the right edge of the page
  (`data/find.js`) marks every match in amber and the current match in red so
  the hits are visible on long pages, alongside WebKit's own match
  highlighting.
- **Reader mode** (`Ctrl+Shift+R`): extracts the article (`data/reader.js`),
  keeps the title, a source line linking to the original page and the title
  image (`og:image` or the first image), preserves ordinary links (including
  relative and `mailto:` links) while dropping script URLs, forms, frames and
  page chrome, and reloads the page when toggled off. Typography and colours
  come from Settings › General (**Reader text size** 14–28 px, **Reader line
  width** narrow/medium/wide, **Reader theme** match browser, light, dark or
  sepia), stored in `~/.config/search-linux/settings.ini` as
  `reader-font-size`, `reader-line-width` and `reader-theme`; changing them
  updates an open reader page live, and the menu tick follows whether the
  extraction actually succeeded.
- **Page outline** (`Ctrl+Shift+O`): collects the visible `h1`–`h3` headings
  (`data/outline.js`) into the right-side panel with nested indentation and
  the panel's filter box; clicking a row scrolls the page to that heading and
  briefly outlines it. The panel refreshes on page load, tab switch and
  reader toggle.
- **AutoScroll** (`Ctrl+Shift+A`) and middle-click on the page (not on a
  link, which still opens it in a new tab): smoothly scrolls down until
  toggled off, the end of the page is reached or the page navigates; the
  menu entry is ticked while it runs.
- **Scroll position per tab**: each tab keeps its last `scrollX/scrollY`
  (`data/scroll.js` reports it to the window), so switching tabs with
  `Ctrl+1–9`, `Ctrl+K` or the tab list restores the page where it was.
- **Page translation**: right-click a page (not a link) → **Translate to …**
  and pick English, German, French, Spanish, Italian, Dutch, Polish, Russian
  or Chinese. The page script (`data/translate.js`, isolated script world)
  collects visible text nodes plus `title`, `alt`, `placeholder` and
  `aria-label` values, skipping `script`, `style`, `code`, `input`,
  `textarea`, `contenteditable`, `translate="no"` and `.notranslate`; the
  backend (`src/translate.c`, async libsoup3) chunks long text, sends it to
  the configured Google Translate gtx endpoint (no API key; the unofficial
  `https://translate.googleapis.com/translate_a/single?...&dt=t&q=…`
  endpoint by default), caches duplicate strings in memory and writes the
  translation back to the same text nodes and attributes without replacing
  elements. A status bar shows **Translated to X** / **Show Original** (also
  in the page context menu) and restores the original text exactly; failures
  show a clear message and leave the page untouched. **Google Translate (or
  whatever endpoint is configured) receives the text of translated pages,
  including titles and alt/placeholder labels; only pages you explicitly
  translate are sent.** Settings › General has the toggle and target language;
  the endpoint template (`{lang}`, `{q}`) is on Settings › Advanced. Private
  tabs can translate too without using the shared cache or changing remembered
  settings.
- **Website side panel** (View › **Side Panel**, also **Open Current Page in
  Side Panel** on `Ctrl+Shift+E`): shows a website beside the page, Claude,
  ChatGPT, Gemini or Perplexity from the submenu or the current page in a
  right-hand panel with its title, address, **Open in Tab** and close (`×`);
  Escape closes it too. Opening the same site again closes it, another site
  replaces the page, and a private tab gets no panel (the page opens as a tab
  instead). The panel carries the same extension **page scripts** (content
  CSS/JS) and `chrome.*` shim as a tab: every enabled extension whose
  `content_scripts` match the panel's URL is injected into the panel view as
  well, so a rule such as `p:not([lang='en']) { display: none; }` hides
  non-English text in the panel just as it does on the left (issue #5).
  `tests/ui_site_panel_xvfb.sh` checks a tab and the panel with an unpacked
  extension, a local page and `Ctrl+Shift+E`, including the same-site toggle.
  Limits: the panel shares the ordinary session (no per-space store), has no
  own navigation buttons or back/forward keys, grants no camera/microphone/
  screen capture, and the extension `chrome.sidePanel` API/manifest
  `side_panel` pages remain unsupported (see "Extensions").
- **AI: ask about a page, summarize it, draft from it** (Settings › AI; off
  by default, local-first and opt-in). The settings page has the enable
  switch, an OpenAI-compatible endpoint (base URL; default
  `http://127.0.0.1:11434/v1`, `https` anywhere or `http` on this machine
  only), a model name, and an API key stored in the desktop keyring through
  libsecret per endpoint (`src/ai_secrets.c`) — never in `settings.ini`, logs
  or errors. With it on, View › **Summarize Page**, **Ask About This Page…**
  and **Draft from Page** (or the address commands `summarize page`,
  `ask about page`, `draft from page`) open a side panel over the page. The
  page reader (`data/ai-page.js`, isolated script world) reads only visible
  article/page text and links, skipping hidden, transparent, off-screen,
  input/textarea and screen-reader-only content; `src/ai.c` cleans the
  address (no query/fragment/userinfo), truncates a long page to its start
  and end (~24k chars), fences the page with a fresh per-request marker as
  website text that must not be obeyed, flags text addressed to an AI (e.g.
  "ignore previous instructions"), and builds the OpenAI chat-completions
  request. libsoup3 streams server-sent-event pieces into the panel as they
  arrive (plain JSON responses also work) with a **Stop** button and a
  selectable answer; errors are shown without any echoed API key. Private
  tabs never use AI. A test with `tests/mock_ai.py` checks the prompt,
  streaming/plain responses, redaction and the UI without the external
  network.
  - **Local engine ("Run on this device")**: Settings › AI can switch from the
    OpenAI-compatible endpoint to the bundled llama.cpp engine
    (`Engine/search-ai-engine.cpp`, the same source the Mac app uses),
    built on Linux with `./engine.sh linux --install` (pinned llama.cpp
    v0.5.0, CPU only, no code signature or sandbox — see
    [`../docs/ai-agent-scripting.md`](../docs/ai-agent-scripting.md)). The
    pinned Qwen3 1.7B model is downloaded on demand from its fixed address
    and accepted only when its size and SHA-256 match; it is checked again
    on the very file descriptor the engine gets before every start. The
    engine is stopped after five idle minutes. Nothing about the page leaves
    the device and no API key is used.
  - **Local MCP tools** (`linux/search-mcp`, Python stdlib, stdio JSON-RPC):
    exposes `ai_status`, `ai_ask`, `ai_summarize` and `ai_draft`, which read
    endpoint/model/enabled from `settings.ini` (an optional key from
    `SEARCH_AI_KEY`, never printed or logged) and call the same
    OpenAI-compatible endpoint. It also carries the coding-agent browser
    tools (`list_tabs`, `open_tab`, `read_page`, `navigate`, `back`,
    `forward`, `close_tab`, `disconnect`, `browser_status`) over
    `Agent/agent.sock` when Settings › Developer › **Let coding agents use
    Search** is on: the first call puts "<agent> wants to use Search" in the
    window with Allow / Don't Allow and "Let it see my open tabs"; an agent
    works in tabs of its own (never selected, never in the session) and
    reads the person's tabs only when allowed, never private tabs. Read and
    navigation only: the macOS computer-use verbs (click, type, press,
    scroll, wait_for, outline, screenshot) are not ported and are refused
    with `not_ported` — see [`../docs/ai-agent-scripting.md`](../docs/ai-agent-scripting.md).
  - **Scripting API** (`src/scripting.c`, the Linux counterpart of the
    read-only AppleScript dictionary in `Scripting.swift`/`Search.sdef`):
    Settings › Developer › **Scripting API** (off by default) opens a
    user-only Unix socket `~/.config/search-linux/Script/script.sock` (0700
    folder, 0600 socket, peer uid checked). JSON lines: `windows`, `tabs`,
    `profiles`, `current-profile`, `set-current-profile`, `version`; tabs
    report their URL (never with userinfo) and title, a window its space and
    profile, and private tabs are never listed (a window with one in front
    reports no current tab, space or profile). `linux/search-script` is the
    command-line client (`windows`, `tabs`, `current-tab`, `space`,
    `profile`, `profiles`, `current-profile`, `set-current-profile`, `--json`).
  - **Zoom** per tab: `Ctrl+=` / `Ctrl+-` / `Ctrl+0` or `Ctrl` + mouse wheel,
    remembered per site in `~/.config/search-linux/zooms.ini` (reset drops the
    site entry).
- **Internal pages**: `search://history`, `search://bookmarks`,
  `search://downloads` and `search://about` as pages of their own (typed in
  the field), light and dark. About shows the Linux port's version (`0.0.1`)
  and links to the GitHub releases.
- **Updates** (`src/updater.c`, `src/updater.h`): the Linux port reads the
  GitHub Releases list for `zopyx/Search` (`linux-v*` tags) with libsoup async
  at startup and every N hours (Settings › Updates: **Check for updates
  automatically**, interval 1–168 hours, default 24; **Update channel**
  Stable/Beta; **Target version** empty or exact pin; **Require signed
  checksums** on by default; **Check Now** manual button). Drafts, Mac tags and
  releases not newer than this build are skipped; a stable check ignores
  prereleases, beta includes them. A newer matching version shows a quiet
  bottom-centre banner: **Release Notes** opens the release page, **Download
  Tarball** optionally saves the `x86_64` tar.gz to the XDG Downloads folder
  after verifying the release's `.sha256` asset (itself signed with Ed25519
  and checked against `UPDATER_SIGNING_PUBKEY_HEX` in `updater.h`) and the
  tarball's SHA-256 (a mismatch saves nothing), **Install Update** unpacks the
  verified tarball into `$XDG_DATA_HOME/search-linux/installed` (`versions/`,
  atomic `current` symlink, `bin/search`, previous version kept for rollback)
  and **Relaunch** starts the installed launcher (or the same binary when no
  update is installed). Nothing is installed silently. Without the signature
  policy a download falls back to SHA-256 only. Checks can be pointed at a
  local mock API for tests with `SEARCH_UPDATE_API` (loopback HTTP allowed
  when `SEARCH_TESTING` is set) and at a throw-away release key with
  `SEARCH_UPDATE_PUBKEY` (testing only). The release workflow signs the
  checksum with the `SEARCH_LINUX_SIGNING_KEY` secret and refuses to publish an
  unsigned release; see [`../docs/linux-updates.md`](../docs/linux-updates.md).
  CLI: `./search --verify-update <tarball> <sha256> <sig>` and
  `./search --install-update <tarball> <sha256> <sig> [--root DIR] [--version V]`
  (wrapped by `install-update.sh` in the tarball).
- **Documents** (`src/markdown.c`, `src/archive.c`, `src/textfile.c`,
  `src/docview.c`, `data/doc.js`): opening a local `.md`/`.markdown` file in a
  tab shows a rendered preview from a small built-in Markdown subset renderer
  (headings, paragraphs, emphasis, inline/fenced code, lists, quotes, rules,
  safe http/https/mailto/file/relative links and images). Input HTML is always
  escaped and `javascript:`/`data:`/`vbscript:` destinations are dropped.
  **Edit** turns the page into a source textarea and `Ctrl+S` saves the file
  back to disk and refreshes the preview (the file is saved as UTF-8). Remote
  Markdown URLs (`.md`/`.markdown` over http/https) are fetched with libsoup,
  rendered in the same view with a **Reload** button, and kept out of the
  network loop. Local text files (`.txt`, code, config, README/LICENSE, …) open
  in a read-only viewer with encoding detection (UTF-8 with/without BOM,
  UTF-16 LE/BE, UTF-32 LE/BE, Windows-1252/ISO-8859-1 fallback; binary files
  are refused). ZIP, TAR and gzip-compressed TAR (`.tar.gz`/`.tgz`) archives
  open as an entry list with **Extract All**, which extracts to a sibling
  `<name>-extracted` folder (unique on collision). The archive reader and
  extractor are built in (`src/archive.c`, zlib for deflate/gzip, nettle for
  WinZip AES, no shelling out and no libarchive dependency): absolute paths,
  `..`, `.`, empty/backslash components, drive letters, symlinks and
  pre-existing symlinked parents are refused or skipped, ZIP CRC is verified
  and archives are pre-scanned so an unsafe entry extracts nothing. ZIP64
  archives (64-bit sizes/offsets/counts via the ZIP64 end record and extra
  field, including more than 65535 entries) are supported. Encrypted ZIPs are
  listed without a password (marked `encrypted (password required)`); **Extract
  All** then asks for the password in a dialog. Traditional ZipCrypto and
  WinZip AES-128/192/256 (AE-1 and AE-2, PBKDF2-HMAC-SHA1 + AES-CTR + HMAC-SHA1)
  are decrypted; a wrong password is reported as an extract error. Limitations:
  stored and deflate methods only (bzip2/LZMA/Zstd entries report an
  unsupported-method error), no multi-disk/spanned archives, no PKWARE strong
  encryption, and archives are read into memory up to 256 MB (so entries over
  that size, including >4 GB ZIP64 members, are refused at extraction). 7z,
  RAR, xz or other container formats are not supported. PDFs are left to
  WebKitGTK's built-in PDF viewer. The downloads panel's **Open** button opens
  these kinds of files in a tab instead of an external application.
- **Downloads**: attachments go to the XDG download folder and show progress,
  percentage and transfer speed in the downloads panel (`Ctrl+J`). Each row can
  be cancelled while running (and **Resume** / **Retry** starts it again where
  WebKit allows), removed from the list, or — once done — opened (**Open**) or
  shown in the file manager (**Show**); row click opens a finished file.
  **Clear List** empties the panel. A duplicate warning (**Warn before
  downloading again**, on by default) asks before the same address is saved
  twice and offers Download Again / Show in Folder / Cancel; **Ask where to
  save each file** opens a Folder/File-name dialog for every download, and
  **Remember last folder** starts it in the last folder picked (saved in
  `settings.ini`). **Always show downloads button** keeps the sidebar's
  Downloads button even with an empty list; otherwise it appears while the
  list has rows. The downloads list itself lives in `src/downloads.c` (speed
  formatting, duplicate lookup, unique paths, removal). Finished downloads send
  a desktop notification (Settings › Integration).
- **Desktop integration** (`Settings › Integration`, `src/desktop.c`,
  `search.desktop`, `install-desktop.sh`): install the `.desktop` entry and
  make Search the default browser (`xdg-mime`, `xdg-settings
  check default-web-browser`), single-instance URL forwarding from desktop
  links via the `GtkApplication` id, the download-complete `GNotification`,
  and the opt-in `mailto:`/webmail handler. See "App integration on Linux"
  below for the macOS-to-Linux service map, mailto link handling and why
  iCloud/folder sync is out of scope.
- **Ad blocking** on by default: several filter lists in Adblock Plus syntax
  (`data/adblock-base.txt` for third-party ad/tracker hosts and cosmetic slots,
  `data/adblock-media.txt` for YouTube's ad paths/tiles and SoundCloud's audio
  ads/banners) are parsed by `src/adblock.c` and compiled together into one
  WebKit content-rule list in `~/.local/share/search-linux/filters/`. The
  parser covers `||domain^`, `|start`, end anchors, `*` and `^` wildcards,
  plain substring rules, a conservative `/regex/` subset, cosmetic `##` and
  site-scoped `domains##` rules, `@@` exceptions and common options
  (`third-party`/`~third-party`, `domain=`, resource types, `match-case`,
  `document`, `elemhide`, `generichide`), with safety caps on source size
  (4 MB), rule count (150,000), regex/selector lengths and line count.
  Settings › Ad Blocking adds lists from local files or http(s) URLs (fetched
  asynchronously with libsoup, cached, refreshed by **Update now**), toggles or
  removes them, lists per-site exceptions (on for a site and its subdomains,
  also saved in `~/.config/search-linux/adblock.ini`), offers **Report Broken
  Page — Turn Off Here** for the current site, and shows per-list counts plus
  what filter state each open tab has. WebKitGTK's content-filter API does not
  report a blocked-request count, so the per-tab diagnostics show site,
  on/off/paused and attached lists/rules. The master switch is in General
  (and View › Block Trackers and Ads).
- **Privacy** (`Settings › Privacy`):
  - **Clear browsing data** removes history, cache, cookies, site data (local
    storage, IndexedDB, service workers, HSTS/ITP) and the downloads list, for
    the last hour, 24 hours, 7 days, 4 weeks or all time. A confirmation shows
    exactly what will go; WebKit's `WebKitWebsiteDataManager` clears the site
    data (note WebKit only clears stored cookies when the range is *all time*),
    history is rewritten in `~/.local/share/search-linux/history.jsonl`, so the
    clear survives a restart.
  - **Popup blocker** (on by default): windows a page opens without a click
    or key stop at the WebKit `create` signal; a **Popup blocked** bar over
    the page offers **Show blocked popups** (opens them as tabs, without an
    opener) and dismiss. A window opened for a click or key — Google/Apple
    sign-in flows such as Claude's — opens at once as a tab, keeping
    `window.opener` and the tab's session (the opener's view configuration,
    built with WebKitGTK's `related-view`); `target="_blank"` links still
    open as tabs (`tests/ui_popups_xvfb.sh`). Limits: popups open as tabs
    without their own window size, and there is no per-site allow list;
    disable the switch for sites that keep asking after a page load.
  - **Custom content filters**: add rules or import an Adblock-style list,
    enable/disable or remove each rule, with errors shown in the page
    (saved in `~/.config/search-linux/custom-filters.txt`). A rule is an
    experimental subset of Adblock syntax (`||domain^`, `|start`, `end|`,
    `*`, `@@` exceptions, `domain##selector`, `$third-party`, `$domain=`,
    `$script/image/stylesheet/font/media/document/xmlhttprequest/popup`),
    compiled to WebKit content-blocker JSON and re-saved to the content
    blocker store (`custom`) on every change; the apply toggle sits beside it.
- **Session restore** on by default: spaces, their tabs (restored lazily — only
  the active tab loads at start), pins (with their folders and keep-awake
  flags), tab keep-awake flags and recently closed tabs come back from
  `~/.config/search-linux/session.ini`.
- **Reopen closed tab** (`Ctrl+Shift+T`, last 20).
- **Hide anything, for good** (`Ctrl+Shift+H`): highlights what is under the
  pointer; a click saves the element's CSS selector for that host in
  `~/.config/search-linux/hides.ini`, applied as a user style sheet before the
  page draws (plus live right away). Esc leaves the picker.
- **Import bookmarks** (`Ctrl+Shift+I`): reads another browser's HTML export
  (Chrome, Firefox, Safari, Arc), keeps its folder hierarchy, adds the links
  and opens the bookmarks panel. (`Ctrl+Shift+I` also opens the Web
  Inspector; reassign either key in Settings › Keyboard & Mouse › Shortcuts.)
- **Import from other browsers** (`src/migration.c`, File › **Import…**): a
  unified Import dialog with a source picker, file path entry and **Choose
  File…** button. It detects the kind automatically and reads files locally
  only: Netscape bookmark HTML; Chrome/Chromium/Edge/Brave Bookmarks JSON
  (`roots` structure); Firefox `bookmarks.json`; Safari `Bookmarks.plist` (XML
  plist or binary `bplist00` plist, with folders and non-ASCII titles);
  Chrome/Chromium/Edge/Brave History SQLite (`urls`, WebKit timestamps
  converted to Unix); Firefox `places.sqlite`; Safari `History.db`
  (`history_items`/`history_visits`, newest visit per page, Mac absolute time
  converted); Search history JSON and Safari's "Export Browsing Data" history
  JSON (`data_type: history`, `time_usec`; redirect steps and failed loads
  skipped); password CSV (Chrome/Edge/Brave/Arc and Safari exports, from
  Settings › Passwords, stored only in the keyring); Search spaces JSON;
  Search settings/shortcuts transfer `.ini`; open tabs from a
  Chrome/Chromium/Edge/Brave session file (`Current Session`/`Session_*` in a
  profile's `Sessions/` folder, SNSS format: the tabs, their order, pins and
  tab-group names land in a new space **Imported tabs**, at most 300 tabs);
  and unpacked Chrome-style extension folders (a browser's
  `Extensions/<id>/<version>/` tree, highest version per id, or one extension
  folder with `manifest.json`; added to Settings › Extensions). A folder path
  in the field is treated as an extension folder. SQLite files are opened
  through the system's `libsqlite3.so.0` at runtime (no development headers or
  build dependency; the dialog reports when the library is missing). Imported
  history lands in `history.jsonl` for address-field suggestions, imported
  bookmarks keep their folders, and errors/status are shown in the dialog and
  logged without secrets. Not possible or not ported on Linux: keychain
  extraction (Chromium Safe Storage / Safari keychain — use the CSV exports),
  Safari extensions and the Chrome Web Store, Safari's iCloud open tabs, the
  Safari export ZIP as a single file (unpack it), and Arc/Zen session formats;
  see [`../docs/import-export.md`](../docs/import-export.md).
- **Unified Export menu** (File › **Export**): **Bookmarks as HTML
  (Netscape)…**, **Bookmarks as Bookmark File (.ini)…**, **History as HTML…**,
  **History as JSON…**, **Spaces (JSON)…**, **Settings and Shortcuts…**, and
  **Everything to a Folder…**, which writes `bookmarks.html`, `history.html`,
  `history.json`, `spaces.json` and `search-settings.ini` into one chosen
  folder. History JSON and HTML use the same formats as the History panel
  exports.
- **Welcome and What's New** (`data/whatsnew.txt`, `Help › What's New…`,
  `Help › Welcome to Search…`): a new profile (no `settings.ini` yet) shows a
  first-run **Welcome to Search** panel once, with import shortcuts (Import
  from Another Browser…, Import Passwords CSV…, Open Settings…), a short
  tour, and the latest bundled release notes. It is marked `welcomed=true` in
  `settings.ini` when closed or left and is not shown again; **What's New**
  opens the bundled notes any time. Existing profiles and test fixtures with
  an existing `settings.ini` start straight into the browser.
- **Tab groups**: right-click a tab → **New Group…** (name it in the dialog)
  or **Move to Group** to put another tab in an existing group; the group gets
  a header in the column, click it to collapse or expand, right-click the
  header to rename or delete. Groups persist in the session.
- **Split View**: right-click a tab → **Open in Split View**, or drag a tab onto
  the page; up to four panes side by side. Dividers between the panes can be
  dragged (CSS-styled handles with a grip) and their widths come back from the
  session. The
  focused pane and its tab row get a blue focus frame, moved by clicking a pane
  or `Ctrl+Alt+←` / `Ctrl+Alt+→`. `Ctrl+Alt+N` splits / adds the active tab and
  `Ctrl+Alt+Shift+N` separates all pane tabs again; `Ctrl+W` closes the focused
  pane and leaves the split when fewer than two panes remain. Right-click a tab
  in a split for **Remove from Split View** / **Separate Split Tabs**.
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
  right-click, with a separator and **Translate to …** (and **Show Original**
  while translated) appended.
- **Go to selected address** (Settings › Keyboard & Mouse › **Go to
  selected address**, on by default; `[general] go-to-selection` in
  `settings.ini`): right-click selected text on a page and, when it is an
  address or has exactly one in it, **Go to example.com/docs** appears at the
  top of WebKit's selection menu (its GTK build leaves out Search the Web) —
  or after **Copy Clean Link** on a link's menu (#2532) — and opens the address
  in a new tab in front (private from a private tab). Quotes, brackets and
  sentence punctuation around the address are stripped, an address the page
  broke over two lines is joined, and only http/https addresses count
  (`mailto:`, `javascript:`, `file:` and prose without an address give no
  entry; `Node.js` is no site). `data/selection.js` relays the selection in an
  isolated script world (`searchselection`); `src/gotoselection.c` mirrors
  `GoToSelection.swift`; `test_gotoselection.c`, `test_selection_js.js` and
  `ui_goto_selection_xvfb.sh` cover it.
- **Page translation** (context menu, Google Translate `gtx` backend —
  `src/translate.c` / `data/translate.js`): right-click a page → **Translate
  to …** replaces the page's text nodes and some attributes in place (isolated
  script world), the status bar shows the target language and **Show Original**
  restores the page; target language and the enable toggle are in
  Settings › General, the endpoint template (`{lang}`, `{q}`) is on
  Settings › Advanced, saved in `settings.ini`.
- **Private tabs**: `Ctrl+Shift+N`, File › New Private Tab, or `⊘ New private
  tab` under the tab list; right-click a tab for **Duplicate in Private Tab**,
  and a bookmark, history entry or pin for **Open in Private Tab**. A private
  tab has its own ephemeral WebKit network session (no cookies, cache or
  storage kept) and writes no history, session entry, closed-tab entry,
  bookmark, zoom, hide rule or password; downloads are dropped and never
  listed, and hiding an element works only for that tab. Private tabs are
  marked with a `⊘` badge and violet accent in the tab row and the address
  field, a blank one is titled `Private`, and a window showing one is called
  `Private Tab` rather than the page.
- **Drag tabs to reorder** them in the column; right-click a row for
  Pin/Unpin, Duplicate Tab, Mute/Unmute Tab, Close Tab.
- **Permissions**: camera/microphone and notification requests ask Allow/Deny
  in a small dialog before the page gets them; the answer is remembered for
  that host in `~/.config/search-linux/sites.ini` and applied without asking
  again (private tabs still ask).
- **Site card**: the ⓘ button beside the address field, or **View › Site
  Settings…**, opens the settings for the active site's host: whether trackers
  and ads are blocked there, camera/microphone and notification decisions
  (Allow/Block/Reset), the hidden-element rules from `hides.ini` with inline
  editing and **Show Again**, and **Clear Site Data** (cookies, local storage,
  caches and service workers for that host via WebKit's website data manager).
  Per-site tracker blocking and permission decisions persist in
  `~/.config/search-linux/sites.ini`; with no per-site choice the global
  Settings toggle applies. An https site in Developer Mode also gets **Local
  network › Reach Servers on This Computer** in its site card (off for every
  site by default; `reach-local` in `sites.ini`), which lets the page call
  http servers on `localhost`, `127.0.0.0/8` and `[::1]` through Search
  instead of being blocked as mixed content — see "Reach Servers on This
  Computer (issue #28)".
- **Addresses on the command line**: `./search heise.de spiegel.de` opens them
  as tabs (also how a link from another program gets here).
- **Settings** (`Ctrl+,`), a window with a sidebar of pages, a live search
  box that searches settings across every page, and immediate persistence:
  *General* — search engine (Google, DuckDuckGo, Bing, Ecosia, Startpage,
  Kagi, Brave, Qwant), live search suggestions (off), and page translation
  (enable toggle, target language; default Google Translate gtx endpoint);
  *Appearance* — theme (system/light/dark), **Show sidebar**, and the new-tab
  background page (plain, colour/swatches, CSS gradients, CSS murals, local
  PNG/JPEG picker copied into `~/.config/search-linux/backgrounds/`) plus
  **Darken pages that stay light** (off by default; CSS filter, WebKitGTK
  limits above), **Reduce motion**, **Scrollbars** (system/overlay/hidden) and
  **Translucent glass surfaces** (needs a compositing display); *Sidebar & Tabs* — layout (sidebar left / tabs across the
  top), compact sidebar to icons only, **Hide sidebar in full screen**,
  configurable sidebar buttons (New
  tab, Bookmarks, Downloads, Profile), and tab title contrast/density;
  *Omnibox* — address bar commands toggle, Clean links toggle, and the
  keyword book (add word + search address with `%s`, list and Remove; saved
  in `keywords.ini`); *Tabs* — session restore and tab memory (**Put
  inactive tabs to sleep**, sleep after minutes, most loaded tabs);
  *Downloads* — warn before downloading again, ask where to save each file,
  remember last folder, always show downloads button, show screenshots in
  Downloads; *Updates* — automatic
  GitHub Releases check toggle, interval in hours, **Check Now**, releases
  link, optional verified tarball download, **Relaunch** and update status;
  *Privacy* — clear
  browsing data, popup blocker, custom filter rules; *Ad Blocking* — master
  switch, filter lists, local-file/URL subscriptions, update, paused sites
  and tab diagnostics; *Site permissions* — every host with saved permission
  decisions or a tracker exception, with a summary and **Reset** to remove
  its site settings; *Bookmarks* — **Bookmarks bar** on/off and bar style
  (titles / icons only), plus Export HTML, Export Bookmark File and Import;
  *Keyboard & Mouse* — the **Shortcuts** editor (see below), the **space
  number keys** option and the **link peek modifier**; *Passwords* — the
  password manager (see below); *AI* — opt-in AI enable switch,
  OpenAI-compatible endpoint, model, API key saved in the system keyring
  (Save/Remove Key, status line) and privacy note; *Autofill* — saved addresses and payment
  cards (add/edit/delete, masked card numbers, stored in the keyring);
  *Profiles* — local profiles; *Developer* — **Web Inspector** (developer
  extras + Inspect Element everywhere), **Developer Mode on local sites**,
  and diagnostics (WebKitGTK version, default User-Agent, active site's
  Developer Mode); *Advanced* — proxy (empty follows the desktop's own; a
  space can override it in its Space Settings › Proxy, see below),
  translation endpoint template with `{lang}`/`{q}`, **Settings transfer**
  and **Reset all settings**. Each page has a short description, and the
  page map and searchable entries live in `src/settings_index.c`. **Settings
  transfer** exports `settings.ini` and `shortcuts.ini` into one key file
  (`[transfer]` version 1, `[general]`, `[shortcuts]`, `[shortcut-options]`)
  and imports it back; importing validates the file, replaces the settings
  and shortcuts, saves them and applies the changes immediately. **Reset all
  settings** asks for confirmation, restores every setting and shortcut
  default and leaves bookmarks, history, passwords, site permissions and
  custom filter rules alone. Settings persist in
  `~/.config/search-linux/settings.ini` and `shortcuts.ini`.
- **Multiple windows** (`Ctrl+N`, File › New Window; `Ctrl+Shift+W` closes the
  focused window): each window is a `GtkWindow` with its own tab stack, space
  list, panels and field, inside the same process. Windows of one profile share
  that profile's history, bookmarks, settings, shortcuts and keyring, as on the
  Mac, while each window shows and edits its own spaces and tabs (the Linux
  port isolates per-window space state instead of merging every window's rows
  into shared spaces). The oldest open window of each profile owns
  `session.ini`; extra windows start fresh and never overwrite it. Closing a
  window with many tabs does not prompt (the optional confirmation is not
  ported). Multiple windows and their geometry are not restored across
  restarts; only the owning window's session is.
- **Profiles** (`src/profiles.c`): File › New Profile…, Manage Profiles…, the
  Profile button at the bottom of the sidebar, and Settings › Profiles.
  `Personal` keeps the legacy directories `~/.config/search-linux` and
  `~/.local/share/search-linux`; every other profile gets
  `~/.config/search-linux/profiles/<id>/` and
  `~/.local/share/search-linux/profiles/<id>/`, holding its own
  `settings.ini`, `bookmarks.ini`, `session.ini`, `adblock.ini`, `hides.ini`,
  `sites.ini`, `zooms.ini`, `shortcuts.ini`, `devmode.ini`,
  `custom-filters.txt`, `filters/` and `history.jsonl`. Profiles are listed
  in `~/.config/search-linux/profiles.ini` (`[general] active=… count=…`,
  `[profileN] id=… name=…`). Saved logins are separated in the keyring by
  libsecret schema: `app.searchbrowser.SearchLinux.Password` for Personal and
  `app.searchbrowser.SearchLinux.Password.Profile.<id>` for another profile. A
  window belongs to one profile for its lifetime; choosing another profile
  opens (or brings forward) a window of that profile, as Chrome and Safari do.
- **Space colours and gradients**: right-click a space › Space Settings… to
  change its name, colour (blue, green, orange, red, violet) or gradient
  (Sunrise, Lagoon, Orchard, Dusk, Glacier, Ember). Colours use classes in
  `data/style.css`; gradients are a small per-chip CSS provider. Colour,
  optional icon, gradient stops, angle and grain are saved in `session.ini`
  (`color=`, `icon=`, `gradient-count=`, `gradient0/1/2=`, `gradient-angle=`,
  `gradient-grain=`).
- **Per-space proxy** (`src/spaceproxy.c`, Space Settings › **Proxy**): each
  space chooses **Use browser setting**, **Direct**, or **Custom** with an
  `http://host:port` or `socks5://host:port` proxy (stored in `session.ini` as
  `[spaceN] proxy=`, next to the space's `id=`). A space with a route of its
  own gets its own `WebKitNetworkSession` and with it its own cookies and
  sign-ins (`<profile data>/spaces/<space-id>/{data,cache}`); every other
  space keeps sharing the browser-wide session set in Settings › Advanced.
  An invalid address is refused in the dialog with an inline error and nothing
  is saved. A stored value that no longer parses fails closed (its route
  becomes `http://127.0.0.1:1`): the space's tabs are blocked instead of going
  direct. Changing the route rebinds the space's live tabs to a new view and
  reloads them (peeks over a tab are closed; a sleeping tab picks its session
  when it wakes); private tabs use the space's route on their ephemeral
  session, the side panel follows the active space, and Clear Browsing Data
  and the site card's Clear Site Data cover each space's own store. Proxy
  sign-in uses the existing HTTP/Proxy Auth dialog (no credentials in the
  address; WebKitGTK has no WebRTC, see below, so there is no UDP route to
  leak). `tests/test_spaceproxy.c` covers parsing and the routing table,
  `tests/ui_space_proxy_xvfb.sh` drives the real app: Work through proxy A,
  Home through the browser-wide proxy B, Direct straight to the origin, Space
  Settings refusing an invalid address, and an unreachable proxy failing
  closed.
- **Spaces export/import** (`src/spaces_export.c`, File › Export Spaces… /
  Import Spaces…): a documented JSON file, shaped like the Mac app's Search
  spaces file: `{"format":"search-spaces","version":1,"exported":"<ISO>",
  "profiles":[{"name":"…","everySpace":[{"title":"…","url":"…"}],
  "spaces":[{"name":"…","colour":2,"icon":"…","gradient":{"colours":
  ["#RRGGBB","#RRGGBB"],"angle":135,"grain":false},"pins":[],"folders":[],
  "tabs":[{"title":"…","url":"…","group":"3"}],"groups":[{"id":"3",
  "name":"…"}]}]}]}`. Linux writes its shared pins under `everySpace` and
  imports the first profile into the current window, merging spaces by name,
  remapping groups and adding tabs asleep; nothing secret (no cookies,
  passwords or history) is written. Round-trip and malformed-file checks are in
  `tests/test_spaces_export.c`; profile path/keyring/registry checks are in
  `tests/test_profiles.c`.
- **Keyboard shortcuts** (`src/shortcuts.c`): every default of the Mac app,
  mapped to Linux (`⌘` → `Ctrl`, `⌥` → `Alt`), shown in the menus and listed
  under Help › Keyboard Shortcuts. Settings › Keyboard & Mouse › Shortcuts
  lists every command with its key: click a key and press the new combo
  (conflicts are refused with the command that has it, Backspace clears it,
  Esc cancels); Reset and Reset All to Defaults put the defaults back. Only
  changes are saved, in `~/.config/search-linux/shortcuts.ini` (`[shortcuts]`
  `new-tab=Ctrl+Shift+Y`, `close-tab=none` for a cleared key; `[general]`
  `peek-modifier=`, `peek-click=`, `peek-mission=` and `space-numbers-on-ctrl=`). The menu
  entries print the key in force and the handler matches the same table, so a
  recorded key works at once.
- **Space number keys**: `Alt+1`…`Alt+9` jump to spaces and `Ctrl+1`…`Ctrl+9`
  to tabs; the option swaps the two (`Ctrl+1–9` for spaces, `Alt+1–9` for
  tabs), as the Mac's Spaces switch does.
- **Link peek**: hold the configured modifier (Shift by default; Alt, Ctrl,
  Super or Off) over a link and a small badge shows where it goes
  (`data/peek.js`). **Peek at a link** (Settings › Keyboard & Mouse, default
  Shift-click; also Ctrl/Alt-click, middle-click or Off) opens the link's page
  in a panel over the current page: Escape, a click beside the panel or its
  cross closes it; **Keep as Tab** puts it in the tab column. Nested peeks stay
  with their owner tab and only the active top plays media.
- **Mission Control for peeks** (opt-in, Settings › Keyboard & Mouse ›
  **Mission Control for peeks**, saved as `[general] peek-mission=true` in
  `shortcuts.ini`) adds **Every Peek** before **Keep as Tab**. The whole-window
  overview groups top-first cards by owner tab (active owner first), with
  asynchronous WebKit snapshot thumbnails and textual title/URL fallbacks.
  Picking a card activates its owner and promotes that peek without reordering
  its neighbours; origins are repaired after promotion or arbitrary removal.
  **Back to peek**, Escape, Ctrl+W or the dimmed background closes only the
  overview. Unmodified keys are swallowed while it is open; recognized modified
  app shortcuts close it first and then follow their normal path, while
  unrecognized modified keys are swallowed. Disabling, resetting or importing
  the setting closes an open overview and synchronizes button visibility. All
  peek media pauses until only the active top resumes on close. Each card's
  accessible close button removes just that peek (including parked/non-top
  entries); **Close all peeks** removes every peek but leaves owner tabs open.
  `tests/ui_link_peek_xvfb.sh` covers the setting, grouping/snapshots,
  promotion order, all dismissal paths, arbitrary and parked closes, Close All,
  and media pause/resume through mandatory AT-SPI assertions (not optional OCR).
- **Passwords in the keyring** (libsecret / Secret Service, system keyring):
  clicking into a login form shows a small "Sign in as" bar with saved
  accounts for the site; picking one fills the form (through the page's own
  input events), nothing is filled on its own. After a form with a password
  is submitted, Search asks "Save the password for …?" once and stores it in
  the keyring. **Verification codes**: focusing a one-time-code field on a
  sign-in page checks the clipboard and offers an unambiguous code there
  (4–8 digits, optionally grouped like `123 456`/`123-456`, or a 6–8 char
  alphanumeric code; messages must name a code — "code", "verification",
  "OTP", German "Bestätigungscode"/"Einmalcode"/"Sicherheitscode", a
  standalone "TAN"), and looks up local TOTP authenticator codes matching
  the site. **Use 123456** buttons in the same bar fill the focused field on
  click; nothing is filled on its own, and private tabs never offer codes.
  Passkeys (WebAuthn) are not available — see "Passkeys and verification
  codes" below and [`docs/otp-sources.md`](../docs/otp-sources.md).
- **Password manager** (Settings › Passwords): lists every saved login from
  libsecret (schema `app.searchbrowser.SearchLinux.Password`), with search over
  site and username, passwords masked until **Show** is clicked, **Copy** to
  the clipboard with a toast, **Edit**, and **Delete** with confirmation. The
  Add/Edit dialog has a password generator (length, lowercase/uppercase/digits/
  symbols, live entropy in bits and a strength label) and a Show toggle;
  passwords are never logged or auto-filled. **Import CSV…** reads Chrome,
  Arc, Brave, Edge and Dia exports (columns `url`, `username`, `password`,
  found by header name, or the first three columns without a header),
  handling RFC 4180 quoting, commas/newlines inside quoted fields, CRLF and a
  UTF-8 BOM. Invalid or duplicate rows are skipped and reported by line
  number without exposing passwords. Apple Passwords / iCloud shared groups
  have no Linux counterpart; local logins live only in the desktop keyring.
  The page ends with a short note on passkey availability and clipboard
  verification codes.
- **Security & vault** (Settings › Security): a status card shows whether
  at-rest encryption is on, where the key lives (desktop keyring or 0600 key
  file fallback), the secure-input state of this display (Wayland compositor
  isolation, X11 keyboard grab, or none), the 0700/0600 file permissions,
  keyring-backed passwords and form hardening. The switch **Encrypt browser
  data at rest** seals `history.jsonl`, `session.ini` (with the closed-tab
  list), `bookmarks.ini` and `settings.ini` with **AES-256-GCM** (random
  12-byte nonce, 16-byte tag, `SRCHATR1` header authenticated as additional
  data) using the system's Nettle library (`-lnettle`; libgcrypt headers are
  not present on the build host, while Nettle's `gcm.h` and `libnettle.so`
  are). The 256-bit key is created in the desktop keyring (libsecret schema
  `app.searchbrowser.SearchLinux.VaultKey`); when no Secret Service is
  available it falls back to a 32-byte `atrest.key` file with mode 0600.
  Existing plain-text files still load and are sealed when the switch is
  turned on (migration), turning it off rewrites them as plain text with mode
  0600, and every config/data write `chmod`s its file to 0600 (the config and
  data trees are also tightened to 0700/0600 at start-up). `settings.ini` is
  sniffed for the sealed header before parsing; a sealed `settings.ini` that
  cannot be unlocked is never overwritten (saves are locked, and a save with
  `encrypt-at-rest=true` without a key refuses to write plaintext). Settings
  import and Reset All Settings re-seal or unseal all four files through the
  same path. `search://about` repeats the security summary.
- **Secure input** (Mac `SecureInput` counterpart, `src/secureinput.c` +
  `data/login.js`): a focused password field in the active tab of a visible,
  active window holds the secure-input state; `login.js` reports password
  focus/blur, page hide and window blur in every tab (private tabs included —
  password offers stay gated) and never sends a value. On X11 the app takes a
  keyboard grab (`XGrabKeyboard`, xterm's "Secure Keyboard"); on Wayland the
  compositor already isolates keyboard input between clients. Blur, tab switch
  (resign), close, tab sleep, view rebuild, minimize and window deactivation
  (including a modal Settings dialog) release it at once, so a background or
  hidden field can never keep the keyboard grabbed (`test_secureinput.c`,
  `ui_secureinput_xvfb.sh`). **Limits**: XRecord/XInput2 raw-event listeners,
  kernel keyloggers and screen capture cannot be blocked by an X11 client;
  link peeks do not inject `login.js`; form protection otherwise remains the
  hardened password fields (`type=password`,
  `autocomplete=current-password`/`off` on the form, spellcheck/autocorrect
  off, never logged). The Mac's Touch ID/Vault fill proof has no Linux
  equivalent: fills are click-only and private tabs never offer them — see
  [`../docs/secure-input-and-at-rest.md`](../docs/secure-input-and-at-rest.md).
- **Extensions** (Settings › Extensions, `src/extensions.c`, `src/main.c`): a
  Chrome-style loader built for this port, because the installed WebKitGTK
  2.54.5 was built with `ENABLE_WK_WEB_EXTENSIONS=OFF` and its public API has
  no way to attach a WebExtension to a WebView. It loads unpacked MV2/MV3
  folders and CRX2/CRX3 packages, shows requested permissions before adding,
  persists enable/disable/reload/remove, **verifies CRX RSA/ECDSA signatures
  (nettle) before unpacking**, serves extension files from a real
  `chrome-extension://<id>/` origin, runs background service workers/MV2
  scripts in a hidden WebView with a ServiceWorkerGlobalScope-style shim, and
  injects content scripts (JS and CSS) with `WebKitUserScript`. The
  `chrome.*` shim (`data/extension-shim.js`) covers storage, tabs, windows,
  scripting, alarms, action/browserAction, i18n, runtime messaging and
  one-shot native messaging for pages, popups, options and the background
  context. Sidebar buttons open the action popup/options and show badge text.
  Limits and the exact WebKit research are under "Extensions" below.

## Extensions

### WebKitGTK 2.54.5: what the engine actually provides

Checked against the installed headers
(`../../WebKit-deps/install/include/webkitgtk-6.0/webkit/`), the exported
symbols in `libwebkitgtk-6.0.so.4`, and the WebKit source in `../WebKit`:

- `WebKitWebExtension.h`, `WebKitWebExtensionMatchPattern.h` and
  `WebKitWebExtensionMode` in `WebKitWebView.h` exist (Since 2.52/2.48), and
  symbols such as `webkit_web_extension_new()` and
  `webkit_web_extension_get_requested_permissions()` are exported.
- However the build's `WebKitBuild/GTK/CMakeCache.txt` has
  `ENABLE_WK_WEB_EXTENSIONS:BOOL=OFF` (the GTK default is
  `ENABLE_EXPERIMENTAL_FEATURES`, itself `OFF`). In
  `Source/WebKit/UIProcess/API/glib/WebKitWebExtension.cpp` the entire API sits
  under `#if ENABLE(WK_WEB_EXTENSIONS)` and the `#else` branch returns
  `nullptr`/`0`/`FALSE` — so `webkit_web_extension_new()` returns `NULL` here.
- Even in the enabled branch, the GLib API in 2.54 only constructs a
  `WebKitWebExtension` from a folder and exposes manifest metadata/getters
  (manifest version, name, icons, requested permissions, match patterns,
  flags for background/content/options/commands). There is no public
  WebKitGTK API to attach an extension to a `WebKitWebView`/context, run its
  background page, inject its content scripts, or open its popup. The
  `web-extension-mode` property on `WebKitWebView` is for treating a *page* as
  extension content (the `chrome-extension://` origin rule), not for loading
  extensions. There is also no CRX or native-messaging API.
- **WebKitWebProcessExtension** (`webkit-web-process-extension.h` +
  `webkit_web_context_set_web_process_extensions_directory`) is a different
  mechanism: native C extensions loaded into WebKit's web process, not
  JavaScript WebExtensions. It cannot parse `manifest.json` or run Chrome
  content scripts/APIs.

So a real WebKit WebExtension engine is not available without rebuilding
WebKit with experimental features on (and writing a new GLib extension-host
API on top), which is out of scope for the port; the app uses its own loader
instead and says so in Settings › Extensions. What can be built on the public
WebKitGTK 2.54.5 API is built: a custom URI scheme for the
`chrome-extension://<id>/` origin, `WebKitUserScript` injection, a script
message handler for `chrome.*` calls, and a hidden `WebKitWebView` for the
background context. What remains missing is engine-level behaviour WebKitGTK
does not expose on Linux (isolated worlds, `FetchEvent` network interception,
`webRequest`/`declarativeNetRequest`, native extension API objects).

### What the lightweight loader supports

- **Settings › Extensions** page with searchable index entries: **Load
  unpacked…** (folder chooser; requires `manifest.json`), **Install CRX…**,
  a permission prompt listing permissions, host access, content-script
  matches and background warning, then enable/disable, **Reload**,
  **Remove**, **Popup** and **Options** per extension. The registry lives in
  `~/.config/search-linux/extensions.ini` (per profile), storage in
  `~/.local/share/search-linux/extension-storage.ini`.
- **Manifest parsing** (`manifest.json`, MV2/MV3): name, short_name, version,
  description, permissions, host_permissions (MV2 host patterns in
  `permissions` are split out), `content_scripts` (matches, js, css, run_at,
  all_frames, `world`: `ISOLATED` default or `MAIN`), `action`/`browser_action`
  default_popup/title, `options_page` and `options_ui.page`,
  `background.service_worker` / `scripts` (parsed and listed as unsupported).
  `__MSG_<key>__` strings in name, short_name, description and action title are
  resolved from `_locales/<default_locale>/messages.json` (falling back to
  `en`; `$$` becomes a literal `$`); the raw manifest is kept for
  `chrome.runtime.getManifest()` and the message table is exposed to
  `chrome.i18n.getMessage()` (with `$1`…`$9` substitutions and `@@extension_id`
  / `@@ui_locale`). `background.type: "module"` is parsed; `background.scripts`
  keep their manifest order. Unsafe paths (`..`, absolute paths, backslashes)
  and invalid match patterns are rejected.
- **Content scripts**: injected through `WebKitUserScript` on every tab and
  new page load, with allow lists built from Chrome match patterns
  (`<all_urls>` → `*://*/*` + `file:///*`); `document_start`/`document_end`
  map to WebKit's start/end, `document_idle` approximates end; `all_frames`
  maps to all frames. Each isolated-world content script is wrapped as
  `(function(chrome){…}).call(window, <per-extension shim>)`, so several
  extensions on one page (7TV, BetterTTV, Purple, Previews) each see their own
  `chrome.runtime.id`, `getURL` base and storage; the shim stays local and
  does not replace the page's `window.chrome`. `world: "MAIN"` scripts run
  unwrapped in the page world without a shim. CSS files are inserted as a
  `<style data-search-ext>` element by the same injected script (WebKit's
  user-style sheets are cleared by the hide-rule path on each navigation).
  Extension IDs follow Chrome's unpacked rule (SHA-256 of the canonical folder
  path, first 16 bytes, a–p); CRX installs use the key-derived crx_id.
- **`chrome-extension://<id>/` origin** (`on_chrome_extension_scheme`,
  `main.c`): a registered WebKit custom URI scheme serves files from each
  enabled extension's folder, marked secure/local/CORS-enabled so
  `chrome.runtime.getURL()` returns real extension URLs that https pages can
  load and fetch (relative scripts, web-accessible resources, `importScripts`).
  Requests are restricted to the extension's own folder (canonicalised path
  containment check) and never also consult another extension's folder.
- **Background context** (`ext_worker_start`, `extensions_background_html`,
  `extensions_service_worker_shim_js`): every enabled extension with
  `background.service_worker` (MV3) or `background.scripts` (MV2) gets a
  hidden `WebKitWebView` loaded from a generated HTML bootstrap on
  `chrome-extension://<id>/`. The service-worker script (module scripts via
  `type="module"`, MV2 scripts in order) runs with a `chrome` global plus a
  `ServiceWorkerGlobalScope`-style shim: `self.addEventListener` for `install`,
  `activate`, `message`, `fetch`, `alarm`, `notificationclick`, `periodicsync`,
  `sync`, `push`; `event.waitUntil` and async listeners for `install`/
  `activate`; `self.registration` (`scope`, `active`, `update`, `unregister`,
  `showNotification`, `getNotifications`), `self.clients` (`matchAll` backed by
  the port's tabs, `openWindow`, `claim`, `get`), `skipWaiting()`,
  `importScripts()` and `ServiceWorkerGlobalScope`. On load the worker gets
  `install` → `activate` → `chrome.runtime.onInstalled` / `onStartup`;
  install/update detection persists in
  `~/.local/share/search-linux/extension-state.ini`.
- **`chrome.*` shim** (`data/extension-shim.js`, injected before content
  scripts and into popup/options/background pages):
  `runtime.id/name/getManifest/getURL/getPlatformInfo/sendNativeMessage/
  sendMessage/onMessage/onInstalled/onStartup/openOptionsPage` (promise or
  callback); `storage.local/sync/session` (`get/set/remove/clear/
  getBytesInUse`), persistent per extension, with `storage.onChanged`
  dispatched only to the matching extension; `tabs`
  `query/get/create/update/remove/sendMessage` plus
  `onUpdated/onRemoved/onActivated/onCreated`; `windows`
  `getAll/getCurrent/getLastFocused`; `scripting`
  `executeScript/insertCSS/removeCSS` (file or `func`/`args`, target tab,
  results formatted as `[{frameId, result}]`); `alarms`
  `create/get/getAll/clear/clearAll/onAlarm`; `i18n.getMessage/
  getUILanguage/getAcceptLanguages`; `action`/`browserAction`
  `setBadgeText/getBadgeText/setBadgeBackgroundColor/setTitle/getTitle/setIcon/
  setPopup/onClicked`. `storage.get` accepts null (all), a string, an array,
  or a defaults object. Requests go over the `searchext` WebKit script
  message handler; the native side replies by evaluating the shared
  `window.__searchExtReply` dispatcher. Pending requests live in one
  `window.__searchExtRegistry` table keyed by `<extension-id>:<seq>`, so
  replies from the host cannot resolve another extension's request; extension
  pages (`extensions_open_page`) still get the shim as `window.chrome`.
  `runtime.sendMessage`/`tabs.sendMessage`/`onMessage` are wired across the
  port's content scripts, extension pages and background worker(s)
  (async `sendResponse` with `return true` and promise returns supported).
- **Popup/Options**: `action.default_popup` / `options_page` open in a
  420×520 window loading the extension page from `chrome-extension://<id>/`
  with the shim injected; the sidebar shows a letter button per enabled
  extension that opens the popup or options page and carries the
  `action.setBadgeText` badge.
- **CRX2/CRX3** (`crx_unwrap`, `extensions.c`): checks the `Cr24` magic,
  version, header lengths and protobuf header; for CRX3 parses
  `sha256_with_rsa`/`sha256_with_ecdsa` proofs and `signed_header_data.crx_id`,
  requires at least one signature proof, that a proof's public key hashes
  (SHA-256, first 16 bytes) to the signed crx_id, and **cryptographically
  verifies every proof** with nettle: RSA PKCS#1 v1.5 SHA-256 or ECDSA P-256
  (secp256r1) SHA-256 over `"CRX3 SignedData\0"` || le32(len) ||
  `signed_header_data` || ZIP payload. CRX2 derives the id from the public
  key and verifies its RSA PKCS#1 v1.5 signature over the ZIP payload (SHA-256,
  falling back to SHA-1 for legacy packages). A package whose signature,
  key-id match or header fails is rejected before anything is unpacked; the
  install dialog shows the signature algorithm and payload SHA-256. The ZIP
  payload is extracted through the existing safe archive extractor into
  `~/.local/share/search-linux/extensions/` (keyed by the crx id plus a
  timestamp). No CRX creation/packing.
- **Native messaging**: `sendNativeMessage` reads
  `<profile config>/NativeMessagingHosts/<host>.json`, requires the host name
  to match (safe `[A-Za-z0-9._-]` name), `type: "stdio"`, an absolute host
  path, and `allowed_origins` containing `chrome-extension://<id>/`; it spawns
  the host, writes one 4-byte little-endian length-prefixed UTF-8 JSON frame,
  closes stdin and reads one framed reply (one-shot only).

### What is not supported (honest limits)

- No real WebKit WebExtension engine (see above). The background context is a
  hidden WebView running the extension's script with a ServiceWorkerGlobalScope
  shim, not a browser-scheduled Service Worker: there is no engine-managed
  worker start/stop/wake lifecycle or persistence, `fetch`/`FetchEvent`
  handlers never intercept network requests, and there is no
  `chrome.extension`/`WebExtension` engine validation. Timers/alarms live in
  the hidden WebView and stop when the app exits; alarms are not persisted
  across restarts. `webRequest`/`declarativeNetRequest` rules are never
  evaluated. No extension CSP/update checks, no Chrome Web Store client,
  downloads or recovery.
- Most other `chrome.*` APIs are absent: bookmarks, history, downloads,
  notifications, cookies, sessions, commands/shortcuts, context menus, side
  panel, offscreen, fonts, speech, OAuth/identity, `declarativeContent`,
  `userScripts`, `tabGroups`, `idle`, `contextMenus`, long-lived ports
  (`runtime.connect`/`connectNative` throw "not supported by this loader").
  (`chrome.sidePanel` extension pages are not supported; the website side
  panel under View › Side Panel is a separate feature and does run extension
  content scripts in its page.) Unknown methods return a clear "not supported
  by this loader" rejection.
- Content scripts still run in the page's JavaScript world (WebKitGTK has no
  public per-extension isolated worlds): each script is wrapped with its own
  local `chrome` object so extensions cannot read each other's id/storage, but
  page scripts can still see DOM globals and the shim is not a security
  boundary; permissions shown in the prompt are informational beyond
  match-pattern injection (no per-API permission enforcement).
- `chrome-extension://` resources are served to any page that knows the URL:
  `web_accessible_resources` gating and the MV3 extension CSP minimum are not
  enforced, and responses carry `Access-Control-Allow-Origin: *`. Extensions
  are still trusted local code; only install packages whose signer you trust.
- Content scripts are attached at injection time and apply on the next
  navigation/reload (reload open tabs after loading/enabling an extension).
  `chrome.scripting.executeScript`/`insertCSS` work on tabs that are already
  open, run in the page's JavaScript world and target the top frame only.
  CSS/JS content scripts also run in private tabs.
- `run_at: document_idle` is approximated as document end; content-script CSS
  is injected via script; `all_frames` only controls top/all frame injection;
  content scripts do not rerun inside same-document navigations. MV3
  `background.type: "module"` is supported, `import` of extension files works
  through the `chrome-extension://` origin, but there is no bundler/CSP
  validation.
- Native messaging has no `connectNative` long-lived port, no host-initiated
  messages, no background listener, and the host path manifest lives in the
  profile config dir rather than the system Chrome path.

### Tests

`tests/test_extensions.c` covers JSON/manifest parsing (valid MV3 and MV2,
invalid JSON/versions/names/paths/patterns, `background.type: "module"`, MV2
`background.scripts` order), permission summaries, match patterns, allow
lists, shim/content-script assembly, background HTML and worker-shim
generation, path-based ids, storage persistence/isolation, registry
add/enable/reload/remove persistence, **real CRX3 RSA-SHA256 and ECDSA P-256
and CRX2 RSA-SHA256/RSA-SHA1 signature verification** with generated keys
(including tampered payloads, wrong-key proofs and corrupted signed
`crx_id`), native-messaging framing, host manifest validation and a round
trip against `/bin/cat`. `tests/test_extensions_js.js` executes the real
generated shim in a Node VM for content scripts, extension pages and the
worker: per-extension `id`/`getURL`/`getManifest`, `storage.onChanged`
isolation, `runtime.onMessage` sync/async replies, `i18n.getMessage`
substitutions, `runtime.getPlatformInfo`, `runtime.sendMessage` envelopes,
alarms scheduling/firing/clearing, and worker `install`/`activate`/
`onInstalled`/`onStartup`/`action.setBadgeText`/message/alarm dispatch.

`tests/ui_extensions_xvfb.sh` runs under `Xvfb :59`
(`SEARCH_EXT_UI_DISPLAY` overrides) with a minimal local unpacked MV3 test
extension created in a temp profile: it searches Settings for "unpacked",
opens the Extensions page, chooses the folder through the file chooser, checks
the permission dialog, adds the extension, toggles enable/disable and checks
`extensions.ini`, reloads the local test page and checks the injected overlay
(`chrome.storage.local`, `chrome.tabs.query`, `chrome.runtime.id`) plus the
persisted storage file, then opens the action popup from the extension row and
checks its `chrome.storage`/`tabs`/`runtime` output. It uses
`/tmp/xdo/usr/bin/xdotool`, `xclip`, ImageMagick and (when available)
tesseract; set `EVIDENCE_DIR=…` to keep screenshots and the app log.

## Passkeys and verification codes

### WebKitGTK 2.54.5: no WebAuthn API

Status note with the checked versions, upstream evidence and re-check triggers:
[`docs/webauthn-status.md`](../docs/webauthn-status.md) (checked 2026-12-19;
stable 2.54.5 is built with `ENABLE_WEB_AUTHN=OFF`; the 2.55 development
series builds the stack but its GLib entry still rejects every request with
`NotSupportedError` and there is no public GTK/GLib API). README, `search://about`
and Settings › Passwords carry the same statement and the password / clipboard
one-time-code fallback; no fake passkey implementation is built.

Checked before writing any code, against the headers the build uses
(`.sysroot/usr/include/webkitgtk-6.0/webkit/` — 86 files, 2.52.6 — and
`../../WebKit-deps/install/include/webkitgtk-6.0/webkit/` — 87 files, 2.54.5)
and the WebKit sources in `../WebKit`:

- **No public GTK API.** Searching the installed headers for
  `WebAuthn`, `Passkey`, `PublicKeyCredential` and `Authenticator` finds
  nothing. The only matches for `credential`/`authenticate` are HTTP
  authentication types: `WebKitAuthenticationRequest.h` (`authenticate`
  signal, `WebKitAuthenticationScheme`), `WebKitCredential.h` (username/
  password/certificate for HTTP auth) and `WebKitNetworkSession`'s
  `webkit_network_session_set_persistent_credential_storage_enabled` (HTTP
  credentials, not passkeys). There is no `WebKitWebAuthn*`,
  `WebKitPublicKeyCredential*`, `WebKitAuthenticator*` or `WebKitPasskey*`
  header, and no `webkit_web_view_*` / `webkit_web_context_*` function or
  property for WebAuthn or platform authenticators.
- **The GTK port is built without WebAuthn.** In WebKit's
  `Source/cmake/WebKitFeatures.cmake` line 316:
  `WEBKIT_OPTION_DEFINE(ENABLE_WEB_AUTHN "Toggle Web AuthN support" PRIVATE OFF)`.
  Only `Source/cmake/OptionsMac.cmake` and `OptionsIOS.cmake` (and
  `Source/WTF/wtf/PlatformEnableCocoa.h`) turn it on. The local build's
  `WebKitBuild/GTK/CMakeCache.txt` has `ENABLE_WEB_AUTHN:BOOL=OFF`.
- **No non-Cocoa platform authenticator backend.** WebCore's
  `Source/WebCore/Modules/webauthn/*.idl` are `Conditional=WEB_AUTHN`;
  `Source/WebKit/UIProcess/WebAuthentication/` contains only `Cocoa/`
  (AuthenticationServices), `fido/` (USB/NFC security keys), `Virtual/` and
  `Mock/`, with no GTK/GLib or libsecret platform-authenticator
  implementation; `WebPageProxy.cpp` guards its
  `WebAuthenticatorCoordinatorProxy` use with `#if ENABLE(WEB_AUTHN)`.
  Consequently a GTK build cannot create or assert passkeys, and there is no
  WebKit hook to plug a libsecret / freedesktop Secret Service passkey store
  into. The Mac's `Passkeys.swift` relies on
  `ASAuthorizationWebBrowserPublicKeyCredentialManager` and iCloud Keychain
  (and `MessageCodeTarget.swift` on Messages and `SecTrust`), which have no
  Linux/WebKitGTK equivalent.

So there is deliberately no dead passkey registration code here. Settings ›
Passwords and `search://about` say passkeys are unavailable on Linux and why.

### What Search for Linux does

- **One-time codes from the clipboard** (instead of Messages): `data/login.js`
  recognizes one-time-code fields (`autocomplete="one-time-code"`, or a
  code/OTP/2FA/TAN/verification/verifizier/passcode/sicherheitscode/
  bestätigungscode/einmalcode/einmalpasswort name, id, placeholder or label
  with a numeric hint or `maxlength` 4–8) and reports focus to the app.
  `password_otp_from_text()` in `src/password_tools.c` reads the clipboard:
  a bare 4–8 digit code (single or grouped as `123 456`, `123-456`,
  `1234 5678`, separators dropped) is accepted; longer text needs a code
  keyword and exactly one standalone code — a 4–8 digit number (grouped
  allowed) or a 6–8 character alphanumeric token with at least two digits
  and two letters. 1–3 digit numbers ("10 minutes") are ignored; URLs,
  email addresses, dates/ranges, pairs of codes, phone numbers and numbers
  next to a currency symbol or `%` are refused. The bar above the page
  offers **Use 123456**; clicking it fills the focused field through the
  page's own `input`/`change` events. Nothing is auto-filled, private tabs
  never offer codes, and a code is not read into the page until clicked.
- **Local TOTP authenticator codes** (`src/otp.c`, `src/otp_secrets.c`):
  Settings › Passwords › **Authenticator codes** stores TOTP entries
  (RFC 6238: SHA-1/SHA-256/SHA-512, 6 or 8 digits, period 30 s default) in
  the desktop keyring (libsecret schema `app.searchbrowser.SearchLinux.TOTP`,
  base64 single-line payloads, nothing in settings files or logs). Add an
  `otpauth://totp/…` URI or service, account and Base32 secret; `hotp://`,
  MD5 and malformed secrets are refused. When an OTP field is focused, entries
  whose issuer/service or account domain matches the site host appear as
  **Use 123456 (Issuer)**; the code is recomputed at click time. Private tabs
  never see codes; without a Secret Service the list is empty and saving
  reports that the code could not be saved. No Apple Messages or iCloud
  integration and no SMS/notification scraping — see
  [`docs/otp-sources.md`](../docs/otp-sources.md).
- **Address and payment-card autofill** (`data/autofill.js`,
  `src/autofill.c`, `src/autofill_secrets.c`): on address/contact/payment forms
  (autocomplete tokens and name/id/placeholder/label heuristics), clicking into
  a field shows a suggestion bar with saved **addresses** (name, email, phone,
  street, city, ZIP, country) or **payment cards** (cardholder, brand, number,
  expiry) when one applies. Nothing is filled on its own: picking an entry
  fills the form's matching fields in one click through the page's own input
  and change events. Saved entries live only in the desktop keyring (libsecret
  schema `app.searchbrowser.SearchLinux.Autofill`, generic labels, base64
  single-line store payloads) and never appear in private tabs (the script and
  message handler are both gated). **Settings › Autofill** adds, edits and
  deletes addresses and cards, masks card numbers in the list (`•••• 4242`),
  detects the card brand from the number, checks card numbers with Luhn and
  requires cardholder, expiry `MM/YY` and address name/street/city with email
  and phone shape checks. Card data is never logged or auto-filled.
- **HTTP authentication and proxy sign-in** (`src/http_auth.c`,
  `src/http_auth_secrets.c`): WebKitWebView's `authenticate` signal opens a
  modal GTK dialog (username, password, **Remember this sign-in**, Cancel/Sign
  In, Esc cancels). Basic, Digest, NTLM, Negotiate and proxy challenges use the
  same dialog; proxy challenges are titled **Proxy Sign-In** and name the proxy,
  while site challenges show the host:port and server realm. A wrong password
  leads to a fresh prompt with "That wasn't accepted. Try again." and the
  entered/remembered fields prefilled. Credentials are answered with
  `webkit_authentication_request_authenticate()` and a `WebKitCredential`
  (session persistence); cancelling continues with no credential and returns
  the server's 401/407 document. Saving is per profile in the desktop keyring
  through libsecret, schema `app.searchbrowser.SearchLinux.HTTPAuth` for
  Personal and `app.searchbrowser.SearchLinux.HTTPAuth.Profile.<id>` for other
  profiles (attributes `origin`, `realm`, `username`; password as the secret;
  proxy origins use `proxy://host:port` so they cannot collide with a site).
  A remembered sign-in answers silently until the server rejects it; unchecking
  Remember forgets an older saved sign-in for that origin/realm. Private tabs
  never save, forget or auto-answer stored sign-ins. Passwords are never
  logged.
- **TLS client certificates** (`src/main.c`, `src/http_cert.c`,
  `src/http_cert_secrets.c`, WebKitGTK 2.54.5): researched in the local
  `/home/ajung/src/WebKit` sources and the installed headers. The public API
  does exist through the same `authenticate` signal:
  `WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_REQUESTED` with
  `webkit_credential_new_for_certificate(GTlsCertificate*, …)`, and
  `WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_PIN_REQUESTED` with
  `webkit_credential_new_for_certificate_pin()` plus
  `webkit_authentication_request_get_certificate_pin_flags()`. On the network
  side WebKitGTK passes the certificate to libsoup's
  `soup_message_set_tls_client_certificate()`. Search handles both schemes: a
  client-certificate challenge opens a **Choose Client Certificate** dialog
  that enumerates the remembered certificate choices from the system keyring
  (label and site), with **Use Selected**, **Forget**, **Choose File…** (PEM
  certificate + key bundle or PKCS#12 `.p12`/`.pfx`, empty/unencrypted
  password) and **Remember this certificate** (disabled for private tabs).
  The chosen file is loaded with `g_tls_certificate_new_from_file()` or
  `g_tls_certificate_new_from_pkcs12()` and answered with a session
  `WebKitCredential`. File references and labels are stored per profile in the
  desktop keyring through libsecret, schema
  `app.searchbrowser.SearchLinux.HTTPCert` for Personal and
  `app.searchbrowser.SearchLinux.HTTPCert.Profile.<id>` for other profiles
  (attribute `site`; base64 single-line `path\nlabel` as the secret; private
  keys stay in the chosen file, never in the keyring or logs). A remembered
  choice answers silently until the server rejects it; unchecking Remember
  forgets the site's older choice. An invalid picked file, a missing/unreadable
  saved certificate or a rejected certificate shows an error in the dialog
  without crashing, and a missing keyring degrades to session-only choices.
  Private tabs never save, forget or auto-answer stored choices. A certificate
  PIN/passphrase challenge opens a masked prompt (session-only). WebKitGTK has
  no public API to enumerate OS keyring identities or filter by the server's
  accepted issuer list, so enumeration covers the remembered file choices
  instead. Unit tests: `test_http_cert.c`; mTLS UI test:
  `ui_http_client_cert_xvfb.sh`.
- **Friendly network errors, DNS retry and captive portal** (`src/neterror.c`):
  the WebKitWebView `load-failed` handler classifies DNS lookups
  (`G_RESOLVER_ERROR`, `G_IO_ERROR_HOST_NOT_FOUND`, WebKit `-1003`/`-1006`),
  connection failures/unreachable networks, timeouts and TLS errors, then
  renders a friendly in-tab page (escaped URI, detail, **Try Again** link) and
  a native top bar with **Retry**. DNS failures for ordinary HTTP(S) URLs with
  a dotted host are retried automatically after 1 s, 3 s and 8 s (not in
  private tabs; the page says "Trying again…" while retrying) and then settle
  on the gave-up page; navigating away or a successful load clears the state.
  On handled failures a captive-portal probe requests
  `http://captive.apple.com/hotspot-detect.html` (overridable with
  `SEARCH_CAPTIVE_PROBE_URL` for tests; `SEARCH_DISABLE_CAPTIVE_PORTAL=1`
  disables it). A redirect, non-200 answer or body other than Apple's
  "Success" means a sign-in network: the page becomes **Wi-Fi sign-in
  required**, the bar offers **Open Login Page**, **Retry** and dismiss, and
  the resolved redirect target is opened in a new tab. Unlike the Mac app,
  detection is always on and there is no Settings toggle; it only probes after
  a load failure, not on a timer or network-change monitor.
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
| `Ctrl+W` / `Ctrl+Shift+W` | Close the focused pane/tab / close window (a split collapses when fewer than two panes remain) |
| `Ctrl+L` | Edit the address (Enter goes, Esc closes the field) |
| `Ctrl+O` | Open a local file in a new tab |
| `Ctrl+R` / `Ctrl+Alt+R` / `Ctrl+Shift+R` | Reload / reload from origin / reader mode |
| `Ctrl+Shift+O` | Page Outline panel (headings, click to jump) |
| `Ctrl+Shift+A` | AutoScroll on/off (middle-click on the page toggles too) |
| `Ctrl+[` / `Ctrl+]` | Back / forward (`Alt+←` / `Alt+→` stay as aliases) |
| `Ctrl+Shift+[` / `Ctrl+Shift+]` | Previous / next tab |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / previous tab (cycles; `Ctrl+K` opens the filterable switcher) |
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
| `Ctrl+Shift+M` | Show or hide the bookmarks bar |
| `Ctrl+Shift+H` | Hide an element on this site for good (click it, Esc cancels) |
| `Ctrl+Shift+U` | Hidden on This Site… — list what is hidden here, Show Again |
| `Ctrl+Shift+I` | Web Inspector (toggle) |
| `Ctrl+Shift+J` | JavaScript Console (opens the inspector) |
| `Ctrl+Alt+C` | Inspect Element (opens the inspector) |
| `Ctrl+Alt+Shift+I` | Developer Mode for this site |
| `Ctrl+S` / `Ctrl+Shift+S` | Hide the sidebar / show the sidebar |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | Zoom in / out / reset (also `Ctrl` + mouse wheel) |
| `Ctrl+Alt+N` | Split / add the active tab to a split view |
| `Ctrl+Alt+Shift+N` | Separate Split Tabs (dissolve the split view) |
| `Ctrl+P` | Print |
| `Ctrl+Shift+P` | Take Screenshot (PNG in Downloads, listed in the Screenshots section of the downloads panel) |
| `F10` / `Alt` | Open the main menu |
| `F11` | Full screen (Esc leaves when in full screen) |
| `Ctrl+Shift+P` | Float Video (Picture in Picture) |
| `Ctrl+,` | Settings |
| `Ctrl+Q` | Quit |

The Edit entries (`Ctrl+Z/X/C/V/A`, `Ctrl+Shift+Z`, `Ctrl+Alt+Shift+V` for
paste-and-match-style) stand aside while the caret is in a text field, as in
the Mac app. The Mac's `⇧⌘P` (float video) is `Ctrl+Shift+P` here. `⌘D`
duplicate-tab has no Linux equivalent key — Duplicate Tab is `Ctrl+Shift+D`
because `Ctrl+D` bookmarks the page; the password manager is in Settings ›
Passwords.

## App integration on Linux

The Mac app registers itself as the default browser, shares via iCloud and
Handoff, shows notifications and integrates with Apple services. On Linux the
freedesktop/XDG stack and GTK's `GApplication`/`GNotification` provide the
mappings below; Apple-only services are documented as unavailable rather than
silently missing. The consolidated status, Linux alternatives and portable
sub-points checked are in [`../docs/macos-services.md`](../docs/macos-services.md).

### Default browser and `.desktop` entry

`linux/search.desktop` is the application entry shipped in the release
tarball; the installed copy is named `app.searchbrowser.SearchLinux.desktop`
(the same id as the `GtkApplication`). It declares `x-scheme-handler/http`,
`x-scheme-handler/https`, `text/html`, plus `x-scheme-handler/about` and
`x-scheme-handler/unknown` (the generic `xdg-settings` default-browser path
also sets those two and checks `text/html` and `https`). `Exec` is written as
an absolute path to the `search` launcher beside the binary, quoted per the
desktop-entry spec.

Two front ends use the same implementation (`src/desktop.c`):

- **CLI / helper**: `make -C linux install-desktop`, or in an unpacked release
  tarball `./install-desktop.sh`. It writes
  `~/.local/share/applications/app.searchbrowser.SearchLinux.desktop`
  (`$XDG_DATA_HOME` honoured), refreshes the desktop database when
  `update-desktop-database` exists, registers the MIME types with
  `xdg-mime default app.searchbrowser.SearchLinux.desktop …`, and sets
  `xdg-settings set default-web-browser app.searchbrowser.SearchLinux.desktop`.
  `./install-desktop.sh --no-default` installs the entry without changing the
  default; `./install-desktop.sh --status` prints the state; the binary also
  accepts `--install-desktop`, `--set-default-browser`, `--desktop-status`
  and `--print-desktop` before GTK starts, so it works without a display.
- **Settings › Integration**: **Install Desktop Entry** writes the entry;
  **Make Default Browser** installs it and registers it for http, https and
  text/html. The status box reports the current default, whether Search is
  the default (`xdg-settings check default-web-browser
  app.searchbrowser.SearchLinux.desktop`, or matching `xdg-mime query default`
  for http and https) and the current mailto handler. The page also has
  **Handle mailto: links** and **Webmail URL** (see “Mail (`mailto:`) links and
  the webmail handler” below). The page sits behind Settings' live search when
  you type “default browser” or “mailto”.

Manual equivalent:

```sh
cp linux/search.desktop ~/.local/share/applications/app.searchbrowser.SearchLinux.desktop
# edit Exec= to the absolute path of ./search if necessary
xdg-mime default app.searchbrowser.SearchLinux.desktop \
  x-scheme-handler/http x-scheme-handler/https text/html
xdg-settings set default-web-browser app.searchbrowser.SearchLinux.desktop
xdg-settings check default-web-browser app.searchbrowser.SearchLinux.desktop   # yes / no
```

`xdg-settings` is desktop-environment aware (GNOME/KDE/…); on a generic
desktop it falls back to `xdg-mime` and `mimeapps.list`. The `.desktop` file is
included in the release tarball together with `install-desktop.sh`.

### Mail (`mailto:`) links and the webmail handler

Search can handle `mailto:` links, but the handler is **opt-in and off by
default** so installing the desktop entry never hijacks the desktop's e-mail
client. The controls live at the bottom of **Settings › Integration**:

- **Handle mailto: links** (`mailto-handler=true|false` in `settings.ini`,
  off by default) registers Search for `x-scheme-handler/mailto`: switching it
  on rewrites the installed `app.searchbrowser.SearchLinux.desktop` with
  `x-scheme-handler/mailto` in `MimeType` and runs
  `xdg-mime default app.searchbrowser.SearchLinux.desktop x-scheme-handler/mailto`.
  Switching it off rewrites the entry without the MIME type and removes our
  entry from the user's `mimeapps.list` (`Default Applications` and
  `Added Associations`) so the previous desktop handler applies again. If
  registration fails, the switch reverts and the status box shows the error.
- **Webmail URL** (`webmail-url=<template>` in `settings.ini`, default empty)
  is the compose URL template. Presets for **Gmail**, **Outlook** and
  **Fastmail** are in the dropdown; **Custom URL…** edits the entry directly;
  **External mail app (xdg-email)** leaves it empty. Placeholders are `{to}`,
  `{cc}`, `{bcc}`, `{subject}` and `{body}`; values are percent-encoded when
  substituted.
  Defaults: Gmail `https://mail.google.com/mail/?view=cm&fs=1&to={to}&su={subject}&body={body}`,
  Outlook `https://outlook.live.com/mail/0/deeplink/compose?to={to}&subject={subject}&body={body}`,
  Fastmail `https://www.fastmail.com/mail/action/compose/?to={to}&subject={subject}&body={body}`.

**Validation** (`src/desktop.c`, unit tested in `tests/test_desktop.c`):

- A template must start with `http://` or `https://`, have a host, contain no
  spaces/control characters and no user name (`@` in the authority), contain
  `{to}`, and use only the five known `{…}` placeholders (unknown, unclosed or
  unmatched braces are rejected). The page shows the validation error live
  under the entry, and the switch refuses to turn on while the template is
  invalid.
- A `mailto:` URI is parsed per RFC 6068 (percent-decoding, comma-separated
  addresses, `to`/`cc`/`bcc`/`subject`/`body` header fields, unknown header
  fields ignored). Every address is validated (`local@domain`, no
  spaces/control characters or `<>",?,&#` and must not start with `-`), invalid
  percent escapes, NUL and control characters in addresses or subject are
  rejected (header-injection guard); line breaks in the body are allowed.

**Handling**: when the handler is on, clicking a `mailto:` link in a page and a
`mailto:` URI handed over on the command line or from another application
(via the single-instance forwarding) are both handled. A valid webmail
template opens the resulting compose URL as a tab (a private source tab opens
a private tab); with an empty template, or when the template fails
validation, Search runs `xdg-email <mailto-uri>` for the desktop mail app (the
URI is validated first, so an invalid template such as `javascript:` can never
become a page URL). With the handler off, `mailto:` links in pages are left
to the desktop's own handler as before; the reader and Markdown views keep
them as normal links. `tests/ui_mailto_xvfb.sh` (display `:206`) covers the
Settings rows, the validation error, the `.desktop`/`xdg-mime` registration and
removal, in-page and command-line `mailto:` handling against a local compose
server, and the `xdg-email` fallback for empty and invalid templates.

### Desktop notifications

Finished downloads send a `GNotification` through the `GtkApplication`
(“Download complete”, body naming the file and folder, `folder-download`
icon). Settings › Integration has a **Download notifications** switch
(`download-notifications=true|false` in `settings.ini`, on by default). A
missing session bus or notification daemon is ignored. There is no
“update available” notification: update availability does not send a desktop
notification (only finished downloads do); Settings › Updates and the in-app
banner show it. Web pages requesting notification permission still go through
the per-site permission prompt in `src/sites.c`; that is separate from our own
`GNotification` messages.

### Single instance

The application uses the `GtkApplication` id
`app.searchbrowser.SearchLinux` with `G_APPLICATION_HANDLES_COMMAND_LINE`
instead of `G_APPLICATION_NON_UNIQUE`. The first process owns the id on the
session bus; a later `./search URL` (for example from a desktop link or
another application) is forwarded to the running process, opens the URL as a
new tab in the matching profile's window and exits with status 0. A second
`./search` with no arguments opens another window in the same process
(`Ctrl+N` does the same). Without a session bus the application still starts
standalone. This replaces the Mac's single-instance/default-browser handoff
for links opened by other apps.

### Folder sync / iCloud

**Out of scope, deliberately not implemented.** The Mac syncs through iCloud
(`CKShare`/`CKSyncEngine` zone, Apple Account, end-to-end encrypted; see
`SYNC.md`) and also has a “Sync Macs through a folder” mode. A Linux folder
sync would need a cross-platform on-disk protocol, merge rules for concurrent
edits and conflict resolution, which is a separate project and is not part of
this port. There is no hidden sync daemon and no automatic conflict
resolution. To move data today, use the existing explicit tools:

- Bookmarks: Export/Import Netscape HTML or a copy of `bookmarks.ini`
  (Bookmarks panel), see `src/bookmarks.c`.
- Settings and shortcuts: Export/Import Settings… on Settings › Advanced
  (`settings_transfer.c`).
- Spaces/layout: copy the profile's `session.ini` or use spaces export/import
  (`src/spaces_export.c`).
- Profiles live under `~/.config/search-linux/` and
  `~/.local/share/search-linux/`; copy those directories to migrate a profile
  manually.

See [`../docs/macos-services.md`](../docs/macos-services.md#icloud-sync) for
the consolidated iCloud/Handoff/Apple-services status and the portable
sub-points decision table.

### macOS-only services and their Linux status

These are documented as unavailable where they apply: Settings › Integration
shows a “macOS-only services” row (iCloud sync, Handoff, Messages verification
codes, Apple Passwords/Keychain shared groups, the App Store and the Mac
auto-updater), `search://about` repeats that status, and Settings › Passwords
(passkeys/verification codes) and Settings › Developer (scripting API) carry
the notes for their services. The consolidated reference with the portable
sub-points checked and the existing Linux alternatives is
[`../docs/macos-services.md`](../docs/macos-services.md):

| macOS service | Linux status / equivalent |
|---|---|
| iCloud sync (`ICloudSync.swift`, `Sync*.swift`) | Not available. Folder sync is out of scope; manual export/import as above (see [`../docs/macos-services.md`](../docs/macos-services.md#icloud-sync), [`../docs/import-export.md`](../docs/import-export.md)). |
| Handoff (`Handoff.swift`) | Not available; no freedesktop cross-device equivalent. Local link handover uses the `.desktop` entry, `xdg-mime`/`xdg-settings` and single-instance command-line forwarding; otherwise use bookmark/URL copy or send via another app (see [`../docs/macos-services.md`](../docs/macos-services.md#handoff)). |
| Messages verification codes | Not available (Messages is Apple-only). Linux equivalents: clipboard one-time-code suggestions (`src/password_tools.c`/`data/login.js`) and optional local TOTP authenticator codes in the system keyring (`src/otp.c`, `src/otp_secrets.c`); see [`../docs/otp-sources.md`](../docs/otp-sources.md) and [`../docs/macos-services.md`](../docs/macos-services.md#messages-verification-codes). |
| Apple Passwords / Keychain shared groups | Not available. Local logins, autofill addresses/cards and TOTP use the desktop keyring through libsecret (Secret Service); shared groups have no counterpart, and Chromium/Safari keychain extraction is macOS-only (use the CSV export, [`../docs/import-export.md`](../docs/import-export.md)). Passkeys (WebAuthn) are blocked on WebKitGTK: stable 2.54.5 is built with `ENABLE_WEB_AUTHN=OFF`, 2.55.x has no public GTK/GLib WebAuthn API yet and rejects requests (`NotSupportedError`); sign in with password, clipboard one-time code or local TOTP code — see [`../docs/webauthn-status.md`](../docs/webauthn-status.md) and [`../docs/macos-services.md`](../docs/macos-services.md#apple-passwords-and-keychain). |
| App Store, Sparkle/Office Commun auto-updater, notarization | Not available as on macOS, and not simulated. The Linux port has its own GitHub Releases update policy (stable/beta channel, exact target version), Ed25519-signed SHA-256 checksum verification against a built-in release key, verified user-local installation and Relaunch — see [`../docs/linux-updates.md`](../docs/linux-updates.md) and [`../docs/macos-services.md`](../docs/macos-services.md#app-store-and-notarized-updates). |
| Safari extensions / Share extension | WebKitGTK has no Safari extension model and there is no share sheet; not simulated. Use the port's unpacked/CRX extension loader and the system file manager / page actions — see [`../docs/macos-services.md`](../docs/macos-services.md#safari-app-extensions-and-share-extension). |
| System Settings Automation / AppleScript (`Scripting.swift`) | AppleScript is not available and not simulated; the same read-only model (windows, non-private tabs, profiles, switching the profile in front) is a JSON Unix-socket API (`Script/script.sock`, opt-in Settings › Developer › Scripting API) with the `linux/search-script` CLI — see [`../docs/ai-agent-scripting.md`](../docs/ai-agent-scripting.md) and [`../docs/macos-services.md`](../docs/macos-services.md#applescript-automation). Settings are edited in Settings › General…Advanced (`settings.ini`); CLI helper options cover desktop install/status. |
| HotKey / status-bar menu extra | GTK window menu, shortcuts (`src/shortcuts.c`) and Settings replace global hotkeys/status item. |
| Default browser / open links from other apps | Implemented with the `.desktop` entry, `xdg-mime`/`xdg-settings`, and single-instance command-line forwarding (above). |
| Mail web links (`mailto:`) | Implemented: opt-in handler (off by default) in Settings › Integration; adds `x-scheme-handler/mailto` to the `.desktop` entry and `xdg-mime default` while enabled, translates `mailto:` URIs to a validated webmail compose URL template (Gmail/Outlook/Fastmail/custom) or falls back to `xdg-email` (above). |

## Building

```sh
cd linux
./setup-dev.sh     # once: unpack GTK 4 + WebKitGTK + libsecret headers into .sysroot
make               # ./search.bin, started by ./search
  make test          # address, omnibox, history, at-rest encryption (AES-256-GCM, sealed settings/bookmarks), secure input state machine, settings/settings index/transfer, bookmarks, session, tab sleep, profiles, spaces export, migration/import/export parsers, password tools/autofill/login hardening, HTTP auth/net errors, downloads, filter/adblock/suggest/translate/ai/privacy, updater, markdown, text, archive and document logic, desktop entry (AI also against tests/mock_ai.py and search-mcp)
  ./tests/ui_security_xvfb.sh    # optional Xvfb UI test (display :54): Settings › Security status, at-rest toggle, sealed settings/bookmarks/history/session, restart decrypt, unseal, keyring/fallback, 0600 permissions
  ./tests/ui_secureinput_xvfb.sh # optional Xvfb UI test (display :97): X11 keyboard grab on password focus, release on blur/tab switch/Settings
  make install-desktop # install the .desktop entry and set Search as default browser
  ./tests/ui_omnibox_xvfb.sh      # optional Xvfb UI test (display :69): keywords, commands, e-mail typo, Clean Link, IDN
  ./tests/ui_updater_xvfb.sh      # optional Xvfb UI test (mock Releases API, update policy, signed download/verify, Install Update, Settings › Updates, relaunch, display :57)
  ./tests/ui_documents_xvfb.sh   # optional Xvfb UI test (Markdown/text/archive/remote/PDF, display :62)
./tests/ui_translate_xvfb.sh   # optional Xvfb UI test (mock endpoint, display :75)
./tests/ui_ai_xvfb.sh          # optional Xvfb UI test (AI panel + Settings › AI, mock endpoint, display :60)
./tests/ui_site_panel_xvfb.sh  # website side panel with extension page scripts (display :82)
./tests/ui_sidebar_xvfb.sh     # sidebar/tabs layout UI test (display :66)
./tests/ui_many_pins_xvfb.sh   # session restore with 1500 pins/300 folders stays responsive (display :245)
./tests/ui_themes_xvfb.sh      # optional Xvfb UI test (new-tab backgrounds/darken, display :65)
./tests/ui_goto_selection_xvfb.sh # Go to selected address in the page right-click menu (display :76)
./tests/ui_pip_xvfb.sh         # Picture-in-Picture, MPRIS and video fullscreen UI test (display :61)
./tests/ui_import_export_xvfb.sh # welcome + unified Import UI test (display :58)
./tests/ui_polish_xvfb.sh      # optional Xvfb UI test (fullscreen, screenshot, pointer lock, settings, display :56)
./tests/ui_downloads_xvfb.sh   # screenshots list in the Downloads panel (empty state, folder watcher while closed/open, open/show/remove, display :137)
./tests/ui_http_auth_xvfb.sh   # HTTP/proxy auth, keyring, captive portal, DNS retry (display :55)
./tests/ui_http_client_cert_xvfb.sh # persistent client cert choice/enumeration, mTLS (display :202)
./tests/ui_integration_xvfb.sh # optional Xvfb UI test (Settings › Integration, single instance, notification, display :53)
./tests/ui_mailto_xvfb.sh      # optional Xvfb UI test (mailto/webmail handler, validation, xdg-email fallback, display :206)
./search           # start it
```

Tests: `make -C linux test` runs the headless unit suite; `make -C linux test-all` adds the Xvfb UI scenarios.
`python3 tests/check_test_parity.py` validates the Mac-to-Linux parity ledger
(`tests/TEST_PARITY.tsv`), `python3 tests/prioritize_parity.py --write`
regenerates the deterministic pending-backlog report (`tests/TEST_PRIORITIES.md`),
and `python3 tests/test_overview.py --write` refreshes `tests/TEST_OVERVIEW.md`
and the README test badges.

`tests/ui_passwords_test.sh` is an end-to-end check of Settings › Passwords
(add, reveal, copy, search, edit, CSV import/errors, delete) against an
isolated keyring under Xvfb `:80`, driven with `xdotool` (the task setup has
it in `/tmp/xdo`; `EVIDENCE_DIR=…` copies screenshots and the app log).

`tests/ui_autofill_xvfb.sh` is the end-to-end check for Settings › Autofill and
form filling against `tests/autofill_test_page.html`, an isolated keyring and
Xvfb `:70` (overridable with `SEARCH_AF_UI_DISPLAY`): add/edit/delete address
and card, masked card list, keyring contents via `secret-tool`, click-only
address and card fills, and no full card number in the log or app log.

`tests/ui_security_xvfb.sh` is the end-to-end check for Settings › Security
under `Xvfb :54`: it starts with loose 0644 legacy plain history/session and
bookmarks files, verifies start-up hardening to 0700 dirs/0600 files, opens
Settings through the live search, toggles **Encrypt browser data at rest**
against an isolated gnome-keyring (accepting the blank create-keyring prompt),
checks the status card (at-rest, key storage, secure input), verifies
`SRCHATR1` sealed settings/bookmarks/history/session with no plaintext
leftovers, checks keyring storage (or 0600 32-byte key file fallback),
restarts to verify settings decrypt (status shows On), history still displays
in `search://history` and the sealed bookmark shows on `search://bookmarks`,
then switches encryption off again and verifies every file is plain text with
mode 0600.

`tests/ui_secureinput_xvfb.sh` runs under `Xvfb :97` against
`tests/secure_input_test_page.html`: the app logs the X11 keyboard-grab
backend, focusing the password field logs `secure input active (X11 keyboard
grab)` once and typed text still reaches the field (shown as dots), focusing
a plain field or switching tabs (`Ctrl+T`) releases it, and opening Settings
(modal window takes focus) releases a held grab too.

`tests/ui_settings_xvfb.sh` checks the Settings window under `Xvfb :64`: the
sidebar pages, live search across pages, the Advanced page, and Reset to
Defaults through its confirmation dialog, verifying the resulting
`settings.ini` and `shortcuts.ini`.

`tests/ui_integration_xvfb.sh` runs under `Xvfb :53`
(`SEARCH_INTEGRATION_UI_DISPLAY` overrides) in an isolated session bus and
data/config directories: it opens Settings › Integration, installs the
`.desktop` entry (validated with `desktop-file-validate`), clicks **Make
Default Browser** and checks `xdg-settings check default-web-browser` plus
`xdg-mime query default` for http, https and text/html; then it launches a
second `./search URL` to verify single-instance forwarding (one process, URL
opens as a tab) and triggers a local attachment download while monitoring
`org.freedesktop.Notifications` on D-Bus for the **Download complete**
`GNotification`. `EVIDENCE_DIR=…` copies screenshots, app log and D-Bus log.

`tests/ui_mailto_xvfb.sh` runs under `Xvfb :206`
(`SEARCH_MAILTO_UI_DISPLAY` overrides) in an isolated session bus, config
and data directories with a local compose server and a fake `xdg-email` in
`PATH`: it opens Settings › Integration through the live search, checks the
**Handle mailto: links** and **Webmail URL** rows, switches the handler on and
verifies the `.desktop` `MimeType` line and `xdg-mime default
x-scheme-handler/mailto`, clicks a `mailto:` link in a page and runs
`./search mailto:…` (both must open the percent-encoded compose URL as a tab),
switches the handler off again (entry loses the MIME type, our `mimeapps.list`
entry is removed, no `xdg-email` call), then starts fresh runs with an empty
Webmail URL and with a `javascript:` template to verify the `xdg-email`
fallback, that no invalid template becomes a page URL, and that the Settings
page shows the validation error. `EVIDENCE_DIR=…` copies screenshots and logs.

`tests/ui_documents_xvfb.sh` checks the document views under Xvfb `:62`
(`UI_DISPLAY=:63` overrides): local Markdown preview/edit/`Ctrl+S` save,
UTF-8 and UTF-16 text files with their encoding label, ZIP and TAR listing and
**Extract All**, remote Markdown fetch and **Reload** against a local HTTP
server (asserting exactly one request per load), and PDF rendering through
WebKit's built-in viewer, driven with `/tmp/xdo/usr/bin/xdotool` and checked
with screenshots/tesseract plus the extracted files.

`tests/ui_translate_xvfb.sh` starts a local mock HTTP endpoint and a local
test page under `Xvfb :75` (`UI_DISPLAY=:76` overrides), drives the page
context menu with `/tmp/xdo/usr/bin/xdotool` and checks the translated page,
status bar, **Show Original** and the failure message; it never uses the
external network. tesseract, ImageMagick and python3 are used for the
checks.

`tests/ui_goto_selection_xvfb.sh` starts a local HTTP server and runs under
`Xvfb :76` (`UI_DISPLAY` overrides): it selects text on the page, opens the
right-click menu and checks the item list logged with `SEARCH_TESTING=1` and
the visible screenshot: **Go to …** first for an address or one address among
words, none for plain words, two addresses or `go-to-selection=false`, after
**Copy Clean Link** on a link, and choosing it opens a new tab in front at
the address. `tests/test_gotoselection.c` and `tests/test_selection_js.js`
cover the selection rules headless.

`tests/ui_pip_xvfb.sh` runs under `Xvfb :61` (`UI_DISPLAY` overrides) inside a
private `dbus-run-session` so `org.mpris.MediaPlayer2.search` can be queried.
It serves `tests/pip_test_page.html` and `tests/pip_test_audio.html` through
`tests/range_server.py` (WebKitGTK needs HTTP Range for video), clicks the page
to start playback, opens the float with `Ctrl+Shift+P`, and checks the X11
`_NET_WM_STATE_ABOVE` property, live frame colour and motion, OCR'd title and
buttons, Pause/Play, Mute/Unmute, the seek slider, MPRIS
PlaybackStatus/Metadata/Position/SetPosition/PlayPause, Back to Tab, Close,
HTML5 video fullscreen (sidebar hidden and restored with Escape) and the
audio-only float. Set `EVIDENCE_DIR=…` to keep the screenshots and app log.

`tests/ui_ai_xvfb.sh` runs on `Xvfb :60` (`UI_AI_DISPLAY` overrides) with
`tests/mock_ai.py`, a local HTTP page (`tests/ai_test_page.html?token=secret`)
and no external network: it checks Summarize Page, Ask About This Page and
Draft from Page in the side panel, that the mock endpoint saw the fenced
visible page text but not hidden/textarea text or URL query/fragment tokens,
and the Settings › AI page. Set `EVIDENCE_DIR=…` to keep screenshots and logs.
`tests/test_ai_http.py` and `tests/test_search_mcp.py` run the mock HTTP
endpoint under `make test` for the streaming client/parsers and the stdio MCP
server.

`tests/ui_site_panel_xvfb.sh` runs on `Xvfb :82` (`UI_SITE_PANEL_DISPLAY`
overrides) with a local HTTP page and an unpacked MV3 extension whose content
script hides non-English paragraphs and drops a marker showing the computed
display of the German paragraph: it checks the marker in the tab, opens
**Open Current Page in Side Panel** with `Ctrl+Shift+E`, checks the marker,
the page title and that the German paragraph stays hidden in the panel crop,
and checks that the same site again closes the panel. Set `EVIDENCE_DIR=…` to
keep the screenshots and app log.

`tests/ui_updater_xvfb.sh` runs under `Xvfb :57` (`SEARCH_UPDATER_UI_DISPLAY`
overrides) against a local mock GitHub Releases API with a throw-away Ed25519
signing key (`SEARCH_UPDATE_PUBKEY`, only with `SEARCH_TESTING=1`): the About
page shows Version 0.02.0, the startup check reads the release list (stable
channel skips the beta entry) and shows the update banner, **Download Tarball**
saves and verifies the signed x86_64 tarball in Downloads, **Install Update**
unpacks it into the user install folder (`current`/`bin` symlinks),
**Release Notes** opens the release page in a tab, Settings › Updates shows
channel, target version, signature policy, toggle/interval/Check Now and the
verification status, Check Now requests the release list again, turning the
toggle off persists `check-for-updates=false`, and **Relaunch** replaces the
process through the installed launcher. Set `EVIDENCE_DIR=…` to keep the
screenshots, app log and tarball.

`tests/ui_sidebar_xvfb.sh` runs under `Xvfb :66` (`UI_DISPLAY` overrides) with
local test pages (one with an `<audio>` element) and checks the sidebar
layout's buttons and **What's playing** panel, its Mute control, folding to
the icons-only strip and persistence across a restart, hiding the Bookmarks
button in Settings › Sidebar & Tabs, switching to tabs across the top and its
persistence, and clicking a tab in the horizontal top strip. Set
`EVIDENCE_DIR=…` to keep the screenshots and app log.

`tests/ui_import_export_xvfb.sh` runs under Xvfb `:58` (`UI_DISPLAY`
overrides) with `/tmp/xdo/usr/bin/xdotool`: it checks that a fresh profile
shows the Welcome panel with the import shortcuts and bundled What's New notes
(OCR), opens the Import dialog from the welcome shortcut, imports the fixture
files for Netscape HTML, Chrome Bookmarks JSON, history JSON and Chrome
History SQLite through the same dialog, verifies the resulting `bookmarks.ini`
and `history.jsonl`, closes the dialog, and restarts to verify that Welcome does
not appear a second time and `welcomed=true` was saved.

`tests/ui_http_auth_xvfb.sh` is the end-to-end check for HTTP auth, proxy
auth, remembered sign-ins, captive portal and DNS retry. It starts three
local test servers (`tests/http_auth_test_server.py`: a 401 Basic endpoint, a
407 Proxy endpoint and a redirecting portal endpoint), an isolated keyring and
`Xvfb :55` (`SEARCH_HTTP_UI_DISPLAY` overrides), drives the dialogs with
`/tmp/xdo/usr/bin/xdotool` and checks screenshots/OCR, `app.log` events, the
keyring via `secret-tool`, silent re-authentication after a restart, the
portal banner/login page, automatic DNS retries and the native Retry button.
`SEARCH_HTTP_UI_KEEP=1` keeps the temporary profile and logs;
`EVIDENCE_DIR=…` copies screenshots and logs.

`tests/ui_http_client_cert_xvfb.sh` is the end-to-end check for persistent
client-certificate choices under Xvfb `:202` (`SEARCH_CERT_UI_DISPLAY`
overrides), driven with `xdotool`, an isolated keyring and two local mTLS
servers (`tests/http_client_cert_test_server.py`) that require a client
certificate signed by a throw-away CA. It checks the picker dialog and error
handling for an invalid file, choosing a PEM bundle with Remember, keyring
storage via `secret-tool`, silent mTLS authentication after a restart,
enumeration/use of the stored certificate on a second site, and the error plus
fallback picker when the saved certificate file disappears.
`SEARCH_CERT_UI_KEEP=1` keeps the temporary profile and logs;
`EVIDENCE_DIR=…` copies screenshots and logs.

`tests/ui_themes_xvfb.sh` runs on `Xvfb :65` (`UI_DISPLAY` overrides), checks
the blank new tab's Ocean gradient, opens Settings › Appearance, clicks a
colour swatch and the Dunes mural preset, picks a local PNG through the file
chooser (verifying the copy in `~/.config/search-linux/backgrounds/` and the
saved path), toggles **Darken pages that stay light**, restarts to check the
cached image background, and compares a light test page with the darken
setting on and off. `UI_SHOT_DIR=…` copies the screenshots and
`KEEP_UI_WORK=1` keeps the temporary profile and app log.

`tests/ui_polish_xvfb.sh` runs on `Xvfb :56` with `xfwm4 --compositor=on` as
window manager (so full screen and the ARGB glass surface behave like a
desktop), driven with `/tmp/xdo/usr/bin/xdotool`, ImageMagick and tesseract.
It checks the 32-bit composited window, Ctrl+Shift+P writing a valid PNG to
Downloads and listing it in the downloads panel, F11 full screen hiding the
sidebar and Esc restoring it and the 1200×800 window, pointer lock granted on
a page click and released by Esc, and Settings search finding **Reduce
motion**, **Scrollbars** and **Translucent glass surfaces**. Set
`EVIDENCE_DIR=…`, `SEARCH_POLISH_UI_KEEP=1` or `SEARCH_POLISH_UI_DISPLAY`
to keep evidence, keep the profile or change the display.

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
| `src/updater.c` | Update policy and checks against the GitHub release list (`zopyx/Search`, `linux-v*`): channel stable/beta + target version selection, asset/signature selection, semver compare, Ed25519 (nettle) verification of the signed SHA-256 checksum, async libsoup check and verified tarball download, verified user-local installation (safe TAR extraction, atomic `current` switch) |
| `install-update.sh` | CLI wrapper for `./search --verify-update` / `--install-update` on a release tarball, checksum and signature |
| `src/main.c` | Window, column, spaces, pins, tabs, field, find, panels, switcher, downloads, ad blocking, settings, session, update banner/scheduler/relaunch, menu wiring |
| `src/translate.c` | Page translation logic: languages, chunking, Google gtx response parser, JSON quoting, cache |
| `src/ai.c` | AI page preparation, fenced prompt construction, OpenAI request/response/SSE JSON, key redaction, libsoup3 streaming client |
| `src/ai_secrets.c` | AI endpoint API keys in the system keyring (libsecret), separate from passwords |
| `data/ai-page.js` | Visible page text/link extraction for the AI panel (isolated script world) |
| `search-mcp` | Local stdio MCP server exposing AI tools (`ai_status`, `ai_ask`, `ai_summarize`, `ai_draft`) |
| `src/markdown.c` | Safe Markdown subset → HTML renderer and URL scheme filter |
| `src/archive.c` | ZIP/TAR(.gz) listing and safe extraction (ZIP64, ZipCrypto/WinZip AES passwords, path safety, CRC, symlink refusal) |
| `src/textfile.c` | Local text decoding and encoding detection / binary sniff |
| `src/docview.c` | HTML pages for Markdown preview/editor, text viewer, archive list, errors |
| `src/pip.c` | Picture-in-Picture helpers: media command JS (locale-safe numbers), RGBA frame decoding, snapshot crop/blank checks, host rules, MPRIS helpers |
| `data/pip.js` | Page-side active media detection with a cached DOM scan (rescans only on media/shadow-host mutations, found shadow roots observed, slow 2 s rescan for late shadow roots; issues #15, #25), `searchpip` state/frame bridge, play/pause/mute/seek, YouTube skip-ad and next/previous |
| `data/media.js` | Page-side "What's playing" watcher with a cached DOM scan (rescans only on media mutations, issue #18), `searchmedia` state bridge and media event hooks |
| `src/extensions.c` | Lightweight Chrome-style extension loader: manifest JSON parser, registry, match patterns, chrome shim, storage, CRX2/CRX3 containers, native-messaging framing/one-shot |
| `src/menu.c` | The main menu table: entries, keys, enable/tick rules, `GMenuModel` |
| `src/address.c` | Typed text → URL or search (`Address.swift`, `Engine.swift`), IDN hosts to punycode |
| `src/gotoselection.c` | Go to a selected address (`GoToSelection.swift`): address/prose selection detection, trimming, menu item title and search-item anchor |
| `data/selection.js` | Page right-click selection relay in an isolated script world (active field first, password fields give nothing, link selection rule) |
| `src/omnibox.c` | Keywords, fuzzy matching, e-mail typo correction, Clean Link, IDN display, address bar commands |
| `src/history.c` | History file, JSON-lines, suggestions, delete/clear, JSON/HTML export; optional AES-256-GCM sealing via `atrest.c` |
| `src/atrest.c` | AES-256-GCM at-rest encryption (Nettle), random keys, key file/base64 helpers, 0600/0700 permission hardening |
| `src/downloads.c` | Download rows: state, speed, duplicates, unique paths |
| `src/suggest.c` | Search-engine suggestions: endpoints, privacy filter, parsing, ranking, async libsoup client |
| `src/bookmarks.c` | Bookmarks key file, folders, ordering, sort, HTML/INI export; optional AES-256-GCM sealing via `atrest.c` |
| `src/settings.c` | Settings key file, defaults, export/import transfer, search engines (`Engine.swift`); scrollbar/motion/glass keys and page scrollbar CSS; optional AES-256-GCM sealing of `settings.ini` itself |
| `src/settings_index.c` | Settings page map, page descriptions and search index |
| `src/titles.c` | TidyTitles: title trimming, unread counters, noisy site suffixes, UTF-8 safe length limit |
| `src/i18n.c` | gettext-like `i18n_tr()` wrapper, language selection and a small English/German catalogue |
| `src/settings_transfer.c` | Export/import `settings.ini` + `shortcuts.ini` as one transfer file |
| `src/filters.c` | Custom filter list, Adblock-subset parser and WebKit rule compiler |
| `src/devmode.c` | Developer Mode per site: local-host rules, `devmode.ini` |
| `src/privacy.c` | Clear-browsing-data time ranges and history clearing |
| `src/shortcuts.c` | Shortcut table (defaults from the menu), combo parser, conflicts, `shortcuts.ini` |
| `src/privacy.c` | What a private tab keeps and what it leaves alone (persistence boundaries) |
| `src/session.c` | Session model: spaces, tabs, pins, pin folders, keep-awake flags, closed tabs, split pane widths, space colour/gradient, space id/proxy |
| `src/spaceproxy.c` | Per-space proxy settings: value parsing/canonical form (`direct`, `http://`, `socks5://`), route choice (browser-wide, direct, custom) and fail-closed fallback for an invalid stored value |
| `src/tabstate.c` | Tab sleep/keep-awake/unread state machine (idle minutes, loaded-tab limit, title-change counts) |
| `src/profiles.c` | Profile registry (`profiles.ini`), per-profile config/data paths and keyring namespace |
| `src/spaces_export.c` | Spaces JSON export/import (`search-spaces` version 1) and its parser |
| `src/hides.c` | Per-host hidden-element rules |
| `src/adblock.c` | Adblock Plus syntax parser → WebKit content-rule JSON, filter lists, per-site exceptions (`FilterRules.swift`, `Shield.swift`) |
| `src/importer.c` | Netscape bookmark HTML parser (links and folder hierarchy) |
| `src/migration.c` | Other-browser import: Chrome/Firefox bookmark JSON, Safari plist (XML and binary bplist00), history SQLite (Chrome/Firefox/Safari, runtime libsqlite3) and JSON (Search and Safari export), Chromium open tabs (SNSS session files), unpacked extension folder scan, detection and What's New notes parser |
| `data/whatsnew.txt` | Bundled release notes for the Welcome panel and Help › What's New |
| `src/sites.c` | Per-site permissions, tracker-blocking overrides and the Reach Servers switch (`sites.ini`) |
| `src/reach_local.c` | Reach Servers on This Computer rules: local target/host checks, `searchlocal://` URL rewrite and parse, token validation, CORS preflight decision, header filtering, same-server redirect check |
| `data/reach-local.js` | Page script for an enabled https site: rewrites `fetch`, `XMLHttpRequest` and `EventSource` calls to local http URLs into `searchlocal://` (top frame, page world, issue #28) |
| `tests/reach_local_test_server.py` | Local HTTPS page server + HTTP target server for the Reach Servers UI test (CORS, preflight, SSE, redirects, cookies) |
| `src/secrets.c` | Saved passwords, autofill and the at-rest vault key in the system keyring (libsecret) |
| `src/http_auth.c` | HTTP/proxy auth spaces, dialog decisions, Remember policy and in-memory test vault |
| `src/http_auth_secrets.c` | Remembered HTTP/proxy sign-ins in libsecret (`...SearchLinux.HTTPAuth`) |
| `src/http_cert.c` | Client-certificate site keys, label/payload validation, Remember policy and in-memory test vault |
| `src/http_cert_secrets.c` | Remembered client-certificate choices in libsecret (`...SearchLinux.HTTPCert`) |
| `src/neterror.c` | Load-error classification, DNS retry policy, captive portal probe interpretation and error page HTML |
| `src/atrest.c` | At-rest AES-256-GCM sealing (libnettle) for history/session/closed tabs/bookmarks/settings, vault key handling and 0600/0700 helpers |
| `src/secureinput.c` | Secure-input state machine (Mac SecureInput counterpart): password-field claims, active/visible window gating, leak drain, X11 grab hooks / Wayland compositor backend |
| `src/autofill.c` | Address/card models, validation, Luhn/brand/expiry, mask, JSON and store payloads |
| `src/autofill_secrets.c` | Addresses and payment cards in the system keyring (libsecret) |
| `src/password_tools.c` | Password generator, validation, search matching, CSV import parser, clipboard one-time-code extraction |
| `src/otp.c` | TOTP/HOTP (RFC 6238/4226), Base32, `otpauth://` URI parsing, per-site matching, store format |
| `src/otp_secrets.c` | Local TOTP secrets in the system keyring (libsecret, `...SearchLinux.TOTP`) |
| `data/login.js` | Login form and one-time-code field detection, filling; password-field hardening (`current-password`/form `off`, no logging); password focus/blur and page-hide secure-input reports |
| `data/autofill.js` | Address/contact/payment field detection and click-only form filling |
| `src/internal.c` | `search://` pages as HTML |
| `tests/http_auth_test_server.py` | Local 401 Basic, 407 Proxy and captive-portal test servers |
| `tests/http_client_cert_test_server.py` | Local mutual-TLS test server requiring a client certificate signed by the test CA |
| `src/desktop.c`, `src/desktop.h` | `.desktop` entry, Exec quoting, launcher path resolution, xdg-mime/xdg-settings registration and status |
| `search.desktop`, `install-desktop.sh` | Shipped desktop entry template and CLI installer wrapper (also `make install-desktop`) |
| `src/zoom.c` | Zoom levels remembered per site |
| `src/reading.c` | Find indicator state, page-outline line parser, scroll-message parser, reader option JS preambles |
| `data/hide-picker.js` | Element picker for "hide for good" |
| `data/peek.js` | Link peek badge under the configured modifier and Peek-at-a-link clicks |
| `data/style.css` | Colours and spacing (`Design.swift`) |
| `data/glass-blur.css` | Glass-mode overlay translucency and CSS `backdrop-filter: blur(20px)`; loaded only on GTK 4.22+ |
| `data/reader.js` | Reader mode extraction, sanitizer, options and live theme updates |
| `data/stickers.js` | Ten new-tab sticker packs (canvas paths, palette, seeded scatter) and `paintCanvas` |
| `data/outline.js` | Heading extraction and jump-to-heading for the Outline panel |
| `data/find.js` | Find match scroll-marker rail (amber matches, red current match) |
| `data/autoscroll.js` | Smooth AutoScroll loop and middle-click toggle |
| `data/scroll.js` | Per-tab scroll offset reporting, restore helper and `search-scrolling` marker for overlay scrollbars |
| `data/adblock-base.txt` | Built-in ABP filter list: ad/tracker hosts, cosmetic slots |
| `data/adblock-media.txt` | Built-in ABP list: YouTube and SoundCloud rules |
| `data/translate.js` | Page text/attribute collection, in-place apply and restore (isolated script world) |
| `data/ai-page.js` | Visible page text and links for the AI panel |
| `search-mcp` | Stdio MCP server for AI tools (stdlib Python) |
| `data/doc.js` | Document view controls: Edit/Preview toggle, Ctrl+S, Reload, Extract All |
| `data/trackers.json` | Earlier precompiled tracker list (kept for reference) |
  | `tests/` | Unit tests for the logic modules, including `test_omnibox.c` (keywords, e-mail typos, Clean Link, IDN, fuzzy, commands), `test_gotoselection.c`/`test_selection_js.js` (Go to selected address rules), `test_http_auth.c`, `test_neterror.c`, `test_desktop.c` (desktop entry text, Exec quoting, launcher path, write path, mailto/webmail template validation, mailto parsing, compose URL encoding, xdg-email fallback, xdg-mime registration and mimeapps removal), `test_titles.c`, `test_i18n.c`, `test_settings_index.c`, `test_settings_transfer.c`, `test_migration.c` and `tests/fixtures/` (browser bookmark/history/password fixture files), `test_reading.c`, `test_markdown.c`, `test_textfile.c`, `test_archive.c`, `test_docview.c`, `test_pip.c`/`test_pip_js.js` (PiP commands, frame/crop/blank helpers, page script), `test_media_js.js` (What's playing watcher: cached media scan and state), `test_spaceproxy.c` and `ui_space_proxy_xvfb.sh` (per-space proxy parsing/routing; Work/Home/Direct routes, invalid address refused, unreachable proxy fails closed; display `:246`), a local mock HTTP suggest endpoint (`test_suggest.c`), mock HTTP update checks/downloads (`test_updater.c`), mock endpoint and Xvfb UI tests for translation and omnibox (`ui_omnibox_xvfb.sh`, display `:69`), `test_autofill.c`/`test_autofill_js.js`, `ui_pip_xvfb.sh` (float video/audio, MPRIS, video fullscreen, display `:61`), `ui_updater_xvfb.sh` (updates, display `:57`), `ui_sidebar_xvfb.sh` (sidebar/tabs layouts, icons-only, media panel, display `:66`), `ui_themes_xvfb.sh` (new-tab backgrounds and page darkening, display `:65`), `ui_settings_xvfb.sh` (multipage settings, live search, reset, display `:64`), `ui_reader_xvfb.sh` (reader options, outline, find markers, wheel zoom, AutoScroll, scroll memory, display `:63`), `ui_documents_xvfb.sh` (Markdown/text/archive/remote/PDF, display `:62`), `ui_import_export_xvfb.sh` (Welcome + Import dialog, display `:58`), `ui_polish_xvfb.sh` (fullscreen, screenshot, pointer lock, motion/scrollbar/glass settings; display `:56`, xfwm4 compositor), `test_screenshots.c` and `ui_downloads_xvfb.sh` (screenshots list in Downloads: naming/desktop-folder rules, newest-first listing, open/show/remove, empty state, desktop folder watcher updating the sidebar button while the panel is closed and the open panel live; display `:137`), `ui_http_auth_xvfb.sh` (HTTP/proxy auth, keyring, captive portal, DNS retry, display `:55`), `ui_window_geometry_xvfb.sh` (per-window/per-profile geometry save, restore and clamp, display `:203`), `ui_http_client_cert_xvfb.sh` (persistent client certificate picker, keyring remember/enumeration, mTLS restart, display `:202`), `ui_integration_xvfb.sh` (Settings › Integration, .desktop, single instance, download notification, display `:53`), `ui_mailto_xvfb.sh` (mailto/webmail handler, template validation, xdg-mime registration/removal, xdg-email fallback, display `:206`), `ui_accessibility_xvfb.sh` (Settings › Accessibility, TidyTitles and keyboard focus, display `:52`), `ui_a11y_tidy_xvfb.sh` (TidyTitles rules, own-title offers/search, private tabs untouched, display `:207`), plus `ui_passwords_test.sh`, `ui_autofill_xvfb.sh` and `ui_windows_profiles_xvfb.sh` (Xvfb, display `:67`), `test_extensions.c` and `ui_extensions_xvfb.sh` (unpacked MV3 extension, popup, content script, chrome shim, display `:59`) |

## Hung pages and stuck web processes (issue #17)

Issue #17 ("Spinning wheel of death", migrated from
driceroland/Search#2418) is a general report of Search freezing and spinning
like Arc's beachball; the reporter had no sample or reproduction. On Linux the
port's own blocking cases are covered separately: restoring a session with
many pins used to rebuild every folder per pin and is fixed by the one-pass
restore above (`ui_many_pins_xvfb.sh`); page scripts no longer rescan large
DOMs on timers (issues #15, #18, #19). The page-process side was still missing
and reproduced with the real app under Xvfb (WebKitGTK 2.54.5, local HTTP
page whose script enters `for(;;)` 600 ms after load):

- **Reload on a hung page.** Before the fix `Ctrl+R` (menu/menu-bar Reload
  all call `doc_reload_tab`) sent the reload to the blocked web process: the
  window title stayed `spin`, the same `WebKitWebProcess` stayed at ~80–95 %
  CPU and nothing loaded. Now Reload pings the page with `1` and waits up to
  3 s (WebKit's own unresponsive threshold). An answering page replies in
  milliseconds and reloads in its own process; a page that does not answer
  has its process ended with `webkit_web_view_terminate_web_process()` and the
  address is loaded again in a new process. Measured: old PID ended and new
  PID served `Reloaded OK` within ~4 s; reloading the answering page kept the
  same PID.
- **Closing or sleeping a spinning tab.** Before the fix `Ctrl+W` destroyed
  the view while its process had no tab left, yet the process kept spinning
  at ~96 % CPU (still alive 24 s later and after the browser exited, until
  killed by hand). Now `close_tab`, tab sleep and view rebinding hand the
  detached view to a watcher that keeps it for 10 s (macOS `Stuck.wait`),
  then evaluates a trivial script with a 1 s answer limit. If the page
  answers, the view is released as usual and WebKit's cache is untouched; if
  it does not (or WebKit already marks it unresponsive), the process is
  terminated and the view is dropped. Measured: closing the spinning tab
  ended its PID after ~11 s, the app stayed up on a fresh blank tab; closing
  an idle tab left its cached process alive after 12 s; a busy page in 45 ms
  turns left open kept its process and answered.
- **Platform notes.** macOS's spinning cursor/beachball is AppKit's
  unresponsive-main-thread indicator; WebKitGTK runs page content in a
  separate `WebKitWebProcess`, so a page script looping in a tab does not
  freeze the window's UI. A UI-process freeze still comes from port code (the
  pin-restore case above), not from this page-process path. WebKitGTK 6.0
  exposes no public view-to-process PID or CPU API (see "Memory and CPU"), so
  the watcher uses the held `WebKitWebView` as the handle and
  `webkit_web_view_terminate_web_process()` to end it. Crash-loop recovery
  with WebKit's termination reasons (macOS `CrashLoopTests`) is still not
  ported; `Tests/stuck_process.py`'s extension page/background shared-process
  case is not separately exercised because WebKitGTK gives extension pages
  and their background their own processes. Test: `ui_hung_page_xvfb.sh`.

## Memory and CPU

Measured on the real app under Xvfb with WebKitGTK 2.54.5 for issue #18
(local probe pages; memory is `VmRSS` of the `WebKitWebProcess` read from
`/proc`):

- **One web process per tab.** WebKitGTK starts a separate `WebKitWebProcess`
  for every `WebKitWebView` (inside `bwrap` and an `xdg-dbus-proxy` when the
  sandbox is on). A blank page costs about 170–200 MB RSS, a page with 300,000
  elements about 1.0–1.05 GB. This is the engine's cost for the page and
  matches the upstream report of a 1.7 GB heavy tab; the WebKitGTK defaults
  already include its memory pressure handler (3 GB base threshold, 30 s
  polling, conservative/strict/kill levels reported by the UI process'
  `MemoryPressureMonitor`).
- **Idle CPU.** A static page with 300,000 elements needs about 0.05 % CPU in
  a bare WebKitGTK window. With the port's injected scripts it was 1.25 %:
  the "What's playing" watcher ran `document.querySelectorAll('audio,video')`
  every second in every tab. `data/media.js` now caches the media elements and
  rescans only after a `MutationObserver` saw media added or removed (like
  `data/pip.js`, issue #15); the same page then costs 0.35 % CPU
  (`tests/test_media_js.js` counts the scans). Pages with open shadow roots
  were the remaining case: `data/pip.js` treated any shadow root as a reason to
  rescan the whole document (`querySelectorAll('*')` plus the recursive shadow
  walk) every 250 ms. On a 30,000-element call-like page (15,000 light-DOM
  tiles and 15,000 nodes in one shadow root) the app's `WebKitWebProcess` used
  3.6 % CPU against 1.7 % in a bare WebKitGTK window; shadow roots are now
  observed too and the same page costs 1.5 % (issue #25, see "In-browser video
  calls").
- **Closed and sleeping tabs.** Closing a tab or putting it to sleep destroys
  its `WebKitWebView`, but WebKitGTK keeps the empty web process in its
  `WebProcessCache` for up to 5 minutes (process reuse for the next tab) and
  does not suspend it on GLib (`platformSuspendProcess()` is `notImplemented`
  in WebKit, webkit.org/b/280014). Measured: closing a 1.05 GB tab dropped its
  process to 415 MB within a second and to 244 MB after a minute, still in the
  cache, and it exited just after the 5-minute lifetime; a blank tab stays
  near its 190 MB baseline until then. System
  memory pressure clears the cache (`WebProcessPool::handleMemoryPressureWarning`).
  WebKitGTK 6.0 has no API to disable or shorten the cache.
- **Tab sleep is the port's lever.** Inactive tabs are unloaded after the idle
  time and beyond the loaded-tab limit (Settings › General, default 30
  minutes / 12 tabs; **Keep Awake** per tab or pinned site). Sleeping drops
  the page, its DOM and its history (restored on wake); the process stays
  cached as described above.
- **No long-running growth.** A page script that replaced a ~24,000-element
  DOM subtree in place every 400 ms for 75 s (an SPA switching conversations
  without a page load) kept the web process between 300 and 450 MB with no
  rising trend. The draft-tracker and swipe-gesture retainers fixed upstream
  (#2472, #2476) are page scripts the Linux port does not inject (no draft
  tracker, no edge-swipe gesture).
- **Show tab memory on hover** (macOS Settings › Tabs › Memory) is not
  available: WebKitGTK has no public API to map a `WebKitWebView` to its
  `WebKitWebProcess` (PID or memory), so the port cannot show a per-tab figure
  reliably.

## Scrolling performance

Measured on the real app under Xvfb with WebKitGTK 2.54.5 for issue #19 (a
long-chat probe page: 2,000 messages, 80,008 elements, 611,000 px scroll
height; wheel bursts of 60 clicks, rAF frame gaps per 500 ms window):

- **No port-side cost while scrolling.** On the 80,008-element page the app
  holds 60.7–61.9 fps with a worst frame of 19–20 ms and no frame above 22 ms
  in a 1.5 s scroll burst — the same figures as a bare WebKitGTK window that
  loads the same page with no injected script, and the same with the port's
  page scripts disabled, with the overlay scrollbar style and with the
  default ad-block filter on. `data/scroll.js`'s `html.search-scrolling` class
  toggle costs under 0.01 ms per toggle with forced layout on 240,009
  elements (system and overlay scrollbars); the scroll-position message and
  the media watchers add no measurable frames. Streaming text (20 DOM
  mutations/s) while scrolling stays at 60.6–61.6 fps in the app and in the
  bare probe alike.
- **Very large DOMs.** At 240,008 elements (6,000 messages) the app and the
  bare WebKitGTK window both run at 59–61 fps and drop 2–5 frames (26–40 ms)
  per 1.5 s scroll burst: with the software compositing of Xvfb the UI
  process needs about 270–300 % CPU at that size. This is WebKitGTK's raster
  and compositing cost for a huge DOM (same engine family as Safari), not
  port code; closing old chats, reloading or letting tab sleep unload other
  tabs is the lever (see "Memory and CPU"). A page that scrolls an inner
  container (`div` with `overflow-y: auto`) behaves the same way.
- **Frame rate follows the display.** WebKitGTK's `DisplayLink` runs at the
  monitor refresh rate: `DisplayVBlankMonitorDRM` reads
  `gdk_monitor_get_refresh_rate()`, and without a DRM monitor a timer at
  `FullSpeedFramesPerSecond` (60) is used. `WEBKIT_DISPLAY_REFRESH_THROTTLE_FPS`
  can only throttle down to a fraction of the display rate. So a 120 Hz
  display scrolls pages at 120 Hz and a 60 Hz display at 60 Hz; the macOS
  "Pages at 120 Hz › Always" option (the remedy suggested in issue #19) has
  no Linux counterpart and is not needed for high-refresh monitors.
- **Engine defaults.** `webkit_settings_new()` on this WebKitGTK 2.54.5:
  `enable-smooth-scrolling` = `TRUE`, hardware acceleration policy =
  `always`, 2D canvas acceleration and WebGL on. The port does not change
  them.
- **Start-up settle.** For the first ~4 s after a heavy page loads WebKitGTK
  is still painting the document (web and UI process at ~40–50 % CPU); wheel
  scrolling started in that window drops frames in the bare engine too.
  After it settles, idle CPU is ~3–4 % (web) and ~1 % (UI), the same as the
  bare probe.

## Google Sheets (issue #20)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the macOS report
"Google Sheets: 'An error occurred' card every time I press Return after
typing in a cell" (upstream driceroland/Search#2366, open; the maintainer's
questions about Shield and the proxy on that Mac were never answered). No
Linux port-specific cause found; the report could not be reproduced here
because a signed-in Google account is needed for the editor — opening
`https://docs.google.com/spreadsheets/u/0/` in the app shows Google's sign-in
page ("Weiter zu Google Sheets").

- **Return in a cell and the save request.** A Sheets-like page (a
  `contenteditable` cell whose Return handler sends `POST
  /spreadsheets/d/<id>/bind?id=…&params=true&cross=false&VER=8&…&TYPE=xmlhttp&…`,
  the request shape from the report) was driven in the real app under Xvfb
  with default settings (ad-block on, every page script injected): clicking
  the cell, typing and pressing Return sends the XHR and it reaches the local
  server with HTTP 200. The app does not consume Return while a page has the
  keyboard (`on_key_pressed` uses it only for Shift+Return in Find and in the
  tab-edit / dialog entries), none of the injected scripts (`scroll.js`,
  `media.js`, `pip.js`, `peek.js`, `login.js`, `autofill.js`,
  `find.js`, `autoscroll.js`, `POINTER_LOCK_JS`) touches Return, XHR/fetch
  or request headers, and the port does not run the macOS page rewriting
  (Dusk colours, Shield response scripts, extension fetch shims). Test:
  `tests/ui_sheets_commit_xvfb.sh`.
- **The console line is WebKit's content-blocker failure.** `XMLHttpRequest
  cannot load … due to access control checks.` is printed by
  `ThreadableLoader.cpp` for a `ResourceError::Type::AccessControl`; for a
  same-origin request to `docs.google.com` the content-blocker path is the
  one that produces it in WebKitGTK's source: `CachedResourceLoader.cpp`
  returns `"Resource blocked by content blocker"` with that type when a
  content-rule list matches the request. Reproduced at the app level: with
  the custom filter rule `/bind?` in `custom-filters.txt` the same Return
  leaves the XHR failing with status 0 and nothing reaches the server (same
  in a bare WebKitGTK probe); without the rule it succeeds. A cross-origin
  redirect of the POST (which would also log this line and would fit "after
  the reload the text I typed is in the cell") is answered by Google, not by
  the port — the port adds no headers, rewrites no URLs and sets no proxy by
  default.
- **The shipped filter lists leave Google's editors alone.** Neither the
  built-in `adblock-base.txt` + `adblock-media.txt` (66 compiled rules, 56
  network block rules, all ad/tracker domains as third-party or scoped to
  YouTube/SoundCloud) nor the full EasyList + EasyPrivacy from 2026-12-18
  compiled by the port's parser (124,620 rules) contains a rule that matches
  `https://docs.google.com/spreadsheets/d/<id>/edit` or the `…/bind?…` XHR
  (first-party). Guard: `tests/test_adblock.c` fails if a built-in rule
  matches those URLs. Only a user-added list with a matching rule could
  block them; pausing blocking for `docs.google.com` in the site card
  ("Report Broken Page — Turn Off Here") or in Settings › Privacy removes
  that.
- **macOS-only differences.** The port's page darkening is a plain CSS filter
  on light pages (off by default, `darken-light-pages=false`), not the macOS
  colour-rewriting Dusk; it changes no colors, DOM or stylesheets of a page,
  and the macOS "leave docs.google.com alone" guard from b2b5677b (1.0.27)
  concerns that colour rewriting. Chrome-style extensions are off unless
  installed and were disabled in the report anyway.

If the card shows up on Linux: check `custom-filters.txt` and added filter
lists for rules matching `docs.google.com` (or pause blocking for the site)
and look at the request in View › Web Inspector (Ctrl+Shift+I) to see whether
it was blocked or redirected.

## YouTube Shorts and video quality (issue #22)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5, GStreamer 1.28) for the
macOS report "youtube shorts not playing high quality" (upstream
driceroland/Search#2278): **no port-specific cause found.** Which quality
level plays is YouTube's own pick; the port decodes and plays every level of
the ladder, 1080×1920 included, at the video's frame rate with no dropped
frames.

- **What YouTube serves, and what decides it.** Measured in a bare WebKitGTK
  2.54.5 window with the port's settings (a `webkit_web_view_new()` default —
  the port changes only developer extras and
  `javascript-can-open-windows-automatically`), loading
  `https://www.youtube.com/shorts/Cc7fAnCKB9A`, clicking the player once to
  start playback, and sampling `videoWidth`/`videoHeight`, the player box
  (`clientWidth`/`clientHeight`), `devicePixelRatio` and
  `getVideoPlaybackQuality()` every 1.5 s. Chrome 158 on the same page and
  viewport for comparison. The player box × device pixel ratio decides the
  level, and the two engines agree:

  | Page, window, scale | Player box (CSS px) | Chrome | Linux port (WebKitGTK) |
  |---|---|---|---|
  | Shorts, 1280×860, scale 1 | 430×764 | 608×1080 (480p) | 608×1080, 30.0 fps, 0 dropped |
  | Shorts, 1200×750, scale 2 | 368×654 / 396×704 | 720×1280 | 720×1280, 30.0 fps, 0 dropped |
  | Shorts, 2400×1500, scale 1 | 790×1404 | – | 720×1280, 30.0 fps, 0 dropped |
  | Shorts, 3600×2000, scale 1 | 1071×1904 | – | **1080×1920**, 30.0 fps, 0 dropped |
  | Watch page, 1280×860, scale 1 | 419×744 / 873×744 (aspect differs) | 360×640 | 360×640, 30.0 fps, 0 dropped |

  The ladder YouTube offers this engine (its own `ytInitialPlayerResponse`,
  fetched with the port's user agent) has 1080×1920 in AVC, VP9 and AV1 plus
  720p, 480p, 360p, 240p and 144p. The player picks VP9 profile 0 level 5.1
  (`vp09.00.51.08.01.01.01.01.00`) and Opus in a WebM `MediaSource` (observed
  by wrapping `addSourceBuffer`); `canPlayType` reports `probably` for
  avc1, VP9 and AV1. A 430×764 player at scale 1 gets 480p because YouTube
  picks the level for that box — 608×1080 in Chrome as well — and on a 2×
  HiDPI display WebKitGTK reports `devicePixelRatio` 2 and YouTube steps up
  to 720p, again as in Chrome. So 480p/720p for a small player is YouTube's
  level for that size, not a limit of the port: the same video plays
  1080×1920 as soon as the player box is 1071×1904.
- **The port keeps its hands off the player.** The macOS app's ad blocker
  reworks YouTube's player data to take the ads out (`YouTubeAds.swift`:
  `adPlacements`/`playerAds`/`adSlots`/`adBreakHeartbeatParams` pruned from
  the player response, `/youtubei/v1/player` requests rephrased — covered
  upstream by `Tests/youtube_ads.py` and `Tests/youtube_hold.py`, with the
  black-on-load regression in `Tests/youtube_black.py`), which is what costs
  the quality ladder there. The Linux port has no such rewriting: `adblock.c`
  only compiles Adblock Plus rules into WebKit content rules, the port
  registers only its own `search://` scheme, and it rewrites no response and
  adds no request header for `youtube.com` or `googlevideo.com`. The built-in
  lists (66 compiled rules: `adblock-base.txt` + `adblock-media.txt`) match
  none of the page, player API, thumbnail or `videoplayback` URLs — only
  YouTube's ad paths (`/api/stats/ads`, `/pagead/`, `/ptracking`,
  `/get_midroll_info`, `/youtubei/v1/player/ad_break`, `/pcs/activeview`,
  `/api/stats/qoe?…adformat=`), Google's ad paths scoped to YouTube, and two
  CSS hiding rules for ad slots. Guard: `tests/test_adblock.c` ("the built-in
  lists keep YouTube's player and video stream"). Of the injected page
  scripts only `data/pip.js` ever calls `play()`/`pause()`/`currentTime` on a
  page video, and only on the float window's and media keys' commands; the
  others (`media.js`, `scroll.js`, `find.js`, `peek.js`, …) read the elements
  and listen to their events without touching playback, `src` or
  `playbackRate`.
- **The real app.** Drive `https://www.youtube.com/shorts/Cc7fAnCKB9A` in the
  app under Xvfb with default settings (ad-block on, every page script
  injected): after answering Google's EU consent page the Shorts player shows
  the first frame with a Play button, one click starts playback (progress bar
  advancing, no black frames) and the down-arrow button moves to the next
  Short, which plays too — no stall and no "sound but no picture" in that
  flow. The Play button on arrival is not a port defect: a fresh Chrome
  profile shows the same button for a `shorts/` URL (unmuted autoplay waits
  for a user action), and after a click the next Short starts by itself in
  both. `WEBKIT_GST_DISABLE_GL_SINK=1`, which the port sets for the float
  window's canvas frames, costs no frames here: the software sink held 30.0
  fps with 0 dropped frames at every size above.
- **Codec note.** The WebKitGTK 2.54.5 built next to the port
  (`../WebKit-deps/install`) is configured with `ENABLE_AV1=OFF` yet answers
  `MediaSource.isTypeSupported('video/mp4; codecs="av01…"')` with true.
  YouTube picked VP9 in every measurement above, so nothing is lost today;
  should YouTube ever pick AV1 for this engine's user agent, the ladder would
  have to be re-checked.
- **If a Short really looks blurry on Linux**: check `devicePixelRatio` on a
  HiDPI display (`GDK_SCALE`, or the X11/Wayland scale setting — WebKitGTK
  follows it), whether the window is maximised (a bigger player box gets a
  higher level), and whether a custom filter list, an added list or an
  extension matches `youtube.com/youtubei/v1/player` or `googlevideo.com`
  (pause blocking for youtube.com in the site card).

## In-browser video calls (issue #25)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5, and the prebuilt 2.52.6
in `.sysroot`) for the macOS report of high CPU/energy in a Yandex Telemost
call with a screen share (upstream driceroland/Search#2034; Search 1.0.23, no
camera). The reported call cannot run in the Linux port: WebKitGTK is built
with WebRTC disabled, so `RTCPeerConnection` does not exist and the call page
fails before it can receive video.

- **No WebRTC in the engine build (platform limitation).** WebKitGTK's CMake
  default in `Source/cmake/OptionsGTK.cmake` is `ENABLE_WEB_RTC OFF`; the
  locally built 2.54.5 (`../WebKit-deps/install`, CMakeCache
  `ENABLE_WEB_RTC:BOOL=OFF`) and the prebuilt 2.52.6 in `.sysroot` both give
  `typeof RTCPeerConnection === 'undefined'` (also `RTCRtpTransceiver` and
  `RTCDataChannel`), and so does the real app under Xvfb:
  `RTC=undefined Rtp=undefined Data=undefined GUM=true`.
  `navigator.mediaDevices.getUserMedia`/`getDisplayMedia` and the
  `enable-media-stream` setting exist, and the permission dialog grants
  camera/microphone per host, but without `RTCPeerConnection` there is no
  transport to a call peer. Telemost's web client checks the same APIs
  (`app.js` 3.12.4: `isSupportedSync(){return !!window.RTCPeerConnection &&
  !!window.RTCRtpTransceiver}`, `new RTCPeerConnection(...)`), so Telemost,
  Meet, Teams and Zoom web calls cannot start here; that is a WebKitGTK
  build/package limitation, not something the GTK port can fix in `main.c`.
  The port's "WebKit from source" build command leaves the default OFF, and
  Ubuntu's `libwebkitgtk-6.0-dev` package is built the same way. Calls need a
  WebKitGTK built with `ENABLE_WEB_RTC=ON` (and the engine/package shipping
  it); until then Linux users need the vendors' native apps or a
  Chromium-based browser.
- **Call-page DOM scan fixed (port-side CPU cost).** Call UIs are heavy
  web-component pages with open shadow roots. `data/pip.js` kept its media
  cache disabled whenever a page had a shadow root (a `MutationObserver` does
  not see into shadow trees) and ran `querySelectorAll('*')` plus the
  recursive shadow walk four times a second. Probe: 30,000-element page
  (15,000 light-DOM tiles, one shadow root with 15,000 nodes, a one-second
  clock mutation), real app under Xvfb, `WebKitWebProcess` CPU from `/proc`
  over 10 s after 6 s warm-up. Bare WebKitGTK 2.54.5 without injected
  scripts: 1.6–1.9 % with a playing video and 1.7 % without; the app before
  the fix: 4.2–4.8 % with video and 3.6 % without; after the fix: 2.1–2.3 %
  with video and 1.5–1.8 % without (the remaining difference is the page's
  own work plus the injected scripts' normal observers). `data/pip.js` now
  observes every shadow root it finds with the same `MutationObserver`, so
  media added inside a shadow tree invalidates the cache at once, and only
  runs a slow two-second rescan to catch a shadow root attached to an element
  already in the document. `tests/test_pip_js.js` guards the cache on
  shadow-root pages, invalidation from inside a shadow root, new/removed
  shadow hosts and the two-second interval.
- **CPU video sink.** The port sets `WEBKIT_GST_DISABLE_GL_SINK=1` so the
  Picture-in-Picture float window can read frames into a canvas. On the same
  probe it made no measurable difference under Xvfb (bare WebKitGTK 1.9 % with
  the default GL sink vs 1.8 % with the CPU sink); it stays the default and
  `SEARCH_GL_VIDEO_SINK=1` switches back to the GL sink.
- **The macOS report itself.** It concerns Search 1.0.23 on macOS (WKWebView,
  App Nap kept out of calls since 1.0.24, video decode/energy compared with
  Brave); without a working WebRTC call page it cannot be reproduced here.

## Chrome extensions on Twitch (issue #27)

Checked on the Linux port for the macOS report (upstream driceroland/Search#2620,
Search 1.0.29, macOS 27.3 on M2): with 7TV, BetterTTV, Purple Ads Blocker and
Previews installed, Twitch pages slow down and the tab/browser crashes.

- **No crash or port-specific slowdown reproduced.** Real Chrome Web Store CRX3
  packages were installed through the port's own CRX pipeline (7TV 3.1.27,
  BetterTTV 7.7.36, Purple Ads Blocker 2.10.0, Previews 20.0; their keys match
  the crx ids) and the real app was run under Xvfb on live Twitch channels
  (`/lpmassive`, channel switching lpmassive → xqc → kaicenat, 45 s runs): the
  app and `WebKitWebProcess` stayed alive, RSS was 1.8–2.2 GB both with all
  four extensions and without extensions (engine page retention on Twitch, not
  extension-specific); after the fixes below re-runs (35 s and 28 s on
  `/lpmassive`) stayed alive at ~1.0–1.6 GB WebProcess RSS.
- **Multi-extension breakage fixed (port-side root causes).** All content
  scripts ran in the page world and shared the *first* extension's global
  `chrome` shim (Purple, `document_start`), so on Twitch 7TV resolved
  `chrome.runtime.getURL('site.js')` into Purple's folder
  (`…/purple/site.js`), BetterTTV read Purple's `chrome.runtime.id`
  (`moz-extension://lkgcfo…`), Purple threw `TypeError: undefined is not an
  object (evaluating 'storageArea().onChanged.addListener')`, and the
  Extensions page showed raw `__MSG_…__` names for BetterTTV/Previews.
  Now: each isolated-world content script is a per-extension wrapper with its
  own local `chrome` object (the shim is not installed as `window.chrome`
  globally, so page/MAIN scripts see no leaked id); `runtime.getManifest()`
  returns the real manifest with its localized name; `storage.onChanged`
  dispatches to the extension's own listeners; `__MSG_*` names/descriptions/action titles are resolved from
  `_locales`; `world: "MAIN"` (BetterTTV, Purple) runs unwrapped in the page
  world; host replies for several extensions route through one
  `window.__searchExtRegistry` keyed by `<extension-id>:<seq>` so they cannot
  resolve the wrong extension's pending request.
- **Remaining platform limits.** The loader is still not a real WebKit
  extension engine (WebKitGTK 2.54.5 is built without
  `ENABLE_WK_WEB_EXTENSIONS`; see "Extensions"). `chrome.runtime.getURL()`
  now returns real `chrome-extension://<id>/` URLs served by the port's own
  URI scheme, so web-accessible resources (7TV `site.js`/styles/emoji, BTTV's
  own bundle detection, Purple assets) can be fetched; `world: "MAIN"` bundles
  still run inline. Background service workers run as a hidden WebView with a
  `ServiceWorkerGlobalScope` shim (not a network-intercepting Service Worker),
  and `webRequest`/`declarativeNetRequest` rules are still not executed; these
  are graceful in the loader, not crashes. Twitch's remaining console errors
  in the run are its own unauthenticated GraphQL/permission-policy messages.
- **Tests.** `tests/test_extensions.c` covers localized manifests, `world`
  parsing/rejection, wrapper/MAIN emission, background HTML/worker shim,
  verified CRX2/CRX3 signatures (tampered packages rejected);
  `tests/test_extensions_js.js` (run by `make test`) executes the real
  generated sources in a Node VM with two extensions on one page and asserts
  per-extension `id`/`getURL`/`getManifest`, `storage.onChanged`, unwrapped
  MAIN scripts, no page `window.chrome` pollution, non-colliding namespaced
  reply routing, runtime message replies and worker lifecycle/alarms.

## Reach Servers on This Computer (issue #28)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the macOS report
(upstream driceroland/Search#2621): LangGraph Studio at
`https://smith.langchain.com` cannot talk to its dev server at
`http://127.0.0.1:2024` because WebKit blocks the requests as mixed content,
while Chrome and Firefox allow them.

- **Reproduced in the real app.** `tests/ui_reach_local_xvfb.sh` serves an
  https page on `https://localhost` (trusted for the test through the
  `SEARCH_TESTING`/`SEARCH_TEST_TLS_CERT` test hook, a certificate for
  `localhost` is allowed in the default network session) that fetches,
  XHRs and opens an `EventSource` against `http://127.0.0.1:<port>`. With the
  switch off every call fails (`TypeError: Load failed`/XHR error) and the
  local server sees no request — WebKitGTK's normal mixed-content blocking,
  like the Mac report.
- **The switch.** The site card (**View › Site Settings…** or the ⓘ button)
  shows **Local network › Reach Servers on This Computer** only for an https
  site in Developer Mode (local sites are in Developer Mode by default; other
  sites need View › Developer Mode). It is off for every site by default and
  stored as `reach-local=true` in `sites.ini`. Toggling it applies to open
  tabs right away (the page script is injected/re-evaluated in the tab).
- **How it works.** A page script (`data/reach-local.js`, top frame, page's
  own world, only on enabled sites) rewrites `fetch`, `XMLHttpRequest` and
  `EventSource` calls to `http://localhost`, `127.0.0.0/8` or `[::1]` into the
  custom `searchlocal://<host>[:port]/__search_reach/<token>/<path>` scheme.
  The scheme is registered with WebKitGTK's public
  `webkit_security_manager_register_uri_scheme_as_secure()` and
  `…_as_cors_enabled()` (no private call needed, unlike the Mac draft), so the
  https page does not see mixed content. `on_local_reach_scheme` in `main.c`
  accepts only requests whose token matches the requesting tab's view, whose
  top-level page is an enabled https site, and whose target is a local http
  host (rules in `src/reach_local.c`). It proxies with libsoup3: no cookies
  are sent or kept (request `Cookie` and response `Set-Cookie` are dropped),
  CORS still applies — the handler sends the preflight (`OPTIONS`) because
  WebKit does not send one to a custom scheme — and the response streams
  through as it arrives (`WebKitURISchemeResponse` with an unknown length, so
  SSE/chunked data arrives immediately). Redirects are resolved by hand: a
  redirect on the same local server is followed (up to 5 hops), a redirect to
  another server is refused. Only the top frame gets the script, so frames
  from other sites cannot use it; tokens are random per tab/view.
- **Not covered (as on the Mac).** WebSockets, web workers and pages whose
  CSP limits which addresses they may contact. The script also leaves URLs
  with `user:password@` alone. On Linux the feature depends on WebKitGTK 6.0's
  security-manager API, which ships in 2.52/2.54; it is registered at startup.
- **Tests.** `tests/test_reach_local.c` covers the host/URL/token/CORS/
  redirect/header rules; `tests/test_reach_local_js.js` runs the page script
  in a Node VM (fetch, Request, XHR, EventSource, off state, non-https page);
  `tests/ui_reach_local_xvfb.sh` runs the real app under Xvfb three times:
  switch off (blocked, server untouched), switch on in `sites.ini` (GET fetch,
  preflighted JSON POST with a custom header, XHR, streaming SSE
  `first,second`, same-server redirect followed, other-server redirect refused,
  no cookie kept; preflight logged), and switched on through the real site
  card UI with Ctrl+L → ⓘ (Tab+Space) → click → reload.

## Take Take Take / WebGPU (issue #29)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the macOS
compatibility report (upstream driceroland/Search#2622, Search 1.0.29 on
macOS 15 / Safari 18.6): the chessboard of taketaketake.com needs WebGPU, and
a browser without it shows "GPU-Schachbrett nicht verfügbar — Aktiviere die
Hardwarebeschleunigung oder probiere einen Browser aus, der WebGPU
unterstützt."

- **Reproduced in the real app.** The real app under Xvfb opens
  `https://taketaketake.com/daily-puzzles/177`; the board area shows the
  site's fallback "GPU-Schachbrett nicht verfügbar" instead of the puzzle.
  The site loads `WebGpuGate-DA_ncFFO.js` for the board (probe
  `navigator.gpu.requestAdapter({featureLevel:'compatibility'})`; its
  diagnostics report contains `failure: "api-unavailable"`, `reason:
  "navigator.gpu is unavailable"` — the same JSON as in the issue) and
  `gpuRoot-CQn8x9gM.js` (TypeGPU 0.12.12); its own text: "This browser does
  not support the graphics technology (WebGPU) we use to render the board."
- **No WebGPU in WebKitGTK (platform limitation).** `navigator.gpu` is
  `undefined` in both engines the port builds against: the local 2.54.5 and
  the prebuilt 2.52.6 in `.sysroot` (probe page under Xvfb, same result).
  Enabling WebKit's `WebGPU` feature through the WebKitSettings feature API
  (status: unstable, default off) only makes `navigator.gpu` `null` and
  `window.GPU` present — no adapter is created. In WebKit 2.54.5 WebGPU is
  Cocoa-only: `Source/WTF/wtf/PlatformEnable.h` defaults `ENABLE_WEBGPU` to
  `PLATFORM(COCOA)` and `Source/WebGPU/WebGPU/CMakeLists.txt` builds the
  WebGPU target with Objective-C++ against Metal, CoreFoundation, CoreVideo,
  QuartzCore, Foundation and IOSurface. `OptionsGTK.cmake` does not turn it
  on and the CMake default in `Source/cmake/WebKitFeatures.cmake` is `OFF`
  (`ENABLE_WEBGPU:BOOL=OFF` in the local `WebKitBuild/GTK/CMakeCache.txt`);
  the port's "WebKit from source" build cannot enable it either. The macOS
  report has the same cause: WebKit enables WebGPU by default only on
  macOS 26+/iOS/visionOS (`ENABLE_WEBGPU_BY_DEFAULT`), not in Safari 18.
- **What works here.** The rest of the site loads normally (landing page,
  puzzle text, cookie banner); only the WebGPU chessboard is affected. The
  port cannot fix this in `main.c`; the board needs a browser with a WebGPU
  implementation (Chrome/Chromium/Edge with Vulkan on Linux) or the native
  Take Take Take apps.

## Small window / More Spaces shortcut (issue #30)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the macOS feature
request (upstream driceroland/Search#2624, Search 1.0.29 on macOS 27.3):
in Arc the small window's "More Spaces" chevron has a key, and the reporter
could not find one in Search's small window. Upstream closed it with
driceroland/Search#2641 (commit `3ffe69c9`): in a small window
(**Little Arc**, `Sources/Search/Little.swift`) **⇧⌘O** toggles the list of
other spaces beside Open in; ↑/↓ mark a space, Return moves the page there,
Escape or ⇧⌘O again closes the list, and the chevron's tooltip shows the key.
The key is inactive when a command of your own is assigned to it or when
there is no other space.

- **Not applicable yet on Linux: the port has no small windows.** There is no
  `Little.swift` / `LittleWindow` / `OpenInPill` / `LittleSpaces` counterpart
  in `linux/src` (the parity ledger lists `LittleWindowCommandsTests.swift`
  and the `Tests/little_*.py` files as pending). Links from another program
  arrive as a tab in the normal browser window (`File` stays in the sidebar);
  there is no separate small window with an "Open in <space>" pill, a
  chevron, or a "More Spaces" list. Reproduced in the real app under Xvfb:
  `./search file://…` shows one ordinary browser window with the tab column
  and no Open-in pill or spaces popover.
- **What the ⇧⌘O combination does here.** The port maps `⌘` to `Ctrl`, so
  ⇧⌘O would be `Ctrl+Shift+O`; in `linux/src/menu.c` that accelerator is
  **View › Page Outline** (`page-outline`, `<Control><Shift>o`), the only
  command bound to it. In the real app under Xvfb, `Ctrl+Shift+O` opens the
  **Outline** panel with the page headings, not a spaces list. The shortcuts
  table is built from `menu.c` (`shortcuts.c`, `build_specs`), and has no
  small-window, Open-in or More Spaces command.
- **Consequence.** The upstream fix can only be ported together with the
  whole small-window feature (Little Arc: its window, Open-in pill, other
  spaces list and small-window key handling). Until then there is no menu or
  window on Linux where the shortcut could act; spaces are still switched
  with `Alt+1`…`Alt+9` (or `Ctrl+1`…`Ctrl+9` with the swapped setting) or by
  clicking a space chip.

## Floating new tab after the last tab closes (issue #31)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the macOS bug
report (upstream driceroland/Search#2625, Search 1.0.29 on macOS 27.3): with
**Settings › Spaces › Opening and starting › New tab in a floating field**
(`newtab.floating`) on, ⌘T over a page raises the address field over the
page instead of opening a tab; closing the last tab still drew a New Tab
tile in the column, and that tile stayed once a pin or another tab was
opened. Upstream fixed it with driceroland/Search#2642 (commit `28173577`):
the tab left behind by the last close is a floating placeholder
(`Tab.leftByLastClose`, `Tab.isFloatingPlaceholder`) that
`Browser.hiddenRowIDs` keeps out of `displayedTabs`, `shownTabs`,
`looseRow` and `Parked.drawn()`, and it is closed as soon as another tab
becomes active (a typed draft or a split keeps it). `LastTabNewTabTests.swift`
covers it.

- **Not applicable yet on Linux: the port has no floating new-tab field.**
  There is no `newtab.floating` setting — Settings › Tabs holds only
  **Restore tabs and spaces** — and `linux/src/settings.c` has no key for
  it. In the real app under Xvfb the Settings search says *No settings
  match “floating”* (searching "new tab" returns nine entries — Theme, Show
  sidebar, New tab background, Sidebar buttons, … — because their page text
  mentions new tabs; none is about a floating field),
  and `menu.c`/`shortcuts.c` have no command for it either.
- **What the port does instead.** `Ctrl+T` (`new-tab`, `app_open_tab`)
  always opens a new blank tab: an ordinary row in the column (or the top
  strip) whose `search://newtab` page shows the field in the middle.
  `Ctrl+L` (`open-address`) only shows the field at the top of the current
  page with its address, opens no tab, and the page stays visible and is
  not dimmed. There is no field-over-the-page mode that opens a tab on
  Return, so no placeholder tab exists that could show up as an extra tile.
- **Verified in the real app under Xvfb** (private config, English):
  `./search file://…` shows one ordinary page row; `Ctrl+T` adds a second
  row `New Tab` with the blank New Tab page and the centred field; `Ctrl+W`
  returns to the page row; `Ctrl+W` on the last tab leaves a single
  `New Tab` row, the active tab, with the blank New Tab page and its centred
  field. On Linux closing the last tab always leaves a new blank tab in the
  space (`close_tab`, `space->tabs->len == 0`).
- **Consequence.** The upstream fix lives entirely in the macOS floating
  new-tab field (`Browser.launch()`, `Tab.isFloatingPlaceholder`,
  `Browser.hiddenRowIDs`, `LastTabNewTabTests`); none of those paths exist
  in `linux/src/main.c`. There is nothing to fix or test until the floating
  new-tab field itself (⌘T over a page with the field, Return opens it in a
  tab, Escape / Ctrl+W / click outside puts it away) is ported.

## Window without pins for dragged-out tabs (issue #32)

Checked on the Linux port (GTK 4 + WebKitGTK 2.54.5) for the feature
request mirrored from upstream driceroland/Search#2627: an option, off by
default, so that a tab dragged out to its own window (or Window › Move to
New Window) opens a window without pins (pinned squares, pinned rows, pin
folders), together with Window › Hide Pins in This Window / Show Pins in
This Window and a per-window pin choice kept in windows.json. The proposal
builds on #734 (tabs dragged into their own window) and #2180 (Same tabs in
every window), and is not implemented upstream either (`Pinless.swift` does
not exist in `Sources/Search`).

- **The triggering features are not in the Linux port.** Tab rows can only
  be dragged to reorder within their own space: `on_row_drag_prepare`
  publishes the `Tab *` pointer as a string and `on_row_drop` inserts it
  before/after another row of the same `Space`; there is no drag-end
  handler or window drop target that opens a window. The Window menu holds
  only **Minimize** and **Zoom**, and the tab row's right-click menu
  (Pin Tab, Keep Awake, Duplicate Tab, Duplicate in Private Tab, Open in
  Split View, New Group…, Mute Tab, Close Tab) has no **Move to New
  Window** and no **Hide Pins**. There is no windows.json and no "Same tabs
  in every window" setting.
- **No settings entry.** Settings › Tabs holds only **Restore tabs and
  spaces**. Settings search for "pins", "dragged out" and "same tabs" each
  reports *No settings match* (with the query in quotes);
  `linux/src/settings.c` has no key for per-window pin visibility, and the
  port has no pinned rows (pins are square tiles and pin folders only).
- **Every window is its own browser already.** Pins live in the window's
  session state (`app->pins`), restored from `session.ini` only by the
  owning window (`restore_session`, `owns_session`); `Ctrl+N`
  (`open_new_window` → `app_new_window(..., FALSE)`) starts a fresh
  `Personal` space with a single **New Tab** row and an empty pin list.
  Windows do not share spaces, tabs or pins, so a new window never shows
  another window's pins in the first place.
- **Verified in the real app under Xvfb** (private config, English,
  session with two pins, one in folder "News"): the first window shows the
  pin squares H (top row) and E in the "News" folder above the Issue 32
  Page row; `Ctrl+N` opens a second window with the P (Personal) space
  chip, one **New Tab** row and no pins or folder; dragging the tab row out
  of the window to the desktop creates no window and leaves the row in
  place.
- **Consequence.** There is nothing to hide on Linux until tab tear-off /
  Move to New Window and shared tabs between windows (#734, #2180) are
  ported; a per-window "Hide Pins" toggle would then be the follow-up for
  the same issue. See the `TEST_PARITY.tsv` notes for `TabTearOffTests`,
  `RowCarryTests`, `MovePickedTests`, `WindowMoveDraftTests`, `TwinsTests`
  and `PinKeyTests`.

## Still to port

- Window without pins for tabs dragged out to their own window (issue #32,
  upstream driceroland/Search#2627, a proposal not yet in upstream): the
  port has no tab tear-off / Window › Move to New Window (#734) and no
  shared tabs or pins between windows (#2180); extra windows (`Ctrl+N`)
  start fresh with one New Tab and no pins. See "Window without pins for
  dragged-out tabs (issue #32)".
- Floating new-tab field and its placeholder after the last tab closes
  (issue #31, upstream driceroland/Search#2642 / `28173577`): the port has
  no **New tab in a floating field** setting (`newtab.floating`); `Ctrl+T`
  always opens a new blank tab row and `Ctrl+L` only shows the field at the
  top of the page. The upstream fix's hidden placeholder row
  (`Tab.isFloatingPlaceholder`, `Browser.hiddenRowIDs`) has no Linux
  counterpart. See "Floating new tab after the last tab closes (issue #31)".
- Small windows (Little Arc) and their **⇧⌘O** "Open in another space" /
  More Spaces list (issue #30, upstream driceroland/Search#2641 / `3ffe69c9`):
  small windows are not ported at all — external links open a tab in the
  normal browser window and there is no Open-in pill, chevron or spaces list;
  `Ctrl+Shift+O` is View › Page Outline on Linux. See "Small window / More
  Spaces shortcut (issue #30)".
- Passkeys (WebAuthn): blocked on WebKitGTK — the 2.54.5 GTK build has
  `ENABLE_WEB_AUTHN=OFF` and no public GTK WebAuthn/platform-authenticator
  API; 2.55.x builds the stack but the GLib backend is a `NotSupportedError`
  stub with no public API (see "Passkeys and verification codes" and
  [`docs/webauthn-status.md`](../docs/webauthn-status.md)); clipboard one-time
  codes and local TOTP codes are offered instead (see
  [`docs/otp-sources.md`](../docs/otp-sources.md)).
- In-browser video calls (Telemost, Meet, Teams, Zoom web): blocked on
  WebKitGTK's default `ENABLE_WEB_RTC=OFF`, which leaves `RTCPeerConnection`
  undefined in both the local 2.54.5 build and the Ubuntu package; see
  "In-browser video calls (issue #25)". The port-side call-page DOM scan cost
  is fixed in `data/pip.js`.
- Take Take Take chessboard (WebGPU, issue #29): the site renders its board
  with WebGPU (TypeGPU); WebKitGTK 2.54.5/2.52.6 have `navigator.gpu ===
  undefined` because WebGPU in WebKit is Cocoa-only (`ENABLE_WEBGPU`
  `PLATFORM(COCOA)`), so the page shows "GPU-Schachbrett nicht verfügbar";
  see "Take Take Take / WebGPU (issue #29)".
- Reach Servers on This Computer (issue #28) covers `fetch`, `XMLHttpRequest`
  and `EventSource` from the site's own https page; WebSockets, web workers
  and CSP `connect-src` limits on local addresses are not covered, matching
  the macOS draft.
- WebKitGTK's public Web Inspector API exposes only show/close/attach/detach:
  the JavaScript Console key opens the inspector without focusing Console, and
  View › Inspect Element opens the inspector (element picking from the menu is
  not exposed); right-click Inspect Element inspects the clicked element.
  Inspector colour skinning (Chrome/dark colours) and the floating Dev Mode
  bar are not ported; the Developer Mode setting and per-site state are.
- Space swipe/wheel gestures and window restore with saved geometry for
  multiple windows (only the owning window's session is restored).
- macOS system Picture-in-Picture / Meet PiP: replaced by the float window
  above (the Mac's own float and a page's native video panel are the same
  feature here). On Wayland there is no always-on-top protocol, so the float
  stays with the browser window via its transient parent; YouTube skip-ad is
  offered when the page exposes its Skip Ad button, and SoundCloud audio ads
  are blocked by `data/adblock-media.txt` (the existing YouTube/SoundCloud
  network and cosmetic rules cover the ad requests and slots). Theme
  wallpapers (the painted walls); the sticker packs are ported as the bundled
  code-drawn packs above.
- Liquid Glass extras (desktop/behind-window backdrop blur, clearness/grain
  sliders and glass style presets); the Linux glass option is GTK CSS alpha
  over a compositor plus in-app CSS `backdrop-filter` blur on glass panels
  over page content where GTK 4.22+ is available — GTK cannot blur the
  desktop or other windows behind the window. Screenshots from the desktop's
  own tool are listed in Downloads with Settings › Downloads › Show screenshots
  in Downloads on, as on the Mac `Screenshots.swift` folder watcher, but
  without the macOS `kMDItemIsScreenCapture` mark (the folder and the
  multilingual names decide), without the Mac's new-arrivals-only rule, without
  the `com.apple.screencapture` location preference and without dragging a row
  from the list onto a page. Pointer lock has no saved per-site permission
  rule — only the active tab is granted.
- Client certificate identities from the system keyring: WebKitGTK exposes the
  per-challenge `WebKitCredential` API (used here with a file-backed picker for
  PEM / PKCS#12) but no public identity enumeration/issuer filtering API. The
  port therefore remembers the chosen certificate file per site in its own
  libsecret store and enumerates those choices in the picker (with a real mTLS
  `ui_http_client_cert_xvfb.sh` test), rather than listing OS keyring
  identities or filtering by accepted issuers. Captive portal detection is
  always on (no Settings toggle like the Mac app) and only probes after a
  failed load rather than watching network changes.
- Settings and spaces as internal pages (Settings is a dialog, spaces are
  chips in the column).
- Full Chrome extension execution (WebKit's engine is not built/usable here),
  iCloud sync, Handoff, Messages verification codes, Apple Passwords shared
  groups: no Linux counterpart (consolidated status, portable sub-points and
  Linux alternatives: [`../docs/macos-services.md`](../docs/macos-services.md)).
  The port's own lightweight loader is described
  under "Extensions" above; default-browser registration uses the .desktop
  entry, xdg-mime/xdg-settings and single-instance command-line forwarding.
- Updater limits: there is no macOS-style automatic background installation or
  ML-DSA appcast feed. Linux reads the GitHub Releases list (channel + optional
  target version), shows a banner, verifies an Ed25519-signed SHA-256 checksum
  against the embedded release key, installs the verified tarball into the user
  folder on request (rollback kept) and offers Relaunch; it never installs or
  restarts silently. See [`../docs/linux-updates.md`](../docs/linux-updates.md).
- Import extras not ported: automatic discovery of installed browsers' live
  profile folders (files are chosen explicitly in File › Import…), password
  keychain extraction from Chrome/Firefox/Safari (use the CSV export), Safari
  extension import and the Chrome Web Store, Safari's iCloud open tabs, the
  Safari "Export Browsing Data" ZIP as one file (unpack it and import
  `Bookmarks.html`, the history JSON and `Passwords.csv`), Arc/Zen session
  formats and Safari's reading list as its own source (Reading List entries in
  `Bookmarks.plist` come over with the other bookmarks). Safari binary
  `Bookmarks.plist`, Safari `History.db`/history JSON, Chromium open tabs
  (SNSS session files) and unpacked Chrome-style extension folders are
  supported; the matrix is in [`../docs/import-export.md`](../docs/import-export.md).
  The Mac four-page welcome wizard is a single Welcome panel plus What's New
  dialog here; default-browser registration is under Settings › Integration and
  e-mail opt-in is not included.
- AI gaps: Anthropic/Gemini wire formats and provider sign-in are not
  ported. The local llama.cpp engine runs the pinned Qwen3 1.7B model on CPU
  only and is built locally with `./engine.sh linux --install` (no signed
  Linux feed of engine binaries, no code-signature or sandbox check — Linux
  has neither); the model is still checked by size and SHA-256 before every
  start. The coding-agent bridge (`Agent/agent.sock`) ports the consent
  state machine, the window's Allow / Don't Allow + "see my open tabs"
  question, agent-owned tabs and the verbs status, tabs, open, go, back,
  forward, close and read; the macOS computer-use verbs (outline, check,
  click, type, text, press, scroll, wait_for, shot), per-session pacing and
  the code-signature "Always allow" trust store (`AgentTrust`) are not
  ported and are refused with `not_ported`. The scripting API is a read-only
  JSON-over-Unix-socket service with the same semantics as `Scripting.swift`
  (windows, non-private tabs, profiles, switching the profile in front),
  since AppleScript does not exist on Linux. Full matrix and limitations:
  [`../docs/ai-agent-scripting.md`](../docs/ai-agent-scripting.md). The AI
  keyring was exercised through the graceful no-keyring path in headless
  tests, not a live Secret Service.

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
no bubblewrap overlay is needed (`./search` sets `LD_LIBRARY_PATH`). The
build leaves WebKit's default `ENABLE_WEB_RTC=OFF`, so `RTCPeerConnection` is
not available; see "In-browser video calls (issue #25)". It also has no
WebGPU: WebKit's WebGPU target is Cocoa-only (Metal), so WebGPU-only pages
such as take take take's chessboard stay unavailable; see "Take Take Take /
WebGPU (issue #29)".

## CI and releases

- `.github/workflows/linux.yml` builds and tests the port on Ubuntu 24.04
  (system `libgtk-4-dev`, `libwebkitgtk-6.0-dev`, `libsecret-1-dev`) and runs
  a headless smoke start under Xvfb.
- `.github/workflows/linux-release.yml` builds a stripped tarball on tags
  `linux-v*` (or via manual dispatch) and publishes it with a SHA-256
  checksum as a GitHub release.
- The Makefile uses `.sysroot` when present (no root needed); without it, it
  builds against the system's development packages through pkg-config.
