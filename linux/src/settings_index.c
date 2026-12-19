#include "settings_index.h"

#include <string.h>

#include "i18n.h"

// Page descriptions live here so the sidebar, the page headers and the search
// results all say the same thing.
static const SettingsPageInfo pages[] = {
    {"general", "General",
     "Search engine, suggestions and page translation.",
     "search engine google duckduckgo bing translate language suggestions"},
    {"appearance", "Appearance",
     "Theme, menu style, new-tab backgrounds, motion, scrollbars and glass surfaces.",
     "theme light dark system colors colorscheme newtab background gradient mural stickers sticker pack density scale image darken light pages motion reduce animation scrollbars fade overlay hidden glass translucent transparency menu hamburger standard menubar"},
    {"layout", "Sidebar & Tabs",
     "Sidebar layout, top tabs, icons-only strip and sidebar buttons.",
     "sidebar tabs layout top across icons compact collapse buttons new tab bookmarks downloads profile contrast roomy"},
    {"accessibility", "Accessibility",
     "High contrast text, larger tabs, reduced motion, focus rings and tidy tab titles.",
     "accessibility high contrast text roomier larger tabs reduced motion focus rings keyboard screen reader tidy titles clean suffixes"},
    {"omnibox", "Omnibox",
     "Address bar commands, Clean links and keyword searches.",
     "omnibox address bar commands clean links keywords site search"},
    {"profiles", "Profiles",
     "Local profiles and their separate settings, bookmarks and history.",
     "profiles accounts switch new manage local"},
    {"tabs", "Tabs",
     "Restore tabs and spaces from the last run.",
     "restore session startup reopen tabs spaces"},
    {"downloads", "Downloads",
     "Save dialogs, duplicate warnings and the downloads button.",
     "downloads folder save ask duplicates button sidebar"},
    {"updates", "Updates",
     "GitHub Releases update checks with channel and version policy, signed tarball verification, verified install and relaunch.",
     "updates update upgrade version channel beta stable target github release check download verify signature sha256 relaunch install about"},
    {"privacy", "Privacy",
     "Clear browsing data, popups and custom filter rules.",
     "privacy clear history cache cookies site data popup blocker custom filters"},
    {"passwords", "Passwords",
     "Saved logins in the system keyring, password filling and the password generator.",
     "passwords login keyring credentials generator csv import autofill filling forms"},
    {"ai", "AI",
     "Opt-in AI endpoint, model, API key and page questions, summaries and drafts.",
     "ai assistant llm model endpoint key keyring summary ask question page draft openai local ollama"},
    {"security", "Security",
     "At-rest encryption, key storage, file permissions and form security status.",
     "security vault encryption at-rest aes gcm keyring key permissions 0600 passwords forms"},
    {"adblock", "Ad Blocking",
     "Filter lists, paused sites and per-tab diagnostics.",
     "adblock ads trackers filter lists paused exceptions diagnostics"},
    {"sites", "Site permissions",
     "Camera, microphone, notification and blocking exceptions per site.",
     "sites permissions camera microphone notifications exceptions"},
    {"bookmarks", "Bookmarks",
     "Bookmarks bar, bar style and bookmark import/export.",
     "bookmarks bar folders import export html"},
    {"keyboard", "Keyboard & Mouse",
     "Shortcut keys, space number keys and the link peek modifier.",
     "keyboard mouse shortcuts keys peek modifier space numbers"},
    {"autofill", "Autofill",
     "Saved addresses and payment cards in the system keyring.",
     "autofill address addresses payment card cards keyring forms fill"},
    {"developer", "Developer",
     "Web Inspector, Developer Mode and diagnostics.",
     "developer web inspector devtools diagnostics user agent"},
    {"extensions", "Extensions",
     "Load unpacked Chrome-style extensions, CRX packages, permissions and content scripts.",
     "extensions addons chrome web store unpacked crx manifest permissions content scripts native messaging"},
    {"advanced", "Advanced",
     "Proxy, translation endpoint, settings transfer and reset.",
     "advanced proxy endpoint transfer export import reset defaults settings.ini shortcuts.ini"},
    {"integration", "Integration",
     "Default browser registration, desktop notifications, mailto handler and macOS-only services.",
     "integration desktop default browser xdg mime handler notification macos icloud handoff services mailto webmail email"},
};

static const SettingsEntry entries[] = {
    {"general.engine", "general", "Search engine",
     "Where words typed in the field go.",
     "google duckduckgo bing ecosia startpage kagi brave qwant address bar"},
    {"general.suggest", "general", "Suggestions from the search engine",
     "Send what you type to the search engine for live suggestions. Off by default, never in private tabs.",
     "autocomplete opensearch live suggestions field"},
    {"general.translate-enabled", "general", "Enable page translation",
     "Right-click the page for Translate to; the page text is sent to the translation service.",
     "translate translator language context menu"},
    {"general.translate-target", "general", "Translate to",
     "Target language in the page context menu's Translate to submenu.",
     "translate language german french spanish italian dutch polish russian chinese"},

    {"integration.default-browser", "integration", "Default browser",
     "Install the .desktop entry and register http, https and text/html with xdg-mime and xdg-settings.",
     "integration desktop default browser xdg mime handler http https html web"},
    {"integration.notifications", "integration", "Download notifications",
     "Show a desktop notification through GNotification when a download finishes.",
     "integration desktop notifications gnotification download complete"},
    {"integration.mailto", "integration", "Handle mailto: links",
     "Register Search as the desktop mailto handler and open mailto links in a webmail compose URL or with xdg-email.",
     "integration mailto email webmail handler xdg-email gmail outlook fastmail compose links"},
    {"integration.webmail-url", "integration", "Webmail URL",
     "Compose URL template with {to}, {subject}, {body}, {cc} and {bcc} for mailto links; empty uses xdg-email.",
     "integration webmail mailto url template compose gmail outlook fastmail xdg-email"},
    {"integration.services", "integration", "macOS-only services",
     "iCloud sync, Handoff, Messages codes, Apple Passwords, App Store and the Mac updater are not available on Linux.",
     "integration macos icloud handoff messages apple passwords app store updater unavailable services"},

    {"appearance.theme", "appearance", "Theme",
     "Follow the desktop, or pick light or dark.",
     "appearance light dark system colors mode"},
    {"appearance.sidebar", "appearance", "Show sidebar",
     "Keep the column of tabs visible on the left.",
     "sidebar column hide show tabs"},
    {"appearance.newtab-background", "appearance", "New tab background",
     "Plain, colour, gradient, mural, stickers or a local image for blank new tabs.",
     "appearance newtab background colour color gradient mural stickers sticker pack image preset"},
    {"appearance.newtab-stickers", "appearance", "Sticker packs",
     "Ten packs of die-cut stickers drawn on the blank new tab, with sticker density and scale sliders.",
     "appearance newtab stickers sticker packs density scale space roadtrip ocean jungle street food retro tech weather music wonders search"},
    {"appearance.darken-light-pages", "appearance", "Darken pages that stay light",
     "Adds a CSS invert filter to pages while the desktop reports a light colour scheme.",
     "appearance darken light pages invert filter"},
    {"appearance.reduce-motion", "appearance", "Reduce motion",
     "Turn off CSS transitions and GTK revealer animations.",
     "appearance motion reduce animation transitions revealer instant"},
    {"appearance.scrollbars", "appearance", "Scrollbars",
     "System default, thin auto-hide overlay scrollbars, or hidden scrollbars.",
     "appearance scrollbars scrollbar fade overlay hidden auto hide thin"},
    {"appearance.glass", "appearance", "Translucent glass surfaces",
     "GTK CSS alpha tints for window chrome on a compositing display.",
     "appearance glass translucent transparency alpha compositor blur"},
    {"appearance.menu-style", "appearance", "Standard menu bar",
     "Show File, Edit, View and Help in a menu bar at the top of the window instead of the hamburger button.",
     "appearance menu menu-style hamburger button standard menu bar menubar file edit view help"},
    {"layout.fullscreen-hide-sidebar", "layout", "Hide sidebar in full screen",
     "Full screen (F11) hides the sidebar or top tab strip; Esc leaves full screen.",
     "layout fullscreen full screen f11 hide sidebar top tabs esc"},

    {"layout.language", "layout", "Sidebar & Tabs layout",
     "Sidebar on the left or tabs across the top; compact icons-only sidebar strip.",
     "layout sidebar top tabs across icons only compact collapse"},
    {"layout.buttons", "layout", "Sidebar buttons",
     "Show or hide the New tab, Bookmarks, Downloads and Profile buttons.",
     "layout sidebar buttons new tab bookmarks downloads profile"},
    {"layout.contrast", "layout", "High-contrast tab titles and roomier tabs",
     "Stronger tab title colours and taller, more padded tab rows.",
     "layout tabs contrast roomy title density"},

    {"accessibility.high-contrast", "accessibility", "High-contrast text",
     "Use stronger text colours across the window, settings and tab list.",
     "accessibility high contrast text colours contrast tab titles"},
    {"accessibility.roomy-tabs", "accessibility", "Larger, roomier tabs",
     "Taller, more padded tab rows and top tabs with a little more space around each title.",
     "accessibility larger tabs roomier density size spacing"},
    {"accessibility.reduced-motion", "accessibility", "Reduced motion",
     "Turn off sidebar, panel and popover animations.",
     "accessibility reduced motion animations transitions movement"},
    {"accessibility.focus-rings", "accessibility", "Visible focus rings",
     "Draw a strong focus outline around the control that has keyboard focus.",
     "accessibility focus ring keyboard outline visible navigation"},
    {"accessibility.tidy-titles", "accessibility", "Tidy tab titles",
     "Trim whitespace, unread counters and noisy site suffixes such as \" - YouTube\" from tab titles, and shorten very long titles.",
     "accessibility tidy titles tab title trim suffix youtube clean shorten length"},

    {"omnibox.commands", "omnibox", "Address bar commands",
     "Words typed whole in the field run app commands such as priv tab or settings.",
     "omnibox commands address bar words priv tab settings history downloads"},
    {"omnibox.clean-links", "omnibox", "Clean links",
     "Remove tracking parameters when opening or copying links.",
     "omnibox clean links tracking utm copy"},
    {"omnibox.keywords", "omnibox", "Keyword searches",
     "Type @name words in the field to search a site.",
     "omnibox keywords site search @"},

    {"profiles.local", "profiles", "Local profiles",
     "Each profile has its own bookmarks, history, settings and keyring namespace.",
     "profiles create manage switch local"},

    {"tabs.restore-session", "tabs", "Restore tabs and spaces",
     "Bring back the last run's tabs when Search starts.",
     "restore session startup reopen tabs spaces"},
    {"tabs.sleep", "tabs", "Put inactive tabs to sleep",
     "Unload inactive tabs after the idle time or loaded-tab limit.",
     "tabs sleep memory unload inactive keep awake"},
    {"downloads.tab-sleep", "downloads", "Tab memory limits",
     "Minutes before an inactive tab sleeps and the most loaded tabs.",
     "tabs sleep minutes loaded limit memory"},

    {"autofill.addresses", "autofill", "Addresses and payment cards",
     "Saved addresses and cards live in the desktop keyring and fill on click.",
     "autofill addresses payment cards keyring fill forms"}

    ,{"downloads.warn-duplicates", "downloads", "Warn before downloading again",
     "Ask before saving the same address a second time.",
     "downloads duplicates warning same file"},
    {"downloads.ask-where", "downloads", "Ask where to save each file",
     "A save dialog for every download instead of the downloads folder.",
     "downloads save dialog folder ask"},
    {"downloads.remember-folder", "downloads", "Remember last folder",
     "Start the save dialog in the folder picked last.",
     "downloads save dialog last folder"},
    {"downloads.always-show-button", "downloads", "Always show downloads button",
     "Keep the Downloads button in the sidebar even with an empty list.",
     "downloads button sidebar panel always"},
    {"downloads.screenshots", "downloads", "Show screenshots in Downloads",
     "List screenshots from your desktop's screenshot folder at the top of the Downloads panel.",
     "screenshots screenshot capture desktop folder downloads list"},

    {"updates.check", "updates", "Check for updates automatically",
     "Ask GitHub Releases for a newer linux-v* release at startup and on the interval.",
     "updates check automatic github release version"},
    {"updates.interval", "updates", "Check interval",
     "Hours between automatic update checks (1 to 168).",
     "updates interval hours frequency schedule"},
    {"updates.channel", "updates", "Update channel",
     "Stable offers final releases only; Beta also offers prereleases.",
     "updates channel beta prerelease stable release train"},
    {"updates.target", "updates", "Target version",
     "Empty offers the newest release in the channel; an exact version pins the offer.",
     "updates target version pin exact version"},
    {"updates.require-signature", "updates", "Require signed checksums",
     "Verify the Ed25519 signature of the release checksum with the built-in release key before saving or installing.",
     "updates signature ed25519 signed checksum verify policy"},
    {"updates.check-now", "updates", "Check now",
     "Check GitHub Releases immediately for a newer Linux build matching the channel and target policy.",
     "updates check now manual button"},
    {"updates.download", "updates", "Download tarball",
     "Download the x86_64 tarball to Downloads and verify its Ed25519-signed SHA-256 checksum.",
     "updates download tarball sha256 verify checksum signature release asset"},
    {"updates.install", "updates", "Install update",
     "Unpack the verified tarball into the user install folder and switch the current version.",
     "updates install update verified unpack user folder"},
    {"updates.relaunch", "updates", "Relaunch Search",
     "Start Search again after saving the session, from the installed update when one is ready.",
     "updates relaunch restart restart search install"},
    {"general.take-screenshot", "general", "Take Screenshot (Ctrl+Shift+P)",
     "Saves a PNG of the visible page to Downloads and lists it there.",
     "screenshot capture snapshot save png downloads image page"},

    {"privacy.clear", "privacy", "Clear browsing data",
     "Remove history, cache, cookies and site data, and the downloads list.",
     "clear history cache cookies site data downloads delete privacy"},
    {"privacy.popups", "privacy", "Block popups",
     "Stops script-opened popups. A bar over the page says when one was blocked.",
     "popup blocker windows script"},
    {"privacy.custom-filters", "privacy", "Apply custom filters",
     "Uses your own rules alongside the tracker list.",
     "custom filters adblock rules experimental"},
    {"privacy.custom-rules", "privacy", "Custom filter rules",
     "Add, remove or import your own filter rules.",
     "custom filter rules list import adblock"},

    {"passwords.saved", "passwords", "Saved logins",
     "Search, copy, edit or delete logins stored in the system keyring; fill saved logins on sign-in forms.",
     "passwords manager keyring login credentials fill autofill"},
    {"passwords.add", "passwords", "Add or edit password",
     "Save a login for a site with the built-in password generator.",
     "add edit password login generator"},
    {"passwords.import", "passwords", "Import passwords",
     "Import saved logins from a browser CSV export.",
     "passwords csv import login"},

    {"ai.enable", "ai", "Enable AI features",
     "Off by default. When on, ask about a page, summarize it or draft from it with the configured endpoint.",
     "ai assistant enable toggle ask summarize draft page llm"},
    {"ai.endpoint", "ai", "AI endpoint",
     "OpenAI-compatible base URL; https, or http on this machine. Page text is sent here when you ask.",
     "ai endpoint url openai compatible ollama lm studio server"},
    {"ai.model", "ai", "AI model",
     "Model name sent in chat completions requests.",
     "ai model name llm"},
    {"ai.key", "ai", "API key",
     "Kept in the system keyring for this endpoint, never in settings.ini or logs. Optional for local endpoints.",
     "ai key token api keyring secret password"},
    {"ai.local-engine", "ai", "Run on this device (llama.cpp)",
     "Runs the pinned Qwen3 1.7B model on this machine through the local llama.cpp engine; the model and engine are downloaded and checked.",
     "ai local engine llama cpp model qwen on device download 1.7b"},
    {"security.at-rest", "security", "Encrypt browser data at rest",
     "Seals history.jsonl, session.ini, the closed-tab list, bookmarks.ini and settings.ini with AES-256-GCM using a key in the system keyring or a 0600 key file.",
     "security vault encryption at-rest aes gcm history session closed tabs bookmarks settings keyring"},
    {"security.secure-input", "security", "Secure input",
     "Keyboard grab on X11 or compositor input isolation on Wayland while a password field has focus in the active tab; XRecord/XInput2 raw-event listeners are not blocked.",
     "security secure input password field keyboard grab x11 wayland keylogger"},
    {"security.status", "security", "Vault & Security Status",
     "Shows encryption, key storage, secure input, file permissions, keyring passwords and form hardening status.",
     "security vault status indicator permissions 0600 keyring password fields form secure input"},

    {"adblock.block-ads", "adblock", "Block trackers and ads",
     "Master switch for the compiled filter lists; per-site exceptions and lists are below.",
     "tracker ads blocking filter block ads master switch"},
    {"adblock.lists", "adblock", "Filter lists",
     "Built-in and subscribed Adblock Plus lists, updated on demand.",
     "adblock filter lists subscription update rules"},
    {"adblock.paused", "adblock", "Paused sites",
     "Sites where blocking is off; includes subdomains.",
     "adblock paused sites exceptions broken page disable"},
    {"adblock.diagnostics", "adblock", "Open tabs",
     "What each tab has attached now and how many lists and rules apply.",
     "adblock diagnostics tabs rules lists"},

    {"sites.exceptions", "sites", "Site permissions",
     "Sites with saved permission decisions or a tracker-blocking exception.",
     "sites permissions camera microphone notifications exceptions reset"},

    {"bookmarks.bar", "bookmarks", "Bookmarks bar",
     "Show the bookmarks bar above the page (Ctrl+Shift+M toggles it too).",
     "bookmarks bar show hide"},
    {"bookmarks.style", "bookmarks", "Bar style",
     "Bookmarks on the bar as titles, or as compact letters.",
     "bookmarks bar style titles icons letters"},
    {"bookmarks.transfer", "bookmarks", "Import and export",
     "Netscape bookmark HTML for Chrome, Firefox, Safari and Search, or a copy of the bookmark file.",
     "bookmarks import export html file"},

    {"keyboard.space-numbers", "keyboard", "Space number keys",
     "What the number row jumps to while its modifier is held.",
     "keyboard shortcuts space numbers ctrl alt tabs"},
    {"keyboard.peek", "keyboard", "Link peek modifier",
     "Hold it over a link to see where it goes.",
     "keyboard mouse link peek modifier shift alt ctrl super"},
    {"keyboard.peek-click", "keyboard", "Peek at a link",
     "Modified click or middle-click that opens a link in a panel over the page; Escape closes it.",
     "keyboard mouse link peek panel preview shift-click ctrl-click alt-click "
     "alt+shift-click alt+ctrl-click option-shift option-command middle-click"},
    {"keyboard.peek-mission", "keyboard", "Mission Control for peeks",
     "Show every peek in a whole-window overview grouped by owner tab.",
     "keyboard mouse link peek mission control overview every peek"},
    {"keyboard.go-to-selection", "keyboard", "Go to selected address",
     "Right-click selected text on a page: when it is an address, or has one in it, Go to … sits above Search the Web and opens it in a new tab.",
     "keyboard mouse right-click context menu contextmenu go to selected address selection url domain link"},
    {"keyboard.shortcuts", "keyboard", "Shortcuts",
     "Click a shortcut to record a new one, or reset it to its default key.",
     "keyboard shortcuts keys commands record reset"},

    {"developer.inspector", "developer", "Web Inspector",
     "WebKit developer extras on every page: Inspect Element, Web Inspector and Console.",
     "developer web inspector devtools inspect console"},
    {"developer.local", "developer", "Developer Mode on local sites",
     "localhost, private addresses and .test start in Developer Mode.",
     "developer mode local sites localhost"},
    {"developer.diagnostics", "developer", "Diagnostics",
     "WebKitGTK version, Developer Mode on this site and the User-Agent.",
     "developer diagnostics version user agent"},
    {"developer.scripting", "developer", "Scripting API",
     "Read-only Unix-socket API for scripts: windows, tabs, profiles and switching the profile in front.",
     "developer scripting api socket script windows tabs profiles automation applescript search-script"},
    {"developer.agent", "developer", "Let coding agents use Search",
     "Coding agents may use the open browser through linux/search-mcp after asking in the window; read and navigation only on Linux.",
     "developer agent coding agents mcp search-mcp claude codex agent socket consent"},

    {"advanced.proxy", "advanced", "Proxy",
     "Empty follows the desktop's own. Enter applies a new address.",
     "advanced network proxy http host port"},
    {"advanced.translation-endpoint", "advanced", "Translation endpoint",
     "Google Translate gtx endpoint template with {lang} and {q}.",
     "advanced translate endpoint template url google"},
    {"advanced.transfer", "advanced", "Settings transfer",
     "Export or import settings.ini and shortcuts.ini as one file.",
     "advanced export import backup transfer settings.ini shortcuts.ini file"},
    {"advanced.reset", "advanced", "Reset all settings",
     "Put every setting and shortcut back to its default.",
     "advanced reset defaults restore clear all settings shortcuts"},

    {"extensions.load", "extensions", "Load unpacked extension",
     "Pick a folder with manifest.json; its permissions are shown before anything is added.",
     "extensions unpacked load folder manifest json permissions content script popup"},
    {"extensions.crx", "extensions", "Install from CRX",
     "Unpack a CRX2/CRX3 package after container, key-id and RSA/ECDSA signature verification.",
     "extensions crx chrome web store package install signature sha256"},
    {"extensions.installed", "extensions", "Installed extensions",
     "Enable, disable, reload, remove or open popup/options pages of installed extensions.",
     "extensions list installed enable disable toggle reload remove popup options"},
    {"extensions.limits", "extensions", "Extension engine limits",
     "The port uses its own loader because WebKitGTK 2.54.5 here has ENABLE_WK_WEB_EXTENSIONS=OFF: no engine Service Worker/fetch interception, isolated worlds or webRequest.",
     "extensions webkit web extension engine limits unsupported background service worker native messaging chrome-extension scripting alarms"},
};

const SettingsPageInfo *settings_index_pages(gsize *count) {
    if (count != NULL) *count = G_N_ELEMENTS(pages);
    return pages;
}

const SettingsPageInfo *settings_index_page(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(pages); i++) {
        if (strcmp(pages[i].id, id) == 0) return &pages[i];
    }
    return NULL;
}

const SettingsEntry *settings_index_entries(gsize *count) {
    if (count != NULL) *count = G_N_ELEMENTS(entries);
    return entries;
}

const SettingsEntry *settings_index_entry(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(entries); i++) {
        if (strcmp(entries[i].id, id) == 0) return &entries[i];
    }
    return NULL;
}

static gboolean entry_matches_tokens(const SettingsEntry *entry, char **tokens) {
    if (tokens == NULL) return TRUE;
    const SettingsPageInfo *page = settings_index_page(entry->page);
    GString *hay = g_string_new(NULL);
    // English text plus the German catalogue text, so searching finds an entry
    // under either language ("theme" and "Design", "sidebar" and "Seitenleiste").
    g_string_append_printf(hay, "%s %s %s %s %s %s %s %s", entry->title ? entry->title : "",
                           entry->description ? entry->description : "",
                           entry->keywords ? entry->keywords : "",
                           page && page->title ? page->title : "",
                           i18n_tr(entry->title ? entry->title : ""),
                           i18n_tr(entry->description ? entry->description : ""),
                           page && page->title ? i18n_tr(page->title) : "",
                           page && page->description ? i18n_tr(page->description) : "");
    char *lower = g_utf8_strdown(hay->str, -1);
    g_string_free(hay, TRUE);
    gboolean ok = TRUE;
    for (gsize i = 0; tokens != NULL && tokens[i] != NULL; i++) {
        if (strstr(lower, tokens[i]) == NULL) {
            ok = FALSE;
            break;
        }
    }
    g_free(lower);
    return ok;
}

static char **query_tokens(const char *query) {
    if (query == NULL) return NULL;
    // g_utf8_strdown, not g_ascii_strdown: "Änderungen" must match "änderungen".
    char *lower = g_utf8_strdown(query, -1);
    char **split = g_strsplit_set(lower, " \t\r\n", -1);
    GPtrArray *tokens = g_ptr_array_new_with_free_func(g_free);
    for (gsize i = 0; split != NULL && split[i] != NULL; i++) {
        if (split[i][0] == '\0') continue;
        g_ptr_array_add(tokens, g_strdup(split[i]));
    }
    g_strfreev(split);
    g_free(lower);
    if (tokens->len == 0) {
        g_ptr_array_free(tokens, TRUE);
        return NULL;
    }
    g_ptr_array_add(tokens, NULL);
    return (char **)g_ptr_array_free(tokens, FALSE);
}

GPtrArray *settings_index_search(const char *query) {
    gboolean empty_query = TRUE;
    if (query != NULL) {
        for (const char *p = query; *p != '\0'; p++) {
            if (!g_ascii_isspace(*p)) {
                empty_query = FALSE;
                break;
            }
        }
    }
    char **tokens = empty_query ? NULL : query_tokens(query);
    GPtrArray *out = g_ptr_array_new();
    for (gsize i = 0; i < G_N_ELEMENTS(entries); i++) {
        if (empty_query || (tokens != NULL && entry_matches_tokens(&entries[i], tokens))) {
            g_ptr_array_add(out, (gpointer)&entries[i]);
        }
    }
    g_strfreev(tokens);
    return out;
}

gboolean settings_index_matches(const char *id, const char *query) {
    const SettingsEntry *entry = settings_index_entry(id);
    if (entry == NULL) return FALSE;
    if (query == NULL) return TRUE;
    gboolean empty = TRUE;
    for (const char *p = query; *p != '\0'; p++) {
        if (!g_ascii_isspace(*p)) {
            empty = FALSE;
            break;
        }
    }
    if (empty) return TRUE;
    char **tokens = query_tokens(query);
    gboolean ok = entry_matches_tokens(entry, tokens);
    g_strfreev(tokens);
    return ok;
}
