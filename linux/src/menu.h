// The application menu: File, Edit, View, Tabs, Bookmarks, History, Window
// and Help. The table holds every entry, its key and how it behaves; GTK
// builds the GMenu from it, and the context decides what is enabled and what
// is ticked. Plain GLib, so the table and the rules are unit tested headless.
#ifndef SEARCH_MENU_H
#define SEARCH_MENU_H

#include <glib.h>
#include <gio/gio.h>

typedef enum {
    MENU_ITEM_ACTION,  // plain command
    MENU_ITEM_CHECK,   // boolean state, shown with a tick
    MENU_ITEM_RADIO,   // string state, one of a group
    MENU_ITEM_SUBMENU, // label + target naming another section
    MENU_ITEM_SEPARATOR,
} MenuItemKind;

typedef enum {
    MENU_NONE,
    MENU_FILE,
    MENU_EDIT,
    MENU_VIEW,
    MENU_TABS,
    MENU_BOOKMARKS,
    MENU_HISTORY,
    MENU_WINDOW,
    MENU_HELP,
    MENU_TOP,       // entries directly in the root menu (Settings, Quit)
    MENU_APPEARANCE,  // View › Appearance
    MENU_EXPORT,      // File › Export
    MENU_GOTO_TAB,    // Tabs › Go to Tab
    MENU_GOTO_SPACE,  // Tabs › Go to Space
    MENU_SIDE_PANEL,  // View › Side Panel
} MenuSection;

typedef struct {
    MenuSection section;
    const char *action; // action name without the "win." prefix, NULL for submenu/separator
    const char *label;
    const char *accel; // GTK accelerator string, e.g. "<Control><Shift>t"
    MenuItemKind kind;
    const char *target; // submenu id or radio value
} MenuItem;

// What the window looks like right now: enables and ticks follow this.
typedef struct {
    gboolean has_tab;
    gboolean private_tab; // the active tab is a private one
    gboolean web_page; // the active tab shows http(s)
    gboolean can_back;
    gboolean can_forward;
    gboolean find_open;
    gboolean closed_tabs;
    gboolean in_split; // the active tab is part of a split view
    guint tab_count;
    guint tab_index;   // 1-based active tab, 0 when there is none
    guint space_count; // spaces in the window
    guint space_index; // 1-based active space, 0 when there is none
    gboolean bookmarked;
    gboolean bookmarks_bar;
    gboolean reader;
    gboolean sidebar;
    gboolean compact_sidebar; // sidebar folded to icons only
    gboolean top_tabs;        // layout: tabs across the top
    const char *theme; // "system", "light", "dark"
    gboolean block_ads;
    gboolean restore_session;
    gboolean full_screen;
    gboolean panel_bookmarks;
    gboolean panel_history;
    gboolean panel_downloads;
    gboolean panel_outline;
    gboolean autoscroll;
    gboolean has_media; // the active tab has a loaded/playing video or audio
    gboolean floating;  // the active tab is the one in the floating window
    gboolean inspector_available; // Settings › Developer › Web Inspector is on
    gboolean developer_mode;      // Developer Mode for the active site
    gboolean ai_enabled;          // Settings › AI › Enable AI features
} MenuContext;

// The flat table of menu entries (in section order).
const MenuItem *menu_items(gsize *count);
const MenuItem *menu_item_find(const char *action);

// Whether the entry is available in this context, and whether a check or
// radio entry is on.
gboolean menu_item_enabled(const MenuItem *item, const MenuContext *ctx);
gboolean menu_item_checked(const MenuItem *item, const MenuContext *ctx);

// The GMenuModel for the hamburger button. Actions are "win.<action>".
GMenuModel *menu_build_model(void);

// The GMenuModel for the standard menu bar (top-level submenus only;
// Settings and Quit are in File).
GMenuModel *menu_build_bar_model(void);

// Label of a top-level menu ("File", ...); NULL for submenus and sections.
const char *menu_section_title(MenuSection section);

#endif
