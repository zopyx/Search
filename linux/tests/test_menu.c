#include "menu.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

typedef struct {
    gchar *label;
    gchar *action;
    GVariant *target;
    GMenuModel *submenu;
} Flat;

static void flat_add(GMenuModel *m, GArray *arr) {
    gint n = g_menu_model_get_n_items(m);
    for (gint i = 0; i < n; i++) {
        char *label = NULL, *action = NULL;
        g_menu_model_get_item_attribute(m, i, G_MENU_ATTRIBUTE_LABEL, "s", &label);
        g_menu_model_get_item_attribute(m, i, G_MENU_ATTRIBUTE_ACTION, "s", &action);
        GVariant *target = g_menu_model_get_item_attribute_value(m, i, G_MENU_ATTRIBUTE_TARGET, NULL);
        GMenuModel *sec = g_menu_model_get_item_link(m, i, G_MENU_LINK_SECTION);
        GMenuModel *sub = g_menu_model_get_item_link(m, i, G_MENU_LINK_SUBMENU);
        if (sec != NULL && label == NULL && action == NULL) {
            // A section: its entries belong to the current menu.
            flat_add(sec, arr);
            g_object_unref(sec);
            if (sub) g_object_unref(sub);
            if (target) g_variant_unref(target);
            g_free(label);
            g_free(action);
            continue;
        }
        if (sec) g_object_unref(sec);
        if (sub != NULL) {
            // A submenu: its entries are what the menu offers.
            flat_add(sub, arr);
            g_object_unref(sub);
            if (target) g_variant_unref(target);
            g_free(label);
            g_free(action);
            continue;
        }
        Flat f = { label, action, target, sub };
        g_array_append_val(arr, f);
    }
}

static void flat_clear(GArray *arr) {
    for (guint i = 0; i < arr->len; i++) {
        Flat *f = &g_array_index(arr, Flat, i);
        g_free(f->label);
        g_free(f->action);
        if (f->target) g_variant_unref(f->target);
        if (f->submenu) g_object_unref(f->submenu);
    }
}

int main(void) {
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    EXPECT(count > 50, "table has the full menu");

    // Every action appears once, with a label; check/radio entries carry a target.
    for (gsize i = 0; i < count; i++) {
        const MenuItem *it = &items[i];
        if (it->kind == MENU_ITEM_SEPARATOR) {
            EXPECT(it->action == NULL && it->label == NULL, "separator is empty");
            EXPECT(it->section != MENU_NONE, "separator belongs to a menu");
            continue;
        }
        EXPECT(it->label != NULL && it->label[0], "entry has a label");
        if (it->kind == MENU_ITEM_SUBMENU) {
            EXPECT(it->action == NULL && it->target != NULL, "submenu names its section");
            continue;
        }
        EXPECT(it->action != NULL && it->action[0], "entry names its action");
        if (it->kind != MENU_ITEM_RADIO) {
            for (gsize j = i + 1; j < count; j++) {
                if (items[j].kind != MENU_ITEM_RADIO && items[j].action && it->action &&
                    strcmp(items[j].action, it->action) == 0)
                    EXPECT(FALSE, "action names are unique");
            }
        }
        if (it->kind == MENU_ITEM_RADIO) EXPECT(it->target != NULL, "radio has a value");
    }

    // The entries the menu promises to offer.
    static const char *required[] = {
        "new-tab", "new-private-tab", "new-space", "reopen-tab", "open-address", "open-file",
        "import", "import-bookmarks", "close-tab", "close-window", "print",
        "export-bookmarks-html", "export-bookmarks-file", "export-history-html",
        "export-history-json", "export-settings", "export-all", "whats-new", "welcome",
        "undo", "redo", "cut", "copy", "paste", "paste-match", "select-all",
        "find", "find-next", "find-previous",
        "show-sidebar", "zoom-in", "zoom-out", "actual-size", "reload", "reload-origin",
        "reader", "page-outline", "auto-scroll", "hide-elements", "full-screen", "float-video", "block-ads", "restore-session",
        "site-settings",
        "summarize-page", "ask-about-page", "draft-from-page",
        "web-inspector", "javascript-console", "inspect-element", "developer-mode",
        "theme",
        "split-view", "separate-split", "previous-tab", "next-tab", "switch-tab", "goto-tab-1",
        "goto-space-1", "duplicate-tab", "copy-address", "paste-and-go",
        "focus-left-pane", "focus-right-pane", "close-pane",
        "new-window", "hide-sidebar", "hidden-on-site",
        "new-profile", "manage-profiles", "export-spaces", "import-spaces",
        "bookmark-this-page", "show-bookmarks", "bookmarks-bar", "back", "forward", "show-history", "show-downloads",
        "minimize", "zoom-window", "shortcuts", "relaunch", "about", "settings", "quit",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(required); i++)
        EXPECT(menu_item_find(required[i]) != NULL, required[i]);
    EXPECT(menu_item_find("does-not-exist") == NULL, "unknown action not found");

    // Every section has its heading.
    EXPECT(strcmp(menu_section_title(MENU_FILE), "File") == 0, "File title");
    EXPECT(strcmp(menu_section_title(MENU_HELP), "Help") == 0, "Help title");
    EXPECT(menu_section_title(MENU_APPEARANCE) == NULL, "submenu has no top title");

    //── context rules ─────────────────────────────────────────────────────
    MenuContext ctx = {0};
    EXPECT(!menu_item_enabled(menu_item_find("reader"), &ctx), "reader off without a page");
    EXPECT(!menu_item_enabled(menu_item_find("bookmark-this-page"), &ctx), "bookmark off without a page");
    EXPECT(!menu_item_enabled(menu_item_find("hide-elements"), &ctx), "hide off without a page");
    EXPECT(!menu_item_enabled(menu_item_find("find"), &ctx), "find off without a page");
    EXPECT(menu_item_enabled(menu_item_find("new-tab"), &ctx), "new tab always");
    EXPECT(menu_item_enabled(menu_item_find("new-window"), &ctx), "new window always");
    EXPECT(menu_item_enabled(menu_item_find("new-profile"), &ctx), "new profile always");
    EXPECT(menu_item_enabled(menu_item_find("manage-profiles"), &ctx), "manage profiles always");
    EXPECT(menu_item_enabled(menu_item_find("export-spaces"), &ctx), "export spaces always");
    EXPECT(menu_item_enabled(menu_item_find("import-spaces"), &ctx), "import spaces always");
    EXPECT(menu_item_enabled(menu_item_find("hide-sidebar"), &ctx), "hide sidebar always");
    EXPECT(menu_item_enabled(menu_item_find("paste-and-go"), &ctx), "paste and go always");
    EXPECT(!menu_item_enabled(menu_item_find("open-address"), &ctx), "open address needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("duplicate-tab"), &ctx), "duplicate needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("copy-address"), &ctx), "copy address needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("hidden-on-site"), &ctx), "hidden needs a web page");
    EXPECT(!menu_item_enabled(menu_item_find("site-settings"), &ctx), "site settings need a web page");
    EXPECT(!menu_item_enabled(menu_item_find("web-inspector"), &ctx), "inspector needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("javascript-console"), &ctx), "console needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("inspect-element"), &ctx), "inspect element needs a tab");
    EXPECT(!menu_item_enabled(menu_item_find("developer-mode"), &ctx), "developer mode needs a web page");
    EXPECT(!menu_item_enabled(menu_item_find("take-screenshot"), &ctx), "screenshot needs a tab");
    ctx.has_tab = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("take-screenshot"), &ctx), "screenshot with a tab");
    EXPECT(menu_item_enabled(menu_item_find("web-inspector"), &ctx) == FALSE, "inspector needs the setting on");
    ctx.inspector_available = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("web-inspector"), &ctx), "inspector on a tab");
    EXPECT(menu_item_enabled(menu_item_find("javascript-console"), &ctx), "console on a tab");
    EXPECT(menu_item_enabled(menu_item_find("inspect-element"), &ctx), "inspect element on a tab");
    EXPECT(!menu_item_enabled(menu_item_find("developer-mode"), &ctx), "developer mode still needs a web page");
    ctx.web_page = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("developer-mode"), &ctx), "developer mode on a web page");
    EXPECT(!menu_item_enabled(menu_item_find("summarize-page"), &ctx), "AI menu needs the setting on");
    ctx.ai_enabled = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("summarize-page"), &ctx), "summarize on a web page");
    EXPECT(menu_item_enabled(menu_item_find("ask-about-page"), &ctx), "ask on a web page");
    EXPECT(menu_item_enabled(menu_item_find("draft-from-page"), &ctx), "draft on a web page");
    ctx.private_tab = TRUE;
    EXPECT(!menu_item_enabled(menu_item_find("ask-about-page"), &ctx), "AI menu off in a private tab");
    ctx.private_tab = FALSE;
    ctx.ai_enabled = FALSE;
    EXPECT(!menu_item_checked(menu_item_find("developer-mode"), &ctx), "developer mode unticked");
    ctx.developer_mode = TRUE;
    EXPECT(menu_item_checked(menu_item_find("developer-mode"), &ctx), "developer mode ticked");
    ctx.developer_mode = FALSE;

    ctx.has_tab = FALSE;
    ctx.web_page = FALSE;
    ctx.tab_count = 0;
    ctx.tab_index = 0;
    ctx.theme = NULL;
    ctx.has_tab = TRUE;
    ctx.web_page = TRUE;
    ctx.tab_count = 1;
    ctx.tab_index = 1;
    ctx.theme = "system";
    EXPECT(menu_item_enabled(menu_item_find("open-address"), &ctx), "open address with a tab");
    EXPECT(menu_item_enabled(menu_item_find("duplicate-tab"), &ctx), "duplicate with a tab");
    EXPECT(menu_item_enabled(menu_item_find("copy-address"), &ctx), "copy address with a tab");
    EXPECT(menu_item_enabled(menu_item_find("hidden-on-site"), &ctx), "hidden on a web page");
    EXPECT(menu_item_enabled(menu_item_find("site-settings"), &ctx), "site settings on a web page");
    EXPECT(menu_item_enabled(menu_item_find("reader"), &ctx), "reader on a web page");
    EXPECT(menu_item_enabled(menu_item_find("bookmark-this-page"), &ctx), "bookmark on a web page");
    EXPECT(menu_item_enabled(menu_item_find("hide-elements"), &ctx), "hide on a web page");
    // A private tab offers no bookmark write and no saved hide changes, but
    // still lets a page hide something for the tab's lifetime.
    ctx.private_tab = TRUE;
    EXPECT(!menu_item_enabled(menu_item_find("bookmark-this-page"), &ctx),
           "bookmark off in a private tab");
    EXPECT(!menu_item_enabled(menu_item_find("hidden-on-site"), &ctx),
           "saved hide rules off in a private tab");
    EXPECT(menu_item_enabled(menu_item_find("hide-elements"), &ctx),
           "hide elements still works in a private tab");
    EXPECT(menu_item_enabled(menu_item_find("new-private-tab"), &ctx),
           "new private tab always");
    ctx.private_tab = FALSE;
    EXPECT(menu_item_enabled(menu_item_find("find"), &ctx), "find on a web page");
    EXPECT(menu_item_enabled(menu_item_find("page-outline"), &ctx), "outline on a web page");
    EXPECT(menu_item_enabled(menu_item_find("auto-scroll"), &ctx), "autoscroll on a web page");
    // Float Video needs media in the page; when floating it can be turned off.
    EXPECT(!menu_item_enabled(menu_item_find("float-video"), &ctx), "float needs media");
    ctx.has_media = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("float-video"), &ctx), "float with media");
    EXPECT(!menu_item_checked(menu_item_find("float-video"), &ctx), "float unticked");
    ctx.floating = TRUE;
    EXPECT(menu_item_checked(menu_item_find("float-video"), &ctx), "float ticked");
    ctx.has_media = FALSE;
    EXPECT(menu_item_enabled(menu_item_find("float-video"), &ctx), "float can close while open");
    ctx.has_media = TRUE;
    ctx.floating = FALSE;
    EXPECT(!menu_item_checked(menu_item_find("page-outline"), &ctx), "outline panel starts closed");
    EXPECT(!menu_item_checked(menu_item_find("auto-scroll"), &ctx), "autoscroll starts off");
    ctx.panel_outline = TRUE;
    ctx.autoscroll = TRUE;
    EXPECT(menu_item_checked(menu_item_find("page-outline"), &ctx), "outline panel ticked");
    EXPECT(menu_item_checked(menu_item_find("auto-scroll"), &ctx), "autoscroll ticked");
    ctx.panel_outline = FALSE;
    ctx.autoscroll = FALSE;
    EXPECT(!menu_item_enabled(menu_item_find("find-next"), &ctx), "find next needs the find bar");
    ctx.find_open = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("find-next"), &ctx), "find next with the find bar");
    EXPECT(menu_item_enabled(menu_item_find("find-previous"), &ctx), "find previous with the find bar");

    // Back and forward only when the page can go there.
    EXPECT(!menu_item_enabled(menu_item_find("back"), &ctx), "back disabled at the start");
    EXPECT(!menu_item_enabled(menu_item_find("forward"), &ctx), "forward disabled at the start");
    ctx.can_back = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("back"), &ctx), "back enabled");
    ctx.can_forward = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("forward"), &ctx), "forward enabled");

    // Split view only with two tabs in the space.
    EXPECT(!menu_item_enabled(menu_item_find("split-view"), &ctx), "split needs two tabs");
    EXPECT(!menu_item_enabled(menu_item_find("previous-tab"), &ctx), "previous needs two tabs");
    EXPECT(!menu_item_enabled(menu_item_find("next-tab"), &ctx), "next needs two tabs");
    EXPECT(menu_item_enabled(menu_item_find("goto-tab-1"), &ctx), "tab 1 exists");
    EXPECT(!menu_item_enabled(menu_item_find("goto-tab-2"), &ctx), "tab 2 missing");
    ctx.tab_count = 2;
    EXPECT(menu_item_enabled(menu_item_find("split-view"), &ctx), "split with two tabs");
    EXPECT(menu_item_enabled(menu_item_find("previous-tab"), &ctx), "previous with two tabs");
    EXPECT(menu_item_enabled(menu_item_find("next-tab"), &ctx), "next with two tabs");
    EXPECT(menu_item_enabled(menu_item_find("goto-tab-2"), &ctx), "tab 2 exists");
    EXPECT(!menu_item_enabled(menu_item_find("goto-tab-3"), &ctx), "tab 3 still missing");
    EXPECT(!menu_item_enabled(menu_item_find("separate-split"), &ctx), "nothing to separate yet");
    EXPECT(!menu_item_enabled(menu_item_find("focus-left-pane"), &ctx), "no pane to focus yet");
    EXPECT(!menu_item_enabled(menu_item_find("close-pane"), &ctx), "no pane to close yet");
    ctx.in_split = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("separate-split"), &ctx), "separate split inside one");
    EXPECT(menu_item_enabled(menu_item_find("focus-left-pane"), &ctx), "left pane inside a split");
    EXPECT(menu_item_enabled(menu_item_find("focus-right-pane"), &ctx), "right pane inside a split");
    EXPECT(menu_item_enabled(menu_item_find("close-pane"), &ctx), "close pane inside a split");

    // Spaces: as many number entries as there are spaces, never more.
    EXPECT(!menu_item_enabled(menu_item_find("goto-space-1"), &ctx), "no space yet");
    ctx.space_count = 1;
    EXPECT(menu_item_enabled(menu_item_find("goto-space-1"), &ctx), "first space exists");
    EXPECT(!menu_item_enabled(menu_item_find("goto-space-2"), &ctx), "second space missing");
    ctx.space_count = 3;
    EXPECT(menu_item_enabled(menu_item_find("goto-space-3"), &ctx), "third space exists");
    EXPECT(!menu_item_enabled(menu_item_find("goto-space-4"), &ctx), "fourth space missing");

    // Reopen only once something was closed.
    EXPECT(!menu_item_enabled(menu_item_find("reopen-tab"), &ctx), "reopen empty");
    ctx.closed_tabs = TRUE;
    EXPECT(menu_item_enabled(menu_item_find("reopen-tab"), &ctx), "reopen available");

    // Ticks and radio state.
    EXPECT(!menu_item_checked(menu_item_find("show-sidebar"), &ctx), "sidebar unticked");
    ctx.sidebar = TRUE;
    EXPECT(menu_item_checked(menu_item_find("show-sidebar"), &ctx), "sidebar ticked");
    // Each of the three theme entries shares the "theme" radio action.
    const MenuItem *radio_system = NULL, *radio_dark = NULL;
    gsize n_items = 0;
    const MenuItem *all = menu_items(&n_items);
    for (gsize i = 0; i < n_items; i++) {
        if (all[i].kind != MENU_ITEM_RADIO) continue;
        if (strcmp(all[i].target, "system") == 0) radio_system = &all[i];
        if (strcmp(all[i].target, "dark") == 0) radio_dark = &all[i];
        if (strcmp(all[i].action, "theme") != 0) EXPECT(FALSE, "theme radios share the theme action");
    }
    ctx.theme = "system";
    EXPECT(radio_system != NULL && menu_item_checked(radio_system, &ctx), "system radio");
    EXPECT(radio_dark != NULL && !menu_item_checked(radio_dark, &ctx), "dark not selected");
    ctx.theme = "dark";
    EXPECT(radio_dark != NULL && menu_item_checked(radio_dark, &ctx), "dark radio");
    EXPECT(radio_system != NULL && !menu_item_checked(radio_system, &ctx), "system not selected");
    ctx.block_ads = TRUE;
    ctx.restore_session = TRUE;
    EXPECT(menu_item_checked(menu_item_find("block-ads"), &ctx), "adblock ticked");
    EXPECT(menu_item_checked(menu_item_find("restore-session"), &ctx), "restore ticked");
    ctx.full_screen = TRUE;
    ctx.reader = TRUE;
    ctx.bookmarked = TRUE;
    EXPECT(menu_item_checked(menu_item_find("full-screen"), &ctx), "full screen ticked");
    EXPECT(menu_item_checked(menu_item_find("reader"), &ctx), "reader ticked");
    EXPECT(menu_item_checked(menu_item_find("bookmark-this-page"), &ctx), "bookmark ticked");
    ctx.panel_bookmarks = TRUE;
    EXPECT(menu_item_checked(menu_item_find("show-bookmarks"), &ctx), "bookmarks panel ticked");
    EXPECT(!menu_item_checked(menu_item_find("bookmarks-bar"), &ctx), "bookmarks bar unticked");
    ctx.bookmarks_bar = TRUE;
    EXPECT(menu_item_checked(menu_item_find("bookmarks-bar"), &ctx), "bookmarks bar ticked");
    EXPECT(!menu_item_checked(menu_item_find("show-history"), &ctx), "history panel unticked");
    ctx.panel_history = TRUE;
    ctx.panel_downloads = TRUE;
    EXPECT(menu_item_checked(menu_item_find("show-history"), &ctx), "history panel ticked");
    EXPECT(menu_item_checked(menu_item_find("show-downloads"), &ctx), "downloads panel ticked");

    // ── the GMenuModel GTK builds its popover from ─────────────────────────
    GMenuModel *model = menu_build_model();
    EXPECT(g_menu_model_get_n_items(model) == 9, "eight menus and the root section");
    for (guint i = 0; i < 8; i++) {
        EXPECT(g_menu_model_get_item_link(model, i, G_MENU_LINK_SUBMENU) != NULL, "menu has a submenu");
        EXPECT(g_menu_model_get_item_attribute_value(model, i, G_MENU_ATTRIBUTE_LABEL, NULL) != NULL,
               "menu has a title");
    }
    GMenuModel *top = g_menu_model_get_item_link(model, 8, G_MENU_LINK_SECTION);
    EXPECT(top != NULL && g_menu_model_get_n_items(top) == 2, "Settings and Quit at the root");
    if (top) {
        char *lbl = NULL;
        g_menu_model_get_item_attribute(top, 0, G_MENU_ATTRIBUTE_LABEL, "s", &lbl);
        EXPECT(g_strcmp0(lbl, "Settings…") == 0, "root starts with Settings");
        g_free(lbl);
        g_object_unref(top);
    }

    // The standard menu bar: top-level submenus only, Settings and Quit in File.
    GMenuModel *bar = menu_build_bar_model();
    EXPECT(bar != NULL && g_menu_model_get_n_items(bar) == 8, "bar has eight top-level menus");
    if (bar != NULL) {
        static const char *bar_titles[] = {"File", "Edit", "View", "Tabs",
                                           "Bookmarks", "History", "Window", "Help"};
        for (guint i = 0; i < 8; i++) {
            char *lbl = NULL;
            g_menu_model_get_item_attribute(bar, i, G_MENU_ATTRIBUTE_LABEL, "s", &lbl);
            EXPECT(g_strcmp0(lbl, bar_titles[i]) == 0, "bar menu title");
            g_free(lbl);
            GMenuModel *sub = g_menu_model_get_item_link(bar, i, G_MENU_LINK_SUBMENU);
            EXPECT(sub != NULL, "bar menu has a submenu");
            if (sub) g_object_unref(sub);
        }
        GArray *bar_flat = g_array_new(FALSE, TRUE, sizeof(Flat));
        flat_add(bar, bar_flat);
        gboolean bar_settings = FALSE, bar_quit = FALSE;
        for (guint i = 0; i < bar_flat->len; i++) {
            Flat *f = &g_array_index(bar_flat, Flat, i);
            if (g_strcmp0(f->action, "win.settings") == 0) bar_settings = TRUE;
            if (g_strcmp0(f->action, "win.quit") == 0) bar_quit = TRUE;
        }
        EXPECT(bar_settings && bar_quit, "bar exposes Settings and Quit");
        for (guint i = 0; i < bar_flat->len; i++) {
            Flat *f = &g_array_index(bar_flat, Flat, i);
            g_free(f->label);
            g_free(f->action);
        }
        g_array_free(bar_flat, TRUE);
        g_object_unref(bar);
    }

    // Flatten the whole model (sections and submenus included) into the entries GTK shows.
    GArray *flat = g_array_new(FALSE, TRUE, sizeof(Flat));
    flat_add(model, flat);
    gboolean found_sidebar = FALSE, found_newtab = FALSE, found_quit = FALSE;
    gboolean found_themes = FALSE, found_space = FALSE;
    gboolean found_export = FALSE, found_whatsnew = FALSE;
    for (guint i = 0; i < flat->len; i++) {
        Flat *f = &g_array_index(flat, Flat, i);
        EXPECT(f->label != NULL && f->label[0], "shown entry has a label");
        if (g_strcmp0(f->action, "win.export-bookmarks-html") == 0) found_export = TRUE;
        if (g_strcmp0(f->action, "win.export-all") == 0) found_export = TRUE;
        if (g_strcmp0(f->action, "win.whats-new") == 0) found_whatsnew = TRUE;
        if (g_strcmp0(f->label, "Space 1") == 0 && g_strcmp0(f->action, "win.goto-space-1") == 0)
            found_space = TRUE;
        if (g_strcmp0(f->label, "New Tab") == 0 && i == 0) {
            found_newtab = TRUE;
            EXPECT(g_strcmp0(f->action, "win.new-tab") == 0, "first action is win.new-tab");
        }
        if (g_strcmp0(f->label, "Show Sidebar") == 0) {
            found_sidebar = TRUE;
            EXPECT(g_strcmp0(f->action, "win.show-sidebar") == 0, "Show Sidebar action");
            EXPECT(f->target == NULL, "check entries carry no target");
        }
        if (g_strcmp0(f->label, "Dark") == 0) {
            EXPECT(g_strcmp0(f->action, "win.theme") == 0, "Dark action");
            EXPECT(f->target != NULL && g_variant_is_of_type(f->target, G_VARIANT_TYPE_STRING),
                   "radio target str");
            if (f->target != NULL && g_variant_is_of_type(f->target, G_VARIANT_TYPE_STRING))
                EXPECT(strcmp(g_variant_get_string(f->target, NULL), "dark") == 0, "dark target");
            found_themes = TRUE;
        }
        if (g_strcmp0(f->label, "Quit") == 0 && g_strcmp0(f->action, "win.quit") == 0) found_quit = TRUE;
    }
    EXPECT(found_newtab, "New Tab is the first entry of File");
    EXPECT(found_sidebar, "View has Show Sidebar");
    EXPECT(found_themes, "View has the theme radios");
    EXPECT(found_space, "Tabs has the Go to Space submenu");
    EXPECT(found_export, "File has the unified Export submenu entries");
    EXPECT(found_whatsnew, "Help has What's New");
    EXPECT(found_quit, "Quit is in the root");
    flat_clear(flat);
    g_array_free(flat, TRUE);
    g_object_unref(model);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("menu: all passed\n");
    return 0;
}
