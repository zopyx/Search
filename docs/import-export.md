# Import sources: Mac parity and Linux feasibility

The macOS app and the Linux port read other browsers' data from files the user
chooses in **File › Import…** (`linux/src/migration.c`). This file records
which macOS import sources exist, which of them the Linux port implements, and
which cannot be implemented on Linux and why.

| Source | macOS | Linux | Where / why |
|---|---|---|---|
| Netscape bookmark HTML (Chrome, Edge, Brave, Firefox, Safari, Arc) | ✅ | ✅ | `importer_bookmarks_html()` in `linux/src/importer.c`; folders kept |
| Chrome/Chromium/Edge/Brave `Bookmarks` JSON | ✅ | ✅ | `migration_bookmarks_chrome_json()` |
| Firefox `bookmarks.json` export | ✅ | ✅ | `migration_bookmarks_firefox_json()` |
| Safari `Bookmarks.plist` (XML plist) | ✅ | ✅ | `migration_bookmarks_safari_plist()` |
| Safari `Bookmarks.plist` (binary plist, `bplist00`) | ✅ (via export ZIP) | ✅ | Same function: a small `bplist00` reader turns the binary plist into the same tree; folders, leafs, `URIDictionary.title` and non-ASCII titles, bookmarklets skipped |
| Safari `History.db` (SQLite) | ✅ (via export ZIP JSON) | ✅ | `migration_history_safari_sqlite()`: `history_items` + `history_visits`, newest visit time and newest non-empty title per item, Mac absolute time (seconds since 2001) → Unix microseconds; table-based auto-detection |
| Safari "Export Browsing Data" history JSON | ✅ | ✅ | Read by `migration_history_json()`: `url`, `title`, `time_usec`; redirect steps (`destination_url`) and failed loads (`latest_visit_was_load_failure`) are skipped |
| Chrome/Chromium/Edge/Brave `History` SQLite | ✅ | ✅ | `migration_history_chrome_sqlite()` (WebKit epoch converted) |
| Firefox `places.sqlite` | ✅ | ✅ | `migration_history_firefox_sqlite()` |
| Search history JSON | ✅ | ✅ | `migration_history_json()` |
| Passwords CSV export | ✅ | ✅ | `password_import_csv()` reads Chrome/Edge/Brave/Arc and Safari (`Title,URL,Username,Password,Notes,OTPAuth`) exports; stored in the system keyring through libsecret |
| Chromium keychain/Safe Storage password extraction (`Login Data` + key in the macOS keychain) | ✅ (macOS only, `Security` framework) | ❌ | The password for a Chromium profile is encrypted with the "Safe Storage" key held in the macOS keychain; reading it needs macOS `SecItemCopyMatching` and an OS authorization prompt. On Linux, use the browser's password export (CSV) instead. Chrome on Linux uses its own libsecret scheme and no such profile is read automatically here either |
| Safari passwords from the macOS keychain (`iCloud`/login keychain) | ✅ (via export CSV) | ❌ | The keychain database (`login.keychain-db`) is encrypted with macOS-only keys and APIs (`SecItem`); there is no way to decrypt it on Linux. Use Safari's **File › Export Browsing Data…** → `Passwords.csv` (read by the CSV importer) |
| Open tabs from Chrome/Chromium/Edge/Brave session files (`Sessions/Current Session`, `Sessions/Session_*`) | ✅ (as tabs in a space) | ✅ | `migration_tabs_chromium_session()`: SNSS reader (window, tab index, navigation, selected navigation, pinned, groups + group names, tab/window closed, pruning, popup windows skipped), at most 300 tabs; the import creates a space **Imported tabs** with the tabs and their groups and adds pinned tabs as pins |
| Open tabs from Arc / Zen session formats | ✅ | ❌ | Arc and Zen keep their own session formats (Zen: `sessionstore.jsonlz4` with Firefox internals and workspaces); not ported. Netscape HTML / Chrome JSON bookmarks of those browsers still import |
| Open tabs from Safari (`CloudTabs.db`, `LastSession.plist`) | ❌ | ❌ | Safari's open tabs are iCloud-synced state (`CloudTabs.db`) or an undocumented session plist; the Mac app does not import them either and Safari's own export does not include open tabs. Bookmark the tabs (or export them to HTML) to move them |
| Unpacked Chrome-style extension folders (`Extensions/<id>/<version>/` or one extension folder with `manifest.json`) | ✅ (installed from the Chrome Web Store by extension id) | ✅ | The import dialog accepts a folder: `migration_extension_dirs()` picks the highest version per id and `extension_manifest_parse()`/`extensions_store_add()` add them to the port's own extension loader (`src/extensions.c`) with the `chrome-extension://` origin, hidden background worker shim, expanded `chrome.*` shim and verified CRX2/CRX3 signatures. No Chrome Web Store download; remaining loader limits apply (no real WebKit extension engine/Service Worker fetch interception, no isolated worlds or `webRequest`/declarativeNetRequest) |
| Chrome Web Store install by extension id | ✅ (macOS 15.4 WebKit extension engine) | ❌ | The Linux port has no WebKit extension engine and no store client; extensions are added from unpacked folders or CRX files (Settings › Extensions) |
| Safari extensions (`~/Library/Safari/Extensions/*.appex` / Safari App Extensions) | ❌ | ❌ | Safari extensions are native app extensions (`NSExtension`) without a `manifest.json`; WebKitGTK has no Safari extension model, so there is nothing to load |
| Safari "Export Browsing Data" ZIP (bookmarks HTML + history JSON + passwords CSV in one file) | ✅ | 🟡 | Not read as a ZIP; unpack it and import `Bookmarks.html`, the history JSON and `Passwords.csv` one after the other — each is detected automatically |
| Search spaces JSON (`search-spaces`) | ✅ | ✅ | `spaces_export.c` (File › Import Spaces…) |
| Search settings/shortcuts transfer (`.ini`) | ✅ | ✅ | `settings_transfer.c` |

## Notes

- Everything is read locally; nothing is uploaded. SQLite databases are opened
  read-only through the system `libsqlite3.so.0` at runtime (no build
  dependency); when the library is missing the dialog says so.
- Auto-detection (`Detect automatically`) sniffs the content: `SQLite format 3`
  plus the table names (`moz_places`, `history_items`, `urls`), `bplist00`,
  `SNSS`, Netscape HTML, JSON shapes (Chrome `roots`, Firefox
  `text/x-moz-place`, history keys, Safari export `history`), CSV headers,
  transfer INI. A folder path is treated as an extension folder.
- Tests: `linux/tests/test_migration.c` covers the binary plist, Safari
  `History.db`, Safari export history JSON, Safari `Passwords.csv`, the SNSS
  session parser and the extension folder scan with fixtures under
  `linux/tests/fixtures/`; `linux/tests/ui_import_export_xvfb.sh` drives the
  real dialog through the same sources.
