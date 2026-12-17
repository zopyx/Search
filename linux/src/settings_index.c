#include "settings_index.h"

#include <string.h>

// Page descriptions live here so the sidebar, the page headers and the search
// results all say the same thing.
static const SettingsPageInfo pages[] = {
    {"general", "General",
     "Search engine, suggestions and page translation.",
     "search engine google duckduckgo bing translate language suggestions"},
    {"appearance", "Appearance",
     "Theme, new-tab backgrounds and page darkening.",
     "theme light dark system colors colorscheme newtab background gradient mural image darken light pages"},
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
    {"privacy", "Privacy",
     "Clear browsing data, popups and custom filter rules.",
     "privacy clear history cache cookies site data popup blocker custom filters"},
    {"passwords", "Passwords",
     "Saved logins in the system keyring, password filling and the password generator.",
     "passwords login keyring credentials generator csv import autofill filling forms"},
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
    {"advanced", "Advanced",
     "Proxy, translation endpoint, settings transfer and reset.",
     "advanced proxy endpoint transfer export import reset defaults settings.ini shortcuts.ini"},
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

    {"appearance.theme", "appearance", "Theme",
     "Follow the desktop, or pick light or dark.",
     "appearance light dark system colors mode"},
    {"appearance.sidebar", "appearance", "Show sidebar",
     "Keep the column of tabs visible on the left.",
     "sidebar column hide show tabs"},
    {"appearance.newtab-background", "appearance", "New tab background",
     "Plain, colour or gradient/mural preset, or a local image for blank new tabs.",
     "appearance newtab background colour color gradient mural image preset"},
    {"appearance.darken-light-pages", "appearance", "Darken pages that stay light",
     "Adds a CSS invert filter to pages while the desktop reports a light colour scheme.",
     "appearance darken light pages invert filter"},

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
    g_string_append_printf(hay, "%s %s %s %s", entry->title ? entry->title : "",
                           entry->description ? entry->description : "",
                           entry->keywords ? entry->keywords : "",
                           page && page->title ? page->title : "");
    char *lower = g_ascii_strdown(hay->str, -1);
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
    char *lower = g_ascii_strdown(query, -1);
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
