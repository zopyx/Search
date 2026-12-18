#include "menu.h"

#include <string.h>

#include "i18n.h"

static const MenuItem menu_table[] = {
    // ── File ────────────────────────────────────────────────────────────
    { MENU_FILE, "new-tab", "New Tab", "<Control>t", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "new-private-tab", "New Private Tab", "<Control><Shift>n", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "new-window", "New Window", "<Control>n", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "new-profile", "New Profile…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "manage-profiles", "Manage Profiles…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "new-space", "New Space", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "reopen-tab", "Reopen Closed Tab", "<Control><Shift>t", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_FILE, "open-address", "Open Address…", "<Control>l", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "open-file", "Open File…", "<Control>o", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "import", "Import…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "import-bookmarks", "Import Bookmarks (HTML)…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "import-spaces", "Import Spaces…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_FILE, NULL, "Export", NULL, MENU_ITEM_SUBMENU, "export" },
    { MENU_FILE, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_FILE, "close-tab", "Close Tab", "<Control>w", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "close-window", "Close Window", "<Control><Shift>w", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_FILE, "print", "Print…", "<Control>p", MENU_ITEM_ACTION, NULL },
    { MENU_FILE, "take-screenshot", "Take Screenshot", NULL, MENU_ITEM_ACTION, NULL },

    // ── Edit ────────────────────────────────────────────────────────────
    { MENU_EDIT, "undo", "Undo", "<Control>z", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "redo", "Redo", "<Control><Shift>z", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EDIT, "cut", "Cut", "<Control>x", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "copy", "Copy", "<Control>c", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "paste", "Paste", "<Control>v", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "paste-match", "Paste and Match Style", "<Control><Alt><Shift>v", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EDIT, "select-all", "Select All", "<Control>a", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EDIT, "find", "Find on Page…", "<Control>f", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "find-next", "Find Next", "<Control>g", MENU_ITEM_ACTION, NULL },
    { MENU_EDIT, "find-previous", "Find Previous", "<Control><Shift>g", MENU_ITEM_ACTION, NULL },

    // ── View ────────────────────────────────────────────────────────────
    { MENU_VIEW, "show-sidebar", "Show Sidebar", "<Control><Shift>s", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "hide-sidebar", "Hide Sidebar", "<Control>s", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "compact-sidebar", "Compact Sidebar (Icons Only)", NULL, MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "tabs-on-top", "Tabs Across the Top", NULL, MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, NULL, "Appearance", NULL, MENU_ITEM_SUBMENU, "appearance" },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "zoom-in", "Zoom In", "<Control>equal", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "zoom-out", "Zoom Out", "<Control>minus", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "actual-size", "Actual Size", "<Control>0", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "reload", "Reload Page", "<Control>r", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "reload-origin", "Reload Page From Origin", "<Control><Alt>r", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "reader", "Reading Mode", "<Control><Shift>r", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "page-outline", "Page Outline", "<Control><Shift>o", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "auto-scroll", "AutoScroll", "<Control><Shift>a", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "hide-elements", "Hide Elements…", "<Control><Shift>h", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "hidden-on-site", "Hidden on This Site…", "<Control><Shift>u", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "site-settings", "Site Settings…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, NULL, "Side Panel", NULL, MENU_ITEM_SUBMENU, "side-panel" },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "summarize-page", "Summarize Page", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "ask-about-page", "Ask About This Page…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "draft-from-page", "Draft from Page", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "web-inspector", "Web Inspector", "<Control><Shift>i", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "javascript-console", "JavaScript Console", "<Control><Shift>j", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "inspect-element", "Inspect Element", "<Control><Alt>c", MENU_ITEM_ACTION, NULL },
    { MENU_VIEW, "developer-mode", "Developer Mode", "<Control><Alt><Shift>i", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "full-screen", "Full Screen", "F11", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "float-video", "Float Video (Picture in Picture)", "<Control><Shift>p", MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_VIEW, "block-ads", "Block Trackers and Ads", NULL, MENU_ITEM_CHECK, NULL },
    { MENU_VIEW, "restore-session", "Restore Tabs and Spaces", NULL, MENU_ITEM_CHECK, NULL },

    { MENU_APPEARANCE, "theme", "System", NULL, MENU_ITEM_RADIO, "system" },
    { MENU_APPEARANCE, "theme", "Light", NULL, MENU_ITEM_RADIO, "light" },
    { MENU_APPEARANCE, "theme", "Dark", NULL, MENU_ITEM_RADIO, "dark" },

    // ── View › Side Panel ───────────────────────────────────────────────
    { MENU_SIDE_PANEL, "side-panel-current", "Open Current Page in Side Panel", "<Control><Shift>e", MENU_ITEM_ACTION, NULL },
    { MENU_SIDE_PANEL, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_SIDE_PANEL, "side-panel-claude", "Claude", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_SIDE_PANEL, "side-panel-chatgpt", "ChatGPT", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_SIDE_PANEL, "side-panel-gemini", "Gemini", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_SIDE_PANEL, "side-panel-perplexity", "Perplexity", NULL, MENU_ITEM_ACTION, NULL },

    // ── File › Export ───────────────────────────────────────────────────
    { MENU_EXPORT, "export-bookmarks-html", "Bookmarks as HTML (Netscape)…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, "export-bookmarks-file", "Bookmarks as Bookmark File (.ini)…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EXPORT, "export-history-html", "History as HTML…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, "export-history-json", "History as JSON…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EXPORT, "export-spaces", "Spaces (JSON)…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, "export-settings", "Settings and Shortcuts…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_EXPORT, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_EXPORT, "export-all", "Everything to a Folder…", NULL, MENU_ITEM_ACTION, NULL },

    // ── Tabs ────────────────────────────────────────────────────────────
    { MENU_TABS, "split-view", "Open in Split View", "<Control><Alt>n", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "separate-split", "Separate Split Tabs", "<Control><Alt><Shift>n", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_TABS, "previous-tab", "Previous Tab", "<Control><Shift>bracketleft", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "next-tab", "Next Tab", "<Control><Shift>bracketright", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "switch-tab", "Switch to Tab…", "<Control>k", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_TABS, "duplicate-tab", "Duplicate Tab", "<Control><Shift>d", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "copy-address", "Copy Address", "<Control><Shift>c", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "copy-clean-link", "Copy Clean Link", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "paste-and-go", "Paste and Go", "<Control><Shift>v", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_TABS, "focus-left-pane", "Focus Left Pane", "<Control><Alt>Left", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "focus-right-pane", "Focus Right Pane", "<Control><Alt>Right", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, "close-pane", "Close Focused Pane", "<Control><Alt>w", MENU_ITEM_ACTION, NULL },
    { MENU_TABS, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_TABS, NULL, "Go to Tab", NULL, MENU_ITEM_SUBMENU, "goto-tab" },
    { MENU_TABS, NULL, "Go to Space", NULL, MENU_ITEM_SUBMENU, "goto-space" },

    { MENU_GOTO_TAB, "goto-tab-1", "Tab 1", "<Control>1", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-2", "Tab 2", "<Control>2", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-3", "Tab 3", "<Control>3", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-4", "Tab 4", "<Control>4", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-5", "Tab 5", "<Control>5", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-6", "Tab 6", "<Control>6", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-7", "Tab 7", "<Control>7", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-8", "Tab 8", "<Control>8", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_TAB, "goto-tab-9", "Tab 9", "<Control>9", MENU_ITEM_ACTION, NULL },

    { MENU_GOTO_SPACE, "goto-space-1", "Space 1", "<Alt>1", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-2", "Space 2", "<Alt>2", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-3", "Space 3", "<Alt>3", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-4", "Space 4", "<Alt>4", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-5", "Space 5", "<Alt>5", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-6", "Space 6", "<Alt>6", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-7", "Space 7", "<Alt>7", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-8", "Space 8", "<Alt>8", MENU_ITEM_ACTION, NULL },
    { MENU_GOTO_SPACE, "goto-space-9", "Space 9", "<Alt>9", MENU_ITEM_ACTION, NULL },

    // ── Bookmarks ───────────────────────────────────────────────────────
    { MENU_BOOKMARKS, "bookmark-this-page", "Bookmark This Page", "<Control>d", MENU_ITEM_CHECK, NULL },
    { MENU_BOOKMARKS, "show-bookmarks", "Show Bookmarks", "<Control><Shift>b", MENU_ITEM_CHECK, NULL },
    { MENU_BOOKMARKS, "bookmarks-bar", "Show Bookmarks Bar", "<Control><Shift>m", MENU_ITEM_CHECK, NULL },

    // ── History ─────────────────────────────────────────────────────────
    { MENU_HISTORY, "back", "Back", "<Control>bracketleft", MENU_ITEM_ACTION, NULL },
    { MENU_HISTORY, "forward", "Forward", "<Control>bracketright", MENU_ITEM_ACTION, NULL },
    { MENU_HISTORY, NULL, NULL, NULL, MENU_ITEM_SEPARATOR, NULL },
    { MENU_HISTORY, "show-history", "Show History", "<Control>y", MENU_ITEM_CHECK, NULL },
    { MENU_HISTORY, "show-downloads", "Show Downloads", "<Control>j", MENU_ITEM_CHECK, NULL },

    // ── Window ──────────────────────────────────────────────────────────
    { MENU_WINDOW, "minimize", "Minimize", "<Control>m", MENU_ITEM_ACTION, NULL },
    { MENU_WINDOW, "zoom-window", "Zoom", NULL, MENU_ITEM_ACTION, NULL },

    // ── Help ────────────────────────────────────────────────────────────
    { MENU_HELP, "whats-new", "What's New…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_HELP, "welcome", "Welcome to Search…", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_HELP, "shortcuts", "Keyboard Shortcuts", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_HELP, "relaunch", "Relaunch Search", NULL, MENU_ITEM_ACTION, NULL },
    { MENU_HELP, "about", "About Search", NULL, MENU_ITEM_ACTION, NULL },

    // ── Directly in the root menu ───────────────────────────────────────
    { MENU_TOP, "settings", "Settings…", "<Control>comma", MENU_ITEM_ACTION, NULL },
    { MENU_TOP, "quit", "Quit", "<Control>q", MENU_ITEM_ACTION, NULL },
};

static const MenuSection top_sections[] = {
    MENU_FILE, MENU_EDIT, MENU_VIEW, MENU_TABS,
    MENU_BOOKMARKS, MENU_HISTORY, MENU_WINDOW, MENU_HELP,
};

const MenuItem *menu_items(gsize *count) {
    if (count) *count = G_N_ELEMENTS(menu_table);
    return menu_table;
}

const MenuItem *menu_item_find(const char *action) {
    if (action == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(menu_table); i++) {
        if (menu_table[i].action && strcmp(menu_table[i].action, action) == 0) return &menu_table[i];
    }
    return NULL;
}

const char *menu_section_title(MenuSection section) {
    switch (section) {
    case MENU_FILE: return i18n_tr("File");
    case MENU_EDIT: return i18n_tr("Edit");
    case MENU_VIEW: return i18n_tr("View");
    case MENU_TABS: return i18n_tr("Tabs");
    case MENU_BOOKMARKS: return i18n_tr("Bookmarks");
    case MENU_HISTORY: return i18n_tr("History");
    case MENU_WINDOW: return i18n_tr("Window");
    case MENU_HELP: return i18n_tr("Help");
    default: return NULL;
    }
}

static gboolean is_web(const MenuContext *ctx) {
    return ctx->web_page;
}

static gboolean tab_number(const char *action) {
    // "goto-tab-N" -> N (1..9), else 0
    if (g_str_has_prefix(action, "goto-tab-") && action[9] >= '1' && action[9] <= '9' && action[10] == '\0')
        return TRUE;
    return FALSE;
}

static gboolean space_number(const char *action) {
    // "goto-space-N" -> N (1..9)
    if (g_str_has_prefix(action, "goto-space-") && action[11] >= '1' && action[11] <= '9' &&
        action[12] == '\0')
        return TRUE;
    return FALSE;
}

gboolean menu_item_enabled(const MenuItem *item, const MenuContext *ctx) {
    if (item == NULL || ctx == NULL || item->action == NULL) return FALSE;
    const char *a = item->action;
    if (strcmp(a, "new-tab") == 0 || strcmp(a, "new-private-tab") == 0 || strcmp(a, "new-window") == 0 ||
        strcmp(a, "new-profile") == 0 || strcmp(a, "manage-profiles") == 0 ||
        strcmp(a, "export-spaces") == 0 || strcmp(a, "import-spaces") == 0 ||
        strcmp(a, "import") == 0 || strcmp(a, "export-bookmarks-html") == 0 ||
        strcmp(a, "export-bookmarks-file") == 0 || strcmp(a, "export-history-html") == 0 ||
        strcmp(a, "export-history-json") == 0 || strcmp(a, "export-settings") == 0 ||
        strcmp(a, "export-all") == 0 || strcmp(a, "whats-new") == 0 || strcmp(a, "welcome") == 0 ||
        strcmp(a, "new-space") == 0 || strcmp(a, "open-file") == 0 || strcmp(a, "import-bookmarks") == 0 ||
        strcmp(a, "close-window") == 0 || strcmp(a, "show-sidebar") == 0 || strcmp(a, "hide-sidebar") == 0 ||
        strcmp(a, "side-panel-claude") == 0 || strcmp(a, "side-panel-chatgpt") == 0 ||
        strcmp(a, "side-panel-gemini") == 0 || strcmp(a, "side-panel-perplexity") == 0 ||
        strcmp(a, "compact-sidebar") == 0 || strcmp(a, "tabs-on-top") == 0 ||
        strcmp(a, "full-screen") == 0 || strcmp(a, "block-ads") == 0 || strcmp(a, "restore-session") == 0 ||
        strcmp(a, "show-bookmarks") == 0 || strcmp(a, "bookmarks-bar") == 0 || strcmp(a, "show-history") == 0 ||
        strcmp(a, "show-downloads") == 0 || strcmp(a, "paste-and-go") == 0 ||
        strcmp(a, "minimize") == 0 || strcmp(a, "zoom-window") == 0 ||
        strcmp(a, "shortcuts") == 0 || strcmp(a, "relaunch") == 0 || strcmp(a, "about") == 0 || strcmp(a, "settings") == 0 ||
        strcmp(a, "quit") == 0)
        return TRUE;
    if (strcmp(a, "reopen-tab") == 0) return ctx->closed_tabs;
    if (strcmp(a, "open-address") == 0 || strcmp(a, "close-tab") == 0 || strcmp(a, "duplicate-tab") == 0 ||
        strcmp(a, "copy-address") == 0 || strcmp(a, "copy-clean-link") == 0)
        return ctx->has_tab;
    if (strcmp(a, "side-panel-current") == 0) return is_web(ctx) && !ctx->private_tab;
    if (strcmp(a, "print") == 0 || strcmp(a, "undo") == 0 || strcmp(a, "redo") == 0 ||
        strcmp(a, "cut") == 0 || strcmp(a, "copy") == 0 || strcmp(a, "paste") == 0 ||
        strcmp(a, "paste-match") == 0 || strcmp(a, "select-all") == 0 || strcmp(a, "find") == 0 ||
        strcmp(a, "reader") == 0 || strcmp(a, "page-outline") == 0 || strcmp(a, "auto-scroll") == 0 ||
        strcmp(a, "hide-elements") == 0 || strcmp(a, "site-settings") == 0)
        return is_web(ctx);
    if (strcmp(a, "take-screenshot") == 0) return ctx->has_tab;
    // A private tab writes no bookmark and changes no saved hide rules.
    if (strcmp(a, "bookmark-this-page") == 0 || strcmp(a, "hidden-on-site") == 0)
        return is_web(ctx) && !ctx->private_tab;
    if (strcmp(a, "find-next") == 0 || strcmp(a, "find-previous") == 0) return is_web(ctx) && ctx->find_open;
    if (strcmp(a, "summarize-page") == 0 || strcmp(a, "ask-about-page") == 0 ||
        strcmp(a, "draft-from-page") == 0)
        return is_web(ctx) && ctx->ai_enabled && !ctx->private_tab;
    if (strcmp(a, "web-inspector") == 0 || strcmp(a, "javascript-console") == 0 ||
        strcmp(a, "inspect-element") == 0)
        return ctx->has_tab && ctx->inspector_available;
    if (strcmp(a, "developer-mode") == 0) return is_web(ctx);
    if (strcmp(a, "zoom-in") == 0 || strcmp(a, "zoom-out") == 0 || strcmp(a, "actual-size") == 0 ||
        strcmp(a, "reload") == 0)
        return ctx->has_tab;
    if (strcmp(a, "reload-origin") == 0) return is_web(ctx);
    if (strcmp(a, "float-video") == 0) return is_web(ctx) && (ctx->has_media || ctx->floating);
    if (strcmp(a, "split-view") == 0) return ctx->tab_count >= 2;
    if (strcmp(a, "separate-split") == 0) return ctx->in_split;
    if (strcmp(a, "focus-left-pane") == 0 || strcmp(a, "focus-right-pane") == 0 ||
        strcmp(a, "close-pane") == 0)
        return ctx->in_split;
    if (strcmp(a, "previous-tab") == 0 || strcmp(a, "next-tab") == 0) return ctx->tab_count > 1;
    if (strcmp(a, "switch-tab") == 0) return ctx->tab_count > 0;
    if (tab_number(a)) return (guint)(a[9] - '0') <= ctx->tab_count;
    if (space_number(a)) return (guint)(a[11] - '0') <= ctx->space_count;
    if (strcmp(a, "back") == 0) return ctx->has_tab && ctx->can_back;
    if (strcmp(a, "forward") == 0) return ctx->has_tab && ctx->can_forward;
    if (strcmp(a, "theme") == 0) return TRUE;
    return FALSE;
}

gboolean menu_item_checked(const MenuItem *item, const MenuContext *ctx) {
    if (item == NULL || ctx == NULL || item->action == NULL) return FALSE;
    const char *a = item->action;
    if (strcmp(a, "show-sidebar") == 0) return ctx->sidebar;
    if (strcmp(a, "compact-sidebar") == 0) return ctx->compact_sidebar;
    if (strcmp(a, "tabs-on-top") == 0) return ctx->top_tabs;
    if (strcmp(a, "block-ads") == 0) return ctx->block_ads;
    if (strcmp(a, "restore-session") == 0) return ctx->restore_session;
    if (strcmp(a, "full-screen") == 0) return ctx->full_screen;
    if (strcmp(a, "float-video") == 0) return ctx->floating;
    if (strcmp(a, "reader") == 0) return ctx->reader;
    if (strcmp(a, "auto-scroll") == 0) return ctx->autoscroll;
    if (strcmp(a, "page-outline") == 0) return ctx->panel_outline;
    if (strcmp(a, "developer-mode") == 0) return ctx->developer_mode;
    if (strcmp(a, "bookmark-this-page") == 0) return ctx->bookmarked;
    if (strcmp(a, "show-bookmarks") == 0) return ctx->panel_bookmarks;
    if (strcmp(a, "bookmarks-bar") == 0) return ctx->bookmarks_bar;
    if (strcmp(a, "show-history") == 0) return ctx->panel_history;
    if (strcmp(a, "show-downloads") == 0) return ctx->panel_downloads;
    if (item->kind == MENU_ITEM_RADIO && item->target != NULL)
        return ctx->theme != NULL && strcmp(ctx->theme, item->target) == 0;
    return FALSE;
}

// ── building the GMenu ──────────────────────────────────────────────────

static MenuSection submenu_section(const char *target) {
    if (g_strcmp0(target, "appearance") == 0) return MENU_APPEARANCE;
    if (g_strcmp0(target, "export") == 0) return MENU_EXPORT;
    if (g_strcmp0(target, "goto-tab") == 0) return MENU_GOTO_TAB;
    if (g_strcmp0(target, "goto-space") == 0) return MENU_GOTO_SPACE;
    if (g_strcmp0(target, "side-panel") == 0) return MENU_SIDE_PANEL;
    return MENU_NONE;
}

static void build_into(GMenu *menu, MenuSection section) {
    GMenu *chunk = g_menu_new();
    gsize count = 0;
    const MenuItem *items = menu_items(&count);

    for (gsize i = 0; i < count; i++) {
        const MenuItem *item = &items[i];
        if (item->section != section) continue;

        if (item->kind == MENU_ITEM_SEPARATOR) {
            g_menu_append_section(menu, NULL, G_MENU_MODEL(chunk));
            g_object_unref(chunk);
            chunk = g_menu_new();
            continue;
        }
        if (item->kind == MENU_ITEM_SUBMENU) {
            MenuSection sub = submenu_section(item->target);
            if (sub != MENU_NONE) {
                GMenu *submenu = g_menu_new();
                gsize scount = 0;
                const MenuItem *sitems = menu_items(&scount);
                for (gsize j = 0; j < scount; j++) {
                    const MenuItem *sitem = &sitems[j];
                    if (sitem->section != sub || sitem->action == NULL) continue;
                    char *detailed = g_strdup_printf("win.%s", sitem->action);
                    GMenuItem *mi = g_menu_item_new(i18n_tr(sitem->label), NULL);
                    if (sitem->kind == MENU_ITEM_RADIO)
                        g_menu_item_set_action_and_target_value(
                            mi, detailed, g_variant_new_string(sitem->target ? sitem->target : ""));
                    else
                        g_menu_item_set_detailed_action(mi, detailed);
                    g_menu_append_item(submenu, mi);
                    g_object_unref(mi);
                    g_free(detailed);
                }
                g_menu_append_submenu(chunk, i18n_tr(item->label), G_MENU_MODEL(submenu));
                g_object_unref(submenu);
            }
            continue;
        }
        if (item->action == NULL) continue;

        char *detailed = g_strdup_printf("win.%s", item->action);
        GMenuItem *menu_item = NULL;
        if (item->kind == MENU_ITEM_CHECK) {
            menu_item = g_menu_item_new(i18n_tr(item->label), detailed);
        } else if (item->kind == MENU_ITEM_RADIO) {
            menu_item = g_menu_item_new(i18n_tr(item->label), NULL);
            g_menu_item_set_action_and_target_value(menu_item, detailed,
                                                   g_variant_new_string(item->target ? item->target : ""));
        } else {
            menu_item = g_menu_item_new(i18n_tr(item->label), detailed);
        }
        g_menu_append_item(chunk, menu_item);
        g_object_unref(menu_item);
        g_free(detailed);
    }
    g_menu_append_section(menu, NULL, G_MENU_MODEL(chunk));
    g_object_unref(chunk);
}

static GMenuModel *build_section(MenuSection section) {
    GMenu *menu = g_menu_new();
    build_into(menu, section);
    return G_MENU_MODEL(menu);
}

// The standard menu bar shows the same entries as the hamburger menu, with
// Settings and Quit moved into File (top-level items cannot live in a
// GtkPopoverMenuBar, which expects only submenus at the root).
GMenuModel *menu_build_bar_model(void) {
    GMenu *root = g_menu_new();
    for (gsize i = 0; i < G_N_ELEMENTS(top_sections); i++) {
        MenuSection section = top_sections[i];
        GMenu *sub = g_menu_new();
        build_into(sub, section);
        if (section == MENU_FILE) {
            GMenu *top = g_menu_new();
            gsize count = 0;
            const MenuItem *items = menu_items(&count);
            for (gsize j = 0; j < count; j++) {
                const MenuItem *item = &items[j];
                if (item->section != MENU_TOP || item->action == NULL) continue;
                char *detailed = g_strdup_printf("win.%s", item->action);
                g_menu_append(top, i18n_tr(item->label), detailed);
                g_free(detailed);
            }
            g_menu_append_section(sub, NULL, G_MENU_MODEL(top));
            g_object_unref(top);
        }
        g_menu_append_submenu(root, menu_section_title(section), G_MENU_MODEL(sub));
        g_object_unref(sub);
    }
    return G_MENU_MODEL(root);
}

GMenuModel *menu_build_model(void) {
    GMenu *root = g_menu_new();
    for (gsize i = 0; i < G_N_ELEMENTS(top_sections); i++) {
        MenuSection section = top_sections[i];
        GMenuModel *sub = build_section(section);
        g_menu_append_submenu(root, menu_section_title(section), sub);
        g_object_unref(sub);
    }
    // Settings and Quit: a last section directly in the root menu.
    GMenu *top = g_menu_new();
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    for (gsize i = 0; i < count; i++) {
        const MenuItem *item = &items[i];
        if (item->section != MENU_TOP || item->action == NULL) continue;
        char *detailed = g_strdup_printf("win.%s", item->action);
        g_menu_append(top, i18n_tr(item->label), detailed);
        g_free(detailed);
    }
    g_menu_append_section(root, NULL, G_MENU_MODEL(top));
    g_object_unref(top);
    return G_MENU_MODEL(root);
}
