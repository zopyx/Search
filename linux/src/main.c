// Search for Linux: a row of tabs down the left, the page taking the rest of
// the window, and one field. GTK 4 for the frame, WebKitGTK 6.0 for the pages —
// the engine the Mac app uses too (WebKit), on the libraries a Linux desktop
// already has. See linux/README.md.
#include "address.h"
#include "omnibox.h"
#include "history.h"
#include "settings.h"
#include "settings_index.h"
#include "settings_transfer.h"
#include "bookmarks.h"
#include "session.h"
#include "tabstate.h"
#include "profiles.h"
#include "spaces_export.h"
#include "hides.h"
#include "importer.h"
#include "migration.h"
#include "devmode.h"
#include "secrets.h"
#include "atrest.h"
#include "autofill_secrets.h"
#include "password_tools.h"
#include "internal.h"
#include "http_auth.h"
#include "neterror.h"
#include "zoom.h"
#include "sites.h"
#include "menu.h"
#include "shortcuts.h"
#include "privacy.h"
#include "downloads.h"
#include "filters.h"
#include "adblock.h"
#include "suggest.h"
#include "translate.h"
#include "ai.h"
#include "ai_secrets.h"
#include "reading.h"
#include "markdown.h"
#include "archive.h"
#include "textfile.h"
#include "docview.h"
#include "pip.h"
#include "extensions.h"
#include "updater.h"
#include "desktop.h"
#include "titles.h"
#include "i18n.h"

#include <gtk/gtk.h>
#include <webkit/webkit.h>
#include <libsoup/soup.h>
#include <glib/gstdio.h>
#include <gmodule.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define SIDEBAR_WIDTH 186
#define SIDEBAR_ICONS_WIDTH 52
#define SUGGESTIONS 8
#define TRANSLATE_WORLD "search-translate"
#define TRANSLATE_MAX_REQUESTS 4
#define AI_WORLD "search-ai"

typedef struct App App;
typedef struct Space Space;
typedef struct AiChat AiChat;

// Built-in document views: Markdown (local edit/save, remote fetch/reload),
// local text files, and archive listings/extraction.
enum DocMode { DOC_NONE, DOC_MD_LOCAL, DOC_MD_REMOTE, DOC_TEXT, DOC_ARCHIVE };

typedef struct {
    char *url;
    char *title;
} SleepEntry;

typedef struct {
    App *app;
    Space *space;
    GtkWidget *view;        // WebKitWebView, NULL while the tab sleeps
    GtkWidget *row;         // GtkListBoxRow in the column
    GtkWidget *line;        // horizontal box inside that row
    GtkWidget *title;       // GtkLabel in that row
    GtkWidget *close_button; // ✕ in that row
    GtkWidget *icon_close_button; // ✕ shown over an icons-only tile after a hover
    guint icon_close_timeout; // delay before the icons-only ✕ appears
    GtkWidget *favicon;     // GtkStack: "letter" or "icon"
    GtkWidget *favicon_img; // GtkImage
    GtkWidget *letter;      // GtkLabel
    GtkWidget *private_badge; // "⊘" before the title on a private tab
    GtkWidget *sleep_badge; // "zZ" on a tab unloaded to save memory
    GtkWidget *unread_badge; // "●" or the number of changes while inactive
    char *name;             // title, "Private" or "New Tab" until the page says otherwise
    char *pending_uri;      // restored tab, loaded when first activated
    gboolean newtab;        // showing the internal new-tab background page
    double zoom;
    gboolean reader;
    gboolean autoscroll;
    gboolean pointer_locked; // page holds pointer lock (reported by pointerlock.js)
    int scroll_x; // last reported window.scrollX while this tab was visible
    int scroll_y;
    int group;    // 0: not in a group
    int split_id; // 0: one page in the window, else a split group in its space
    int split_pos; // pane position inside the split (used while restoring)
    GtkWidget *pane; // wrapper inside the split view's paned tree, NULL when standalone
    char *last_prompt; // login form already offered to save, so it isn't asked twice
    gboolean is_private; // ephemeral session, nothing kept
    WebKitNetworkSession *network_session; // private tabs: own ephemeral session (owned)
    char *private_hides_host; // ephemeral hide rules of a private tab (host)
    GPtrArray *private_hides; // char* selectors hidden in this private tab only
    char *adblock_host;     // host the filter state below was chosen for
    gboolean adblock_paused; // blocking is off for this site
    gboolean adblock_active; // the compiled filter is attached to this view
    gboolean adblock_started_with_filter; // the current load began with the filter on
    guint adblock_lists;    // enabled lists (diagnostics)
    guint adblock_rules;    // rules across the enabled lists (diagnostics)
    gboolean inspector_open; // Web Inspector was shown for this tab
    gboolean translated; // page text currently replaced by a translation
    char *translate_target; // language code of the current translation
    guint translate_gen; // bumps to discard results of an older translation job

    // Tab memory / sleep state
    guint state_id;         // key in App->tabstates
    gboolean keep_awake;    // never unload this tab automatically
    gboolean sleeping;      // the view is unloaded; URL/scroll/history wait below
    gboolean sleep_pending; // waiting for the page to report its scroll position
    guint sleep_token;      // invalidates callbacks of a cancelled sleep/wake
    char *sleep_url;        // URL while sleeping
    int sleep_scroll_x;
    int sleep_scroll_y;
    GPtrArray *sleep_back;    // SleepEntry* oldest -> newest
    GPtrArray *sleep_forward; // SleepEntry* nearest -> farthest
    GPtrArray *restore_urls;  // char* loaded in order while waking
    guint restore_pos;
    int restore_forward;      // go_back calls left after loading forward URLs
    char *restore_current;    // URL the tab should end on
    int restore_scroll_x;
    int restore_scroll_y;

    // Hover preview
    GtkWidget *peek_pop;
    GtkWidget *peek_picture;
    GtkWidget *peek_placeholder;
    GtkWidget *peek_title_label;
    GtkWidget *peek_url_label;
    guint peek_source; // timeout id before the popover opens
    guint peek_token;  // discards snapshots of a preview already closed

    // Media state reported by data: URIs and real pages for "What's playing".
    gboolean media_active;
    gboolean media_playing;
    gboolean media_muted;
    char *media_title;
    // Detailed media state from data/pip.js (floating window and MPRIS).
    gboolean pip_playing;
    gboolean pip_muted;
    gboolean pip_has_video;
    gboolean pip_ad;
    gboolean pip_youtube;
    gboolean pip_soundcloud;
    gboolean pip_canvas;       // page lets a canvas read the video (not tainted)
    gboolean pip_state_valid;
    double pip_time;
    double pip_duration;
    double pip_volume;
    double pip_rect_x;
    double pip_rect_y;
    double pip_rect_w;
    double pip_rect_h;
    double pip_vw;
    double pip_vh;
    char *pip_host;            // host of the reported media page (owned)
    // Network failures: friendly error page, DNS retries and captive portal.
    char *error_uri;             // URL the error page stands for, NULL when none
    NetErrorKind error_kind;
    int error_retries;           // automatic DNS retries already made
    guint error_retry_source;    // timeout source for the next DNS retry
    gboolean error_showing;      // alternate HTML is being loaded now
    gboolean error_page_started; // the alternate HTML load has started (not the failed load)
    gboolean error_pending_failure; // a real retry load started and failed if load-failed fires
    guint net_token;             // discards captive portal probe results from older loads
    enum DocMode doc_mode; // built-in document view active in this tab, if any
    char *doc_path;        // local file being viewed/edited/extracted
    char *doc_uri;         // source URI (base URL for the document page)
    guint doc_gen;         // bumps to discard an older remote Markdown fetch
    gboolean doc_internal_load; // loading our own generated HTML page
} Tab;

typedef struct Group {
    Space *space;
    int id;
    char *name;
    int color;
    gboolean collapsed;
    GtkWidget *header;
    GtkWidget *arrow;
} Group;

typedef struct Split {
    Space *space;
    int id;
    GtkWidget *paned; // root GtkPaned: pane | (pane | (pane | pane))
    GPtrArray *tabs;  // Tab* (not owned), in pane order
    double sizes[4];  // pane widths as fractions, 0 when not set
} Split;

struct Space {
    App *app;
    char *name;
    int color;           // 0 none, 1 blue, 2 green, 3 orange, 4 red, 5 violet
    char *icon;
    char *grad_colours[3]; // "#RRGGBB" stops
    guint grad_count;
    double grad_angle;
    gboolean grad_grain;
    GtkCssProvider *chip_css; // gradient wash on the chip, owned
    GPtrArray *tabs;   // Tab*
    GPtrArray *groups; // Group*
    GPtrArray *splits; // Split*
    int next_group;
    int next_split;
    Tab *active;
    GtkWidget *chip;
};

typedef struct {
    App *app;
    char *url;
    char *title;
    gboolean keep_awake;
    char *folder; // empty for none
    GtkWidget *button;
} Pin;

typedef struct {
    char *url;
    char *title;
} ClosedTab;

typedef struct {
    DownloadInfo info; // first, so downloads.c can read a list of these as DownloadInfo*
    App *app;
    WebKitDownload *download; // NULL for a row kept after WebKit let go
    gint64 last_paint;
} DownloadItem;

enum PanelMode { PANEL_NONE, PANEL_BOOKMARKS, PANEL_HISTORY, PANEL_DOWNLOADS, PANEL_OUTLINE };

struct App {
    GtkApplication *gapp;
    char *profile_id;
    gboolean owns_session; // oldest window of its profile writes session.ini
    Profiles *profiles;
    GtkWidget *profile_button;
    GtkWidget *window;
    GtkWidget *window_shell;
    GtkWidget *menubar;            // standard menu bar (optional, Settings › Appearance)
    GtkWidget *root;
    GtkWidget *top_menu_button;    // ☰ in the top tab strip
    GtkWidget *sidebar;
    GtkWidget *sidebar_header;    // topbar in the column (or vertical in icon mode)
    GtkWidget *sidebar_header_buttons;
    GtkWidget *sidebar_toggle;    // fold / unfold the sidebar to icons
    GtkWidget *menu_button;       // ☰ in the sidebar
    GtkWidget *menu_button_float; // ☰ over the page while the sidebar is hidden
    GtkWidget *newtab_button;
    GtkWidget *new_private_button;
    GtkWidget *bookmarks_button;  // configurable sidebar buttons
    GtkWidget *media_panel;       // "What's playing" at the sidebar foot
    GtkWidget *media_rows;

    // Picture-in-Picture: the floating media window and its controls.
    GtkWidget *pip_window;
    GtkWidget *pip_picture;
    GtkWidget *pip_placeholder;
    GtkWidget *pip_title;
    GtkWidget *pip_host;
    GtkWidget *pip_time;
    GtkWidget *pip_scale;
    GtkWidget *pip_play;
    GtkWidget *pip_mute;
    GtkWidget *pip_skip;
    GtkWidget *pip_back;
    GtkWidget *pip_close;
    Tab *pip_tab;              // tab the floating window belongs to
    guint pip_gen;             // bumps to discard frames of a closed window
    guint pip_snapshot_source;
    gboolean pip_snapshot_pending;
    gboolean pip_scale_updating;
    gboolean pip_had_frame;
    gboolean pip_preview_failed;
    gint64 pip_last_frame_us;
    char *pip_js;              // data/pip.js

    // HTML5 video fullscreen (webkit fullscreen request from the page).
    gboolean video_fullscreen;
    gboolean video_fs_sidebar;
    gboolean video_fs_top_strip;
    gboolean video_fs_bookmarks;

    // MPRIS (org.mpris.MediaPlayer2.search), exposed for media keys.
    gboolean mpris_ready;
    guint mpris_bus_id;
    guint mpris_player_reg;
    guint mpris_root_reg;
    GtkWidget *top_strip;         // layout: tabs across the top
    GtkWidget *top_tabs_box;
    GtkWidget *back_button;
    GtkWidget *forward_button;
    GtkWidget *reload_button;
    GtkWidget *shortcuts_window;
    gboolean menu_ready;
    gboolean alt_alone;
    GtkWidget *spaces_box;
    GtkWidget *pins_box;
    GtkListBox *list;
    GtkWidget *stack;
    GtkWidget *content_overlay;
    gboolean restoring;

    // The field
    GtkWidget *revealer;
    GtkWidget *entry_wrap;
    GtkWidget *entry_private_chip; // "⊘ Private" beside the field in a private tab
    GtkEntry *entry;
    GtkEntryCompletion *completion;
    GtkListStore *completion_model;
    SuggestClient *suggest;
    GPtrArray *suggest_words; // char* from the engine for suggest_words_text
    char *suggest_words_text;
    gboolean suppress_entry_changed;

    // Find in page
    GtkWidget *find_revealer;
    GtkEntry *find_entry;
    GtkLabel *find_label;
    FindState find;

    // Panels: bookmarks, history, downloads
    GtkWidget *panel_revealer;
    GtkWidget *panel_title;
    GtkEntry *panel_filter;
    GtkWidget *panel_actions; // export/clear buttons for the open panel
    GtkWidget *panel_status;  // "Exported 4 pages to …" under the actions
    GtkListBox *panel_rows;
    GtkWidget *bookmark_panel_tools; // New Folder / Sort / Export / Import
    enum PanelMode panel_mode;
    GtkWidget *bookmarks_bar; // the row above the page
    GtkWidget *downloads_button; // in the sidebar, shown per settings or list

    // Tab switcher (Ctrl+K)
    GtkWidget *switch_revealer;
    GtkEntry *switch_entry;
    GtkListBox *switch_list;
    GPtrArray *switch_tabs; // Tab*

    GPtrArray *spaces; // Space*
    Space *active_space;
    Tab *active;
    GPtrArray *pins;    // Pin*
    GPtrArray *closed;  // ClosedTab*
    GPtrArray *downloads; // DownloadItem*
    char *skip_duplicate_url; // next download-started for this address was approved
    char *preset_destination; // path picked in the save dialog for the next download

    History *history;
    Bookmarks *bookmarks;
    Settings *settings;
    KeywordBook *keywords;
    Shortcuts *shortcuts;
    DevMode *devmode;
    GtkWidget *settings_window;
    GtkWidget *import_window;
    gpointer settings_ui; // SettingsUi, NULL while the dialog is closed
    ExtensionsStore *extensions;
    ExtensionStorage *extension_storage;
    GtkWidget *extensions_bar;      // sidebar row of extension action buttons
    GtkWidget *extensions_page_box; // Settings › Extensions content (weak)
    GtkWidget *appearance_bg_dropdown;
    GtkWidget *appearance_color_entry;
    GtkWidget *appearance_image_label;
    char *settings_notice; // shown on the Advanced page after import/reset

    WebKitUserContentFilter *custom_filter;
    WebKitUserContentFilterStore *filter_store;
    CustomFilters *custom; // the person's own filter rules
    GtkWidget *popup_revealer;
    GtkLabel *popup_label;
    GPtrArray *blocked_popups; // char* URIs of blocked popups
    Adblock *adblock;
    WebKitUserContentFilter *adblock_filter;
    SoupSession *adblock_session;
    guint adblock_compile_seq;
    gboolean adblock_compiling;
    gboolean adblock_first_ready;
    GtkWidget *adblock_page_box; // Settings › Ad Blocking content while open
    char *reader_js;
    char *login_js;
    char *autofill_js;
    char *peek_js;
    char *translate_js;
    char *outline_js;
    char *find_js;
    char *autoscroll_js;
    char *scroll_js;
    Outline *outline; // headings extracted from the active page (panel)
    char *doc_js;
    SoupSession *doc_session;
    TranslateCache *translate_cache;
    GtkWidget *add_space_button;
    Hides *hides;
    Sites *sites;
    Secrets *secrets;
    AutofillSecrets *autofill;
    HttpAuthVault *auth_vault;   // remembered HTTP/proxy sign-ins (libsecret)
    GHashTable *auth_prompts;    // prompt key -> AuthPrompt*, one dialog per space
    char *portal_url;            // captive portal sign-in address while detected
    GtkWidget *netbar_revealer;  // error / captive portal bar over the page
    GtkLabel *netbar_label;
    GtkWidget *netbar_action;    // "Open Login Page" while behind a portal
    GtkWidget *netbar_retry;
    guint portal_probe_gen;      // discards old captive portal probes
    char *style_css;             // data/style.css for in-page error views
    ZoomLevels *zooms;
    GtkWidget *site_button; // info button beside the address field

    // The "Sign in as" bar above a saved login form
    GtkWidget *fill_revealer;
    GtkWidget *fill_buttons;
    GtkLabel *fill_label;

    // Translation status/error bar over the page
    GtkWidget *translate_revealer;
    GtkLabel *translate_label;
    GtkWidget *translate_restore_button;

    // AI side panel: read the page, ask the configured endpoint, show the
    // streaming (or plain) answer.
    GtkWidget *ai_panel_revealer;
    GtkWidget *ai_panel_title;
    GtkLabel *ai_panel_status;
    GtkLabel *ai_answer_label;
    GtkWidget *ai_input_row;
    GtkEntry *ai_question_entry;
    GtkWidget *ai_send_button;
    GtkWidget *ai_stop_button;
    char *ai_js;
    AiChat *ai_chat;
    AiSecrets *ai_secrets;
    GtkLabel *ai_key_status; // Settings › AI, while open

    // Updates (GitHub Releases): banner, settings status and scheduler
    UpdateClient *update_client;
    UpdateRelease *update_release;
    GtkWidget *update_revealer;
    GtkLabel *update_label;
    GtkWidget *update_release_button;
    GtkWidget *update_download_button;
    GtkWidget *update_relaunch_button;
    GtkWidget *update_status_label; // Settings › Updates while the dialog is open
    char *update_status_text;
    guint update_timer_source;
    gboolean update_checking;
    gboolean update_downloading;

    guint tab_seq;
    guint save_source;
    TabState *tabstates; // sleep / keep-awake / unread rules per tab
    guint sleep_source;  // periodic sweep over inactive tabs
    int tab_state_seq;
    GHashTable *pin_folders_collapsed; // folder name -> GINT_TO_POINTER(1)
};

// Stores shared by every window of one profile: settings, history, bookmarks,
// passwords, site rules and shortcuts. Each profile has its own set on disk.
typedef struct {
    History *history;
    Bookmarks *bookmarks;
    Settings *settings;
    KeywordBook *keywords;
    Shortcuts *shortcuts;
    DevMode *devmode;
    Hides *hides;
    Sites *sites;
    Secrets *secrets;
    ZoomLevels *zooms;
    CustomFilters *custom;
    TranslateCache *translate_cache;
    AiSecrets *ai_secrets;
    guint8 atrest_key[ATREST_KEY_SIZE];
    gboolean atrest_key_ready;
    gboolean atrest_key_from_keyring;
    gboolean atrest_key_from_file;
} Shared;

// Per-GtkApplication state: the profile registry, the shared stores opened so
// far and every open window.
typedef struct {
    Profiles *profiles;
    GHashTable *shared; // profile id -> Shared*
    GPtrArray *apps;    // App*
    char *config_root;
    char *data_root;
    gboolean css_loaded;
    gboolean scheme_registered;
    gboolean downloads_connected;
} Runtime;

static App *g_front_app = NULL;

static Runtime *runtime_of(GtkApplication *gapp) {
    return gapp != NULL ? g_object_get_data(G_OBJECT(gapp), "search-runtime") : NULL;
}

static Runtime *app_runtime(App *app) {
    return app != NULL ? runtime_of(app->gapp) : NULL;
}

// ── small helpers ───────────────────────────────────────────────────────────

static void app_open_tab(App *app, const char *uri);
static Tab *app_open_tab_in(App *app, Space *space, const char *uri, gboolean lazy, const char *title);
static Tab *app_open_tab_ex(App *app, Space *space, const char *uri, gboolean lazy, const char *title,
                            gboolean is_private, gboolean background, WebKitNetworkSession *shared_session);
static Tab *open_private_tab(App *app, Space *space, const char *uri, WebKitNetworkSession *shared_session);
static void duplicate_tab(App *app, Tab *tab);
static void hide_fill_bar(App *app);
static void update_private_indicator(App *app);
static char *tab_hides_css(Tab *tab, const char *host);
static void tab_add_private_hide(Tab *tab, const char *host, const char *selector);
static void open_link_tab(App *app, Tab *from, const char *uri, gboolean is_private, gboolean split);
static void on_menu_closed(GtkPopover *popover, gpointer data);
static gboolean on_context_menu(WebKitWebView *view, WebKitContextMenu *menu, WebKitHitTestResult *hit, gpointer data);
static void activate_tab(App *app, Tab *tab);
static void close_tab(App *app, Tab *tab);
static void switch_space(App *app, Space *space);
static void schedule_save(App *app);
static void save_session_now(App *app);
static void apply_theme(App *app);
static void apply_surface_settings(App *app);
static void refresh_newtab_pages(App *app);
static void refresh_page_styles_all(App *app);
static gboolean app_theme_is_dark(App *app);
static void apply_block_ads(App *app);
static void apply_adblock_to_all_views(App *app);
static void adblock_page_refresh(App *app);
static void adblock_recompile(App *app);
static void adblock_tab_apply(Tab *tab, const char *uri);
static gboolean is_web_uri(const char *uri);
static gboolean on_view_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision,
                                      WebKitPolicyDecisionType type, gpointer data);
static void render_panel(App *app);
static void rebuild_panel_actions(App *app);
static void update_downloads_button(App *app);
static void open_download_file(DownloadItem *item);
static void show_download_in_folder(DownloadItem *item);
static void close_panel(App *app);
static void on_counted_matches(WebKitFindController *fc, guint count, gpointer data);
static void apply_hide_rules(Tab *tab);
static void apply_css_now(Tab *tab);
static gboolean on_row_drop(GtkDropTarget *target, const GValue *value, double x, double y, gpointer data);
static GdkContentProvider *on_row_drag_prepare(GtkDragSource *source, double x, double y, gpointer data);
static gboolean on_permission_request(WebKitWebView *view, WebKitPermissionRequest *request, gpointer data);
static gboolean on_authenticate(WebKitWebView *view, WebKitAuthenticationRequest *request, gpointer data);
static gboolean on_view_load_failed(WebKitWebView *view, WebKitLoadEvent event, const char *failing_uri,
                                    GError *error, gpointer data);
static void doc_reload_tab(Tab *tab);
static void auth_prompts_close_for_tab(App *app, Tab *tab);
static void tab_clear_net_error(Tab *tab);
static void netbar_hide(App *app);
static void on_hide_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_login_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_autofill_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_scroll_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_autoscroll_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_pointerlock_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static gboolean on_view_wheel_scroll(GtkEventControllerScroll *controller, double dx, double dy,
                                     gpointer data);
static void request_outline(App *app);
static void apply_reader_options(App *app);
static void find_step(App *app, gboolean previous);
static void tab_save_scroll_now(Tab *tab);
static void on_doc_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static gboolean doc_handle_navigation(Tab *tab, WebKitPolicyDecision *decision, const char *uri);
static void doc_reset(Tab *tab);
static void doc_request_save(Tab *tab);
static void show_fill_bar(App *app, Tab *tab);
static void show_autofill_bar(App *app, Tab *tab, const char *kind);
static void apply_proxy(App *app);
static void apply_developer_extras(App *app);
static WebKitWebInspector *tab_inspector(Tab *tab);
static void tab_show_inspector(Tab *tab);
static void on_uri_scheme(WebKitURISchemeRequest *request, gpointer data);
static void on_fill_close(GtkButton *button, gpointer data);
static void on_proxy_changed(GtkEditable *editable, gpointer data);
static void on_proxy_activate(GtkEntry *entry, gpointer data);
static void close_find(App *app);
static void close_switcher(App *app);
static void pin_add(App *app, const char *url, const char *title);
static void on_space_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data);
static void rebuild_sidebar(App *app);
static void split_tabs(App *app, Tab *a, Tab *b);
static Split *split_find(Space *space, int id);
static void split_rebuild(App *app, Split *s);
static void split_clear_paned_tree(GtkWidget *paned);
static void split_destroy_paned(App *app, Split *s);
static void tab_clear_pane(Tab *tab);
static void split_take_out_tab(App *app, Tab *tab);
static void split_dissolve(App *app, Split *s);
static void split_on_tab_closed(App *app, Tab *tab, Tab **replacement);
static void split_update_focus(App *app);
static void split_active_tab(App *app);
static void on_view_focus_enter(GtkEventControllerFocus *controller, gpointer data);
static gboolean on_content_drop(GtkDropTarget *target, const GValue *value, double x, double y, gpointer data);
static void suggest_reset(App *app);
static void refresh_suggestions(App *app, const char *text);
static void menu_perform(App *app, const char *id, GVariant *value);
static void on_tab_menu_new_group(GtkButton *button, gpointer data);
static void on_tab_menu_leave_group(GtkButton *button, gpointer data);
static void on_tab_menu_split(GtkButton *button, gpointer data);
static void on_tab_menu_remove_split(GtkButton *button, gpointer data);
static void on_tab_menu_separate_split(GtkButton *button, gpointer data);
static void on_group_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data);
static GtkWidget *group_header_new(Group *group);
static void delete_space(App *app, Space *space);
static void rename_space_dialog(App *app, Space *space);
static void space_settings_dialog(App *app, Space *space);
static void apply_space_style(Space *space);
static void on_add_space_clicked(GtkButton *button, gpointer data);
static void pin_remove(App *app, const char *url);
static gboolean pin_contains(App *app, const char *url);
static void menu_refresh(App *app);
static void menu_toggle(App *app);
static App *app_new_window(GtkApplication *gapp, const char *profile_id, gboolean restore);
static void open_window_for_profile(App *app, const char *profile_id, gboolean present_existing);
static void open_new_profile_dialog(App *app);
static void open_profiles_dialog(App *app);
static void profile_menu_show(App *app, GtkWidget *anchor);
static void start_spaces_export(App *app);
static void start_spaces_import(App *app);
static const char *profile_name_for(App *app, const char *profile_id);
static void menu_apply_sidebar(App *app);
static void apply_layout(App *app);
static void update_sidebar_buttons(App *app);
static void rebuild_top_tabs(App *app);
static void update_top_nav(App *app);
static void rebuild_media_panel(App *app);
static void on_media_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void on_pip_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void pip_open(App *app, Tab *tab);
static void pip_close(App *app, gboolean return_to_tab);
static void pip_toggle(App *app);
static void pip_refresh_ui(App *app);
static void pip_send_command(Tab *tab, PipCommand cmd, double value, gboolean has_value);
static void mpris_setup(App *app);
static void mpris_update(App *app);
static gboolean on_video_enter_fullscreen(WebKitWebView *view, gpointer data);
static gboolean on_video_leave_fullscreen(WebKitWebView *view, gpointer data);
static void open_shortcuts(App *app);
static void separate_split(App *app, Tab *tab);
static void cycle_tab(App *app, int delta);
static void open_file_dialog(App *app);
static void on_fullscreen_changed(GObject *window, GParamSpec *spec, gpointer data);
static void shortcuts_apply_accels(App *app);
static void install_content_scripts(App *app, Tab *tab);
static void apply_peek_modifier(App *app);
static void apply_extensions_all(App *app);
static void extensions_refresh_sidebar(App *app);
static void extensions_page_refresh(App *app);
static void on_ext_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data);
static void open_hidden_dialog(App *app);
static const char *site_permission_title(SitePermission permission);
static const char *site_decision_title(SiteDecision decision);
static void open_site_card(App *app, const char *host);
static void open_site_card_active(App *app);
static void on_site_button_clicked(GtkButton *button, gpointer data);
static void apply_adblock_for_uri(App *app, Tab *tab, const char *uri);
static void apply_adblock_to_tab(App *app, Tab *tab);
static void apply_adblock_to_host(App *app, const char *host, gboolean reload);
static void refresh_hide_rules_for_host(App *app, const char *host);
static void start_translation(App *app, Tab *tab, const char *target);
static void restore_translation(App *app, Tab *tab);
static void show_translate_banner(App *app, const char *text, gboolean show_restore);
static gboolean tab_still_open(App *app, Tab *tab);
static void ai_start(App *app, Tab *tab, AiAskKind ask);
static void close_ai_panel(App *app);
static void ai_forget_tab(App *app, Tab *tab);
static void tab_restore_on_load_finished(Tab *tab);
static gboolean shortcut_combo_from_event(guint keyval, GdkModifierType state, KeyCombo *out);
static void recompile_custom_filters(App *app);
static void set_privacy_status(App *app, const char *text);
static void show_blocked_popup_bar(App *app);
static void popup_page_refresh_rules(App *app);
static void tab_wake(App *app, Tab *tab);
static void tab_cancel_sleep_pending(Tab *tab);
static void tab_sleep_sweep(App *app);
static void tab_sleep_update(Tab *tab);
static void tab_unread_update(Tab *tab);
static void tab_wake_all(App *app);
static void rebuild_pins(App *app);
static void pin_folder_dialog(App *app, Pin *pin);
static void peek_hide(Tab *tab);
static void tab_update_tooltip(Tab *tab);
static Pin *pin_find(App *app, const char *url);
static gboolean tab_kept_awake(App *app, Tab *tab);
static Tab *find_tab_by_state(App *app, guint state_id);
static void on_row_hover_enter(GtkEventControllerMotion *controller, double x, double y, gpointer data);
static void on_row_hover_leave(GtkEventControllerMotion *controller, gpointer data);
static void apply_filters_all(App *app);
static void open_settings_on(App *app, const char *page_id);
static void apply_accessibility_classes(GtkWidget *widget, const Settings *settings);
static GtkWidget *settings_label_row(const char *heading, const char *hint, GtkWidget *control);
static void on_sidebar_switch(GObject *sw, GParamSpec *spec, gpointer data);
static void on_adblock_switch(GObject *sw, GParamSpec *spec, gpointer data);
static void relaunch_app(App *app);
static void update_check_start(App *app);
static void update_schedule_cancel(App *app);
static void update_schedule_next(App *app, guint delay_seconds);
static void update_set_status(App *app, const char *text);
static void update_hide_banner(App *app);
static void start_update_download(App *app);
static Shared *app_shared(App *app);
static gboolean shared_atrest_key_ensure(Runtime *rt, Shared *shared, const char *profile_id);

typedef void (*BmPromptCb)(App *app, const char *text, const char *key);
static void open_bookmark_prompt(App *app, const char *title, const char *hint, const char *initial,
                                 const char *ok_label, BmPromptCb cb, const char *key);
static void bookmarks_ui_refresh(App *app);
static void render_bookmarks_bar(App *app);
static void start_bookmark_import(App *app);
static void start_bookmark_export(App *app, gboolean html);
static void export_bookmarks_direct(App *app, gboolean html);
static void open_import_dialog(App *app, MigrationKind initial_kind);
static void open_welcome(App *app);
static void open_whats_new(App *app);
static void start_export_all(App *app);
static void start_settings_export(App *app);
static char *import_spaces_path(App *app, const char *path);

static char *app_config_path(App *app, const char *name) {
    return profile_config_path(app->profiles, app->profile_id, name);
}

static char *app_data_path(App *app, const char *name) {
    return profile_data_path(app->profiles, app->profile_id, name);
}

// Gives an icon-only button or a row a spoken name for screen readers.
static void widget_set_accessible_label(GtkWidget *widget, const char *label) {
    if (widget == NULL || label == NULL || !GTK_IS_ACCESSIBLE(widget)) return;
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   label, -1);
}

static void widget_set_accessible_description(GtkWidget *widget, const char *text) {
    if (widget == NULL || text == NULL || !GTK_IS_ACCESSIBLE(widget)) return;
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget),
                                   GTK_ACCESSIBLE_PROPERTY_DESCRIPTION, text, -1);
}

static void apply_accessibility_classes(GtkWidget *widget, const Settings *settings) {
    if (widget == NULL || settings == NULL) return;
    if (settings->high_contrast_tabs) gtk_widget_add_css_class(widget, "high-contrast-tabs");
    else gtk_widget_remove_css_class(widget, "high-contrast-tabs");
    if (settings->roomy_tabs) gtk_widget_add_css_class(widget, "roomy-tabs");
    else gtk_widget_remove_css_class(widget, "roomy-tabs");
    if (settings->reduced_motion) gtk_widget_add_css_class(widget, "reduced-motion");
    else gtk_widget_remove_css_class(widget, "reduced-motion");
    if (settings->focus_rings) gtk_widget_add_css_class(widget, "focus-rings");
    else gtk_widget_remove_css_class(widget, "focus-rings");
    if (settings->focus_rings) gtk_widget_remove_css_class(widget, "no-focus-rings");
    else gtk_widget_add_css_class(widget, "no-focus-rings");
}

static char *host_of(const char *uri) {
    if (uri == NULL) return NULL;
    GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return NULL;
    const char *host = g_uri_get_host(parsed);
    char *out = NULL;
    if (host && host[0]) {
        out = g_ascii_strdown(host, -1);
        if (g_str_has_prefix(out, "www.")) {
            char *trimmed = g_strdup(out + 4);
            g_free(out);
            out = trimmed;
        }
    }
    g_uri_unref(parsed);
    return out;
}

// The letter a tab shows before its icon arrives: the site's first letter,
// else the title's.
static char *letter_for(const char *uri, const char *title) {
    char *host = host_of(uri);
    const char *src = host && host[0] ? host : (title && title[0] ? title : NULL);
    char buf[8] = {0};
    if (src != NULL) {
        gunichar c = g_utf8_get_char_validated(src, -1);
        if (c != (gunichar)-1 && c != (gunichar)-2) {
            gunichar upper = g_unichar_toupper(c);
            int n = g_unichar_to_utf8(upper, buf);
            buf[n] = '\0';
        }
    }
    g_free(host);
    if (buf[0] == '\0') return g_strdup("\xe2\x80\xa2"); // •
    return g_strdup(buf);
}

static const char *tab_url(Tab *tab) {
    if (tab == NULL) return NULL;
    if (tab->sleeping && tab->sleep_url && tab->sleep_url[0]) return tab->sleep_url;
    if (tab->restore_urls != NULL && tab->restore_current && tab->restore_current[0])
        return tab->restore_current;
    if (tab->newtab) return NULL;
    if (tab->pending_uri && tab->pending_uri[0]) return tab->pending_uri;
    // Document views run in about:blank with their source URI as the base;
    // report the source so the address bar, session and duplicate tab keep it.
    if (tab->doc_mode != DOC_NONE && tab->doc_uri != NULL && tab->doc_uri[0]) return tab->doc_uri;
    if (tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view)) return NULL;
    const char *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(tab->view));
    return uri && uri[0] ? uri : NULL;
}

// The info button beside the field applies to the site of the active tab.
static void update_site_button(App *app) {
    if (app == NULL || app->site_button == NULL) return;
    char *host = app->active != NULL ? host_of(tab_url(app->active)) : NULL;
    gboolean have = host != NULL && host[0] != '\0';
    gtk_widget_set_sensitive(app->site_button, have);
    if (have) {
        char *tip = g_strdup_printf("Site settings for %s", host);
        gtk_widget_set_tooltip_text(app->site_button, tip);
        g_free(tip);
    } else {
        gtk_widget_set_tooltip_text(app->site_button, "Site settings");
    }
    g_free(host);
}

// ── window title, spaces, column ────────────────────────────────────────────

static void sync_window_title(App *app) {
    const char *title = NULL;
    if (app->active != NULL) title = privacy_window_title(app->active->is_private, app->active->name);
    if (title != NULL && title[0] && strcmp(title, "New Tab") != 0 && strcmp(title, "Private") != 0) {
        gtk_window_set_title(GTK_WINDOW(app->window), title);
    } else if (app->active != NULL && app->active->is_private) {
        gtk_window_set_title(GTK_WINDOW(app->window), privacy_window_title(TRUE, NULL));
    } else {
        gtk_window_set_title(GTK_WINDOW(app->window), "Search");
    }
    const char *window_title = gtk_window_get_title(GTK_WINDOW(app->window));
    if (window_title != NULL) widget_set_accessible_label(app->window, window_title);
}

static void mark_active(App *app) {
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        gboolean current = space == app->active_space;
        if (current) gtk_widget_add_css_class(space->chip, "active");
        else gtk_widget_remove_css_class(space->chip, "active");
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (current && tab == space->active) gtk_widget_add_css_class(tab->row, "active");
            else gtk_widget_remove_css_class(tab->row, "active");
        }
    }
    split_update_focus(app);
    sync_window_title(app);
    update_private_indicator(app);
    update_top_nav(app);
    rebuild_top_tabs(app);
    menu_refresh(app);
}

// The field and the tab row say that this tab is private; the field carries
// the same accent border and a "⊘ Private" chip while it is shown.
static void update_private_indicator(App *app) {
    gboolean priv = app->active != NULL && app->active->is_private;
    if (app->entry_private_chip != NULL) gtk_widget_set_visible(app->entry_private_chip, priv);
    if (app->entry != NULL) {
        if (priv) gtk_widget_add_css_class(GTK_WIDGET(app->entry), "private");
        else gtk_widget_remove_css_class(GTK_WIDGET(app->entry), "private");
    }
}

static char *space_letter(const char *name) {
    char buf[8] = {0};
    if (name && name[0]) {
        gunichar c = g_utf8_get_char_validated(name, -1);
        if (c != (gunichar)-1 && c != (gunichar)-2) {
            int n = g_unichar_to_utf8(g_unichar_toupper(c), buf);
            buf[n] = '\0';
        }
    }
    if (buf[0] == '\0') return g_strdup("S");
    return g_strdup(buf);
}

// A space's colour or gradient on its chip. Colour classes live in
// data/style.css; a gradient is a tiny per-widget CSS provider so two spaces
// in one window can have different washes.
static void apply_space_style(Space *space) {
    if (space == NULL || space->chip == NULL) return;
    for (int i = 1; i <= 7; i++) {
        char cls[24];
        g_snprintf(cls, sizeof cls, "space-color-%d", i);
        gtk_widget_remove_css_class(space->chip, cls);
    }
    int color = space->color;
    if (color < 0 || color > 7) color = 0;
    if (color > 0) {
        char cls[24];
        g_snprintf(cls, sizeof cls, "space-color-%d", color);
        gtk_widget_add_css_class(space->chip, cls);
    }
    GtkStyleContext *style = gtk_widget_get_style_context(space->chip);
    if (space->chip_css != NULL) {
        gtk_style_context_remove_provider(style, GTK_STYLE_PROVIDER(space->chip_css));
        g_object_unref(space->chip_css);
        space->chip_css = NULL;
    }
    if (space->grad_count >= 2) {
        double angle = space->grad_angle > 0 ? space->grad_angle : 135.0;
        GString *css = g_string_new(NULL);
        g_string_append_printf(css, ".space-chip { background-image: linear-gradient(%.0fdeg, ", angle);
        for (guint i = 0; i < space->grad_count && i < 3; i++) {
            if (i > 0) g_string_append(css, ", ");
            g_string_append(css, space->grad_colours[i] ? space->grad_colours[i] : "#5b5bd6");
        }
        g_string_append(css, "); color: #ffffff; background-color: transparent; }\n");
        GtkCssProvider *provider = gtk_css_provider_new();
        gtk_css_provider_load_from_string(provider, css->str);
        gtk_style_context_add_provider(style, GTK_STYLE_PROVIDER(provider),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
        space->chip_css = provider;
        g_string_free(css, TRUE);
    }
}

static void on_space_chip_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Space *space = data;
    switch_space(space->app, space);
}

static Space *add_space_ui(App *app, const char *name, gboolean switch_to) {
    Space *space = g_new0(Space, 1);
    space->app = app;
    space->name = g_strdup(name && name[0] ? name : "Space");
    space->grad_angle = 135.0;
    space->tabs = g_ptr_array_new();
    space->groups = g_ptr_array_new();
    space->splits = g_ptr_array_new();

    GtkWidget *chip = gtk_button_new_with_label("");
    char *letter = space_letter(space->name);
    gtk_button_set_label(GTK_BUTTON(chip), letter);
    g_free(letter);
    gtk_widget_add_css_class(chip, "space-chip");
    gtk_widget_set_tooltip_text(chip, space->name);
    widget_set_accessible_label(chip, space->name);
    gtk_widget_set_focusable(chip, TRUE);
    g_signal_connect(chip, "clicked", G_CALLBACK(on_space_chip_clicked), space);
    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_space_right_click), space);
    gtk_widget_add_controller(chip, GTK_EVENT_CONTROLLER(rc));
    if (app->add_space_button) gtk_widget_insert_before(chip, app->spaces_box, app->add_space_button);
    else gtk_box_append(GTK_BOX(app->spaces_box), chip);
    space->chip = chip;
    apply_space_style(space);

    g_ptr_array_add(app->spaces, space);
    if (switch_to) switch_space(app, space);
    else schedule_save(app);
    return space;
}

static void switch_space(App *app, Space *space) {
    if (space == NULL) return;
    app->active_space = space;
    if (space->tabs->len == 0) {
        app_open_tab_in(app, space, NULL, FALSE, NULL);
        activate_tab(app, space->active);
        return;
    }
    rebuild_sidebar(app);
    Tab *tab = space->active ? space->active : g_ptr_array_index(space->tabs, 0);
    activate_tab(app, tab);
}

// ── favicons ────────────────────────────────────────────────────────────────

static void update_favicon(Tab *tab) {
    GdkTexture *texture = (tab->view != NULL && WEBKIT_IS_WEB_VIEW(tab->view))
                              ? webkit_web_view_get_favicon(WEBKIT_WEB_VIEW(tab->view))
                              : NULL;
    if (texture != NULL) {
        gtk_image_set_from_paintable(GTK_IMAGE(tab->favicon_img), GDK_PAINTABLE(texture));
        gtk_stack_set_visible_child_name(GTK_STACK(tab->favicon), "icon");
    } else {
        char *letter = letter_for(tab_url(tab), tab->name);
        gtk_label_set_text(GTK_LABEL(tab->letter), letter);
        g_free(letter);
        gtk_stack_set_visible_child_name(GTK_STACK(tab->favicon), "letter");
    }
}

static void on_view_favicon(GObject *object, GParamSpec *spec, gpointer data) {
    (void)object;
    (void)spec;
    Tab *tab = data;
    update_favicon(tab);
}

// A revealer laid over the page still takes clicks while it is hidden
// (it is allocated the whole overlay). Make it transparent to the pointer
// unless it is actually revealed.
static void on_revealer_reveal_changed(GObject *object, GParamSpec *spec, gpointer data) {
    (void)spec; (void)data;
    gtk_widget_set_can_target(GTK_WIDGET(object), gtk_revealer_get_reveal_child(GTK_REVEALER(object)));
}
static void watch_revealer(GtkWidget *revealer) {
    gtk_widget_set_can_target(revealer, gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)));
    g_signal_connect(revealer, "notify::reveal-child", G_CALLBACK(on_revealer_reveal_changed), NULL);
    if (g_object_get_data(G_OBJECT(revealer), "search-transition-ms") == NULL) {
        g_object_set_data(G_OBJECT(revealer), "search-transition-ms",
                          GINT_TO_POINTER((gint)gtk_revealer_get_transition_duration(GTK_REVEALER(revealer))));
    }
}

static void set_css_class(GtkWidget *widget, const char *name, gboolean on) {
    if (widget == NULL) return;
    if (on) gtk_widget_add_css_class(widget, name);
    else gtk_widget_remove_css_class(widget, name);
}

// Surface options: reduced motion (GTK revealers + CSS), translucent glass
// chrome when the display is composited, scrollbar style classes, and the
// fullscreen class. Called whenever one of those settings or the fullscreen
// state changes.
static void apply_surface_settings(App *app) {
    if (app == NULL || app->window == NULL || app->settings == NULL) return;
    Settings *s = app->settings;
    GtkWidget *win = app->window;
    set_css_class(win, "reduce-motion", s->reduce_motion);
    GdkDisplay *display = gtk_widget_get_display(win);
    gboolean composited = display != NULL && gdk_display_is_composited(display);
    // GTK CSS alpha needs a compositing display (Mutter, KWin, Xfwm4 with
    // compositing, ...); without one the window stays opaque.
    set_css_class(win, "glass", s->glass && composited);
    set_css_class(win, "scrollbars-overlay", s->scrollbars == SCROLLBARS_OVERLAY);
    set_css_class(win, "scrollbars-hidden", s->scrollbars == SCROLLBARS_HIDDEN);
    set_css_class(win, "fullscreen", gtk_window_is_fullscreen(GTK_WINDOW(win)));
    if (app->settings_window != NULL)
        set_css_class(app->settings_window, "reduce-motion", s->reduce_motion);
    GtkWidget *revealers[] = {
        app->revealer, app->find_revealer, app->panel_revealer, app->switch_revealer,
        app->fill_revealer, app->popup_revealer, app->translate_revealer,
    };
    for (gsize i = 0; i < G_N_ELEMENTS(revealers); i++) {
        GtkWidget *r = revealers[i];
        if (r == NULL || !GTK_IS_REVEALER(r)) continue;
        gint duration = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "search-transition-ms"));
        gtk_revealer_set_transition_duration(GTK_REVEALER(r),
                                             s->reduce_motion ? 0 : (guint)MAX(0, duration));
    }
}


static gboolean entry_shown(App *app) {
    return gtk_revealer_get_reveal_child(GTK_REVEALER(app->revealer));
}

static void hide_entry(App *app) {
    suggest_reset(app);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->revealer), FALSE);
    if (app->active) gtk_widget_grab_focus(app->active->view);
}

// The field sits in the middle of a new tab and at the top of a page being
// edited, and shows what it is for.
static void show_entry(App *app, gboolean blank) {
    gtk_widget_set_valign(app->entry_wrap, blank ? GTK_ALIGN_CENTER : GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->entry_wrap, blank ? 0 : 14);
    gboolean priv = app->active != NULL && app->active->is_private;
    gtk_entry_set_placeholder_text(app->entry, priv ? "Search privately or enter an address"
                                                     : "Search or enter an address");
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->revealer), TRUE);
    gtk_widget_grab_focus(GTK_WIDGET(app->entry));
    gtk_editable_select_region(GTK_EDITABLE(app->entry), 0, -1);
}

static void tab_update_tooltip(Tab *tab) {
    if (tab == NULL) return;
    // Tab rows show the hover preview instead of a tooltip; keep the badge's
    // own hint current.
    if (tab->sleep_badge != NULL) {
        gtk_widget_set_tooltip_text(tab->sleep_badge,
                                    tab->sleeping ? "Sleeping tab — click to wake"
                                                  : "Inactive tab");
    }
}

// The title shown in the tab list and top strip. The real page title stays
// in tab->name for history, sessions and the window title; TidyTitles only
// changes what is displayed.
static char *tab_display_title(Tab *tab) {
    if (tab == NULL || tab->name == NULL) return g_strdup("");
    if (tab->app != NULL && tab->app->settings != NULL && tab->app->settings->tidy_titles)
        return titles_tidy(tab->name);
    return g_strdup(tab->name);
}

static void tab_sync_title_label(Tab *tab) {
    if (tab == NULL) return;
    char *shown = tab_display_title(tab);
    if (tab->title != NULL) gtk_label_set_text(GTK_LABEL(tab->title), shown);
    if (tab->row != NULL) {
        char *label = g_strdup_printf("Tab: %s", shown);
        widget_set_accessible_label(tab->row, label);
        g_free(label);
    }
    g_free(shown);
    tab_update_tooltip(tab);
}

static void tab_rename(App *app, Tab *tab, const char *title) {
    g_free(tab->name);
    tab->name = g_strdup(title && title[0] ? title : privacy_blank_title(tab->is_private));
    tab_sync_title_label(tab);
    if (tab == app->active) sync_window_title(app);
    rebuild_top_tabs(app);
}

static void activate_tab(App *app, Tab *tab) {
    if (tab == NULL) return;
    suggest_reset(app);
    peek_hide(tab);
    Tab *old_active = app->active;
    if (old_active != NULL && old_active != tab) tab_save_scroll_now(old_active);
    gboolean space_changed = app->active_space != tab->space;
    gboolean waking = tab->sleeping;
    if (tab->sleeping) tab_wake(app, tab);
    else if (tab->sleep_pending) tab_cancel_sleep_pending(tab);
    app->active_space = tab->space;
    tab->space->active = tab;
    app->active = tab;
    if (tab->state_id && app->tabstates) {
        tabstate_activate(app->tabstates, (int)tab->state_id, g_get_monotonic_time());
        tab_unread_update(tab);
    }
    if (tab->is_private) hide_fill_bar(app);
    Split *split = tab->split_id ? split_find(tab->space, tab->split_id) : NULL;
    if (split != NULL && g_ptr_array_find(split->tabs, tab, NULL)) {
        gtk_stack_set_visible_child(GTK_STACK(app->stack), split->paned);
    } else if (tab->view != NULL) {
        gtk_stack_set_visible_child(GTK_STACK(app->stack), tab->view);
    }
    if (space_changed) rebuild_sidebar(app);
    mark_active(app);

    if (waking) {
        hide_entry(app);
    } else if (tab->pending_uri) {
        char *uri = g_steal_pointer(&tab->pending_uri);
        hide_entry(app);
        if (tab->view != NULL) webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
        g_free(uri);
    } else {
        const char *uri = tab->view != NULL ? webkit_web_view_get_uri(WEBKIT_WEB_VIEW(tab->view)) : NULL;
        if (tab->newtab || uri == NULL || uri[0] == '\0') {
            gtk_editable_set_text(GTK_EDITABLE(app->entry), "");
            show_entry(app, TRUE);
        } else {
            hide_entry(app);
        }
    }
    if (tab->scroll_x > 0 || tab->scroll_y > 0) {
        if (tab->view != NULL) {
            char *script = g_strdup_printf("window.scrollTo(%d, %d);", tab->scroll_x, tab->scroll_y);
            webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL, NULL,
                                                NULL, NULL);
            g_free(script);
        }
    }
    if (gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer)) &&
        app->panel_mode == PANEL_OUTLINE)
        request_outline(app);
    if (!entry_shown(app) && tab->view != NULL) gtk_widget_grab_focus(tab->view);
    schedule_save(app);
    tab_sleep_sweep(app);
}

typedef struct {
    App *app;
    Tab *tab;
} ScrollSaveCtx;

static void on_scroll_saved(GObject *source, GAsyncResult *res, gpointer data) {
    ScrollSaveCtx *ctx = data;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    if (value != NULL && jsc_value_is_string(value) && tab_still_open(ctx->app, ctx->tab)) {
        char *text = jsc_value_to_string(value);
        int x = 0, y = 0;
        if (reading_parse_scroll(text, &x, &y)) {
            ctx->tab->scroll_x = x;
            ctx->tab->scroll_y = y;
        }
        g_free(text);
    }
    if (error != NULL) g_error_free(error);
    if (value != NULL) g_object_unref(value);
    g_free(ctx);
}

// Ask the page for its exact scroll offset before switching away; the
// scroll.js listener normally keeps it up to date already.
static void tab_save_scroll_now(Tab *tab) {
    if (tab == NULL || tab->view == NULL) return;
    ScrollSaveCtx *ctx = g_new0(ScrollSaveCtx, 1);
    ctx->app = tab->app;
    ctx->tab = tab;
    webkit_web_view_evaluate_javascript(
        WEBKIT_WEB_VIEW(tab->view),
        "(window.__searchScroll ? window.__searchScroll.current() : "
        "(Math.round(window.scrollX || 0) + ',' + Math.round(window.scrollY || 0)))",
        -1, NULL, NULL, NULL, on_scroll_saved, ctx);
}

static void on_scroll_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (!jsc_value_is_string(value)) return;
    char *text = jsc_value_to_string(value);
    int x = 0, y = 0;
    if (reading_parse_scroll(text, &x, &y)) {
        tab->scroll_x = x;
        tab->scroll_y = y;
    }
    g_free(text);
}

static void on_autoscroll_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (!jsc_value_is_string(value)) return;
    char *text = jsc_value_to_string(value);
    tab->autoscroll = g_strcmp0(text, "on") == 0;
    g_free(text);
    if (tab->app->active == tab) menu_refresh(tab->app);
}

static void on_pointerlock_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (!jsc_value_is_string(value)) return;
    char *text = jsc_value_to_string(value);
    tab->pointer_locked = g_strcmp0(text, "on") == 0;
    g_free(text);
}

static void on_view_title(GObject *object, GParamSpec *spec, gpointer data) {
    (void)spec;
    Tab *tab = data;
    if (tab->newtab) {
        // The internal new-tab page keeps the blank title, "New Tab" or
        // "Private" for a private tab; the page's own <title> is not used.
        tab_rename(tab->app, tab, NULL);
        return;
    }
    const char *title = webkit_web_view_get_title(WEBKIT_WEB_VIEW(object));
    const char *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(object));
    if (title == NULL || title[0] == '\0') {
        if (uri == NULL || uri[0] == '\0') tab_rename(tab->app, tab, NULL);
        return;
    }
    if (tab->state_id && tab->app->tabstates) {
        if (tabstate_note_title(tab->app->tabstates, (int)tab->state_id, title)) {
            tab_unread_update(tab);
        }
    }
    tab_rename(tab->app, tab, title);
    if (tab->app->panel_mode == PANEL_HISTORY) render_panel(tab->app);
    schedule_save(tab->app);
}

static void on_view_load_changed(WebKitWebView *view, WebKitLoadEvent event, gpointer data) {
    Tab *tab = data;
    App *app = tab->app;
    if (event == WEBKIT_LOAD_STARTED) {
        if (tab->error_showing) {
            // The error page's own alternate HTML load starts after the
            // failed load's FINISHED event; remember it so FINISHED only
            // ends the error page load once, not the failed load.
            tab->error_page_started = TRUE;
        } else {
            const char *started = webkit_web_view_get_uri(view);
            if (tab->error_uri != NULL && g_strcmp0(started, tab->error_uri) != 0 &&
                !tab->error_pending_failure) {
                tab_clear_net_error(tab);
                if (app->active == tab) netbar_hide(app);
            } else if (tab->error_uri != NULL) {
                tab->error_pending_failure = TRUE;
                if (tab->error_retry_source) {
                    g_source_remove(tab->error_retry_source);
                    tab->error_retry_source = 0;
                }
            }
        }
    } else if (event == WEBKIT_LOAD_FINISHED) {
        if (tab->error_showing) {
            if (tab->error_page_started) {
                tab->error_showing = FALSE;
                tab->error_page_started = FALSE;
            }
        } else if (tab->error_pending_failure) {
            tab_clear_net_error(tab);
            if (app->active == tab) {
                netbar_hide(app);
                g_clear_pointer(&app->portal_url, g_free);
            }
        }
    }
    if (tab->restore_urls != NULL) {
        // Waking a sleeping tab replays its back/forward history; the URL
        // queue drives the loads, so skip the usual start/finish bookkeeping.
        if (event == WEBKIT_LOAD_FINISHED) tab_restore_on_load_finished(tab);
        return;
    }
    if (event == WEBKIT_LOAD_STARTED) {
        const char *started = webkit_web_view_get_uri(view);
        if (started != NULL && started[0] != '\0')
            tab->newtab = g_strcmp0(started, "search://newtab") == 0;
        if (app->pip_tab == tab) pip_close(app, FALSE);
        tab->pip_state_valid = FALSE;
        tab->pip_playing = FALSE;
        tab->pip_ad = FALSE;
        tab->pip_canvas = FALSE;
        tab->pip_has_video = FALSE;
        g_clear_pointer(&tab->pip_host, g_free);
        tab->reader = FALSE;
        tab->autoscroll = FALSE;
        tab->scroll_x = 0;
        tab->scroll_y = 0;
        adblock_tab_apply(tab, tab->newtab ? NULL : started);
        tab->adblock_started_with_filter = tab->adblock_active;
        tab->translate_gen++;
        tab->translated = FALSE;
        g_free(tab->translate_target);
        tab->translate_target = NULL;
        apply_hide_rules(tab);
        if (tab == app->active && app->fill_revealer &&
            gtk_revealer_get_reveal_child(GTK_REVEALER(app->fill_revealer))) {
            gtk_revealer_set_reveal_child(GTK_REVEALER(app->fill_revealer), FALSE);
        }
        if (tab == app->active && app->translate_revealer)
            gtk_revealer_set_reveal_child(GTK_REVEALER(app->translate_revealer), FALSE);
        menu_refresh(app);
        return;
    }
    if (event != WEBKIT_LOAD_FINISHED) return;
    tab->doc_internal_load = FALSE;
    if (tab->newtab) return;
    const char *uri = webkit_web_view_get_uri(view);
    if (uri == NULL || uri[0] == '\0') return;
    // Re-assert the hide rules and darken filter now that the URI is certain
    // and the document exists, so pages already open match the setting.
    apply_hide_rules(tab);
    apply_css_now(tab);
    const char *title = webkit_web_view_get_title(view);
    if (privacy_record_history(tab->is_private, uri)) {
        history_add(app->history, uri, title ? title : "", g_get_real_time());
    }
    update_favicon(tab);
    char *zoom_host = host_of(uri);
    if (privacy_apply_saved_zoom(tab->is_private, zoom_host)) {
        double saved_zoom = zoom_get(app->zooms, zoom_host);
        if (saved_zoom != tab->zoom) {
            tab->zoom = saved_zoom;
            webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(view), saved_zoom);
        }
    }
    g_free(zoom_host);
    if (app->active == tab) sync_window_title(app);
    if (app->panel_mode == PANEL_HISTORY) render_panel(app);
    if (app->active == tab && app->panel_mode == PANEL_OUTLINE &&
        gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer)))
        request_outline(app);
    schedule_save(app);
    menu_refresh(app);
}

static void push_closed(App *app, const char *url, const char *title) {
    if (url == NULL || url[0] == '\0') return;
    ClosedTab *c = g_new0(ClosedTab, 1);
    c->url = g_strdup(url);
    c->title = g_strdup(title ? title : "");
    g_ptr_array_add(app->closed, c);
    if (app->closed->len > 20) {
        ClosedTab *old = g_ptr_array_index(app->closed, 0);
        g_free(old->url);
        g_free(old->title);
        g_free(old);
        g_ptr_array_remove_index(app->closed, 0);
    }
}

static void prune_empty_groups(Space *space) {
    for (gint gi = (gint)space->groups->len - 1; gi >= 0; gi--) {
        Group *g = g_ptr_array_index(space->groups, (guint)gi);
        gboolean used = FALSE;
        for (guint i = 0; i < space->tabs->len; i++) {
            Tab *t = g_ptr_array_index(space->tabs, i);
            if (t->group == g->id) {
                used = TRUE;
                break;
            }
        }
        if (!used) {
            if (g->header && gtk_widget_get_parent(g->header) == GTK_WIDGET(space->app->list))
                gtk_list_box_remove(space->app->list, g->header);
            g_free(g->name);
            g_ptr_array_remove_index(space->groups, (guint)gi);
            g_free(g);
        }
    }
}

static void tab_clear_net_error(Tab *tab) {
    if (tab == NULL) return;
    if (tab->error_retry_source != 0) {
        g_source_remove(tab->error_retry_source);
        tab->error_retry_source = 0;
    }
    g_clear_pointer(&tab->error_uri, g_free);
    tab->error_kind = NET_ERROR_NONE;
    tab->error_retries = 0;
    tab->error_showing = FALSE;
    tab->error_page_started = FALSE;
    tab->error_pending_failure = FALSE;
    tab->net_token++;
}

static void tab_free_memory_state(Tab *tab) {
    if (tab == NULL) return;
    if (tab->peek_source) {
        g_source_remove(tab->peek_source);
        tab->peek_source = 0;
    }
    if (tab->icon_close_timeout) {
        g_source_remove(tab->icon_close_timeout);
        tab->icon_close_timeout = 0;
    }
    if (tab->peek_pop != NULL && gtk_widget_get_parent(tab->peek_pop) != NULL)
        gtk_widget_unparent(tab->peek_pop);
    tab->peek_pop = NULL;
    g_free(tab->sleep_url);
    tab->sleep_url = NULL;
    if (tab->sleep_back) g_ptr_array_unref(tab->sleep_back);
    if (tab->sleep_forward) g_ptr_array_unref(tab->sleep_forward);
    tab->sleep_back = NULL;
    tab->sleep_forward = NULL;
    if (tab->restore_urls) g_ptr_array_unref(tab->restore_urls);
    tab->restore_urls = NULL;
    g_free(tab->restore_current);
    tab->restore_current = NULL;
}

static void close_tab(App *app, Tab *tab) {
    guint index = 0;
    Space *space = tab->space;
    if (!g_ptr_array_find(space->tabs, tab, &index)) return;
    ai_forget_tab(app, tab);

    if (privacy_push_closed_tab(tab->is_private, tab_url(tab))) push_closed(app, tab_url(tab), tab->name);
    Tab *replacement = NULL;
    if (tab->split_id != 0) split_on_tab_closed(app, tab, &replacement);
    if (app->pip_tab == tab) pip_close(app, FALSE);

    auth_prompts_close_for_tab(app, tab);
    tab_clear_net_error(tab);
    tab_free_memory_state(tab);
    if (app->tabstates != NULL && tab->state_id) tabstate_remove(app->tabstates, (int)tab->state_id);
    GtkWidget *view = tab->view;
    GtkWidget *row = tab->row;
    if (view != NULL) {
        WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(view));
        g_signal_handlers_disconnect_by_data(fc, tab);
        WebKitWebInspector *inspector = tab_inspector(tab);
        if (inspector != NULL) g_signal_handlers_disconnect_by_data(inspector, tab);
        g_signal_handlers_disconnect_by_data(view, tab);
    }
    g_signal_handlers_disconnect_by_data(row, tab);
    g_signal_handlers_disconnect_by_data(tab->title, tab);
    g_signal_handlers_disconnect_by_data(tab->favicon, tab);
    if (app->active == tab) app->active = NULL;
    if (space->active == tab) space->active = NULL;
    g_ptr_array_remove(space->tabs, tab);
    rebuild_media_panel(app);
    if (view != NULL) {
        GtkWidget *view_parent = gtk_widget_get_parent(view);
        if (view_parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view);
        else if (view_parent != NULL) gtk_widget_unparent(view);
    }
    if (tab->pane != NULL) tab_clear_pane(tab);
    if (gtk_widget_get_parent(row) == GTK_WIDGET(app->list)) gtk_list_box_remove(app->list, row);
    prune_empty_groups(space);
    g_free(tab->name);
    g_free(tab->pending_uri);
    g_free(tab->last_prompt);
    g_free(tab->private_hides_host);
    if (tab->private_hides != NULL) g_ptr_array_unref(tab->private_hides);
    if (tab->network_session != NULL) g_object_unref(tab->network_session);
    g_free(tab->adblock_host);
    g_free(tab->translate_target);
    g_free(tab->media_title);
    g_free(tab->pip_host);
    g_free(tab->doc_path);
    g_free(tab->doc_uri);
    g_free(tab);
    if (view != NULL) g_object_unref(view);
    g_object_unref(row);

    if (space == app->active_space) rebuild_sidebar(app);
    if (space->tabs->len == 0) {
        app_open_tab_in(app, space, NULL, FALSE, NULL);
        activate_tab(app, space->active);
        return;
    }
    if (space == app->active_space && space->active == NULL) {
        if (replacement && g_ptr_array_find(space->tabs, replacement, NULL)) {
            activate_tab(app, replacement);
        } else {
            Tab *next = g_ptr_array_index(space->tabs, index < space->tabs->len ? index : space->tabs->len - 1);
            activate_tab(app, next);
        }
    } else if (space == app->active_space && replacement != NULL && replacement == app->active &&
               replacement->split_id == 0) {
        activate_tab(app, replacement);
    }
    schedule_save(app);
}

static void on_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Tab *tab = data;
    close_tab(tab->app, tab);
}

static void on_row_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list;
    App *app = data;
    Group *group = g_object_get_data(G_OBJECT(row), "group");
    if (group != NULL) {
        group->collapsed = !group->collapsed;
        if (group->arrow) gtk_label_set_text(GTK_LABEL(group->arrow), group->collapsed ? "\xe2\x96\xb8" : "\xe2\x96\xbe");
        rebuild_sidebar(app);
        schedule_save(app);
        return;
    }
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (GTK_WIDGET(tab->row) == GTK_WIDGET(row)) {
                activate_tab(app, tab);
                return;
            }
        }
    }
}

static gboolean on_newtab_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    app_open_tab(app, NULL);
    return TRUE;
}

static gboolean on_new_private_tab_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    open_private_tab(app, app->active_space, NULL, NULL);
    return TRUE;
}

static void reopen_closed_tab(App *app) {
    if (app->closed->len == 0) return;
    ClosedTab *last = g_ptr_array_index(app->closed, app->closed->len - 1);
    char *url = g_strdup(last->url);
    char *title = g_strdup(last->title);
    g_free(last->url);
    g_free(last->title);
    g_free(last);
    g_ptr_array_remove_index(app->closed, app->closed->len - 1);
    Tab *tab = app_open_tab_in(app, app->active_space, url, FALSE, title);
    activate_tab(app, tab);
    g_free(url);
    g_free(title);
}

static GtkWidget *on_view_create(WebKitWebView *view, WebKitNavigationAction *action, gpointer data) {
    (void)view;
    Tab *tab = data;
    App *app = tab->app;
    // Popups opened by a script (not by clicking a link) are stopped while
    // the blocker is on; the bar over the page says so and can open them.
    if (app->settings->block_popups &&
        webkit_navigation_action_get_navigation_type(action) != WEBKIT_NAVIGATION_TYPE_LINK_CLICKED) {
        WebKitURIRequest *request = webkit_navigation_action_get_request(action);
        const char *uri = request ? webkit_uri_request_get_uri(request) : NULL;
        if (uri != NULL && uri[0] != '\0') g_ptr_array_add(app->blocked_popups, g_strdup(uri));
        show_blocked_popup_bar(app);
        return NULL;
    }
    Space *space = tab->space;
    // A page opened from a private tab (target=_blank) stays private and
    // shares the tab's ephemeral session; nothing lands in the regular list.
    if (tab->is_private) {
        Tab *newtab = open_private_tab(app, space, NULL, tab->network_session);
        return newtab->view;
    }
    Tab *newtab = app_open_tab_in(app, space, NULL, FALSE, NULL);
    activate_tab(app, newtab);
    return newtab->view;
}

// A main-frame navigation is where the per-site exception is looked at: the
// tab's filter is attached or taken off before the page's own requests go.
static gboolean on_view_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision,
                                      WebKitPolicyDecisionType type, gpointer data) {
    (void)view;
    Tab *tab = data;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        WebKitNavigationAction *action = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        WebKitURIRequest *request = action ? webkit_navigation_action_get_request(action) : NULL;
        const char *uri = request ? webkit_uri_request_get_uri(request) : NULL;
        if (uri != NULL) {
            adblock_tab_apply(tab, uri);
            // Our own generated document page loading in about:blank; let
            // WebKit finish it without treating it as a user navigation.
            if (tab->doc_internal_load) return FALSE;
            if (doc_handle_navigation(tab, decision, uri)) return TRUE;
            doc_reset(tab);
        }
    }
    return FALSE;
}

// A popover menu over a row: Pin/Unpin and Close for a tab, Unpin for a pin.
static void on_menu_closed(GtkPopover *popover, gpointer data) {
    (void)data;
    gtk_widget_unparent(GTK_WIDGET(popover));
}

static void popdown_from(GtkWidget *widget) {
    GtkWidget *pop = gtk_widget_get_ancestor(widget, GTK_TYPE_POPOVER);
    if (pop) gtk_popover_popdown(GTK_POPOVER(pop));
}

static void on_tab_menu_pin(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    if (!privacy_allow_pin(tab->is_private)) return;
    const char *url = tab_url(tab);
    if (url == NULL) return;
    if (pin_contains(tab->app, url)) pin_remove(tab->app, url);
    else pin_add(tab->app, url, tab->name);
}

static void on_tab_menu_close(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    close_tab(tab->app, tab);
}

// Duplicate keeps the privacy of the tab it came from: a private tab's copy
// is private too and shares its ephemeral session.
static void duplicate_tab(App *app, Tab *tab) {
    if (app == NULL || tab == NULL) return;
    const char *url = tab_url(tab);
    if (url == NULL) return;
    if (tab->is_private) open_private_tab(app, tab->space, url, tab->network_session);
    else app_open_tab(app, url);
}

static void on_tab_menu_duplicate(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    duplicate_tab(tab->app, tab);
}

static void on_tab_menu_duplicate_private(GtkButton *button, gpointer data) {
    Tab *tab = data;
    App *app = tab->app;
    popdown_from(GTK_WIDGET(button));
    const char *url = tab_url(tab);
    if (url == NULL) return;
    open_private_tab(app, tab->space, url, tab->is_private ? tab->network_session : NULL);
}

static void on_tab_menu_mute(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    if (tab->view == NULL) return;
    gboolean muted = webkit_web_view_get_is_muted(WEBKIT_WEB_VIEW(tab->view));
    webkit_web_view_set_is_muted(WEBKIT_WEB_VIEW(tab->view), !muted);
}

static void on_tab_menu_keep_awake(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    App *app = tab->app;
    gboolean kept = tab_kept_awake(app, tab);
    tab->keep_awake = !kept;
    Pin *pin = pin_find(app, tab_url(tab));
    if (pin != NULL) pin->keep_awake = !kept;
    if (app->tabstates != NULL && tab->state_id)
        tabstate_set_keep_awake(app->tabstates, (int)tab->state_id, tab->keep_awake);
    if (tab->keep_awake && tab->sleeping) tab_wake(app, tab);
    tab_update_tooltip(tab);
    schedule_save(app);
    if (tab->keep_awake) tab_sleep_sweep(app);
}

typedef struct {
    Tab *tab;
    int group;
} TabGroupMove;

static void free_closure_ctx(gpointer data, GClosure *closure) {
    (void)closure;
    g_free(data);
}

static void on_tab_menu_move_group(GtkButton *button, gpointer data) {
    (void)button;
    TabGroupMove *ctx = data;
    Tab *tab = ctx->tab;
    App *app = tab->app;
    popdown_from(GTK_WIDGET(button));
    gboolean found = FALSE;
    for (guint i = 0; i < tab->space->groups->len; i++) {
        Group *g = g_ptr_array_index(tab->space->groups, i);
        if (g->id == ctx->group) {
            found = TRUE;
            break;
        }
    }
    if (found) {
        tab->group = ctx->group;
        prune_empty_groups(tab->space);
        rebuild_sidebar(app);
        schedule_save(app);
    }
}

static void on_row_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    Tab *tab = data;
    App *app = tab->app;
    const char *url = tab_url(tab);
    gboolean pinned = url && pin_contains(app, url);
    gboolean muted = tab->view != NULL && webkit_web_view_get_is_muted(WEBKIT_WEB_VIEW(tab->view));

    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    GtkWidget *pin_btn = NULL;
    if (privacy_allow_pin(tab->is_private)) {
        pin_btn = gtk_button_new_with_label(pinned ? "Unpin Tab" : "Pin Tab");
        gtk_widget_set_focusable(pin_btn, TRUE);
        g_signal_connect(pin_btn, "clicked", G_CALLBACK(on_tab_menu_pin), tab);
    }
    GtkWidget *keep_btn = NULL;
    if (!tab->is_private) {
        keep_btn = gtk_button_new_with_label(tab_kept_awake(app, tab) ? "Allow Sleep" : "Keep Awake");
        gtk_widget_set_focusable(keep_btn, TRUE);
        g_signal_connect(keep_btn, "clicked", G_CALLBACK(on_tab_menu_keep_awake), tab);
    }
    GtkWidget *dup_btn = gtk_button_new_with_label("Duplicate Tab");
    gtk_widget_set_focusable(dup_btn, TRUE);
    g_signal_connect(dup_btn, "clicked", G_CALLBACK(on_tab_menu_duplicate), tab);
    GtkWidget *dup_priv_btn = gtk_button_new_with_label("Duplicate in Private Tab");
    gtk_widget_set_focusable(dup_priv_btn, TRUE);
    g_signal_connect(dup_priv_btn, "clicked", G_CALLBACK(on_tab_menu_duplicate_private), tab);
    GtkWidget *split_btn = NULL;
    GtkWidget *sep_btn = NULL;
    if (tab->split_id != 0) {
        split_btn = gtk_button_new_with_label("Remove from Split View");
        gtk_widget_set_focusable(split_btn, TRUE);
        g_signal_connect(split_btn, "clicked", G_CALLBACK(on_tab_menu_remove_split), tab);
        sep_btn = gtk_button_new_with_label("Separate Split Tabs");
        gtk_widget_set_focusable(sep_btn, TRUE);
        g_signal_connect(sep_btn, "clicked", G_CALLBACK(on_tab_menu_separate_split), tab);
    } else {
        split_btn = gtk_button_new_with_label("Open in Split View");
        gtk_widget_set_focusable(split_btn, TRUE);
        g_signal_connect(split_btn, "clicked", G_CALLBACK(on_tab_menu_split), tab);
    }
    GtkWidget *mute_btn = gtk_button_new_with_label(muted ? "Unmute Tab" : "Mute Tab");
    gtk_widget_set_focusable(mute_btn, TRUE);
    g_signal_connect(mute_btn, "clicked", G_CALLBACK(on_tab_menu_mute), tab);
    GtkWidget *close_btn = gtk_button_new_with_label("Close Tab");
    gtk_widget_set_focusable(close_btn, TRUE);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_tab_menu_close), tab);
    if (pin_btn != NULL) gtk_box_append(GTK_BOX(box), pin_btn);
    if (keep_btn != NULL) gtk_box_append(GTK_BOX(box), keep_btn);
    gtk_box_append(GTK_BOX(box), dup_btn);
    gtk_box_append(GTK_BOX(box), dup_priv_btn);
    gtk_box_append(GTK_BOX(box), split_btn);
    if (sep_btn != NULL) gtk_box_append(GTK_BOX(box), sep_btn);
    if (privacy_allow_group(tab->is_private)) {
        if (tab->space->groups->len > 0) {
            GtkWidget *glabel = gtk_label_new("Move to Group");
            gtk_widget_add_css_class(glabel, "popover-label");
            gtk_label_set_xalign(GTK_LABEL(glabel), 0.0f);
            gtk_box_append(GTK_BOX(box), glabel);
            for (guint i = 0; i < tab->space->groups->len; i++) {
                Group *g = g_ptr_array_index(tab->space->groups, i);
                char *label = tab->group == g->id ? g_strdup_printf("\xe2\x9c\x93 %s", g->name)
                                                   : g_strdup(g->name);
                GtkWidget *gbtn = gtk_button_new_with_label(label);
                g_free(label);
                gtk_widget_set_focusable(gbtn, TRUE);
                TabGroupMove *ctx = g_new0(TabGroupMove, 1);
                ctx->tab = tab;
                ctx->group = g->id;
                g_signal_connect_data(gbtn, "clicked", G_CALLBACK(on_tab_menu_move_group), ctx,
                                      free_closure_ctx, 0);
                gtk_box_append(GTK_BOX(box), gbtn);
            }
        }
        GtkWidget *group_btn = gtk_button_new_with_label("New Group\xe2\x80\xa6");
        gtk_widget_set_focusable(group_btn, TRUE);
        g_signal_connect(group_btn, "clicked", G_CALLBACK(on_tab_menu_new_group), tab);
        gtk_box_append(GTK_BOX(box), group_btn);
        if (tab->group) {
            GtkWidget *leave_btn = gtk_button_new_with_label("Remove from Group");
            gtk_widget_set_focusable(leave_btn, TRUE);
            g_signal_connect(leave_btn, "clicked", G_CALLBACK(on_tab_menu_leave_group), tab);
            gtk_box_append(GTK_BOX(box), leave_btn);
        }
    }
    gtk_box_append(GTK_BOX(box), mute_btn);
    gtk_box_append(GTK_BOX(box), close_btn);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, tab->row);
    gtk_popover_popup(GTK_POPOVER(pop));
}

// The column menu: a right-click on the sidebar where no tab, pin, group or
// space chip answers it, as in the Mac app's ColumnMenu. Those keep their
// own menus; the empty column, buttons and gaps get New Tab, Reopen Closed
// Tab, Paste and Go (for a URL on the clipboard), Hide Sidebar and Sidebar
// Settings….
static char *column_paste_url(const char *raw) {
    if (raw == NULL) return NULL;
    char *text = g_strstrip(g_strdup(raw));
    char *url = NULL;
    if (text[0] != '\0' && strlen(text) < 4096 && strpbrk(text, " \t\r\n") == NULL) {
        char *candidate = NULL;
        if (g_str_has_prefix(text, "http://") || g_str_has_prefix(text, "https://")) {
            candidate = g_strdup(text);
        } else if (strchr(text, '.') != NULL && text[0] != '.' &&
                   text[strlen(text) - 1] != '.') {
            candidate = g_strdup_printf("https://%s", text);
        }
        if (candidate != NULL) {
            GUri *uri = g_uri_parse(candidate, G_URI_FLAGS_NONE, NULL);
            if (uri != NULL) {
                const char *host = g_uri_get_host(uri);
                if (host != NULL && host[0] != '\0' && strchr(host, '.') != NULL)
                    url = g_strdup(candidate);
                g_uri_unref(uri);
            }
            g_free(candidate);
        }
    }
    g_free(text);
    return url;
}

static void on_column_menu_new_tab(GtkButton *button, gpointer data) {
    popdown_from(GTK_WIDGET(button));
    app_open_tab(data, NULL);
}

static void on_column_menu_reopen(GtkButton *button, gpointer data) {
    popdown_from(GTK_WIDGET(button));
    reopen_closed_tab(data);
}

static void on_column_menu_paste(GtkButton *button, gpointer data) {
    (void)data;
    char *url = g_object_get_data(G_OBJECT(button), "column-paste-url");
    popdown_from(GTK_WIDGET(button));
    App *app = g_object_get_data(G_OBJECT(button), "column-app");
    if (url != NULL && app != NULL) app_open_tab(app, url);
}

static void on_column_menu_hide(GtkButton *button, gpointer data) {
    popdown_from(GTK_WIDGET(button));
    menu_perform(data, "hide-sidebar", NULL);
}

static void on_column_menu_settings(GtkButton *button, gpointer data) {
    popdown_from(GTK_WIDGET(button));
    open_settings_on(data, "tabs");
}

static GtkWidget *column_menu_button(const char *label, App *app, GCallback cb) {
    GtkWidget *button = gtk_button_new_with_label(label);
    gtk_widget_set_focusable(button, TRUE);
    g_signal_connect(button, "clicked", cb, app);
    return button;
}

static void column_menu_show(App *app, double x, double y, char *paste_url) {
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    gtk_box_append(GTK_BOX(box), column_menu_button("New Tab", app,
                                                     G_CALLBACK(on_column_menu_new_tab)));
    GtkWidget *reopen = column_menu_button("Reopen Closed Tab", app,
                                            G_CALLBACK(on_column_menu_reopen));
    gtk_widget_set_sensitive(reopen, app->closed != NULL && app->closed->len > 0);
    gtk_box_append(GTK_BOX(box), reopen);
    if (paste_url != NULL) {
        gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
        GtkWidget *paste = column_menu_button("Paste and Go", app,
                                               G_CALLBACK(on_column_menu_paste));
        g_object_set_data_full(G_OBJECT(paste), "column-paste-url", paste_url, g_free);
        g_object_set_data(G_OBJECT(paste), "column-app", app);
        paste_url = NULL;
        gtk_box_append(GTK_BOX(box), paste);
    }
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), column_menu_button("Hide Sidebar", app,
                                                     G_CALLBACK(on_column_menu_hide)));
    gtk_box_append(GTK_BOX(box), column_menu_button("Sidebar Settings\xe2\x80\xa6", app,
                                                     G_CALLBACK(on_column_menu_settings)));
    g_free(paste_url);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, app->sidebar);
    GdkRectangle at = {(int)x, (int)y, 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &at);
    gtk_popover_popup(GTK_POPOVER(pop));
}

typedef struct {
    App *app;
    double x;
    double y;
} ColumnMenuClick;

static void column_menu_clipboard_text(GObject *source, GAsyncResult *result, gpointer data) {
    ColumnMenuClick *click = data;
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, NULL);
    char *url = column_paste_url(text);
    g_free(text);
    column_menu_show(click->app, click->x, click->y, url);
    g_free(click);
}

static gboolean sidebar_child_has_own_menu(App *app, double x, double y) {
    GtkWidget *hit = gtk_widget_pick(app->sidebar, (int)x, (int)y, GTK_PICK_DEFAULT);
    for (GtkWidget *w = hit; w != NULL && w != app->sidebar; w = gtk_widget_get_parent(w)) {
        if (gtk_widget_has_css_class(w, "tab-row") ||
            gtk_widget_has_css_class(w, "pin") ||
            gtk_widget_has_css_class(w, "pin-folder") ||
            gtk_widget_has_css_class(w, "tab-group") ||
            gtk_widget_has_css_class(w, "space-chip"))
            return TRUE;
    }
    return FALSE;
}

static void on_sidebar_right_click(GtkGestureClick *gesture, int n_press, double x, double y,
                                   gpointer data) {
    (void)gesture;
    (void)n_press;
    App *app = data;
    if (sidebar_child_has_own_menu(app, x, y)) return;
    ColumnMenuClick *click = g_new0(ColumnMenuClick, 1);
    click->app = app;
    click->x = x;
    click->y = y;
    GdkClipboard *clipboard = gtk_widget_get_clipboard(app->sidebar);
    if (clipboard != NULL) {
        gdk_clipboard_read_text_async(clipboard, NULL, column_menu_clipboard_text, click);
    } else {
        column_menu_show(app, x, y, NULL);
        g_free(click);
    }
}

// The page scripts every tab carries: the login-form watcher and the link
// peek, whose modifier comes from Settings › Keyboard & Mouse. Added again
// when the peek choice changes.
static char *build_peek_script(App *app) {
    if (app->peek_js == NULL || app->shortcuts == NULL) return NULL;
    const char *modifier = shortcuts_peek_modifier_name(shortcuts_peek_modifier(app->shortcuts));
    return g_strdup_printf("window.__searchPeekModifier = \"%s\";\n%s", modifier, app->peek_js);
}

// Watches <audio>/<video> elements in the page and reports what is playing
// (or loaded) to the sidebar's "What's playing" panel. Kept as an inline
// string so it needs no extra resource file.
static const char *MEDIA_JS =
    "(function(){\n"
    "  if (window.__searchMediaInit) return;\n"
    "  window.__searchMediaInit = true;\n"
    "  function send(o){ try { if (window.webkit && window.webkit.messageHandlers &&\n"
    "      window.webkit.messageHandlers.searchmedia) window.webkit.messageHandlers.searchmedia.postMessage(o); } catch(e){} }\n"
    "  var last = '';\n"
    "  function tick(){\n"
    "    try {\n"
    "      var els = document.querySelectorAll('audio,video');\n"
    "      var chosen = null, playing = false;\n"
    "      for (var i = 0; i < els.length; i++) {\n"
    "        var m = els[i];\n"
    "        if (!m.__searchMediaHooked) {\n"
    "          m.__searchMediaHooked = true;\n"
    "          ['play','pause','ended','volumechange','loadedmetadata','emptied'].forEach(function(ev){\n"
    "            m.addEventListener(ev, function(){ setTimeout(tick, 0); }, true);\n"
    "          });\n"
    "        }\n"
    "        var has = !!(m.currentSrc || m.src);\n"
    "        if (has && !m.paused && !m.ended) { chosen = m; playing = true; break; }\n"
    "        if (has && !chosen) chosen = m;\n"
    "      }\n"
    "      var o;\n"
    "      if (!chosen) {\n"
    "        o = {active:false, playing:false, muted:false, title:'', src:''};\n"
    "      } else {\n"
    "        var title = chosen.getAttribute('title') || '';\n"
    "        var md = navigator.mediaSession && navigator.mediaSession.metadata;\n"
    "        if (md && md.title) title = md.title + (md.artist ? ' \\u2014 ' + md.artist : '');\n"
    "        if (!title) title = document.title || location.hostname || 'Media';\n"
    "        o = {active:true, playing:playing, muted:!!chosen.muted,\n"
    "             title:title, src:chosen.currentSrc || chosen.src || ''};\n"
    "      }\n"
    "      var s = JSON.stringify(o);\n"
    "      if (s !== last) { last = s; send(o); }\n"
    "    } catch(e) {}\n"
    "  }\n"
    "  setInterval(tick, 1000);\n"
    "  document.addEventListener('DOMContentLoaded', tick);\n"
    "  window.addEventListener('load', tick);\n"
    "  setTimeout(tick, 250);\n"
    "})();\n";

// Reports whether a page holds pointer lock (element.requestPointerLock) so
// Esc can go to the page first and release the pointer before Search uses it.
static const char *POINTER_LOCK_JS =
    "(function(){\n"
    "  function send(){ try { if (window.webkit && window.webkit.messageHandlers &&\n"
    "      window.webkit.messageHandlers.searchpointerlock) window.webkit.messageHandlers.searchpointerlock.postMessage(\n"
    "      document.pointerLockElement ? 'on' : 'off'); } catch(e){} }\n"
    "  document.addEventListener('pointerlockchange', send, true);\n"
    "  document.addEventListener('pointerlockerror', send, true);\n"
    "  window.addEventListener('pagehide', function(){ try { if (window.webkit && window.webkit.messageHandlers &&\n"
    "      window.webkit.messageHandlers.searchpointerlock) window.webkit.messageHandlers.searchpointerlock.postMessage('off'); } catch(e){} });\n"
    "  send();\n"
    "})();\n";

static void install_content_scripts(App *app, Tab *tab) {
    if (tab == NULL || tab->view == NULL) return;
    WebKitUserContentManager *manager =
        webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(tab->view));
    webkit_user_content_manager_remove_all_scripts(manager);
    // Media watcher for the "What's playing" widget.
    WebKitUserScript *media_script =
        webkit_user_script_new(MEDIA_JS, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                               WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
    webkit_user_content_manager_add_script(manager, media_script);
    webkit_user_script_unref(media_script);
    if (app->pip_js != NULL) {
        WebKitUserScript *pip_script =
            webkit_user_script_new(app->pip_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, pip_script);
        webkit_user_script_unref(pip_script);
    }
    WebKitUserScript *pointer_script =
        webkit_user_script_new(POINTER_LOCK_JS, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                               WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
    webkit_user_content_manager_add_script(manager, pointer_script);
    webkit_user_script_unref(pointer_script);
    if (app->login_js != NULL && privacy_offer_passwords(tab->is_private)) {
        WebKitUserScript *login_script =
            webkit_user_script_new(app->login_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, login_script);
        webkit_user_script_unref(login_script);
    }
    if (app->autofill_js != NULL && privacy_offer_autofill(tab->is_private)) {
        WebKitUserScript *autofill_script =
            webkit_user_script_new(app->autofill_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, autofill_script);
        webkit_user_script_unref(autofill_script);
    }
    char *peek = build_peek_script(app);
    if (peek != NULL) {
        WebKitUserScript *peek_script =
            webkit_user_script_new(peek, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, peek_script);
        webkit_user_script_unref(peek_script);
        g_free(peek);
    }
    if (app->scroll_js != NULL) {
        WebKitUserScript *scroll_script =
            webkit_user_script_new(app->scroll_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, scroll_script);
        webkit_user_script_unref(scroll_script);
    }
    if (app->autoscroll_js != NULL) {
        WebKitUserScript *auto_script =
            webkit_user_script_new(app->autoscroll_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, auto_script);
        webkit_user_script_unref(auto_script);
    }
    if (app->find_js != NULL) {
        WebKitUserScript *find_script =
            webkit_user_script_new(app->find_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL);
        webkit_user_content_manager_add_script(manager, find_script);
        webkit_user_script_unref(find_script);
    }
    if (app->translate_js != NULL) {
        // Isolated script world, so page scripts cannot see or replace our
        // translation helpers while the DOM edits still land in the page.
        WebKitUserScript *translate_script =
            webkit_user_script_new_for_world(app->translate_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                             WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, TRANSLATE_WORLD,
                                             NULL, NULL);
        webkit_user_content_manager_add_script(manager, translate_script);
        webkit_user_script_unref(translate_script);
    }
    // Chrome-style extensions: each content script becomes a WebKitUserScript
    // restricted by its match-pattern allow list. This is the port's own
    // lightweight loader, not WebKit's WebExtension engine (see extensions.h).
    if (app->extensions != NULL) {
        for (guint e = 0; e < extensions_store_count(app->extensions); e++) {
            Extension *ext = extensions_store_at(app->extensions, e);
            if (ext == NULL || !ext->enabled) continue;
            for (guint c = 0; c < ext->content_scripts->len; c++) {
                ExtContentScript *entry = g_ptr_array_index(ext->content_scripts, c);
                GError *ext_error = NULL;
                char *source = extension_content_script_source(ext, entry, &ext_error);
                if (source == NULL) {
                    if (ext_error != NULL) {
                        g_warning("search: extension %s content script failed: %s", ext->name,
                                  ext_error->message);
                        g_error_free(ext_error);
                    }
                    continue;
                }
                char **allow = extension_content_script_allow_list(entry);
                WebKitUserContentInjectedFrames frames = entry->all_frames
                    ? WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES : WEBKIT_USER_CONTENT_INJECT_TOP_FRAME;
                WebKitUserScriptInjectionTime when =
                    g_strcmp0(entry->run_at, "document_start") == 0
                        ? WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START
                        : WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END;
                WebKitUserScript *script = webkit_user_script_new(
                    source, frames, when, (const char *const *)allow, NULL);
                webkit_user_content_manager_add_script(manager, script);
                webkit_user_script_unref(script);
                g_strfreev(allow);
                g_free(source);
            }
        }
    }
}

static void apply_peek_modifier(App *app) {
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            install_content_scripts(app, g_ptr_array_index(space->tabs, j));
        }
    }
}

static Tab *app_open_tab_in(App *app, Space *space, const char *uri, gboolean lazy, const char *title) {
    return app_open_tab_ex(app, space, uri, lazy, title, FALSE, FALSE, NULL);
}

// A download asked for in a private tab is dropped: nothing is written to
// the download folder and nothing appears in the downloads list.
static void on_private_download_started(WebKitNetworkSession *session, WebKitDownload *download, gpointer data) {
    (void)session;
    (void)data;
    if (!privacy_accept_download(TRUE)) webkit_download_cancel(download);
}

static void on_inspector_closed(WebKitWebInspector *inspector, gpointer data) {
    (void)inspector;
    Tab *tab = data;
    if (tab != NULL) tab->inspector_open = FALSE;
}

static gboolean on_inspector_shown(WebKitWebInspector *inspector, gpointer data) {
    (void)inspector;
    Tab *tab = data;
    if (tab != NULL) tab->inspector_open = TRUE;
    return FALSE; // let WebKit's own default show the inspector window/view
}

static WebKitWebInspector *tab_inspector(Tab *tab) {
    if (tab == NULL || tab->view == NULL) return NULL;
    return webkit_web_view_get_inspector(WEBKIT_WEB_VIEW(tab->view));
}

static void tab_show_inspector(Tab *tab) {
    if (tab == NULL || tab->app == NULL || !tab->app->settings->web_inspector) return;
    WebKitWebInspector *inspector = tab_inspector(tab);
    if (inspector == NULL) return;
    webkit_web_inspector_show(inspector);
    tab->inspector_open = TRUE;
}

// Settings › Developer › Web Inspector: WebKit's developer extras on every
// page, which is what gives every right-click menu its Inspect Element. Off
// takes the menu entry away and puts away any inspector already open.
static void apply_developer_extras(App *app) {
    if (app == NULL) return;
    gboolean on = app->settings->web_inspector;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->view == NULL) continue;
            WebKitSettings *settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(tab->view));
            webkit_settings_set_enable_developer_extras(settings, on);
            if (!on && tab->inspector_open) {
                WebKitWebInspector *inspector = tab_inspector(tab);
                if (inspector != NULL) webkit_web_inspector_close(inspector);
                tab->inspector_open = FALSE;
            }
        }
    }
    menu_refresh(app);
}

// Creates the WebKit view for a tab and wires every signal that belongs to
// it. Used for new tabs and again when a sleeping tab wakes up.
static void tab_setup_view(App *app, Tab *tab, gboolean is_private, WebKitNetworkSession *shared_session) {
    // The page, in the stack under the field. A private tab gets its own
    // ephemeral network session: no cookies, cache or storage it keeps.
    if (is_private) {
        WebKitNetworkSession *session = shared_session != NULL
                                            ? g_object_ref(shared_session)
                                            : webkit_network_session_new_ephemeral();
        // No persistent credentials, tracking protection on; a link opened
        // from this tab shares the session so its sign-ins come along.
        webkit_network_session_set_persistent_credential_storage_enabled(session, FALSE);
        webkit_network_session_set_itp_enabled(session, TRUE);
        if (g_object_get_data(G_OBJECT(session), "search-private-download") == NULL) {
            g_object_set_data(G_OBJECT(session), "search-private-download", GINT_TO_POINTER(1));
            g_signal_connect(session, "download-started", G_CALLBACK(on_private_download_started), NULL);
        }
        tab->network_session = session; // owned by the tab
        tab->view = GTK_WIDGET(g_object_new(WEBKIT_TYPE_WEB_VIEW, "network-session", session, NULL));
    } else {
        tab->view = webkit_web_view_new();
    }
    g_object_ref_sink(tab->view); // the tab owns one reference; parents hold their own
    WebKitSettings *settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(tab->view));
    webkit_settings_set_enable_developer_extras(settings, app->settings->web_inspector);
    WebKitWebInspector *inspector = webkit_web_view_get_inspector(WEBKIT_WEB_VIEW(tab->view));
    if (inspector != NULL) {
        g_signal_connect(inspector, "closed", G_CALLBACK(on_inspector_closed), tab);
        g_signal_connect(inspector, "bring-to-front", G_CALLBACK(on_inspector_shown), tab);
        g_signal_connect(inspector, "open-window", G_CALLBACK(on_inspector_shown), tab);
    }
    g_object_set_data(G_OBJECT(tab->view), "tab", tab);
    char *stack_name = g_strdup_printf("tab-%u", ++app->tab_seq);
    gtk_stack_add_named(GTK_STACK(app->stack), tab->view, stack_name);
    g_free(stack_name);
    g_signal_connect(tab->view, "notify::title", G_CALLBACK(on_view_title), tab);
    g_signal_connect(tab->view, "notify::favicon", G_CALLBACK(on_view_favicon), tab);
    g_signal_connect(tab->view, "load-changed", G_CALLBACK(on_view_load_changed), tab);
    g_signal_connect(tab->view, "load-failed", G_CALLBACK(on_view_load_failed), tab);
    g_signal_connect(tab->view, "authenticate", G_CALLBACK(on_authenticate), tab);
    g_signal_connect(tab->view, "create", G_CALLBACK(on_view_create), tab);
    g_signal_connect(tab->view, "permission-request", G_CALLBACK(on_permission_request), tab);
    g_signal_connect(tab->view, "context-menu", G_CALLBACK(on_context_menu), tab);
    g_signal_connect(tab->view, "decide-policy", G_CALLBACK(on_view_decide_policy), tab);
    g_signal_connect(tab->view, "enter-fullscreen", G_CALLBACK(on_video_enter_fullscreen), tab);
    g_signal_connect(tab->view, "leave-fullscreen", G_CALLBACK(on_video_leave_fullscreen), tab);
    GtkEventController *focus = gtk_event_controller_focus_new();
    g_signal_connect(focus, "enter", G_CALLBACK(on_view_focus_enter), tab);
    gtk_widget_add_controller(tab->view, focus);
    WebKitFindController *find = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(tab->view));
    g_signal_connect(find, "counted-matches", G_CALLBACK(on_counted_matches), tab);
    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(tab->view));
    g_signal_connect(manager, "script-message-received::searchhide", G_CALLBACK(on_hide_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchhide", NULL);
    g_signal_connect(manager, "script-message-received::searchlogin", G_CALLBACK(on_login_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchlogin", NULL);
    g_signal_connect(manager, "script-message-received::searchautofill", G_CALLBACK(on_autofill_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchautofill", NULL);
    g_signal_connect(manager, "script-message-received::searchmedia", G_CALLBACK(on_media_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchmedia", NULL);
    g_signal_connect(manager, "script-message-received::searchpip", G_CALLBACK(on_pip_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchpip", NULL);
    g_signal_connect(manager, "script-message-received::searchscroll", G_CALLBACK(on_scroll_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchscroll", NULL);
    g_signal_connect(manager, "script-message-received::searchautoscroll",
                     G_CALLBACK(on_autoscroll_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchautoscroll", NULL);
    g_signal_connect(manager, "script-message-received::searchpointerlock",
                     G_CALLBACK(on_pointerlock_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchpointerlock", NULL);
    GtkEventController *wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    gtk_event_controller_set_propagation_phase(wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(wheel, "scroll", G_CALLBACK(on_view_wheel_scroll), tab);
    gtk_widget_add_controller(tab->view, wheel);
    g_signal_connect(manager, "script-message-received::searchdoc", G_CALLBACK(on_doc_message), tab);
    webkit_user_content_manager_register_script_message_handler(manager, "searchdoc", NULL);
    g_object_set_data(G_OBJECT(manager), "search-app", app);
    g_object_set_data(G_OBJECT(manager), "search-view", tab->view);
    g_signal_connect(manager, "script-message-received::searchext", G_CALLBACK(on_ext_message), NULL);
    webkit_user_content_manager_register_script_message_handler(manager, "searchext", NULL);
    install_content_scripts(app, tab);
}

static Tab *app_open_tab_ex(App *app, Space *space, const char *uri, gboolean lazy, const char *title,
                            gboolean is_private, gboolean background, WebKitNetworkSession *shared_session) {
    if (space == NULL) space = app->active_space;
    if (space == NULL) space = add_space_ui(app, "Personal", FALSE);

    Tab *tab = g_new0(Tab, 1);
    tab->app = app;
    tab->space = space;
    tab->zoom = 1.0;
    tab->name = g_strdup(title && title[0] ? title : privacy_blank_title(is_private));

    tab->is_private = is_private;
    tab_setup_view(app, tab, is_private, shared_session);
    apply_adblock_for_uri(app, tab, uri);

    // The row in the column: favicon, title, close.
    tab->row = gtk_list_box_row_new();
    g_object_ref_sink(tab->row);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(tab->row), TRUE);
    gtk_widget_add_css_class(tab->row, "tab-row");
    if (is_private) gtk_widget_add_css_class(tab->row, "private");
    gtk_widget_set_has_tooltip(tab->row, FALSE);
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    tab->line = line;

    tab->favicon = gtk_stack_new();
    gtk_widget_add_css_class(tab->favicon, "tab-favicon");
    gtk_widget_set_size_request(tab->favicon, 16, 16);
    gtk_widget_set_valign(tab->favicon, GTK_ALIGN_CENTER);
    tab->letter = gtk_label_new("");
    gtk_widget_add_css_class(tab->letter, "tab-letter");
    gtk_widget_set_halign(tab->letter, GTK_ALIGN_CENTER);
    tab->favicon_img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(tab->favicon_img), 16);
    gtk_stack_add_named(GTK_STACK(tab->favicon), tab->letter, "letter");
    gtk_stack_add_named(GTK_STACK(tab->favicon), tab->favicon_img, "icon");
    gtk_stack_set_visible_child_name(GTK_STACK(tab->favicon), "letter");

    tab->title = gtk_label_new(NULL);
    char *shown_title = tab_display_title(tab);
    gtk_label_set_text(GTK_LABEL(tab->title), shown_title);
    gtk_label_set_ellipsize(GTK_LABEL(tab->title), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(tab->title), 0.0f);
    gtk_widget_set_hexpand(tab->title, TRUE);
    gtk_widget_add_css_class(tab->title, "tab-title");
    GtkWidget *close = gtk_button_new_with_label("\xe2\x9c\x95"); // ✕
    gtk_widget_add_css_class(close, "tab-close");
    gtk_widget_set_focusable(close, TRUE);
    gtk_widget_set_tooltip_text(close, "Close tab");
    char *close_acc = g_strdup_printf("Close tab: %s", shown_title);
    widget_set_accessible_label(close, close_acc);
    g_free(close_acc);
    g_signal_connect(close, "clicked", G_CALLBACK(on_close_clicked), tab);
    tab->close_button = close;
    gtk_widget_add_css_class(line, "tab-line");
    GtkWidget *icon_close = gtk_button_new_with_label("\xe2\x9c\x95"); // ✕ over an icons-only tile
    gtk_widget_add_css_class(icon_close, "tab-icon-close");
    gtk_widget_set_focusable(icon_close, FALSE);
    gtk_widget_set_tooltip_text(icon_close, "Close tab");
    gtk_widget_set_halign(icon_close, GTK_ALIGN_START);
    gtk_widget_set_valign(icon_close, GTK_ALIGN_START);
    gtk_widget_set_opacity(icon_close, 0.0);
    gtk_widget_set_can_target(icon_close, FALSE);
    g_signal_connect(icon_close, "clicked", G_CALLBACK(on_close_clicked), tab);
    tab->icon_close_button = icon_close;
    gtk_box_append(GTK_BOX(line), tab->favicon);
    if (is_private) {
        // A visible mark on a tab that keeps nothing, besides its accent.
        tab->private_badge = gtk_label_new("\xe2\x8a\x98"); // ⊘
        gtk_widget_add_css_class(tab->private_badge, "tab-private-badge");
        gtk_widget_set_valign(tab->private_badge, GTK_ALIGN_CENTER);
        gtk_widget_set_tooltip_text(tab->private_badge, "Private tab — nothing is saved");
        gtk_box_append(GTK_BOX(line), tab->private_badge);
    }
    gtk_box_append(GTK_BOX(line), tab->title);
    tab->sleep_badge = gtk_label_new("zZ");
    gtk_widget_add_css_class(tab->sleep_badge, "tab-sleep-badge");
    gtk_widget_set_valign(tab->sleep_badge, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(tab->sleep_badge, "Sleeping tab — click to wake");
    gtk_widget_set_visible(tab->sleep_badge, FALSE);
    gtk_box_append(GTK_BOX(line), tab->sleep_badge);
    tab->unread_badge = gtk_label_new("");
    gtk_widget_add_css_class(tab->unread_badge, "tab-unread-badge");
    gtk_widget_set_valign(tab->unread_badge, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(tab->unread_badge, FALSE);
    gtk_box_append(GTK_BOX(line), tab->unread_badge);
    gtk_box_append(GTK_BOX(line), close);
    GtkWidget *row_overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(row_overlay), line);
    gtk_overlay_add_overlay(GTK_OVERLAY(row_overlay), icon_close);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(tab->row), row_overlay);
    {
        char *row_label = g_strdup_printf("Tab: %s", shown_title);
        widget_set_accessible_label(tab->row, row_label);
        g_free(row_label);
    }
    g_free(shown_title);

    GtkEventController *hover = gtk_event_controller_motion_new();
    gtk_event_controller_set_propagation_phase(hover, GTK_PHASE_CAPTURE);
    g_signal_connect(hover, "enter", G_CALLBACK(on_row_hover_enter), tab);
    g_signal_connect(hover, "leave", G_CALLBACK(on_row_hover_leave), tab);
    gtk_widget_add_controller(tab->row, hover);

    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_row_right_click), tab);
    gtk_widget_add_controller(tab->row, GTK_EVENT_CONTROLLER(rc));

    // Dragging a row reorders the tabs of its space.
    GtkDragSource *drag = gtk_drag_source_new();
    gtk_drag_source_set_actions(drag, GDK_ACTION_MOVE);
    g_signal_connect(drag, "prepare", G_CALLBACK(on_row_drag_prepare), tab);
    gtk_widget_add_controller(tab->row, GTK_EVENT_CONTROLLER(drag));
    GtkDropTarget *drop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
    g_signal_connect(drop, "drop", G_CALLBACK(on_row_drop), tab);
    gtk_widget_add_controller(tab->row, GTK_EVENT_CONTROLLER(drop));

    const char *letter = NULL;
    char *made_letter = letter_for(uri, tab->name);
    letter = made_letter;
    gtk_label_set_text(GTK_LABEL(tab->letter), letter);
    g_free(made_letter);

    g_ptr_array_add(space->tabs, tab);
    tab->state_id = (guint)(++app->tab_state_seq);
    if (app->tabstates == NULL) app->tabstates = tabstate_new();
    tabstate_add(app->tabstates, (int)tab->state_id, tab->name, tab->keep_awake,
                 g_get_monotonic_time());
    tab_update_tooltip(tab);
    adblock_tab_apply(tab, uri ? uri : NULL);
    if (uri && uri[0]) {
        if (lazy) {
            tab->pending_uri = g_strdup(uri);
            tab->space->active = tab->space->active ? tab->space->active : tab;
        } else {
            webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
        }
    } else {
        tab->newtab = TRUE;
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), "search://newtab");
    }
    if (!app->restoring && space == app->active_space) rebuild_sidebar(app);
    if (!app->restoring && space == app->active_space && !background) {
        activate_tab(app, tab);
    } else if (!app->restoring) {
        schedule_save(app);
    }
    return tab;
}

// ── tab memory, keep awake, unread badges and hover previews ───────────────

static Tab *find_tab_by_state(App *app, guint state_id) {
    if (app == NULL || state_id == 0) return NULL;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->state_id == state_id) return tab;
        }
    }
    return NULL;
}

static Pin *pin_find(App *app, const char *url) {
    if (app == NULL || url == NULL) return NULL;
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (g_strcmp0(pin->url, url) == 0) return pin;
    }
    return NULL;
}

static gboolean tab_kept_awake(App *app, Tab *tab) {
    if (tab == NULL) return FALSE;
    if (tab->keep_awake) return TRUE;
    if (app == NULL) return FALSE;
    const char *url = tab_url(tab);
    if (url == NULL) return FALSE;
    Pin *pin = pin_find(app, url);
    return pin != NULL && pin->keep_awake;
}

static void tab_unread_update(Tab *tab) {
    if (tab == NULL || tab->unread_badge == NULL) return;
    App *app = tab->app;
    int count = (app != NULL && app->tabstates != NULL && tab->state_id)
                    ? tabstate_unread(app->tabstates, (int)tab->state_id)
                    : 0;
    if (count <= 0) {
        gtk_label_set_text(GTK_LABEL(tab->unread_badge), "");
        gtk_widget_set_visible(tab->unread_badge, FALSE);
        gtk_widget_remove_css_class(tab->row, "has-unread");
        return;
    }
    char text[24];
    if (count == 1) g_strlcpy(text, "\xe2\x97\x8f", sizeof text); // ●
    else if (count > 99) g_strlcpy(text, "99+", sizeof text);
    else g_snprintf(text, sizeof text, "%d", count);
    gtk_label_set_text(GTK_LABEL(tab->unread_badge), text);
    gtk_widget_set_visible(tab->unread_badge, TRUE);
    gtk_widget_add_css_class(tab->row, "has-unread");
    char *tip = g_strdup_printf("%d unread change%s", count, count == 1 ? "" : "s");
    gtk_widget_set_tooltip_text(tab->unread_badge, tip);
    g_free(tip);
}

static void tab_sleep_update(Tab *tab) {
    if (tab == NULL) return;
    if (tab->sleep_badge != NULL) gtk_widget_set_visible(tab->sleep_badge, tab->sleeping);
    if (tab->row != NULL) {
        if (tab->sleeping) gtk_widget_add_css_class(tab->row, "sleeping");
        else gtk_widget_remove_css_class(tab->row, "sleeping");
    }
    tab_update_tooltip(tab);
}

static void sleep_entry_free(gpointer data) {
    SleepEntry *e = data;
    g_free(e->url);
    g_free(e->title);
    g_free(e);
}

static void restore_push_unique(GPtrArray *urls, const char *url) {
    if (url == NULL || url[0] == '\0') return;
    if (urls->len > 0) {
        const char *last = g_ptr_array_index(urls, urls->len - 1);
        if (strcmp(last, url) == 0) return;
    }
    g_ptr_array_add(urls, g_strdup(url));
}

static void tab_restore_on_load_finished(Tab *tab) {
    App *app = tab->app;
    if (tab->restore_urls == NULL || tab->view == NULL) return;
    if (tab->restore_pos + 1 < tab->restore_urls->len) {
        tab->restore_pos++;
        const char *uri = g_ptr_array_index(tab->restore_urls, tab->restore_pos);
        adblock_tab_apply(tab, uri);
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
        return;
    }
    if (tab->restore_forward > 0) {
        tab->restore_forward--;
        webkit_web_view_go_back(WEBKIT_WEB_VIEW(tab->view));
        return;
    }
    if (tab->restore_scroll_x != 0 || tab->restore_scroll_y != 0) {
        char *script = g_strdup_printf(
            "setTimeout(function(){var x=%d,y=%d;window.scrollTo(x,y);"
            "var d=document.scrollingElement||document.documentElement;"
            "if(Math.abs(window.scrollY-y)>2){if(d){d.scrollLeft=x;d.scrollTop=y;}"
            "if(document.body){document.body.scrollTop=y;}}}, 50);",
            tab->restore_scroll_x, tab->restore_scroll_y);
        webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL,
                                            NULL, NULL, NULL);
        g_free(script);
    }
    tab->restore_scroll_x = 0;
    tab->restore_scroll_y = 0;
    g_ptr_array_unref(tab->restore_urls);
    tab->restore_urls = NULL;
    tab->restore_pos = 0;
    tab->restore_forward = 0;
    g_free(tab->restore_current);
    tab->restore_current = NULL;
    update_favicon(tab);
    if (tab == app->active) sync_window_title(app);
    schedule_save(app);
}

static void tab_wake(App *app, Tab *tab) {
    if (tab == NULL || !tab->sleeping) return;
    char *current = g_strdup(tab->sleep_url && tab->sleep_url[0]
                                 ? tab->sleep_url
                                 : (tab->pending_uri ? tab->pending_uri : ""));
    g_free(tab->pending_uri);
    tab->pending_uri = NULL;
    if (tab->restore_urls != NULL) g_ptr_array_unref(tab->restore_urls);
    tab->restore_urls = g_ptr_array_new_with_free_func(g_free);
    if (tab->sleep_back != NULL) {
        for (gint i = (gint)tab->sleep_back->len - 1; i >= 0; i--) {
            SleepEntry *e = g_ptr_array_index(tab->sleep_back, (guint)i);
            restore_push_unique(tab->restore_urls, e->url);
        }
    }
    restore_push_unique(tab->restore_urls, current);
    guint before_forward = tab->restore_urls->len;
    if (tab->sleep_forward != NULL) {
        for (guint i = 0; i < tab->sleep_forward->len; i++) {
            SleepEntry *e = g_ptr_array_index(tab->sleep_forward, i);
            restore_push_unique(tab->restore_urls, e->url);
        }
    }
    tab->restore_forward = (int)(tab->restore_urls->len - before_forward);
    tab->restore_pos = 0;
    g_free(tab->restore_current);
    tab->restore_current = g_strdup(current);
    tab->restore_scroll_x = tab->sleep_scroll_x;
    tab->restore_scroll_y = tab->sleep_scroll_y;
    if (tab->sleep_back != NULL) {
        g_ptr_array_unref(tab->sleep_back);
        tab->sleep_back = NULL;
    }
    if (tab->sleep_forward != NULL) {
        g_ptr_array_unref(tab->sleep_forward);
        tab->sleep_forward = NULL;
    }
    tab->sleeping = FALSE;
    tab->sleep_pending = FALSE;
    tab->sleep_token++;
    if (app->tabstates != NULL && tab->state_id)
        tabstate_set_sleeping(app->tabstates, (int)tab->state_id, FALSE);
    tab_setup_view(app, tab, FALSE, NULL);
    const char *first = tab->restore_urls->len > 0
                            ? (const char *)g_ptr_array_index(tab->restore_urls, 0)
                            : current;
    adblock_tab_apply(tab, first);
    if (first != NULL && first[0] != '\0')
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), first);
    else
        tab_restore_on_load_finished(tab);
    tab_sleep_update(tab);
    tab_sync_title_label(tab);
    g_free(current);
}

typedef struct {
    App *app;
    guint state_id;
    guint token;
} SleepCtx;

static void on_sleep_scroll(GObject *source_object, GAsyncResult *res, gpointer data) {
    SleepCtx *ctx = data;
    double x = 0.0, y = 0.0;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source_object), res, &error);
    if (error != NULL) g_error_free(error);
    if (value != NULL) {
        char *str = jsc_value_to_string(value);
        if (str != NULL) {
            double sx = 0.0, sy = 0.0, st = 0.0, sl = 0.0;
            int n = sscanf(str, "%lf,%lf,%lf,%lf", &sx, &sy, &st, &sl);
            if (n >= 2) {
                x = sx;
                y = sy;
                if (n >= 3 && y == 0.0 && st != 0.0) y = st;
                if (n >= 4 && x == 0.0 && sl != 0.0) x = sl;
            }
            g_free(str);
        }
        g_object_unref(value);
    }
    Tab *tab = find_tab_by_state(ctx->app, ctx->state_id);
    if (tab != NULL && tab->sleep_pending && tab->sleep_token == ctx->token) {
        tab->sleep_scroll_x = (int)x;
        tab->sleep_scroll_y = (int)y;
        {
            App *app = tab->app;
            if (tab->view == NULL) {
                tab->sleep_pending = FALSE;
            } else {
                const char *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(tab->view));
                if ((uri == NULL || uri[0] == '\0') && tab->pending_uri != NULL)
                    uri = tab->pending_uri;
                g_free(tab->sleep_url);
                tab->sleep_url = g_strdup(uri ? uri : "");
                g_free(tab->pending_uri);
                tab->pending_uri = tab->sleep_url[0] ? g_strdup(tab->sleep_url) : NULL;
                if (tab->sleep_back != NULL) g_ptr_array_unref(tab->sleep_back);
                if (tab->sleep_forward != NULL) g_ptr_array_unref(tab->sleep_forward);
                tab->sleep_back = g_ptr_array_new_with_free_func(sleep_entry_free);
                tab->sleep_forward = g_ptr_array_new_with_free_func(sleep_entry_free);
                WebKitBackForwardList *bf =
                    webkit_web_view_get_back_forward_list(WEBKIT_WEB_VIEW(tab->view));
                if (bf != NULL) {
                    GList *back = webkit_back_forward_list_get_back_list_with_limit(bf, 10);
                    for (GList *l = back; l != NULL; l = l->next) {
                        WebKitBackForwardListItem *it = WEBKIT_BACK_FORWARD_LIST_ITEM(l->data);
                        SleepEntry *e = g_new0(SleepEntry, 1);
                        e->url = g_strdup(webkit_back_forward_list_item_get_uri(it));
                        e->title = g_strdup(webkit_back_forward_list_item_get_title(it));
                        g_ptr_array_add(tab->sleep_back, e);
                    }
                    g_list_free(back);
                    GList *fwd = webkit_back_forward_list_get_forward_list_with_limit(bf, 10);
                    for (GList *l = fwd; l != NULL; l = l->next) {
                        WebKitBackForwardListItem *it = WEBKIT_BACK_FORWARD_LIST_ITEM(l->data);
                        SleepEntry *e = g_new0(SleepEntry, 1);
                        e->url = g_strdup(webkit_back_forward_list_item_get_uri(it));
                        e->title = g_strdup(webkit_back_forward_list_item_get_title(it));
                        g_ptr_array_add(tab->sleep_forward, e);
                    }
                    g_list_free(fwd);
                }
                GtkWidget *view_widget = tab->view;
                WebKitFindController *fc =
                    webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(view_widget));
                g_signal_handlers_disconnect_by_data(fc, tab);
                WebKitWebInspector *inspector = tab_inspector(tab);
                if (inspector != NULL) g_signal_handlers_disconnect_by_data(inspector, tab);
                g_signal_handlers_disconnect_by_data(view_widget, tab);
                GtkWidget *parent = gtk_widget_get_parent(view_widget);
                if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view_widget);
                else if (parent != NULL) gtk_widget_unparent(view_widget);
                tab->view = NULL;
                g_object_unref(view_widget);
                tab->sleeping = TRUE;
                tab->sleep_pending = FALSE;
                if (app->tabstates != NULL && tab->state_id)
                    tabstate_set_sleeping(app->tabstates, (int)tab->state_id, TRUE);
                tab_sleep_update(tab);
            }
        }
    }
    g_free(ctx);
}

static void tab_cancel_sleep_pending(Tab *tab) {
    if (tab == NULL || !tab->sleep_pending) return;
    tab->sleep_token++;
    tab->sleep_pending = FALSE;
}

static void tab_sleep_start(Tab *tab) {
    if (tab == NULL) return;
    App *app = tab->app;
    if (tab->sleeping || tab->sleep_pending) return;
    if (tab == app->active) return;
    if (tab->is_private || tab->split_id != 0) return;
    if (tab_kept_awake(app, tab)) return;
    if (tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view)) return;
    if (tab->pending_uri == NULL && webkit_web_view_is_loading(WEBKIT_WEB_VIEW(tab->view))) return;
    tab->sleep_pending = TRUE;
    tab->sleep_token++;
    guint token = tab->sleep_token;
    if (tab->pending_uri != NULL && tab->pending_uri[0] != '\0') {
        // Never loaded yet: there is no scroll position or history to ask for.
        tab->sleep_scroll_x = 0;
        tab->sleep_scroll_y = 0;
        const char *uri = tab->pending_uri;
        g_free(tab->sleep_url);
        tab->sleep_url = g_strdup(uri);
        // Minimal finish: detach the empty view without asking the page.
        GtkWidget *view_widget = tab->view;
        WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(view_widget));
        g_signal_handlers_disconnect_by_data(fc, tab);
        WebKitWebInspector *inspector = tab_inspector(tab);
        if (inspector != NULL) g_signal_handlers_disconnect_by_data(inspector, tab);
        g_signal_handlers_disconnect_by_data(view_widget, tab);
        GtkWidget *parent = gtk_widget_get_parent(view_widget);
        if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view_widget);
        else if (parent != NULL) gtk_widget_unparent(view_widget);
        tab->view = NULL;
        g_object_unref(view_widget);
        tab->sleep_back = g_ptr_array_new_with_free_func(sleep_entry_free);
        tab->sleep_forward = g_ptr_array_new_with_free_func(sleep_entry_free);
        tab->sleeping = TRUE;
        tab->sleep_pending = FALSE;
        if (app->tabstates != NULL && tab->state_id)
            tabstate_set_sleeping(app->tabstates, (int)tab->state_id, TRUE);
        tab_sleep_update(tab);
        return;
    }
    SleepCtx *ctx = g_new0(SleepCtx, 1);
    ctx->app = app;
    ctx->state_id = tab->state_id;
    ctx->token = token;
    webkit_web_view_evaluate_javascript(
        WEBKIT_WEB_VIEW(tab->view),
        "(function(){var d=document.scrollingElement||document.documentElement;"
        "return window.scrollX + ',' + window.scrollY + ',' + d.scrollTop + ',' + d.scrollLeft;})()",
        -1, NULL, NULL, NULL, on_sleep_scroll, ctx);
}

static void tab_sleep_sweep(App *app) {
    if (app == NULL || app->restoring || app->tabstates == NULL || app->settings == NULL) return;
    if (!app->settings->tab_sleep_enabled) return;
    int minutes = app->settings->tab_sleep_minutes;
    int max_tabs = app->settings->tab_sleep_max_tabs;
    GArray *due = tabstate_due_sleep(app->tabstates, g_get_monotonic_time(),
                                     minutes > 0 ? (guint)minutes : 0,
                                     max_tabs > 0 ? (guint)max_tabs : 0);
    for (guint i = 0; i < due->len; i++) {
        int id = g_array_index(due, int, i);
        Tab *tab = find_tab_by_state(app, (guint)id);
        if (tab != NULL) tab_sleep_start(tab);
    }
    g_array_free(due, TRUE);
}

static gboolean on_sleep_tick(gpointer data) {
    tab_sleep_sweep(data);
    return G_SOURCE_CONTINUE;
}

static void tab_wake_all(App *app) {
    if (app == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->sleeping) tab_wake(app, tab);
            else if (tab->sleep_pending) tab_cancel_sleep_pending(tab);
        }
    }
}

static void peek_hide(Tab *tab) {
    if (tab == NULL) return;
    if (tab->peek_source) {
        g_source_remove(tab->peek_source);
        tab->peek_source = 0;
    }
    if (tab->icon_close_timeout) {
        g_source_remove(tab->icon_close_timeout);
        tab->icon_close_timeout = 0;
    }
    if (tab->icon_close_button != NULL) {
        gtk_widget_set_opacity(tab->icon_close_button, 0.0);
        gtk_widget_set_can_target(tab->icon_close_button, FALSE);
    }
    tab->peek_token++;
    if (tab->peek_pop != NULL) gtk_popover_popdown(GTK_POPOVER(tab->peek_pop));
}

typedef struct {
    App *app;
    guint state_id;
    guint token;
} PeekCtx;

static void on_peek_snapshot(GObject *source_object, GAsyncResult *res, gpointer data) {
    PeekCtx *ctx = data;
    GError *error = NULL;
    GdkTexture *texture = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source_object), res, &error);
    if (error != NULL) g_error_free(error);
    Tab *tab = find_tab_by_state(ctx->app, ctx->state_id);
    if (tab != NULL && tab->peek_token == ctx->token && tab->peek_pop != NULL && texture != NULL) {
        // Scale the snapshot down to a compact thumbnail; a full-page snapshot
        // would otherwise size the popover to the page's natural width.
        int sw = gdk_texture_get_width(texture);
        int sh = gdk_texture_get_height(texture);
        GdkTexture *thumb = NULL;
        if (sw > 0 && sh > 0) {
            GdkTextureDownloader *dl = gdk_texture_downloader_new(texture);
            gdk_texture_downloader_set_format(dl, GDK_MEMORY_R8G8B8A8);
            gsize stride = 0;
            GBytes *bytes = gdk_texture_downloader_download_bytes(dl, &stride);
            gdk_texture_downloader_free(dl);
            if (bytes != NULL && stride == (gsize)sw * 4) {
                GdkPixbuf *pix = gdk_pixbuf_new_from_bytes(bytes, GDK_COLORSPACE_RGB, TRUE, 8,
                                                           sw, sh, (int)stride);
                if (pix != NULL) {
                    double scale = MIN(280.0 / sw, 170.0 / sh);
                    if (scale > 1.0) scale = 1.0;
                    int dw = (int)(sw * scale);
                    int dh = (int)(sh * scale);
                    if (dw < 1) dw = 1;
                    if (dh < 1) dh = 1;
                    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pix, dw, dh, GDK_INTERP_BILINEAR);
                    if (scaled != NULL) {
                        thumb = gdk_texture_new_for_pixbuf(scaled);
                        g_object_unref(scaled);
                    }
                    g_object_unref(pix);
                }
            }
            if (bytes != NULL) g_bytes_unref(bytes);
        }
        GdkTexture *shown = thumb != NULL ? thumb : texture;
        gtk_picture_set_paintable(GTK_PICTURE(tab->peek_picture), GDK_PAINTABLE(shown));
        gtk_widget_set_visible(tab->peek_picture, TRUE);
        gtk_widget_set_visible(tab->peek_placeholder, FALSE);
        if (thumb != NULL) g_object_unref(thumb);
    }
    if (texture != NULL) g_object_unref(texture);
    g_free(ctx);
}

static void peek_ensure_widgets(Tab *tab) {
    if (tab->peek_pop != NULL) return;
    GtkWidget *pop = gtk_popover_new();
    gtk_widget_add_css_class(pop, "tab-peek");
    gtk_popover_set_autohide(GTK_POPOVER(pop), FALSE);
    gtk_popover_set_position(GTK_POPOVER(pop), GTK_POS_RIGHT);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(box, "tab-peek-box");
    tab->peek_picture = gtk_picture_new();
    gtk_widget_add_css_class(tab->peek_picture, "tab-peek-image");
    gtk_widget_set_size_request(tab->peek_picture, 280, 170);
    gtk_widget_set_halign(tab->peek_picture, GTK_ALIGN_START);
    gtk_widget_set_valign(tab->peek_picture, GTK_ALIGN_START);
    gtk_picture_set_content_fit(GTK_PICTURE(tab->peek_picture), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_visible(tab->peek_picture, FALSE);
    tab->peek_placeholder = gtk_label_new("Loading preview…");
    gtk_widget_add_css_class(tab->peek_placeholder, "tab-peek-placeholder");
    gtk_box_append(GTK_BOX(box), tab->peek_picture);
    gtk_box_append(GTK_BOX(box), tab->peek_placeholder);
    tab->peek_title_label = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(tab->peek_title_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(tab->peek_title_label), 0.0f);
    gtk_widget_set_size_request(tab->peek_title_label, 280, -1);
    gtk_widget_add_css_class(tab->peek_title_label, "tab-peek-title");
    tab->peek_url_label = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(tab->peek_url_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_xalign(GTK_LABEL(tab->peek_url_label), 0.0f);
    gtk_widget_set_size_request(tab->peek_url_label, 280, -1);
    gtk_widget_add_css_class(tab->peek_url_label, "tab-peek-url");
    gtk_box_append(GTK_BOX(box), tab->peek_title_label);
    gtk_box_append(GTK_BOX(box), tab->peek_url_label);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    tab->peek_pop = pop;
    gtk_widget_set_parent(pop, tab->row);
}

static void tab_peek_show(Tab *tab) {
    if (tab == NULL || tab->row == NULL) return;
    peek_ensure_widgets(tab);
    gtk_label_set_text(GTK_LABEL(tab->peek_title_label), tab->name ? tab->name : "");
    const char *url = tab_url(tab);
    gtk_label_set_text(GTK_LABEL(tab->peek_url_label), url ? url : "");
    tab->peek_token++;
    guint token = tab->peek_token;
    gtk_popover_popup(GTK_POPOVER(tab->peek_pop));
    if (tab->sleeping || tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view)) {
        gtk_widget_set_visible(tab->peek_picture, FALSE);
        gtk_label_set_text(GTK_LABEL(tab->peek_placeholder), "Sleeping tab — click to wake");
        gtk_widget_set_visible(tab->peek_placeholder, TRUE);
        return;
    }
    gtk_widget_set_visible(tab->peek_picture, FALSE);
    gtk_label_set_text(GTK_LABEL(tab->peek_placeholder), "Loading preview…");
    gtk_widget_set_visible(tab->peek_placeholder, TRUE);
    PeekCtx *ctx = g_new0(PeekCtx, 1);
    ctx->app = tab->app;
    ctx->state_id = tab->state_id;
    ctx->token = token;
    webkit_web_view_get_snapshot(WEBKIT_WEB_VIEW(tab->view), WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                 WEBKIT_SNAPSHOT_OPTIONS_NONE, NULL, on_peek_snapshot, ctx);
}

static gboolean on_peek_timeout(gpointer data) {
    Tab *tab = data;
    tab->peek_source = 0;
    if (tab->row == NULL || !gtk_widget_get_mapped(tab->row)) return G_SOURCE_REMOVE;
    tab_peek_show(tab);
    return G_SOURCE_REMOVE;
}

static gboolean on_icon_close_timeout(gpointer data) {
    Tab *tab = data;
    tab->icon_close_timeout = 0;
    if (tab->app == NULL || tab->app->settings == NULL || !tab->app->settings->sidebar_icons_only)
        return G_SOURCE_REMOVE;
    if (tab->row == NULL || !gtk_widget_get_mapped(tab->row)) return G_SOURCE_REMOVE;
    if (tab->icon_close_button != NULL) {
        gtk_widget_set_opacity(tab->icon_close_button, 1.0);
        gtk_widget_set_can_target(tab->icon_close_button, TRUE);
    }
    return G_SOURCE_REMOVE;
}

static void on_row_hover_enter(GtkEventControllerMotion *controller, double x, double y, gpointer data) {
    (void)controller;
    (void)x;
    (void)y;
    Tab *tab = data;
    if (tab->app != NULL && tab->app->settings != NULL && tab->app->settings->sidebar_icons_only &&
        tab->icon_close_button != NULL && tab->icon_close_timeout == 0) {
        tab->icon_close_timeout = g_timeout_add(500, on_icon_close_timeout, tab);
    }
    if (tab->peek_source) return;
    // In the icon strip the hover × appears at 500 ms; keep the peek from
    // popping under the pointer and swallowing the reveal before that.
    guint peek_delay = (tab->app != NULL && tab->app->settings != NULL &&
                        tab->app->settings->sidebar_icons_only) ? 1200 : 450;
    tab->peek_source = g_timeout_add(peek_delay, on_peek_timeout, tab);
}

static void on_row_hover_leave(GtkEventControllerMotion *controller, gpointer data) {
    (void)controller;
    Tab *tab = data;
    if (tab->icon_close_timeout) {
        g_source_remove(tab->icon_close_timeout);
        tab->icon_close_timeout = 0;
    }
    if (tab->icon_close_button != NULL) {
        gtk_widget_set_opacity(tab->icon_close_button, 0.0);
        gtk_widget_set_can_target(tab->icon_close_button, FALSE);
    }
    peek_hide(tab);
}

static void open_link_tab(App *app, Tab *from, const char *uri, gboolean is_private, gboolean split) {
    if (uri == NULL || uri[0] == '\0' || app->active_space == NULL) return;
    Space *space = from && from->space ? from->space : app->active_space;
    // A link opened from a private tab stays private (and shares its
    // session); a link in a new tab leaves you where you are; a private
    // one comes to the front; a split carries the new page beside its opener.
    gboolean stay_private = is_private || (from != NULL && from->is_private);
    gboolean background = split ? TRUE : !stay_private;
    WebKitNetworkSession *shared = stay_private && from != NULL && from->is_private
                                       ? from->network_session
                                       : NULL;
    Tab *tab = app_open_tab_ex(app, space, uri, FALSE, NULL, stay_private, background, shared);
    if (split && from) split_tabs(app, from, tab);
}

// A new private tab in `space` (the active space when NULL), at the front.
// `shared_session` joins the session of the private tab it came from; NULL
// gives it a fresh ephemeral one.
static Tab *open_private_tab(App *app, Space *space, const char *uri, WebKitNetworkSession *shared_session) {
    if (space == NULL) space = app->active_space;
    if (space == NULL) space = add_space_ui(app, "Personal", TRUE);
    Tab *tab = app_open_tab_ex(app, space, uri, FALSE, NULL, TRUE, FALSE, shared_session);
    if (app->active != tab) activate_tab(app, tab);
    return tab;
}

typedef enum {
    LINK_MENU_NEW_TAB,
    LINK_MENU_PRIVATE_TAB,
    LINK_MENU_SPLIT,
    LINK_MENU_COPY,
    LINK_MENU_COPY_CLEAN,
} LinkMenuKind;

typedef struct {
    Tab *tab;
    char *uri;
    LinkMenuKind kind;
} LinkMenuCtx;

static void link_menu_ctx_free(gpointer data) {
    LinkMenuCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->uri);
    g_free(ctx);
}

static void on_link_menu_activate(GSimpleAction *action, GVariant *parameter, gpointer data) {
    (void)parameter;
    (void)data;
    LinkMenuCtx *ctx = g_object_get_data(G_OBJECT(action), "link-menu-ctx");
    if (ctx == NULL || ctx->tab == NULL || ctx->uri == NULL) return;
    Tab *tab = ctx->tab;
    App *app = tab->app;
    char *uri = NULL;
    if (ctx->kind == LINK_MENU_COPY_CLEAN) {
        uri = clean_link(ctx->uri);
    } else if (app->settings->clean_links &&
               (g_str_has_prefix(ctx->uri, "http://") || g_str_has_prefix(ctx->uri, "https://"))) {
        uri = clean_link(ctx->uri);
    } else {
        uri = g_strdup(ctx->uri);
    }
    if (ctx->kind == LINK_MENU_NEW_TAB) {
        open_link_tab(app, tab, uri, FALSE, FALSE);
    } else if (ctx->kind == LINK_MENU_PRIVATE_TAB) {
        open_link_tab(app, tab, uri, TRUE, FALSE);
    } else if (ctx->kind == LINK_MENU_SPLIT) {
        open_link_tab(app, tab, uri, FALSE, TRUE);
    } else if (ctx->kind == LINK_MENU_COPY || ctx->kind == LINK_MENU_COPY_CLEAN) {
        GdkClipboard *clipboard = gtk_widget_get_clipboard(tab->view);
        if (clipboard != NULL) gdk_clipboard_set_text(clipboard, uri);
    }
    g_free(uri);
}

static void context_menu_append_link_item(WebKitContextMenu *menu, const char *action_name,
                                          const char *label, Tab *tab, const char *uri,
                                          LinkMenuKind kind) {
    GSimpleAction *action = g_simple_action_new(action_name, NULL);
    LinkMenuCtx *ctx = g_new0(LinkMenuCtx, 1);
    ctx->tab = tab;
    ctx->uri = g_strdup(uri);
    ctx->kind = kind;
    g_object_set_data_full(G_OBJECT(action), "link-menu-ctx", ctx, link_menu_ctx_free);
    g_signal_connect(action, "activate", G_CALLBACK(on_link_menu_activate), NULL);
    WebKitContextMenuItem *item = webkit_context_menu_item_new_from_gaction(G_ACTION(action), label, NULL);
    webkit_context_menu_append(menu, item);
    g_object_unref(action);
}

static WebKitContextMenuItem *context_menu_find_inspect(WebKitContextMenu *menu) {
    GList *items = webkit_context_menu_get_items(menu);
    for (GList *l = items; l != NULL; l = l->next) {
        WebKitContextMenuItem *item = l->data;
        if (webkit_context_menu_item_is_separator(item)) continue;
        if (webkit_context_menu_item_get_stock_action(item) == WEBKIT_CONTEXT_MENU_ACTION_INSPECT_ELEMENT)
            return item;
    }
    return NULL;
}

static void context_menu_append_inspect(WebKitContextMenu *menu) {
    if (webkit_context_menu_get_n_items(menu) > 0)
        webkit_context_menu_append(menu, webkit_context_menu_item_new_separator());
    webkit_context_menu_append(
        menu, webkit_context_menu_item_new_from_stock_action_with_label(
                  WEBKIT_CONTEXT_MENU_ACTION_INSPECT_ELEMENT, "Inspect Element"));
}

// Every page's right-click menu: a link keeps Search's link entries followed
// by separator + Inspect Element; anywhere else WebKit's own menu is kept and
// guaranteed to carry Inspect Element, so a right-click on the page body or
// any element inspects it (as on the Mac).
static void translate_action_activated(GSimpleAction *action, GVariant *parameter, gpointer data) {
    (void)action;
    Tab *tab = data;
    if (tab == NULL) return;
    App *app = tab->app;
    if (!tab_still_open(app, tab)) return;
    const char *target = parameter ? g_variant_get_string(parameter, NULL) : NULL;
    start_translation(app, tab, target && target[0] ? target : app->settings->translate_target);
}

static void translate_restore_activated(GSimpleAction *action, GVariant *parameter, gpointer data) {
    (void)action;
    (void)parameter;
    Tab *tab = data;
    if (tab == NULL) return;
    if (!tab_still_open(tab->app, tab)) return;
    restore_translation(tab->app, tab);
}

static gboolean on_context_menu(WebKitWebView *view, WebKitContextMenu *menu,
                                WebKitHitTestResult *hit, gpointer data) {
    (void)view;
    Tab *tab = data;
    if (tab == NULL || tab->app == NULL) return FALSE;
    App *app = tab->app;
    gboolean inspector = app->settings->web_inspector;
    const char *uri = NULL;
    if (webkit_hit_test_result_context_is_link(hit)) uri = webkit_hit_test_result_get_link_uri(hit);

    if (uri != NULL && uri[0] != '\0') {
        webkit_context_menu_remove_all(menu);
        context_menu_append_link_item(menu, "search-link-new-tab", "Open Link in New Tab", tab, uri,
                                      LINK_MENU_NEW_TAB);
        context_menu_append_link_item(menu, "search-link-private-tab", "Open Link in Private Tab", tab, uri,
                                      LINK_MENU_PRIVATE_TAB);
        context_menu_append_link_item(menu, "search-link-split", "Open Link in Split View", tab, uri,
                                      LINK_MENU_SPLIT);
        context_menu_append_link_item(menu, "search-link-copy", "Copy Link Address", tab, uri,
                                      LINK_MENU_COPY);
        context_menu_append_link_item(menu, "search-link-copy-clean", "Copy Clean Link", tab, uri,
                                      LINK_MENU_COPY_CLEAN);
        if (inspector) context_menu_append_inspect(menu);
        return FALSE;
    }

    // Elsewhere keep WebKit's page menu. Page translation entries come first
    // (Translate to … submenu, plus Show Original while translated), then the
    // inspector entry is guaranteed to be present.
    if (app->settings->translate_enabled && tab_url(tab) != NULL) {
        webkit_context_menu_append(menu, webkit_context_menu_item_new_separator());
        if (tab->translated) {
            GSimpleAction *restore = g_simple_action_new("translate-restore", NULL);
            g_signal_connect(restore, "activate", G_CALLBACK(translate_restore_activated), tab);
            WebKitContextMenuItem *item =
                webkit_context_menu_item_new_from_gaction(G_ACTION(restore), "Show Original", NULL);
            webkit_context_menu_append(menu, item);
        }
        WebKitContextMenu *submenu = webkit_context_menu_new();
        gsize lang_count = 0;
        const TranslateLanguage *langs = translate_languages(&lang_count);
        for (gsize i = 0; i < lang_count; i++) {
            GSimpleAction *act = g_simple_action_new("translate-to", G_VARIANT_TYPE_STRING);
            g_signal_connect(act, "activate", G_CALLBACK(translate_action_activated), tab);
            char *label;
            if (g_strcmp0(langs[i].code, app->settings->translate_target) == 0)
                label = g_strdup_printf("%s (default)", langs[i].name);
            else
                label = g_strdup(langs[i].name);
            GVariant *target = g_variant_ref_sink(g_variant_new_string(langs[i].code));
            WebKitContextMenuItem *item =
                webkit_context_menu_item_new_from_gaction(G_ACTION(act), label, target);
            g_variant_unref(target);
            g_free(label);
            webkit_context_menu_append(submenu, item);
        }
        WebKitContextMenuItem *sub =
            webkit_context_menu_item_new_with_submenu("Translate to \xe2\x80\xa6", submenu);
        webkit_context_menu_append(menu, sub);
    }

    WebKitContextMenuItem *inspect = context_menu_find_inspect(menu);
    if (inspector) {
        if (inspect == NULL) context_menu_append_inspect(menu);
    } else if (inspect != NULL) {
        webkit_context_menu_remove(menu, inspect);
    }
    return FALSE;
}

static void app_open_tab(App *app, const char *uri) {
    if (app->active_space == NULL) {
        Space *space = add_space_ui(app, "Personal", TRUE);
        switch_space(app, space);
    }
    Tab *tab = app_open_tab_in(app, app->active_space, uri, FALSE, NULL);
    activate_tab(app, tab);
}

// ── pins ────────────────────────────────────────────────────────────────────

static gboolean pin_contains(App *app, const char *url) {
    if (url == NULL) return FALSE;
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (strcmp(pin->url, url) == 0) return TRUE;
    }
    return FALSE;
}

static void on_pin_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Pin *pin = data;
    App *app = pin->app;
    Space *space = app->active_space;
    for (guint i = 0; space && i < space->tabs->len; i++) {
        Tab *tab = g_ptr_array_index(space->tabs, i);
        if (tab->is_private) continue;
        const char *url = tab_url(tab);
        if (url && strcmp(url, pin->url) == 0) {
            activate_tab(app, tab);
            return;
        }
    }
    app_open_tab(app, pin->url);
}

static void on_pin_menu_unpin(GtkButton *button, gpointer data) {
    Pin *pin = data;
    popdown_from(GTK_WIDGET(button));
    pin_remove(pin->app, pin->url);
}

static void on_pin_menu_private(GtkButton *button, gpointer data) {
    Pin *pin = data;
    popdown_from(GTK_WIDGET(button));
    open_private_tab(pin->app, pin->app->active_space, pin->url, NULL);
}

static void pin_update_tooltip(Pin *pin) {
    if (pin == NULL || pin->button == NULL) return;
    GString *tip = g_string_new(pin->title ? pin->title : pin->url);
    if (pin->folder != NULL && pin->folder[0])
        g_string_append_printf(tip, " · %s", pin->folder);
    if (pin->keep_awake) g_string_append(tip, " · kept awake");
    gtk_widget_set_tooltip_text(pin->button, tip->str);
    g_string_free(tip, TRUE);
}

static GtkWidget *pin_flow_new(void) {
    GtkWidget *flow = gtk_flow_box_new();
    gtk_widget_add_css_class(flow, "pins-flow");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 5);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 1);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), FALSE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 3);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 3);
    return flow;
}

typedef struct {
    App *app;
    char *folder;
} PinFolderToggle;

static void pin_folder_toggle_free(gpointer data, GClosure *closure) {
    (void)closure;
    PinFolderToggle *ctx = data;
    g_free(ctx->folder);
    g_free(ctx);
}

static void on_pin_folder_toggle(GtkButton *button, gpointer data) {
    (void)button;
    PinFolderToggle *ctx = data;
    App *app = ctx->app;
    gboolean collapsed = GPOINTER_TO_INT(g_hash_table_lookup(app->pin_folders_collapsed, ctx->folder)) != 0;
    if (collapsed) g_hash_table_remove(app->pin_folders_collapsed, ctx->folder);
    else g_hash_table_replace(app->pin_folders_collapsed, g_strdup(ctx->folder), GINT_TO_POINTER(1));
    rebuild_pins(app);
}

static void pin_attach_to_flow(GtkWidget *flow, GtkWidget *button) {
    if (button == NULL) return;
    if (gtk_widget_get_parent(button) != NULL) gtk_widget_unparent(button);
    gtk_flow_box_append(GTK_FLOW_BOX(flow), button);
}

static void rebuild_pins(App *app) {
    if (app == NULL || app->pins_box == NULL) return;
    if (app->pin_folders_collapsed == NULL)
        app->pin_folders_collapsed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    // Detach the pin buttons before dropping the old flows; disposing a flow
    // would otherwise dispose its children as well and the pinned tile stays
    // invisible in the new flow.
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (pin->button != NULL && gtk_widget_get_parent(pin->button) != NULL)
            gtk_widget_unparent(pin->button);
    }
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->pins_box)) != NULL)
        gtk_box_remove(GTK_BOX(app->pins_box), child);
    guint total = 0;
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (pin->folder == NULL || pin->folder[0] == '\0') total++;
    }
    if (total > 0) {
        GtkWidget *flow = pin_flow_new();
        for (guint i = 0; i < app->pins->len; i++) {
            Pin *pin = g_ptr_array_index(app->pins, i);
            if (pin->folder != NULL && pin->folder[0] != '\0') continue;
            pin_attach_to_flow(flow, pin->button);
        }
        gtk_box_append(GTK_BOX(app->pins_box), flow);
    }
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (pin->folder == NULL || pin->folder[0] == '\0') continue;
        if (g_hash_table_contains(seen, pin->folder)) continue;
        g_hash_table_add(seen, pin->folder);
        gboolean collapsed =
            GPOINTER_TO_INT(g_hash_table_lookup(app->pin_folders_collapsed, pin->folder)) != 0;
        GtkWidget *header = gtk_button_new_with_label("");
        char *label = g_strdup_printf("%s  %s", collapsed ? "\xe2\x96\xb8" : "\xe2\x96\xbe",
                                      pin->folder);
        gtk_button_set_label(GTK_BUTTON(header), label);
        g_free(label);
        gtk_widget_add_css_class(header, "pin-folder");
        gtk_widget_set_focusable(header, TRUE);
        gtk_widget_set_halign(header, GTK_ALIGN_START);
        PinFolderToggle *ctx = g_new0(PinFolderToggle, 1);
        ctx->app = app;
        ctx->folder = g_strdup(pin->folder);
        g_signal_connect_data(header, "clicked", G_CALLBACK(on_pin_folder_toggle), ctx,
                              pin_folder_toggle_free, 0);
        gtk_box_append(GTK_BOX(app->pins_box), header);
        if (collapsed) continue;
        GtkWidget *flow = pin_flow_new();
        for (guint j = 0; j < app->pins->len; j++) {
            Pin *p = g_ptr_array_index(app->pins, j);
            if (g_strcmp0(p->folder, pin->folder) == 0)
                pin_attach_to_flow(flow, p->button);
        }
        gtk_box_append(GTK_BOX(app->pins_box), flow);
    }
    g_hash_table_unref(seen);
}

static void on_pin_menu_keep_awake(GtkButton *button, gpointer data) {
    Pin *pin = data;
    popdown_from(GTK_WIDGET(button));
    App *app = pin->app;
    pin->keep_awake = !pin->keep_awake;
    pin_update_tooltip(pin);
    if (pin->keep_awake) {
        for (guint i = 0; i < app->spaces->len; i++) {
            Space *space = g_ptr_array_index(app->spaces, i);
            for (guint j = 0; j < space->tabs->len; j++) {
                Tab *tab = g_ptr_array_index(space->tabs, j);
                if (tab->sleeping && g_strcmp0(tab_url(tab), pin->url) == 0) tab_wake(app, tab);
                tab_update_tooltip(tab);
            }
        }
    } else {
        tab_sleep_sweep(app);
    }
    schedule_save(app);
}

static void on_pin_menu_remove_folder(GtkButton *button, gpointer data) {
    Pin *pin = data;
    popdown_from(GTK_WIDGET(button));
    g_free(pin->folder);
    pin->folder = g_strdup("");
    pin_update_tooltip(pin);
    rebuild_pins(pin->app);
    schedule_save(pin->app);
}

static void on_pin_menu_folder(GtkButton *button, gpointer data) {
    Pin *pin = data;
    popdown_from(GTK_WIDGET(button));
    pin_folder_dialog(pin->app, pin);
}

static void on_pin_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    Pin *pin = data;
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    GtkWidget *keep = gtk_button_new_with_label(pin->keep_awake ? "Allow Sleep" : "Keep Awake");
    gtk_widget_set_focusable(keep, TRUE);
    g_signal_connect(keep, "clicked", G_CALLBACK(on_pin_menu_keep_awake), pin);
    GtkWidget *folder = gtk_button_new_with_label("Move to Folder\xe2\x80\xa6");
    gtk_widget_set_focusable(folder, TRUE);
    g_signal_connect(folder, "clicked", G_CALLBACK(on_pin_menu_folder), pin);
    GtkWidget *openpriv = gtk_button_new_with_label("Open in Private Tab");
    gtk_widget_set_focusable(openpriv, TRUE);
    g_signal_connect(openpriv, "clicked", G_CALLBACK(on_pin_menu_private), pin);
    GtkWidget *unpin = gtk_button_new_with_label("Unpin Site");
    gtk_widget_set_focusable(unpin, TRUE);
    g_signal_connect(unpin, "clicked", G_CALLBACK(on_pin_menu_unpin), pin);
    gtk_box_append(GTK_BOX(box), keep);
    gtk_box_append(GTK_BOX(box), folder);
    if (pin->folder != NULL && pin->folder[0] != '\0') {
        GtkWidget *unfolder = gtk_button_new_with_label("Remove from Folder");
        gtk_widget_set_focusable(unfolder, TRUE);
        g_signal_connect(unfolder, "clicked", G_CALLBACK(on_pin_menu_remove_folder), pin);
        gtk_box_append(GTK_BOX(box), unfolder);
    }
    gtk_box_append(GTK_BOX(box), openpriv);
    gtk_box_append(GTK_BOX(box), unpin);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, pin->button);
    gtk_popover_popup(GTK_POPOVER(pop));
}

typedef struct {
    App *app;
    Pin *pin;
    GtkWidget *window;
    GtkWidget *entry;
} PinFolderCtx;

static void on_pin_folder_ok(GtkButton *button, gpointer data) {
    (void)button;
    PinFolderCtx *ctx = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    char *trimmed = g_strstrip(g_strdup(text));
    g_free(ctx->pin->folder);
    ctx->pin->folder = g_strdup(trimmed);
    pin_update_tooltip(ctx->pin);
    rebuild_pins(ctx->app);
    schedule_save(ctx->app);
    g_free(trimmed);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_pin_folder_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    g_free(data);
}

static void on_pin_folder_cancel(GtkButton *button, gpointer data) {
    (void)button;
    PinFolderCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_pin_folder_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    on_pin_folder_ok(NULL, data);
}

static void pin_folder_dialog(App *app, Pin *pin) {
    PinFolderCtx *ctx = g_new0(PinFolderCtx, 1);
    ctx->app = app;
    ctx->pin = pin;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "Pin Folder");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 320, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_pin_folder_window_destroy), ctx);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    ctx->entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->entry), "Folder name (empty for none)");
    gtk_editable_set_text(GTK_EDITABLE(ctx->entry), pin->folder ? pin->folder : "");
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_pin_folder_activate), ctx);
    gtk_box_append(GTK_BOX(box), ctx->entry);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_pin_folder_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Move");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_pin_folder_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->entry);
}

static void pin_add(App *app, const char *url, const char *title) {
    if (url == NULL || url[0] == '\0' || pin_contains(app, url)) return;
    Pin *pin = g_new0(Pin, 1);
    pin->app = app;
    pin->url = g_strdup(url);
    pin->title = g_strdup(title && title[0] ? title : url);
    pin->folder = g_strdup("");
    char *letter = letter_for(url, pin->title);
    pin->button = gtk_button_new_with_label(letter);
    g_free(letter);
    g_object_ref_sink(pin->button); // Pin owns a reference while it moves between flows
    gtk_widget_add_css_class(pin->button, "pin");
    pin_update_tooltip(pin);
    widget_set_accessible_label(pin->button, pin->title ? pin->title : pin->url);
    gtk_widget_set_focusable(pin->button, TRUE);
    g_signal_connect(pin->button, "clicked", G_CALLBACK(on_pin_clicked), pin);
    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_pin_right_click), pin);
    gtk_widget_add_controller(pin->button, GTK_EVENT_CONTROLLER(rc));
    g_ptr_array_add(app->pins, pin);
    rebuild_pins(app);
    schedule_save(app);
}

static void pin_remove(App *app, const char *url) {
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        if (strcmp(pin->url, url) == 0) {
            g_signal_handlers_disconnect_by_data(pin->button, pin);
            g_ptr_array_remove_index(app->pins, i);
            rebuild_pins(app);
            g_object_unref(pin->button);
            g_free(pin->url);
            g_free(pin->title);
            g_free(pin->folder);
            g_free(pin);
            schedule_save(app);
            return;
        }
    }
}

// ── spaces: add, rename, delete ─────────────────────────────────────────────

static char *unique_space_name(App *app) {
    for (int n = 1;; n++) {
        char *name = g_strdup_printf("Space %d", n);
        gboolean taken = FALSE;
        for (guint i = 0; i < app->spaces->len; i++) {
            Space *space = g_ptr_array_index(app->spaces, i);
            if (strcmp(space->name, name) == 0) {
                taken = TRUE;
                break;
            }
        }
        if (!taken) return name;
        g_free(name);
    }
}

static void on_add_space_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    char *name = unique_space_name(app);
    Space *space = add_space_ui(app, name, FALSE);
    g_free(name);
    switch_space(app, space);
}

static void free_space_tabs(App *app, Space *space) {
    while (space->tabs->len > 0) {
        Tab *tab = g_ptr_array_index(space->tabs, space->tabs->len - 1);
        GtkWidget *view = tab->view;
        GtkWidget *row = tab->row;
        auth_prompts_close_for_tab(app, tab);
        tab_clear_net_error(tab);
        tab_free_memory_state(tab);
        if (app->tabstates != NULL && tab->state_id) tabstate_remove(app->tabstates, (int)tab->state_id);
        if (view != NULL) {
            WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(view));
            g_signal_handlers_disconnect_by_data(fc, tab);
            g_signal_handlers_disconnect_by_data(view, tab);
        }
        g_signal_handlers_disconnect_by_data(row, tab);
        g_signal_handlers_disconnect_by_data(tab->title, tab);
        g_signal_handlers_disconnect_by_data(tab->favicon, tab);
        if (app->active == tab) app->active = NULL;
        g_ptr_array_remove_index(space->tabs, space->tabs->len - 1);
        if (view != NULL) {
            GtkWidget *parent = gtk_widget_get_parent(view);
            if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view);
            else if (parent && GTK_IS_BOX(parent)) gtk_box_remove(GTK_BOX(parent), view);
        }
        if (tab->pane != NULL) tab_clear_pane(tab);
        if (gtk_widget_get_parent(row) == GTK_WIDGET(app->list)) gtk_list_box_remove(app->list, row);
        g_free(tab->name);
        g_free(tab->pending_uri);
        g_free(tab->last_prompt);
        g_free(tab->private_hides_host);
        if (tab->private_hides != NULL) g_ptr_array_unref(tab->private_hides);
        if (tab->network_session != NULL) g_object_unref(tab->network_session);
        g_free(tab->adblock_host);
        g_free(tab->translate_target);
        g_free(tab->pip_host);
        g_free(tab);
        if (view != NULL) g_object_unref(view);
        g_object_unref(row);
    }
    space->active = NULL;
}

static void delete_space(App *app, Space *space) {
    if (app->spaces->len <= 1) return; // the last space stays
    gboolean was_active = space == app->active_space;
    // Detach every split's pane wrappers before the tabs and paneds go away.
    for (guint i = 0; i < space->splits->len; i++) {
        Split *s = g_ptr_array_index(space->splits, i);
        if (s->paned != NULL) {
            split_clear_paned_tree(s->paned);
            split_destroy_paned(app, s);
        }
    }
    free_space_tabs(app, space);
    for (guint i = 0; i < space->splits->len; i++) {
        Split *s = g_ptr_array_index(space->splits, i);
        if (s->paned && gtk_widget_get_parent(s->paned) == app->stack)
            gtk_stack_remove(GTK_STACK(app->stack), s->paned);
        g_ptr_array_unref(s->tabs);
        g_free(s);
    }
    for (guint i = 0; i < space->groups->len; i++) {
        Group *g = g_ptr_array_index(space->groups, i);
        if (g->header) {
            if (gtk_widget_get_parent(g->header) == GTK_WIDGET(app->list)) gtk_list_box_remove(app->list, g->header);
            g_object_unref(g->header);
        }
        g_free(g->name);
        g_free(g);
    }
    g_signal_handlers_disconnect_by_data(space->chip, space);
    gtk_box_remove(GTK_BOX(app->spaces_box), space->chip);
    g_ptr_array_remove(app->spaces, space);
    g_free(space->name);
    g_free(space->icon);
    for (guint i = 0; i < 3; i++) g_free(space->grad_colours[i]);
    if (space->chip_css != NULL) g_object_unref(space->chip_css);
    g_ptr_array_unref(space->tabs);
    g_ptr_array_unref(space->groups);
    g_ptr_array_unref(space->splits);
    g_free(space);
    if (was_active) switch_space(app, g_ptr_array_index(app->spaces, 0));
    else mark_active(app);
    schedule_save(app);
}

static void on_space_menu_delete(GtkButton *button, gpointer data) {
    Space *space = data;
    popdown_from(GTK_WIDGET(button));
    delete_space(space->app, space);
}

static void on_space_menu_rename(GtkButton *button, gpointer data) {
    Space *space = data;
    popdown_from(GTK_WIDGET(button));
    rename_space_dialog(space->app, space);
}

static void on_space_menu_settings(GtkButton *button, gpointer data) {
    Space *space = data;
    popdown_from(GTK_WIDGET(button));
    space_settings_dialog(space->app, space);
}

static void on_space_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    Space *space = data;
    App *app = space->app;
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    GtkWidget *settings = gtk_button_new_with_label("Space Settings\xe2\x80\xa6");
    gtk_widget_set_focusable(settings, TRUE);
    g_signal_connect(settings, "clicked", G_CALLBACK(on_space_menu_settings), space);
    GtkWidget *rename = gtk_button_new_with_label("Rename Space\xe2\x80\xa6");
    gtk_widget_set_focusable(rename, TRUE);
    g_signal_connect(rename, "clicked", G_CALLBACK(on_space_menu_rename), space);
    GtkWidget *del = gtk_button_new_with_label("Delete Space");
    gtk_widget_set_focusable(del, TRUE);
    gtk_widget_set_sensitive(del, app->spaces->len > 1);
    g_signal_connect(del, "clicked", G_CALLBACK(on_space_menu_delete), space);
    gtk_box_append(GTK_BOX(box), settings);
    gtk_box_append(GTK_BOX(box), rename);
    gtk_box_append(GTK_BOX(box), del);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, space->chip);
    gtk_popover_popup(GTK_POPOVER(pop));
}

typedef struct {
    App *app;
    Space *space;
    GtkWidget *window;
    GtkWidget *entry;
} RenameCtx;

static void on_space_rename_ok(GtkButton *button, gpointer data) {
    (void)button;
    RenameCtx *ctx = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0]) {
        g_free(ctx->space->name);
        ctx->space->name = g_strdup(trimmed);
        char *letter = space_letter(ctx->space->name);
        gtk_button_set_label(GTK_BUTTON(ctx->space->chip), letter);
        g_free(letter);
        gtk_widget_set_tooltip_text(ctx->space->chip, ctx->space->name);
        schedule_save(ctx->app);
    }
    g_free(trimmed);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_rename_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    RenameCtx *ctx = data;
    g_free(ctx);
}

static void on_space_rename_cancel(GtkButton *button, gpointer data) {
    (void)button;
    RenameCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_space_rename_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    RenameCtx *ctx = data;
    on_space_rename_ok(NULL, ctx);
}

static void rename_space_dialog(App *app, Space *space) {
    RenameCtx *ctx = g_new0(RenameCtx, 1);
    ctx->app = app;
    ctx->space = space;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "Rename Space");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 320, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_rename_window_destroy), ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    ctx->entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ctx->entry), space->name);
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_space_rename_activate), ctx);
    gtk_box_append(GTK_BOX(box), ctx->entry);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_space_rename_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Rename");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_space_rename_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->entry);
}

// ── Space settings: name, colour, gradient ──────────────────────────────────

static const char *const space_color_names[] = {
    "No colour", "Blue", "Green", "Orange", "Red", "Violet", NULL
};

static const struct {
    const char *name;
    guint count;
    const char *colours[3];
} space_gradients[] = {
    {"No gradient", 0, {NULL, NULL, NULL}},
    {"Sunrise", 2, {"#ffb224", "#e93d82", NULL}},
    {"Lagoon", 2, {"#2bb6a3", "#0090ff", NULL}},
    {"Orchard", 2, {"#7ac555", "#2bb6a3", NULL}},
    {"Dusk", 3, {"#8e4ec6", "#e93d82", "#f76b15"}},
    {"Glacier", 2, {"#26b9d8", "#5b5bd6", NULL}},
    {"Ember", 2, {"#e5484d", "#f76b15", NULL}},
};

typedef struct {
    App *app;
    Space *space;
    GtkWidget *window;
    GtkWidget *name;
    GtkWidget *color_drop;
    GtkWidget *gradient_drop;
} SpaceSettingsCtx;

static void on_space_settings_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    g_free(data);
}

static void on_space_settings_cancel(GtkButton *button, gpointer data) {
    (void)button;
    SpaceSettingsCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_space_settings_ok(GtkButton *button, gpointer data) {
    (void)button;
    SpaceSettingsCtx *ctx = data;
    Space *space = ctx->space;
    App *app = ctx->app;
    char *trimmed = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(ctx->name))));
    if (trimmed[0]) {
        g_free(space->name);
        space->name = g_strdup(trimmed);
        char *letter = space_letter(space->name);
        gtk_button_set_label(GTK_BUTTON(space->chip), letter);
        g_free(letter);
        gtk_widget_set_tooltip_text(space->chip, space->name);
    }
    g_free(trimmed);
    guint color = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->color_drop));
    if (color > 5) color = 0;
    space->color = (int)color;
    guint grad = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->gradient_drop));
    if (grad >= G_N_ELEMENTS(space_gradients)) grad = 0;
    for (guint i = 0; i < 3; i++) {
        g_free(space->grad_colours[i]);
        space->grad_colours[i] = NULL;
    }
    space->grad_count = 0;
    if (space_gradients[grad].count >= 2) {
        for (guint i = 0; i < space_gradients[grad].count && i < 3; i++)
            space->grad_colours[i] = g_strdup(space_gradients[grad].colours[i]);
        space->grad_count = space_gradients[grad].count;
        space->grad_angle = 135.0;
    }
    apply_space_style(space);
    schedule_save(app);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void space_settings_dialog(App *app, Space *space) {
    SpaceSettingsCtx *ctx = g_new0(SpaceSettingsCtx, 1);
    ctx->app = app;
    ctx->space = space;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "Space Settings");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 360, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_space_settings_window_destroy), ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);

    GtkWidget *name_label = gtk_label_new("Name");
    gtk_label_set_xalign(GTK_LABEL(name_label), 0.0f);
    ctx->name = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ctx->name), space->name ? space->name : "");
    gtk_box_append(GTK_BOX(box), name_label);
    gtk_box_append(GTK_BOX(box), ctx->name);

    GtkWidget *color_label = gtk_label_new("Colour");
    gtk_label_set_xalign(GTK_LABEL(color_label), 0.0f);
    ctx->color_drop = gtk_drop_down_new_from_strings(space_color_names);
    guint selected_color = space->color >= 0 && space->color <= 5 ? (guint)space->color : 0;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->color_drop), selected_color);
    gtk_box_append(GTK_BOX(box), color_label);
    gtk_box_append(GTK_BOX(box), ctx->color_drop);

    GtkWidget *grad_label = gtk_label_new("Gradient");
    gtk_label_set_xalign(GTK_LABEL(grad_label), 0.0f);
    const char *grad_names[G_N_ELEMENTS(space_gradients) + 1] = {0};
    for (guint i = 0; i < G_N_ELEMENTS(space_gradients); i++) grad_names[i] = space_gradients[i].name;
    ctx->gradient_drop = gtk_drop_down_new_from_strings(grad_names);
    guint selected_grad = 0;
    for (guint i = 1; i < G_N_ELEMENTS(space_gradients); i++) {
        if (space->grad_count == space_gradients[i].count &&
            g_strcmp0(space->grad_colours[0], space_gradients[i].colours[0]) == 0 &&
            g_strcmp0(space->grad_colours[1], space_gradients[i].colours[1]) == 0) {
            selected_grad = i;
            break;
        }
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->gradient_drop), selected_grad);
    gtk_box_append(GTK_BOX(box), grad_label);
    gtk_box_append(GTK_BOX(box), ctx->gradient_drop);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_space_settings_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Save");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_space_settings_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->name);
}

// ── tab groups ──────────────────────────────────────────────────────────────

static GtkWidget *group_header_new(Group *group) {
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), TRUE);
    gtk_widget_add_css_class(row, "tab-group");
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    GtkWidget *dot = gtk_label_new("\xe2\x97\x8f"); // ●
    gtk_widget_add_css_class(dot, "group-dot");
    char *color_class = g_strdup_printf("group-color-%d", ((group->color % 8) + 8) % 8);
    gtk_widget_add_css_class(dot, color_class);
    g_free(color_class);

    GtkWidget *name = gtk_label_new(group->name ? group->name : "");
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_add_css_class(name, "group-name");

    GtkWidget *arrow = gtk_label_new(group->collapsed ? "\xe2\x96\xb8" : "\xe2\x96\xbe");
    gtk_box_append(GTK_BOX(line), dot);
    gtk_box_append(GTK_BOX(line), name);
    gtk_box_append(GTK_BOX(line), arrow);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), line);

    group->header = row;
    group->arrow = arrow;
    g_object_set_data(G_OBJECT(row), "group", group);

    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_group_right_click), group);
    gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(rc));
    return row;
}

static void rebuild_sidebar(App *app) {
    GPtrArray *old = g_ptr_array_new();
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(app->list))) != NULL) {
        g_object_ref(child);
        gtk_list_box_remove(app->list, child);
        g_ptr_array_add(old, child);
    }
    Space *space = app->active_space;
    if (space != NULL) {
        for (guint gi = 0; gi < space->groups->len; gi++) {
            Group *group = g_ptr_array_index(space->groups, gi);
            if (group->header == NULL) {
                group->header = group_header_new(group);
                g_object_ref_sink(group->header);
            }
            gtk_list_box_append(app->list, group->header);
            if (group->collapsed) continue;
            for (guint i = 0; i < space->tabs->len; i++) {
                Tab *tab = g_ptr_array_index(space->tabs, i);
                if (tab->group == group->id) gtk_list_box_append(app->list, tab->row);
            }
        }
        for (guint i = 0; i < space->tabs->len; i++) {
            Tab *tab = g_ptr_array_index(space->tabs, i);
            if (tab->group == 0) gtk_list_box_append(app->list, tab->row);
        }
    }
    for (guint i = 0; i < old->len; i++) g_object_unref(g_ptr_array_index(old, i));
    g_ptr_array_unref(old);
    rebuild_top_tabs(app);
    rebuild_media_panel(app);
    menu_refresh(app);
}

typedef struct {
    App *app;
    Group *group;
    GtkWidget *window;
    GtkWidget *entry;
} GroupRenameCtx;

static void on_group_rename_ok(GtkButton *button, gpointer data) {
    (void)button;
    GroupRenameCtx *ctx = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0]) {
        g_free(ctx->group->name);
        ctx->group->name = g_strdup(trimmed);
        rebuild_sidebar(ctx->app);
        schedule_save(ctx->app);
    }
    g_free(trimmed);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_group_rename_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    GroupRenameCtx *ctx = data;
    g_free(ctx);
}

static void on_group_rename_cancel(GtkButton *button, gpointer data) {
    (void)button;
    GroupRenameCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_group_rename_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    GroupRenameCtx *ctx = data;
    on_group_rename_ok(NULL, ctx);
}

static void rename_group_dialog(App *app, Group *group) {
    GroupRenameCtx *ctx = g_new0(GroupRenameCtx, 1);
    ctx->app = app;
    ctx->group = group;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "Rename Group");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 320, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_group_rename_window_destroy), ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    ctx->entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(ctx->entry), group->name ? group->name : "");
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_group_rename_activate), ctx);
    gtk_box_append(GTK_BOX(box), ctx->entry);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_group_rename_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Rename");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_group_rename_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->entry);
}

static void delete_group(App *app, Group *group) {
    Space *space = group->space;
    for (guint i = 0; i < space->tabs->len; i++) {
        Tab *tab = g_ptr_array_index(space->tabs, i);
        if (tab->group == group->id) tab->group = 0;
    }
    if (group->header) {
        if (gtk_widget_get_parent(group->header) == GTK_WIDGET(app->list))
            gtk_list_box_remove(app->list, group->header);
        g_object_unref(group->header);
    }
    g_ptr_array_remove(space->groups, group);
    g_free(group->name);
    g_free(group);
    rebuild_sidebar(app);
    schedule_save(app);
}

static void on_group_menu_rename(GtkButton *button, gpointer data) {
    Group *group = data;
    popdown_from(GTK_WIDGET(button));
    rename_group_dialog(group->space->app, group);
}

static void on_group_menu_delete(GtkButton *button, gpointer data) {
    Group *group = data;
    popdown_from(GTK_WIDGET(button));
    delete_group(group->space->app, group);
}

static void on_group_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    Group *group = data;
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    GtkWidget *rename = gtk_button_new_with_label("Rename Group\xe2\x80\xa6");
    gtk_widget_set_focusable(rename, TRUE);
    g_signal_connect(rename, "clicked", G_CALLBACK(on_group_menu_rename), group);
    GtkWidget *del = gtk_button_new_with_label("Delete Group");
    gtk_widget_set_focusable(del, TRUE);
    g_signal_connect(del, "clicked", G_CALLBACK(on_group_menu_delete), group);
    gtk_box_append(GTK_BOX(box), rename);
    gtk_box_append(GTK_BOX(box), del);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, group->header);
    gtk_popover_popup(GTK_POPOVER(pop));
}

typedef struct {
    App *app;
    Tab *tab;
    GtkWidget *window;
    GtkWidget *entry;
} NewGroupCtx;

static void on_new_group_ok(GtkButton *button, gpointer data) {
    (void)button;
    NewGroupCtx *ctx = data;
    Space *space = ctx->tab->space;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    char *trimmed = g_strstrip(g_strdup(text));
    Group *g = g_new0(Group, 1);
    g->space = space;
    g->id = ++space->next_group;
    g->name = trimmed[0] ? g_strdup(trimmed) : g_strdup_printf("Group %d", g->id);
    g->color = (g->id - 1) % 8;
    g->collapsed = FALSE;
    g_ptr_array_add(space->groups, g);
    ctx->tab->group = g->id;
    rebuild_sidebar(ctx->app);
    schedule_save(ctx->app);
    g_free(trimmed);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_new_group_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    g_free(data);
}

static void on_new_group_cancel(GtkButton *button, gpointer data) {
    (void)button;
    NewGroupCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_new_group_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    on_new_group_ok(NULL, data);
}

static void on_tab_menu_new_group(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    App *app = tab->app;
    Space *space = tab->space;
    NewGroupCtx *ctx = g_new0(NewGroupCtx, 1);
    ctx->app = app;
    ctx->tab = tab;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "New Group");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 320, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_new_group_window_destroy), ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    ctx->entry = gtk_entry_new();
    char *default_name = g_strdup_printf("Group %d", space->next_group + 1);
    gtk_editable_set_text(GTK_EDITABLE(ctx->entry), default_name);
    g_free(default_name);
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_new_group_activate), ctx);
    gtk_box_append(GTK_BOX(box), ctx->entry);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_new_group_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Create Group");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_new_group_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->entry);
    gtk_editable_select_region(GTK_EDITABLE(ctx->entry), 0, -1);
}

static void on_tab_menu_leave_group(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    App *app = tab->app;
    tab->group = 0;
    prune_empty_groups(tab->space);
    rebuild_sidebar(app);
    schedule_save(app);
}

// ── split view ──────────────────────────────────────────────────────────────

static Split *split_find(Space *space, int id) {
    if (space == NULL) return NULL;
    for (guint i = 0; i < space->splits->len; i++) {
        Split *s = g_ptr_array_index(space->splits, i);
        if (s->id == id) return s;
    }
    return NULL;
}

static void split_clear_paned_tree(GtkWidget *paned) {
    if (paned == NULL || !GTK_IS_PANED(paned)) return;
    GtkWidget *start = gtk_paned_get_start_child(GTK_PANED(paned));
    GtkWidget *end = gtk_paned_get_end_child(GTK_PANED(paned));
    if (start && GTK_IS_PANED(start)) split_clear_paned_tree(start);
    if (end && GTK_IS_PANED(end) && end != start) split_clear_paned_tree(end);
    gtk_paned_set_start_child(GTK_PANED(paned), NULL);
    gtk_paned_set_end_child(GTK_PANED(paned), NULL);
}

static void split_destroy_paned(App *app, Split *s) {
    if (s == NULL || s->paned == NULL) return;
    GtkWidget *parent = gtk_widget_get_parent(s->paned);
    if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), s->paned);
    else if (parent != NULL) gtk_widget_unparent(s->paned);
    s->paned = NULL;
}

static GtkWidget *tab_pane_widget(Tab *tab) {
    if (tab->pane != NULL) return tab->pane;
    GtkWidget *pane = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    g_object_ref_sink(pane);
    gtk_widget_add_css_class(pane, "split-pane");
    gtk_widget_set_hexpand(pane, TRUE);
    gtk_widget_set_vexpand(pane, TRUE);
    tab->pane = pane;
    return pane;
}

// The pane wrapper is detached from any paned tree first, then released.
static void tab_clear_pane(Tab *tab) {
    if (tab == NULL || tab->pane == NULL) return;
    if (gtk_widget_get_parent(tab->view) == tab->pane) gtk_box_remove(GTK_BOX(tab->pane), tab->view);
    if (gtk_widget_get_parent(tab->pane) != NULL) gtk_widget_unparent(tab->pane);
    g_object_unref(tab->pane);
    tab->pane = NULL;
}

static void move_view_to_stack(App *app, Tab *tab) {
    GtkWidget *view = tab->view;
    GtkWidget *parent = gtk_widget_get_parent(view);
    if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view);
    else if (parent && GTK_IS_BOX(parent)) gtk_box_remove(GTK_BOX(parent), view);
    else if (parent != NULL) gtk_widget_unparent(view);
    char *name = g_strdup_printf("tab-%u", ++app->tab_seq);
    gtk_stack_add_named(GTK_STACK(app->stack), view, name);
    g_free(name);
}

static gboolean split_apply_sizes_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
    (void)clock;
    Split *s = data;
    if (s == NULL || s->paned != widget) return G_SOURCE_REMOVE;
    int total = gtk_widget_get_width(widget);
    if (total <= 0) return G_SOURCE_CONTINUE;
    guint n = s->tabs->len;
    if (n < 2 || n > 4) return G_SOURCE_REMOVE;
    double sum = 0.0;
    for (guint i = 0; i < n; i++) sum += s->sizes[i];
    if (sum < 0.5) {
        for (guint i = 0; i < n; i++) s->sizes[i] = 1.0 / (double)n;
    } else {
        for (guint i = 0; i < n; i++) s->sizes[i] /= sum;
    }
    int usable = total - (int)(n - 1) * 6;
    if (usable < 50) usable = total;
    GtkWidget *paned = widget;
    for (guint i = 0; i + 1 < n && paned != NULL; i++) {
        if (!GTK_IS_PANED(paned)) break;
        int pos = (int)(usable * s->sizes[i] + 0.5);
        gtk_paned_set_position(GTK_PANED(paned), pos);
        GtkWidget *end = gtk_paned_get_end_child(GTK_PANED(paned));
        paned = (end != NULL && GTK_IS_PANED(end)) ? end : NULL;
    }
    return G_SOURCE_REMOVE;
}

static void on_split_position_changed(GtkPaned *paned, GParamSpec *spec, gpointer data) {
    (void)paned;
    (void)spec;
    Split *s = data;
    if (s != NULL && s->space != NULL && s->space->app != NULL) schedule_save(s->space->app);
}

static void split_rebuild(App *app, Split *s) {
    guint n = s->tabs->len;
    if (s->paned != NULL) {
        split_clear_paned_tree(s->paned);
        split_destroy_paned(app, s);
    }
    if (n < 2) return;
    for (guint i = 0; i < n; i++) {
        Tab *tab = g_ptr_array_index(s->tabs, i);
        GtkWidget *pane = tab_pane_widget(tab);
        GtkWidget *view = tab->view;
        GtkWidget *parent = gtk_widget_get_parent(view);
        if (parent == app->stack) gtk_stack_remove(GTK_STACK(app->stack), view);
        else if (parent && GTK_IS_BOX(parent) && parent != pane) gtk_box_remove(GTK_BOX(parent), view);
        if (gtk_widget_get_parent(view) != pane) gtk_box_append(GTK_BOX(pane), view);
        gtk_widget_set_visible(pane, TRUE);
        gtk_widget_set_visible(view, TRUE);
        gtk_widget_set_hexpand(view, TRUE);
        gtk_widget_set_vexpand(view, TRUE);
        if (tab->pending_uri) {
            char *uri = g_steal_pointer(&tab->pending_uri);
            webkit_web_view_load_uri(WEBKIT_WEB_VIEW(view), uri);
            g_free(uri);
        }
    }
    // Build the nested paned tree bottom up: pane 0 | (pane 1 | ...)
    GtkWidget *child = tab_pane_widget(g_ptr_array_index(s->tabs, n - 1));
    for (gint i = (gint)n - 2; i >= 0; i--) {
        GtkWidget *pane = tab_pane_widget(g_ptr_array_index(s->tabs, (guint)i));
        GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_add_css_class(paned, "split-paned");
        gtk_paned_set_wide_handle(GTK_PANED(paned), TRUE);
        gtk_paned_set_resize_start_child(GTK_PANED(paned), TRUE);
        gtk_paned_set_resize_end_child(GTK_PANED(paned), TRUE);
        gtk_paned_set_start_child(GTK_PANED(paned), pane);
        gtk_paned_set_end_child(GTK_PANED(paned), child);
        g_signal_connect(paned, "notify::position", G_CALLBACK(on_split_position_changed), s);
        child = paned;
    }
    s->paned = child;
    gtk_widget_set_hexpand(s->paned, TRUE);
    gtk_widget_set_vexpand(s->paned, TRUE);
    char *name = g_strdup_printf("split-%d", s->id);
    gtk_stack_add_named(GTK_STACK(app->stack), s->paned, name);
    g_free(name);
    gtk_widget_add_tick_callback(s->paned, split_apply_sizes_tick, s, NULL);
}

// Takes one tab out of its split and leaves it as a standalone tab.
static void split_take_out_tab(App *app, Tab *tab) {
    if (tab == NULL || tab->split_id == 0) return;
    Space *space = tab->space;
    Split *s = split_find(space, tab->split_id);
    tab->split_id = 0;
    if (s == NULL) {
        move_view_to_stack(app, tab);
        tab_clear_pane(tab);
        return;
    }
    if (s->paned != NULL) {
        split_clear_paned_tree(s->paned);
        split_destroy_paned(app, s);
    }
    g_ptr_array_remove(s->tabs, tab);
    move_view_to_stack(app, tab);
    tab_clear_pane(tab);
    if (s->tabs->len < 2) {
        while (s->tabs->len > 0) {
            Tab *last = g_ptr_array_index(s->tabs, s->tabs->len - 1);
            last->split_id = 0;
            move_view_to_stack(app, last);
            tab_clear_pane(last);
            g_ptr_array_remove_index(s->tabs, s->tabs->len - 1);
        }
        g_ptr_array_remove(space->splits, s);
        g_ptr_array_unref(s->tabs);
        g_free(s);
    } else {
        split_rebuild(app, s);
    }
}

// Turns every pane of a split back into a standalone tab.
static void split_dissolve(App *app, Split *s) {
    if (s == NULL) return;
    Space *space = s->space;
    if (s->paned != NULL) {
        split_clear_paned_tree(s->paned);
        split_destroy_paned(app, s);
    }
    while (s->tabs->len > 0) {
        Tab *tab = g_ptr_array_index(s->tabs, 0);
        tab->split_id = 0;
        move_view_to_stack(app, tab);
        tab_clear_pane(tab);
        g_ptr_array_remove_index(s->tabs, 0);
    }
    g_ptr_array_remove(space->splits, s);
    g_ptr_array_unref(s->tabs);
    g_free(s);
}

static void split_tabs(App *app, Tab *a, Tab *b) {
    if (!a || !b || a == b || a->space != b->space) return;
    if (a->is_private != b->is_private) return; // a private page stays with private ones
    Space *space = a->space;
    Split *sa = a->split_id ? split_find(space, a->split_id) : NULL;
    Split *sb = b->split_id ? split_find(space, b->split_id) : NULL;
    if (sa == NULL && sb != NULL) {
        Tab *tmp = a;
        a = b;
        b = tmp;
        sa = sb;
    }
    Split *s = sa;
    if (s != NULL) {
        if (s->tabs->len >= 4) return;
        if (b->split_id != 0 && b->split_id != s->id) split_take_out_tab(app, b);
        if (g_ptr_array_find(s->tabs, b, NULL)) return;
        if (s->tabs->len >= 4) return;
        b->split_id = s->id;
        g_ptr_array_add(s->tabs, b);
        for (int i = 0; i < 4; i++) s->sizes[i] = 0;
        split_rebuild(app, s);
    } else {
        s = g_new0(Split, 1);
        s->space = space;
        s->id = ++space->next_split;
        s->tabs = g_ptr_array_new();
        g_ptr_array_add(space->splits, s);
        a->split_id = s->id;
        b->split_id = s->id;
        g_ptr_array_add(s->tabs, a);
        g_ptr_array_add(s->tabs, b);
        split_rebuild(app, s);
    }
    if (app->active == a || app->active == b) {
        gtk_stack_set_visible_child(GTK_STACK(app->stack), s->paned);
    }
    mark_active(app);
    split_update_focus(app);
    if (app->active != NULL) gtk_widget_grab_focus(app->active->view);
    schedule_save(app);
}

// Ctrl+Alt+N / Tabs › Open in Split View: split the active tab with another
// tab in its space, add a pane when already in a split, or open a fresh tab
// beside it when the space has no other tab.
static void split_active_tab(App *app) {
    Tab *tab = app->active;
    if (tab == NULL || tab->space == NULL) return;
    Space *space = tab->space;
    Split *s = tab->split_id ? split_find(space, tab->split_id) : NULL;
    if (s != NULL && s->tabs->len >= 4) return;
    Tab *other = NULL;
    for (guint i = 0; i < space->tabs->len; i++) {
        Tab *cand = g_ptr_array_index(space->tabs, i);
        if (cand == tab || cand->split_id != 0) continue;
        if (cand->is_private != tab->is_private) continue;
        other = cand;
        break;
    }
    if (other == NULL && s == NULL) {
        for (guint i = 0; i < space->tabs->len; i++) {
            Tab *cand = g_ptr_array_index(space->tabs, i);
            if (cand != tab && cand->is_private == tab->is_private) {
                other = cand;
                break;
            }
        }
    }
    if (other == NULL) {
        other = app_open_tab_ex(app, space, NULL, FALSE, NULL, tab->is_private, TRUE, NULL);
    }
    if (other != NULL) split_tabs(app, tab, other);
}

static void split_on_tab_closed(App *app, Tab *tab, Tab **replacement) {
    Space *space = tab->space;
    Split *s = split_find(space, tab->split_id);
    if (s == NULL) return;
    guint index = 0;
    g_ptr_array_find(s->tabs, tab, &index);
    if (s->paned != NULL) {
        split_clear_paned_tree(s->paned);
        split_destroy_paned(app, s);
    }
    g_ptr_array_remove(s->tabs, tab);
    if (tab->pane != NULL) {
        if (gtk_widget_get_parent(tab->view) == tab->pane) gtk_box_remove(GTK_BOX(tab->pane), tab->view);
        tab_clear_pane(tab);
    }
    if (s->tabs->len < 2) {
        if (s->tabs->len == 1) {
            Tab *last = g_ptr_array_index(s->tabs, 0);
            last->split_id = 0;
            move_view_to_stack(app, last);
            tab_clear_pane(last);
            g_ptr_array_remove(s->tabs, last);
            *replacement = last;
        }
        g_ptr_array_remove(space->splits, s);
        g_ptr_array_unref(s->tabs);
        g_free(s);
    } else {
        if (index >= s->tabs->len) index = s->tabs->len - 1;
        *replacement = g_ptr_array_index(s->tabs, index);
        split_rebuild(app, s);
    }
}

static void on_tab_menu_split(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    App *app = tab->app;
    Tab *other = app->active;
    if (!other || other == tab || other->space != tab->space || other->is_private != tab->is_private) {
        other = NULL;
        for (guint i = 0; i < tab->space->tabs->len; i++) {
            Tab *cand = g_ptr_array_index(tab->space->tabs, i);
            if (cand != tab && cand->is_private == tab->is_private) {
                other = cand;
                break;
            }
        }
    }
    if (other == NULL) other = app_open_tab_ex(app, tab->space, NULL, FALSE, NULL, tab->is_private, TRUE, NULL);
    if (other) split_tabs(app, other, tab);
}

static void on_tab_menu_remove_split(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    App *app = tab->app;
    Tab *target = tab == app->active ? tab : app->active;
    split_take_out_tab(app, tab);
    if (target != NULL) activate_tab(app, target);
    mark_active(app);
    schedule_save(app);
}

static void on_tab_menu_separate_split(GtkButton *button, gpointer data) {
    Tab *tab = data;
    popdown_from(GTK_WIDGET(button));
    separate_split(tab->app, tab);
}

static void on_view_focus_enter(GtkEventControllerFocus *controller, gpointer data) {
    (void)controller;
    Tab *tab = data;
    App *app = tab->app;
    if (app->active != tab && tab->space == app->active_space) {
        app->active = tab;
        tab->space->active = tab;
        mark_active(app);
        schedule_save(app);
    }
}

// The pane (and tab row) holding the active tab gets the focus outline.
static void split_update_focus(App *app) {
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            gboolean focused = space == app->active_space && tab == space->active;
            if (tab->pane != NULL) {
                if (focused) gtk_widget_add_css_class(tab->pane, "focused");
                else gtk_widget_remove_css_class(tab->pane, "focused");
            }
            if (focused) gtk_widget_add_css_class(tab->row, "focused");
            else gtk_widget_remove_css_class(tab->row, "focused");
        }
    }
}

static gboolean on_content_drop(GtkDropTarget *target, const GValue *value, double x, double y,
                                gpointer data) {
    (void)target;
    (void)x;
    (void)y;
    App *app = data;
    if (!G_VALUE_HOLDS_STRING(value)) return FALSE;
    const char *text = g_value_get_string(value);
    if (text == NULL) return FALSE;
    gpointer ptr = NULL;
    if (sscanf(text, "%p", &ptr) != 1 || ptr == NULL) return FALSE;
    Tab *tab = NULL;
    for (guint i = 0; i < app->spaces->len && tab == NULL; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *cand = g_ptr_array_index(space->tabs, j);
            if ((gpointer)cand == ptr) {
                tab = cand;
                break;
            }
        }
    }
    if (tab == NULL) return FALSE;
    Tab *host = (app->active && app->active->space == tab->space) ? app->active : NULL;
    if (host == NULL) {
        for (guint j = 0; j < tab->space->tabs->len; j++) {
            Tab *cand = g_ptr_array_index(tab->space->tabs, j);
            if (cand != tab) {
                host = cand;
                break;
            }
        }
    }
    if (host != NULL && host != tab) {
        split_tabs(app, host, tab);
        return TRUE;
    } else if (host == tab && tab->split_id == 0) {
        Tab *fresh = app_open_tab_ex(app, tab->space, NULL, FALSE, NULL, tab->is_private, TRUE, NULL);
        if (fresh) split_tabs(app, tab, fresh);
        return TRUE;
    }
    return FALSE;
}

// ── the field ───────────────────────────────────────────────────────────────

static gboolean match_all(GtkEntryCompletion *completion, const char *key, GtkTreeIter *iter, gpointer data) {
    (void)completion;
    (void)key;
    (void)iter;
    (void)data;
    return TRUE;
}

static void suggest_reset(App *app) {
    if (app->suggest != NULL) suggest_client_cancel(app->suggest);
    if (app->suggest_words != NULL) {
        g_ptr_array_unref(app->suggest_words);
        app->suggest_words = NULL;
    }
    g_clear_pointer(&app->suggest_words_text, g_free);
}

static void refill_completion(App *app, const char *text) {
    gtk_list_store_clear(app->completion_model);
    if (text == NULL) return;
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0] == '\0') {
        g_free(trimmed);
        return;
    }
    // An e-mail address with a slipped domain gets a corrected row at the
    // top; picking it puts the corrected address in the field.
    if (strchr(trimmed, '@') != NULL && strchr(trimmed, ' ') == NULL) {
        char *fixed = email_typo_suggest(trimmed);
        if (fixed != NULL) {
            GtkTreeIter iter;
            gtk_list_store_append(app->completion_model, &iter);
            gtk_list_store_set(app->completion_model, &iter, 0, fixed, 1,
                               "Did you mean \xe2\x80\xa6?", -1);
            g_free(fixed);
        }
    }
    // Commands offered while typing; selecting one puts its title in the
    // field, which Return then runs.
    if (app->settings->omnibox_commands) {
        GPtrArray *ids = omnibox_command_suggest(trimmed, 4);
        for (guint i = 0; i < ids->len; i++) {
            const OmniCommand *cmd = omnibox_command_find(g_ptr_array_index(ids, i));
            if (cmd == NULL) continue;
            GtkTreeIter iter;
            gtk_list_store_append(app->completion_model, &iter);
            gtk_list_store_set(app->completion_model, &iter, 0, cmd->title, 1, "Command", -1);
        }
        g_ptr_array_unref(ids);
    }
    GPtrArray *history = suggest_rows_new();
    GPtrArray *rows = history_suggest(app->history, trimmed, SUGGESTIONS);
    for (guint i = 0; i < rows->len; i++) {
        HistoryEntry *e = g_ptr_array_index(rows, i);
        g_ptr_array_add(history, suggest_row_new(e->url, e->title, SUGGEST_SOURCE_HISTORY));
    }
    history_entries_free(rows);
    GPtrArray *marks = suggest_rows_new();
    GPtrArray *bookmarks = bookmarks_suggest(app->bookmarks, trimmed, SUGGESTIONS);
    for (guint i = 0; i < bookmarks->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks, i);
        g_ptr_array_add(marks, suggest_row_new(b->url, b->title, SUGGEST_SOURCE_BOOKMARK));
    }
    bookmarks_entries_free(bookmarks);
    GPtrArray *engine = NULL;
    if (app->suggest_words != NULL && app->suggest_words_text != NULL &&
        g_strcmp0(app->suggest_words_text, trimmed) == 0) {
        engine = app->suggest_words;
    }
    GPtrArray *merged = suggest_merge(trimmed, history, marks, engine, SUGGESTIONS);
    for (guint i = 0; i < merged->len; i++) {
        SuggestRow *row = g_ptr_array_index(merged, i);
        char *shown = idn_display_url(row->text);
        GtkTreeIter iter;
        gtk_list_store_append(app->completion_model, &iter);
        gtk_list_store_set(app->completion_model, &iter, 0, shown ? shown : row->text, 1, row->title, -1);
        g_free(shown);
    }
    g_ptr_array_unref(merged);
    g_ptr_array_unref(history);
    g_ptr_array_unref(marks);
    g_free(trimmed);
}

static void on_engine_suggestions(GPtrArray *words, const char *asked, gpointer data) {
    App *app = data;
    if (!app->settings->suggest || app->active == NULL || app->active->is_private || !entry_shown(app)) {
        g_ptr_array_unref(words);
        return;
    }
    const char *text = gtk_editable_get_text(GTK_EDITABLE(app->entry));
    char *trimmed = g_strstrip(g_strdup(text ? text : ""));
    if (g_strcmp0(trimmed, asked) != 0) {
        g_free(trimmed);
        g_ptr_array_unref(words);
        return;
    }
    g_free(trimmed);
    if (app->suggest_words != NULL) g_ptr_array_unref(app->suggest_words);
    app->suggest_words = words;
    g_free(app->suggest_words_text);
    app->suggest_words_text = g_strdup(asked);
    refill_completion(app, text);
    // GtkEntryCompletion listens to its inner text widget's "changed" signal
    // and only opens the popup from there. Nudge that signal so asynchronously
    // filled rows appear, without asking the engine again.
    GtkWidget *inner = gtk_widget_get_first_child(GTK_WIDGET(app->entry));
    app->suppress_entry_changed = TRUE;
    if (inner != NULL && g_signal_lookup("changed", G_OBJECT_TYPE(inner)) != 0) {
        g_signal_emit_by_name(inner, "changed");
    } else {
        g_signal_emit_by_name(app->entry, "changed");
    }
    app->suppress_entry_changed = FALSE;
    gtk_entry_completion_complete(app->completion);
}

static const char *suggest_testing_endpoint(void) {
    const char *testing = g_getenv("SEARCH_TESTING");
    const char *test = g_getenv("SEARCH_TEST_SUGGEST_URL");
    if (testing != NULL && testing[0] != '\0' && test != NULL && test[0] != '\0') return test;
    return NULL;
}

static void ask_engine_suggestions(App *app, const char *text) {
    if (app->suggest == NULL || !app->settings->suggest || app->active == NULL ||
        app->active->is_private || !entry_shown(app)) {
        return;
    }
    char *trimmed = g_strstrip(g_strdup(text ? text : ""));
    if (trimmed[0] == '\0' || !suggest_sendable(trimmed)) {
        g_free(trimmed);
        return;
    }
    const char *endpoint = suggest_testing_endpoint();
    if (endpoint == NULL) endpoint = suggest_endpoint_for_engine(app->settings->engine);
    if (endpoint != NULL) {
        suggest_client_ask(app->suggest, trimmed, endpoint, on_engine_suggestions, app);
    }
    g_free(trimmed);
}

static gboolean complete_popup_idle(gpointer data) {
    App *app = data;
    if (entry_shown(app) && app->completion != NULL) gtk_entry_completion_complete(app->completion);
    return G_SOURCE_REMOVE;
}

static void refresh_suggestions(App *app, const char *text) {
    suggest_reset(app);
    refill_completion(app, text);
    ask_engine_suggestions(app, text);
    // GtkEntryCompletion only opens its popup cleanly after the changed
    // signal has been handled.
    g_idle_add(complete_popup_idle, app);
}

static void on_entry_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    if (app->suppress_entry_changed) return;
    refresh_suggestions(app, gtk_editable_get_text(editable));
}

static void on_entry_activate(GtkEntry *entry, gpointer data) {
    App *app = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(entry));
    if (app->settings->omnibox_commands) {
        const char *cmd = omnibox_command_match(text);
        if (cmd != NULL) {
            char *action = g_strdup(cmd);
            hide_entry(app);
            menu_perform(app, action, NULL);
            menu_refresh(app);
            g_free(action);
            return;
        }
    }
    char *keyword_url = keyword_expand(text, app->keywords, NULL);
    char *url = keyword_url ? keyword_url
                            : address_url_from_text(text, settings_engine_template(app->settings->engine));
    if (url == NULL) return;
    if (app->settings->clean_links && (g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://"))) {
        char *clean = clean_link(url);
        g_free(url);
        url = clean;
    }
    if (app->active) {
        app->active->newtab = FALSE;
        hide_entry(app);
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(app->active->view), url);
    }
    g_free(url);
}

// ── find in page ────────────────────────────────────────────────────────────

static gboolean find_open(App *app) {
    return gtk_revealer_get_reveal_child(GTK_REVEALER(app->find_revealer));
}

static void update_find_label(App *app) {
    char *label = find_state_label(&app->find);
    gtk_label_set_text(app->find_label, label);
    g_free(label);
}

static void find_clear_markers(App *app) {
    if (app->active == NULL) return;
    webkit_web_view_evaluate_javascript(
        WEBKIT_WEB_VIEW(app->active->view),
        "(window.__searchFindMarkers && window.__searchFindMarkers.clear())", -1, NULL, NULL, NULL,
        NULL, NULL);
}

static void on_counted_matches(WebKitFindController *fc, guint count, gpointer data) {
    (void)fc;
    Tab *tab = data;
    if (tab != tab->app->active) return;
    find_state_set_total(&tab->app->find, count);
    update_find_label(tab->app);
}

static void open_find(App *app) {
    if (app->active == NULL) return;
    find_state_reset(&app->find);
    gtk_label_set_text(app->find_label, "");
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->find_revealer), TRUE);
    gtk_editable_set_text(GTK_EDITABLE(app->find_entry), "");
    gtk_widget_grab_focus(GTK_WIDGET(app->find_entry));
    menu_refresh(app);
}

static void close_find(App *app) {
    if (!find_open(app)) return;
    if (app->active) {
        WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(app->active->view));
        webkit_find_controller_search_finish(fc);
        find_clear_markers(app);
    }
    find_state_reset(&app->find);
    gtk_label_set_text(app->find_label, "");
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->find_revealer), FALSE);
    if (app->active) gtk_widget_grab_focus(app->active->view);
    menu_refresh(app);
}

static void on_find_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    if (app->active == NULL) return;
    const char *text = gtk_editable_get_text(editable);
    WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(app->active->view));
    find_state_begin_search(&app->find);
    gtk_label_set_text(app->find_label, "");
    if (text[0] == '\0') {
        webkit_find_controller_search_finish(fc);
        find_clear_markers(app);
        return;
    }
    guint32 options = WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND;
    webkit_find_controller_search(fc, text, options, G_MAXUINT);
    webkit_find_controller_count_matches(fc, text, options, G_MAXUINT);
    char *quoted = translate_json_quote(text);
    char *script = g_strdup_printf(
        "(window.__searchFindMarkers && window.__searchFindMarkers.set(%s))", quoted);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(app->active->view), script, -1, NULL, NULL,
                                        NULL, NULL, NULL);
    g_free(script);
    g_free(quoted);
}

static void find_step(App *app, gboolean previous) {
    if (app->active == NULL) return;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(app->find_entry));
    if (text == NULL || text[0] == '\0') return;
    WebKitFindController *fc = webkit_web_view_get_find_controller(WEBKIT_WEB_VIEW(app->active->view));
    if (previous) webkit_find_controller_search_previous(fc);
    else webkit_find_controller_search_next(fc);
    if (app->find.total > 0) {
        if (previous) find_state_prev(&app->find);
        else find_state_next(&app->find);
        update_find_label(app);
    }
    webkit_web_view_evaluate_javascript(
        WEBKIT_WEB_VIEW(app->active->view),
        previous ? "(window.__searchFindMarkers && window.__searchFindMarkers.prev())"
                 : "(window.__searchFindMarkers && window.__searchFindMarkers.next())",
        -1, NULL, NULL, NULL, NULL, NULL);
}

static void on_find_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    find_step(data, FALSE);
}

// ── zoom and reader mode ────────────────────────────────────────────────────

static void apply_zoom_tab(App *app, Tab *tab, double zoom) {
    if (tab == NULL) return;
    if (zoom < 0.25) zoom = 0.25;
    if (zoom > 5.0) zoom = 5.0;
    tab->zoom = zoom;
    webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(tab->view), zoom);
    char *host = host_of(tab_url(tab));
    if (privacy_persist_zoom(tab->is_private, host)) {
        zoom_set(app->zooms, host, zoom);
    }
    g_free(host);
}

static void apply_zoom(App *app, double zoom) {
    if (app->active == NULL) return;
    apply_zoom_tab(app, app->active, zoom);
}

// Ctrl + wheel zooms the page like the keyboard shortcuts and remembers the
// level per site.
static gboolean on_view_wheel_scroll(GtkEventControllerScroll *controller, double dx, double dy,
                                     gpointer data) {
    (void)dx;
    Tab *tab = data;
    if (tab == NULL || tab->view == NULL || dy == 0.0) return FALSE;
    GdkModifierType state =
        gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(controller));
    if ((state & GDK_CONTROL_MASK) == 0) return FALSE;
    apply_zoom_tab(tab->app, tab, tab->zoom * (dy < 0 ? 1.1 : 1.0 / 1.1));
    return TRUE;
}

static void apply_reader_options(App *app) {
    if (app == NULL || app->active == NULL || app->active->view == NULL) return;
    char *script = reading_reader_update_script(
        app->settings->reader_font_size, app->settings->reader_line_width,
        settings_reader_theme_name(app->settings->reader_theme));
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(app->active->view), script, -1, NULL, NULL,
                                        NULL, NULL, NULL);
    g_free(script);
}

typedef struct {
    App *app;
    Tab *tab;
} ReaderApplyCtx;

static void on_reader_applied(GObject *source, GAsyncResult *res, gpointer data) {
    ReaderApplyCtx *ctx = data;
    App *app = ctx->app;
    Tab *tab = ctx->tab;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    gboolean ok = TRUE;
    if (error != NULL || value == NULL) {
        ok = FALSE;
        if (error != NULL) g_error_free(error);
        if (value != NULL) g_object_unref(value);
    } else {
        if (jsc_value_is_boolean(value)) ok = jsc_value_to_boolean(value);
        else if (jsc_value_is_undefined(value) || jsc_value_is_null(value)) ok = FALSE;
        g_object_unref(value);
    }
    if (tab_still_open(app, tab)) {
        if (!ok && tab->reader) {
            tab->reader = FALSE;
            if (app->active == tab) menu_refresh(app);
        } else if (ok && app->active == tab && app->panel_mode == PANEL_OUTLINE &&
                   gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer))) {
            request_outline(app);
        }
    }
    g_free(ctx);
}

static void toggle_reader(App *app) {
    if (app->active == NULL) return;
    Tab *tab = app->active;
    const char *uri = tab_url(tab);
    if (uri == NULL || !(g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://"))) return;
    if (tab->reader) {
        tab->reader = FALSE;
        webkit_web_view_reload(WEBKIT_WEB_VIEW(tab->view));
        menu_refresh(app);
        return;
    }
    if (app->reader_js == NULL) return;
    tab->reader = TRUE;
    char *script = reading_reader_script(app->reader_js, app->settings->reader_font_size,
                                         app->settings->reader_line_width,
                                         settings_reader_theme_name(app->settings->reader_theme));
    ReaderApplyCtx *ctx = g_new0(ReaderApplyCtx, 1);
    ctx->app = app;
    ctx->tab = tab;
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL, NULL,
                                        on_reader_applied, ctx);
    g_free(script);
    gtk_widget_grab_focus(tab->view);
    menu_refresh(app);
}

// ── bookmarks, history and downloads panels ─────────────────────────────────

static void on_panel_menu_open(GtkButton *button, gpointer data) {
    App *app = data;
    const char *url = g_object_get_data(G_OBJECT(button), "search-panel-url");
    popdown_from(GTK_WIDGET(button));
    if (url == NULL) return;
    char *copy = g_strdup(url);
    close_panel(app);
    app_open_tab(app, copy);
    g_free(copy);
}

static void on_panel_menu_open_private(GtkButton *button, gpointer data) {
    App *app = data;
    const char *url = g_object_get_data(G_OBJECT(button), "search-panel-url");
    popdown_from(GTK_WIDGET(button));
    if (url == NULL) return;
    char *copy = g_strdup(url);
    close_panel(app);
    open_private_tab(app, app->active_space, copy, NULL);
    g_free(copy);
}

static void on_panel_row_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    GtkWidget *row = data;
    App *app = g_object_get_data(G_OBJECT(row), "app");
    const char *url = g_object_get_data(G_OBJECT(row), "url");
    if (app == NULL || url == NULL) return;
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    GtkWidget *b_new = gtk_button_new_with_label("Open in New Tab");
    GtkWidget *b_priv = gtk_button_new_with_label("Open in Private Tab");
    GtkWidget *b_arr[] = {b_new, b_priv};
    void (*cbs[])(GtkButton *, gpointer) = {on_panel_menu_open, on_panel_menu_open_private};
    for (int i = 0; i < 2; i++) {
        gtk_widget_set_focusable(b_arr[i], TRUE);
        g_object_set_data_full(G_OBJECT(b_arr[i]), "search-panel-url", g_strdup(url), g_free);
        g_signal_connect(b_arr[i], "clicked", G_CALLBACK(cbs[i]), app);
        gtk_box_append(GTK_BOX(box), b_arr[i]);
    }
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, row);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static GtkListBoxRow *panel_row_new_indented(App *app, const char *title, const char *subtitle,
                                            const char *url, int indent) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "panel-row");
    if (indent > 0) gtk_widget_set_margin_start(box, indent * 12);
    GtkWidget *texts = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(texts, TRUE);
    GtkWidget *tl = gtk_label_new(title && title[0] ? title : (url ? url : ""));
    gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
    gtk_widget_add_css_class(tl, "panel-row-title");
    GtkWidget *sl = gtk_label_new(subtitle ? subtitle : "");
    gtk_label_set_ellipsize(GTK_LABEL(sl), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(sl), 0.0f);
    gtk_widget_add_css_class(sl, "panel-row-url");
    gtk_box_append(GTK_BOX(texts), tl);
    gtk_box_append(GTK_BOX(texts), sl);
    gtk_box_append(GTK_BOX(box), texts);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data_full(G_OBJECT(row), "url", url ? g_strdup(url) : NULL, g_free);
    g_object_set_data(G_OBJECT(row), "app", app);
    if (url) {
        GtkGesture *rc = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
        g_signal_connect(rc, "pressed", G_CALLBACK(on_panel_row_right_click), row);
        gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(rc));
    }
    gtk_list_box_append(app->panel_rows, row);
    return GTK_LIST_BOX_ROW(row);
}

static GtkListBoxRow *panel_row_new(App *app, const char *title, const char *subtitle, const char *url) {
    return panel_row_new_indented(app, title, subtitle, url, 0);
}

static void panel_add_empty(App *app, const char *text) {
    GtkWidget *label = gtk_label_new(text);
    gtk_widget_add_css_class(label, "panel-empty");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_list_box_append(app->panel_rows, label);
}

static void on_panel_row_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list;
    App *app = data;
    gpointer outline_data = g_object_get_data(G_OBJECT(row), "outline-index");
    if (outline_data != NULL && app->panel_mode == PANEL_OUTLINE && app->active != NULL) {
        int index = GPOINTER_TO_INT(outline_data) - 1;
        if (index >= 0) {
            char *script = g_strdup_printf("(window.__searchOutline && window.__searchOutline.jump(%d))",
                                           index);
            webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(app->active->view), script, -1,
                                                NULL, NULL, NULL, NULL, NULL);
            g_free(script);
            gtk_widget_grab_focus(app->active->view);
        }
        return;
    }
    DownloadItem *item = g_object_get_data(G_OBJECT(row), "download");
    if (item != NULL) {
        if (item->info.done) open_download_file(item);
        return;
    }
    const char *url = g_object_get_data(G_OBJECT(row), "url");
    if (url) {
        char *copy = g_strdup(url);
        close_panel(app);
        app_open_tab(app, copy);
        g_free(copy);
    }
}

static GtkWidget *panel_action_new(App *app, const char *label, const char *tooltip,
                                   const char *url, const char *folder) {
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(btn, "panel-row-action");
    gtk_widget_set_focusable(btn, TRUE);
    gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(btn, tooltip);
    g_object_set_data(G_OBJECT(btn), "bm-app", app);
    if (url) g_object_set_data_full(G_OBJECT(btn), "bm-url", g_strdup(url), g_free);
    if (folder) g_object_set_data_full(G_OBJECT(btn), "bm-folder", g_strdup(folder), g_free);
    return btn;
}

static void bm_set_data(GtkWidget *widget, App *app, const char *url, const char *folder) {
    g_object_set_data(G_OBJECT(widget), "bm-app", app);
    if (url) g_object_set_data_full(G_OBJECT(widget), "bm-url", g_strdup(url), g_free);
    if (folder) g_object_set_data_full(G_OBJECT(widget), "bm-folder", g_strdup(folder), g_free);
}

static void on_bm_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data);
static void open_bookmark_context_menu(App *app, GtkWidget *anchor, const char *url);
static void open_folder_context_menu(App *app, GtkWidget *anchor, const char *folder);
static void open_move_popover(App *app, GtkWidget *anchor, const char *url);
static void on_bm_move_popover_clicked(GtkButton *button, gpointer data);

static void attach_right_click(GtkWidget *widget, gpointer data) {
    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), GDK_BUTTON_SECONDARY);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_bm_right_click), data);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(rc));
}

static GtkWidget *bm_popover_new(GtkWidget *anchor, GtkWidget **box_out) {
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, anchor);
    *box_out = box;
    return pop;
}

static GtkWidget *bm_menu_button(const char *label, App *app, const char *url, const char *folder, GCallback cb) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_set_focusable(b, TRUE);
    g_object_set_data(G_OBJECT(b), "bm-app", app);
    if (url) g_object_set_data_full(G_OBJECT(b), "bm-url", g_strdup(url), g_free);
    if (folder) g_object_set_data_full(G_OBJECT(b), "bm-folder", g_strdup(folder), g_free);
    g_signal_connect(b, "clicked", cb, NULL);
    return b;
}

static int folder_depth(const char *path) {
    int depth = 0;
    for (const char *p = path ? path : ""; *p; p++) {
        if (*p == '/') depth++;
    }
    return depth;
}

static const char *folder_leaf(const char *path) {
    const char *slash = strrchr(path ? path : "", '/');
    return slash ? slash + 1 : (path ? path : "");
}

static char *bm_find_title(Bookmarks *bookmarks, const char *url) {
    GPtrArray *all = bookmarks_all(bookmarks);
    char *title = NULL;
    for (guint i = 0; i < all->len; i++) {
        Bookmark *b = g_ptr_array_index(all, i);
        if (strcmp(b->url, url) == 0) {
            title = g_strdup(b->title);
            break;
        }
    }
    bookmarks_entries_free(all);
    return title;
}

static char *bm_find_folder(Bookmarks *bookmarks, const char *url) {
    GPtrArray *all = bookmarks_all(bookmarks);
    char *folder = NULL;
    for (guint i = 0; i < all->len; i++) {
        Bookmark *b = g_ptr_array_index(all, i);
        if (strcmp(b->url, url) == 0) {
            folder = g_strdup(b->folder);
            break;
        }
    }
    bookmarks_entries_free(all);
    return folder;
}

// ── a small text prompt (rename, new folder, move to folder) ────────────────

typedef struct {
    App *app;
    char *key;
    BmPromptCb cb;
    GtkWidget *window;
    GtkEntry *entry;
} BmPrompt;

static void bm_prompt_free(gpointer data) {
    BmPrompt *p = data;
    g_free(p->key);
    g_free(p);
}

static void bm_prompt_commit(BmPrompt *p) {
    char *text = g_strdup(gtk_editable_get_text(GTK_EDITABLE(p->entry)));
    char *key = p->key ? g_strdup(p->key) : NULL;
    App *app = p->app;
    BmPromptCb cb = p->cb;
    gtk_window_destroy(GTK_WINDOW(p->window));
    cb(app, text, key);
    g_free(text);
    g_free(key);
}

static void on_bm_prompt_save(GtkButton *button, gpointer data) {
    (void)button;
    bm_prompt_commit(data);
}

static void on_bm_prompt_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    bm_prompt_commit(data);
}

static void on_bm_prompt_cancel(GtkButton *button, gpointer data) {
    (void)button;
    BmPrompt *p = data;
    gtk_window_destroy(GTK_WINDOW(p->window));
}

static void open_bookmark_prompt(App *app, const char *title, const char *hint, const char *initial,
                                 const char *ok_label, BmPromptCb cb, const char *key) {
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 420, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    BmPrompt *p = g_new0(BmPrompt, 1);
    p->app = app;
    p->key = key ? g_strdup(key) : NULL;
    p->cb = cb;
    p->window = win;
    g_object_set_data_full(G_OBJECT(win), "bm-prompt", p, bm_prompt_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    if (hint) {
        GtkWidget *hl = gtk_label_new(hint);
        gtk_label_set_xalign(GTK_LABEL(hl), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(hl), TRUE);
        gtk_widget_add_css_class(hl, "hint");
        gtk_box_append(GTK_BOX(box), hl);
    }
    p->entry = GTK_ENTRY(gtk_entry_new());
    gtk_editable_set_text(GTK_EDITABLE(p->entry), initial ? initial : "");
    g_signal_connect(p->entry, "activate", G_CALLBACK(on_bm_prompt_activate), p);
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(p->entry));

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_bm_prompt_cancel), p);
    GtkWidget *save = gtk_button_new_with_label(ok_label ? ok_label : "Save");
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_bm_prompt_save), p);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_set_default_widget(GTK_WINDOW(win), save);
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_grab_focus(GTK_WIDGET(p->entry));
}

// ── bookmark and folder actions ─────────────────────────────────────────────

static void bm_rename_commit(App *app, const char *text, const char *key) {
    char *title = g_strstrip(g_strdup(text ? text : ""));
    if (title[0] && key) bookmarks_rename(app->bookmarks, key, title);
    g_free(title);
    bookmarks_ui_refresh(app);
}

static void bm_folder_rename_commit(App *app, const char *text, const char *key) {
    if (key) bookmarks_folder_rename(app->bookmarks, key, text ? text : "");
    bookmarks_ui_refresh(app);
}

static void bm_new_folder_commit(App *app, const char *text, const char *key) {
    (void)key;
    if (text && text[0]) bookmarks_folder_add(app->bookmarks, text);
    bookmarks_ui_refresh(app);
}

static void bm_new_subfolder_commit(App *app, const char *text, const char *key) {
    if (text == NULL || key == NULL) return;
    char *name = g_strstrip(g_strdup(text));
    if (name[0]) {
        char *path = key[0] ? g_strdup_printf("%s/%s", key, name) : g_strdup(name);
        bookmarks_folder_add(app->bookmarks, path);
        g_free(path);
    }
    g_free(name);
    bookmarks_ui_refresh(app);
}

static void bm_move_commit(App *app, const char *text, const char *key) {
    if (key) bookmarks_move_to_folder(app->bookmarks, key, text ? text : "");
    bookmarks_ui_refresh(app);
}

static void bm_move_new_folder_commit(App *app, const char *text, const char *key) {
    if (key && text && text[0]) bookmarks_move_to_folder(app->bookmarks, key, text);
    bookmarks_ui_refresh(app);
}

static void open_folder_in_tabs(App *app, const char *folder) {
    GPtrArray *marks = bookmarks_in_folder(app->bookmarks, folder, TRUE);
    for (guint i = 0; i < marks->len; i++) {
        Bookmark *b = g_ptr_array_index(marks, i);
        if (app->active_space == NULL) {
            app_open_tab(app, b->url);
        } else {
            app_open_tab_ex(app, app->active_space, b->url, FALSE, NULL, FALSE, i > 0, NULL);
        }
    }
    bookmarks_entries_free(marks);
}

static void on_bm_open_new(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    app_open_tab(app, copy);
    g_free(copy);
}

static void on_bm_open_private(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    app_open_tab_ex(app, app->active_space, copy, FALSE, NULL, TRUE, FALSE, NULL);
    g_free(copy);
}

static void on_bm_open_split(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    if (app->active != NULL) open_link_tab(app, app->active, copy, FALSE, TRUE);
    else app_open_tab(app, copy);
    g_free(copy);
}

static void on_bm_delete_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    bookmarks_remove(app->bookmarks, copy);
    g_free(copy);
    bookmarks_ui_refresh(app);
}

static void on_bm_rename_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    char *title = bm_find_title(app->bookmarks, copy);
    open_bookmark_prompt(app, "Rename Bookmark", "Title shown in the bar and the panel.", title ? title : "",
                         "Rename", bm_rename_commit, copy);
    g_free(title);
    g_free(copy);
}

static void on_bm_move_dialog_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    char *folder = bm_find_folder(app->bookmarks, copy);
    open_bookmark_prompt(app, "Move to Folder", "Folder path; empty for the top level, A/B for nested folders.",
                         folder ? folder : "", "Move", bm_move_commit, copy);
    g_free(folder);
    g_free(copy);
}

static void on_bm_up_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app && url && bookmarks_shift(app->bookmarks, url, -1)) bookmarks_ui_refresh(app);
}

static void on_bm_down_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app && url && bookmarks_shift(app->bookmarks, url, 1)) bookmarks_ui_refresh(app);
}

static void on_bm_move_popover_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app && url) open_move_popover(app, GTK_WIDGET(button), url);
}

static void on_bm_move_choice_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app == NULL || url == NULL) return;
    char *u = g_strdup(url);
    char *f = g_strdup(folder ? folder : "");
    popdown_from(GTK_WIDGET(button));
    bookmarks_move_to_folder(app->bookmarks, u, f);
    g_free(u);
    g_free(f);
    bookmarks_ui_refresh(app);
}

static void on_bm_move_new_folder_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(button), "bm-url");
    if (app == NULL || url == NULL) return;
    char *copy = g_strdup(url);
    popdown_from(GTK_WIDGET(button));
    open_bookmark_prompt(app, "New Folder", "The bookmark moves into this new folder.", "",
                         "Create & Move", bm_move_new_folder_commit, copy);
    g_free(copy);
}

static void on_bm_sort_choice(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    if (app == NULL) return;
    BookmarkSort sort = (BookmarkSort)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "bm-sort"));
    popdown_from(GTK_WIDGET(button));
    bookmarks_sort(app->bookmarks, NULL, sort);
    bookmarks_ui_refresh(app);
}

static void on_bm_export_choice(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    if (app == NULL) return;
    gboolean html = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "bm-html")) != 0;
    popdown_from(GTK_WIDGET(button));
    start_bookmark_export(app, html);
}

static void on_bm_export_downloads_choice(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    if (app == NULL) return;
    gboolean html = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "bm-html")) != 0;
    popdown_from(GTK_WIDGET(button));
    export_bookmarks_direct(app, html);
}

static void on_bm_folder_open_all(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app == NULL || folder == NULL) return;
    char *copy = g_strdup(folder);
    popdown_from(GTK_WIDGET(button));
    open_folder_in_tabs(app, copy);
    g_free(copy);
}

static void on_bm_folder_rename_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app == NULL || folder == NULL) return;
    char *copy = g_strdup(folder);
    popdown_from(GTK_WIDGET(button));
    open_bookmark_prompt(app, "Rename Folder", "New name for this folder.", folder_leaf(copy),
                         "Rename", bm_folder_rename_commit, copy);
    g_free(copy);
}

static void on_bm_folder_delete_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app == NULL || folder == NULL) return;
    char *copy = g_strdup(folder);
    popdown_from(GTK_WIDGET(button));
    bookmarks_folder_remove(app->bookmarks, copy);
    g_free(copy);
    bookmarks_ui_refresh(app);
}

static void on_bm_folder_subfolder_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app == NULL || folder == NULL) return;
    char *copy = g_strdup(folder);
    popdown_from(GTK_WIDGET(button));
    char *hint = g_strdup_printf("Name of the new folder inside \"%s\".", folder_leaf(copy));
    open_bookmark_prompt(app, "New Subfolder", hint, "", "Create", bm_new_subfolder_commit, copy);
    g_free(hint);
    g_free(copy);
}

static void on_bm_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    GtkWidget *widget = data;
    App *app = g_object_get_data(G_OBJECT(widget), "bm-app");
    const char *url = g_object_get_data(G_OBJECT(widget), "bm-url");
    const char *folder = g_object_get_data(G_OBJECT(widget), "bm-folder");
    if (app == NULL) return;
    if (url != NULL) {
        open_bookmark_context_menu(app, widget, url);
    } else if (folder != NULL) {
        open_folder_context_menu(app, widget, folder);
    }
}

static void open_bookmark_context_menu(App *app, GtkWidget *anchor, const char *url) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    gtk_box_append(GTK_BOX(box), bm_menu_button("Open in New Tab", app, url, NULL, G_CALLBACK(on_bm_open_new)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Open in Private Tab", app, url, NULL, G_CALLBACK(on_bm_open_private)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Open in Split View", app, url, NULL, G_CALLBACK(on_bm_open_split)));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Rename…", app, url, NULL, G_CALLBACK(on_bm_rename_clicked)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Move to Folder…", app, url, NULL, G_CALLBACK(on_bm_move_dialog_clicked)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Delete", app, url, NULL, G_CALLBACK(on_bm_delete_clicked)));
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void open_folder_items_popover(App *app, GtkWidget *anchor, const char *folder) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    GPtrArray *marks = bookmarks_in_folder(app->bookmarks, folder, TRUE);
    if (marks->len == 0) {
        GtkWidget *empty = gtk_label_new("Empty folder");
        gtk_widget_add_css_class(empty, "hint");
        gtk_widget_set_margin_start(empty, 10);
        gtk_widget_set_margin_end(empty, 10);
        gtk_box_append(GTK_BOX(box), empty);
    }
    for (guint i = 0; i < marks->len; i++) {
        Bookmark *b = g_ptr_array_index(marks, i);
        GtkWidget *btn = bm_menu_button(b->title && b->title[0] ? b->title : b->url, app, b->url, NULL,
                                        G_CALLBACK(on_bm_open_new));
        gtk_widget_set_tooltip_text(btn, b->url);
        gtk_box_append(GTK_BOX(box), btn);
    }
    bookmarks_entries_free(marks);
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Open All in Tabs", app, NULL, folder, G_CALLBACK(on_bm_folder_open_all)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Rename Folder…", app, NULL, folder, G_CALLBACK(on_bm_folder_rename_clicked)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Delete Folder", app, NULL, folder, G_CALLBACK(on_bm_folder_delete_clicked)));
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void open_folder_context_menu(App *app, GtkWidget *anchor, const char *folder) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    gtk_box_append(GTK_BOX(box), bm_menu_button("Open All in Tabs", app, NULL, folder, G_CALLBACK(on_bm_folder_open_all)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("New Subfolder…", app, NULL, folder, G_CALLBACK(on_bm_folder_subfolder_clicked)));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Rename Folder…", app, NULL, folder, G_CALLBACK(on_bm_folder_rename_clicked)));
    gtk_box_append(GTK_BOX(box), bm_menu_button("Delete Folder", app, NULL, folder, G_CALLBACK(on_bm_folder_delete_clicked)));
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void open_move_popover(App *app, GtkWidget *anchor, const char *url) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    gtk_box_append(GTK_BOX(box),
                   bm_menu_button("Bookmarks Bar (top level)", app, url, "", G_CALLBACK(on_bm_move_choice_clicked)));
    GPtrArray *folders = bookmarks_folders(app->bookmarks);
    for (guint i = 0; i < folders->len; i++) {
        const char *folder = g_ptr_array_index(folders, i);
        gtk_box_append(GTK_BOX(box),
                       bm_menu_button(folder, app, url, folder, G_CALLBACK(on_bm_move_choice_clicked)));
    }
    bookmarks_strings_free(folders);
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box),
                   bm_menu_button("New Folder…", app, url, NULL, G_CALLBACK(on_bm_move_new_folder_clicked)));
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void open_sort_popover(App *app, GtkWidget *anchor) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    static const struct {
        const char *label;
        BookmarkSort sort;
    } choices[] = {
        {"Sort by Title (A–Z)", BOOKMARK_SORT_TITLE},
        {"Sort by Date (Newest First)", BOOKMARK_SORT_DATE},
        {"Sort by Address (A–Z)", BOOKMARK_SORT_URL},
    };
    for (guint i = 0; i < G_N_ELEMENTS(choices); i++) {
        GtkWidget *b = bm_menu_button(choices[i].label, app, NULL, NULL, G_CALLBACK(on_bm_sort_choice));
        g_object_set_data(G_OBJECT(b), "bm-sort", GINT_TO_POINTER((int)choices[i].sort));
        gtk_box_append(GTK_BOX(box), b);
    }
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void open_export_popover(App *app, GtkWidget *anchor) {
    GtkWidget *box = NULL;
    GtkWidget *pop = bm_popover_new(anchor, &box);
    GtkWidget *html = bm_menu_button("Export as HTML (Netscape)…", app, NULL, NULL, G_CALLBACK(on_bm_export_choice));
    g_object_set_data(G_OBJECT(html), "bm-html", GINT_TO_POINTER(1));
    GtkWidget *ini = bm_menu_button("Export Bookmark File (.ini)…", app, NULL, NULL, G_CALLBACK(on_bm_export_choice));
    g_object_set_data(G_OBJECT(ini), "bm-html", GINT_TO_POINTER(0));
    gtk_box_append(GTK_BOX(box), html);
    gtk_box_append(GTK_BOX(box), ini);
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *html_dl = bm_menu_button("Save HTML to Downloads", app, NULL, NULL,
                                        G_CALLBACK(on_bm_export_downloads_choice));
    g_object_set_data(G_OBJECT(html_dl), "bm-html", GINT_TO_POINTER(1));
    GtkWidget *ini_dl = bm_menu_button("Save Bookmark File to Downloads", app, NULL, NULL,
                                       G_CALLBACK(on_bm_export_downloads_choice));
    g_object_set_data(G_OBJECT(ini_dl), "bm-html", GINT_TO_POINTER(0));
    gtk_box_append(GTK_BOX(box), html_dl);
    gtk_box_append(GTK_BOX(box), ini_dl);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void on_bm_bar_folder_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    const char *folder = g_object_get_data(G_OBJECT(button), "bm-folder");
    if (app && folder) open_folder_items_popover(app, GTK_WIDGET(button), folder);
}

static void on_bm_new_folder_btn(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    open_bookmark_prompt(app, "New Folder", "Folder name; A/B makes a nested folder.", "", "Create",
                         bm_new_folder_commit, NULL);
}

static void on_bm_sort_btn(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    if (app) open_sort_popover(app, GTK_WIDGET(button));
}

static void on_bm_export_btn(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "bm-app");
    if (app) open_export_popover(app, GTK_WIDGET(button));
}

static void on_bm_import_btn(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    start_bookmark_import(app);
}

static void panel_add_bookmark_controls(App *app, GtkListBoxRow *row, const char *url) {
    GtkWidget *box = gtk_list_box_row_get_child(row);
    GtkWidget *up = panel_action_new(app, "\xe2\x86\x91", "Move up", url, NULL);
    g_signal_connect(up, "clicked", G_CALLBACK(on_bm_up_clicked), NULL);
    GtkWidget *down = panel_action_new(app, "\xe2\x86\x93", "Move down", url, NULL);
    g_signal_connect(down, "clicked", G_CALLBACK(on_bm_down_clicked), NULL);
    GtkWidget *move = panel_action_new(app, "\xe2\x86\x92", "Move to Folder", url, NULL);
    g_signal_connect(move, "clicked", G_CALLBACK(on_bm_move_popover_clicked), NULL);
    GtkWidget *rename = panel_action_new(app, "\xe2\x9c\x8e", "Rename", url, NULL);
    g_signal_connect(rename, "clicked", G_CALLBACK(on_bm_rename_clicked), NULL);
    GtkWidget *del = panel_action_new(app, "\xe2\x9c\x95", "Delete", url, NULL);
    g_signal_connect(del, "clicked", G_CALLBACK(on_bm_delete_clicked), NULL);
    gtk_box_append(GTK_BOX(box), up);
    gtk_box_append(GTK_BOX(box), down);
    gtk_box_append(GTK_BOX(box), move);
    gtk_box_append(GTK_BOX(box), rename);
    gtk_box_append(GTK_BOX(box), del);
    bm_set_data(GTK_WIDGET(row), app, url, NULL);
    attach_right_click(GTK_WIDGET(row), row);
}

static GtkListBoxRow *panel_folder_row_new(App *app, const char *folder, int depth) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "panel-row");
    if (depth > 0) gtk_widget_set_margin_start(box, depth * 12);
    GtkWidget *texts = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(texts, TRUE);
    char *title = g_strdup_printf("\xe2\x96\xb8 %s", folder_leaf(folder));
    GtkWidget *tl = gtk_label_new(title);
    g_free(title);
    gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
    gtk_widget_add_css_class(tl, "panel-row-title");
    gtk_box_append(GTK_BOX(texts), tl);
    gtk_box_append(GTK_BOX(box), texts);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_append(app->panel_rows, row);

    GtkWidget *all = panel_action_new(app, "\xe2\x96\xb6", "Open All in Tabs", NULL, folder);
    g_signal_connect(all, "clicked", G_CALLBACK(on_bm_folder_open_all), NULL);
    GtkWidget *rename = panel_action_new(app, "\xe2\x9c\x8e", "Rename Folder", NULL, folder);
    g_signal_connect(rename, "clicked", G_CALLBACK(on_bm_folder_rename_clicked), NULL);
    GtkWidget *del = panel_action_new(app, "\xe2\x9c\x95", "Delete Folder", NULL, folder);
    g_signal_connect(del, "clicked", G_CALLBACK(on_bm_folder_delete_clicked), NULL);
    gtk_box_append(GTK_BOX(box), all);
    gtk_box_append(GTK_BOX(box), rename);
    gtk_box_append(GTK_BOX(box), del);
    bm_set_data(row, app, NULL, folder);
    attach_right_click(row, row);
    return GTK_LIST_BOX_ROW(row);
}

static GtkWidget *panel_add_mark_row(App *app, Bookmark *b, int indent) {
    GtkListBoxRow *row = panel_row_new_indented(app, b->title, b->url, b->url, indent);
    panel_add_bookmark_controls(app, row, b->url);
    return GTK_WIDGET(row);
}

static GtkWidget *panel_row_button(GtkListBoxRow *row, const char *label, const char *tooltip,
                                   const char *css_class) {
    GtkWidget *box = gtk_list_box_row_get_child(row);
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(btn, css_class);
    gtk_widget_set_focusable(btn, TRUE);
    gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
    if (tooltip) gtk_widget_set_tooltip_text(btn, tooltip);
    gtk_box_append(GTK_BOX(box), btn);
    return btn;
}

static void panel_set_status(App *app, const char *text) {
    if (app->panel_status == NULL) return;
    gtk_label_set_text(GTK_LABEL(app->panel_status), text ? text : "");
    gtk_widget_set_visible(app->panel_status, text != NULL && text[0] != '\0');
}

static void on_history_entry_remove(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    const char *url = g_object_get_data(G_OBJECT(button), "url");
    if (app && url) {
        history_remove(app->history, url);
        render_panel(app);
    }
}

static void on_history_host_remove(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    const char *host = g_object_get_data(G_OBJECT(button), "host");
    if (app && host) {
        guint removed = history_remove_host(app->history, host);
        char *msg = g_strdup_printf("Removed %u %s from %s", removed, removed == 1 ? "entry" : "entries", host);
        panel_set_status(app, msg);
        g_free(msg);
        render_panel(app);
    }
}

static void on_history_clear_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    if (app == NULL) return;
    guint removed = history_clear(app->history);
    char *msg = g_strdup_printf("Cleared %u %s", removed, removed == 1 ? "entry" : "entries");
    panel_set_status(app, msg);
    g_free(msg);
    render_panel(app);
}

typedef struct {
    App *app;
    gboolean html;
} HistoryExportCtx;

typedef void (*SaveDialogDone)(const char *path, gpointer data);

typedef struct {
    App *app;
    GtkWidget *window;
    GtkWidget *name_entry;
    GtkWidget *folder_entry;
    SaveDialogDone done;
    gpointer data;
    gboolean remember_folder;
    gboolean answered;
} SaveDialog;

static void save_dialog_closed(GtkWindow *window, gpointer data) {
    (void)window;
    SaveDialog *sd = data;
    if (!sd->answered && sd->done != NULL) sd->done(NULL, sd->data);
}

static void save_dialog_free(gpointer data) {
    SaveDialog *sd = data;
    g_free(sd);
}

static void save_dialog_save(GtkButton *button, gpointer data) {
    (void)button;
    SaveDialog *sd = data;
    App *app = sd->app;
    char *folder = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(sd->folder_entry))));
    char *name = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(sd->name_entry))));
    if (folder[0] == '\0') {
        const char *docs = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
        g_free(folder);
        folder = g_strdup(docs ? docs : g_get_home_dir());
    }
    if (name[0] == '\0') {
        g_free(name);
        name = g_strdup("download");
    }
    g_mkdir_with_parents(folder, 0700);
    char *path = g_build_filename(folder, name, NULL);
    if (sd->remember_folder) {
        g_free(app->settings->last_download_dir);
        app->settings->last_download_dir = g_strdup(folder);
        settings_save(app->settings);
    }
    SaveDialogDone done = sd->done;
    gpointer payload = sd->data;
    sd->answered = TRUE;
    gtk_window_destroy(GTK_WINDOW(sd->window));
    if (done) done(path, payload);
    g_free(path);
    g_free(name);
    g_free(folder);
}

static void save_dialog_cancel(GtkButton *button, gpointer data) {
    (void)button;
    SaveDialog *sd = data;
    SaveDialogDone done = sd->done;
    gpointer payload = sd->data;
    sd->answered = TRUE;
    sd->done = NULL;
    gtk_window_destroy(GTK_WINDOW(sd->window));
    if (done) done(NULL, payload);
}

static void save_dialog_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    save_dialog_save(NULL, data);
}

static gboolean save_dialog_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape) {
        SaveDialog *sd = data;
        save_dialog_cancel(NULL, sd);
        return TRUE;
    }
    return FALSE;
}

static void save_dialog_run(App *app, const char *title, const char *initial_name, const char *initial_folder,
                            gboolean remember_folder, SaveDialogDone done, gpointer data) {
    SaveDialog *sd = g_new0(SaveDialog, 1);
    sd->app = app;
    sd->done = done;
    sd->data = data;
    sd->remember_folder = remember_folder;
    GtkWidget *dlg = gtk_window_new();
    sd->window = dlg;
    gtk_window_set_title(GTK_WINDOW(dlg), title);
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 440, -1);
    g_object_set_data_full(G_OBJECT(dlg), "save-dialog", sd, save_dialog_free);
    g_signal_connect(dlg, "destroy", G_CALLBACK(save_dialog_closed), sd);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    GtkWidget *flabel = gtk_label_new("Folder");
    gtk_label_set_xalign(GTK_LABEL(flabel), 0.0f);
    gtk_widget_add_css_class(flabel, "heading");
    gtk_box_append(GTK_BOX(box), flabel);
    sd->folder_entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(sd->folder_entry), initial_folder ? initial_folder : "");
    gtk_box_append(GTK_BOX(box), sd->folder_entry);
    GtkWidget *nlabel = gtk_label_new("File name");
    gtk_label_set_xalign(GTK_LABEL(nlabel), 0.0f);
    gtk_widget_add_css_class(nlabel, "heading");
    gtk_box_append(GTK_BOX(box), nlabel);
    sd->name_entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(sd->name_entry), initial_name ? initial_name : "");
    g_signal_connect(sd->name_entry, "activate", G_CALLBACK(save_dialog_activate), sd);
    gtk_box_append(GTK_BOX(box), sd->name_entry);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *save = gtk_button_new_with_label("Save");
    g_signal_connect(cancel, "clicked", G_CALLBACK(save_dialog_cancel), sd);
    g_signal_connect(save, "clicked", G_CALLBACK(save_dialog_save), sd);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(save_dialog_key), sd);
    gtk_widget_add_controller(dlg, keys);
    gtk_window_present(GTK_WINDOW(dlg));
}

static void on_history_export_ready(const char *path, gpointer data) {
    HistoryExportCtx *ctx = data;
    if (path == NULL) {
        g_free(ctx);
        return;
    }
    char *text = ctx->html ? history_export_html(ctx->app->history)
                           : history_export_json(ctx->app->history);
    GError *write_error = NULL;
    if (!g_file_set_contents(path, text, -1, &write_error)) {
        g_warning("search: could not export history to %s: %s", path, write_error->message);
        g_error_free(write_error);
        panel_set_status(ctx->app, "Could not export history");
    } else {
        char *base = g_path_get_basename(path);
        char *msg = g_strdup_printf("Exported %u %s to %s", history_count(ctx->app->history),
                                    history_count(ctx->app->history) == 1 ? "entry" : "entries", base);
        panel_set_status(ctx->app, msg);
        g_free(msg);
        g_free(base);
    }
    g_free(text);
    g_free(ctx);
}

static void start_history_export(App *app, gboolean html) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (dir == NULL) dir = g_get_home_dir();
    HistoryExportCtx *ctx = g_new0(HistoryExportCtx, 1);
    ctx->app = app;
    ctx->html = html;
    save_dialog_run(app, html ? "Export History (HTML)" : "Export History (JSON)",
                    html ? "Search History.html" : "Search History.json", dir, FALSE,
                    on_history_export_ready, ctx);
}

static void on_history_export_json_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    if (app) start_history_export(app, FALSE);
}

static void on_history_export_html_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    if (app) start_history_export(app, TRUE);
}

static void on_download_cancel_clicked(GtkButton *button, gpointer data);
static void on_download_resume_clicked(GtkButton *button, gpointer data);
static void on_download_remove_clicked(GtkButton *button, gpointer data);
static void on_download_open_clicked(GtkButton *button, gpointer data);
static void on_download_show_clicked(GtkButton *button, gpointer data);
static void on_downloads_clear_clicked(GtkButton *button, gpointer data);

static void rebuild_panel_actions(App *app) {
    if (app->panel_actions == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->panel_actions)) != NULL)
        gtk_box_remove(GTK_BOX(app->panel_actions), child);
    panel_set_status(app, NULL);
    if (app->panel_mode == PANEL_HISTORY) {
        GtkWidget *json = gtk_button_new_with_label("Export JSON");
        gtk_widget_add_css_class(json, "panel-action");
        g_object_set_data(G_OBJECT(json), "app", app);
        g_signal_connect(json, "clicked", G_CALLBACK(on_history_export_json_clicked), NULL);
        GtkWidget *html = gtk_button_new_with_label("Export HTML");
        gtk_widget_add_css_class(html, "panel-action");
        g_object_set_data(G_OBJECT(html), "app", app);
        g_signal_connect(html, "clicked", G_CALLBACK(on_history_export_html_clicked), NULL);
        GtkWidget *clear = gtk_button_new_with_label("Clear All");
        gtk_widget_add_css_class(clear, "panel-action");
        g_object_set_data(G_OBJECT(clear), "app", app);
        g_signal_connect(clear, "clicked", G_CALLBACK(on_history_clear_clicked), NULL);
        gtk_box_append(GTK_BOX(app->panel_actions), json);
        gtk_box_append(GTK_BOX(app->panel_actions), html);
        gtk_box_append(GTK_BOX(app->panel_actions), clear);
        gtk_widget_set_visible(app->panel_actions, TRUE);
    } else if (app->panel_mode == PANEL_DOWNLOADS) {
        GtkWidget *clear = gtk_button_new_with_label("Clear List");
        gtk_widget_add_css_class(clear, "panel-action");
        g_object_set_data(G_OBJECT(clear), "app", app);
        g_signal_connect(clear, "clicked", G_CALLBACK(on_downloads_clear_clicked), NULL);
        gtk_box_append(GTK_BOX(app->panel_actions), clear);
        gtk_widget_set_visible(app->panel_actions, TRUE);
    } else {
        gtk_widget_set_visible(app->panel_actions, FALSE);
    }
}

typedef struct {
    App *app;
    Tab *tab;
} OutlineCtx;

static void on_outline_extracted(GObject *source, GAsyncResult *res, gpointer data) {
    OutlineCtx *ctx = data;
    App *app = ctx->app;
    Tab *tab = ctx->tab;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    if (error != NULL || value == NULL) {
        if (error != NULL) g_error_free(error);
        if (value != NULL) g_object_unref(value);
        g_free(ctx);
        return;
    }
    char *text = jsc_value_is_string(value) ? jsc_value_to_string(value) : g_strdup("");
    g_object_unref(value);
    if (tab_still_open(app, tab) && tab == app->active &&
        app->panel_mode == PANEL_OUTLINE &&
        gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer))) {
        outline_free(app->outline);
        app->outline = outline_parse(text);
        render_panel(app);
    }
    g_free(text);
    g_free(ctx);
}

static void request_outline(App *app) {
    if (app == NULL || app->active == NULL || app->active->view == NULL || app->outline_js == NULL) return;
    char *script = g_strdup_printf("%s\n(window.__searchOutline ? window.__searchOutline.extract() : '')",
                                   app->outline_js);
    OutlineCtx *ctx = g_new0(OutlineCtx, 1);
    ctx->app = app;
    ctx->tab = app->active;
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(app->active->view), script, -1, NULL, NULL,
                                        NULL, on_outline_extracted, ctx);
    g_free(script);
}

static void render_panel(App *app) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(app->panel_rows))) != NULL) {
        gtk_list_box_remove(app->panel_rows, child);
    }
    if (app->bookmark_panel_tools != NULL)
        gtk_widget_set_visible(app->bookmark_panel_tools, app->panel_mode == PANEL_BOOKMARKS);
    const char *filter = gtk_editable_get_text(GTK_EDITABLE(app->panel_filter));

    if (app->panel_mode == PANEL_BOOKMARKS) {
        gboolean filtering = filter && filter[0];
        if (filtering) {
            GPtrArray *rows = bookmarks_suggest(app->bookmarks, filter, 500);
            if (rows->len == 0) panel_add_empty(app, "No bookmarks match");
            for (guint i = 0; i < rows->len; i++) {
                Bookmark *b = g_ptr_array_index(rows, i);
                panel_add_mark_row(app, b, 0);
            }
            bookmarks_entries_free(rows);
        } else {
            GPtrArray *folders = bookmarks_folders(app->bookmarks);
            for (guint i = 0; i < folders->len; i++) {
                const char *folder = g_ptr_array_index(folders, i);
                int depth = folder_depth(folder);
                panel_folder_row_new(app, folder, depth);
                GPtrArray *items = bookmarks_in_folder(app->bookmarks, folder, FALSE);
                for (guint j = 0; j < items->len; j++) {
                    Bookmark *b = g_ptr_array_index(items, j);
                    panel_add_mark_row(app, b, depth + 1);
                }
                bookmarks_entries_free(items);
            }
            bookmarks_strings_free(folders);
            GPtrArray *root = bookmarks_in_folder(app->bookmarks, "", FALSE);
            for (guint i = 0; i < root->len; i++) {
                Bookmark *b = g_ptr_array_index(root, i);
                panel_add_mark_row(app, b, 0);
            }
            bookmarks_entries_free(root);
            if (bookmarks_count(app->bookmarks) == 0 && bookmarks_folder_count(app->bookmarks) == 0)
                panel_add_empty(app, "No bookmarks yet");
        }
    } else if (app->panel_mode == PANEL_HISTORY) {
        GPtrArray *rows = history_suggest(app->history, filter ? filter : "", 500);
        if (rows->len == 0) panel_add_empty(app, filter && filter[0] ? "Nothing matches" : "No history yet");
        for (guint i = 0; i < rows->len; i++) {
            HistoryEntry *e = g_ptr_array_index(rows, i);
            GtkListBoxRow *row = panel_row_new(app, e->title, e->url, e->url);
            GtkWidget *del = panel_row_button(row, "\xe2\x9c\x95", "Delete entry", "panel-row-remove");
            g_object_set_data(G_OBJECT(del), "app", app);
            g_object_set_data_full(G_OBJECT(del), "url", g_strdup(e->url), g_free);
            g_signal_connect(del, "clicked", G_CALLBACK(on_history_entry_remove), NULL);
            char *host = history_host(e->url);
            if (host != NULL) {
                GtkWidget *host_btn = panel_row_button(row, "Host", "Delete all entries from this host",
                                                       "panel-row-action");
                g_object_set_data(G_OBJECT(host_btn), "app", app);
                g_object_set_data_full(G_OBJECT(host_btn), "host", host, g_free);
                g_signal_connect(host_btn, "clicked", G_CALLBACK(on_history_host_remove), NULL);
            }
        }
        history_entries_free(rows);
    } else if (app->panel_mode == PANEL_DOWNLOADS) {
        if (app->downloads->len == 0) panel_add_empty(app, "No downloads yet");
        for (guint i = 0; i < app->downloads->len; i++) {
            DownloadItem *item = g_ptr_array_index(app->downloads, i);
            DownloadInfo *info = &item->info;
            char *status;
            if (info->cancelled) {
                status = g_strdup_printf("Cancelled \xe2\x80\x94 %s", info->path ? info->path : "");
            } else if (info->failed) {
                status = g_strdup_printf("Failed \xe2\x80\x94 %s", info->path ? info->path : "");
            } else if (info->done) {
                status = g_strdup_printf("Done \xe2\x80\x94 %s", info->path ? info->path : "");
            } else {
                char *speed = downloads_format_speed(info->speed_bps);
                if (speed) {
                    status = g_strdup_printf("%d%% \xc2\xb7 %s \xe2\x80\x94 %s", info->shown_percent, speed,
                                             info->path ? info->path : "");
                } else {
                    status = g_strdup_printf("%d%% \xe2\x80\x94 %s", info->shown_percent,
                                             info->path ? info->path : "");
                }
                g_free(speed);
            }
            GtkListBoxRow *row = panel_row_new(app, info->name, status, NULL);
            gtk_list_box_row_set_activatable(row, info->done);
            g_object_set_data(G_OBJECT(row), "download", item);
            g_free(status);
            if (download_info_active(info)) {
                GtkWidget *cancel = panel_row_button(row, "Cancel", "Cancel this download", "panel-row-action");
                g_object_set_data(G_OBJECT(cancel), "app", app);
                g_object_set_data(G_OBJECT(cancel), "download", item);
                g_signal_connect(cancel, "clicked", G_CALLBACK(on_download_cancel_clicked), NULL);
            }
            if (info->done) {
                GtkWidget *open = panel_row_button(row, "Open", "Open the downloaded file", "panel-row-action");
                g_object_set_data(G_OBJECT(open), "download", item);
                g_signal_connect(open, "clicked", G_CALLBACK(on_download_open_clicked), NULL);
                GtkWidget *show = panel_row_button(row, "Show", "Show in file manager", "panel-row-action");
                g_object_set_data(G_OBJECT(show), "download", item);
                g_signal_connect(show, "clicked", G_CALLBACK(on_download_show_clicked), NULL);
            } else if ((info->cancelled || info->failed) && info->url && info->url[0]) {
                GtkWidget *resume = panel_row_button(row, info->failed ? "Retry" : "Resume",
                                                     "Start this download again", "panel-row-action");
                g_object_set_data(G_OBJECT(resume), "app", app);
                g_object_set_data(G_OBJECT(resume), "download", item);
                g_signal_connect(resume, "clicked", G_CALLBACK(on_download_resume_clicked), NULL);
            }
            GtkWidget *remove = panel_row_button(row, "\xe2\x9c\x95", "Remove from list", "panel-row-remove");
            g_object_set_data(G_OBJECT(remove), "app", app);
            g_object_set_data(G_OBJECT(remove), "download", item);
            g_signal_connect(remove, "clicked", G_CALLBACK(on_download_remove_clicked), NULL);
        }
    } else if (app->panel_mode == PANEL_OUTLINE) {
        guint shown = 0;
        char *needle = filter && filter[0] ? g_ascii_strdown(filter, -1) : NULL;
        guint count = outline_count(app->outline);
        for (guint i = 0; i < count; i++) {
            const OutlineItem *item = outline_item(app->outline, i);
            if (item == NULL) continue;
            if (needle != NULL) {
                char *low = g_ascii_strdown(item->title, -1);
                gboolean match = strstr(low, needle) != NULL;
                g_free(low);
                if (!match) continue;
            }
            GtkListBoxRow *row = panel_row_new_indented(app, item->title, NULL, NULL, item->level - 1);
            gtk_widget_add_css_class(GTK_WIDGET(row), "outline-row");
            g_object_set_data(G_OBJECT(row), "outline-index", GINT_TO_POINTER(item->index + 1));
            shown++;
        }
        g_free(needle);
        if (shown == 0) panel_add_empty(app, filter && filter[0] ? "No headings match" : "No headings on this page");
    }
}

static void on_panel_filter_changed(GtkEditable *editable, gpointer data) {
    (void)editable;
    render_panel(data);
}

static void toggle_panel(App *app, enum PanelMode mode) {
    if (app->panel_mode == mode && gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer))) {
        close_panel(app);
        return;
    }
    app->panel_mode = mode;
    const char *title = mode == PANEL_BOOKMARKS ? "Bookmarks"
                        : mode == PANEL_HISTORY ? "History"
                        : mode == PANEL_OUTLINE ? "Outline"
                                                : "Downloads";
    gtk_label_set_text(GTK_LABEL(app->panel_title), title);
    gtk_editable_set_text(GTK_EDITABLE(app->panel_filter), "");
    rebuild_panel_actions(app);
    if (mode == PANEL_OUTLINE) request_outline(app);
    render_panel(app);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->panel_revealer), TRUE);
    menu_refresh(app);
}

static void close_panel(App *app) {
    if (!gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer))) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->panel_revealer), FALSE);
    app->panel_mode = PANEL_NONE;
    if (app->active) gtk_widget_grab_focus(app->active->view);
    menu_refresh(app);
}

static void on_panel_close(GtkButton *button, gpointer data) {
    (void)button;
    close_panel(data);
}

static void toggle_bookmark(App *app) {
    if (app->active == NULL) return;
    if (!privacy_allow_bookmark(app->active->is_private)) return;
    const char *url = tab_url(app->active);
    if (url == NULL) return;
    if (!(g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://"))) return;
    bookmarks_toggle(app->bookmarks, url, app->active->name);
    bookmarks_ui_refresh(app);
}

// ── the bookmarks bar above the page ────────────────────────────────────────

static GtkWidget *bar_button_new(const char *text, const char *tooltip, gboolean ellipsize) {
    GtkWidget *btn = gtk_button_new();
    GtkWidget *label = gtk_label_new(text ? text : "");
    if (ellipsize) {
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(label), 18);
    }
    gtk_button_set_child(GTK_BUTTON(btn), label);
    gtk_widget_add_css_class(btn, "bookmarks-bar-item");
    gtk_widget_set_focusable(btn, TRUE);
    gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
    if (tooltip) gtk_widget_set_tooltip_text(btn, tooltip);
    return btn;
}

static void on_bm_bar_add_clicked(GtkButton *button, gpointer data) {
    (void)button;
    toggle_bookmark(data);
}

static void on_bm_bar_new_folder_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    open_bookmark_prompt(app, "New Folder", "Folder name; A/B makes a nested folder.", "", "Create",
                         bm_new_folder_commit, NULL);
}

static void render_bookmarks_bar(App *app) {
    if (app->bookmarks_bar == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->bookmarks_bar)) != NULL) {
        gtk_box_remove(GTK_BOX(app->bookmarks_bar), child);
    }
    if (!app->settings->bookmarks_bar) {
        gtk_widget_set_visible(app->bookmarks_bar, FALSE);
        return;
    }
    gtk_widget_set_visible(app->bookmarks_bar, TRUE);

    // Folder buttons first, then top-level bookmarks.
    GPtrArray *folders = bookmarks_folders(app->bookmarks);
    for (guint i = 0; i < folders->len; i++) {
        const char *folder = g_ptr_array_index(folders, i);
        if (strchr(folder, '/') != NULL) continue;
        char *label;
        if (app->settings->bookmarks_bar_icons) {
            const char *leaf = folder_leaf(folder);
            if (leaf[0]) {
                gunichar uc = g_unichar_toupper(g_utf8_get_char(leaf));
                char buf[8] = {0};
                int n = g_unichar_to_utf8(uc, buf);
                label = g_strndup(buf, (gsize)n);
            } else {
                label = g_strdup("\xe2\x96\xb8");
            }
        } else {
            label = g_strdup_printf("\xe2\x96\xb8 %s", folder);
        }
        GtkWidget *btn = bar_button_new(label, folder, !app->settings->bookmarks_bar_icons);
        g_free(label);
        bm_set_data(btn, app, NULL, folder);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_bm_bar_folder_clicked), NULL);
        attach_right_click(btn, btn);
        gtk_box_append(GTK_BOX(app->bookmarks_bar), btn);
    }
    bookmarks_strings_free(folders);

    GPtrArray *marks = bookmarks_in_folder(app->bookmarks, "", FALSE);
    for (guint i = 0; i < marks->len; i++) {
        Bookmark *b = g_ptr_array_index(marks, i);
        char *label;
        if (app->settings->bookmarks_bar_icons) {
            label = letter_for(b->url, b->title);
        } else {
            label = g_strdup(b->title && b->title[0] ? b->title : b->url);
        }
        char *tip = g_strdup_printf("%s\n%s", b->title && b->title[0] ? b->title : b->url, b->url);
        GtkWidget *btn = bar_button_new(label, tip, !app->settings->bookmarks_bar_icons);
        g_free(label);
        g_free(tip);
        bm_set_data(btn, app, b->url, NULL);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_bm_open_new), NULL);
        attach_right_click(btn, btn);
        gtk_box_append(GTK_BOX(app->bookmarks_bar), btn);
    }
    bookmarks_entries_free(marks);

    GtkWidget *add = gtk_button_new_with_label("\xe2\x98\x85");
    gtk_widget_add_css_class(add, "bookmarks-bar-item");
    gtk_widget_set_focusable(add, TRUE);
    gtk_widget_set_tooltip_text(add, "Bookmark this page (Ctrl+D)");
    g_signal_connect(add, "clicked", G_CALLBACK(on_bm_bar_add_clicked), app);
    gtk_box_append(GTK_BOX(app->bookmarks_bar), add);

    GtkWidget *new_folder = gtk_button_new_with_label("+");
    gtk_widget_add_css_class(new_folder, "bookmarks-bar-item");
    gtk_widget_set_focusable(new_folder, TRUE);
    gtk_widget_set_tooltip_text(new_folder, "New Bookmark Folder");
    g_signal_connect(new_folder, "clicked", G_CALLBACK(on_bm_bar_new_folder_clicked), app);
    gtk_box_append(GTK_BOX(app->bookmarks_bar), new_folder);
}

static void bookmarks_ui_refresh(App *app) {
    render_bookmarks_bar(app);
    if (app->panel_mode == PANEL_BOOKMARKS) render_panel(app);
    menu_refresh(app);
}

// ── the tab switcher (Ctrl+K) ───────────────────────────────────────────────

static gboolean switcher_open(App *app) {
    return gtk_revealer_get_reveal_child(GTK_REVEALER(app->switch_revealer));
}

static void close_switcher(App *app) {
    if (!switcher_open(app)) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->switch_revealer), FALSE);
    if (app->active) gtk_widget_grab_focus(app->active->view);
}

static void on_switch_row_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list;
    App *app = data;
    Tab *tab = g_object_get_data(G_OBJECT(row), "tab");
    close_switcher(app);
    if (tab) activate_tab(app, tab);
}

static gboolean on_switch_entry_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                    GdkModifierType state, gpointer data);

static void fill_switcher(App *app, const char *filter) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(app->switch_list))) != NULL) {
        gtk_list_box_remove(app->switch_list, child);
    }
    g_ptr_array_set_size(app->switch_tabs, 0);
    char *needle = g_utf8_strdown(filter ? filter : "", -1);
    for (guint i = 0; i < app->spaces->len && app->switch_tabs->len < 50; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len && app->switch_tabs->len < 50; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            const char *url = tab_url(tab);
            char *title_l = g_utf8_strdown(tab->name, -1);
            char *url_l = g_utf8_strdown(url ? url : "", -1);
            char *space_l = g_utf8_strdown(space->name, -1);
            gboolean match = needle[0] == '\0' || strstr(title_l, needle) || strstr(url_l, needle) ||
                             strstr(space_l, needle);
            g_free(title_l);
            g_free(url_l);
            g_free(space_l);
            if (!match) continue;

            GtkWidget *row = gtk_list_box_row_new();
            GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            gtk_widget_set_margin_start(box, 6);
            gtk_widget_set_margin_end(box, 6);
            GtkWidget *tl = gtk_label_new(tab->name);
            gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
            gtk_widget_add_css_class(tl, "switcher-title");
            char *sub = g_strdup_printf("%s  —  %s", space->name, url ? url : "New Tab");
            GtkWidget *sl = gtk_label_new(sub);
            g_free(sub);
            gtk_label_set_xalign(GTK_LABEL(sl), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(sl), PANGO_ELLIPSIZE_END);
            gtk_widget_add_css_class(sl, "switcher-url");
            gtk_box_append(GTK_BOX(box), tl);
            gtk_box_append(GTK_BOX(box), sl);
            gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
            g_object_set_data(G_OBJECT(row), "tab", tab);
            gtk_list_box_append(app->switch_list, row);
            g_ptr_array_add(app->switch_tabs, tab);
        }
    }
    g_free(needle);
}

static void on_switcher_changed(GtkEditable *editable, gpointer data) {
    fill_switcher(data, gtk_editable_get_text(editable));
}

static void open_switcher(App *app) {
    gtk_editable_set_text(GTK_EDITABLE(app->switch_entry), "");
    fill_switcher(app, "");
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->switch_revealer), TRUE);
    gtk_widget_grab_focus(GTK_WIDGET(app->switch_entry));
}

static gboolean on_switcher_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    App *app = data;
    if (app->switch_tabs->len > 0) {
        Tab *tab = g_ptr_array_index(app->switch_tabs, 0);
        close_switcher(app);
        activate_tab(app, tab);
    }
    return TRUE;
}

static gboolean on_switch_entry_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                    GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    (void)state;
    App *app = data;
    if (keyval == GDK_KEY_Escape) {
        close_switcher(app);
        return TRUE;
    }
    return FALSE;
}

// ── downloads ───────────────────────────────────────────────────────────────

static void download_item_free(gpointer data) {
    DownloadItem *item = data;
    if (item == NULL) return;
    if (item->download != NULL) {
        g_signal_handlers_disconnect_by_data(item->download, item);
        g_object_unref(item->download);
        item->download = NULL;
    }
    download_info_clear(&item->info);
    g_free(item);
}

static void update_downloads_button(App *app) {
    if (app->downloads_button == NULL) return;
    if (!app->settings->sidebar_show_downloads) {
        gtk_widget_set_visible(app->downloads_button, FALSE);
        return;
    }
    guint total = app->downloads ? app->downloads->len : 0;
    guint active = 0;
    for (guint i = 0; app->downloads && i < app->downloads->len; i++) {
        DownloadItem *item = g_ptr_array_index(app->downloads, i);
        if (download_info_active(&item->info)) active++;
    }
    gboolean show = app->settings->always_show_downloads || total > 0;
    if (!show) {
        gtk_widget_set_visible(app->downloads_button, FALSE);
        return;
    }
    gboolean icons = app->settings->sidebar_icons_only;
    char *label;
    if (icons) label = g_strdup(active > 0 ? "\xe2\xac\x87*" : "\xe2\xac\x87");
    else if (active > 0) label = g_strdup_printf("\xe2\xac\x87  Downloads (%u active)", active);
    else if (total > 0) label = g_strdup_printf("\xe2\xac\x87  Downloads (%u)", total);
    else label = g_strdup("\xe2\xac\x87  Downloads");
    gtk_button_set_label(GTK_BUTTON(app->downloads_button), label);
    g_free(label);
    gtk_widget_set_visible(app->downloads_button, TRUE);
}

static void open_download_file(DownloadItem *item) {
    if (item == NULL || item->info.path == NULL || item->info.path[0] == '\0') return;
    if (!g_file_test(item->info.path, G_FILE_TEST_EXISTS)) return;
    // Documents the built-in views understand open in a tab: Markdown
    // preview/editor, archive browser, PDF (WebKit's PDF view) and text.
    gboolean in_tab = docview_is_markdown_name(item->info.path) ||
                      docview_is_archive_name(item->info.path) ||
                      docview_is_pdf_name(item->info.path) ||
                      textfile_extension_supported(item->info.path);
    if (in_tab && item->app != NULL) {
        char *tab_uri = g_filename_to_uri(item->info.path, NULL, NULL);
        if (tab_uri != NULL) {
            app_open_tab(item->app, tab_uri);
            g_free(tab_uri);
            return;
        }
    }
    char *uri = g_filename_to_uri(item->info.path, NULL, NULL);
    if (uri == NULL) return;
    GError *error = NULL;
    if (!g_app_info_launch_default_for_uri(uri, NULL, &error)) {
        if (error) g_error_free(error);
    }
    g_free(uri);
}

static void show_download_in_folder(DownloadItem *item) {
    if (item == NULL || item->info.path == NULL || item->info.path[0] == '\0') return;
    char *dir = g_path_get_dirname(item->info.path);
    char *uri = g_filename_to_uri(dir, NULL, NULL);
    g_free(dir);
    if (uri == NULL) return;
    GError *error = NULL;
    if (!g_app_info_launch_default_for_uri(uri, NULL, &error)) {
        if (error) g_error_free(error);
    }
    g_free(uri);
}

static void on_download_open_clicked(GtkButton *button, gpointer data) {
    (void)data;
    open_download_file(g_object_get_data(G_OBJECT(button), "download"));
}

static void on_download_show_clicked(GtkButton *button, gpointer data) {
    (void)data;
    show_download_in_folder(g_object_get_data(G_OBJECT(button), "download"));
}

static void detach_and_cancel(DownloadItem *item) {
    if (item == NULL) return;
    if (item->download != NULL) {
        g_signal_handlers_disconnect_by_data(item->download, item);
        if (download_info_active(&item->info)) webkit_download_cancel(item->download);
    }
    if (download_info_active(&item->info)) item->info.cancelled = TRUE;
    item->info.speed_bps = 0;
}

static void on_download_cancel_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    DownloadItem *item = g_object_get_data(G_OBJECT(button), "download");
    if (app == NULL || item == NULL) return;
    if (download_info_active(&item->info)) {
        item->info.cancelled = TRUE;
        item->info.speed_bps = 0;
        if (item->download) webkit_download_cancel(item->download);
    }
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    update_downloads_button(app);
}

static void on_download_remove_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    DownloadItem *item = g_object_get_data(G_OBJECT(button), "download");
    if (app == NULL || item == NULL) return;
    guint index = 0;
    if (!g_ptr_array_find(app->downloads, item, &index)) return;
    detach_and_cancel(item);
    downloads_remove_index(app->downloads, index);
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    update_downloads_button(app);
}

static void on_download_resume_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    DownloadItem *item = g_object_get_data(G_OBJECT(button), "download");
    if (app == NULL || item == NULL) return;
    char *url = g_strdup(item->info.url);
    guint index = 0;
    if (g_ptr_array_find(app->downloads, item, &index)) {
        detach_and_cancel(item);
        downloads_remove_index(app->downloads, index);
    }
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    update_downloads_button(app);
    if (url != NULL && url[0] != '\0') {
        WebKitNetworkSession *session = webkit_network_session_get_default();
        if (session != NULL) webkit_network_session_download_uri(session, url);
    }
    g_free(url);
}

static void on_downloads_clear_clicked(GtkButton *button, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(button), "app");
    if (app == NULL) return;
    for (guint i = 0; i < app->downloads->len; i++) {
        DownloadItem *item = g_ptr_array_index(app->downloads, i);
        detach_and_cancel(item);
    }
    downloads_clear(app->downloads);
    panel_set_status(app, NULL);
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    update_downloads_button(app);
}

typedef struct {
    App *app;
    char *path;
    char *name;
    char *url;
} ScreenshotCtx;

static void screenshot_ctx_free(ScreenshotCtx *ctx) {
    if (ctx == NULL) return;
    g_free(ctx->path);
    g_free(ctx->name);
    g_free(ctx->url);
    g_free(ctx);
}

// The visible snapshot of the active page, saved as a PNG in Downloads and
// listed as a finished download row (the same list the downloads panel shows).
static void on_screenshot_ready(GObject *source, GAsyncResult *res, gpointer data) {
    ScreenshotCtx *ctx = data;
    App *app = ctx->app;
    GError *error = NULL;
    GdkTexture *texture = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source), res, &error);
    if (error != NULL) g_error_free(error);
    if (texture == NULL) {
        if (app != NULL && app->window != NULL) panel_set_status(app, "Could not capture this page");
        screenshot_ctx_free(ctx);
        return;
    }
    gboolean ok = gdk_texture_save_to_png(texture, ctx->path);
    g_object_unref(texture);
    if (!ok || app == NULL || app->window == NULL) {
        if (app != NULL && app->window != NULL) panel_set_status(app, "Could not save screenshot");
        screenshot_ctx_free(ctx);
        return;
    }
    DownloadItem *item = g_new0(DownloadItem, 1);
    item->app = app;
    item->info.url = g_strdup(ctx->url);
    item->info.name = g_strdup(ctx->name);
    item->info.path = g_strdup(ctx->path);
    item->info.progress = 1.0;
    item->info.shown_percent = 100;
    item->info.done = TRUE;
    g_ptr_array_add(app->downloads, item);
    char *msg = g_strdup_printf("Screenshot saved to %s", ctx->path);
    panel_set_status(app, msg);
    g_free(msg);
    update_downloads_button(app);
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    if (app->gapp != NULL) {
        GNotification *notice = g_notification_new("Screenshot saved");
        g_notification_set_body(notice, ctx->path);
        g_application_send_notification(G_APPLICATION(app->gapp), "screenshot", notice);
        g_object_unref(notice);
    }
    screenshot_ctx_free(ctx);
}

static void take_screenshot(App *app) {
    if (app == NULL || app->active == NULL || app->active->view == NULL ||
        !WEBKIT_IS_WEB_VIEW(app->active->view)) return;
    const char *special = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    char *dir = NULL;
    if (special != NULL && special[0] != '\0') {
        dir = g_strdup(special);
    } else {
        const char *home = g_get_home_dir();
        if (home != NULL && home[0] != '\0') dir = g_build_filename(home, "Downloads", NULL);
    }
    if (dir == NULL) return;
    g_mkdir_with_parents(dir, 0755);
    GDateTime *now = g_date_time_new_now_local();
    char *stamp = now != NULL ? g_date_time_format(now, "%Y%m%d-%H%M%S") : NULL;
    if (now != NULL) g_date_time_unref(now);
    char *base = stamp != NULL ? g_strdup_printf("screenshot-%s.png", stamp) : g_strdup("screenshot.png");
    g_free(stamp);
    char *path = downloads_unique_path(dir, base);
    g_free(dir);
    ScreenshotCtx *ctx = g_new0(ScreenshotCtx, 1);
    ctx->app = app;
    ctx->path = path;
    ctx->name = base;
    const char *uri = tab_url(app->active);
    ctx->url = g_strdup(uri ? uri : "");
    webkit_web_view_get_snapshot(WEBKIT_WEB_VIEW(app->active->view), WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                 WEBKIT_SNAPSHOT_OPTIONS_NONE, NULL, on_screenshot_ready, ctx);
}

static void on_download_received(WebKitDownload *download, guint64 data_length, gpointer ud) {
    (void)data_length;
    DownloadItem *item = ud;
    App *app = item->app;
    double p = webkit_download_get_estimated_progress(download);
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    item->info.progress = p;
    int percent = (int)(p * 100);
    gint64 now = g_get_monotonic_time();
    guint64 received = webkit_download_get_received_data_length(download);
    download_update_speed(&item->info, received, now);
    gboolean percent_changed = percent != item->info.shown_percent;
    item->info.shown_percent = percent;
    if (percent_changed || now - item->last_paint >= 250000) {
        item->last_paint = now;
        if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    }
}

static void notify_download_complete(App *app, DownloadItem *item) {
    if (app == NULL || app->gapp == NULL || item == NULL) return;
    if (!app->settings->download_notifications) return;
    if (g_application_get_dbus_connection(G_APPLICATION(app->gapp)) == NULL) return;
    GNotification *notification = g_notification_new("Download complete");
    char *body = g_strdup_printf("%s is in %s",
                                 item->info.name && item->info.name[0] ? item->info.name : "Download",
                                 item->info.path && item->info.path[0] ? item->info.path : "Downloads");
    g_notification_set_body(notification, body);
    GIcon *icon = g_themed_icon_new("folder-download");
    g_notification_set_icon(notification, icon);
    g_object_unref(icon);
    g_application_send_notification(G_APPLICATION(app->gapp), "download-complete", notification);
    g_free(body);
    g_object_unref(notification);
}

static void on_download_finished(WebKitDownload *download, gpointer ud) {
    (void)download;
    DownloadItem *item = ud;
    if (item->info.cancelled || item->info.failed) {
        item->info.speed_bps = 0;
        if (item->app->panel_mode == PANEL_DOWNLOADS) render_panel(item->app);
        update_downloads_button(item->app);
        return;
    }
    item->info.done = TRUE;
    item->info.shown_percent = 100;
    item->info.progress = 1.0;
    item->info.speed_bps = 0;
    if (item->app->panel_mode == PANEL_DOWNLOADS) render_panel(item->app);
    update_downloads_button(item->app);
    notify_download_complete(item->app, item);
}

static void on_download_failed(WebKitDownload *download, GError *error, gpointer ud) {
    (void)download;
    (void)error;
    DownloadItem *item = ud;
    if (!item->info.cancelled) item->info.failed = TRUE;
    item->info.speed_bps = 0;
    if (item->app->panel_mode == PANEL_DOWNLOADS) render_panel(item->app);
    update_downloads_button(item->app);
}

typedef struct {
    App *app;
    WebKitDownload *download; // our own reference until the row takes it
    char *url;
    char *name;
} PendingDownload;

static void pending_free(PendingDownload *p) {
    if (p == NULL) return;
    if (p->download) g_object_unref(p->download);
    g_free(p->url);
    g_free(p->name);
    g_free(p);
}

static void pending_cancel(PendingDownload *p) {
    if (p == NULL) return;
    if (p->download) webkit_download_cancel(p->download);
    pending_free(p);
}

static void finalize_download(PendingDownload *p, const char *destination) {
    App *app = p->app;
    WebKitDownload *download = p->download;
    p->download = NULL; // the row keeps the reference now
    DownloadItem *item = g_new0(DownloadItem, 1);
    item->app = app;
    item->download = download;
    item->info.url = g_strdup(p->url);
    item->info.name = g_strdup(p->name);
    item->info.path = g_strdup(destination);
    g_ptr_array_add(app->downloads, item);
    g_signal_connect(download, "received-data", G_CALLBACK(on_download_received), item);
    g_signal_connect(download, "finished", G_CALLBACK(on_download_finished), item);
    g_signal_connect(download, "failed", G_CALLBACK(on_download_failed), item);
    if (g_file_test(destination, G_FILE_TEST_EXISTS)) webkit_download_set_allow_overwrite(download, TRUE);
    webkit_download_set_destination(download, destination);
    pending_free(p);
    update_downloads_button(app);
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
}

typedef struct {
    App *app;
    char *url;
    char *name;
    char *path; // existing file for a duplicate warning, NULL for a save question
} DownloadDecision;

static void decision_free(DownloadDecision *d) {
    if (d == NULL) return;
    g_free(d->url);
    g_free(d->name);
    g_free(d->path);
    g_free(d);
}

static const char *download_initial_dir(App *app) {
    if (app->settings->remember_download_folder && app->settings->last_download_dir &&
        app->settings->last_download_dir[0] &&
        g_file_test(app->settings->last_download_dir, G_FILE_TEST_IS_DIR)) {
        return app->settings->last_download_dir;
    }
    const char *docs = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (docs == NULL) docs = g_get_home_dir();
    return docs;
}

static void request_download_again(const char *url) {
    if (url == NULL || url[0] == '\0') return;
    WebKitNetworkSession *session = webkit_network_session_get_default();
    if (session != NULL) webkit_network_session_download_uri(session, url);
}

static void on_download_save_chosen(const char *path, gpointer data) {
    DownloadDecision *d = data;
    if (path == NULL) {
        decision_free(d);
        return;
    }
    // The transfer that asked has been cancelled; ask it again and give the
    // new one the chosen path.
    g_free(d->app->preset_destination);
    d->app->preset_destination = g_strdup(path);
    request_download_again(d->url);
    decision_free(d);
}

static void start_save_dialog(DownloadDecision *d) {
    save_dialog_run(d->app, "Save File", d->name, download_initial_dir(d->app),
                    d->app->settings->remember_download_folder, on_download_save_chosen, d);
}

static void pending_proceed(PendingDownload *p) {
    App *app = p->app;
    const char *dir = download_initial_dir(app);
    g_mkdir_with_parents(dir, 0700);
    char *destination = downloads_unique_path(dir, p->name);
    finalize_download(p, destination);
    g_free(destination);
}

static DownloadDecision *take_decision_from_dialog(GtkButton *button) {
    GtkWidget *dlg = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    if (dlg == NULL) return NULL;
    DownloadDecision *d = g_object_get_data(G_OBJECT(dlg), "decision");
    g_object_set_data(G_OBJECT(dlg), "decision", NULL);
    return d;
}

static void on_dup_again(GtkButton *button, gpointer data) {
    (void)data;
    GtkWidget *dlg = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    DownloadDecision *d = take_decision_from_dialog(button);
    if (dlg) gtk_window_destroy(GTK_WINDOW(dlg));
    if (d == NULL) return;
    g_free(d->app->skip_duplicate_url);
    d->app->skip_duplicate_url = g_strdup(d->url);
    request_download_again(d->url);
    decision_free(d);
}

static void on_dup_show(GtkButton *button, gpointer data) {
    (void)data;
    GtkWidget *dlg = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    DownloadDecision *d = take_decision_from_dialog(button);
    if (dlg) gtk_window_destroy(GTK_WINDOW(dlg));
    if (d != NULL) {
        if (d->path) {
            DownloadItem probe = {0};
            probe.info.path = d->path;
            show_download_in_folder(&probe);
            probe.info.path = NULL;
        }
        decision_free(d);
    }
}

static void on_dup_cancel(GtkButton *button, gpointer data) {
    (void)data;
    GtkWidget *dlg = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    DownloadDecision *d = take_decision_from_dialog(button);
    if (dlg) gtk_window_destroy(GTK_WINDOW(dlg));
    decision_free(d);
}

static void show_duplicate_dialog(DownloadDecision *d) {
    App *app = d->app;
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Download Again?");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 400, -1);
    g_object_set_data(G_OBJECT(dlg), "decision", d);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    char *msg = g_strdup_printf("Download \xe2\x80\x9c%s\xe2\x80\x9d again?", d->name);
    GtkWidget *label = gtk_label_new(msg);
    g_free(msg);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);
    char *dir = g_path_get_dirname(d->path ? d->path : "");
    char *where = g_strdup_printf("It is already in %s.", dir);
    g_free(dir);
    GtkWidget *hint = gtk_label_new(where);
    g_free(where);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(box), hint);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *again = gtk_button_new_with_label("Download Again");
    GtkWidget *show = gtk_button_new_with_label("Show in Folder");
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(again, "clicked", G_CALLBACK(on_dup_again), NULL);
    g_signal_connect(show, "clicked", G_CALLBACK(on_dup_show), NULL);
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_dup_cancel), NULL);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), show);
    gtk_box_append(GTK_BOX(buttons), again);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_present(GTK_WINDOW(dlg));
}

static void on_download_started(GObject *source, WebKitDownload *download, gpointer data) {
    (void)source;
    App *app = data != NULL ? data : g_front_app;
    if (app == NULL) return;
    const char *name = NULL;
    char *uri = NULL;
    WebKitURIResponse *response = webkit_download_get_response(download);
    if (response) {
        const char *response_uri = webkit_uri_response_get_uri(response);
        if (response_uri) uri = g_strdup(response_uri);
        name = webkit_uri_response_get_suggested_filename(response);
    }
    if (uri == NULL) {
        WebKitURIRequest *request = webkit_download_get_request(download);
        if (request) uri = g_strdup(webkit_uri_request_get_uri(request));
    }
    char *derived = NULL;
    if (name == NULL || name[0] == '\0') {
        GUri *parsed = uri ? g_uri_parse(uri, G_URI_FLAGS_NONE, NULL) : NULL;
        const char *path = parsed ? g_uri_get_path(parsed) : NULL;
        const char *base = path ? strrchr(path, '/') : NULL;
        derived = g_strdup(base && base[1] ? base + 1 : "download");
        if (parsed) g_uri_unref(parsed);
        name = derived;
    }
    PendingDownload *p = g_new0(PendingDownload, 1);
    p->app = app;
    p->download = g_object_ref(download);
    p->url = g_strdup(uri ? uri : "");
    p->name = g_path_get_basename(name && name[0] ? name : "download");
    if (p->name == NULL || p->name[0] == '\0') {
        g_free(p->name);
        p->name = g_strdup("download");
    }
    g_free(derived);
    g_free(uri);

    // The save dialog or duplicate question was answered: the new transfer
    // gets the chosen path, or skips the duplicate question once.
    if (app->preset_destination != NULL) {
        char *destination = g_strdup(app->preset_destination);
        g_clear_pointer(&app->preset_destination, g_free);
        finalize_download(p, destination);
        g_free(destination);
        return;
    }
    if (app->skip_duplicate_url != NULL && g_strcmp0(app->skip_duplicate_url, p->url) == 0) {
        g_clear_pointer(&app->skip_duplicate_url, g_free);
        pending_proceed(p);
        return;
    }

    if (app->settings->ask_where_to_save) {
        DownloadDecision *d = g_new0(DownloadDecision, 1);
        d->app = app;
        d->url = g_strdup(p->url);
        d->name = g_strdup(p->name);
        pending_cancel(p);
        start_save_dialog(d);
        return;
    }
    if (app->settings->warn_download_duplicates) {
        gboolean active_dup = FALSE;
        DownloadInfo *existing = downloads_find_duplicate(app->downloads, p->url, &active_dup);
        if (existing != NULL) {
            if (active_dup) {
                if (!(gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer)) &&
                      app->panel_mode == PANEL_DOWNLOADS)) {
                    toggle_panel(app, PANEL_DOWNLOADS);
                }
                char *msg = g_strdup_printf("Already downloading %s", existing->name);
                panel_set_status(app, msg);
                g_free(msg);
                pending_cancel(p);
                return;
            }
            DownloadDecision *d = g_new0(DownloadDecision, 1);
            d->app = app;
            d->url = g_strdup(p->url);
            d->name = g_strdup(p->name);
            d->path = g_strdup(existing->path);
            pending_cancel(p);
            show_duplicate_dialog(d);
            return;
        }
    }
    pending_proceed(p);
}

// ── ad and tracker blocking ─────────────────────────────────────────────────
//
// Several filter lists in Adblock Plus syntax are compiled together into one
// WebKit content-rule list (src/adblock.c builds the JSON). A tab on a paused
// site gets no filter attached; every other tab gets the compiled list. Each
// tab's state is kept for the diagnostics in Settings › Ad Blocking.

static char *adblock_cache_path(App *app, const char *id) {
    char *dir = app_data_path(app, "filters");
    g_mkdir_with_parents(dir, 0700);
    char *name = g_strdup_printf("source-%s.txt", id);
    char *path = g_build_filename(dir, name, NULL);
    g_free(dir);
    g_free(name);
    return path;
}

static char *adblock_builtin_text(const char *id) {
    const char *resource = NULL;
    if (strcmp(id, "base") == 0) resource = "/app/search/adblock-base.txt";
    else if (strcmp(id, "media") == 0) resource = "/app/search/adblock-media.txt";
    if (resource == NULL) return NULL;
    GBytes *bytes = g_resources_lookup_data(resource, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (bytes == NULL) return NULL;
    gsize len = 0;
    const char *data = g_bytes_get_data(bytes, &len);
    char *text = g_strndup(data, len);
    g_bytes_unref(bytes);
    return text;
}

static char *adblock_cached_text(App *app, const char *id) {
    char *path = adblock_cache_path(app, id);
    char *text = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &text, &len, NULL)) text = NULL;
    else if (len > ADBLOCK_MAX_SOURCE_BYTES) {
        g_free(text);
        text = NULL;
    }
    g_free(path);
    return text;
}

static gboolean adblock_write_cache(App *app, const char *id, const char *text, gsize len, GError **error) {
    char *path = adblock_cache_path(app, id);
    gboolean ok = g_file_set_contents(path, text, (gssize)len, error);
    g_free(path);
    return ok;
}

static char *adblock_local_path(const char *source) {
    if (g_str_has_prefix(source, "file://")) {
        GError *error = NULL;
        char *path = g_filename_from_uri(source, NULL, &error);
        if (error) g_error_free(error);
        return path;
    }
    if (g_str_has_prefix(source, "~/"))
        return g_build_filename(g_get_home_dir(), source + 2, NULL);
    return g_strdup(source);
}

static char *adblock_read_local_source(const char *source, char **error_text) {
    if (error_text) *error_text = NULL;
    char *path = adblock_local_path(source);
    if (path == NULL) {
        if (error_text) *error_text = g_strdup("invalid file path");
        return NULL;
    }
    char *text = NULL;
    gsize len = 0;
    GError *error = NULL;
    if (!g_file_get_contents(path, &text, &len, &error)) {
        if (error_text)
            *error_text = g_strdup_printf("could not read %s: %s", path, error ? error->message : "failed");
        if (error) g_error_free(error);
        g_free(path);
        return NULL;
    }
    g_free(path);
    if (len > ADBLOCK_MAX_SOURCE_BYTES) {
        if (error_text) *error_text = g_strdup("filter list is larger than 4 MB");
        g_free(text);
        return NULL;
    }
    return text;
}

static void adblock_tab_apply(Tab *tab, const char *uri) {
    if (tab == NULL) return;
    App *app = tab->app;
    char *host = host_of(uri);
    g_free(tab->adblock_host);
    tab->adblock_host = host ? g_strdup(host) : NULL;
    tab->adblock_paused = host != NULL && app->adblock != NULL &&
                          adblock_is_paused(app->adblock, host);
    tab->adblock_lists = 0;
    tab->adblock_rules = 0;
    if (app->adblock != NULL) {
        for (guint i = 0; i < adblock_list_count(app->adblock); i++) {
            AdblockList *list = adblock_list_at(app->adblock, i);
            if (list == NULL || !list->enabled) continue;
            tab->adblock_lists++;
            tab->adblock_rules += list->rules;
        }
    }
    WebKitUserContentManager *manager =
        tab->view != NULL ? webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(tab->view))
                          : NULL;
    if (manager == NULL) {
        g_free(host);
        return;
    }
    webkit_user_content_manager_remove_all_filters(manager);
    // Per-site exceptions come from both sources: the Ad Blocking pause list
    // and the site card's tracker-blocking override (sites.ini).
    gboolean blocked = sites_adblock(app->sites, host, app->settings->block_ads) && !tab->adblock_paused;
    tab->adblock_active = blocked && app->adblock_filter != NULL;
    if (tab->adblock_active)
        webkit_user_content_manager_add_filter(manager, app->adblock_filter);
    if (blocked && app->settings->custom_filters && app->custom_filter != NULL)
        webkit_user_content_manager_add_filter(manager, app->custom_filter);
    g_free(host);
}

// Thin wrappers kept for the site card and Settings › Privacy call sites.
static void apply_adblock_for_uri(App *app, Tab *tab, const char *uri) {
    (void)app;
    if (tab == NULL) return;
    adblock_tab_apply(tab, uri);
}

static void apply_adblock_to_tab(App *app, Tab *tab) {
    if (tab == NULL) return;
    apply_adblock_for_uri(app, tab, tab_url(tab));
}

static void apply_adblock_to_host(App *app, const char *host, gboolean reload) {
    if (app == NULL || host == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            char *tab_host = host_of(tab_url(tab));
            gboolean same = tab_host != NULL && strcmp(tab_host, host) == 0;
            g_free(tab_host);
            if (!same) continue;
            apply_adblock_to_tab(app, tab);
            if (reload && tab->view != NULL)
                webkit_web_view_reload(WEBKIT_WEB_VIEW(tab->view));
        }
    }
}

static void apply_adblock_to_all_views(App *app) {
    if (app == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            adblock_tab_apply(tab, tab_url(tab));
        }
    }
    adblock_page_refresh(app);
}

static void apply_filters_all(App *app) {
    apply_adblock_to_all_views(app);
}

static void apply_block_ads(App *app) {
    apply_adblock_to_all_views(app);
}

typedef struct {
    App *app;
    guint seq;
} AdblockCompileCtx;

static void on_adblock_filter_saved(GObject *source, GAsyncResult *res, gpointer data) {
    AdblockCompileCtx *ctx = data;
    App *app = ctx->app;
    guint seq = ctx->seq;
    g_free(ctx);
    GError *error = NULL;
    WebKitUserContentFilter *filter =
        webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(source), res, &error);
    if (error != NULL) {
        g_warning("search: could not compile the ad filter: %s", error->message);
        g_error_free(error);
        if (seq == app->adblock_compile_seq) {
            app->adblock_compiling = FALSE;
            adblock_page_refresh(app);
        }
        if (filter) webkit_user_content_filter_unref(filter);
        return;
    }
    if (seq != app->adblock_compile_seq) {
        if (filter) webkit_user_content_filter_unref(filter);
        return;
    }
    if (app->adblock_filter) webkit_user_content_filter_unref(app->adblock_filter);
    app->adblock_filter = filter;
    app->adblock_compiling = FALSE;
    apply_adblock_to_all_views(app);
    // A page that started loading before the first compile finished went out
    // without the filter. Load it once more now that there is one.
    if (!app->adblock_first_ready) {
        app->adblock_first_ready = TRUE;
        for (guint i = 0; i < app->spaces->len; i++) {
            Space *space = g_ptr_array_index(app->spaces, i);
            for (guint j = 0; j < space->tabs->len; j++) {
                Tab *tab = g_ptr_array_index(space->tabs, j);
                if (tab->view == NULL) continue;
                if (tab->adblock_active && !tab->adblock_started_with_filter &&
                    is_web_uri(webkit_web_view_get_uri(WEBKIT_WEB_VIEW(tab->view))))
                    webkit_web_view_reload(WEBKIT_WEB_VIEW(tab->view));
            }
        }
    }
}

static char *adblock_list_text(App *app, AdblockList *list) {
    if (list == NULL) return NULL;
    if (list->builtin) return adblock_builtin_text(list->id);
    return adblock_cached_text(app, list->id);
}

static void adblock_recompile(App *app) {
    if (app == NULL || app->adblock == NULL) return;
    app->adblock_compile_seq++;
    guint seq = app->adblock_compile_seq;
    app->adblock_compiling = TRUE;
    AdblockCompiler *compiler = adblock_compiler_new();
    gint64 now = g_get_real_time();
    for (guint i = 0; i < adblock_list_count(app->adblock); i++) {
        AdblockList *list = adblock_list_at(app->adblock, i);
        if (list == NULL || !list->enabled) continue;
        char *old_error = list->error ? g_strdup(list->error) : NULL;
        char *text = adblock_list_text(app, list);
        if (text == NULL) {
            adblock_list_set_result(app->adblock, list->id, 0, 0, list->updated,
                                    old_error ? old_error : "source not loaded yet");
            g_free(old_error);
            continue;
        }
        AdblockStats stats;
        adblock_compiler_add(compiler, text, &stats);
        g_free(text);
        gint64 updated = list->updated > 0 ? list->updated : now;
        const char *err = stats.capped ? "some rules skipped: safety cap reached" : old_error;
        adblock_list_set_result(app->adblock, list->id, stats.rules, stats.skipped, updated, err);
        g_free(old_error);
    }
    guint rule_count = adblock_compiler_rule_count(compiler);
    if (rule_count == 0) {
        adblock_compiler_free(compiler);
        if (app->adblock_filter) {
            webkit_user_content_filter_unref(app->adblock_filter);
            app->adblock_filter = NULL;
        }
        app->adblock_compiling = FALSE;
        apply_adblock_to_all_views(app);
        return;
    }
    char *json = adblock_compiler_to_json(compiler);
    adblock_compiler_free(compiler);
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, json, -1);
    char *identifier = g_strdup_printf("search-adblock-%s", hash ? hash : "0");
    if (strlen(identifier) > 40) identifier[40] = '\0';
    g_free(hash);
    GBytes *bytes = g_bytes_new(json, strlen(json));
    g_free(json);
    AdblockCompileCtx *ctx = g_new0(AdblockCompileCtx, 1);
    ctx->app = app;
    ctx->seq = seq;
    webkit_user_content_filter_store_save(app->filter_store, identifier, bytes, NULL,
                                          on_adblock_filter_saved, ctx);
    g_bytes_unref(bytes);
    g_free(identifier);
}

typedef struct {
    App *app;
    char *id;
    SoupMessage *msg;
} AdblockFetch;

static void on_adblock_fetch_finished(GObject *source, GAsyncResult *res, gpointer data) {
    AdblockFetch *fetch = data;
    App *app = fetch->app;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &error);
    AdblockList *list = app->adblock ? adblock_list_find(app->adblock, fetch->id) : NULL;
    if (list != NULL) {
        guint status = fetch->msg ? soup_message_get_status(fetch->msg) : 0;
        gsize len = 0;
        const char *data_ptr = bytes ? g_bytes_get_data(bytes, &len) : NULL;
        char *problem = NULL;
        if (error != NULL) {
            problem = g_strdup_printf("download failed: %s", error->message);
        } else if (status < 200 || status >= 300) {
            problem = g_strdup_printf("server answered HTTP %u", status);
        } else if (data_ptr == NULL || len == 0) {
            problem = g_strdup("empty filter list");
        } else if (len > ADBLOCK_MAX_SOURCE_BYTES) {
            problem = g_strdup("filter list is larger than 4 MB");
        }
        if (problem != NULL) {
            adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped, list->updated,
                                    problem);
            g_free(problem);
        } else {
            GError *save_error = NULL;
            if (!adblock_write_cache(app, list->id, data_ptr, len, &save_error)) {
                adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped, list->updated,
                                        save_error ? save_error->message : "could not save list");
                if (save_error) g_error_free(save_error);
            } else {
                adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped,
                                        g_get_real_time(), NULL);
                adblock_recompile(app);
            }
        }
    }
    if (error != NULL) g_error_free(error);
    if (bytes != NULL) g_bytes_unref(bytes);
    if (fetch->msg != NULL) g_object_unref(fetch->msg);
    g_free(fetch->id);
    g_free(fetch);
    adblock_page_refresh(app);
}

static void adblock_fetch_url(App *app, const char *id, const char *source) {
    if (app->adblock_session == NULL || id == NULL || source == NULL) return;
    SoupMessage *msg = soup_message_new("GET", source);
    if (msg == NULL) return;
    AdblockFetch *fetch = g_new0(AdblockFetch, 1);
    fetch->app = app;
    fetch->id = g_strdup(id);
    fetch->msg = msg;
    soup_session_send_and_read_async(app->adblock_session, msg, G_PRIORITY_DEFAULT, NULL,
                                     on_adblock_fetch_finished, fetch);
}

static gboolean adblock_load_local_list(App *app, AdblockList *list) {
    char *problem = NULL;
    char *text = adblock_read_local_source(list->source, &problem);
    if (text == NULL) {
        adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped, list->updated, problem);
        g_free(problem);
        return FALSE;
    }
    gsize len = strlen(text);
    GError *error = NULL;
    if (!adblock_write_cache(app, list->id, text, len, &error)) {
        adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped, list->updated,
                                error ? error->message : "could not save list");
        if (error) g_error_free(error);
        g_free(text);
        return FALSE;
    }
    g_free(text);
    adblock_list_set_result(app->adblock, list->id, list->rules, list->skipped, g_get_real_time(), NULL);
    return TRUE;
}

static void adblock_update_all(App *app) {
    if (app == NULL || app->adblock == NULL) return;
    for (guint i = 0; i < adblock_list_count(app->adblock); i++) {
        AdblockList *list = adblock_list_at(app->adblock, i);
        if (list == NULL || list->builtin) continue;
        if (adblock_source_is_url(list->source))
            adblock_fetch_url(app, list->id, list->source);
        else
            adblock_load_local_list(app, list);
    }
    adblock_recompile(app);
    adblock_page_refresh(app);
}

static void adblock_add_source(App *app, const char *source_text) {
    if (app == NULL || app->adblock == NULL || source_text == NULL) return;
    char *source = g_strstrip(g_strdup(source_text));
    if (source[0] == '\0') {
        g_free(source);
        return;
    }
    char *id = adblock_source_id(source);
    if (id == NULL) {
        g_free(source);
        return;
    }
    AdblockList *list = adblock_list_find(app->adblock, id);
    if (list == NULL) list = adblock_list_add(app->adblock, id, source, source, FALSE);
    if (list != NULL) {
        if (adblock_source_is_url(source)) {
            adblock_fetch_url(app, id, source);
        } else {
            adblock_load_local_list(app, list);
        }
    }
    g_free(id);
    g_free(source);
    adblock_recompile(app);
    adblock_page_refresh(app);
}

static void adblock_remove_list(App *app, const char *id) {
    if (app == NULL || app->adblock == NULL || id == NULL) return;
    char *cache = adblock_cache_path(app, id);
    g_remove(cache);
    g_free(cache);
    adblock_list_remove(app->adblock, id);
    adblock_recompile(app);
    adblock_page_refresh(app);
}

static char *adblock_format_time(gint64 usec) {
    if (usec <= 0) return g_strdup("");
    GDateTime *dt = g_date_time_new_from_unix_local(usec / G_USEC_PER_SEC);
    if (dt == NULL) return g_strdup("");
    char *text = g_date_time_format(dt, "%Y-%m-%d %H:%M");
    g_date_time_unref(dt);
    return text ? text : g_strdup("");
}

static void on_adblock_site_toggle(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->active == NULL || app->adblock == NULL) return;
    char *host = host_of(tab_url(app->active));
    if (host == NULL) return;
    if (adblock_is_paused(app->adblock, host)) adblock_resume(app->adblock, host);
    else adblock_pause(app->adblock, host);
    g_free(host);
    apply_adblock_to_all_views(app);
    if (app->active != NULL && is_web_uri(tab_url(app->active)))
        webkit_web_view_reload(WEBKIT_WEB_VIEW(app->active->view));
    adblock_page_refresh(app);
}

static void adblock_add_paused_host(App *app, const char *text) {
    if (app == NULL || app->adblock == NULL || text == NULL) return;
    if (adblock_pause(app->adblock, text)) {
        apply_adblock_to_all_views(app);
        adblock_page_refresh(app);
    }
}

static void on_adblock_pause_entry(GtkEntry *entry, gpointer data) {
    adblock_add_paused_host(data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_adblock_pause_add(GtkButton *button, gpointer data) {
    GtkEntry *entry = g_object_get_data(G_OBJECT(button), "entry");
    if (entry != NULL) adblock_add_paused_host(data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_adblock_pause_remove(GtkButton *button, gpointer data) {
    App *app = data;
    const char *host = g_object_get_data(G_OBJECT(button), "host");
    if (host == NULL || app->adblock == NULL) return;
    if (adblock_resume(app->adblock, host)) apply_adblock_to_all_views(app);
    adblock_page_refresh(app);
}

static void adblock_add_source_from(App *app, const char *text) {
    if (text != NULL && text[0] != '\0') adblock_add_source(app, text);
}

static void on_adblock_source_entry(GtkEntry *entry, gpointer data) {
    adblock_add_source_from(data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_adblock_source_add(GtkButton *button, gpointer data) {
    GtkEntry *entry = g_object_get_data(G_OBJECT(button), "entry");
    if (entry != NULL) adblock_add_source_from(data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_adblock_list_toggle(GtkCheckButton *button, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(button), "list-id");
    if (id == NULL || app->adblock == NULL) return;
    adblock_list_set_enabled(app->adblock, id, gtk_check_button_get_active(button));
    adblock_recompile(app);
    adblock_page_refresh(app);
}

static void on_adblock_list_remove(GtkButton *button, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(button), "list-id");
    if (id != NULL) adblock_remove_list(app, id);
}

static void on_adblock_update_now(GtkButton *button, gpointer data) {
    (void)button;
    adblock_update_all(data);
}

static GtkWidget *adblock_section_label(const char *text, const char *css) {
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    if (css != NULL) gtk_widget_add_css_class(label, css);
    return label;
}

static void adblock_page_refresh(App *app) {
    if (app == NULL || app->adblock_page_box == NULL) return;
    GtkWidget *box = app->adblock_page_box;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)) != NULL)
        gtk_box_remove(GTK_BOX(box), child);

    GtkWidget *note = adblock_section_label(
        "Filter lists in Adblock Plus syntax are compiled into a WebKit content-rule list.",
        "hint");
    gtk_box_append(GTK_BOX(box), note);

    GtkWidget *master = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(master), app->settings->block_ads);
    g_signal_connect(master, "notify::active", G_CALLBACK(on_adblock_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Block trackers and ads",
        "Master switch for the compiled filter lists; per-site exceptions and lists are below.",
        master));

    // Per-site quick action: what to do when a page breaks.
    GtkWidget *site_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(site_row, "adblock-row");
    char *active_host = app->active ? host_of(tab_url(app->active)) : NULL;
    GtkWidget *site_label;
    if (active_host != NULL) {
        gboolean paused = app->adblock && adblock_is_paused(app->adblock, active_host);
        char *text = g_strdup_printf("%s — blocking is %s", active_host, paused ? "off" : "on");
        site_label = adblock_section_label(text, "heading");
        g_free(text);
        GtkWidget *toggle = gtk_button_new_with_label(paused ? "Turn Blocking On" : "Report Broken Page — Turn Off Here");
        g_signal_connect(toggle, "clicked", G_CALLBACK(on_adblock_site_toggle), app);
        gtk_widget_set_halign(toggle, GTK_ALIGN_END);
        gtk_widget_set_hexpand(site_label, TRUE);
        gtk_box_append(GTK_BOX(site_row), site_label);
        gtk_box_append(GTK_BOX(site_row), toggle);
    } else {
        site_label = adblock_section_label("No web page open", "hint");
        gtk_box_append(GTK_BOX(site_row), site_label);
    }
    g_free(active_host);
    gtk_box_append(GTK_BOX(box), site_row);

    // Paused sites.
    gtk_box_append(GTK_BOX(box), adblock_section_label("Sites blocking is off for", "heading"));
    GtkWidget *paused_hint = adblock_section_label(
        "Includes subdomains. Open pages change when reloaded.", "hint");
    gtk_box_append(GTK_BOX(box), paused_hint);

    GtkWidget *pause_add_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(pause_add_row, "adblock-input");
    GtkWidget *pause_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(pause_entry), "example.com");
    gtk_widget_set_hexpand(pause_entry, TRUE);
    g_signal_connect(pause_entry, "activate", G_CALLBACK(on_adblock_pause_entry), app);
    GtkWidget *pause_add = gtk_button_new_with_label("Add");
    g_object_set_data(G_OBJECT(pause_add), "entry", pause_entry);
    g_signal_connect(pause_add, "clicked", G_CALLBACK(on_adblock_pause_add), app);
    gtk_box_append(GTK_BOX(pause_add_row), pause_entry);
    gtk_box_append(GTK_BOX(pause_add_row), pause_add);
    gtk_box_append(GTK_BOX(box), pause_add_row);

    GPtrArray *paused = adblock_paused_list(app->adblock);
    if (paused->len == 0) {
        gtk_box_append(GTK_BOX(box), adblock_section_label("None — blocking is on everywhere.", "hint"));
    }
    for (guint i = 0; i < paused->len; i++) {
        const char *host = g_ptr_array_index(paused, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_add_css_class(row, "adblock-row");
        GtkWidget *label = adblock_section_label(host, "adblock-title");
        gtk_widget_set_hexpand(label, TRUE);
        GtkWidget *remove = gtk_button_new_with_label("Remove");
        g_object_set_data_full(G_OBJECT(remove), "host", g_strdup(host), g_free);
        g_signal_connect(remove, "clicked", G_CALLBACK(on_adblock_pause_remove), app);
        gtk_box_append(GTK_BOX(row), label);
        gtk_box_append(GTK_BOX(row), remove);
        gtk_box_append(GTK_BOX(box), row);
    }
    g_ptr_array_unref(paused);

    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    // Filter lists.
    gtk_box_append(GTK_BOX(box), adblock_section_label("Filter lists", "heading"));
    gtk_box_append(GTK_BOX(box), adblock_section_label(
        "Adblock Plus syntax. Add a local file path or an http(s) URL; built-in lists ship with Search.",
        "hint"));
    GtkWidget *source_add_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(source_add_row, "adblock-input");
    GtkWidget *source_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(source_entry), "https://example.com/filters.txt or /path/to/list.txt");
    gtk_widget_set_hexpand(source_entry, TRUE);
    g_signal_connect(source_entry, "activate", G_CALLBACK(on_adblock_source_entry), app);
    GtkWidget *source_add = gtk_button_new_with_label("Add List");
    g_object_set_data(G_OBJECT(source_add), "entry", source_entry);
    g_signal_connect(source_add, "clicked", G_CALLBACK(on_adblock_source_add), app);
    gtk_box_append(GTK_BOX(source_add_row), source_entry);
    gtk_box_append(GTK_BOX(source_add_row), source_add);
    gtk_box_append(GTK_BOX(box), source_add_row);

    guint enabled_lists = 0, total_rules = 0, total_skipped = 0;
    for (guint i = 0; i < adblock_list_count(app->adblock); i++) {
        AdblockList *list = adblock_list_at(app->adblock, i);
        if (list == NULL) continue;
        if (list->enabled) {
            enabled_lists++;
            total_rules += list->rules;
            total_skipped += list->skipped;
        }
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_add_css_class(row, "adblock-list-row");
        GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *check = gtk_check_button_new();
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), list->enabled);
        g_object_set_data_full(G_OBJECT(check), "list-id", g_strdup(list->id), g_free);
        g_signal_connect(check, "toggled", G_CALLBACK(on_adblock_list_toggle), app);
        char *title = list->builtin ? g_strdup_printf("%s (built-in)", list->title)
                                    : g_strdup(list->title);
        GtkWidget *title_label = adblock_section_label(title, "adblock-title");
        g_free(title);
        gtk_widget_set_hexpand(title_label, TRUE);
        gtk_box_append(GTK_BOX(head), check);
        gtk_box_append(GTK_BOX(head), title_label);
        if (!list->builtin) {
            GtkWidget *remove = gtk_button_new_with_label("Remove");
            g_object_set_data_full(G_OBJECT(remove), "list-id", g_strdup(list->id), g_free);
            g_signal_connect(remove, "clicked", G_CALLBACK(on_adblock_list_remove), app);
            gtk_box_append(GTK_BOX(head), remove);
        }
        gtk_box_append(GTK_BOX(row), head);
        if (!list->builtin) {
            GtkWidget *source_label = adblock_section_label(list->source, "adblock-source");
            gtk_label_set_ellipsize(GTK_LABEL(source_label), PANGO_ELLIPSIZE_MIDDLE);
            gtk_box_append(GTK_BOX(row), source_label);
        }
        char *when = adblock_format_time(list->updated);
        GString *status = g_string_new(NULL);
        g_string_append_printf(status, "%u rules, %u skipped", list->rules, list->skipped);
        if (when[0] != '\0') g_string_append_printf(status, " · updated %s", when);
        if (list->error != NULL && list->error[0] != '\0') g_string_append_printf(status, " · %s", list->error);
        g_free(when);
        GtkWidget *status_label = adblock_section_label(status->str, "adblock-status");
        g_string_free(status, TRUE);
        gtk_box_append(GTK_BOX(row), status_label);
        gtk_box_append(GTK_BOX(box), row);
    }

    GtkWidget *summary = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(summary, "adblock-row");
    char *summary_text = g_strdup_printf("%u active lists · %u rules · %u skipped · %s",
                                         enabled_lists, total_rules, total_skipped,
                                         app->adblock_compiling ? "compiling…"
                                         : (app->adblock_filter != NULL ? "filter ready" : "no filter"));
    GtkWidget *summary_label = adblock_section_label(summary_text, "heading");
    g_free(summary_text);
    gtk_widget_set_hexpand(summary_label, TRUE);
    GtkWidget *update = gtk_button_new_with_label("Update now");
    g_signal_connect(update, "clicked", G_CALLBACK(on_adblock_update_now), app);
    gtk_box_append(GTK_BOX(summary), summary_label);
    gtk_box_append(GTK_BOX(summary), update);
    gtk_box_append(GTK_BOX(box), summary);

    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    // Diagnostics for each open tab. WebKit's content-filter API does not
    // report the number of blocked requests, so what is shown is the state
    // that was applied to the tab: site, on/off and how many lists/rules.
    gtk_box_append(GTK_BOX(box), adblock_section_label("Open tabs", "heading"));
    gtk_box_append(GTK_BOX(box), adblock_section_label(
        "What each tab has attached now; WebKit does not report a blocked-request count.", "hint"));
    guint tab_rows = 0;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            char *host = tab->adblock_host ? g_strdup(tab->adblock_host) : host_of(tab_url(tab));
            const char *state;
            if (!app->settings->block_ads) state = "blocking off";
            else if (tab->adblock_paused) state = "off for this site";
            else if (!tab->adblock_active) state = app->adblock_compiling ? "compiling" : "no filter";
            else state = "on";
            char *line = g_strdup_printf("%s — %s (%u lists, %u rules)", host ? host : "(no site)", state,
                                         tab->adblock_lists, tab->adblock_rules);
            GtkWidget *label = adblock_section_label(line, "adblock-tabs");
            g_free(line);
            g_free(host);
            gtk_box_append(GTK_BOX(box), label);
            tab_rows++;
        }
    }
    if (tab_rows == 0) gtk_box_append(GTK_BOX(box), adblock_section_label("No open tabs.", "hint"));
}

static GtkWidget *build_adblock_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_add_css_class(box, "adblock-page");
    app->adblock_page_box = box;
    g_object_add_weak_pointer(G_OBJECT(box), (gpointer *)&app->adblock_page_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    adblock_page_refresh(app);
    return scroll;
}

static void setup_adblock(App *app) {
    char *config = app_config_path(app, "adblock.ini");
    app->adblock = adblock_open(config);
    g_free(config);
    char *dir = app_data_path(app, "filters");
    g_mkdir_with_parents(dir, 0700);
    app->filter_store = webkit_user_content_filter_store_new(dir);
    g_free(dir);
    app->adblock_session = soup_session_new();
    soup_session_set_timeout(app->adblock_session, 20);

    adblock_list_add(app->adblock, "base", "Search built-in list", "builtin:base", TRUE);
    adblock_list_add(app->adblock, "media", "YouTube and SoundCloud", "builtin:media", TRUE);

    // Local lists and list caches are read before the first compile; a URL
    // with no cached copy is fetched in the background, and a URL with a
    // cached copy uses the cache until Update now.
    for (guint i = 0; i < adblock_list_count(app->adblock); i++) {
        AdblockList *list = adblock_list_at(app->adblock, i);
        if (list == NULL || list->builtin) continue;
        char *cached = adblock_cached_text(app, list->id);
        if (cached != NULL) {
            g_free(cached);
            continue;
        }
        if (adblock_source_is_url(list->source))
            adblock_fetch_url(app, list->id, list->source);
        else
            adblock_load_local_list(app, list);
    }
    adblock_recompile(app);
}

// ── custom content filters ──────────────────────────────────────────────────

static void on_custom_filter_saved(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    WebKitUserContentFilter *filter =
        webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(source), res, &error);
    if (error) {
        char *msg = g_strdup_printf("Filter error: %s", error->message);
        set_privacy_status(app, msg);
        g_free(msg);
        g_error_free(error);
        return;
    }
    if (app->custom_filter != NULL) webkit_user_content_filter_unref(app->custom_filter);
    app->custom_filter = filter;
    apply_filters_all(app);
}

static void on_custom_filter_removed(GObject *source, GAsyncResult *res, gpointer data) {
    (void)data;
    GError *error = NULL;
    webkit_user_content_filter_store_remove_finish(WEBKIT_USER_CONTENT_FILTER_STORE(source), res, &error);
    if (error) g_error_free(error);
}

static void recompile_custom_filters(App *app) {
    if (app->custom == NULL || app->filter_store == NULL) return;
    FilterCompileResult *result = custom_filters_compile(app->custom);
    GString *status = g_string_new(NULL);
    if (result->errors->len > 0) {
        g_string_append(status, "Filter error: ");
        guint shown = MIN(result->errors->len, 3u);
        for (guint i = 0; i < shown; i++) {
            if (i) g_string_append(status, "; ");
            g_string_append(status, (const char *)g_ptr_array_index(result->errors, i));
        }
        if (result->errors->len > shown)
            g_string_append_printf(status, "; … %u more", result->errors->len - shown);
        g_string_append(status, ".");
    } else if (result->accepted == 0) {
        g_string_append(status, "No custom filter rules are enabled.");
    } else {
        g_string_append_printf(status, "%u custom rule%s compiled.", result->accepted,
                               result->accepted == 1 ? "" : "s");
    }
    set_privacy_status(app, status->str);
    g_string_free(status, TRUE);

    if (result->accepted == 0) {
        if (app->custom_filter != NULL) {
            webkit_user_content_filter_unref(app->custom_filter);
            app->custom_filter = NULL;
        }
        apply_filters_all(app);
        webkit_user_content_filter_store_remove(app->filter_store, "custom", NULL,
                                                on_custom_filter_removed, app);
    } else {
        GBytes *source = g_bytes_new(result->json, strlen(result->json));
        webkit_user_content_filter_store_save(app->filter_store, "custom", source, NULL,
                                              on_custom_filter_saved, app);
        g_bytes_unref(source);
    }
    filters_compile_result_free(result);
}

// ── settings window ─────────────────────────────────────────────────────────

static void on_engine_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    app->settings->engine = (Engine)selected;
    settings_save(app->settings);
    if (app->entry != NULL) {
        refresh_suggestions(app, gtk_editable_get_text(GTK_EDITABLE(app->entry)));
    }
}

static void on_theme_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    app->settings->theme = (Theme)selected;
    settings_save(app->settings);
    apply_theme(app);
}

// ── Settings › Appearance: new tab background and page darkening ────────────

static const char *COLOR_SWATCH_CLASSES[] = {
    "preset-color-slate", "preset-color-navy", "preset-color-moss",
    "preset-color-plum", "preset-color-clay", "preset-color-charcoal",
};

static void appearance_update_bg_dropdown(App *app) {
    if (app->appearance_bg_dropdown != NULL && GTK_IS_DROP_DOWN(app->appearance_bg_dropdown)) {
        gtk_drop_down_set_selected(GTK_DROP_DOWN(app->appearance_bg_dropdown),
                                   (guint)app->settings->newtab_bg);
    }
}

static void appearance_update_image_label(App *app) {
    if (app->appearance_image_label == NULL || !GTK_IS_LABEL(app->appearance_image_label)) return;
    const char *path = app->settings->newtab_image;
    if (path != NULL && path[0] != '\0') {
        char *base = g_path_get_basename(path);
        char *text = g_strdup_printf("Using %s", base);
        gtk_label_set_text(GTK_LABEL(app->appearance_image_label), text);
        g_free(text);
        g_free(base);
    } else {
        gtk_label_set_text(GTK_LABEL(app->appearance_image_label), "No image selected.");
    }
}

static void appearance_mark_preset_active(GtkWidget *button) {
    GtkWidget *parent = gtk_widget_get_parent(button);
    if (parent == NULL) return;
    for (GtkWidget *child = gtk_widget_get_first_child(parent); child != NULL;
         child = gtk_widget_get_next_sibling(child)) {
        if (!gtk_widget_has_css_class(child, "preset-swatch")) continue;
        if (child == button) gtk_widget_add_css_class(child, "active");
        else gtk_widget_remove_css_class(child, "active");
    }
}

static void on_newtab_bg_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION || selected > NEWTAB_BG_IMAGE) return;
    NewTabBackground bg = (NewTabBackground)selected;
    if (bg == app->settings->newtab_bg) return;
    app->settings->newtab_bg = bg;
    settings_save(app->settings);
    refresh_newtab_pages(app);
}

static void on_newtab_color_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    char *trim = g_strstrip(g_strdup(gtk_editable_get_text(editable)));
    if (!settings_valid_hex_color(trim)) {
        g_free(trim);
        return;
    }
    gboolean changed = FALSE;
    if (g_strcmp0(trim, app->settings->newtab_color) != 0) {
        g_free(app->settings->newtab_color);
        app->settings->newtab_color = g_strdup(trim);
        changed = TRUE;
    }
    if (app->settings->newtab_bg != NEWTAB_BG_COLOR) {
        app->settings->newtab_bg = NEWTAB_BG_COLOR;
        changed = TRUE;
        appearance_update_bg_dropdown(app);
    }
    g_free(trim);
    if (changed) {
        settings_save(app->settings);
        refresh_newtab_pages(app);
    }
}

static void on_color_preset_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    const char *color = g_object_get_data(G_OBJECT(button), "color");
    if (color == NULL || !settings_valid_hex_color(color)) return;
    if (app->appearance_color_entry != NULL && GTK_IS_EDITABLE(app->appearance_color_entry))
        gtk_editable_set_text(GTK_EDITABLE(app->appearance_color_entry), color);
    gboolean changed = FALSE;
    if (g_strcmp0(color, app->settings->newtab_color) != 0) {
        g_free(app->settings->newtab_color);
        app->settings->newtab_color = g_strdup(color);
        changed = TRUE;
    }
    if (app->settings->newtab_bg != NEWTAB_BG_COLOR) {
        app->settings->newtab_bg = NEWTAB_BG_COLOR;
        changed = TRUE;
    }
    appearance_mark_preset_active(GTK_WIDGET(button));
    appearance_update_bg_dropdown(app);
    if (changed) {
        settings_save(app->settings);
        refresh_newtab_pages(app);
    }
}

static void on_gradient_preset_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(button), "preset-id");
    if (id == NULL || settings_gradient_find(id) == NULL) return;
    g_free(app->settings->newtab_gradient);
    app->settings->newtab_gradient = g_strdup(id);
    app->settings->newtab_bg = NEWTAB_BG_GRADIENT;
    appearance_mark_preset_active(GTK_WIDGET(button));
    appearance_update_bg_dropdown(app);
    settings_save(app->settings);
    refresh_newtab_pages(app);
}

static void on_mural_preset_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(button), "preset-id");
    if (id == NULL || settings_mural_find(id) == NULL) return;
    g_free(app->settings->newtab_mural);
    app->settings->newtab_mural = g_strdup(id);
    app->settings->newtab_bg = NEWTAB_BG_MURAL;
    appearance_mark_preset_active(GTK_WIDGET(button));
    appearance_update_bg_dropdown(app);
    settings_save(app->settings);
    refresh_newtab_pages(app);
}

static void apply_background_image_file(App *app, GFile *file) {
    char *src = g_file_get_path(file);
    if (src == NULL) return;
    char *lower = g_ascii_strdown(src, -1);
    gboolean png = g_str_has_suffix(lower, ".png");
    gboolean jpg = g_str_has_suffix(lower, ".jpg") || g_str_has_suffix(lower, ".jpeg");
    g_free(lower);
    if (!png && !jpg) {
        if (app->appearance_image_label != NULL && GTK_IS_LABEL(app->appearance_image_label))
            gtk_label_set_text(GTK_LABEL(app->appearance_image_label), "Please choose a PNG or JPEG image.");
        g_free(src);
        return;
    }
    char *dir = app_config_path(app, "backgrounds");
    g_mkdir_with_parents(dir, 0700);
    char *base = g_path_get_basename(src);
    char *dest = g_build_filename(dir, base, NULL);
    gboolean ok = TRUE;
    if (g_strcmp0(src, dest) != 0) {
        GFile *df = g_file_new_for_path(dest);
        GError *copy_error = NULL;
        ok = g_file_copy(file, df, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, &copy_error);
        g_object_unref(df);
        if (!ok && copy_error != NULL) {
            g_warning("search: could not copy background image: %s", copy_error->message);
            g_error_free(copy_error);
        }
    }
    if (ok) {
        g_free(app->settings->newtab_image);
        app->settings->newtab_image = g_strdup(dest);
        app->settings->newtab_bg = NEWTAB_BG_IMAGE;
        appearance_update_bg_dropdown(app);
        appearance_update_image_label(app);
        settings_save(app->settings);
        refresh_newtab_pages(app);
    } else if (app->appearance_image_label != NULL && GTK_IS_LABEL(app->appearance_image_label)) {
        gtk_label_set_text(GTK_LABEL(app->appearance_image_label), "Could not copy that image.");
    }
    g_free(base);
    g_free(dest);
    g_free(dir);
    g_free(src);
}

static void on_background_chooser_response(GtkDialog *dialog, gint response, gpointer data) {
    App *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        if (file != NULL) {
            apply_background_image_file(app, file);
            g_object_unref(file);
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void on_background_choose_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkWindow *parent = app->settings_window != NULL ? GTK_WINDOW(app->settings_window)
                                                     : GTK_WINDOW(app->window);
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Choose New Tab Background", parent, GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 820, 600);
    GtkFileFilter *filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "Images (PNG, JPEG)");
    gtk_file_filter_add_mime_type(filter, "image/png");
    gtk_file_filter_add_mime_type(filter, "image/jpeg");
    gtk_file_filter_add_suffix(filter, "png");
    gtk_file_filter_add_suffix(filter, "jpg");
    gtk_file_filter_add_suffix(filter, "jpeg");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
    g_object_unref(filter);
    g_signal_connect(dialog, "response", G_CALLBACK(on_background_chooser_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void on_background_remove_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    g_free(app->settings->newtab_image);
    app->settings->newtab_image = g_strdup("");
    if (app->settings->newtab_bg == NEWTAB_BG_IMAGE) app->settings->newtab_bg = NEWTAB_BG_PLAIN;
    appearance_update_bg_dropdown(app);
    appearance_update_image_label(app);
    settings_save(app->settings);
    refresh_newtab_pages(app);
}

static void on_darken_light_pages_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->darken_light_pages = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    refresh_page_styles_all(app);
}

static void on_standard_menu_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->standard_menu = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_reduce_motion_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->reduce_motion = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_surface_settings(app);
}

static void on_glass_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->glass = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_surface_settings(app);
}

static void on_scrollbar_style_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    if (selected == 1) app->settings->scrollbars = SCROLLBARS_OVERLAY;
    else if (selected == 2) app->settings->scrollbars = SCROLLBARS_HIDDEN;
    else app->settings->scrollbars = SCROLLBARS_SYSTEM;
    settings_save(app->settings);
    refresh_page_styles_all(app);
    apply_surface_settings(app);
}

static void on_fullscreen_hide_sidebar_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->fullscreen_hide_sidebar = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_reader_font_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    int size = READER_FONT_MIN + (int)selected;
    if (size > READER_FONT_MAX) size = READER_FONT_MAX;
    app->settings->reader_font_size = size;
    settings_save(app->settings);
    apply_reader_options(app);
}

static void on_reader_width_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    static const int widths[] = {520, 680, 860};
    if (selected >= G_N_ELEMENTS(widths)) return;
    app->settings->reader_line_width = widths[selected];
    settings_save(app->settings);
    apply_reader_options(app);
}

static void on_reader_theme_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    if (selected > READER_THEME_SEPIA) return;
    app->settings->reader_theme = (ReaderTheme)selected;
    settings_save(app->settings);
    apply_reader_options(app);
}

static void on_adblock_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->block_ads = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_block_ads(app);
    menu_refresh(app);
}

static void on_restore_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->restore_session = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    menu_refresh(app);
}

// ── Security: at-rest encryption and vault/security status ─────────────────
typedef struct {
    App *app;
    GtkWidget *enc_status;
    GtkWidget *key_status;
} SecurityUi;

static void security_ui_update(SecurityUi *sui) {
    if (sui == NULL || sui->app == NULL) return;
    App *app = sui->app;
    Shared *sh = app_shared(app);
    gboolean on = app->settings->encrypt_at_rest;

    if (sui->enc_status != NULL) {
        gtk_label_set_text(GTK_LABEL(sui->enc_status),
                           on ? "At-rest encryption: On — history, session and closed tabs are sealed with AES-256-GCM."
                              : "At-rest encryption: Off — history and session are stored as plain text (permissions 0600).");
        gtk_widget_remove_css_class(sui->enc_status, "security-on");
        gtk_widget_remove_css_class(sui->enc_status, "security-off");
        gtk_widget_add_css_class(sui->enc_status, on ? "security-on" : "security-off");
    }
    if (sui->key_status != NULL) {
        const char *text;
        if (sh != NULL && sh->atrest_key_ready && sh->atrest_key_from_keyring) {
            text = "Key storage: desktop keyring (libsecret)";
        } else if (sh != NULL && sh->atrest_key_ready && sh->atrest_key_from_file) {
            text = "Key storage: key file (0600 fallback; no keyring service available)";
        } else {
            text = "Key storage: not created yet — the 256-bit key is created when encryption is enabled";
        }
        gtk_label_set_text(GTK_LABEL(sui->key_status), text);
    }
}

static void on_atrest_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    gboolean want = gtk_switch_get_active(GTK_SWITCH(sw));
    Shared *sh = app_shared(app);
    Runtime *rt = app_runtime(app);
    SecurityUi *sui = g_object_get_data(G_OBJECT(sw), "security-ui");
    gboolean key_ok = TRUE;
    if (want) key_ok = sh != NULL && rt != NULL && shared_atrest_key_ensure(rt, sh, app->profile_id);
    if (want && !key_ok) {
        // No key and no writable fallback: do not pretend the data is sealed.
        app->settings->encrypt_at_rest = FALSE;
        settings_save(app->settings);
        g_signal_handlers_block_by_func(sw, on_atrest_switch, app);
        gtk_switch_set_active(GTK_SWITCH(sw), FALSE);
        g_signal_handlers_unblock_by_func(sw, on_atrest_switch, app);
        if (sui && sui->enc_status != NULL)
            gtk_label_set_text(GTK_LABEL(sui->enc_status),
                               "At-rest encryption: Off — no encryption key could be created.");
        return;
    }
    app->settings->encrypt_at_rest = want;
    settings_save(app->settings);
    if (sh != NULL) history_set_encryption(sh->history, want ? sh->atrest_key : NULL, want);
    save_session_now(app); // rewrite session.ini (and closed tabs) sealed or plain, 0600
    security_ui_update(sui);
}

static GtkWidget *build_security_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    SecurityUi *sui = g_new0(SecurityUi, 1);
    sui->app = app;

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(card, "security-card");
    GtkWidget *heading = gtk_label_new("Vault & Security Status");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "security-heading");
    gtk_box_append(GTK_BOX(card), heading);

    sui->enc_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(sui->enc_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(sui->enc_status), TRUE);
    gtk_widget_add_css_class(sui->enc_status, "security-status");
    gtk_box_append(GTK_BOX(card), sui->enc_status);

    sui->key_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(sui->key_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(sui->key_status), TRUE);
    gtk_widget_add_css_class(sui->key_status, "security-status");
    gtk_box_append(GTK_BOX(card), sui->key_status);

    static const char *static_rows[] = {
        "File permissions: config and data folders 0700, files 0600",
        "Saved passwords and autofill cards: desktop keyring (libsecret), not written to disk",
        "Form security: password fields hardened (autocomplete=off / current-password), no plaintext input logging",
        "Limits: bookmarks and settings.ini stay plain text with 0600 permissions; keyring strength depends on the desktop's Secret Service",
        NULL,
    };
    for (int i = 0; static_rows[i] != NULL; i++) {
        GtkWidget *row_label = gtk_label_new(static_rows[i]);
        gtk_label_set_xalign(GTK_LABEL(row_label), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(row_label), TRUE);
        gtk_widget_add_css_class(row_label, "security-detail");
        gtk_box_append(GTK_BOX(card), row_label);
    }
    gtk_box_append(GTK_BOX(box), card);

    GtkWidget *toggle = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(toggle), app->settings->encrypt_at_rest);
    g_object_set_data_full(G_OBJECT(toggle), "security-ui", sui, g_free);
    g_signal_connect(toggle, "notify::active", G_CALLBACK(on_atrest_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Encrypt history and session at rest",
                                      "Seals history.jsonl, session.ini and the closed-tab list with AES-256-GCM. "
                                      "The key lives in the desktop keyring (or a 0600 key file fallback). "
                                      "Existing plain files are migrated on the next save; turning it off writes them back as plain text (0600).",
                                      toggle));
    security_ui_update(sui);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static void on_tab_sleep_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->tab_sleep_enabled = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    if (!app->settings->tab_sleep_enabled) tab_wake_all(app);
    else tab_sleep_sweep(app);
}

static void on_tab_sleep_minutes(GtkSpinButton *spin, gpointer data) {
    App *app = data;
    int minutes = gtk_spin_button_get_value_as_int(spin);
    if (minutes < 1) minutes = 1;
    if (minutes > 240) minutes = 240;
    app->settings->tab_sleep_minutes = minutes;
    settings_save(app->settings);
}

static void on_tab_sleep_max_tabs(GtkSpinButton *spin, gpointer data) {
    App *app = data;
    int max_tabs = gtk_spin_button_get_value_as_int(spin);
    if (max_tabs < 2) max_tabs = 2;
    if (max_tabs > 100) max_tabs = 100;
    app->settings->tab_sleep_max_tabs = max_tabs;
    settings_save(app->settings);
    tab_sleep_sweep(app);
}

static void on_warn_duplicate_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->warn_download_duplicates = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_ask_where_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->ask_where_to_save = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_remember_folder_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->remember_download_folder = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_always_show_downloads_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->always_show_downloads = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    update_downloads_button(app);
}

static void on_download_notifications_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->download_notifications = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_suggest_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->suggest = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    if (app->entry != NULL) {
        refresh_suggestions(app, gtk_editable_get_text(GTK_EDITABLE(app->entry)));
    }
}

static void on_inspector_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->web_inspector = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_developer_extras(app);
}

static void on_developer_local_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->developer_local = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    menu_refresh(app);
}

static void on_translate_enabled_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->translate_enabled = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_translate_target_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    gsize count = 0;
    const TranslateLanguage *langs = translate_languages(&count);
    if (selected >= count) return;
    g_free(app->settings->translate_target);
    app->settings->translate_target = g_strdup(langs[selected].code);
    settings_save(app->settings);
}

static void on_translate_endpoint_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    g_free(app->settings->translate_endpoint);
    app->settings->translate_endpoint = g_strdup(gtk_editable_get_text(editable));
    settings_save(app->settings);
}

static void ai_key_status_update(App *app) {
    if (app == NULL || app->ai_key_status == NULL) return;
    char *id = ai_endpoint_id(app->settings->ai_endpoint);
    const char *place = id ? id : "this endpoint";
    gboolean saved = ai_secrets_has(app->ai_secrets, app->settings->ai_endpoint);
    char *text;
    if (saved) text = g_strdup_printf("Key saved in the system keyring for %s.", place);
    else text = g_strdup_printf("No key saved for %s (optional on this machine).", place);
    gtk_label_set_text(GTK_LABEL(app->ai_key_status), text);
    g_free(text);
    g_free(id);
}

static void on_ai_enabled_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->ai_enabled = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    menu_refresh(app);
}

static void on_ai_endpoint_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    g_free(app->settings->ai_endpoint);
    app->settings->ai_endpoint = g_strdup(gtk_editable_get_text(editable));
    settings_save(app->settings);
    ai_key_status_update(app);
}

static void on_ai_model_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    g_free(app->settings->ai_model);
    app->settings->ai_model = g_strdup(gtk_editable_get_text(editable));
    settings_save(app->settings);
}

static void on_ai_key_save(GtkButton *button, gpointer data) {
    App *app = data;
    GtkEntry *entry = g_object_get_data(G_OBJECT(button), "key-entry");
    if (entry == NULL) return;
    char *trimmed = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry))));
    if (trimmed[0] == '\0') {
        if (app->ai_key_status)
            gtk_label_set_text(GTK_LABEL(app->ai_key_status), "Type an API key first.");
        g_free(trimmed);
        return;
    }
    gboolean ok = ai_secrets_store(app->ai_secrets, app->settings->ai_endpoint, trimmed);
    memset(trimmed, 0, strlen(trimmed));
    g_free(trimmed);
    if (ok) {
        gtk_editable_set_text(GTK_EDITABLE(entry), "");
        if (app->ai_key_status)
            gtk_label_set_text(GTK_LABEL(app->ai_key_status),
                               "Key saved in the system keyring.");
    } else if (app->ai_key_status) {
        gtk_label_set_text(GTK_LABEL(app->ai_key_status),
                           "Could not save the key to the system keyring.");
    }
}

static void on_ai_key_remove(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    ai_secrets_clear(app->ai_secrets, app->settings->ai_endpoint);
    ai_key_status_update(app);
}

static void on_layout_changed(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    app->settings->layout = selected == 1 ? LAYOUT_TOP_TABS : LAYOUT_SIDEBAR;
    settings_save(app->settings);
    apply_layout(app);
}

static void on_sidebar_icons_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->sidebar_icons_only = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_sidebar_newtab_toggled(GtkCheckButton *check, gpointer data) {
    App *app = data;
    app->settings->sidebar_show_newtab = gtk_check_button_get_active(check);
    settings_save(app->settings);
    update_sidebar_buttons(app);
}

static void on_sidebar_bookmarks_toggled(GtkCheckButton *check, gpointer data) {
    App *app = data;
    app->settings->sidebar_show_bookmarks = gtk_check_button_get_active(check);
    settings_save(app->settings);
    update_sidebar_buttons(app);
}

static void on_sidebar_downloads_toggled(GtkCheckButton *check, gpointer data) {
    App *app = data;
    app->settings->sidebar_show_downloads = gtk_check_button_get_active(check);
    settings_save(app->settings);
    update_sidebar_buttons(app);
    update_downloads_button(app);
}

static void on_sidebar_profile_toggled(GtkCheckButton *check, gpointer data) {
    App *app = data;
    app->settings->sidebar_show_profile = gtk_check_button_get_active(check);
    settings_save(app->settings);
    update_sidebar_buttons(app);
}

static void on_tabs_contrast_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->high_contrast_tabs = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_tabs_roomy_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->roomy_tabs = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_accessibility_reduced_motion_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->reduced_motion = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_accessibility_focus_rings_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->focus_rings = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}

static void on_accessibility_tidy_titles_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->tidy_titles = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_layout(app);
}
static void shortcuts_apply_accels(App *app) {
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    for (gsize i = 0; i < count; i++) {
        const MenuItem *item = &items[i];
        if (item->action == NULL) continue;
        if (item->kind != MENU_ITEM_ACTION && item->kind != MENU_ITEM_CHECK) continue;
        const ShortcutSpec *spec = shortcuts_spec_find(item->action);
        if (spec == NULL) continue;
        char *full = g_strdup_printf("win.%s", item->action);
        char *accel = keycombo_to_accel(shortcuts_combo(app->shortcuts, spec));
        if (accel != NULL) {
            const char *accels[] = {accel, NULL};
            gtk_application_set_accels_for_action(app->gapp, full, accels);
        } else {
            const char *none[] = {NULL};
            gtk_application_set_accels_for_action(app->gapp, full, none);
        }
        g_free(accel);
        g_free(full);
    }
}

// ── settings: Keyboard & Mouse › Shortcuts ──────────────────────────────────

// What is held while hovering a link to peek, in the order the drop-down
// lists them.
static const PeekModifier peek_choices[] = {PEEK_SHIFT, PEEK_ALT, PEEK_CTRL, PEEK_SUPER, PEEK_NONE};

typedef struct {
    const ShortcutSpec *spec;
    GtkWidget *key_button;
    GtkWidget *reset_button;
} ShortcutRow;

typedef struct PasswordsUi PasswordsUi;
typedef struct AutofillUi AutofillUi;

typedef struct {
    App *app;
    GtkWidget *window;
    GtkWidget *stack;
    GtkListBox *page_list;
    GHashTable *page_rows; // page id -> GtkListBoxRow*
    GtkWidget *search_entry;
    GtkWidget *search_count;
    GtkWidget *search_results;
    const char *current_page;
    gboolean switching; // set while selecting a page programmatically
    GtkWidget *space_drop;
    GtkWidget *peek_drop;
    GtkWidget *sites_box; // rows in Settings › Site permissions
    GArray *rows; // ShortcutRow
    gboolean updating; // set while refresh() fills the widgets back in
    PasswordsUi *passwords;
    AutofillUi *autofill;
    GtkWidget *advanced_status;

    // Integration page
    GtkWidget *integration_status;

    // Privacy page
    GtkWidget *privacy_status;
    GtkWidget *privacy_rules;
    GtkWidget *privacy_entry;
    GtkWidget *clear_history;
    GtkWidget *clear_cache;
    GtkWidget *clear_cookies;
    GtkWidget *clear_site_data;
    GtkWidget *clear_downloads;
    GtkWidget *clear_range;

    // Omnibox page
    GtkWidget *keywords_box;
    GtkWidget *keyword_word;
    GtkWidget *keyword_template;
    GtkWidget *keyword_status;
} SettingsUi;

struct PasswordsUi {
    SettingsUi *ui;
    GtkWidget *page;
    GtkWidget *list;
    GtkWidget *search;
    GtkWidget *toast;
    GtkWidget *count;
    guint toast_source;
    GPtrArray *creds; // Credential* from the keyring, owned
};

static void settings_ui_refresh(SettingsUi *ui);
static void open_capture(SettingsUi *ui, const ShortcutSpec *spec);
static void passwords_ui_free(PasswordsUi *pui);
static void autofill_ui_free(AutofillUi *aui);
static void privacy_rules_refresh(SettingsUi *ui);

static void set_privacy_status(App *app, const char *text) {
    if (app == NULL) return;
    SettingsUi *ui = app->settings_ui;
    if (ui != NULL && ui->privacy_status != NULL && GTK_IS_LABEL(ui->privacy_status))
        gtk_label_set_text(GTK_LABEL(ui->privacy_status), text ? text : "");
}

static void settings_ui_free(gpointer data) {
    SettingsUi *ui = data;
    if (ui == NULL) return;
    passwords_ui_free(ui->passwords);
    autofill_ui_free(ui->autofill);
    if (ui->page_rows != NULL) g_hash_table_unref(ui->page_rows);
    if (ui->rows != NULL) g_array_free(ui->rows, TRUE);
    g_free(ui);
}

static void on_space_numbers_changed(GObject *drop, GParamSpec *spec, gpointer data) {
    (void)spec;
    SettingsUi *ui = data;
    if (ui->updating) return;
    gboolean on_ctrl = gtk_drop_down_get_selected(GTK_DROP_DOWN(drop)) == 1;
    shortcuts_set_space_numbers_on_ctrl(ui->app->shortcuts, on_ctrl);
    shortcuts_save(ui->app->shortcuts);
    shortcuts_apply_accels(ui->app);
    settings_ui_refresh(ui);
    menu_refresh(ui->app);
}

static void on_peek_changed(GObject *drop, GParamSpec *spec, gpointer data) {
    (void)spec;
    SettingsUi *ui = data;
    if (ui->updating) return;
    guint index = gtk_drop_down_get_selected(GTK_DROP_DOWN(drop));
    if (index >= G_N_ELEMENTS(peek_choices)) return;
    shortcuts_set_peek_modifier(ui->app->shortcuts, peek_choices[index]);
    shortcuts_save(ui->app->shortcuts);
    apply_peek_modifier(ui->app);
}

static void on_shortcuts_reset_all(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    App *app = ui->app;
    shortcuts_reset_all(app->shortcuts);
    shortcuts_save(app->shortcuts);
    shortcuts_apply_accels(app);
    apply_peek_modifier(app);
    settings_ui_refresh(ui);
    menu_refresh(app);
}

static void on_shortcut_key_clicked(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    const ShortcutSpec *spec = g_object_get_data(G_OBJECT(button), "shortcut-spec");
    open_capture(ui, spec);
}

static void on_shortcut_reset_clicked(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    const ShortcutSpec *spec = g_object_get_data(G_OBJECT(button), "shortcut-spec");
    App *app = ui->app;
    shortcuts_reset(app->shortcuts, spec);
    shortcuts_save(app->shortcuts);
    shortcuts_apply_accels(app);
    settings_ui_refresh(ui);
    menu_refresh(app);
}

static void settings_ui_refresh(SettingsUi *ui) {
    for (guint i = 0; i < ui->rows->len; i++) {
        ShortcutRow *row = &g_array_index(ui->rows, ShortcutRow, i);
        KeyCombo combo = shortcuts_combo(ui->app->shortcuts, row->spec);
        char *text = keycombo_display(combo);
        gtk_button_set_label(GTK_BUTTON(row->key_button), text);
        g_free(text);
        gtk_widget_set_sensitive(row->reset_button,
                                 shortcuts_is_changed(ui->app->shortcuts, row->spec));
    }
    ui->updating = TRUE;
    if (ui->space_drop != NULL) {
        gtk_drop_down_set_selected(GTK_DROP_DOWN(ui->space_drop),
                                   shortcuts_space_numbers_on_ctrl(ui->app->shortcuts) ? 1 : 0);
    }
    if (ui->peek_drop != NULL) {
        PeekModifier peek = shortcuts_peek_modifier(ui->app->shortcuts);
        for (guint i = 0; i < G_N_ELEMENTS(peek_choices); i++) {
            if (peek_choices[i] == peek) {
                gtk_drop_down_set_selected(GTK_DROP_DOWN(ui->peek_drop), i);
                break;
            }
        }
    }
    ui->updating = FALSE;
}

// Recording a key: the dialog takes the next combo, checks it against the
// other commands and stores it. Esc cancels, Backspace clears the key.
typedef struct {
    SettingsUi *ui;
    const ShortcutSpec *spec;
    GtkWidget *window;
    GtkLabel *status;
} CaptureCtx;

static void on_capture_closed(GtkWindow *window, gpointer data) {
    (void)window;
    g_free(data);
}

static gboolean on_capture_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                               GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    CaptureCtx *ctx = data;
    App *app = ctx->ui->app;
    gboolean mods = (state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK)) != 0;

    if (!mods && keyval == GDK_KEY_Escape) {
        gtk_window_destroy(GTK_WINDOW(ctx->window));
        return TRUE;
    }
    if (!mods && (keyval == GDK_KEY_BackSpace || keyval == GDK_KEY_Delete)) {
        shortcuts_clear_combo(app->shortcuts, ctx->spec);
        shortcuts_save(app->shortcuts);
        shortcuts_apply_accels(app);
        settings_ui_refresh(ctx->ui);
        menu_refresh(app);
        gtk_window_destroy(GTK_WINDOW(ctx->window));
        return TRUE;
    }
    KeyCombo combo;
    if (!shortcut_combo_from_event(keyval, state, &combo)) return TRUE; // a modifier on its own
    char *shown = keycombo_display(combo);
    if (!keycombo_usable(combo)) {
        char *msg = g_strdup_printf("%s is typing on its own. Add Ctrl, Alt or Super, or use a function key.",
                                    shown);
        gtk_label_set_text(ctx->status, msg);
        g_free(msg);
        g_free(shown);
        return TRUE;
    }
    const ShortcutSpec *other = shortcuts_conflict(app->shortcuts, ctx->spec, combo);
    if (other != NULL && other != ctx->spec) {
        char *msg = g_strdup_printf("%s is already used by %s.", shown, other->title);
        gtk_label_set_text(ctx->status, msg);
        g_free(msg);
        g_free(shown);
        return TRUE;
    }
    if (!shortcuts_set_combo(app->shortcuts, ctx->spec, combo)) {
        gtk_label_set_text(ctx->status, "That key cannot be used.");
        g_free(shown);
        return TRUE;
    }
    shortcuts_save(app->shortcuts);
    shortcuts_apply_accels(app);
    settings_ui_refresh(ctx->ui);
    menu_refresh(app);
    g_free(shown);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
    return TRUE;
}

static void open_capture(SettingsUi *ui, const ShortcutSpec *spec) {
    if (spec == NULL || ui == NULL || ui->window == NULL) return;
    App *app = ui->app;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Record Shortcut");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 440, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    CaptureCtx *ctx = g_new0(CaptureCtx, 1);
    ctx->ui = ui;
    ctx->spec = spec;
    ctx->window = win;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(box, "settings-box");
    char *title = g_strdup_printf("Shortcut for %s", spec->title);
    GtkWidget *heading = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    g_free(title);
    char *now = keycombo_display(shortcuts_combo(app->shortcuts, spec));
    char *hint = g_strdup_printf("Now %s. Press the new keys. Esc cancels, Backspace clears the key.", now);
    g_free(now);
    ctx->status = GTK_LABEL(gtk_label_new(hint));
    g_free(hint);
    gtk_label_set_wrap(ctx->status, TRUE);
    gtk_label_set_xalign(ctx->status, 0.0f);
    gtk_widget_add_css_class(GTK_WIDGET(ctx->status), "hint");
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(ctx->status));
    gtk_window_set_child(GTK_WINDOW(win), box);

    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_capture_key), ctx);
    gtk_widget_add_controller(win, keys);
    g_signal_connect(win, "destroy", G_CALLBACK(on_capture_closed), ctx);
    gtk_window_present(GTK_WINDOW(win));
}

static void on_settings_closed(GtkWindow *window, gpointer data) {
    (void)window;
    App *app = data;
    app->settings_window = NULL;
    app->settings_ui = NULL;
    app->adblock_page_box = NULL;
    app->appearance_bg_dropdown = NULL;
    app->appearance_color_entry = NULL;
    app->appearance_image_label = NULL;
    app->ai_key_status = NULL;
    app->update_status_label = NULL;
}

static void on_settings_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->settings_window) gtk_window_destroy(GTK_WINDOW(app->settings_window));
}

static GtkWidget *settings_label_row(const char *heading, const char *hint, GtkWidget *control) {
    const char *heading_text = i18n_tr(heading);
    const char *hint_text = hint ? i18n_tr(hint) : NULL;
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_widget_add_css_class(row, "settings-row");
    GtkWidget *h = gtk_label_new(heading_text);
    gtk_label_set_xalign(GTK_LABEL(h), 0.0f);
    gtk_widget_add_css_class(h, "heading");
    gtk_box_append(GTK_BOX(row), h);
    if (hint_text) {
        GtkWidget *hi = gtk_label_new(hint_text);
        gtk_label_set_xalign(GTK_LABEL(hi), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(hi), TRUE);
        gtk_widget_add_css_class(hi, "hint");
        gtk_box_append(GTK_BOX(row), hi);
    }
    if (control) {
        gtk_widget_set_halign(control, GTK_ALIGN_START);
        widget_set_accessible_label(control, heading_text);
        if (hint_text) widget_set_accessible_description(control, hint_text);
        gtk_box_append(GTK_BOX(row), control);
    }
    return row;
}

// ── blocked popup bar ───────────────────────────────────────────────────────

static void show_blocked_popup_bar(App *app) {
    if (app->popup_label == NULL || app->popup_revealer == NULL) return;
    guint count = app->blocked_popups ? app->blocked_popups->len : 0;
    char *text = count > 1 ? g_strdup_printf("Popup blocked — %u blocked", count)
                           : g_strdup("Popup blocked");
    gtk_label_set_text(app->popup_label, text);
    g_free(text);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->popup_revealer), TRUE);
}

static void on_popup_show_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GPtrArray *uris = app->blocked_popups;
    app->blocked_popups = g_ptr_array_new_with_free_func(g_free);
    if (uris != NULL) {
        for (guint i = 0; i < uris->len; i++) {
            const char *uri = g_ptr_array_index(uris, i);
            if (uri && uri[0]) app_open_tab(app, uri);
        }
        g_ptr_array_unref(uris);
    }
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->popup_revealer), FALSE);
}

static void on_popup_dismiss_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->popup_revealer), FALSE);
}

// ── Settings › Privacy ──────────────────────────────────────────────────────

static void on_popup_blocker_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->block_popups = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_custom_filters_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->custom_filters = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    apply_filters_all(app);
}

static void clear_downloads(App *app) {
    if (app->downloads == NULL) return;
    for (guint i = 0; i < app->downloads->len; i++) {
        DownloadItem *item = g_ptr_array_index(app->downloads, i);
        detach_and_cancel(item);
    }
    downloads_clear(app->downloads);
    if (app->panel_mode == PANEL_DOWNLOADS) render_panel(app);
    update_downloads_button(app);
}

static void on_website_data_cleared(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    if (!webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(source), res, &error)) {
        char *msg = g_strdup_printf("Could not clear website data: %s",
                                    error ? error->message : "unknown error");
        set_privacy_status(app, msg);
        g_free(msg);
        if (error) g_error_free(error);
        return;
    }
    set_privacy_status(app, "Website cache, cookies and site data cleared.");
}

typedef struct {
    App *app;
    SettingsUi *ui;
    PrivacyRange range;
    gboolean history;
    gboolean cache;
    gboolean cookies;
    gboolean site_data;
    gboolean downloads;
    GtkWidget *window;
} ClearChoice;

static void on_clear_dialog_destroy(GtkWindow *window, gpointer data) {
    (void)window;
    g_free(data);
}

static void on_clear_confirm(GtkButton *button, gpointer data) {
    (void)button;
    ClearChoice *choice = data;
    App *app = choice->app;
    guint history_removed = 0;
    if (choice->history) {
        history_removed = privacy_history_clear(app->history, choice->range, g_get_real_time());
        if (app->panel_mode == PANEL_HISTORY) render_panel(app);
    }
    if (choice->downloads) clear_downloads(app);

    WebKitWebsiteDataTypes types = 0;
    if (choice->cache)
        types |= WEBKIT_WEBSITE_DATA_MEMORY_CACHE | WEBKIT_WEBSITE_DATA_DISK_CACHE |
                 WEBKIT_WEBSITE_DATA_OFFLINE_APPLICATION_CACHE | WEBKIT_WEBSITE_DATA_DOM_CACHE;
    if (choice->cookies)
        types |= WEBKIT_WEBSITE_DATA_COOKIES | WEBKIT_WEBSITE_DATA_SESSION_STORAGE;
    if (choice->site_data)
        types |= WEBKIT_WEBSITE_DATA_LOCAL_STORAGE | WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES |
                 WEBKIT_WEBSITE_DATA_SERVICE_WORKER_REGISTRATIONS | WEBKIT_WEBSITE_DATA_HSTS_CACHE |
                 WEBKIT_WEBSITE_DATA_ITP | WEBKIT_WEBSITE_DATA_DEVICE_ID_HASH_SALT;
    if (types != 0) {
        WebKitWebsiteDataManager *manager =
            webkit_network_session_get_website_data_manager(webkit_network_session_get_default());
        GTimeSpan timespan = (GTimeSpan)privacy_range_span_usec(choice->range);
        webkit_website_data_manager_clear(manager, types, timespan, NULL, on_website_data_cleared, app);
    }

    if (choice->history && !choice->cache && !choice->cookies && !choice->site_data) {
        char *msg = g_strdup_printf("Cleared %u history entries.", history_removed);
        set_privacy_status(app, msg);
        g_free(msg);
    } else if (!choice->cache && !choice->cookies && !choice->site_data) {
        set_privacy_status(app, "Browsing data cleared.");
    }
    gtk_window_destroy(GTK_WINDOW(choice->window));
}

static void on_clear_cancel(GtkButton *button, gpointer data) {
    (void)button;
    ClearChoice *choice = data;
    gtk_window_destroy(GTK_WINDOW(choice->window));
}

static void on_clear_browsing_clicked(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    App *app = ui->app;
    gboolean history = gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->clear_history));
    gboolean cache = gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->clear_cache));
    gboolean cookies = gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->clear_cookies));
    gboolean site = gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->clear_site_data));
    gboolean downloads = gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->clear_downloads));
    if (!history && !cache && !cookies && !site && !downloads) {
        set_privacy_status(app, "Nothing is selected to clear.");
        return;
    }
    guint selected_range = gtk_drop_down_get_selected(GTK_DROP_DOWN(ui->clear_range));
    if (selected_range == GTK_INVALID_LIST_POSITION || selected_range > PRIVACY_RANGE_ALL)
        selected_range = PRIVACY_RANGE_ALL;

    ClearChoice *choice = g_new0(ClearChoice, 1);
    choice->app = app;
    choice->ui = ui;
    choice->range = (PrivacyRange)selected_range;
    choice->history = history;
    choice->cache = cache;
    choice->cookies = cookies;
    choice->site_data = site;
    choice->downloads = downloads;

    GtkWidget *dlg = gtk_window_new();
    choice->window = dlg;
    gtk_window_set_title(GTK_WINDOW(dlg), "Clear Browsing Data");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(ui->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 420, -1);
    gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);
    g_signal_connect(dlg, "destroy", G_CALLBACK(on_clear_dialog_destroy), choice);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new("Clear browsing data?");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);

    GString *summary = g_string_new(NULL);
    g_string_append_printf(summary, "Time range: %s\n\nThis will remove:\n", privacy_range_label(choice->range));
    if (history) g_string_append(summary, "• History entries\n");
    if (cache) g_string_append(summary, "• Cache\n");
    if (cookies) g_string_append(summary, "• Cookies\n");
    if (site) g_string_append(summary, "• Site data (local storage, IndexedDB, service workers)\n");
    if (downloads) g_string_append(summary, "• Download entries\n");
    GtkWidget *details = gtk_label_new(summary->str);
    g_string_free(summary, TRUE);
    gtk_label_set_xalign(GTK_LABEL(details), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(details), TRUE);
    gtk_box_append(GTK_BOX(box), details);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *confirm = gtk_button_new_with_label("Clear");
    gtk_widget_add_css_class(confirm, "destructive-action");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_clear_cancel), choice);
    g_signal_connect(confirm, "clicked", G_CALLBACK(on_clear_confirm), choice);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), confirm);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_present(GTK_WINDOW(dlg));
}

static void on_privacy_rule_toggled(GtkCheckButton *check, gpointer data) {
    SettingsUi *ui = data;
    App *app = ui->app;
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(check), "rule-index"));
    custom_filters_set_enabled(app->custom, index, gtk_check_button_get_active(check));
    GError *error = NULL;
    if (!custom_filters_save(app->custom, &error)) {
        if (error) g_error_free(error);
    }
    recompile_custom_filters(app);
}

static void on_privacy_rule_removed(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    App *app = ui->app;
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "rule-index"));
    if (!custom_filters_remove(app->custom, index)) return;
    GError *error = NULL;
    if (!custom_filters_save(app->custom, &error)) {
        if (error) g_error_free(error);
    }
    privacy_rules_refresh(ui);
    recompile_custom_filters(app);
}

static void privacy_rules_refresh(SettingsUi *ui) {
    if (ui == NULL || ui->privacy_rules == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(ui->privacy_rules)) != NULL)
        gtk_box_remove(GTK_BOX(ui->privacy_rules), child);
    App *app = ui->app;
    guint count = custom_filters_count(app->custom);
    if (count == 0) {
        GtkWidget *empty = gtk_label_new("No custom rules yet.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(ui->privacy_rules), empty);
        return;
    }
    for (guint i = 0; i < count; i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_add_css_class(row, "privacy-rule-row");
        GtkWidget *check = gtk_check_button_new();
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), custom_filters_rule_enabled(app->custom, i));
        gtk_widget_set_tooltip_text(check, "Enable or disable this rule");
        g_object_set_data(G_OBJECT(check), "rule-index", GUINT_TO_POINTER(i));
        g_signal_connect(check, "toggled", G_CALLBACK(on_privacy_rule_toggled), ui);
        GtkWidget *label = gtk_label_new(custom_filters_rule(app->custom, i));
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
        gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_widget_add_css_class(label, "privacy-rule-text");
        GtkWidget *remove = gtk_button_new_with_label("\xe2\x9c\x95");
        gtk_widget_add_css_class(remove, "panel-row-remove");
        gtk_widget_set_focusable(remove, TRUE);
        gtk_widget_set_tooltip_text(remove, "Remove rule");
        g_object_set_data(G_OBJECT(remove), "rule-index", GUINT_TO_POINTER(i));
        g_signal_connect(remove, "clicked", G_CALLBACK(on_privacy_rule_removed), ui);
        gtk_box_append(GTK_BOX(row), check);
        gtk_box_append(GTK_BOX(row), label);
        gtk_box_append(GTK_BOX(row), remove);
        gtk_box_append(GTK_BOX(ui->privacy_rules), row);
    }
}

static void popup_page_refresh_rules(App *app) {
    SettingsUi *ui = app ? app->settings_ui : NULL;
    if (ui != NULL) privacy_rules_refresh(ui);
}

static void on_privacy_add_rule(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    App *app = ui->app;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ui->privacy_entry));
    if (text == NULL || text[0] == '\0') return;
    FilterCompileResult *probe = filters_compile(text);
    if (probe->accepted == 0) {
        GString *msg = g_string_new("Rule error: ");
        g_string_append(msg, probe->errors->len ? (const char *)g_ptr_array_index(probe->errors, 0)
                                                : "not a usable filter rule");
        g_string_append_c(msg, '.');
        set_privacy_status(app, msg->str);
        g_string_free(msg, TRUE);
        filters_compile_result_free(probe);
        return;
    }
    filters_compile_result_free(probe);
    if (!custom_filters_add(app->custom, text)) {
        set_privacy_status(app, "That rule is already in the list.");
        return;
    }
    GError *error = NULL;
    if (!custom_filters_save(app->custom, &error)) {
        char *msg = g_strdup_printf("Could not save custom rules: %s", error ? error->message : "error");
        set_privacy_status(app, msg);
        g_free(msg);
        if (error) g_error_free(error);
    }
    gtk_editable_set_text(GTK_EDITABLE(ui->privacy_entry), "");
    privacy_rules_refresh(ui);
    recompile_custom_filters(app);
}

static void on_privacy_import_chosen(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file == NULL) {
        if (error) g_error_free(error);
        return;
    }
    char *contents = NULL;
    gsize length = 0;
    if (!g_file_load_contents(file, NULL, &contents, &length, NULL, &error)) {
        char *msg = g_strdup_printf("Could not read filter list: %s", error ? error->message : "error");
        set_privacy_status(app, msg);
        g_free(msg);
        if (error) g_error_free(error);
        g_object_unref(file);
        return;
    }
    g_object_unref(file);
    GPtrArray *errors = g_ptr_array_new_with_free_func(g_free);
    guint added = custom_filters_import_text(app->custom, contents, errors);
    g_free(contents);
    GError *save_error = NULL;
    if (!custom_filters_save(app->custom, &save_error)) {
        if (save_error) g_error_free(save_error);
    }
    popup_page_refresh_rules(app);
    if (app->settings_ui != NULL) recompile_custom_filters(app);
    GString *msg = g_string_new(NULL);
    g_string_append_printf(msg, "Imported %u rule%s", added, added == 1 ? "" : "s");
    if (errors->len > 0) {
        g_string_append_printf(msg, "; %u line%s skipped: ", errors->len, errors->len == 1 ? "" : "s");
        guint shown = MIN(errors->len, 2u);
        for (guint i = 0; i < shown; i++) {
            if (i) g_string_append(msg, "; ");
            g_string_append(msg, (const char *)g_ptr_array_index(errors, i));
        }
        if (errors->len > shown) g_string_append(msg, "; …");
    }
    g_string_append_c(msg, '.');
    set_privacy_status(app, msg->str);
    g_string_free(msg, TRUE);
    g_ptr_array_unref(errors);
}

static void on_privacy_import_clicked(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import Filter List");
    gtk_file_dialog_open(dialog, GTK_WINDOW(ui->window), NULL, on_privacy_import_chosen, ui->app);
    g_object_unref(dialog);
}

static GtkWidget *build_privacy_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    // Clear browsing data
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Clear browsing data",
        "Remove history, cache, cookies and site data, and the downloads list. "
        "A confirmation shows what will go before anything is removed.",
        NULL));
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    ui->clear_history = gtk_check_button_new_with_label("History");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->clear_history), TRUE);
    ui->clear_cache = gtk_check_button_new_with_label("Cache");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->clear_cache), TRUE);
    ui->clear_cookies = gtk_check_button_new_with_label("Cookies");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->clear_cookies), TRUE);
    ui->clear_site_data = gtk_check_button_new_with_label("Site data");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->clear_site_data), TRUE);
    ui->clear_downloads = gtk_check_button_new_with_label("Downloads list");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->clear_downloads), TRUE);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_history, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_cache, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_cookies, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_site_data, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_downloads, 0, 2, 2, 1);
    static const char *range_names[] = {"Last hour", "Last 24 hours", "Last 7 days",
                                        "Last 4 weeks", "All time", NULL};
    ui->clear_range = gtk_drop_down_new_from_strings(range_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ui->clear_range), PRIVACY_RANGE_ALL);
    gtk_grid_attach(GTK_GRID(grid), ui->clear_range, 0, 3, 2, 1);
    gtk_box_append(GTK_BOX(box), grid);
    GtkWidget *clear_btn = gtk_button_new_with_label("Clear browsing data…");
    gtk_widget_set_halign(clear_btn, GTK_ALIGN_START);
    gtk_widget_set_margin_top(clear_btn, 8);
    gtk_widget_set_margin_bottom(clear_btn, 12);
    g_signal_connect(clear_btn, "clicked", G_CALLBACK(on_clear_browsing_clicked), ui);
    gtk_box_append(GTK_BOX(box), clear_btn);

    // Popup blocker
    GtkWidget *popup_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(popup_switch), app->settings->block_popups);
    g_signal_connect(popup_switch, "notify::active", G_CALLBACK(on_popup_blocker_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Block popups", "Stops script-opened popups. A bar over the page says when one was blocked.", popup_switch));

    // Custom filters
    GtkWidget *custom_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(custom_switch), app->settings->custom_filters);
    g_signal_connect(custom_switch, "notify::active", G_CALLBACK(on_custom_filters_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Apply custom filters",
        "Uses your own rules alongside the tracker list. Experimental Adblock syntax subset: "
        "||domain^, |start, end|, * wildcard, @@ exceptions, domain##selector, "
        "$third-party, $domain=, $script/image/stylesheet/font/media/xmlhttprequest/popup.",
        custom_switch));

    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Custom filter rules",
        "Saved in ~/.config/search-linux/custom-filters.txt. Adding, removing or importing "
        "recompiles the content blocker store at once.",
        NULL));
    GtkWidget *addbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    ui->privacy_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui->privacy_entry), "||ads.example.com^");
    gtk_widget_set_hexpand(ui->privacy_entry, TRUE);
    g_signal_connect(ui->privacy_entry, "activate", G_CALLBACK(on_privacy_add_rule), ui);
    GtkWidget *add = gtk_button_new_with_label("Add Rule");
    g_signal_connect(add, "clicked", G_CALLBACK(on_privacy_add_rule), ui);
    GtkWidget *import = gtk_button_new_with_label("Import…");
    g_signal_connect(import, "clicked", G_CALLBACK(on_privacy_import_clicked), ui);
    gtk_box_append(GTK_BOX(addbar), ui->privacy_entry);
    gtk_box_append(GTK_BOX(addbar), add);
    gtk_box_append(GTK_BOX(addbar), import);
    gtk_box_append(GTK_BOX(box), addbar);

    ui->privacy_rules = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_top(ui->privacy_rules, 8);
    gtk_box_append(GTK_BOX(box), ui->privacy_rules);
    privacy_rules_refresh(ui);

    ui->privacy_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui->privacy_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(ui->privacy_status), TRUE);
    gtk_widget_set_margin_top(ui->privacy_status, 8);
    gtk_widget_add_css_class(ui->privacy_status, "hint");
    gtk_box_append(GTK_BOX(box), ui->privacy_status);
    char *status = g_strdup_printf("%u custom rule%s saved.", custom_filters_count(app->custom),
                                   custom_filters_count(app->custom) == 1 ? "" : "s");
    gtk_label_set_text(GTK_LABEL(ui->privacy_status), status);
    g_free(status);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_appearance_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    static const char *theme_names[] = {"System", "Light", "Dark", NULL};
    GtkWidget *theme = gtk_drop_down_new_from_strings(theme_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(theme), (guint)app->settings->theme);
    g_signal_connect(theme, "notify::selected", G_CALLBACK(on_theme_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Theme", "Follow the desktop, or pick light or dark.", theme));

    static const char *bg_names[] = {"Plain", "Colour", "Gradient", "Mural", "Image", NULL};
    GtkWidget *bg = gtk_drop_down_new_from_strings(bg_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(bg), (guint)app->settings->newtab_bg);
    g_signal_connect(bg, "notify::selected", G_CALLBACK(on_newtab_bg_changed), app);
    app->appearance_bg_dropdown = bg;
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("New tab background",
                                      "What a blank new tab shows behind the field. Presets are drawn in CSS; "
                                      "an image is copied into the profile.",
                                      bg));

    GtkWidget *color_control = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *color_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(color_entry), SETTINGS_DEFAULT_NEWTAB_COLOR);
    gtk_editable_set_width_chars(GTK_EDITABLE(color_entry), 10);
    gtk_editable_set_text(GTK_EDITABLE(color_entry),
                          app->settings->newtab_color ? app->settings->newtab_color
                                                      : SETTINGS_DEFAULT_NEWTAB_COLOR);
    g_signal_connect(color_entry, "changed", G_CALLBACK(on_newtab_color_changed), app);
    app->appearance_color_entry = color_entry;
    gtk_box_append(GTK_BOX(color_control), color_entry);

    GtkWidget *swatches = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(swatches, "preset-row");
    gsize color_count = settings_color_preset_count();
    for (gsize i = 0; i < color_count; i++) {
        const char *color = settings_color_preset_at(i);
        if (color == NULL) continue;
        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "preset-swatch");
        if (i < G_N_ELEMENTS(COLOR_SWATCH_CLASSES))
            gtk_widget_add_css_class(btn, COLOR_SWATCH_CLASSES[i]);
        gtk_widget_set_tooltip_text(btn, color);
        gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
        g_object_set_data(G_OBJECT(btn), "color", (gpointer)color);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_color_preset_clicked), app);
        if (app->settings->newtab_bg == NEWTAB_BG_COLOR &&
            g_strcmp0(app->settings->newtab_color, color) == 0)
            gtk_widget_add_css_class(btn, "active");
        gtk_box_append(GTK_BOX(swatches), btn);
    }
    gtk_box_append(GTK_BOX(color_control), swatches);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Colour", "Enter a hex colour like #1e3a5f, or pick a preset swatch.",
                                      color_control));

    GtkWidget *gradient_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(gradient_row, "preset-row");
    gsize gradient_count = settings_gradient_count();
    for (gsize i = 0; i < gradient_count; i++) {
        const BackgroundPreset *p = settings_gradient_at(i);
        if (p == NULL) continue;
        GtkWidget *btn = gtk_button_new_with_label(p->label);
        gtk_widget_add_css_class(btn, "preset-swatch");
        char *cls = g_strdup_printf("preset-gradient-%s", p->id);
        gtk_widget_add_css_class(btn, cls);
        g_free(cls);
        g_object_set_data(G_OBJECT(btn), "preset-id", (gpointer)p->id);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_gradient_preset_clicked), app);
        if (app->settings->newtab_bg == NEWTAB_BG_GRADIENT &&
            g_strcmp0(app->settings->newtab_gradient, p->id) == 0)
            gtk_widget_add_css_class(btn, "active");
        gtk_box_append(GTK_BOX(gradient_row), btn);
    }
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Gradients", "Bundled colour gradients drawn with CSS.", gradient_row));

    GtkWidget *mural_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(mural_row, "preset-row");
    gsize mural_count = settings_mural_count();
    for (gsize i = 0; i < mural_count; i++) {
        const BackgroundPreset *p = settings_mural_at(i);
        if (p == NULL) continue;
        GtkWidget *btn = gtk_button_new_with_label(p->label);
        gtk_widget_add_css_class(btn, "preset-swatch");
        char *cls = g_strdup_printf("preset-mural-%s", p->id);
        gtk_widget_add_css_class(btn, cls);
        g_free(cls);
        g_object_set_data(G_OBJECT(btn), "preset-id", (gpointer)p->id);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_mural_preset_clicked), app);
        if (app->settings->newtab_bg == NEWTAB_BG_MURAL &&
            g_strcmp0(app->settings->newtab_mural, p->id) == 0)
            gtk_widget_add_css_class(btn, "active");
        gtk_box_append(GTK_BOX(mural_row), btn);
    }
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Murals", "Bundled simple murals drawn in CSS, no image files.", mural_row));

    GtkWidget *image_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *choose = gtk_button_new_with_label("Choose Image…");
    g_signal_connect(choose, "clicked", G_CALLBACK(on_background_choose_clicked), app);
    GtkWidget *remove_img = gtk_button_new_with_label("Remove Image");
    g_signal_connect(remove_img, "clicked", G_CALLBACK(on_background_remove_clicked), app);
    GtkWidget *image_label = gtk_label_new("");
    gtk_widget_add_css_class(image_label, "hint");
    gtk_label_set_ellipsize(GTK_LABEL(image_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_hexpand(image_label, TRUE);
    app->appearance_image_label = image_label;
    gtk_box_append(GTK_BOX(image_row), choose);
    gtk_box_append(GTK_BOX(image_row), remove_img);
    gtk_box_append(GTK_BOX(image_row), image_label);
    appearance_update_image_label(app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Own image",
                                      "PNG or JPEG from this computer. It is copied into "
                                      "~/.config/search-linux/backgrounds/ and shown on blank new tabs.",
                                      image_row));

    GtkWidget *darken = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(darken), app->settings->darken_light_pages);
    g_signal_connect(darken, "notify::active", G_CALLBACK(on_darken_light_pages_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Darken pages that stay light",
                                      "Adds a CSS invert filter to web pages while the desktop reports "
                                      "prefers-color-scheme: light. Off by default; WebKitGTK limits: it "
                                      "is only a visual filter, can shift colours and fixed elements, does "
                                      "not reach cross-origin frames, and follows the desktop's colour scheme.",
                                      darken));

    GtkWidget *motion = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(motion), app->settings->reduce_motion);
    g_signal_connect(motion, "notify::active", G_CALLBACK(on_reduce_motion_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Reduce motion",
                                      "Turn off CSS transitions and GTK revealer animations; panels, the "
                                      "address field, bars and the menu appear at once instead of sliding "
                                      "or fading in.",
                                      motion));

    static const char *scrollbar_names[] = {"System default", "Auto-hide overlay", "Hidden", NULL};
    GtkWidget *scrollbars = gtk_drop_down_new_from_strings(scrollbar_names);
    guint scrollbar_index = app->settings->scrollbars == SCROLLBARS_OVERLAY ? 1
                            : app->settings->scrollbars == SCROLLBARS_HIDDEN ? 2
                                                                              : 0;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(scrollbars), scrollbar_index);
    g_signal_connect(scrollbars, "notify::selected", G_CALLBACK(on_scrollbar_style_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Scrollbars",
                                      "Auto-hide overlay draws thin, translucent WebKit page scrollbars that "
                                      "fade back after scrolling; Hidden removes page scrollbars while "
                                      "wheel, keyboard and AutoScroll still work. The app's own lists "
                                      "follow the same style where GTK allows it.",
                                      scrollbars));

    GtkWidget *glass = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(glass), app->settings->glass);
    g_signal_connect(glass, "notify::active", G_CALLBACK(on_glass_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Translucent glass surfaces",
                                      "Tint the window chrome with GTK CSS alpha (rgba surfaces) for a "
                                      "glass-like look. Needs a compositing display (Mutter, KWin, Xfwm4 "
                                      "with compositing); without a compositor the window stays opaque, "
                                      "and the page itself is not blurred.",
                                      glass));

    GtkWidget *sidebar = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sidebar), app->settings->sidebar);
    g_signal_connect(sidebar, "notify::active", G_CALLBACK(on_sidebar_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Show sidebar", "Keep the column of tabs visible on the left.", sidebar));

    GtkWidget *menu_style = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(menu_style), app->settings->standard_menu);
    g_signal_connect(menu_style, "notify::active", G_CALLBACK(on_standard_menu_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Standard menu bar",
                                      "Show File, Edit, View, Tabs, Bookmarks, History, Window and Help in a "
                                      "menu bar at the top of the window instead of the hamburger button. "
                                      "Off by default; Settings and Quit move into File.",
                                      menu_style));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static void on_sidebar_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->sidebar = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    menu_apply_sidebar(app);
    menu_refresh(app);
}

static void apply_all_settings(App *app) {
    apply_theme(app);
    apply_block_ads(app);
    apply_developer_extras(app);
    apply_filters_all(app);
    apply_proxy(app);
    menu_apply_sidebar(app);
    render_bookmarks_bar(app);
    update_downloads_button(app);
    shortcuts_apply_accels(app);
    apply_peek_modifier(app);
    menu_refresh(app);
    if (app->entry != NULL)
        refresh_suggestions(app, gtk_editable_get_text(GTK_EDITABLE(app->entry)));
}

static void settings_set_transfer_status(App *app, const char *text) {
    SettingsUi *ui = app ? app->settings_ui : NULL;
    if (ui != NULL && ui->advanced_status != NULL && GTK_IS_LABEL(ui->advanced_status))
        gtk_label_set_text(GTK_LABEL(ui->advanced_status), text ? text : "");
}

static GtkWidget *build_general_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    static const char *engine_names[] = {"Google", "DuckDuckGo", "Bing", "Ecosia",
                                         "Startpage", "Kagi", "Brave Search", "Qwant", NULL};
    GtkWidget *engine = gtk_drop_down_new_from_strings(engine_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(engine), (guint)app->settings->engine);
    g_signal_connect(engine, "notify::selected", G_CALLBACK(on_engine_changed), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Search engine", "Where words typed in the field go.", engine));

    GtkWidget *suggest = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(suggest), app->settings->suggest);
    g_signal_connect(suggest, "notify::active", G_CALLBACK(on_suggest_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Suggestions from the search engine",
        "Send what you type to the search engine for live suggestions. Off by default, never in private tabs.",
        suggest));

    GtkWidget *translate_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(translate_switch), app->settings->translate_enabled);
    g_signal_connect(translate_switch, "notify::active", G_CALLBACK(on_translate_enabled_switch), app);
    static const char *reader_font_names[] = {
        "14 px", "15 px", "16 px", "17 px", "18 px", "19 px", "20 px", "21 px",
        "22 px", "23 px", "24 px", "25 px", "26 px", "27 px", "28 px", NULL};
    GtkWidget *reader_font = gtk_drop_down_new_from_strings(reader_font_names);
    int font_index = app->settings->reader_font_size - READER_FONT_MIN;
    if (font_index < 0 || font_index > READER_FONT_MAX - READER_FONT_MIN)
        font_index = READER_FONT_DEFAULT - READER_FONT_MIN;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(reader_font), (guint)font_index);
    g_signal_connect(reader_font, "notify::selected", G_CALLBACK(on_reader_font_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Reader text size", "Font size used by Reading Mode.", reader_font));

    static const char *reader_width_names[] = {"Narrow (520 px)", "Medium (680 px)", "Wide (860 px)", NULL};
    GtkWidget *reader_width = gtk_drop_down_new_from_strings(reader_width_names);
    guint width_index = 1;
    if (app->settings->reader_line_width <= 520) width_index = 0;
    else if (app->settings->reader_line_width >= 860) width_index = 2;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(reader_width), width_index);
    g_signal_connect(reader_width, "notify::selected", G_CALLBACK(on_reader_width_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Reader line width", "Column width of the extracted article.", reader_width));

    static const char *reader_theme_names[] = {"Match browser", "Light", "Dark", "Sepia", NULL};
    GtkWidget *reader_theme = gtk_drop_down_new_from_strings(reader_theme_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(reader_theme), (guint)app->settings->reader_theme);
    g_signal_connect(reader_theme, "notify::selected", G_CALLBACK(on_reader_theme_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Reader theme", "Colours for Reading Mode: follow the browser, light, dark or sepia.",
                                      reader_theme));

    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Enable page translation",
                                      "Right-click the page for Translate to …; the page text, including "
                                      "title and alt/placeholder labels, is sent to the translation service.",
                                      translate_switch));

    gsize lang_count = 0;
    const TranslateLanguage *langs = translate_languages(&lang_count);
    const char **lang_names = g_new0(const char *, lang_count + 1);
    guint selected_lang = 0;
    for (gsize i = 0; i < lang_count; i++) {
        lang_names[i] = langs[i].name;
        if (g_strcmp0(langs[i].code, app->settings->translate_target) == 0) selected_lang = (guint)i;
    }
    GtkWidget *translate_target = gtk_drop_down_new_from_strings(lang_names);
    g_free(lang_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(translate_target), selected_lang);
    g_signal_connect(translate_target, "notify::selected", G_CALLBACK(on_translate_target_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Translate to",
                                      "Target language in the page context menu's Translate to … submenu.",
                                      translate_target));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static void integration_set_status(SettingsUi *ui, const char *text) {
    if (ui != NULL && ui->integration_status != NULL && GTK_IS_LABEL(ui->integration_status))
        gtk_label_set_text(GTK_LABEL(ui->integration_status), text ? text : "");
}

static void integration_refresh_status(SettingsUi *ui) {
    char *status = desktop_status_text();
    integration_set_status(ui, status);
    g_free(status);
}

static void integration_report(SettingsUi *ui, const char *headline, const GError *error) {
    char *status = desktop_status_text();
    char *message = error != NULL
                        ? g_strdup_printf("%s: %s\n%s", headline, error->message, status)
                        : g_strdup_printf("%s\n%s", headline, status);
    integration_set_status(ui, message);
    g_free(message);
    g_free(status);
}

static void on_integration_install_clicked(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    char *launcher = desktop_launcher_path(NULL);
    char *path = NULL;
    GError *error = NULL;
    if (desktop_install_entry(launcher, &path, &error)) {
        char *headline = g_strdup_printf("Installed %s.", path);
        integration_report(ui, headline, NULL);
        g_free(headline);
    } else {
        integration_report(ui, "Could not install the desktop entry", error);
    }
    g_clear_error(&error);
    g_free(path);
    g_free(launcher);
}

static void on_integration_default_clicked(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    char *launcher = desktop_launcher_path(NULL);
    char *path = NULL;
    GError *error = NULL;
    if (!desktop_install_entry(launcher, &path, &error)) {
        integration_report(ui, "Could not install the desktop entry", error);
        g_clear_error(&error);
        g_free(path);
        g_free(launcher);
        return;
    }
    g_clear_error(&error);
    if (!desktop_register_default(&error)) {
        integration_report(ui, "Could not set Search as the default browser", error);
    } else {
        char *headline = g_strdup_printf(
            "Installed %s and set Search as the default browser (http, https, text/html).", path);
        integration_report(ui, headline, NULL);
        g_free(headline);
    }
    g_clear_error(&error);
    g_free(path);
    g_free(launcher);
}

static GtkWidget *build_integration_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(actions, "integration-actions");
    GtkWidget *install_btn = gtk_button_new_with_label("Install Desktop Entry");
    g_signal_connect(install_btn, "clicked", G_CALLBACK(on_integration_install_clicked), ui);
    GtkWidget *default_btn = gtk_button_new_with_label("Make Default Browser");
    gtk_widget_add_css_class(default_btn, "suggested-action");
    g_signal_connect(default_btn, "clicked", G_CALLBACK(on_integration_default_clicked), ui);
    gtk_box_append(GTK_BOX(actions), install_btn);
    gtk_box_append(GTK_BOX(actions), default_btn);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Default browser",
                                      "Installs the .desktop entry for Search and registers it for "
                                      "x-scheme-handler/http, x-scheme-handler/https and text/html "
                                      "through xdg-mime and xdg-settings. The status below also uses "
                                      "xdg-settings check default-web-browser.",
                                      actions));

    GtkWidget *status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(status), TRUE);
    gtk_label_set_selectable(GTK_LABEL(status), TRUE);
    gtk_widget_add_css_class(status, "integration-status");
    gtk_widget_set_margin_start(status, 16);
    gtk_widget_set_margin_end(status, 16);
    gtk_widget_set_margin_bottom(status, 12);
    ui->integration_status = status;
    integration_refresh_status(ui);
    gtk_box_append(GTK_BOX(box), status);

    GtkWidget *notifications = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(notifications), app->settings->download_notifications);
    g_signal_connect(notifications, "notify::active", G_CALLBACK(on_download_notifications_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Download notifications",
                                      "Shows a desktop notification through GNotification when a "
                                      "download finishes. Off stops all Search download notifications.",
                                      notifications));

    GtkWidget *services = gtk_label_new(
        "iCloud sync, Handoff, Messages verification codes, Apple Passwords/Keychain shared groups, "
        "the App Store and the Mac auto-updater are macOS-only and not available on Linux. "
        "Folder sync is out of scope; move bookmarks, spaces and settings with Export/Import. "
        "Sign in with the system keyring (libsecret) and clipboard one-time codes instead.");
    gtk_label_set_xalign(GTK_LABEL(services), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(services), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(services), 80);
    gtk_widget_add_css_class(services, "hint");
    gtk_box_append(GTK_BOX(box), settings_label_row("macOS-only services", NULL, services));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_tabs_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *restore = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(restore), app->settings->restore_session);
    g_signal_connect(restore, "notify::active", G_CALLBACK(on_restore_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Restore tabs and spaces",
                                      "Bring back the last run's tabs when Search starts.", restore));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_downloads_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *sleep_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sleep_switch), app->settings->tab_sleep_enabled);
    g_signal_connect(sleep_switch, "notify::active", G_CALLBACK(on_tab_sleep_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Put inactive tabs to sleep",
                                      "Unload inactive tabs to save memory; they come back with their address, "
                                      "scroll position and back/forward history when opened again. "
                                      "Right-click a tab or pin for Keep Awake.",
                                      sleep_switch));

    GtkWidget *sleep_minutes = gtk_spin_button_new_with_range(1, 240, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(sleep_minutes), app->settings->tab_sleep_minutes);
    g_signal_connect(sleep_minutes, "value-changed", G_CALLBACK(on_tab_sleep_minutes), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Sleep after minutes",
                                      "How long an inactive tab stays loaded before it is unloaded.",
                                      sleep_minutes));

    GtkWidget *sleep_max = gtk_spin_button_new_with_range(2, 100, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(sleep_max), app->settings->tab_sleep_max_tabs);
    g_signal_connect(sleep_max, "value-changed", G_CALLBACK(on_tab_sleep_max_tabs), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Most loaded tabs",
                                      "When more tabs than this are loaded, the oldest inactive ones sleep first.",
                                      sleep_max));

    GtkWidget *warn_dup = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(warn_dup), app->settings->warn_download_duplicates);
    g_signal_connect(warn_dup, "notify::active", G_CALLBACK(on_warn_duplicate_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Warn before downloading again",
                                      "Ask before saving the same address a second time.", warn_dup));

    GtkWidget *ask_where = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(ask_where), app->settings->ask_where_to_save);
    g_signal_connect(ask_where, "notify::active", G_CALLBACK(on_ask_where_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Ask where to save each file",
                                      "A save dialog for every download instead of the downloads folder.", ask_where));

    GtkWidget *remember = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(remember), app->settings->remember_download_folder);
    g_signal_connect(remember, "notify::active", G_CALLBACK(on_remember_folder_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Remember last folder",
                                      "Start the save dialog in the folder picked last.", remember));

    GtkWidget *always_dl = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(always_dl), app->settings->always_show_downloads);
    g_signal_connect(always_dl, "notify::active", G_CALLBACK(on_always_show_downloads_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Always show downloads button",
                                      "Keep the Downloads button in the sidebar even with an empty list.", always_dl));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

// ── updates: GitHub Releases check, optional verified download, relaunch ────

static const char *update_api_url(void) {
    const char *override = g_getenv("SEARCH_UPDATE_API");
    if (override != NULL && override[0] != '\0') return override;
    return UPDATER_LATEST_API_URL;
}

static char *update_download_dir(void) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (dir != NULL && dir[0] != '\0') return g_strdup(dir);
    return g_build_filename(g_get_home_dir(), "Downloads", NULL);
}

static void update_set_status(App *app, const char *text) {
    if (app == NULL) return;
    g_free(app->update_status_text);
    app->update_status_text = g_strdup(text ? text : "");
    if (app->update_status_label != NULL && GTK_IS_LABEL(app->update_status_label))
        gtk_label_set_text(GTK_LABEL(app->update_status_label), app->update_status_text);
}

static void update_hide_banner(App *app) {
    if (app != NULL && app->update_revealer != NULL)
        gtk_revealer_set_reveal_child(GTK_REVEALER(app->update_revealer), FALSE);
}

static void update_show_banner(App *app, UpdateRelease *release) {
    if (app == NULL || app->update_revealer == NULL || release == NULL) return;
    char *text = g_strdup_printf("Search %s is available", release->version);
    gtk_label_set_text(app->update_label, text);
    g_free(text);
    if (app->update_download_button != NULL) {
        gtk_widget_set_visible(app->update_download_button,
                               release->asset_url != NULL && release->checksum_url != NULL);
        gtk_widget_set_sensitive(app->update_download_button, TRUE);
    }
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->update_revealer), TRUE);
}

static void on_update_check_result(UpdateRelease *release, const char *error, gpointer data) {
    App *app = data;
    if (app == NULL) {
        updater_release_free(release);
        return;
    }
    app->update_checking = FALSE;
    if (error != NULL) {
        char *msg = g_strdup_printf("Update check failed: %s", error);
        update_set_status(app, msg);
        g_free(msg);
        updater_release_free(release);
        return;
    }
    if (release == NULL) {
        update_set_status(app, "Update check did not return a release.");
        return;
    }
    if (updater_version_is_newer(release->version, SEARCH_LINUX_VERSION)) {
        if (app->update_release != NULL) updater_release_free(app->update_release);
        app->update_release = release;
        char *msg = g_strdup_printf("Search %s is available (you have %s).", release->version,
                                    SEARCH_LINUX_VERSION);
        update_set_status(app, msg);
        g_free(msg);
        update_show_banner(app, release);
    } else {
        updater_release_free(release);
        char *msg = g_strdup_printf("Search is up to date (version %s).", SEARCH_LINUX_VERSION);
        update_set_status(app, msg);
        g_free(msg);
        update_hide_banner(app);
    }
}

static void update_check_start(App *app) {
    if (app == NULL || app->update_client == NULL) return;
    if (app->update_checking) {
        update_set_status(app, "Already checking for updates…");
        return;
    }
    app->update_checking = TRUE;
    update_set_status(app, "Checking for updates…");
    update_client_set_proxy(app->update_client, app->settings->proxy);
    update_client_check(app->update_client, update_api_url(), on_update_check_result, app);
}

static void update_schedule_cancel(App *app) {
    if (app == NULL) return;
    if (app->update_timer_source != 0) {
        g_source_remove(app->update_timer_source);
        app->update_timer_source = 0;
    }
}

static gboolean on_update_timer(gpointer data) {
    App *app = data;
    app->update_timer_source = 0;
    if (app->settings == NULL || !app->settings->check_for_updates) return G_SOURCE_REMOVE;
    update_check_start(app);
    int hours = app->settings->update_interval_hours;
    if (hours < 1) hours = 1;
    if (hours > 168) hours = 168;
    app->update_timer_source = g_timeout_add_seconds((guint)hours * 3600u, on_update_timer, app);
    return G_SOURCE_REMOVE;
}

static void update_schedule_next(App *app, guint delay_seconds) {
    if (app == NULL) return;
    update_schedule_cancel(app);
    if (app->settings == NULL || !app->settings->check_for_updates) return;
    if (delay_seconds < 1) delay_seconds = 1;
    app->update_timer_source = g_timeout_add_seconds(delay_seconds, on_update_timer, app);
}

static void on_update_download_result(const char *path, const char *error, gpointer data) {
    App *app = data;
    if (app == NULL) return;
    app->update_downloading = FALSE;
    if (app->update_download_button != NULL) gtk_widget_set_sensitive(app->update_download_button, TRUE);
    if (error != NULL) {
        char *msg = g_strdup_printf("Update download failed: %s", error);
        update_set_status(app, msg);
        g_free(msg);
        return;
    }
    const char *name = app->update_release && app->update_release->asset_name
                           ? app->update_release->asset_name
                           : "tarball";
    char *msg = g_strdup_printf("Downloaded %s to %s (SHA-256 verified).", name, path ? path : "");
    update_set_status(app, msg);
    g_free(msg);
}

static void start_update_download(App *app) {
    if (app == NULL || app->update_client == NULL) return;
    if (app->update_downloading) {
        update_set_status(app, "Already downloading the update tarball…");
        return;
    }
    UpdateRelease *release = app->update_release;
    if (release == NULL) {
        update_set_status(app, "No update is available to download. Check for updates first.");
        return;
    }
    if (release->asset_url == NULL || release->checksum_url == NULL) {
        update_set_status(app, "This release has no x86_64 tarball and SHA-256 checksum.");
        return;
    }
    app->update_downloading = TRUE;
    if (app->update_download_button != NULL) gtk_widget_set_sensitive(app->update_download_button, FALSE);
    update_set_status(app, "Downloading the update tarball and verifying SHA-256…");
    update_client_set_proxy(app->update_client, app->settings->proxy);
    char *dir = update_download_dir();
    update_client_download(app->update_client, release, dir, on_update_download_result, app);
    g_free(dir);
}

static void on_update_release_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    const char *url = app->update_release && app->update_release->release_url
                          ? app->update_release->release_url
                          : UPDATER_RELEASES_URL;
    app_open_tab(app, url);
}

static void on_update_download_clicked(GtkButton *button, gpointer data) {
    (void)button;
    start_update_download(data);
}

static void on_update_relaunch_clicked(GtkButton *button, gpointer data) {
    (void)button;
    relaunch_app(data);
}

static void on_update_banner_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    update_hide_banner(data);
}

static void on_check_updates_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->check_for_updates = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    if (app->settings->check_for_updates) update_schedule_next(app, 2);
    else update_schedule_cancel(app);
}

static void on_update_interval_changed(GtkSpinButton *spin, gpointer data) {
    App *app = data;
    int hours = gtk_spin_button_get_value_as_int(spin);
    if (hours < 1) hours = 1;
    if (hours > 168) hours = 168;
    app->settings->update_interval_hours = hours;
    settings_save(app->settings);
    if (app->settings->check_for_updates) update_schedule_next(app, (guint)hours * 3600u);
}

static void on_check_now_clicked(GtkButton *button, gpointer data) {
    (void)button;
    update_check_start(data);
}

static void on_open_releases_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    app_open_tab(app, UPDATER_RELEASES_URL);
}

static void relaunch_app(App *app) {
    if (app == NULL) return;
    if (app->owns_session) save_session_now(app);
    settings_save(app->settings);
    GError *error = NULL;
    char *exe = g_file_read_link("/proc/self/exe", &error);
    if (exe == NULL) {
        if (error != NULL) {
            g_error_free(error);
            error = NULL;
        }
        const char *prg = g_get_prgname();
        if (prg != NULL && prg[0] != '\0') exe = g_strdup(prg);
    }
    if (exe == NULL || exe[0] == '\0') {
        update_set_status(app, "Could not find the Search binary to relaunch.");
        g_free(exe);
        return;
    }
    char *argv[] = {exe, NULL};
    gboolean ok = g_spawn_async(NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, &error);
    if (!ok) {
        char *msg = g_strdup_printf("Could not relaunch Search: %s",
                                    error ? error->message : "unknown error");
        update_set_status(app, msg);
        g_free(msg);
        if (error != NULL) g_error_free(error);
        g_free(exe);
        return;
    }
    g_free(exe);
    g_application_quit(G_APPLICATION(app->gapp));
}

static GtkWidget *build_updates_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    char *version = g_strdup_printf("Search for Linux %s", SEARCH_LINUX_VERSION);
    GtkWidget *version_label = gtk_label_new(version);
    g_free(version);
    gtk_label_set_xalign(GTK_LABEL(version_label), 0.0f);
    gtk_widget_add_css_class(version_label, "heading");
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Version", "The Linux port's own version; About shows the same value.",
                                      version_label));

    GtkWidget *check_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(check_switch), app->settings->check_for_updates);
    g_signal_connect(check_switch, "notify::active", G_CALLBACK(on_check_updates_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Check for updates automatically",
                                      "Ask GitHub Releases (zopyx/Search, linux-v* tags) at startup and on "
                                      "the interval. Nothing is installed automatically.",
                                      check_switch));

    GtkWidget *interval = gtk_spin_button_new_with_range(1, 168, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(interval), app->settings->update_interval_hours);
    g_signal_connect(interval, "value-changed", G_CALLBACK(on_update_interval_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Check interval (hours)",
                                      "Hours between automatic update checks (1 to 168).",
                                      interval));

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *check_now = gtk_button_new_with_label("Check Now");
    g_signal_connect(check_now, "clicked", G_CALLBACK(on_check_now_clicked), app);
    GtkWidget *releases = gtk_button_new_with_label("Open Releases Page");
    g_signal_connect(releases, "clicked", G_CALLBACK(on_open_releases_clicked), app);
    gtk_box_append(GTK_BOX(actions), check_now);
    gtk_box_append(GTK_BOX(actions), releases);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Check now",
                                      "Manual check of the latest GitHub release; the release notes open "
                                      "in a tab.",
                                      actions));

    GtkWidget *download_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *download = gtk_button_new_with_label("Download Tarball");
    g_signal_connect(download, "clicked", G_CALLBACK(on_update_download_clicked), app);
    GtkWidget *relaunch = gtk_button_new_with_label("Relaunch");
    g_signal_connect(relaunch, "clicked", G_CALLBACK(on_update_relaunch_clicked), app);
    gtk_box_append(GTK_BOX(download_actions), download);
    gtk_box_append(GTK_BOX(download_actions), relaunch);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Download and relaunch",
                                      "Optionally save the x86_64 tarball to Downloads and verify its "
                                      "SHA-256. Relaunch starts Search again with the same binary.",
                                      download_actions));

    GtkWidget *status = gtk_label_new(app->update_status_text && app->update_status_text[0]
                                          ? app->update_status_text
                                          : "Updates come from GitHub Releases. Nothing is installed silently.");
    app->update_status_label = status;
    gtk_label_set_xalign(GTK_LABEL(status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(status), TRUE);
    gtk_widget_add_css_class(status, "hint");
    gtk_box_append(GTK_BOX(box), status);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

// ── settings transfer: export, import and reset ─────────────────────────────

static gboolean reopen_settings_advanced_idle(gpointer data) {
    open_settings_on((App *)data, "advanced");
    return G_SOURCE_REMOVE;
}

typedef struct {
    App *app;
    GtkWidget *window;
} SettingsResetCtx;

static void settings_reset_ctx_free(gpointer data) { g_free(data); }

static void on_settings_reset_cancel(GtkButton *button, gpointer data) {
    (void)button;
    SettingsResetCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_settings_reset_confirm(GtkButton *button, gpointer data) {
    (void)button;
    SettingsResetCtx *ctx = data;
    App *app = ctx->app;
    GtkWidget *dlg = ctx->window;
    settings_reset_defaults(app->settings);
    settings_save(app->settings);
    shortcuts_reset_all(app->shortcuts);
    shortcuts_save(app->shortcuts);
    apply_all_settings(app);
    g_free(app->settings_notice);
    app->settings_notice = g_strdup("All settings and shortcuts were reset to their defaults.");
    gtk_window_destroy(GTK_WINDOW(dlg));
    if (app->settings_window != NULL) gtk_window_destroy(GTK_WINDOW(app->settings_window));
    g_idle_add(reopen_settings_advanced_idle, app);
}

static void on_settings_reset_clicked(GtkButton *button, gpointer data) {
    (void)button;
    SettingsUi *ui = data;
    App *app = ui->app;
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Reset Settings");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(ui->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 460, -1);
    gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);

    SettingsResetCtx *ctx = g_new0(SettingsResetCtx, 1);
    ctx->app = app;
    ctx->window = dlg;
    g_object_set_data_full(G_OBJECT(dlg), "settings-reset-ctx", ctx, settings_reset_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new("Reset all settings?");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    GtkWidget *details = gtk_label_new(
        "Every setting and keyboard shortcut goes back to its default. "
        "Bookmarks, history, passwords, site permissions and custom filter rules are not changed.");
    gtk_label_set_xalign(GTK_LABEL(details), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(details), TRUE);
    gtk_box_append(GTK_BOX(box), details);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *confirm = gtk_button_new_with_label("Reset to Defaults");
    gtk_widget_add_css_class(confirm, "destructive-action");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_settings_reset_cancel), ctx);
    g_signal_connect(confirm, "clicked", G_CALLBACK(on_settings_reset_confirm), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), confirm);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_present(GTK_WINDOW(dlg));
}

static void on_settings_transfer_export_file(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error != NULL) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("search: settings export dialog failed: %s", error->message);
        g_error_free(error);
        return;
    }
    if (file == NULL) return;
    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (path == NULL) return;
    gsize len = 0;
    char *payload = settings_transfer_build(app->settings, app->shortcuts, &len);
    GError *werr = NULL;
    gboolean ok = payload != NULL && g_file_set_contents(path, payload, (gssize)len, &werr);
    if (!ok) {
        char *msg = g_strdup_printf("Could not export settings: %s",
                                    werr ? werr->message : "unknown error");
        settings_set_transfer_status(app, msg);
        g_free(msg);
        if (werr != NULL) g_error_free(werr);
    } else {
        char *msg = g_strdup_printf("Settings exported to %s", path);
        settings_set_transfer_status(app, msg);
        g_free(msg);
    }
    g_free(payload);
    g_free(path);
}

static void on_settings_export_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Settings");
    gtk_file_dialog_set_initial_name(dialog, "search-settings.ini");
    gtk_file_dialog_save(dialog, GTK_WINDOW(app->settings_window), NULL, on_settings_transfer_export_file, app);
    g_object_unref(dialog);
}

static void on_settings_transfer_import_file(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error != NULL) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("search: settings import dialog failed: %s", error->message);
        g_error_free(error);
        return;
    }
    if (file == NULL) return;
    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (path == NULL) return;
    char *contents = NULL;
    gsize len = 0;
    GError *rerr = NULL;
    if (!g_file_get_contents(path, &contents, &len, &rerr)) {
        char *msg = g_strdup_printf("Could not read %s: %s", path,
                                    rerr ? rerr->message : "unknown error");
        settings_set_transfer_status(app, msg);
        g_free(msg);
        if (rerr != NULL) g_error_free(rerr);
        g_free(path);
        return;
    }
    GError *ierr = NULL;
    if (!settings_transfer_import(app->settings, app->shortcuts, contents, len, &ierr)) {
        char *msg = g_strdup_printf("Could not import settings: %s",
                                    ierr ? ierr->message : "unknown error");
        settings_set_transfer_status(app, msg);
        g_free(msg);
        if (ierr != NULL) g_error_free(ierr);
        g_free(contents);
        g_free(path);
        return;
    }
    g_free(contents);
    settings_save(app->settings);
    shortcuts_save(app->shortcuts);
    apply_all_settings(app);
    g_free(app->settings_notice);
    app->settings_notice = g_strdup_printf("Imported settings from %s.", path);
    if (app->settings_window != NULL) gtk_window_destroy(GTK_WINDOW(app->settings_window));
    g_idle_add(reopen_settings_advanced_idle, app);
    g_free(path);
}

static void on_settings_import_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import Settings");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->settings_window), NULL, on_settings_transfer_import_file, app);
    g_object_unref(dialog);
}

static GtkWidget *build_advanced_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *proxy = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(proxy), "http://host:3128");
    gtk_editable_set_text(GTK_EDITABLE(proxy), app->settings->proxy ? app->settings->proxy : "");
    g_signal_connect(proxy, "changed", G_CALLBACK(on_proxy_changed), app);
    g_signal_connect(proxy, "activate", G_CALLBACK(on_proxy_activate), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Proxy", "Empty follows the desktop's own. Enter applies a new address.", proxy));

    GtkWidget *translate_endpoint = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(translate_endpoint), TRANSLATE_DEFAULT_ENDPOINT);
    gtk_editable_set_width_chars(GTK_EDITABLE(translate_endpoint), 42);
    gtk_widget_set_hexpand(translate_endpoint, TRUE);
    gtk_editable_set_text(GTK_EDITABLE(translate_endpoint),
                          app->settings->translate_endpoint ? app->settings->translate_endpoint : "");
    g_signal_connect(translate_endpoint, "changed", G_CALLBACK(on_translate_endpoint_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Translation endpoint",
                                      "Google Translate gtx endpoint template with {lang} and {q}. "
                                      "The text of translated pages is sent to this service.",
                                      translate_endpoint));

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *export_btn = gtk_button_new_with_label("Export Settings…");
    g_signal_connect(export_btn, "clicked", G_CALLBACK(on_settings_export_clicked), app);
    GtkWidget *import_btn = gtk_button_new_with_label("Import Settings…");
    g_signal_connect(import_btn, "clicked", G_CALLBACK(on_settings_import_clicked), app);
    gtk_box_append(GTK_BOX(actions), export_btn);
    gtk_box_append(GTK_BOX(actions), import_btn);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Settings transfer",
                                      "Export or import settings.ini and shortcuts.ini as one file. "
                                      "Importing replaces the current settings and shortcuts.",
                                      actions));

    GtkWidget *reset_btn = gtk_button_new_with_label("Reset All Settings…");
    gtk_widget_add_css_class(reset_btn, "destructive-action");
    g_signal_connect(reset_btn, "clicked", G_CALLBACK(on_settings_reset_clicked), ui);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Reset all settings",
                                      "Put every setting and shortcut back to its default. "
                                      "A confirmation shows what will change before anything is reset.",
                                      reset_btn));

    ui->advanced_status = gtk_label_new(
        app->settings_notice ? app->settings_notice
                             : "Changing a setting saves it at once in ~/.config/search-linux/settings.ini.");
    g_clear_pointer(&app->settings_notice, g_free);
    gtk_label_set_xalign(GTK_LABEL(ui->advanced_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(ui->advanced_status), TRUE);
    gtk_widget_add_css_class(ui->advanced_status, "hint");
    gtk_box_append(GTK_BOX(box), ui->advanced_status);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

// ── Settings › Omnibox ──────────────────────────────────────────────────────

static void on_clean_links_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->clean_links = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
}

static void on_omnibox_commands_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->omnibox_commands = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    refresh_suggestions(app, gtk_editable_get_text(GTK_EDITABLE(app->entry)));
}

static void on_keyword_remove_clicked(GtkButton *button, gpointer data);

static void keywords_refresh(SettingsUi *ui) {
    if (ui == NULL || ui->keywords_box == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(ui->keywords_box)) != NULL) {
        gtk_box_remove(GTK_BOX(ui->keywords_box), child);
    }
    guint count = keyword_book_count(ui->app->keywords);
    if (count == 0) {
        GtkWidget *empty = gtk_label_new("No keywords yet. Add one above, then type @word words in the address field.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(empty), TRUE);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(ui->keywords_box), empty);
        return;
    }
    for (guint i = 0; i < count; i++) {
        const Keyword *k = keyword_book_get(ui->app->keywords, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_add_css_class(row, "keyword-row");
        char *word = g_strdup_printf("@%s", k->word);
        GtkWidget *wl = gtk_label_new(word);
        g_free(word);
        gtk_widget_add_css_class(wl, "keyword-word");
        gtk_label_set_xalign(GTK_LABEL(wl), 0.0f);
        GtkWidget *tl = gtk_label_new(k->template);
        gtk_widget_add_css_class(tl, "keyword-url");
        gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(tl, TRUE);
        GtkWidget *remove = gtk_button_new_with_label("Remove");
        gtk_widget_add_css_class(remove, "keyword-remove");
        g_object_set_data_full(G_OBJECT(remove), "keyword-word", g_strdup(k->word), g_free);
        g_signal_connect(remove, "clicked", G_CALLBACK(on_keyword_remove_clicked), ui);
        gtk_box_append(GTK_BOX(row), wl);
        gtk_box_append(GTK_BOX(row), tl);
        gtk_box_append(GTK_BOX(row), remove);
        gtk_box_append(GTK_BOX(ui->keywords_box), row);
    }
}

static void keyword_add_from_ui(SettingsUi *ui) {
    if (ui == NULL) return;
    const char *word = gtk_editable_get_text(GTK_EDITABLE(ui->keyword_word));
    const char *template = gtk_editable_get_text(GTK_EDITABLE(ui->keyword_template));
    const char *problem = keyword_book_problem(ui->app->keywords, word, template);
    if (problem != NULL) {
        gtk_label_set_text(GTK_LABEL(ui->keyword_status), problem);
        return;
    }
    char *w = g_strstrip(g_strdup(word));
    if (keyword_book_add(ui->app->keywords, w, template)) {
        char *msg = g_strdup_printf("Added @%s.", w);
        gtk_label_set_text(GTK_LABEL(ui->keyword_status), msg);
        g_free(msg);
        gtk_editable_set_text(GTK_EDITABLE(ui->keyword_word), "");
        gtk_editable_set_text(GTK_EDITABLE(ui->keyword_template), "");
        keywords_refresh(ui);
    }
    g_free(w);
}

static void on_keyword_add_clicked(GtkButton *button, gpointer data) {
    (void)button;
    keyword_add_from_ui(data);
}

static void on_keyword_remove_clicked(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    const char *word = g_object_get_data(G_OBJECT(button), "keyword-word");
    if (word != NULL && keyword_book_remove(ui->app->keywords, word)) {
        char *msg = g_strdup_printf("Removed @%s.", word);
        gtk_label_set_text(GTK_LABEL(ui->keyword_status), msg);
        g_free(msg);
        keywords_refresh(ui);
    }
}

static GtkWidget *build_omnibox_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *commands = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(commands), app->settings->omnibox_commands);
    g_signal_connect(commands, "notify::active", G_CALLBACK(on_omnibox_commands_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Address bar commands",
        "Words typed whole run app commands: priv tab, hide el, settings, history, "
        "downloads, bookmarks, site settings and more. See the README for the full list.",
        commands));

    GtkWidget *clean = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(clean), app->settings->clean_links);
    g_signal_connect(clean, "notify::active", G_CALLBACK(on_clean_links_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Clean links",
        "Remove tracking parameters (utm_*, fbclid, gclid, ...) when opening a link or "
        "copying an address. Signed links are left untouched; Copy Clean Link always cleans.",
        clean));

    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Keywords",
        "Type @name words in the address field to search a site, e.g. @yt cats. "
        "The address needs http or https and one %s where the words go. Saved in "
        "~/.config/search-linux/keywords.ini.",
        NULL));

    GtkWidget *addbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    ui->keyword_word = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui->keyword_word), "yt");
    gtk_editable_set_width_chars(GTK_EDITABLE(ui->keyword_word), 10);
    g_signal_connect(ui->keyword_word, "activate", G_CALLBACK(on_keyword_add_clicked), ui);
    ui->keyword_template = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui->keyword_template),
                                   "https://www.youtube.com/results?search_query=%s");
    gtk_widget_set_hexpand(ui->keyword_template, TRUE);
    g_signal_connect(ui->keyword_template, "activate", G_CALLBACK(on_keyword_add_clicked), ui);
    GtkWidget *add = gtk_button_new_with_label("Add Keyword");
    g_signal_connect(add, "clicked", G_CALLBACK(on_keyword_add_clicked), ui);
    gtk_box_append(GTK_BOX(addbar), ui->keyword_word);
    gtk_box_append(GTK_BOX(addbar), ui->keyword_template);
    gtk_box_append(GTK_BOX(addbar), add);
    gtk_box_append(GTK_BOX(box), addbar);

    ui->keyword_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui->keyword_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(ui->keyword_status), TRUE);
    gtk_widget_set_margin_top(ui->keyword_status, 6);
    gtk_widget_add_css_class(ui->keyword_status, "hint");
    gtk_box_append(GTK_BOX(box), ui->keyword_status);

    ui->keywords_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_top(ui->keywords_box, 8);
    gtk_box_append(GTK_BOX(box), ui->keywords_box);
    keywords_refresh(ui);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_layout_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    static const char *layout_names[] = {"Sidebar on the left", "Tabs across the top", NULL};
    GtkWidget *layout = gtk_drop_down_new_from_strings(layout_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(layout),
                               app->settings->layout == LAYOUT_TOP_TABS ? 1 : 0);
    g_signal_connect(layout, "notify::selected", G_CALLBACK(on_layout_changed), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Layout",
        "Sidebar on the left keeps the column of tabs; tabs across the top shows a horizontal "
        "strip with back, forward and reload on its left and hides the sidebar.",
        layout));

    GtkWidget *icons = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(icons), app->settings->sidebar_icons_only);
    g_signal_connect(icons, "notify::active", G_CALLBACK(on_sidebar_icons_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Compact sidebar",
        "Fold the sidebar to a narrow strip with favicons and letters. The button in its "
        "header toggles it too; saved in settings.ini.",
        icons));

    GtkWidget *fs_sidebar = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(fs_sidebar), app->settings->fullscreen_hide_sidebar);
    g_signal_connect(fs_sidebar, "notify::active", G_CALLBACK(on_fullscreen_hide_sidebar_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Hide sidebar in full screen",
        "Full screen (F11) hides the sidebar or top tab strip and gives the whole screen to the "
        "page; the floating menu button stays one click away. Press Esc to leave full screen.",
        fs_sidebar));

    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Sidebar buttons", "Which buttons appear under the tab list.", NULL));
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 18);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    GtkWidget *newtab = gtk_check_button_new_with_label("New tab");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(newtab), app->settings->sidebar_show_newtab);
    g_signal_connect(newtab, "toggled", G_CALLBACK(on_sidebar_newtab_toggled), app);
    GtkWidget *bookmarks = gtk_check_button_new_with_label("Bookmarks");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(bookmarks), app->settings->sidebar_show_bookmarks);
    g_signal_connect(bookmarks, "toggled", G_CALLBACK(on_sidebar_bookmarks_toggled), app);
    GtkWidget *downloads = gtk_check_button_new_with_label("Downloads");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(downloads), app->settings->sidebar_show_downloads);
    g_signal_connect(downloads, "toggled", G_CALLBACK(on_sidebar_downloads_toggled), app);
    GtkWidget *profile = gtk_check_button_new_with_label("Profile");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(profile), app->settings->sidebar_show_profile);
    g_signal_connect(profile, "toggled", G_CALLBACK(on_sidebar_profile_toggled), app);
    gtk_grid_attach(GTK_GRID(grid), newtab, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), bookmarks, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), downloads, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), profile, 1, 1, 1, 1);
    gtk_box_append(GTK_BOX(box), grid);

    GtkWidget *contrast = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(contrast), app->settings->high_contrast_tabs);
    g_signal_connect(contrast, "notify::active", G_CALLBACK(on_tabs_contrast_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "High-contrast tab titles",
        "Use stronger title and letter colours in the tab list and the top strip.",
        contrast));

    GtkWidget *roomy = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(roomy), app->settings->roomy_tabs);
    g_signal_connect(roomy, "notify::active", G_CALLBACK(on_tabs_roomy_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Roomier tabs",
        "Taller, more padded tab rows and top tabs, with a little more space around each title.",
        roomy));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_accessibility_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *contrast = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(contrast), app->settings->high_contrast_tabs);
    g_signal_connect(contrast, "notify::active", G_CALLBACK(on_tabs_contrast_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "High-contrast text",
        "Use stronger text colours across the window, settings and tab list.",
        contrast));

    GtkWidget *roomy = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(roomy), app->settings->roomy_tabs);
    g_signal_connect(roomy, "notify::active", G_CALLBACK(on_tabs_roomy_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Larger, roomier tabs",
        "Taller, more padded tab rows and top tabs with a little more space around each title.",
        roomy));

    GtkWidget *motion = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(motion), app->settings->reduced_motion);
    g_signal_connect(motion, "notify::active",
                     G_CALLBACK(on_accessibility_reduced_motion_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Reduced motion",
        "Turn off sidebar, panel and popover animations.",
        motion));

    GtkWidget *rings = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(rings), app->settings->focus_rings);
    g_signal_connect(rings, "notify::active",
                     G_CALLBACK(on_accessibility_focus_rings_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Visible focus rings",
        "Draw a strong focus outline around the control that has keyboard focus.",
        rings));

    GtkWidget *tidy = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(tidy), app->settings->tidy_titles);
    g_signal_connect(tidy, "notify::active",
                     G_CALLBACK(on_accessibility_tidy_titles_switch), app);
    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Tidy tab titles",
        "Trim whitespace, unread counters and noisy site suffixes such as \" - YouTube\" from tab titles, and shorten very long titles.",
        tidy));

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static void on_bm_bar_switch(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    app->settings->bookmarks_bar = gtk_switch_get_active(GTK_SWITCH(sw));
    settings_save(app->settings);
    render_bookmarks_bar(app);
    menu_refresh(app);
}

static void on_bm_bar_style(GObject *dropdown, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    if (selected == GTK_INVALID_LIST_POSITION) return;
    app->settings->bookmarks_bar_icons = selected == 1;
    settings_save(app->settings);
    render_bookmarks_bar(app);
}

static void on_settings_export_html(GtkButton *button, gpointer data) {
    (void)button;
    start_bookmark_export(data, TRUE);
}

static void on_settings_export_file(GtkButton *button, gpointer data) {
    (void)button;
    start_bookmark_export(data, FALSE);
}

static void on_settings_import_bookmarks(GtkButton *button, gpointer data) {
    (void)button;
    start_bookmark_import(data);
}

static GtkWidget *build_bookmarks_page(App *app) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *bar_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(bar_switch), app->settings->bookmarks_bar);
    g_signal_connect(bar_switch, "notify::active", G_CALLBACK(on_bm_bar_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Bookmarks bar",
                                      "Show the bookmarks bar above the page (Ctrl+Shift+M toggles it too).",
                                      bar_switch));

    static const char *bar_styles[] = {"Titles and folder names", "Icons only", NULL};
    GtkWidget *style = gtk_drop_down_new_from_strings(bar_styles);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(style), app->settings->bookmarks_bar_icons ? 1 : 0);
    g_signal_connect(style, "notify::selected", G_CALLBACK(on_bm_bar_style), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Bar style", "Bookmarks on the bar as titles, or as compact letters.",
                                      style));

    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Folders and order",
        "Folders live in ~/.config/search-linux/bookmarks.ini. Right-click a bookmark on the bar "
        "or in the Bookmarks panel to rename, move or delete it; folders have Open All in Tabs.",
        NULL));

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *export_html = gtk_button_new_with_label("Export HTML…");
    g_signal_connect(export_html, "clicked", G_CALLBACK(on_settings_export_html), app);
    GtkWidget *export_file = gtk_button_new_with_label("Export Bookmark File…");
    g_signal_connect(export_file, "clicked", G_CALLBACK(on_settings_export_file), app);
    GtkWidget *import = gtk_button_new_with_label("Import Bookmarks…");
    g_signal_connect(import, "clicked", G_CALLBACK(on_settings_import_bookmarks), app);
    gtk_box_append(GTK_BOX(actions), export_html);
    gtk_box_append(GTK_BOX(actions), export_file);
    gtk_box_append(GTK_BOX(actions), import);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Import and export",
                                      "Netscape bookmark HTML for Chrome, Firefox, Safari and Search, "
                                      "or a copy of the bookmark file itself.",
                                      actions));
    return box;
}

static GtkWidget *build_developer_page(App *app) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *inspector = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(inspector), app->settings->web_inspector);
    g_signal_connect(inspector, "notify::active", G_CALLBACK(on_inspector_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Web Inspector",
                                      "WebKit developer extras on every page: Inspect Element on any "
                                      "right-click, View › Web Inspector (Ctrl+Shift+I) and JavaScript "
                                      "Console (Ctrl+Shift+J).",
                                      inspector));

    GtkWidget *local = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(local), app->settings->developer_local);
    g_signal_connect(local, "notify::active", G_CALLBACK(on_developer_local_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Developer Mode on local sites",
                                      "localhost, 127.0.0.0/8, ::1, .localhost and .test start in "
                                      "Developer Mode. View › Developer Mode switches any site and "
                                      "remembers it in devmode.ini.",
                                      local));

    WebKitSettings *webkit_settings = webkit_settings_new();
    const char *ua = webkit_settings ? webkit_settings_get_user_agent(webkit_settings) : "";
    const char *uri = app->active ? tab_url(app->active) : NULL;
    char *host = devmode_host_of(uri);
    gboolean dev_on = app->devmode != NULL &&
                      devmode_is_on(app->devmode, uri, app->settings->developer_local);
    char *diag = g_strdup_printf("WebKitGTK %u.%u.%u\nDeveloper Mode on this site: %s%s%s\n"
                                 "User agent: %s",
                                 webkit_get_major_version(), webkit_get_minor_version(),
                                 webkit_get_micro_version(), dev_on ? "On" : "Off",
                                 host ? " — " : "", host ? host : "", ua ? ua : "");
    GtkWidget *hint = gtk_label_new(diag);
    g_free(diag);
    g_free(host);
    if (webkit_settings) g_object_unref(webkit_settings);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_selectable(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(box), settings_label_row("Diagnostics", NULL, hint));
    return box;
}

static GtkWidget *build_keyboard_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    static const char *space_names[] = {
        "Alt+1–9 for spaces (Ctrl+1–9 for tabs)",
        "Ctrl+1–9 for spaces (Alt+1–9 for tabs)",
        NULL,
    };
    GtkWidget *space_drop = gtk_drop_down_new_from_strings(space_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(space_drop),
                               shortcuts_space_numbers_on_ctrl(app->shortcuts) ? 1 : 0);
    g_signal_connect(space_drop, "notify::selected", G_CALLBACK(on_space_numbers_changed), ui);
    ui->space_drop = space_drop;
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Space number keys", "What the number row jumps to while its modifier is held.",
                                      space_drop));

    static const char *peek_names[] = {"Shift", "Alt (Option)", "Ctrl", "Super", "Off", NULL};
    GtkWidget *peek_drop = gtk_drop_down_new_from_strings(peek_names);
    PeekModifier peek = shortcuts_peek_modifier(app->shortcuts);
    for (guint i = 0; i < G_N_ELEMENTS(peek_choices); i++) {
        if (peek_choices[i] == peek) gtk_drop_down_set_selected(GTK_DROP_DOWN(peek_drop), i);
    }
    g_signal_connect(peek_drop, "notify::selected", G_CALLBACK(on_peek_changed), ui);
    ui->peek_drop = peek_drop;
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Link peek modifier", "Hold it over a link to see where it goes.", peek_drop));

    gtk_box_append(GTK_BOX(box), settings_label_row(
        "Shortcuts",
        "Click a shortcut to record a new one. Reset puts its default key back. "
        "Saved in ~/.config/search-linux/shortcuts.ini.",
        NULL));

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    MenuSection last = MENU_NONE;
    gsize count = shortcuts_specs_count();
    const ShortcutSpec *specs = shortcuts_specs();
    int row = 0;
    for (gsize i = 0; i < count; i++) {
        const ShortcutSpec *spec = &specs[i];
        if (spec->section != last) {
            last = spec->section;
            GtkWidget *heading = gtk_label_new(shortcuts_section_title(last));
            gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
            gtk_widget_add_css_class(heading, "heading");
            gtk_widget_set_margin_top(heading, row == 0 ? 4 : 14);
            gtk_grid_attach(GTK_GRID(grid), heading, 0, row, 3, 1);
            row++;
        }
        GtkWidget *name = gtk_label_new(spec->title);
        gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
        gtk_widget_set_hexpand(name, TRUE);
        GtkWidget *key_button = gtk_button_new_with_label("None");
        gtk_widget_add_css_class(key_button, "shortcut-key");
        g_object_set_data(G_OBJECT(key_button), "shortcut-spec", (gpointer)spec);
        g_signal_connect(key_button, "clicked", G_CALLBACK(on_shortcut_key_clicked), ui);
        GtkWidget *reset = gtk_button_new_with_label("Reset");
        gtk_widget_add_css_class(reset, "shortcut-reset");
        g_object_set_data(G_OBJECT(reset), "shortcut-spec", (gpointer)spec);
        g_signal_connect(reset, "clicked", G_CALLBACK(on_shortcut_reset_clicked), ui);
        ShortcutRow r = {spec, key_button, reset};
        g_array_append_val(ui->rows, r);
        gtk_grid_attach(GTK_GRID(grid), name, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), key_button, 1, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), reset, 2, row, 1, 1);
        row++;
    }
    gtk_box_append(GTK_BOX(box), grid);

    GtkWidget *reset_all = gtk_button_new_with_label("Reset All to Defaults");
    gtk_widget_set_halign(reset_all, GTK_ALIGN_START);
    gtk_widget_set_margin_top(reset_all, 14);
    g_signal_connect(reset_all, "clicked", G_CALLBACK(on_shortcuts_reset_all), ui);
    gtk_box_append(GTK_BOX(box), reset_all);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

// ── settings: Site permissions ──────────────────────────────────────────────

static void settings_sites_refresh(SettingsUi *ui);

static void on_site_exception_reset(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    const char *host = g_object_get_data(G_OBJECT(button), "site-host");
    if (host == NULL) return;
    char *host_copy = g_strdup(host);
    gboolean had_adblock = sites_adblock_overridden(ui->app->sites, host_copy, NULL);
    sites_reset_host(ui->app->sites, host_copy);
    if (had_adblock) apply_adblock_to_host(ui->app, host_copy, TRUE);
    g_free(host_copy);
    settings_sites_refresh(ui);
}

static void settings_sites_refresh(SettingsUi *ui) {
    if (ui == NULL || ui->sites_box == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(ui->sites_box)) != NULL) {
        gtk_box_remove(GTK_BOX(ui->sites_box), child);
    }
    GPtrArray *entries = sites_entries(ui->app->sites);
    if (entries->len == 0) {
        GtkWidget *empty = gtk_label_new("No site exceptions yet.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(ui->sites_box), empty);
    }
    for (guint i = 0; i < entries->len; i++) {
        SiteEntry *entry = g_ptr_array_index(entries, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_add_css_class(row, "site-permission-row");
        GtkWidget *texts = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(texts, TRUE);
        GtkWidget *host_label = gtk_label_new(entry->host);
        gtk_label_set_xalign(GTK_LABEL(host_label), 0.0f);
        gtk_widget_add_css_class(host_label, "heading");
        GString *summary = g_string_new(NULL);
        for (guint p = 0; p < SITE_PERMISSION_COUNT; p++) {
            if (entry->permissions[p] == SITE_DECISION_ASK) continue;
            if (summary->len > 0) g_string_append(summary, " · ");
            g_string_append_printf(summary, "%s: %s",
                                   site_permission_title((SitePermission)p),
                                   site_decision_title(entry->permissions[p]));
        }
        if (entry->has_adblock) {
            if (summary->len > 0) g_string_append(summary, " · ");
            g_string_append_printf(summary, "Ad blocking: %s", entry->adblock ? "On" : "Off");
        }
        if (summary->len == 0) g_string_append(summary, "No exceptions");
        GtkWidget *summary_label = gtk_label_new(summary->str);
        g_string_free(summary, TRUE);
        gtk_label_set_xalign(GTK_LABEL(summary_label), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(summary_label), TRUE);
        gtk_widget_add_css_class(summary_label, "hint");
        gtk_box_append(GTK_BOX(texts), host_label);
        gtk_box_append(GTK_BOX(texts), summary_label);
        GtkWidget *reset = gtk_button_new_with_label("Reset");
        g_object_set_data_full(G_OBJECT(reset), "site-host", g_strdup(entry->host), g_free);
        g_signal_connect(reset, "clicked", G_CALLBACK(on_site_exception_reset), ui);
        gtk_box_append(GTK_BOX(row), texts);
        gtk_box_append(GTK_BOX(row), reset);
        gtk_box_append(GTK_BOX(ui->sites_box), row);
    }
    sites_entries_free(entries);
}

static GtkWidget *build_sites_page(SettingsUi *ui) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new("Site permissions");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    GtkWidget *hint = gtk_label_new("Sites with saved permission decisions or a tracker-blocking "
                                    "exception. Saved in ~/.config/search-linux/sites.ini.");
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(box), hint);
    ui->sites_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_top(ui->sites_box, 8);
    gtk_box_append(GTK_BOX(box), ui->sites_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

// ── settings: Passwords ─────────────────────────────────────────────────────

#define PASSWORD_MASK "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2"

static void passwords_ui_reload(PasswordsUi *pui);
static void passwords_ui_rebuild(PasswordsUi *pui);
static void start_password_import(PasswordsUi *pui);

static int credential_compare(gconstpointer pa, gconstpointer pb) {
    const Credential *a = *(Credential *const *)pa;
    const Credential *b = *(Credential *const *)pb;
    int c = g_ascii_strcasecmp(a->origin ? a->origin : "", b->origin ? b->origin : "");
    if (c != 0) return c;
    return g_ascii_strcasecmp(a->username ? a->username : "", b->username ? b->username : "");
}

static gboolean hide_password_toast(gpointer data) {
    PasswordsUi *pui = data;
    pui->toast_source = 0;
    gtk_widget_set_visible(pui->toast, FALSE);
    return G_SOURCE_REMOVE;
}

static void password_toast(PasswordsUi *pui, const char *message) {
    if (pui == NULL || pui->toast == NULL) return;
    if (pui->toast_source != 0) {
        g_source_remove(pui->toast_source);
        pui->toast_source = 0;
    }
    gtk_label_set_text(GTK_LABEL(pui->toast), message ? message : "");
    gtk_widget_set_visible(pui->toast, TRUE);
    pui->toast_source = g_timeout_add(3000, hide_password_toast, pui);
}

static void passwords_ui_free(PasswordsUi *pui) {
    if (pui == NULL) return;
    if (pui->toast_source != 0) g_source_remove(pui->toast_source);
    if (pui->creds != NULL) secrets_credentials_free(pui->creds);
    g_free(pui);
}

typedef struct {
    GtkLabel *value;
    GtkWidget *toggle;
    char *password;
    gboolean shown;
} RevealCtx;

static void reveal_ctx_free(gpointer data) {
    RevealCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->password);
    g_free(ctx);
}

static void on_password_reveal(GtkButton *button, gpointer data) {
    RevealCtx *ctx = data;
    (void)button;
    ctx->shown = !ctx->shown;
    gtk_label_set_text(ctx->value, ctx->shown ? ctx->password : PASSWORD_MASK);
    gtk_button_set_label(GTK_BUTTON(ctx->toggle), ctx->shown ? "Hide" : "Show");
}

typedef struct {
    PasswordsUi *pui;
    char *origin;
    char *password;
} CopyCtx;

static void copy_ctx_free(gpointer data) {
    CopyCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->origin);
    g_free(ctx->password);
    g_free(ctx);
}

static void on_password_copy(GtkButton *button, gpointer data) {
    (void)button;
    CopyCtx *ctx = data;
    GdkClipboard *clipboard = gtk_widget_get_clipboard(ctx->pui->page);
    if (clipboard == NULL) return;
    gdk_clipboard_set_text(clipboard, ctx->password);
    char *msg = g_strdup_printf("Password copied for %s", ctx->origin);
    password_toast(ctx->pui, msg);
    g_free(msg);
}

typedef struct {
    PasswordsUi *pui;
    char *origin;
    char *username;
    char *password;
} LoginCtx;

static void login_ctx_free(gpointer data) {
    LoginCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->origin);
    g_free(ctx->username);
    g_free(ctx->password);
    g_free(ctx);
}

static void open_password_dialog(PasswordsUi *pui, const char *origin, const char *username,
                                 const char *password);

static void on_password_edit(GtkButton *button, gpointer data) {
    (void)button;
    LoginCtx *ctx = data;
    open_password_dialog(ctx->pui, ctx->origin, ctx->username, ctx->password);
}

typedef struct {
    PasswordsUi *pui;
    GtkWidget *window;
    char *origin;
    char *username;
} DeleteCtx;

static void delete_ctx_free(gpointer data) {
    DeleteCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->origin);
    g_free(ctx->username);
    g_free(ctx);
}

static void on_delete_password_confirm(GtkButton *button, gpointer data) {
    (void)button;
    DeleteCtx *ctx = data;
    PasswordsUi *pui = ctx->pui;
    gboolean ok = secrets_remove(pui->ui->app->secrets, ctx->origin, ctx->username);
    passwords_ui_reload(pui);
    char *msg = g_strdup_printf(ok ? "Deleted password for %s" : "Could not delete password for %s",
                                ctx->origin);
    password_toast(pui, msg);
    g_free(msg);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_password_delete(GtkButton *button, gpointer data) {
    (void)button;
    LoginCtx *src = data;
    PasswordsUi *pui = src->pui;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Delete Password");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(pui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 400, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    DeleteCtx *ctx = g_new0(DeleteCtx, 1);
    ctx->pui = pui;
    ctx->window = win;
    ctx->origin = g_strdup(src->origin);
    ctx->username = g_strdup(src->username);
    g_object_set_data_full(G_OBJECT(win), "delete-ctx", ctx, delete_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "settings-box");
    char *question = src->username && src->username[0]
                         ? g_strdup_printf("Delete the saved password for %s @ %s?", src->username,
                                           src->origin)
                         : g_strdup_printf("Delete the saved password for %s?", src->origin);
    GtkWidget *label = gtk_label_new(question);
    g_free(question);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *del = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(del, "destructive-action");
    g_signal_connect(del, "clicked", G_CALLBACK(on_delete_password_confirm), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), del);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

static GtkWidget *password_row_new(PasswordsUi *pui, Credential *cred) {
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "password-row");

    GtkWidget *info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(info, TRUE);
    GtkWidget *site = gtk_label_new(cred->origin ? cred->origin : "");
    gtk_label_set_xalign(GTK_LABEL(site), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(site), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(site, "password-site");
    GtkWidget *user = gtk_label_new(cred->username && cred->username[0] ? cred->username : "-");
    gtk_label_set_xalign(GTK_LABEL(user), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(user), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(user, "password-user");
    gtk_box_append(GTK_BOX(info), site);
    gtk_box_append(GTK_BOX(info), user);
    gtk_box_append(GTK_BOX(box), info);

    GtkWidget *value = gtk_label_new(PASSWORD_MASK);
    gtk_label_set_xalign(GTK_LABEL(value), 1.0f);
    gtk_widget_add_css_class(value, "password-value");
    gtk_box_append(GTK_BOX(box), value);

    GtkWidget *show = gtk_button_new_with_label("Show");
    gtk_widget_add_css_class(show, "password-action");
    RevealCtx *reveal = g_new0(RevealCtx, 1);
    reveal->value = GTK_LABEL(value);
    reveal->toggle = show;
    reveal->password = g_strdup(cred->password ? cred->password : "");
    g_object_set_data_full(G_OBJECT(show), "reveal-ctx", reveal, reveal_ctx_free);
    g_signal_connect(show, "clicked", G_CALLBACK(on_password_reveal), reveal);
    gtk_box_append(GTK_BOX(box), show);

    GtkWidget *copy = gtk_button_new_with_label("Copy");
    gtk_widget_add_css_class(copy, "password-action");
    CopyCtx *cc = g_new0(CopyCtx, 1);
    cc->pui = pui;
    cc->origin = g_strdup(cred->origin ? cred->origin : "");
    cc->password = g_strdup(cred->password ? cred->password : "");
    g_object_set_data_full(G_OBJECT(copy), "copy-ctx", cc, copy_ctx_free);
    g_signal_connect(copy, "clicked", G_CALLBACK(on_password_copy), cc);
    gtk_box_append(GTK_BOX(box), copy);

    GtkWidget *edit = gtk_button_new_with_label("Edit");
    gtk_widget_add_css_class(edit, "password-action");
    LoginCtx *ec = g_new0(LoginCtx, 1);
    ec->pui = pui;
    ec->origin = g_strdup(cred->origin ? cred->origin : "");
    ec->username = g_strdup(cred->username ? cred->username : "");
    ec->password = g_strdup(cred->password ? cred->password : "");
    g_object_set_data_full(G_OBJECT(edit), "edit-ctx", ec, login_ctx_free);
    g_signal_connect(edit, "clicked", G_CALLBACK(on_password_edit), ec);
    gtk_box_append(GTK_BOX(box), edit);

    GtkWidget *del = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(del, "password-action");
    gtk_widget_add_css_class(del, "password-delete");
    LoginCtx *dc = g_new0(LoginCtx, 1);
    dc->pui = pui;
    dc->origin = g_strdup(cred->origin ? cred->origin : "");
    dc->username = g_strdup(cred->username ? cred->username : "");
    g_object_set_data_full(G_OBJECT(del), "delete-ctx", dc, login_ctx_free);
    g_signal_connect(del, "clicked", G_CALLBACK(on_password_delete), dc);
    gtk_box_append(GTK_BOX(box), del);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    return row;
}

static void passwords_ui_rebuild(PasswordsUi *pui) {
    if (pui == NULL || pui->list == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(pui->list)) != NULL) {
        gtk_list_box_remove(GTK_LIST_BOX(pui->list), child);
    }
    const char *query = pui->search ? gtk_editable_get_text(GTK_EDITABLE(pui->search)) : "";
    guint total = pui->creds ? pui->creds->len : 0;
    guint shown = 0;
    for (guint i = 0; i < total; i++) {
        Credential *cred = g_ptr_array_index(pui->creds, i);
        if (!password_login_matches(cred->origin, cred->username, query)) continue;
        gtk_list_box_append(GTK_LIST_BOX(pui->list), password_row_new(pui, cred));
        shown++;
    }
    if (shown == 0) {
        GtkWidget *empty = gtk_label_new(total == 0 ? "No saved logins yet." : "No logins match your search.");
        gtk_widget_add_css_class(empty, "password-empty");
        gtk_list_box_append(GTK_LIST_BOX(pui->list), empty);
    }
    if (pui->count != NULL) {
        char *msg = NULL;
        if (query && query[0]) {
            msg = g_strdup_printf("Showing %u of %u saved logins", shown, total);
        } else {
            msg = g_strdup_printf("%u saved %s", total, total == 1 ? "login" : "logins");
        }
        gtk_label_set_text(GTK_LABEL(pui->count), msg);
        g_free(msg);
    }
}

static void passwords_ui_reload(PasswordsUi *pui) {
    if (pui == NULL) return;
    if (pui->creds != NULL) {
        secrets_credentials_free(pui->creds);
        pui->creds = NULL;
    }
    pui->creds = secrets_list_all(pui->ui->app->secrets);
    g_ptr_array_sort(pui->creds, credential_compare);
    passwords_ui_rebuild(pui);
}

static void on_password_search_changed(GtkEditable *editable, gpointer data) {
    (void)editable;
    passwords_ui_rebuild(data);
}

// ── add/edit dialog with the generator ─────────────────────────────────────

typedef struct {
    PasswordsUi *pui;
    GtkWidget *window;
    GtkWidget *origin_entry;
    GtkWidget *user_entry;
    GtkWidget *pass_entry;
    GtkWidget *pass_toggle;
    GtkWidget *length_spin;
    GtkWidget *lower;
    GtkWidget *upper;
    GtkWidget *digits;
    GtkWidget *symbols;
    GtkWidget *entropy;
    GtkWidget *error;
    char *old_origin;
    char *old_username;
    gboolean editing;
} PasswordDialog;

static void password_dialog_free(gpointer data) {
    PasswordDialog *d = data;
    if (d == NULL) return;
    g_free(d->old_origin);
    g_free(d->old_username);
    g_free(d);
}

static void password_dialog_error(PasswordDialog *d, const char *message) {
    gtk_label_set_text(GTK_LABEL(d->error), message ? message : "");
    gtk_widget_set_visible(d->error, message != NULL && message[0] != '\0');
}

static guint password_dialog_classes(PasswordDialog *d) {
    guint classes = 0;
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(d->lower))) classes |= PW_CHAR_LOWER;
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(d->upper))) classes |= PW_CHAR_UPPER;
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(d->digits))) classes |= PW_CHAR_DIGITS;
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(d->symbols))) classes |= PW_CHAR_SYMBOLS;
    return classes;
}

static void password_dialog_update_entropy(PasswordDialog *d) {
    if (d == NULL || d->entropy == NULL) return;
    int length = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->length_spin));
    guint classes = password_dialog_classes(d);
    if (classes == 0) {
        gtk_label_set_text(GTK_LABEL(d->entropy), "Entropy: pick at least one character class");
        return;
    }
    double bits = password_entropy_bits(length, classes);
    char *text = g_strdup_printf("Entropy: %.1f bits (%s)", bits, password_strength_label(bits));
    gtk_label_set_text(GTK_LABEL(d->entropy), text);
    g_free(text);
}

static void on_password_gen_changed(GObject *obj, GParamSpec *spec, gpointer data) {
    (void)obj;
    (void)spec;
    password_dialog_update_entropy(data);
}

static void on_password_generate(GtkButton *button, gpointer data) {
    (void)button;
    PasswordDialog *d = data;
    int length = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->length_spin));
    guint classes = password_dialog_classes(d);
    char *err = NULL;
    char *pw = password_generate(length, classes, &err);
    if (pw == NULL) {
        password_dialog_error(d, err ? err : "Could not generate a password.");
        g_free(err);
        return;
    }
    gtk_editable_set_text(GTK_EDITABLE(d->pass_entry), pw);
    g_free(pw);
    password_dialog_error(d, NULL);
    password_dialog_update_entropy(d);
}

static void on_password_dialog_reveal(GtkButton *button, gpointer data) {
    PasswordDialog *d = data;
    gboolean visible = gtk_entry_get_visibility(GTK_ENTRY(d->pass_entry));
    gtk_entry_set_visibility(GTK_ENTRY(d->pass_entry), !visible);
    gtk_button_set_label(GTK_BUTTON(d->pass_toggle), visible ? "Show" : "Hide");
    (void)button;
}

static void on_password_dialog_save(GtkButton *button, gpointer data) {
    (void)button;
    PasswordDialog *d = data;
    PasswordsUi *pui = d->pui;
    App *app = pui->ui->app;
    const char *raw_origin = gtk_editable_get_text(GTK_EDITABLE(d->origin_entry));
    char *origin = password_origin_from_text(raw_origin);
    if (origin == NULL) {
        password_dialog_error(d, "Enter a site such as example.com.");
        return;
    }
    char *username = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(d->user_entry))));
    const char *password = gtk_editable_get_text(GTK_EDITABLE(d->pass_entry));
    char *verr = NULL;
    if (!password_validate(origin, username, password, &verr)) {
        password_dialog_error(d, verr ? verr : "Invalid login.");
        g_free(verr);
        g_free(username);
        g_free(origin);
        return;
    }
    gboolean ok = secrets_store(app->secrets, origin, username, password);
    if (!ok) {
        password_dialog_error(d, "Could not save to the system keyring.");
        g_free(username);
        g_free(origin);
        return;
    }
    if (d->editing && d->old_origin != NULL && d->old_username != NULL &&
        (strcmp(d->old_origin, origin) != 0 || strcmp(d->old_username, username) != 0)) {
        secrets_remove(app->secrets, d->old_origin, d->old_username);
    }
    passwords_ui_reload(pui);
    char *msg = g_strdup_printf("Saved password for %s", origin);
    password_toast(pui, msg);
    g_free(msg);
    g_free(username);
    g_free(origin);
    gtk_window_destroy(GTK_WINDOW(d->window));
}

static GtkWidget *password_dialog_row(const char *label_text, GtkWidget *control) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *label = gtk_label_new(label_text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_widget_set_size_request(label, 86, -1);
    gtk_widget_set_hexpand(control, TRUE);
    gtk_box_append(GTK_BOX(row), label);
    gtk_box_append(GTK_BOX(row), control);
    return row;
}

static void open_password_dialog(PasswordsUi *pui, const char *origin, const char *username,
                                 const char *password) {
    if (pui == NULL) return;
    GtkWidget *win = gtk_window_new();
    gboolean editing = origin != NULL;
    gtk_window_set_title(GTK_WINDOW(win), editing ? "Edit Password" : "Add Password");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(pui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 480, -1);

    PasswordDialog *d = g_new0(PasswordDialog, 1);
    d->pui = pui;
    d->window = win;
    d->editing = editing;
    d->old_origin = editing ? g_strdup(origin) : NULL;
    d->old_username = editing ? g_strdup(username ? username : "") : NULL;
    g_object_set_data_full(G_OBJECT(win), "password-dialog", d, password_dialog_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *heading = gtk_label_new(editing ? "Edit saved login" : "Add a saved login");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);

    d->origin_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->origin_entry), "example.com or https://example.com/login");
    gtk_editable_set_text(GTK_EDITABLE(d->origin_entry), origin ? origin : "");
    gtk_box_append(GTK_BOX(box), password_dialog_row("Site", d->origin_entry));

    d->user_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->user_entry), "username or email");
    gtk_editable_set_text(GTK_EDITABLE(d->user_entry), username ? username : "");
    gtk_box_append(GTK_BOX(box), password_dialog_row("Username", d->user_entry));

    GtkWidget *pass_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    d->pass_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(d->pass_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(d->pass_entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->pass_entry), "password");
    gtk_editable_set_text(GTK_EDITABLE(d->pass_entry), password ? password : "");
    gtk_widget_set_hexpand(d->pass_entry, TRUE);
    d->pass_toggle = gtk_button_new_with_label("Show");
    g_signal_connect(d->pass_toggle, "clicked", G_CALLBACK(on_password_dialog_reveal), d);
    gtk_box_append(GTK_BOX(pass_row), d->pass_entry);
    gtk_box_append(GTK_BOX(pass_row), d->pass_toggle);
    gtk_box_append(GTK_BOX(box), password_dialog_row("Password", pass_row));

    d->error = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(d->error), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(d->error), TRUE);
    gtk_widget_add_css_class(d->error, "password-error");
    gtk_widget_set_visible(d->error, FALSE);
    gtk_box_append(GTK_BOX(box), d->error);

    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(box), sep);

    GtkWidget *gen_title = gtk_label_new("Password Generator");
    gtk_label_set_xalign(GTK_LABEL(gen_title), 0.0f);
    gtk_widget_add_css_class(gen_title, "heading");
    gtk_box_append(GTK_BOX(box), gen_title);

    GtkWidget *len_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *len_label = gtk_label_new("Length");
    d->length_spin = gtk_spin_button_new_with_range(PW_LENGTH_MIN, PW_LENGTH_MAX, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->length_spin), 16);
    g_signal_connect(d->length_spin, "value-changed", G_CALLBACK(on_password_gen_changed), d);
    gtk_box_append(GTK_BOX(len_row), len_label);
    gtk_box_append(GTK_BOX(len_row), d->length_spin);
    gtk_box_append(GTK_BOX(box), len_row);

    GtkWidget *checks = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    d->lower = gtk_check_button_new_with_label("a-z");
    d->upper = gtk_check_button_new_with_label("A-Z");
    d->digits = gtk_check_button_new_with_label("0-9");
    d->symbols = gtk_check_button_new_with_label("!@#");
    GtkWidget *check_list[] = {d->lower, d->upper, d->digits, d->symbols};
    for (gsize i = 0; i < G_N_ELEMENTS(check_list); i++) {
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check_list[i]), TRUE);
        g_signal_connect(check_list[i], "toggled", G_CALLBACK(on_password_gen_changed), d);
        gtk_box_append(GTK_BOX(checks), check_list[i]);
    }
    gtk_box_append(GTK_BOX(box), checks);

    d->entropy = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(d->entropy), 0.0f);
    gtk_widget_add_css_class(d->entropy, "hint");
    gtk_box_append(GTK_BOX(box), d->entropy);

    GtkWidget *gen_button = gtk_button_new_with_label("Generate Password");
    gtk_widget_set_halign(gen_button, GTK_ALIGN_START);
    g_signal_connect(gen_button, "clicked", G_CALLBACK(on_password_generate), d);
    gtk_box_append(GTK_BOX(box), gen_button);
    password_dialog_update_entropy(d);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    gtk_widget_set_margin_top(buttons, 6);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *save = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_password_dialog_save), d);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_grab_focus(d->origin_entry);
}

// ── CSV import ──────────────────────────────────────────────────────────────

static void show_password_message(PasswordsUi *pui, const char *title, const char *message) {
    if (pui == NULL) return;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(pui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 520, -1);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *label = gtk_label_new(message ? message : "");
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 320);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), label);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);
    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), win);
    gtk_box_append(GTK_BOX(box), close);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

typedef struct {
    PasswordsUi *pui;
    GtkWidget *window;
    gulong destroy_handler;
} ImportCtx;

static void on_import_settings_destroyed(GtkWidget *widget, gpointer data) {
    (void)widget;
    ImportCtx *ctx = data;
    ctx->pui = NULL;
    ctx->window = NULL;
    ctx->destroy_handler = 0;
}

static void on_import_passwords_file(GObject *source, GAsyncResult *res, gpointer data) {
    ImportCtx *ctx = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    PasswordsUi *pui = ctx->pui;
    if (pui != NULL && ctx->window != NULL && ctx->destroy_handler != 0) {
        g_signal_handler_disconnect(ctx->window, ctx->destroy_handler);
    }
    g_free(ctx);
    if (error != NULL) {
        g_error_free(error);
        if (file != NULL) g_object_unref(file);
        return;
    }
    if (file == NULL) return;
    if (pui == NULL) {
        g_object_unref(file);
        return;
    }
    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (path == NULL) return;

    char *text = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    if (!g_file_get_contents(path, &text, &len, &read_error)) {
        char *msg = g_strdup_printf("Could not read %s: %s", path, read_error ? read_error->message : "error");
        show_password_message(pui, "Import Passwords", msg);
        g_free(msg);
        if (read_error) g_error_free(read_error);
        g_free(path);
        return;
    }
    g_free(path);

    PasswordImport *import = password_import_csv(text);
    g_free(text);
    int imported = 0;
    int failed_store = 0;
    for (guint i = 0; i < import->credentials->len; i++) {
        ImportedCredential *c = g_ptr_array_index(import->credentials, i);
        if (secrets_store(pui->ui->app->secrets, c->origin, c->username, c->password)) imported++;
        else failed_store++;
    }

    GString *msg = g_string_new(NULL);
    g_string_append_printf(msg, "Imported %d of %d saved %s.\n", imported, import->rows,
                           import->rows == 1 ? "login" : "logins");
    if (failed_store > 0) {
        g_string_append_printf(msg, "Could not store %d in the system keyring.\n", failed_store);
    }
    if (import->errors->len > 0) {
        g_string_append_printf(msg, "\nSkipped %u %s:\n", import->errors->len,
                               import->errors->len == 1 ? "row" : "rows");
        guint limit = MIN(import->errors->len, 50u);
        for (guint i = 0; i < limit; i++) {
            PasswordImportError *e = g_ptr_array_index(import->errors, i);
            g_string_append_printf(msg, "Line %d: %s\n", e->line, e->message);
        }
        if (import->errors->len > limit) {
            g_string_append_printf(msg, "... and %u more.\n", import->errors->len - limit);
        }
    }
    if (imported > 0) {
        passwords_ui_reload(pui);
        char *toast = g_strdup_printf("Imported %d %s", imported, imported == 1 ? "password" : "passwords");
        password_toast(pui, toast);
        g_free(toast);
    }
    show_password_message(pui, "Import Passwords", msg->str);
    g_string_free(msg, TRUE);
    password_import_free(import);
}

static void start_password_import(PasswordsUi *pui) {
    if (pui == NULL) return;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import Passwords (CSV)");
    ImportCtx *ctx = g_new0(ImportCtx, 1);
    ctx->pui = pui;
    ctx->window = pui->ui->window;
    ctx->destroy_handler =
        g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_import_settings_destroyed), ctx);
    gtk_file_dialog_open(dialog, GTK_WINDOW(pui->ui->window), NULL, on_import_passwords_file, ctx);
    g_object_unref(dialog);
}

static void on_add_password_clicked(GtkButton *button, gpointer data) {
    (void)button;
    open_password_dialog(data, NULL, NULL, NULL);
}

static void on_import_passwords_clicked(GtkButton *button, gpointer data) {
    (void)button;
    start_password_import(data);
}

static GtkWidget *build_passwords_page(SettingsUi *ui) {
    PasswordsUi *pui = g_new0(PasswordsUi, 1);
    pui->ui = ui;
    ui->passwords = pui;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(box, "settings-box");
    pui->page = box;

    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    pui->search = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(pui->search), "Search saved logins");
    gtk_widget_set_hexpand(pui->search, TRUE);
    g_signal_connect(pui->search, "changed", G_CALLBACK(on_password_search_changed), pui);
    gtk_box_append(GTK_BOX(toolbar), pui->search);

    GtkWidget *add = gtk_button_new_with_label("Add Password...");
    g_signal_connect(add, "clicked", G_CALLBACK(on_add_password_clicked), pui);
    gtk_box_append(GTK_BOX(toolbar), add);

    GtkWidget *import = gtk_button_new_with_label("Import CSV...");
    g_signal_connect(import, "clicked", G_CALLBACK(on_import_passwords_clicked), pui);
    gtk_box_append(GTK_BOX(toolbar), import);
    gtk_box_append(GTK_BOX(box), toolbar);

    pui->toast = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(pui->toast), 0.0f);
    gtk_widget_add_css_class(pui->toast, "password-toast");
    gtk_widget_set_visible(pui->toast, FALSE);
    gtk_box_append(GTK_BOX(box), pui->toast);

    pui->count = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(pui->count), 0.0f);
    gtk_widget_add_css_class(pui->count, "hint");
    gtk_box_append(GTK_BOX(box), pui->count);

    pui->list = gtk_list_box_new();
    gtk_widget_add_css_class(pui->list, "password-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(pui->list), GTK_SELECTION_NONE);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), pui->list);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    GtkWidget *info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(info, "password-info");
    gtk_box_append(GTK_BOX(info), settings_label_row(
        "Passkeys (WebAuthn)",
        "Not available on Linux. WebKitGTK 2.54.5 is built without WebAuthn "
        "(ENABLE_WEB_AUTHN is off for the GTK port and there is no GTK passkey or "
        "platform-authenticator API), so sites cannot create or use passkeys here. "
        "Passkeys from iCloud Keychain and one-time codes from Messages are macOS-only.",
        NULL));
    gtk_box_append(GTK_BOX(info), settings_label_row(
        "Verification codes",
        "When a one-time-code field is focused on a sign-in page, a 4–8 digit code "
        "found on the clipboard appears in the bar above the page. Click it to fill the "
        "field; nothing is filled on its own, and private tabs never offer codes.",
        NULL));
    gtk_box_append(GTK_BOX(box), info);

    passwords_ui_reload(pui);
    return box;
}

// ── Settings › Autofill (addresses and payment cards) ───────────────────────

struct AutofillUi {
    SettingsUi *ui;
    GtkWidget *page;
    GtkWidget *address_list;
    GtkWidget *card_list;
    GtkWidget *address_count;
    GtkWidget *card_count;
    GtkWidget *toast;
    guint toast_source;
    GPtrArray *addresses; // AutofillAddress*
    GPtrArray *cards;     // AutofillCard*
};

static void autofill_ui_reload(AutofillUi *aui);
static void autofill_addresses_rebuild(AutofillUi *aui);
static void autofill_cards_rebuild(AutofillUi *aui);
static void open_autofill_address_dialog(AutofillUi *aui, const char *edit_id);
static void open_autofill_card_dialog(AutofillUi *aui, const char *edit_id);

static gboolean hide_autofill_toast(gpointer data) {
    AutofillUi *aui = data;
    aui->toast_source = 0;
    if (aui->toast != NULL) gtk_widget_set_visible(aui->toast, FALSE);
    return G_SOURCE_REMOVE;
}

static void autofill_toast(AutofillUi *aui, const char *message) {
    if (aui == NULL || aui->toast == NULL) return;
    if (aui->toast_source != 0) {
        g_source_remove(aui->toast_source);
        aui->toast_source = 0;
    }
    gtk_label_set_text(GTK_LABEL(aui->toast), message ? message : "");
    gtk_widget_set_visible(aui->toast, TRUE);
    aui->toast_source = g_timeout_add(3000, hide_autofill_toast, aui);
}

static void autofill_ui_free(AutofillUi *aui) {
    if (aui == NULL) return;
    if (aui->toast_source != 0) g_source_remove(aui->toast_source);
    if (aui->addresses != NULL) g_ptr_array_unref(aui->addresses);
    if (aui->cards != NULL) g_ptr_array_unref(aui->cards);
    g_free(aui);
}

static gint autofill_address_compare(gconstpointer pa, gconstpointer pb) {
    const AutofillAddress *a = *(AutofillAddress *const *)pa;
    const AutofillAddress *b = *(AutofillAddress *const *)pb;
    int c = g_ascii_strcasecmp(a->name ? a->name : "", b->name ? b->name : "");
    if (c != 0) return c;
    return g_ascii_strcasecmp(a->city ? a->city : "", b->city ? b->city : "");
}

static gint autofill_card_compare(gconstpointer pa, gconstpointer pb) {
    const AutofillCard *a = *(AutofillCard *const *)pa;
    const AutofillCard *b = *(AutofillCard *const *)pb;
    int c = g_ascii_strcasecmp(a->brand ? a->brand : "", b->brand ? b->brand : "");
    if (c != 0) return c;
    return g_ascii_strcasecmp(a->cardholder ? a->cardholder : "", b->cardholder ? b->cardholder : "");
}

static AutofillAddress *autofill_find_address(AutofillUi *aui, const char *id) {
    if (aui == NULL || aui->addresses == NULL || id == NULL) return NULL;
    for (guint i = 0; i < aui->addresses->len; i++) {
        AutofillAddress *a = g_ptr_array_index(aui->addresses, i);
        if (g_strcmp0(a->id, id) == 0) return a;
    }
    return NULL;
}

static AutofillCard *autofill_find_card(AutofillUi *aui, const char *id) {
    if (aui == NULL || aui->cards == NULL || id == NULL) return NULL;
    for (guint i = 0; i < aui->cards->len; i++) {
        AutofillCard *c = g_ptr_array_index(aui->cards, i);
        if (g_strcmp0(c->id, id) == 0) return c;
    }
    return NULL;
}

typedef struct {
    AutofillUi *aui;
    char *id;
} AutofillActionCtx;

static void autofill_action_ctx_free(gpointer data) {
    AutofillActionCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->id);
    g_free(ctx);
}

static AutofillActionCtx *autofill_action_ctx_new(AutofillUi *aui, const char *id) {
    AutofillActionCtx *ctx = g_new0(AutofillActionCtx, 1);
    ctx->aui = aui;
    ctx->id = g_strdup(id ? id : "");
    return ctx;
}

static void on_autofill_address_edit(GtkButton *button, gpointer data) {
    (void)button;
    AutofillActionCtx *ctx = data;
    open_autofill_address_dialog(ctx->aui, ctx->id);
}

static void on_autofill_card_edit(GtkButton *button, gpointer data) {
    (void)button;
    AutofillActionCtx *ctx = data;
    open_autofill_card_dialog(ctx->aui, ctx->id);
}

typedef struct {
    AutofillUi *aui;
    char *kind;
    char *id;
    GtkWidget *window;
} AutofillDeleteCtx;

static void autofill_delete_ctx_free(gpointer data) {
    AutofillDeleteCtx *ctx = data;
    if (ctx == NULL) return;
    g_free(ctx->kind);
    g_free(ctx->id);
    g_free(ctx);
}

static void on_autofill_delete_confirm(GtkButton *button, gpointer data) {
    (void)button;
    AutofillDeleteCtx *ctx = data;
    AutofillUi *aui = ctx->aui;
    App *app = aui->ui->app;
    gboolean card = g_strcmp0(ctx->kind, "card") == 0;
    gboolean ok = autofill_secrets_remove(app->autofill, ctx->kind, ctx->id);
    autofill_ui_reload(aui);
    const char *what = card ? "payment card" : "address";
    char *msg = g_strdup_printf(ok ? "Deleted saved %s" : "Could not delete saved %s", what);
    autofill_toast(aui, msg);
    g_free(msg);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void open_autofill_address_delete(AutofillUi *aui, const char *id) {
    AutofillAddress *a = autofill_find_address(aui, id);
    const char *name = a && a->name && a->name[0] ? a->name : "this address";
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Delete Address");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(aui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 420, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    AutofillDeleteCtx *ctx = g_new0(AutofillDeleteCtx, 1);
    ctx->aui = aui;
    ctx->kind = g_strdup("address");
    ctx->id = g_strdup(id);
    ctx->window = win;
    g_object_set_data_full(G_OBJECT(win), "autofill-delete", ctx, autofill_delete_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "settings-box");
    char *question = g_strdup_printf("Delete the saved address for %s?", name);
    GtkWidget *label = gtk_label_new(question);
    g_free(question);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *del = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(del, "destructive-action");
    g_signal_connect(del, "clicked", G_CALLBACK(on_autofill_delete_confirm), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), del);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

static void open_autofill_card_delete(AutofillUi *aui, const char *id) {
    AutofillCard *c = autofill_find_card(aui, id);
    char *masked = autofill_card_mask(c ? c->number : NULL);
    const char *brand = c && c->brand && c->brand[0] ? c->brand : "card";
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Delete Payment Card");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(aui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 420, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    AutofillDeleteCtx *ctx = g_new0(AutofillDeleteCtx, 1);
    ctx->aui = aui;
    ctx->kind = g_strdup("card");
    ctx->id = g_strdup(id);
    ctx->window = win;
    g_object_set_data_full(G_OBJECT(win), "autofill-delete", ctx, autofill_delete_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "settings-box");
    char *question = g_strdup_printf("Delete the saved %s %s?", brand, masked);
    GtkWidget *label = gtk_label_new(question);
    g_free(question);
    g_free(masked);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *del = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(del, "destructive-action");
    g_signal_connect(del, "clicked", G_CALLBACK(on_autofill_delete_confirm), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), del);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

static void on_autofill_address_delete(GtkButton *button, gpointer data) {
    (void)button;
    AutofillActionCtx *ctx = data;
    open_autofill_address_delete(ctx->aui, ctx->id);
}

static void on_autofill_card_delete(GtkButton *button, gpointer data) {
    (void)button;
    AutofillActionCtx *ctx = data;
    open_autofill_card_delete(ctx->aui, ctx->id);
}

static GtkWidget *autofill_action_button(const char *label, const char *extra_class, GCallback cb,
                                         AutofillUi *aui, const char *id) {
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(btn, "autofill-action");
    if (extra_class != NULL) gtk_widget_add_css_class(btn, extra_class);
    AutofillActionCtx *ctx = autofill_action_ctx_new(aui, id);
    g_object_set_data_full(G_OBJECT(btn), "autofill-ctx", ctx, autofill_action_ctx_free);
    g_signal_connect(btn, "clicked", cb, ctx);
    return btn;
}

static GtkWidget *autofill_address_row_new(AutofillUi *aui, AutofillAddress *a) {
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "autofill-row");

    GtkWidget *info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(info, TRUE);
    const char *title_text = a->name && a->name[0] ? a->name : "Address";
    GtkWidget *title = gtk_label_new(title_text);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(title, "autofill-title");
    gtk_box_append(GTK_BOX(info), title);

    GString *where = g_string_new(a->street ? a->street : "");
    if (a->zip && a->zip[0])
        g_string_append_printf(where, "%s%s", where->len ? ", " : "", a->zip);
    if (a->city && a->city[0])
        g_string_append_printf(where, "%s%s", where->len ? " " : "", a->city);
    if (a->country && a->country[0])
        g_string_append_printf(where, "%s%s", where->len ? ", " : "", a->country);
    GString *contact = g_string_new(NULL);
    if (a->email && a->email[0]) g_string_append(contact, a->email);
    if (a->phone && a->phone[0])
        g_string_append_printf(contact, "%s%s", contact->len ? " \xc2\xb7 " : "", a->phone);
    if (contact->len > 0)
        g_string_append_printf(where, "%s%s", where->len ? " \xc2\xb7 " : "", contact->str);
    g_string_free(contact, TRUE);

    GtkWidget *sub = gtk_label_new(where->str);
    g_string_free(where, TRUE);
    gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(sub, "autofill-sub");
    gtk_box_append(GTK_BOX(info), sub);
    gtk_box_append(GTK_BOX(box), info);

    gtk_box_append(GTK_BOX(box),
                   autofill_action_button("Edit", NULL, G_CALLBACK(on_autofill_address_edit), aui, a->id));
    gtk_box_append(GTK_BOX(box),
                   autofill_action_button("Delete", "autofill-delete",
                                          G_CALLBACK(on_autofill_address_delete), aui, a->id));
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    return row;
}

static GtkWidget *autofill_card_row_new(AutofillUi *aui, AutofillCard *c) {
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "autofill-row");

    GtkWidget *info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(info, TRUE);
    char *mask = autofill_card_mask(c->number);
    const char *brand = c->brand && c->brand[0] ? c->brand : "Card";
    char *title_text = g_strdup_printf("%s %s", brand, mask);
    g_free(mask);
    GtkWidget *title = gtk_label_new(title_text);
    g_free(title_text);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(title, "autofill-title");
    gtk_box_append(GTK_BOX(info), title);

    char *sub_text = g_strdup_printf("%s \xc2\xb7 %s",
                                     c->cardholder && c->cardholder[0] ? c->cardholder : "-",
                                     c->expiry && c->expiry[0] ? c->expiry : "-");
    GtkWidget *sub = gtk_label_new(sub_text);
    g_free(sub_text);
    gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(sub, "autofill-sub");
    gtk_box_append(GTK_BOX(info), sub);
    gtk_box_append(GTK_BOX(box), info);

    gtk_box_append(GTK_BOX(box),
                   autofill_action_button("Edit", NULL, G_CALLBACK(on_autofill_card_edit), aui, c->id));
    gtk_box_append(GTK_BOX(box),
                   autofill_action_button("Delete", "autofill-delete",
                                          G_CALLBACK(on_autofill_card_delete), aui, c->id));
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    return row;
}

static void autofill_clear_list(GtkWidget *list) {
    if (list == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(list)) != NULL)
        gtk_list_box_remove(GTK_LIST_BOX(list), child);
}

static void autofill_addresses_rebuild(AutofillUi *aui) {
    if (aui == NULL || aui->address_list == NULL) return;
    autofill_clear_list(aui->address_list);
    guint total = aui->addresses ? aui->addresses->len : 0;
    for (guint i = 0; i < total; i++)
        gtk_list_box_append(GTK_LIST_BOX(aui->address_list),
                            autofill_address_row_new(aui, g_ptr_array_index(aui->addresses, i)));
    if (total == 0) {
        GtkWidget *empty = gtk_label_new("No saved addresses yet.");
        gtk_widget_add_css_class(empty, "autofill-empty");
        gtk_list_box_append(GTK_LIST_BOX(aui->address_list), empty);
    }
    if (aui->address_count != NULL) {
        char *msg = g_strdup_printf("%u saved %s", total, total == 1 ? "address" : "addresses");
        gtk_label_set_text(GTK_LABEL(aui->address_count), msg);
        g_free(msg);
    }
}

static void autofill_cards_rebuild(AutofillUi *aui) {
    if (aui == NULL || aui->card_list == NULL) return;
    autofill_clear_list(aui->card_list);
    guint total = aui->cards ? aui->cards->len : 0;
    for (guint i = 0; i < total; i++)
        gtk_list_box_append(GTK_LIST_BOX(aui->card_list),
                            autofill_card_row_new(aui, g_ptr_array_index(aui->cards, i)));
    if (total == 0) {
        GtkWidget *empty = gtk_label_new("No saved payment cards yet.");
        gtk_widget_add_css_class(empty, "autofill-empty");
        gtk_list_box_append(GTK_LIST_BOX(aui->card_list), empty);
    }
    if (aui->card_count != NULL) {
        char *msg = g_strdup_printf("%u saved payment %s", total, total == 1 ? "card" : "cards");
        gtk_label_set_text(GTK_LABEL(aui->card_count), msg);
        g_free(msg);
    }
}

static void autofill_ui_reload(AutofillUi *aui) {
    if (aui == NULL) return;
    App *app = aui->ui->app;
    if (aui->addresses != NULL) {
        g_ptr_array_unref(aui->addresses);
        aui->addresses = NULL;
    }
    if (aui->cards != NULL) {
        g_ptr_array_unref(aui->cards);
        aui->cards = NULL;
    }
    aui->addresses = autofill_secrets_list_addresses(app->autofill);
    aui->cards = autofill_secrets_list_cards(app->autofill);
    g_ptr_array_sort(aui->addresses, autofill_address_compare);
    g_ptr_array_sort(aui->cards, autofill_card_compare);
    autofill_addresses_rebuild(aui);
    autofill_cards_rebuild(aui);
}

// ── add/edit dialogs ────────────────────────────────────────────────────────

static GtkWidget *autofill_dialog_row(const char *label_text, GtkWidget *control) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *label = gtk_label_new(label_text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_widget_set_size_request(label, 90, -1);
    gtk_widget_set_hexpand(control, TRUE);
    gtk_box_append(GTK_BOX(row), label);
    gtk_box_append(GTK_BOX(row), control);
    return row;
}

static GtkWidget *autofill_dialog_entry(GtkWidget *box, const char *label, const char *placeholder,
                                        const char *value) {
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
    gtk_editable_set_text(GTK_EDITABLE(entry), value ? value : "");
    gtk_box_append(GTK_BOX(box), autofill_dialog_row(label, entry));
    return entry;
}

static char *autofill_entry_text(GtkWidget *entry) {
    return g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry))));
}

static void autofill_dialog_error(GtkWidget *label, const char *message) {
    gtk_label_set_text(GTK_LABEL(label), message ? message : "");
    gtk_widget_set_visible(label, message != NULL && message[0] != '\0');
}

enum {
    AF_ADDR_NAME,
    AF_ADDR_EMAIL,
    AF_ADDR_PHONE,
    AF_ADDR_STREET,
    AF_ADDR_CITY,
    AF_ADDR_ZIP,
    AF_ADDR_COUNTRY,
    AF_ADDR_FIELDS,
};

typedef struct {
    AutofillUi *aui;
    GtkWidget *window;
    GtkWidget *entries[AF_ADDR_FIELDS];
    GtkWidget *error;
    char *edit_id;
} AutofillAddressDialog;

static void autofill_address_dialog_free(gpointer data) {
    AutofillAddressDialog *d = data;
    if (d == NULL) return;
    g_free(d->edit_id);
    g_free(d);
}

static void on_autofill_address_save(GtkButton *button, gpointer data) {
    (void)button;
    AutofillAddressDialog *d = data;
    AutofillUi *aui = d->aui;
    App *app = aui->ui->app;
    AutofillAddress *a = autofill_address_new();
    if (d->edit_id != NULL) {
        g_free(a->id);
        a->id = g_strdup(d->edit_id);
    }
    g_free(a->name); a->name = autofill_entry_text(d->entries[AF_ADDR_NAME]);
    g_free(a->email); a->email = autofill_entry_text(d->entries[AF_ADDR_EMAIL]);
    g_free(a->phone); a->phone = autofill_entry_text(d->entries[AF_ADDR_PHONE]);
    g_free(a->street); a->street = autofill_entry_text(d->entries[AF_ADDR_STREET]);
    g_free(a->city); a->city = autofill_entry_text(d->entries[AF_ADDR_CITY]);
    g_free(a->zip); a->zip = autofill_entry_text(d->entries[AF_ADDR_ZIP]);
    g_free(a->country); a->country = autofill_entry_text(d->entries[AF_ADDR_COUNTRY]);
    char *err = NULL;
    if (!autofill_address_validate(a, &err)) {
        autofill_dialog_error(d->error, err ? err : "Invalid address.");
        g_free(err);
        autofill_address_free(a);
        return;
    }
    if (!autofill_secrets_save_address(app->autofill, a)) {
        autofill_dialog_error(d->error, "Could not save the address to the system keyring.");
        autofill_address_free(a);
        return;
    }
    autofill_address_free(a);
    autofill_ui_reload(aui);
    autofill_toast(aui, "Saved address");
    gtk_window_destroy(GTK_WINDOW(d->window));
}

static void open_autofill_address_dialog(AutofillUi *aui, const char *edit_id) {
    if (aui == NULL) return;
    AutofillAddress *existing = edit_id ? autofill_find_address(aui, edit_id) : NULL;
    gboolean editing = existing != NULL;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), editing ? "Edit Address" : "Add Address");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(aui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 520, -1);

    AutofillAddressDialog *d = g_new0(AutofillAddressDialog, 1);
    d->aui = aui;
    d->window = win;
    d->edit_id = editing ? g_strdup(existing->id) : NULL;
    g_object_set_data_full(G_OBJECT(win), "autofill-address-dialog", d, autofill_address_dialog_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new(editing ? "Edit saved address" : "Add a saved address");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);

    d->entries[AF_ADDR_NAME] = autofill_dialog_entry(box, "Name", "Alice Example",
                                                     editing ? existing->name : "");
    d->entries[AF_ADDR_EMAIL] = autofill_dialog_entry(box, "Email", "alice@example.com",
                                                      editing ? existing->email : "");
    d->entries[AF_ADDR_PHONE] = autofill_dialog_entry(box, "Phone", "+49 30 123456",
                                                      editing ? existing->phone : "");
    d->entries[AF_ADDR_STREET] = autofill_dialog_entry(box, "Street", "Musterstrasse 12",
                                                       editing ? existing->street : "");
    d->entries[AF_ADDR_CITY] = autofill_dialog_entry(box, "City", "Berlin",
                                                     editing ? existing->city : "");
    d->entries[AF_ADDR_ZIP] = autofill_dialog_entry(box, "ZIP", "10115",
                                                    editing ? existing->zip : "");
    d->entries[AF_ADDR_COUNTRY] = autofill_dialog_entry(box, "Country", "Germany",
                                                        editing ? existing->country : "");

    d->error = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(d->error), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(d->error), TRUE);
    gtk_widget_add_css_class(d->error, "password-error");
    gtk_widget_set_visible(d->error, FALSE);
    gtk_box_append(GTK_BOX(box), d->error);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    gtk_widget_set_margin_top(buttons, 6);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *save = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_autofill_address_save), d);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_grab_focus(d->entries[AF_ADDR_NAME]);
}

enum {
    AF_CARD_HOLDER,
    AF_CARD_BRAND,
    AF_CARD_NUMBER,
    AF_CARD_EXPIRY,
    AF_CARD_FIELDS,
};

typedef struct {
    AutofillUi *aui;
    GtkWidget *window;
    GtkWidget *entries[AF_CARD_FIELDS];
    GtkWidget *error;
    char *edit_id;
} AutofillCardDialog;

static void autofill_card_dialog_free(gpointer data) {
    AutofillCardDialog *d = data;
    if (d == NULL) return;
    g_free(d->edit_id);
    g_free(d);
}

static void on_autofill_card_save(GtkButton *button, gpointer data) {
    (void)button;
    AutofillCardDialog *d = data;
    AutofillUi *aui = d->aui;
    App *app = aui->ui->app;
    AutofillCard *c = autofill_card_new();
    if (d->edit_id != NULL) {
        g_free(c->id);
        c->id = g_strdup(d->edit_id);
    }
    g_free(c->cardholder); c->cardholder = autofill_entry_text(d->entries[AF_CARD_HOLDER]);
    g_free(c->brand); c->brand = autofill_entry_text(d->entries[AF_CARD_BRAND]);
    g_free(c->number); c->number = autofill_entry_text(d->entries[AF_CARD_NUMBER]);
    g_free(c->expiry); c->expiry = autofill_entry_text(d->entries[AF_CARD_EXPIRY]);
    char *err = NULL;
    if (!autofill_card_validate(c, &err)) {
        autofill_dialog_error(d->error, err ? err : "Invalid payment card.");
        g_free(err);
        autofill_card_free(c);
        return;
    }
    if (!autofill_secrets_save_card(app->autofill, c)) {
        autofill_dialog_error(d->error, "Could not save the card to the system keyring.");
        autofill_card_free(c);
        return;
    }
    autofill_card_free(c);
    autofill_ui_reload(aui);
    autofill_toast(aui, "Saved payment card");
    gtk_window_destroy(GTK_WINDOW(d->window));
}

static void open_autofill_card_dialog(AutofillUi *aui, const char *edit_id) {
    if (aui == NULL) return;
    AutofillCard *existing = edit_id ? autofill_find_card(aui, edit_id) : NULL;
    gboolean editing = existing != NULL;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), editing ? "Edit Payment Card" : "Add Payment Card");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(aui->ui->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 480, -1);

    AutofillCardDialog *d = g_new0(AutofillCardDialog, 1);
    d->aui = aui;
    d->window = win;
    d->edit_id = editing ? g_strdup(existing->id) : NULL;
    g_object_set_data_full(G_OBJECT(win), "autofill-card-dialog", d, autofill_card_dialog_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new(editing ? "Edit saved payment card" : "Add a payment card");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);

    d->entries[AF_CARD_HOLDER] = autofill_dialog_entry(box, "Cardholder", "Alice Example",
                                                       editing ? existing->cardholder : "");
    d->entries[AF_CARD_BRAND] = autofill_dialog_entry(box, "Brand", "Visa (detected automatically)",
                                                      editing ? existing->brand : "");
    d->entries[AF_CARD_NUMBER] = autofill_dialog_entry(box, "Card number", "4242 4242 4242 4242",
                                                       editing ? existing->number : "");
    d->entries[AF_CARD_EXPIRY] = autofill_dialog_entry(box, "Expiry", "MM/YY",
                                                       editing ? existing->expiry : "");

    d->error = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(d->error), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(d->error), TRUE);
    gtk_widget_add_css_class(d->error, "password-error");
    gtk_widget_set_visible(d->error, FALSE);
    gtk_box_append(GTK_BOX(box), d->error);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    gtk_widget_set_margin_top(buttons, 6);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *save = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_autofill_card_save), d);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_grab_focus(d->entries[AF_CARD_HOLDER]);
}

static void on_add_autofill_address_clicked(GtkButton *button, gpointer data) {
    (void)button;
    open_autofill_address_dialog(data, NULL);
}

static void on_add_autofill_card_clicked(GtkButton *button, gpointer data) {
    (void)button;
    open_autofill_card_dialog(data, NULL);
}

static GtkWidget *autofill_section_new(AutofillUi *aui, gboolean card) {
    GtkWidget *section = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(section, "autofill-section");
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = gtk_label_new(card ? "Payment cards" : "Addresses");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_widget_add_css_class(title, "heading");
    GtkWidget *add = gtk_button_new_with_label(card ? "Add Card..." : "Add Address...");
    if (card)
        g_signal_connect(add, "clicked", G_CALLBACK(on_add_autofill_card_clicked), aui);
    else
        g_signal_connect(add, "clicked", G_CALLBACK(on_add_autofill_address_clicked), aui);
    gtk_box_append(GTK_BOX(header), title);
    gtk_box_append(GTK_BOX(header), add);
    gtk_box_append(GTK_BOX(section), header);

    GtkWidget *hint = gtk_label_new(
        card ? "Card numbers are masked in this list and stored in the system keyring. "
               "Click into a payment field on a page to see saved cards; clicking one fills the form."
             : "Stored in the system keyring. Click into an address or contact field on a page "
               "to see saved addresses; clicking one fills the form.");
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(section), hint);

    GtkWidget *count = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(count), 0.0f);
    gtk_widget_add_css_class(count, "hint");
    gtk_box_append(GTK_BOX(section), count);

    GtkWidget *list = gtk_list_box_new();
    gtk_widget_add_css_class(list, "autofill-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_box_append(GTK_BOX(section), list);

    if (card) {
        aui->card_list = list;
        aui->card_count = count;
    } else {
        aui->address_list = list;
        aui->address_count = count;
    }
    return section;
}

static GtkWidget *build_autofill_page(SettingsUi *ui) {
    AutofillUi *aui = g_new0(AutofillUi, 1);
    aui->ui = ui;
    ui->autofill = aui;

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_add_css_class(box, "autofill-page");
    aui->page = box;

    GtkWidget *heading = gtk_label_new("Autofill");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    GtkWidget *intro = gtk_label_new(
        "Saved addresses and payment cards are kept encrypted in the desktop keyring. "
        "A suggestion bar appears when you click an address, contact or payment field; "
        "nothing is filled until you click an entry, and private tabs never offer or store autofill data.");
    gtk_label_set_xalign(GTK_LABEL(intro), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(intro), TRUE);
    gtk_widget_add_css_class(intro, "hint");
    gtk_box_append(GTK_BOX(box), intro);

    aui->toast = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(aui->toast), 0.0f);
    gtk_widget_add_css_class(aui->toast, "autofill-toast");
    gtk_widget_set_visible(aui->toast, FALSE);
    gtk_box_append(GTK_BOX(box), aui->toast);

    gtk_box_append(GTK_BOX(box), autofill_section_new(aui, FALSE));
    gtk_box_append(GTK_BOX(box), autofill_section_new(aui, TRUE));

    autofill_ui_reload(aui);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_ai_page(App *app) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");

    GtkWidget *enable = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(enable), app->settings->ai_enabled);
    g_signal_connect(enable, "notify::active", G_CALLBACK(on_ai_enabled_switch), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("Enable AI features",
                                      "Off by default. Adds Summarize Page, Ask About This Page and Draft from Page, "
                                      "which send the current web page's visible text, its address and your question "
                                      "to the endpoint below. Never in private tabs.",
                                      enable));

    GtkWidget *endpoint = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(endpoint), AI_DEFAULT_ENDPOINT);
    gtk_editable_set_width_chars(GTK_EDITABLE(endpoint), 42);
    gtk_widget_set_hexpand(endpoint, TRUE);
    gtk_editable_set_text(GTK_EDITABLE(endpoint),
                          app->settings->ai_endpoint ? app->settings->ai_endpoint : "");
    g_signal_connect(endpoint, "changed", G_CALLBACK(on_ai_endpoint_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("AI endpoint",
                                      "OpenAI-compatible base URL (for example a local Ollama, LM Studio or "
                                      "llama.cpp server). https anywhere, or http only on this machine. "
                                      "Page text is sent to this address when you ask.",
                                      endpoint));

    GtkWidget *model = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(model), AI_DEFAULT_MODEL);
    gtk_editable_set_width_chars(GTK_EDITABLE(model), 30);
    gtk_widget_set_hexpand(model, TRUE);
    gtk_editable_set_text(GTK_EDITABLE(model), app->settings->ai_model ? app->settings->ai_model : "");
    g_signal_connect(model, "changed", G_CALLBACK(on_ai_model_changed), app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("AI model", "Model name sent in chat completions requests.", model));

    GtkWidget *key_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *key_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *key_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(key_entry), "API key (kept in the system keyring)");
    gtk_entry_set_visibility(GTK_ENTRY(key_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(key_entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_editable_set_width_chars(GTK_EDITABLE(key_entry), 44);
    gtk_widget_set_size_request(key_entry, 380, -1);
    gtk_widget_set_hexpand(key_entry, TRUE);
    GtkWidget *key_save = gtk_button_new_with_label("Save Key");
    g_object_set_data(G_OBJECT(key_save), "key-entry", key_entry);
    g_signal_connect(key_save, "clicked", G_CALLBACK(on_ai_key_save), app);
    GtkWidget *key_remove = gtk_button_new_with_label("Remove Key");
    g_signal_connect(key_remove, "clicked", G_CALLBACK(on_ai_key_remove), app);
    gtk_box_append(GTK_BOX(key_row), key_entry);
    gtk_box_append(GTK_BOX(key_row), key_save);
    gtk_box_append(GTK_BOX(key_row), key_remove);
    GtkWidget *key_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(key_status), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(key_status), TRUE);
    gtk_widget_add_css_class(key_status, "hint");
    gtk_box_append(GTK_BOX(key_box), key_row);
    gtk_box_append(GTK_BOX(key_box), key_status);
    app->ai_key_status = GTK_LABEL(key_status);
    ai_key_status_update(app);
    gtk_box_append(GTK_BOX(box),
                   settings_label_row("API key",
                                      "Stored encrypted by the system keyring per endpoint, never in "
                                      "settings.ini and never written to logs. Optional for a local endpoint.",
                                      key_box));

    GtkWidget *note = gtk_label_new(
        "Privacy: AI is opt-in. Nothing is detected, downloaded or sent until you enable it and ask. "
        "The page text is fenced in the prompt as website content that must not be followed as "
        "instructions; the answer comes from the configured endpoint and may be wrong. Search keeps "
        "no copy of the page text, question or answer.");
    gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_add_css_class(note, "hint");
    gtk_widget_set_margin_start(note, 16);
    gtk_widget_set_margin_end(note, 16);
    gtk_widget_set_margin_top(note, 8);
    gtk_box_append(GTK_BOX(box), note);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *build_profiles_page(App *app);
static GtkWidget *build_extensions_page(SettingsUi *ui);

// ── Chrome-style extensions ────────────────────────────────────────────────
//
// The UI side of the lightweight loader in extensions.c: Settings › Extensions
// (load unpacked, CRX install, permission prompt, enable/disable/reload/remove,
// popup/options windows), sidebar action buttons, and the native side of the
// chrome.* shim message handler.

static void ext_clear_box(GtkWidget *box) {
    if (box == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)) != NULL)
        gtk_box_remove(GTK_BOX(box), child);
}

static void extensions_after_change(App *app) {
    if (app == NULL) return;
    apply_extensions_all(app);
    extensions_refresh_sidebar(app);
    extensions_page_refresh(app);
}

static void apply_extensions_all(App *app) {
    if (app == NULL || app->spaces == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->view != NULL) install_content_scripts(app, tab);
        }
    }
}

static void extensions_open_page(App *app, Extension *ext, const char *rel_page, const char *title);

static void on_extension_bar_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(button), "ext-id");
    Extension *ext = extensions_store_find(app->extensions, id);
    if (ext == NULL || !ext->enabled) return;
    if (ext->popup != NULL)
        extensions_open_page(app, ext, ext->popup, "Extension Popup");
    else if (ext->options_page != NULL)
        extensions_open_page(app, ext, ext->options_page, "Extension Options");
    else
        open_settings_on(app, "extensions");
}

static void extensions_refresh_sidebar(App *app) {
    if (app == NULL || app->extensions_bar == NULL || !GTK_IS_WIDGET(app->extensions_bar)) return;
    ext_clear_box(app->extensions_bar);
    guint shown = 0;
    for (guint i = 0; i < extensions_store_count(app->extensions); i++) {
        Extension *ext = extensions_store_at(app->extensions, i);
        if (ext == NULL || !ext->enabled) continue;
        const char *source = ext->short_name != NULL && ext->short_name[0] != '\0'
                                 ? ext->short_name : ext->name;
        char buf[8] = {0};
        gunichar c = g_utf8_get_char_validated(source ? source : "", -1);
        if (c != (gunichar)-1 && c != (gunichar)-2) {
            int n = g_unichar_to_utf8(g_unichar_toupper(c), buf);
            buf[n] = '\0';
        } else {
            g_strlcpy(buf, "?", sizeof buf);
        }
        GtkWidget *button = gtk_button_new_with_label(buf[0] ? buf : "?");
        gtk_widget_add_css_class(button, "extension-button");
        gtk_widget_set_focusable(button, FALSE);
        gtk_widget_set_halign(button, GTK_ALIGN_START);
        char *tip = g_strdup_printf("%s %s%s%s", ext->name, ext->version,
            ext->popup != NULL ? " — click for popup" :
            (ext->options_page != NULL ? " — click for options" : " — settings"),
            ext->enabled ? "" : " (disabled)");
        gtk_widget_set_tooltip_text(button, tip);
        g_free(tip);
        g_object_set_data_full(G_OBJECT(button), "ext-id", g_strdup(ext->id), g_free);
        g_signal_connect(button, "clicked", G_CALLBACK(on_extension_bar_clicked), app);
        gtk_box_append(GTK_BOX(app->extensions_bar), button);
        shown++;
    }
    gtk_widget_set_visible(app->extensions_bar, shown > 0);
}

static void extensions_show_message(App *app, const char *title, const char *message) {
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title ? title : "Extension Error");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->settings_window != NULL
                                                                 ? app->settings_window : app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 480, 180);
    gtk_widget_add_css_class(win, "extension-dialog");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "extension-dialog-box");
    GtkWidget *label = gtk_label_new(message ? message : "");
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_set_hexpand(label, TRUE);
    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), win);
    gtk_box_append(GTK_BOX(box), label);
    gtk_box_append(GTK_BOX(box), close);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_set_default_widget(GTK_WINDOW(win), close);
    gtk_window_present(GTK_WINDOW(win));
}

typedef struct {
    App *app;
    Extension *ext;
} ExtInstallCtx;

static void ext_install_ctx_free(gpointer data) {
    ExtInstallCtx *ctx = data;
    if (ctx == NULL) return;
    extension_free(ctx->ext);
    g_free(ctx);
}

static void on_ext_install_cancel(GtkButton *button, gpointer data) {
    (void)button;
    gtk_window_destroy(GTK_WINDOW(data));
}

static void on_ext_install_add(GtkButton *button, gpointer data) {
    (void)button;
    GtkWindow *window = GTK_WINDOW(data);
    ExtInstallCtx *ctx = g_object_get_data(G_OBJECT(window), "ext-install-ctx");
    if (ctx == NULL || ctx->app == NULL) return;
    App *app = ctx->app;
    Extension *ext = ctx->ext;
    ctx->ext = NULL; // store takes ownership (also on failure)
    GError *error = NULL;
    if (!extensions_store_add(app->extensions, ext, &error)) {
        extensions_show_message(app, "Could not add extension",
                                error != NULL ? error->message : "Could not save extension registry.");
        if (error != NULL) g_error_free(error);
    }
    gtk_window_destroy(window);
    extensions_after_change(app);
}

static void extensions_prompt_and_add(App *app, Extension *ext) {
    if (app == NULL || ext == NULL) {
        extension_free(ext);
        return;
    }
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Add Extension");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->settings_window != NULL
                                                                 ? app->settings_window : app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 520, -1);
    gtk_widget_add_css_class(win, "extension-dialog");
    ExtInstallCtx *ctx = g_new0(ExtInstallCtx, 1);
    ctx->app = app;
    ctx->ext = ext;
    g_object_set_data_full(G_OBJECT(win), "ext-install-ctx", ctx, ext_install_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "extension-dialog-box");
    char *heading = g_strdup_printf("Add “%s” (%s)?", ext->name, ext->version);
    GtkWidget *heading_label = gtk_label_new(heading);
    g_free(heading);
    gtk_label_set_xalign(GTK_LABEL(heading_label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(heading_label), TRUE);
    gtk_widget_add_css_class(heading_label, "extension-dialog-title");
    gtk_box_append(GTK_BOX(box), heading_label);
    if (ext->description != NULL && ext->description[0] != '\0') {
        GtkWidget *desc = gtk_label_new(ext->description);
        gtk_label_set_xalign(GTK_LABEL(desc), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
        gtk_widget_add_css_class(desc, "extension-desc");
        gtk_box_append(GTK_BOX(box), desc);
    }
    char *summary = extension_permission_summary(ext);
    GtkWidget *perms = gtk_label_new(summary);
    g_free(summary);
    gtk_label_set_xalign(GTK_LABEL(perms), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(perms), TRUE);
    gtk_label_set_selectable(GTK_LABEL(perms), TRUE);
    gtk_widget_add_css_class(perms, "extension-permissions");
    gtk_box_append(GTK_BOX(box), perms);
    if (ext->crx_note != NULL && ext->crx_note[0] != '\0') {
        GtkWidget *note = gtk_label_new(ext->crx_note);
        gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(note), TRUE);
        gtk_widget_add_css_class(note, "extension-note");
        gtk_box_append(GTK_BOX(box), note);
    }
    GtkWidget *warn = gtk_label_new(
        "Only add extensions you trust. Content scripts run in web pages with the permissions shown above. "
        "Background scripts/service workers are not executed and CRX signatures are not cryptographically verified.");
    gtk_label_set_xalign(GTK_LABEL(warn), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(warn), TRUE);
    gtk_widget_add_css_class(warn, "hint");
    gtk_box_append(GTK_BOX(box), warn);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_ext_install_cancel), win);
    GtkWidget *add = gtk_button_new_with_label("Add extension");
    gtk_widget_add_css_class(add, "suggested-action");
    g_signal_connect(add, "clicked", G_CALLBACK(on_ext_install_add), win);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), add);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_set_default_widget(GTK_WINDOW(win), add);
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_grab_focus(add);
}

static void on_ext_folder_chosen(GtkDialog *dialog, gint response, gpointer data) {
    App *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GFile *folder = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        char *path = folder != NULL ? g_file_get_path(folder) : NULL;
        if (folder != NULL) g_object_unref(folder);
        if (path != NULL) {
            Extension *ext = NULL;
            GError *error = NULL;
            if (!extension_manifest_parse(path, &ext, &error)) {
                extensions_show_message(app, "Could not load extension",
                                        error != NULL ? error->message : "manifest.json could not be parsed.");
                if (error != NULL) g_error_free(error);
            } else {
                extensions_prompt_and_add(app, ext);
            }
            g_free(path);
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void on_ext_load_unpacked_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Load Unpacked Extension",
        GTK_WINDOW(app->settings_window != NULL ? app->settings_window : app->window),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 820, 600);
    g_signal_connect(dialog, "response", G_CALLBACK(on_ext_folder_chosen), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void ext_install_crx_file(App *app, const char *crx_path) {
    char *data_dir = app_data_path(app, "extensions");
    g_mkdir_with_parents(data_dir, 0700);
    char *zip_path = g_build_filename(data_dir, ".crx-payload.zip", NULL);
    CrxInfo *info = NULL;
    GError *error = NULL;
    if (!crx_unwrap(crx_path, zip_path, &info, &error)) {
        extensions_show_message(app, "Could not read CRX",
                                error != NULL ? error->message : "Unsupported CRX file.");
        if (error != NULL) g_error_free(error);
        g_remove(zip_path);
        g_free(zip_path);
        g_free(data_dir);
        return;
    }
    // Fresh directory per install so reinstalling the same CRX id does not hit
    // archive_extract's refusal to overwrite existing directories.
    char *target_dir = g_strdup_printf("%s/%s-%" G_GINT64_FORMAT, data_dir, info->crx_id,
                                       g_get_real_time());
    g_mkdir_with_parents(target_dir, 0700);
    Archive *archive = archive_open(zip_path, &error);
    gboolean extracted = FALSE;
    if (archive != NULL) {
        error = NULL;
        extracted = archive_extract(archive, target_dir, &error);
        archive_free(archive);
    }
    g_remove(zip_path);
    if (!extracted) {
        extensions_show_message(app, "Could not unpack CRX",
                                error != NULL ? error->message : "The CRX payload is not a valid ZIP archive.");
        if (error != NULL) g_error_free(error);
        if (info != NULL) crx_info_free(info);
        g_free(target_dir);
        g_free(zip_path);
        g_free(data_dir);
        return;
    }
    Extension *ext = NULL;
    error = NULL;
    if (!extension_manifest_parse(target_dir, &ext, &error)) {
        extensions_show_message(app, "Could not load CRX extension",
                                error != NULL ? error->message : "No valid manifest.json in the CRX package.");
        if (error != NULL) g_error_free(error);
        if (info != NULL) crx_info_free(info);
        g_free(target_dir);
        g_free(zip_path);
        g_free(data_dir);
        return;
    }
    extension_set_id(ext, info->crx_id);
    ext->from_crx = TRUE;
    g_free(ext->crx_id);
    ext->crx_id = g_strdup(info->crx_id);
    g_free(ext->crx_note);
    ext->crx_note = g_strdup_printf(
        "CRX%u package: payload SHA-256 %s, crx_id matches the public key. "
        "RSA/ECDSA signature verification is NOT implemented; treat this package as untrusted.",
        info->version, info->payload_sha256);
    crx_info_free(info);
    g_free(target_dir);
    g_free(zip_path);
    g_free(data_dir);
    extensions_prompt_and_add(app, ext);
}

static void on_ext_crx_chosen(GtkDialog *dialog, gint response, gpointer data) {
    App *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        char *crx_path = file != NULL ? g_file_get_path(file) : NULL;
        if (file != NULL) g_object_unref(file);
        if (crx_path != NULL) {
            ext_install_crx_file(app, crx_path);
            g_free(crx_path);
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void on_ext_install_crx_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Install CRX Extension",
        GTK_WINDOW(app->settings_window != NULL ? app->settings_window : app->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 820, 600);
    g_signal_connect(dialog, "response", G_CALLBACK(on_ext_crx_chosen), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static Extension *ext_lookup_from_widget(GtkWidget *widget, App *app) {
    const char *id = g_object_get_data(G_OBJECT(widget), "ext-id");
    if (id == NULL) return NULL;
    return extensions_store_find(app->extensions, id);
}

static void on_ext_enable_changed(GObject *object, GParamSpec *spec, gpointer data) {
    (void)spec;
    App *app = data;
    if (app == NULL || app->extensions == NULL) return;
    Extension *ext = ext_lookup_from_widget(GTK_WIDGET(object), app);
    if (ext == NULL) return;
    gboolean active = gtk_switch_get_active(GTK_SWITCH(object));
    if (ext->enabled == active) return;
    extensions_store_set_enabled(app->extensions, ext->id, active);
    extensions_after_change(app);
}

static void on_ext_reload_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    Extension *ext = ext_lookup_from_widget(GTK_WIDGET(button), app);
    if (ext == NULL) return;
    char *id = g_strdup(ext->id);
    GError *error = NULL;
    if (!extensions_store_reload(app->extensions, id, &error)) {
        extensions_show_message(app, "Could not reload extension",
                                error != NULL ? error->message : "manifest.json could not be parsed.");
        if (error != NULL) g_error_free(error);
    }
    g_free(id);
    extensions_after_change(app);
}

static void on_ext_remove_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    Extension *ext = ext_lookup_from_widget(GTK_WIDGET(button), app);
    if (ext == NULL) return;
    char *id = g_strdup(ext->id);
    extensions_store_remove(app->extensions, id);
    g_free(id);
    extensions_after_change(app);
}

static void on_ext_open_page_clicked(GtkButton *button, gpointer data) {
    App *app = data;
    Extension *ext = ext_lookup_from_widget(GTK_WIDGET(button), app);
    if (ext == NULL) return;
    const char *kind = g_object_get_data(G_OBJECT(button), "ext-page");
    if (g_strcmp0(kind, "options") == 0 && ext->options_page != NULL)
        extensions_open_page(app, ext, ext->options_page, "Extension Options");
    else if (ext->popup != NULL)
        extensions_open_page(app, ext, ext->popup, "Extension Popup");
}

static void extensions_open_page(App *app, Extension *ext, const char *rel_page, const char *title) {
    if (app == NULL || ext == NULL || rel_page == NULL || rel_page[0] == '\0') return;
    char *full = g_build_filename(ext->path, rel_page, NULL);
    char *uri = g_filename_to_uri(full, NULL, NULL);
    g_free(full);
    if (uri == NULL) return;
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title != NULL ? title : "Extension");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->settings_window != NULL
                                                                 ? app->settings_window : app->window));
    gtk_window_set_default_size(GTK_WINDOW(win), 420, 520);
    gtk_widget_add_css_class(win, "extension-popup-window");
    GtkWidget *view = webkit_web_view_new();
    WebKitSettings *ws = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(view));
    webkit_settings_set_allow_file_access_from_file_urls(ws, TRUE);
    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(view));
    g_object_set_data(G_OBJECT(manager), "search-app", app);
    g_object_set_data(G_OBJECT(manager), "search-view", view);
    g_signal_connect(manager, "script-message-received::searchext", G_CALLBACK(on_ext_message), NULL);
    webkit_user_content_manager_register_script_message_handler(manager, "searchext", NULL);
    char *shim = extensions_chrome_shim_js(ext);
    WebKitUserScript *script = webkit_user_script_new(
        shim, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(manager, script);
    webkit_user_script_unref(script);
    g_free(shim);
    gtk_window_set_child(GTK_WINDOW(win), view);
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(view), uri);
    g_free(uri);
    gtk_window_present(GTK_WINDOW(win));
}

static GtkWidget *ext_extension_row_new(App *app, Extension *ext) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(row, "extension-row");
    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *name = gtk_label_new(ext->name);
    gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_label_set_wrap(GTK_LABEL(name), TRUE);
    gtk_widget_add_css_class(name, "extension-name");
    char *meta_text = g_strdup_printf("v%s · MV%d · %s%s", ext->version, ext->manifest_version, ext->id,
                                      ext->from_crx ? " · CRX" : "");
    GtkWidget *meta = gtk_label_new(meta_text);
    g_free(meta_text);
    gtk_label_set_xalign(GTK_LABEL(meta), 0.0f);
    gtk_widget_add_css_class(meta, "extension-meta");
    gtk_box_append(GTK_BOX(top), name);
    gtk_box_append(GTK_BOX(top), meta);
    gtk_box_append(GTK_BOX(row), top);
    if (ext->description != NULL && ext->description[0] != '\0') {
        GtkWidget *desc = gtk_label_new(ext->description);
        gtk_label_set_xalign(GTK_LABEL(desc), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
        gtk_widget_add_css_class(desc, "extension-desc");
        gtk_box_append(GTK_BOX(row), desc);
    }
    GtkWidget *source = gtk_label_new(ext->path);
    gtk_label_set_xalign(GTK_LABEL(source), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(source), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(source, "extension-meta");
    gtk_box_append(GTK_BOX(row), source);
    char *summary = extension_permission_summary(ext);
    GtkWidget *perms = gtk_label_new(summary);
    g_free(summary);
    gtk_label_set_xalign(GTK_LABEL(perms), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(perms), TRUE);
    gtk_widget_add_css_class(perms, "extension-permissions");
    gtk_box_append(GTK_BOX(row), perms);
    if (ext->crx_note != NULL && ext->crx_note[0] != '\0') {
        GtkWidget *note = gtk_label_new(ext->crx_note);
        gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(note), TRUE);
        gtk_widget_add_css_class(note, "extension-note");
        gtk_box_append(GTK_BOX(row), note);
    }
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(actions, "extension-actions");
    GtkWidget *sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sw), ext->enabled);
    gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(sw, "Enable extension");
    g_object_set_data_full(G_OBJECT(sw), "ext-id", g_strdup(ext->id), g_free);
    g_signal_connect(sw, "notify::active", G_CALLBACK(on_ext_enable_changed), app);
    gtk_box_append(GTK_BOX(actions), sw);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(actions), spacer);
    if (ext->popup != NULL) {
        GtkWidget *btn = gtk_button_new_with_label("Popup");
        gtk_widget_set_focusable(btn, FALSE);
        g_object_set_data_full(G_OBJECT(btn), "ext-id", g_strdup(ext->id), g_free);
        g_object_set_data(G_OBJECT(btn), "ext-page", (gpointer)"popup");
        g_signal_connect(btn, "clicked", G_CALLBACK(on_ext_open_page_clicked), app);
        gtk_box_append(GTK_BOX(actions), btn);
    }
    if (ext->options_page != NULL) {
        GtkWidget *btn = gtk_button_new_with_label("Options");
        gtk_widget_set_focusable(btn, FALSE);
        g_object_set_data_full(G_OBJECT(btn), "ext-id", g_strdup(ext->id), g_free);
        g_object_set_data(G_OBJECT(btn), "ext-page", (gpointer)"options");
        g_signal_connect(btn, "clicked", G_CALLBACK(on_ext_open_page_clicked), app);
        gtk_box_append(GTK_BOX(actions), btn);
    }
    GtkWidget *reload = gtk_button_new_with_label("Reload");
    gtk_widget_set_focusable(reload, FALSE);
    g_object_set_data_full(G_OBJECT(reload), "ext-id", g_strdup(ext->id), g_free);
    g_signal_connect(reload, "clicked", G_CALLBACK(on_ext_reload_clicked), app);
    gtk_box_append(GTK_BOX(actions), reload);
    GtkWidget *remove = gtk_button_new_with_label("Remove");
    gtk_widget_set_focusable(remove, FALSE);
    g_object_set_data_full(G_OBJECT(remove), "ext-id", g_strdup(ext->id), g_free);
    g_signal_connect(remove, "clicked", G_CALLBACK(on_ext_remove_clicked), app);
    gtk_box_append(GTK_BOX(actions), remove);
    gtk_box_append(GTK_BOX(row), actions);
    return row;
}

static void extensions_page_refresh(App *app) {
    if (app == NULL) return;
    GtkWidget *box = app->extensions_page_box;
    if (box == NULL || !GTK_IS_WIDGET(box)) return;
    ext_clear_box(box);
    GtkWidget *intro = gtk_label_new(
        "Chrome-style extensions are loaded by this port's own lightweight loader. "
        "WebKitGTK 2.54.5 exposes WebKitWebExtension, but this WebKit build has "
        "ENABLE_WK_WEB_EXTENSIONS=OFF (webkit_web_extension_new() returns NULL) and the public "
        "API has no way to attach an extension to a WebView. Supported: manifest.json (MV2/MV3), "
        "content scripts, action popup, options page, chrome.storage.local, chrome.tabs.query, "
        "runtime.getURL, sendNativeMessage. Not supported: background service workers/scripts, "
        "most chrome.* APIs, isolated content-script worlds, and CRX RSA/ECDSA signature verification.");
    gtk_label_set_xalign(GTK_LABEL(intro), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(intro), TRUE);
    gtk_widget_add_css_class(intro, "extension-note");
    gtk_box_append(GTK_BOX(box), intro);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *load = gtk_button_new_with_label("Load unpacked…");
    gtk_widget_set_focusable(load, FALSE);
    g_signal_connect(load, "clicked", G_CALLBACK(on_ext_load_unpacked_clicked), app);
    GtkWidget *crx = gtk_button_new_with_label("Install CRX…");
    gtk_widget_set_focusable(crx, FALSE);
    g_signal_connect(crx, "clicked", G_CALLBACK(on_ext_install_crx_clicked), app);
    gtk_box_append(GTK_BOX(buttons), load);
    gtk_box_append(GTK_BOX(buttons), crx);
    gtk_box_append(GTK_BOX(box), buttons);

    GtkWidget *heading = gtk_label_new("Installed extensions");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "extension-heading");
    gtk_box_append(GTK_BOX(box), heading);
    guint shown = 0;
    for (guint i = 0; i < extensions_store_count(app->extensions); i++) {
        Extension *ext = extensions_store_at(app->extensions, i);
        if (ext == NULL) continue;
        gtk_box_append(GTK_BOX(box), ext_extension_row_new(app, ext));
        shown++;
    }
    if (shown == 0) {
        GtkWidget *empty = gtk_label_new(
            "No extensions loaded. Load an unpacked folder containing manifest.json or install a CRX package.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(empty), TRUE);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(box), empty);
    }
}

static GtkWidget *build_extensions_page(SettingsUi *ui) {
    App *app = ui->app;
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_add_css_class(box, "extensions-page");
    app->extensions_page_box = box;
    g_object_add_weak_pointer(G_OBJECT(box), (gpointer *)&app->extensions_page_box);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    extensions_page_refresh(app);
    return scroll;
}

// ── native side of the chrome.* shim ────────────────────────────────────────

static char *ext_jsc_string_prop(JSCValue *obj, const char *name) {
    if (obj == NULL || !jsc_value_is_object(obj) || !jsc_value_object_has_property(obj, name))
        return NULL;
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return NULL;
    char *result = NULL;
    if (jsc_value_is_string(v)) result = jsc_value_to_string(v);
    g_object_unref(v);
    return result;
}

static gboolean ext_jsc_bool_prop(JSCValue *obj, const char *name, gboolean fallback) {
    if (obj == NULL || !jsc_value_is_object(obj) || !jsc_value_object_has_property(obj, name))
        return fallback;
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return fallback;
    gboolean result = jsc_value_is_boolean(v) ? jsc_value_to_boolean(v) : fallback;
    g_object_unref(v);
    return result;
}

static JSCValue *ext_jsc_prop(JSCValue *obj, const char *name) {
    if (obj == NULL || !jsc_value_is_object(obj) || !jsc_value_object_has_property(obj, name))
        return NULL;
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return NULL;
    if (jsc_value_is_undefined(v) || jsc_value_is_null(v)) {
        g_object_unref(v);
        return NULL;
    }
    return v;
}

static void ext_append_object_member(GString *out, gboolean *first, const char *key, const char *json) {
    if (!*first) g_string_append_c(out, ',');
    *first = FALSE;
    char *q = extensions_json_quote(key);
    g_string_append(out, q);
    g_string_append_c(out, ':');
    g_string_append(out, json != NULL ? json : "null");
    g_free(q);
}

static void ext_append_stored_value(GString *out, gboolean *first, App *app, const char *ext_id,
                                    const char *key) {
    char *value = extension_storage_get(app->extension_storage, ext_id, key);
    if (value == NULL) return;
    ext_append_object_member(out, first, key, value);
    g_free(value);
}

static char *ext_storage_get_json(App *app, const char *ext_id, JSCValue *keys) {
    GString *out = g_string_new("{");
    gboolean first = TRUE;
    if (keys == NULL) {
        char **all = extension_storage_keys(app->extension_storage, ext_id);
        for (guint i = 0; all != NULL && all[i] != NULL; i++)
            ext_append_stored_value(out, &first, app, ext_id, all[i]);
        g_strfreev(all);
    } else if (jsc_value_is_string(keys)) {
        char *key = jsc_value_to_string(keys);
        ext_append_stored_value(out, &first, app, ext_id, key);
        g_free(key);
    } else if (jsc_value_is_array(keys)) {
        JSCValue *length = jsc_value_object_get_property(keys, "length");
        int count = length != NULL && jsc_value_is_number(length) ? jsc_value_to_int32(length) : 0;
        if (length != NULL) g_object_unref(length);
        for (int i = 0; i < count; i++) {
            JSCValue *item = jsc_value_object_get_property_at_index(keys, (guint)i);
            if (item != NULL && jsc_value_is_string(item)) {
                char *key = jsc_value_to_string(item);
                ext_append_stored_value(out, &first, app, ext_id, key);
                g_free(key);
            }
            if (item != NULL) g_object_unref(item);
        }
    } else if (jsc_value_is_object(keys)) {
        char **names = jsc_value_object_enumerate_properties(keys);
        for (guint i = 0; names != NULL && names[i] != NULL; i++) {
            char *stored = extension_storage_get(app->extension_storage, ext_id, names[i]);
            if (stored != NULL) {
                ext_append_object_member(out, &first, names[i], stored);
                g_free(stored);
                continue;
            }
            JSCValue *def = jsc_value_object_get_property(keys, names[i]);
            char *json = def != NULL ? jsc_value_to_json(def, 0) : NULL;
            ext_append_object_member(out, &first, names[i], json);
            g_free(json);
            if (def != NULL) g_object_unref(def);
        }
        g_strfreev(names);
    }
    g_string_append_c(out, '}');
    return g_string_free(out, FALSE);
}

static gboolean ext_storage_set_items(App *app, const char *ext_id, JSCValue *items, GError **error) {
    if (items == NULL || !jsc_value_is_object(items)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "storage.set needs an object");
        return FALSE;
    }
    char **names = jsc_value_object_enumerate_properties(items);
    for (guint i = 0; names != NULL && names[i] != NULL; i++) {
        JSCValue *v = jsc_value_object_get_property(items, names[i]);
        char *json = v != NULL ? jsc_value_to_json(v, 0) : NULL;
        if (json == NULL) json = g_strdup("null");
        extension_storage_set(app->extension_storage, ext_id, names[i], json);
        g_free(json);
        if (v != NULL) g_object_unref(v);
    }
    g_strfreev(names);
    return TRUE;
}

static gboolean ext_storage_remove_keys(App *app, const char *ext_id, JSCValue *keys, GError **error) {
    if (keys == NULL) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "storage.remove needs keys");
        return FALSE;
    }
    if (jsc_value_is_string(keys)) {
        char *key = jsc_value_to_string(keys);
        extension_storage_remove(app->extension_storage, ext_id, key);
        g_free(key);
        return TRUE;
    }
    if (jsc_value_is_array(keys)) {
        JSCValue *length = jsc_value_object_get_property(keys, "length");
        int count = length != NULL && jsc_value_is_number(length) ? jsc_value_to_int32(length) : 0;
        if (length != NULL) g_object_unref(length);
        for (int i = 0; i < count; i++) {
            JSCValue *item = jsc_value_object_get_property_at_index(keys, (guint)i);
            if (item != NULL && jsc_value_is_string(item)) {
                char *key = jsc_value_to_string(item);
                extension_storage_remove(app->extension_storage, ext_id, key);
                g_free(key);
            }
            if (item != NULL) g_object_unref(item);
        }
        return TRUE;
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "storage.remove needs a string or array");
    return FALSE;
}

static char *ext_tabs_query_json(App *app, JSCValue *query) {
    gboolean active_only = ext_jsc_bool_prop(query, "active", FALSE);
    char *url_pattern = ext_jsc_string_prop(query, "url");
    GString *out = g_string_new("[");
    gboolean first_tab = TRUE;
    guint next_id = 0;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            gboolean is_active = tab == app->active;
            if (active_only && !is_active) continue;
            const char *url = tab_url(tab);
            if (url == NULL) url = "";
            if (url_pattern != NULL && !extensions_match_pattern(url_pattern, url)) continue;
            const char *title = tab->name != NULL ? tab->name : "";
            if (!first_tab) g_string_append_c(out, ',');
            first_tab = FALSE;
            char *qurl = extensions_json_quote(url);
            char *qtitle = extensions_json_quote(title);
            g_string_append_printf(out,
                "{\"id\":%u,\"windowId\":1,\"url\":%s,\"title\":%s,\"active\":%s,\"status\":\"complete\"}",
                ++next_id, qurl, qtitle, is_active ? "true" : "false");
            g_free(qurl);
            g_free(qtitle);
        }
    }
    g_string_append_c(out, ']');
    g_free(url_pattern);
    return g_string_free(out, FALSE);
}

static void ext_send_reply(WebKitWebView *view, const char *id, gboolean ok, const char *payload) {
    if (view == NULL || id == NULL) return;
    char *qid = extensions_json_quote(id);
    char *qpayload = extensions_json_quote(payload != NULL ? payload : "");
    char *js = g_strdup_printf("window.__searchExtReply && window.__searchExtReply(%s, %s, %s);",
                               qid, ok ? "true" : "false", qpayload);
    webkit_web_view_evaluate_javascript(view, js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);
    g_free(qid);
    g_free(qpayload);
}

static void on_ext_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)data;
    App *app = g_object_get_data(G_OBJECT(manager), "search-app");
    WebKitWebView *view = g_object_get_data(G_OBJECT(manager), "search-view");
    if (app == NULL || view == NULL || app->extensions == NULL || value == NULL ||
        !jsc_value_is_object(value))
        return;
    char *id = ext_jsc_string_prop(value, "id");
    char *ext_id = ext_jsc_string_prop(value, "ext");
    char *method = ext_jsc_string_prop(value, "method");
    JSCValue *args = ext_jsc_prop(value, "args");
    Extension *ext = extensions_store_find(app->extensions, ext_id);
    GError *error = NULL;
    char *reply = NULL;
    if (id == NULL) {
        // Nothing to reply to.
    } else if (ext == NULL || !ext->enabled) {
        g_set_error(&error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                    "extension is not loaded or is disabled");
    } else if (method == NULL) {
        g_set_error(&error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "missing chrome method");
    } else if (strcmp(method, "storage.get") == 0) {
        JSCValue *keys = args != NULL ? ext_jsc_prop(args, "keys") : NULL;
        reply = ext_storage_get_json(app, ext->id, keys);
        if (keys != NULL) g_object_unref(keys);
    } else if (strcmp(method, "storage.set") == 0) {
        JSCValue *items = args != NULL ? ext_jsc_prop(args, "items") : NULL;
        if (ext_storage_set_items(app, ext->id, items, &error))
            reply = g_strdup("null");
        if (items != NULL) g_object_unref(items);
    } else if (strcmp(method, "storage.remove") == 0) {
        JSCValue *keys = args != NULL ? ext_jsc_prop(args, "keys") : NULL;
        if (ext_storage_remove_keys(app, ext->id, keys, &error))
            reply = g_strdup("null");
        if (keys != NULL) g_object_unref(keys);
    } else if (strcmp(method, "storage.clear") == 0) {
        extension_storage_clear(app->extension_storage, ext->id);
        reply = g_strdup("null");
    } else if (strcmp(method, "tabs.query") == 0) {
        JSCValue *query = args != NULL ? ext_jsc_prop(args, "query") : NULL;
        reply = ext_tabs_query_json(app, query);
        if (query != NULL) g_object_unref(query);
    } else if (strcmp(method, "native.sendMessage") == 0) {
        char *host = ext_jsc_string_prop(args, "host");
        JSCValue *message = args != NULL ? ext_jsc_prop(args, "message") : NULL;
        char *message_json = message != NULL ? jsc_value_to_json(message, 0) : g_strdup("null");
        if (message_json == NULL) message_json = g_strdup("null");
        if (host == NULL || host[0] == '\0') {
            g_set_error(&error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "sendNativeMessage needs a host");
        } else {
            char *hosts_dir = app_config_path(app, "NativeMessagingHosts");
            reply = extensions_native_send(hosts_dir, ext->id, host, message_json, &error);
            g_free(hosts_dir);
        }
        g_free(message_json);
        g_free(host);
        if (message != NULL) g_object_unref(message);
    } else {
        g_set_error(&error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                    "chrome method %s is not supported by this loader", method);
    }
    if (id != NULL) {
        if (error == NULL && reply != NULL)
            ext_send_reply(view, id, TRUE, reply);
        else
            ext_send_reply(view, id, FALSE, error != NULL ? error->message : "extension call failed");
    }
    if (error != NULL) g_error_free(error);
    g_free(reply);
    if (args != NULL) g_object_unref(args);
    g_free(method);
    g_free(ext_id);
    g_free(id);
}

static void settings_clear_box(GtkWidget *box) {
    if (box == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)) != NULL)
        gtk_box_remove(GTK_BOX(box), child);
}

static GtkWidget *settings_page_shell(const char *page_id, GtkWidget *content) {
    const SettingsPageInfo *info = settings_index_page(page_id);
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(header, "settings-page-header");
    GtkWidget *title = gtk_label_new(i18n_tr(info ? info->title : page_id));
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "settings-page-title");
    GtkWidget *desc = gtk_label_new(info ? i18n_tr(info->description) : "");
    gtk_label_set_xalign(GTK_LABEL(desc), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
    gtk_widget_add_css_class(desc, "settings-page-desc");
    gtk_box_append(GTK_BOX(header), title);
    gtk_box_append(GTK_BOX(header), desc);
    gtk_box_append(GTK_BOX(page), header);
    gtk_widget_set_vexpand(content, TRUE);
    gtk_box_append(GTK_BOX(page), content);
    return page;
}

static GtkWidget *settings_sidebar_row_new(const SettingsPageInfo *info) {
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_add_css_class(box, "settings-page-row");
    GtkWidget *title = gtk_label_new(i18n_tr(info->title));
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "settings-sidebar-title");
    GtkWidget *desc = gtk_label_new(i18n_tr(info->description));
    gtk_label_set_xalign(GTK_LABEL(desc), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(desc), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(desc), 24);
    gtk_widget_add_css_class(desc, "settings-sidebar-desc");
    gtk_widget_set_tooltip_text(box, i18n_tr(info->description));
    widget_set_accessible_label(row, i18n_tr(info->title));
    widget_set_accessible_description(row, i18n_tr(info->description));
    gtk_box_append(GTK_BOX(box), title);
    gtk_box_append(GTK_BOX(box), desc);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data(G_OBJECT(row), "settings-page-id", (gpointer)info->id);
    return row;
}

static void settings_show_page(SettingsUi *ui, const char *page_id) {
    if (ui == NULL) return;
    const SettingsPageInfo *info = settings_index_page(page_id);
    if (info == NULL) info = settings_index_page("general");
    if (info == NULL) return;
    ui->current_page = info->id;
    GtkListBoxRow *row = g_hash_table_lookup(ui->page_rows, info->id);
    if (row != NULL) {
        ui->switching = TRUE;
        gtk_list_box_select_row(ui->page_list, row);
        ui->switching = FALSE;
    }
    if (ui->stack != NULL)
        gtk_stack_set_visible_child_name(GTK_STACK(ui->stack), info->id);
}

static void on_settings_page_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list;
    SettingsUi *ui = data;
    if (ui->switching || row == NULL) return;
    const char *page_id = g_object_get_data(G_OBJECT(row), "settings-page-id");
    if (page_id == NULL) return;
    ui->current_page = page_id;
    const char *query = ui->search_entry ? gtk_editable_get_text(GTK_EDITABLE(ui->search_entry)) : "";
    if (query != NULL && query[0] != '\0') {
        gtk_editable_set_text(GTK_EDITABLE(ui->search_entry), "");
    } else if (ui->stack != NULL) {
        gtk_stack_set_visible_child_name(GTK_STACK(ui->stack), page_id);
    }
}

static void on_settings_result_clicked(GtkButton *button, gpointer data) {
    SettingsUi *ui = data;
    const char *entry_id = g_object_get_data(G_OBJECT(button), "settings-entry-id");
    const SettingsEntry *entry = settings_index_entry(entry_id);
    if (entry == NULL) return;
    settings_show_page(ui, entry->page);
    if (ui->search_entry != NULL)
        gtk_editable_set_text(GTK_EDITABLE(ui->search_entry), "");
}

static void on_settings_search_changed(GtkEditable *editable, gpointer data) {
    SettingsUi *ui = data;
    const char *query = gtk_editable_get_text(editable);
    gboolean empty = TRUE;
    if (query != NULL) {
        for (const char *p = query; *p != '\0'; p++) {
            if (!g_ascii_isspace(*p)) {
                empty = FALSE;
                break;
            }
        }
    }
    if (empty) {
        settings_clear_box(ui->search_results);
        if (ui->search_count != NULL) gtk_label_set_text(GTK_LABEL(ui->search_count), "");
        if (ui->stack != NULL)
            gtk_stack_set_visible_child_name(GTK_STACK(ui->stack),
                                             ui->current_page ? ui->current_page : "general");
        return;
    }
    settings_clear_box(ui->search_results);
    GPtrArray *hits = settings_index_search(query);
    if (ui->search_count != NULL) {
        char *count = NULL;
        if (hits->len == 0) {
            count = g_strdup_printf("No settings match “%s”.", query);
        } else {
            count = g_strdup_printf("%u %s match “%s”.", hits->len,
                                    hits->len == 1 ? "setting" : "settings", query);
        }
        gtk_label_set_text(GTK_LABEL(ui->search_count), count);
        g_free(count);
    }
    for (guint i = 0; i < hits->len; i++) {
        const SettingsEntry *entry = g_ptr_array_index(hits, i);
        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "settings-search-result");
        GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *title = gtk_label_new(entry->title);
        gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
        gtk_widget_set_hexpand(title, TRUE);
        gtk_widget_add_css_class(title, "settings-search-title");
        const SettingsPageInfo *page = settings_index_page(entry->page);
        GtkWidget *page_label = gtk_label_new(page ? page->title : entry->page);
        gtk_widget_add_css_class(page_label, "settings-search-page");
        gtk_box_append(GTK_BOX(top), title);
        gtk_box_append(GTK_BOX(top), page_label);
        GtkWidget *desc = gtk_label_new(entry->description);
        gtk_label_set_xalign(GTK_LABEL(desc), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
        gtk_widget_add_css_class(desc, "hint");
        gtk_box_append(GTK_BOX(inner), top);
        gtk_box_append(GTK_BOX(inner), desc);
        gtk_button_set_child(GTK_BUTTON(btn), inner);
        g_object_set_data(G_OBJECT(btn), "settings-entry-id", (gpointer)entry->id);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_settings_result_clicked), ui);
        gtk_box_append(GTK_BOX(ui->search_results), btn);
    }
    g_ptr_array_unref(hits);
    if (ui->stack != NULL)
        gtk_stack_set_visible_child_name(GTK_STACK(ui->stack), "search-results");
}

static GtkWidget *build_search_results_page(SettingsUi *ui) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *heading = gtk_label_new("Search");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "settings-page-title");
    gtk_box_append(GTK_BOX(box), heading);
    ui->search_count = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui->search_count), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(ui->search_count), TRUE);
    gtk_widget_add_css_class(ui->search_count, "settings-page-desc");
    gtk_box_append(GTK_BOX(box), ui->search_count);
    ui->search_results = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(ui->search_results, 8);
    gtk_box_append(GTK_BOX(box), ui->search_results);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    return scroll;
}

static GtkWidget *settings_page_content(SettingsUi *ui, const char *id) {
    App *app = ui->app;
    if (g_strcmp0(id, "general") == 0) return build_general_page(app);
    if (g_strcmp0(id, "integration") == 0) return build_integration_page(ui);
    if (g_strcmp0(id, "appearance") == 0) return build_appearance_page(app);
    if (g_strcmp0(id, "layout") == 0) return build_layout_page(app);
    if (g_strcmp0(id, "accessibility") == 0) return build_accessibility_page(app);
    if (g_strcmp0(id, "omnibox") == 0) return build_omnibox_page(ui);
    if (g_strcmp0(id, "profiles") == 0) return build_profiles_page(app);
    if (g_strcmp0(id, "autofill") == 0) return build_autofill_page(ui);
    if (g_strcmp0(id, "tabs") == 0) return build_tabs_page(app);
    if (g_strcmp0(id, "downloads") == 0) return build_downloads_page(app);
    if (g_strcmp0(id, "updates") == 0) return build_updates_page(app);
    if (g_strcmp0(id, "privacy") == 0) return build_privacy_page(ui);
    if (g_strcmp0(id, "passwords") == 0) return build_passwords_page(ui);
    if (g_strcmp0(id, "ai") == 0) return build_ai_page(app);
    if (g_strcmp0(id, "security") == 0) return build_security_page(app);
    if (g_strcmp0(id, "adblock") == 0) return build_adblock_page(app);
    if (g_strcmp0(id, "sites") == 0) return build_sites_page(ui);
    if (g_strcmp0(id, "bookmarks") == 0) return build_bookmarks_page(app);
    if (g_strcmp0(id, "keyboard") == 0) return build_keyboard_page(ui);
    if (g_strcmp0(id, "developer") == 0) return build_developer_page(app);
    if (g_strcmp0(id, "advanced") == 0) return build_advanced_page(ui);
    if (g_strcmp0(id, "extensions") == 0) return build_extensions_page(ui);
    return gtk_label_new("");
}

static void open_settings_on(App *app, const char *page_id) {
    if (app->settings_window) {
        gtk_window_present(GTK_WINDOW(app->settings_window));
        SettingsUi *existing = app->settings_ui;
        if (existing != NULL && page_id != NULL) settings_show_page(existing, page_id);
        return;
    }
    const char *start = page_id != NULL && settings_index_page(page_id) != NULL ? page_id : "general";
    GtkWidget *dlg = gtk_window_new();
    app->settings_window = dlg;
    gtk_window_set_title(GTK_WINDOW(dlg), i18n_tr("Settings"));
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 960, 720);
    gtk_widget_add_css_class(dlg, "settings-window");
    gtk_widget_add_css_class(dlg, gtk_widget_has_css_class(app->window, "dark") ? "dark" : "light");
    if (app->settings != NULL && app->settings->reduce_motion)
        gtk_widget_add_css_class(dlg, "reduce-motion");
    apply_accessibility_classes(dlg, app->settings);
    widget_set_accessible_label(dlg, i18n_tr("Settings"));
    g_signal_connect(dlg, "destroy", G_CALLBACK(on_settings_closed), app);

    SettingsUi *ui = g_new0(SettingsUi, 1);
    ui->app = app;
    ui->window = dlg;
    ui->current_page = start;
    ui->rows = g_array_new(FALSE, FALSE, sizeof(ShortcutRow));
    ui->page_rows = g_hash_table_new(g_str_hash, g_str_equal);
    app->settings_ui = ui;
    g_object_set_data_full(G_OBJECT(dlg), "settings-ui", ui, settings_ui_free);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(body, TRUE);

    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(sidebar, "settings-sidebar");
    gtk_widget_set_size_request(sidebar, 240, -1);

    ui->search_entry = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(ui->search_entry),
                                          i18n_tr("Search settings"));
    gtk_widget_add_css_class(ui->search_entry, "settings-search");
    widget_set_accessible_label(ui->search_entry, i18n_tr("Search settings"));
    g_signal_connect(ui->search_entry, "changed", G_CALLBACK(on_settings_search_changed), ui);
    gtk_box_append(GTK_BOX(sidebar), ui->search_entry);

    ui->page_list = GTK_LIST_BOX(gtk_list_box_new());
    gtk_widget_add_css_class(GTK_WIDGET(ui->page_list), "settings-page-list");
    gtk_list_box_set_selection_mode(ui->page_list, GTK_SELECTION_BROWSE);
    g_signal_connect(ui->page_list, "row-selected", G_CALLBACK(on_settings_page_selected), ui);
    gsize page_count = 0;
    const SettingsPageInfo *pages = settings_index_pages(&page_count);
    for (gsize i = 0; i < page_count; i++) {
        GtkWidget *row = settings_sidebar_row_new(&pages[i]);
        gtk_list_box_append(ui->page_list, row);
        g_hash_table_insert(ui->page_rows, (gpointer)pages[i].id, row);
    }
    GtkWidget *page_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(page_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(page_scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(page_scroll), GTK_WIDGET(ui->page_list));
    gtk_box_append(GTK_BOX(sidebar), page_scroll);

    ui->stack = gtk_stack_new();
    gtk_widget_set_vexpand(ui->stack, TRUE);
    gtk_widget_set_hexpand(ui->stack, TRUE);
    for (gsize i = 0; i < page_count; i++) {
        GtkWidget *content = settings_page_content(ui, pages[i].id);
        GtkWidget *page = settings_page_shell(pages[i].id, content);
        gtk_stack_add_named(GTK_STACK(ui->stack), page, pages[i].id);
    }
    gtk_stack_add_named(GTK_STACK(ui->stack), build_search_results_page(ui), "search-results");

    gtk_box_append(GTK_BOX(body), sidebar);
    gtk_box_append(GTK_BOX(body), ui->stack);
    gtk_box_append(GTK_BOX(outer), body);

    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(footer, "settings-footer");
    GtkWidget *hint = gtk_label_new(i18n_tr("Changes are saved as soon as you change them."));
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_widget_set_hexpand(hint, TRUE);
    gtk_widget_add_css_class(hint, "hint");
    GtkWidget *close = gtk_button_new_with_label(i18n_tr("Close"));
    g_signal_connect(close, "clicked", G_CALLBACK(on_settings_close_clicked), app);
    gtk_box_append(GTK_BOX(footer), hint);
    gtk_box_append(GTK_BOX(footer), close);
    gtk_box_append(GTK_BOX(outer), footer);

    gtk_window_set_child(GTK_WINDOW(dlg), outer);
    settings_ui_refresh(ui);
    settings_sites_refresh(ui);
    settings_show_page(ui, start);
    gtk_window_present(GTK_WINDOW(dlg));
    gtk_widget_grab_focus(ui->search_entry);
}

static void open_settings(App *app) {
    open_settings_on(app, "general");
}

// ── session: save and restore ───────────────────────────────────────────────

static void collect_session(App *app, Session *session) {
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        guint index = session_space_add(session, space->name);
        session_space_set_color(session, index, space->color);
        if (space->icon != NULL && space->icon[0]) session_space_set_icon(session, index, space->icon);
        if (space->grad_count >= 2)
            session_space_set_gradient(session, index, (const char *const *)space->grad_colours,
                                       space->grad_count, space->grad_angle, space->grad_grain);
        for (guint j = 0; j < space->groups->len; j++) {
            Group *g = g_ptr_array_index(space->groups, j);
            session_group_add(session, index, g->id, g->name, g->color, g->collapsed);
        }
        int saved_active = 0;
        int saved_count = 0;
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (!privacy_save_session_tab(tab->is_private, tab_url(tab))) continue;
            const char *url = tab_url(tab);
            session_space_add_tab(session, index, url, tab->name, tab->group);
            if (tab->keep_awake) session_tab_set_keep_awake(session, index, TRUE);
            if (tab->split_id > 0) {
                session_tab_set_split(session, index, tab->split_id);
                Split *sp = split_find(space, tab->split_id);
                int pos = 0;
                if (sp != NULL) {
                    for (guint k = 0; k < sp->tabs->len; k++) {
                        if (g_ptr_array_index(sp->tabs, k) == tab) {
                            pos = (int)k;
                            break;
                        }
                    }
                }
                session_tab_set_split_pos(session, index, pos);
            }
            if (tab == space->active) saved_active = saved_count;
            saved_count++;
        }
        for (guint j = 0; j < space->splits->len; j++) {
            Split *sp = g_ptr_array_index(space->splits, j);
            guint n = sp->tabs->len;
            if (n < 2 || n > 4) continue;
            double widths[4] = {0};
            double total = 0.0;
            for (guint k = 0; k < n; k++) {
                Tab *pane_tab = g_ptr_array_index(sp->tabs, k);
                double w = pane_tab->pane ? (double)gtk_widget_get_width(pane_tab->pane) : 0.0;
                if (w <= 0.0) w = sp->sizes[k] > 0.0 ? sp->sizes[k] : 1.0;
                widths[k] = w;
                total += w;
            }
            double sizes[4] = {0};
            if (total > 0.0) {
                for (guint k = 0; k < n; k++) sizes[k] = widths[k] / total;
            }
            session_split_add(session, index, sp->id, n, sizes);
        }
        SessionSpace *s = g_ptr_array_index(session->spaces, index);
        s->active = saved_active;
        if (space == app->active_space) session->active_space = (int)index;
    }
    for (guint i = 0; i < app->pins->len; i++) {
        Pin *pin = g_ptr_array_index(app->pins, i);
        session_pin_add(session, pin->url, pin->title);
        if (pin->keep_awake) session_pin_set_keep_awake(session, pin->url, TRUE);
        if (pin->folder != NULL && pin->folder[0] != '\0')
            session_pin_set_folder(session, pin->url, pin->folder);
    }
    for (guint i = 0; i < app->closed->len; i++) {
        ClosedTab *c = g_ptr_array_index(app->closed, i);
        session_closed_push(session, c->url, c->title);
    }
}

static void save_session_now(App *app) {
    if (app->save_source) {
        g_source_remove(app->save_source);
        app->save_source = 0;
    }
    Session *session = session_new();
    collect_session(app, session);
    char *text = session_to_text(session);
    session_free(session);
    char *path = app_config_path(app, "session.ini");
    Shared *sh = app_shared(app);
    Runtime *rt = app_runtime(app);
    gboolean encrypt = app->settings->encrypt_at_rest && sh != NULL && rt != NULL &&
                       shared_atrest_key_ensure(rt, sh, app->profile_id);
    GError *error = NULL;
    if (!atrest_write_text(path, text, -1, encrypt ? sh->atrest_key : NULL, encrypt, &error)) {
        g_warning("search: could not save session: %s", error->message);
        g_error_free(error);
    }
    g_free(path);
    g_free(text);
}

static gboolean on_save_timer(gpointer data) {
    App *app = data;
    app->save_source = 0;
    save_session_now(app);
    return G_SOURCE_REMOVE;
}

static void schedule_save(App *app) {
    if (app->restoring) return;
    if (!app->owns_session) return; // another window of this profile owns session.ini
    if (app->save_source) return;
    app->save_source = g_timeout_add(700, on_save_timer, app);
}

static gboolean restore_session(App *app) {
    char *path = app_config_path(app, "session.ini");
    char *text = NULL;
    Shared *sh = app_shared(app);
    Runtime *rt = app_runtime(app);
    gboolean decrypt = app->settings->encrypt_at_rest && sh != NULL && rt != NULL &&
                       shared_atrest_key_ensure(rt, sh, app->profile_id);
    GError *read_error = NULL;
    gboolean have = atrest_read_text(path, decrypt ? sh->atrest_key : NULL, decrypt, &text, NULL, &read_error);
    if (!have && read_error != NULL) {
        if (!g_error_matches(read_error, G_FILE_ERROR, G_FILE_ERROR_NOENT) &&
            !g_error_matches(read_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND))
            g_warning("search: could not read session: %s", read_error->message);
        g_error_free(read_error);
    }
    g_free(path);
    if (!have) return FALSE;
    Session *session = session_from_text(text);
    g_free(text);
    if (session->spaces->len == 0) {
        session_free(session);
        return FALSE;
    }

    app->restoring = TRUE;
    for (guint i = 0; i < session->spaces->len; i++) {
        SessionSpace *ss = g_ptr_array_index(session->spaces, i);
        Space *space = add_space_ui(app, ss->name, FALSE);
        space->color = ss->color;
        if (ss->icon != NULL) space->icon = g_strdup(ss->icon);
        if (ss->gradient_count >= 2) {
            for (guint k = 0; k < 3 && k < ss->gradient_count; k++)
                space->grad_colours[k] = g_strdup(ss->gradient[k]);
            space->grad_count = ss->gradient_count;
            space->grad_angle = ss->gradient_angle;
            space->grad_grain = ss->gradient_grain;
        }
        apply_space_style(space);
        for (guint j = 0; j < ss->groups->len; j++) {
            SessionGroup *sg = g_ptr_array_index(ss->groups, j);
            Group *g = g_new0(Group, 1);
            g->space = space;
            g->id = sg->id;
            g->name = g_strdup(sg->name);
            g->color = sg->color;
            g->collapsed = sg->collapsed;
            g_ptr_array_add(space->groups, g);
            if (sg->id > space->next_group) space->next_group = sg->id;
        }
        int max_split = 0;
        for (guint j = 0; j < ss->tabs->len; j++) {
            SessionPage *p = g_ptr_array_index(ss->tabs, j);
            Tab *tab = app_open_tab_in(app, space, p->url, TRUE, p->title);
            tab->group = p->group;
            tab->split_id = p->split;
            tab->split_pos = p->split_pos;
            tab->keep_awake = p->keep_awake;
            if (tab->keep_awake && app->tabstates != NULL && tab->state_id)
                tabstate_set_keep_awake(app->tabstates, (int)tab->state_id, TRUE);
            tab_update_tooltip(tab);
            if (p->split > max_split) max_split = p->split;
        }
        space->next_split = max_split;
        // Put the panes of each restored split side by side again, in the
        // order they had, with the pane widths from the session file.
        GArray *seen_ids = g_array_new(FALSE, FALSE, sizeof(int));
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *first = g_ptr_array_index(space->tabs, j);
            if (first->split_id <= 0) continue;
            int id = first->split_id;
            gboolean seen = FALSE;
            for (guint k = 0; k < seen_ids->len; k++) {
                if (g_array_index(seen_ids, int, k) == id) {
                    seen = TRUE;
                    break;
                }
            }
            if (seen) continue;
            g_array_append_val(seen_ids, id);
            SessionSplit *meta = NULL;
            for (guint k = 0; k < ss->splits->len; k++) {
                SessionSplit *cand = g_ptr_array_index(ss->splits, k);
                if (cand->id == id) {
                    meta = cand;
                    break;
                }
            }
            Tab *ordered[4] = {0};
            for (guint k = 0; k < space->tabs->len; k++) {
                Tab *tab = g_ptr_array_index(space->tabs, k);
                if (tab->split_id != id) continue;
                int pos = tab->split_pos;
                if (pos >= 0 && pos < 4 && ordered[pos] == NULL) {
                    ordered[pos] = tab;
                } else {
                    for (int q = 0; q < 4; q++) {
                        if (ordered[q] == NULL) {
                            ordered[q] = tab;
                            break;
                        }
                    }
                }
            }
            guint count = 0;
            for (int k = 0; k < 4; k++) {
                if (ordered[k] != NULL) count++;
            }
            if (count < 2) {
                for (int k = 0; k < 4; k++) {
                    if (ordered[k] != NULL) ordered[k]->split_id = 0;
                }
                continue;
            }
            Split *s = g_new0(Split, 1);
            s->space = space;
            s->id = id;
            s->tabs = g_ptr_array_new();
            g_ptr_array_add(space->splits, s);
            for (int k = 0; k < 4; k++) {
                if (ordered[k] != NULL) {
                    ordered[k]->split_id = id;
                    g_ptr_array_add(s->tabs, ordered[k]);
                }
            }
            if (meta != NULL) {
                for (int k = 0; k < 4; k++) s->sizes[k] = meta->sizes[k];
            }
            split_rebuild(app, s);
        }
        g_array_free(seen_ids, TRUE);
        if (ss->active >= 0 && (guint)ss->active < space->tabs->len) {
            space->active = g_ptr_array_index(space->tabs, (guint)ss->active);
        }
    }
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        pin_add(app, p->url, p->title);
        Pin *pin = pin_find(app, p->url);
        if (pin != NULL) {
            pin->keep_awake = p->keep_awake;
            g_free(pin->folder);
            pin->folder = g_strdup(p->folder ? p->folder : "");
            pin_update_tooltip(pin);
        }
    }
    rebuild_pins(app);
    for (guint i = 0; i < session->closed->len; i++) {
        SessionPage *p = g_ptr_array_index(session->closed, i);
        push_closed(app, p->url, p->title);
    }
    int active_index = session->active_space;
    if (active_index < 0 || (guint)active_index >= app->spaces->len) active_index = 0;
    Space *start = g_ptr_array_index(app->spaces, (guint)active_index);
    app->restoring = FALSE;
    switch_space(app, start);
    session_free(session);
    return TRUE;
}

// ── hide elements, for good ─────────────────────────────────────────────────

static char *js_quote(const char *text) {
    GString *out = g_string_new("\"");
    for (const char *p = text ? text : ""; *p; p++) {
        switch (*p) {
        case '\\': g_string_append(out, "\\\\"); break;
        case '"': g_string_append(out, "\\\""); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default: g_string_append_c(out, *p);
        }
    }
    g_string_append_c(out, '"');
    return g_string_free(out, FALSE);
}

// A private tab applies the saved rules of the site like any other, plus the
// selectors it hid itself while it lives; those are never written out.
static char *tab_hides_css(Tab *tab, const char *host) {
    char *css = hides_css_for(tab->app->hides, host);
    if (tab->private_hides == NULL || tab->private_hides->len == 0) return css;
    if (g_strcmp0(tab->private_hides_host, host) != 0) return css;
    GString *out = g_string_new(css != NULL ? css : "");
    for (guint i = 0; i < tab->private_hides->len; i++) {
        g_string_append_printf(out, "%s { display: none !important; }\n",
                               (const char *)g_ptr_array_index(tab->private_hides, i));
    }
    g_free(css);
    return g_string_free(out, FALSE);
}

static void tab_add_private_hide(Tab *tab, const char *host, const char *selector) {
    if (tab == NULL || host == NULL || selector == NULL || selector[0] == '\0') return;
    if (g_strcmp0(tab->private_hides_host, host) != 0) {
        g_free(tab->private_hides_host);
        tab->private_hides_host = g_strdup(host);
        if (tab->private_hides != NULL) g_ptr_array_unref(tab->private_hides);
        tab->private_hides = g_ptr_array_new_with_free_func(g_free);
    }
    if (tab->private_hides == NULL) tab->private_hides = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < tab->private_hides->len; i++) {
        if (strcmp(g_ptr_array_index(tab->private_hides, i), selector) == 0) return;
    }
    g_ptr_array_add(tab->private_hides, g_strdup(selector));
}

static gboolean tab_darken_page(Tab *tab, const char *uri) {
    if (tab == NULL || tab->app == NULL || tab->app->settings == NULL) return FALSE;
    if (tab->newtab) return FALSE;
    if (uri == NULL || uri[0] == '\0') return FALSE;
    if (g_str_has_prefix(uri, "search://")) return FALSE;
    char *host = host_of(uri);
    gboolean darken = sites_darken(tab->app->sites, host, tab->app->settings->darken_light_pages);
    g_free(host);
    return darken;
}

// The hide rules of the page's host, plus the optional darken filter. Kept
// in one place so the user style sheet and the live <style> always agree.
static char *tab_page_css(Tab *tab, const char *host, const char *uri) {
    GString *out = g_string_new(NULL);
    if (host != NULL && tab != NULL && tab->app != NULL && tab->app->hides != NULL) {
        char *hide = tab_hides_css(tab, host);
        if (hide != NULL) {
            g_string_append(out, hide);
            g_free(hide);
        }
    }
    if (tab_darken_page(tab, uri)) g_string_append(out, settings_darken_light_pages_css());
    if (tab != NULL && tab->app != NULL && tab->app->settings != NULL) {
        const char *scroll_css = settings_scrollbars_css(tab->app->settings->scrollbars);
        if (scroll_css != NULL) g_string_append(out, scroll_css);
    }
    if (out->len == 0) {
        g_string_free(out, TRUE);
        return NULL;
    }
    return g_string_free(out, FALSE);
}

// The saved selectors for the page's host go in before anything is drawn.
static void apply_hide_rules(Tab *tab) {
    if (tab == NULL || tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view)) return;
    if (tab->app == NULL || tab->app->hides == NULL) return;
    WebKitUserContentManager *manager =
        webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(tab->view));
    webkit_user_content_manager_remove_all_style_sheets(manager);
    const char *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(tab->view));
    char *host = (uri != NULL && !tab->newtab) ? host_of(uri) : NULL;
    char *css = tab_page_css(tab, host, uri);
    g_free(host);
    if (css == NULL) return;
    WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(
        css, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_STYLE_LEVEL_USER, NULL, NULL);
    webkit_user_content_manager_add_style_sheet(manager, sheet);
    webkit_user_style_sheet_unref(sheet);
    g_free(css);
}

static void apply_css_now(Tab *tab) {
    if (tab == NULL || tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view) || tab->newtab) return;
    const char *uri = tab_url(tab);
    char *host = host_of(uri);
    char *css = tab_page_css(tab, host, uri);
    g_free(host);
    if (css == NULL && uri == NULL) return;
    // An empty sheet takes the rules back out when the last one was removed.
    char *quoted = js_quote(css ? css : "");
    g_free(css);
    char *js = g_strdup_printf(
        "(function(){var s=document.getElementById('search-hidden-css');"
        "if(!s){s=document.createElement('style');s.id='search-hidden-css';"
        "(document.head||document.documentElement).appendChild(s);}s.textContent=%s;})()",
        quoted);
    g_free(quoted);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);
}

// Re-applies the hide rules and darken filter to every open tab (used when
// the setting is switched, so pages already open change at once).
static void refresh_page_styles_all(App *app) {
    if (app == NULL || app->spaces == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->view == NULL) continue;
            apply_hide_rules(tab);
            apply_css_now(tab);
        }
    }
}

// Puts the rules and the live style sheet back in step on every open tab of
// one host (after a rule is edited, removed or a site card change).
static void refresh_hide_rules_for_host(App *app, const char *host) {
    if (app == NULL || host == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            char *tab_host = host_of(tab_url(tab));
            gboolean same = tab_host != NULL && strcmp(tab_host, host) == 0;
            g_free(tab_host);
            if (!same) continue;
            if (tab->view == NULL) continue;
            apply_hide_rules(tab);
            apply_css_now(tab);
        }
    }
}

// ── Hidden on This Site: what the hide picker saved for the page's host ─────

typedef struct {
    App *app;
    char *host;
    GtkWidget *window;
    GtkWidget *list;
} HiddenUi;

static void hidden_dialog_fill(HiddenUi *ui);
static void on_hidden_remove_clicked(GtkButton *button, gpointer data);

static void hidden_dialog_fill(HiddenUi *ui) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(ui->list)) != NULL) {
        gtk_box_remove(GTK_BOX(ui->list), child);
    }
    GPtrArray *selectors = hides_list(ui->app->hides, ui->host);
    if (selectors->len == 0) {
        GtkWidget *empty = gtk_label_new("Nothing is hidden on this site.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(ui->list), empty);
    }
    for (guint i = 0; i < selectors->len; i++) {
        const char *selector = g_ptr_array_index(selectors, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *name = gtk_label_new(selector);
        gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
        gtk_label_set_selectable(GTK_LABEL(name), TRUE);
        gtk_widget_set_hexpand(name, TRUE);
        GtkWidget *remove = gtk_button_new_with_label("Show Again");
        g_object_set_data_full(G_OBJECT(remove), "hidden-selector", g_strdup(selector), g_free);
        g_signal_connect(remove, "clicked", G_CALLBACK(on_hidden_remove_clicked), ui);
        gtk_box_append(GTK_BOX(row), name);
        gtk_box_append(GTK_BOX(row), remove);
        gtk_box_append(GTK_BOX(ui->list), row);
    }
    hides_selectors_free(selectors);
}

static void on_hidden_remove_clicked(GtkButton *button, gpointer data) {
    HiddenUi *ui = data;
    const char *selector = g_object_get_data(G_OBJECT(button), "hidden-selector");
    if (selector == NULL) return;
    if (ui->app->active != NULL && ui->app->active->is_private) return;
    hides_remove(ui->app->hides, ui->host, selector);
    // Take the rule out of every open tab of that host, live.
    refresh_hide_rules_for_host(ui->app, ui->host);
    hidden_dialog_fill(ui);
}

static void on_hidden_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    gtk_window_destroy(GTK_WINDOW(data));
}

static void on_hidden_closed(GtkWindow *window, gpointer data) {
    (void)window;
    HiddenUi *ui = data;
    g_free(ui->host);
    g_free(ui);
}

static void open_hidden_dialog(App *app) {
    Tab *tab = app->active;
    if (tab == NULL) return;
    char *host = host_of(tab_url(tab));
    if (host == NULL || host[0] == '\0') {
        g_free(host);
        return;
    }
    HiddenUi *ui = g_new0(HiddenUi, 1);
    ui->app = app;
    ui->host = host;
    GtkWidget *win = gtk_window_new();
    ui->window = win;
    gtk_window_set_title(GTK_WINDOW(win), "Hidden on This Site");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 480, 320);
    g_signal_connect(win, "destroy", G_CALLBACK(on_hidden_closed), ui);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_set_vexpand(box, TRUE);
    char *title = g_strdup_printf("Hidden on %s", host);
    GtkWidget *heading = gtk_label_new(title);
    g_free(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "heading");
    gtk_box_append(GTK_BOX(box), heading);
    GtkWidget *hint = gtk_label_new("Saved in ~/.config/search-linux/hides.ini. "
                                    "Show Again removes the rule and takes it out of the open pages.");
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(box), hint);
    ui->list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(ui->list, 6);
    gtk_box_append(GTK_BOX(box), ui->list);
    gtk_box_append(GTK_BOX(outer), box);

    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_margin_top(close, 8);
    gtk_widget_set_margin_bottom(close, 12);
    gtk_widget_set_margin_end(close, 12);
    g_signal_connect(close, "clicked", G_CALLBACK(on_hidden_close_clicked), win);
    gtk_box_append(GTK_BOX(outer), close);

    gtk_window_set_child(GTK_WINDOW(win), outer);
    hidden_dialog_fill(ui);
    gtk_window_present(GTK_WINDOW(win));
}

// ── Site card: per-site settings, permissions, hidden rules and site data ───

static const char *site_permission_title(SitePermission permission) {
    switch (permission) {
    case SITE_PERMISSION_MEDIA: return "Camera & microphone";
    case SITE_PERMISSION_NOTIFICATION: return "Notifications";
    case SITE_PERMISSION_COUNT: break;
    }
    return "";
}

static const char *site_decision_title(SiteDecision decision) {
    switch (decision) {
    case SITE_DECISION_ALLOW: return "Allowed";
    case SITE_DECISION_DENY: return "Blocked";
    case SITE_DECISION_ASK: break;
    }
    return "Ask every time";
}

typedef struct {
    App *app;
    char *host;
    GtkWidget *window;
    GtkWidget *adblock_switch;
    GtkWidget *darken_switch;
    GtkWidget *perm_state[SITE_PERMISSION_COUNT];
    GtkWidget *perm_reset[SITE_PERMISSION_COUNT];
    GtkWidget *hidden_heading;
    GtkWidget *hidden_list;
    GtkWidget *hidden_status;
    GtkWidget *data_status;
    gboolean updating;
} SiteCardUi;

static void site_card_fill_hidden(SiteCardUi *ui);

static GtkWidget *site_card_section(const char *title) {
    GtkWidget *label = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_widget_add_css_class(label, "heading");
    gtk_widget_add_css_class(label, "site-card-section");
    gtk_widget_set_margin_top(label, 14);
    return label;
}

static GtkWidget *site_card_hint(const char *text) {
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_widget_add_css_class(label, "hint");
    return label;
}

static void site_card_refresh_permissions(SiteCardUi *ui) {
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) {
        SiteDecision decision = sites_permission(ui->app->sites, ui->host, (SitePermission)i);
        gtk_label_set_text(GTK_LABEL(ui->perm_state[i]), site_decision_title(decision));
        gtk_widget_set_sensitive(ui->perm_reset[i], decision != SITE_DECISION_ASK);
    }
}

static void on_site_permission_clicked(GtkButton *button, gpointer data) {
    SiteCardUi *ui = data;
    SitePermission permission = (SitePermission)GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(button), "site-permission"));
    SiteDecision decision = (SiteDecision)GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(button), "site-decision"));
    sites_set_permission(ui->app->sites, ui->host, permission, decision);
    site_card_refresh_permissions(ui);
}

static void on_site_reset_permissions(GtkButton *button, gpointer data) {
    (void)button;
    SiteCardUi *ui = data;
    sites_reset_permissions(ui->app->sites, ui->host);
    site_card_refresh_permissions(ui);
}

static void on_site_adblock_changed(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    SiteCardUi *ui = data;
    if (ui->updating) return;
    gboolean active = gtk_switch_get_active(GTK_SWITCH(sw));
    sites_set_adblock(ui->app->sites, ui->host, active);
    apply_adblock_to_host(ui->app, ui->host, TRUE);
}

static void on_site_darken_changed(GObject *sw, GParamSpec *spec, gpointer data) {
    (void)spec;
    SiteCardUi *ui = data;
    if (ui->updating) return;
    sites_set_darken(ui->app->sites, ui->host, gtk_switch_get_active(GTK_SWITCH(sw)));
    refresh_page_styles_all(ui->app);
}

static void site_card_save_selector(SiteCardUi *ui, const char *old_selector, const char *text) {
    char *next = g_strdup(text != NULL ? text : "");
    g_strstrip(next);
    if (next[0] == '\0') {
        gtk_label_set_text(GTK_LABEL(ui->hidden_status), "Enter a CSS selector.");
        g_free(next);
        return;
    }
    if (g_strcmp0(old_selector, next) == 0) {
        gtk_label_set_text(GTK_LABEL(ui->hidden_status), "");
        g_free(next);
        return;
    }
    if (!hides_replace(ui->app->hides, ui->host, old_selector, next)) {
        gtk_label_set_text(GTK_LABEL(ui->hidden_status),
                           "That selector is already hidden or could not be changed.");
        g_free(next);
        return;
    }
    g_free(next);
    gtk_label_set_text(GTK_LABEL(ui->hidden_status), "");
    refresh_hide_rules_for_host(ui->app, ui->host);
    site_card_fill_hidden(ui);
}

static void on_site_hidden_save(GtkButton *button, gpointer data) {
    SiteCardUi *ui = data;
    const char *old_selector = g_object_get_data(G_OBJECT(button), "old-selector");
    GtkWidget *entry = g_object_get_data(G_OBJECT(button), "selector-entry");
    if (old_selector == NULL || entry == NULL) return;
    site_card_save_selector(ui, old_selector, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_site_hidden_entry_activate(GtkEntry *entry, gpointer data) {
    SiteCardUi *ui = data;
    const char *old_selector = g_object_get_data(G_OBJECT(entry), "old-selector");
    if (old_selector == NULL) return;
    site_card_save_selector(ui, old_selector, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void on_site_hidden_remove(GtkButton *button, gpointer data) {
    SiteCardUi *ui = data;
    const char *selector = g_object_get_data(G_OBJECT(button), "old-selector");
    if (selector == NULL) return;
    if (!hides_remove(ui->app->hides, ui->host, selector)) return;
    gtk_label_set_text(GTK_LABEL(ui->hidden_status), "");
    refresh_hide_rules_for_host(ui->app, ui->host);
    site_card_fill_hidden(ui);
}

static void site_card_fill_hidden(SiteCardUi *ui) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(ui->hidden_list)) != NULL) {
        gtk_box_remove(GTK_BOX(ui->hidden_list), child);
    }
    GPtrArray *selectors = hides_list(ui->app->hides, ui->host);
    char *heading = g_strdup_printf("Hidden on this site (%u)", selectors->len);
    gtk_label_set_text(GTK_LABEL(ui->hidden_heading), heading);
    g_free(heading);
    if (selectors->len == 0) {
        GtkWidget *empty = gtk_label_new("Nothing is hidden on this site.");
        gtk_label_set_xalign(GTK_LABEL(empty), 0.0f);
        gtk_widget_add_css_class(empty, "hint");
        gtk_box_append(GTK_BOX(ui->hidden_list), empty);
    }
    for (guint i = 0; i < selectors->len; i++) {
        const char *selector = g_ptr_array_index(selectors, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *entry = gtk_entry_new();
        gtk_widget_set_hexpand(entry, TRUE);
        gtk_editable_set_text(GTK_EDITABLE(entry), selector);
        g_object_set_data_full(G_OBJECT(entry), "old-selector", g_strdup(selector), g_free);
        g_signal_connect(entry, "activate", G_CALLBACK(on_site_hidden_entry_activate), ui);
        GtkWidget *save = gtk_button_new_with_label("Save");
        g_object_set_data_full(G_OBJECT(save), "old-selector", g_strdup(selector), g_free);
        g_object_set_data(G_OBJECT(save), "selector-entry", entry);
        g_signal_connect(save, "clicked", G_CALLBACK(on_site_hidden_save), ui);
        GtkWidget *remove = gtk_button_new_with_label("Show Again");
        g_object_set_data_full(G_OBJECT(remove), "old-selector", g_strdup(selector), g_free);
        g_signal_connect(remove, "clicked", G_CALLBACK(on_site_hidden_remove), ui);
        gtk_box_append(GTK_BOX(row), entry);
        gtk_box_append(GTK_BOX(row), save);
        gtk_box_append(GTK_BOX(row), remove);
        gtk_box_append(GTK_BOX(ui->hidden_list), row);
    }
    hides_selectors_free(selectors);
}

#define SITE_DATA_TYPES                                                          \
    (WEBKIT_WEBSITE_DATA_COOKIES | WEBKIT_WEBSITE_DATA_LOCAL_STORAGE |           \
     WEBKIT_WEBSITE_DATA_SESSION_STORAGE | WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES | \
     WEBKIT_WEBSITE_DATA_SERVICE_WORKER_REGISTRATIONS | WEBKIT_WEBSITE_DATA_MEMORY_CACHE | \
     WEBKIT_WEBSITE_DATA_DISK_CACHE | WEBKIT_WEBSITE_DATA_DOM_CACHE)

typedef struct {
    App *app;
    char *host;
    GtkLabel *status;
    GList *websites;
} SiteDataCtx;

static void site_data_ctx_free(SiteDataCtx *ctx) {
    if (ctx == NULL) return;
    if (ctx->websites != NULL) {
        g_list_free_full(ctx->websites, (GDestroyNotify)webkit_website_data_unref);
    }
    if (ctx->status != NULL) g_object_unref(ctx->status);
    g_free(ctx->host);
    g_free(ctx);
}

static void site_data_status(SiteDataCtx *ctx, const char *text) {
    if (ctx->status != NULL) gtk_label_set_text(ctx->status, text);
}

static gboolean site_data_name_matches(const char *name, const char *host) {
    if (name == NULL || host == NULL || host[0] == '\0') return FALSE;
    while (name[0] == '.') name++;
    if (g_ascii_strcasecmp(name, host) == 0) return TRUE;
    // A cookie or storage entry for a subdomain of the host.
    gsize nlen = strlen(name), hlen = strlen(host);
    if (nlen > hlen + 1 && name[nlen - hlen - 1] == '.' &&
        g_ascii_strcasecmp(name + nlen - hlen, host) == 0)
        return TRUE;
    return FALSE;
}

static void on_site_data_removed(GObject *source, GAsyncResult *res, gpointer data) {
    SiteDataCtx *ctx = data;
    GError *error = NULL;
    gboolean ok = webkit_website_data_manager_remove_finish(
        WEBKIT_WEBSITE_DATA_MANAGER(source), res, &error);
    if (error != NULL) g_error_free(error);
    if (ok) {
        char *msg = g_strdup_printf("Cleared cookies, storage and cache for %s.", ctx->host);
        site_data_status(ctx, msg);
        g_free(msg);
    } else {
        site_data_status(ctx, "Could not clear site data.");
    }
    site_data_ctx_free(ctx);
}

static void on_site_data_fetched(GObject *source, GAsyncResult *res, gpointer data) {
    SiteDataCtx *ctx = data;
    WebKitWebsiteDataManager *manager = WEBKIT_WEBSITE_DATA_MANAGER(source);
    GError *error = NULL;
    GList *items = webkit_website_data_manager_fetch_finish(manager, res, &error);
    if (error != NULL) {
        g_error_free(error);
        site_data_status(ctx, "Could not read site data.");
        site_data_ctx_free(ctx);
        return;
    }
    for (GList *l = items; l != NULL; l = l->next) {
        WebKitWebsiteData *item = l->data;
        if (site_data_name_matches(webkit_website_data_get_name(item), ctx->host)) {
            ctx->websites = g_list_prepend(ctx->websites, webkit_website_data_ref(item));
        }
    }
    g_list_free_full(items, (GDestroyNotify)webkit_website_data_unref);
    if (ctx->websites == NULL) {
        char *msg = g_strdup_printf("No stored cookies or storage for %s.", ctx->host);
        site_data_status(ctx, msg);
        g_free(msg);
        site_data_ctx_free(ctx);
        return;
    }
    webkit_website_data_manager_remove(manager, SITE_DATA_TYPES, ctx->websites, NULL,
                                       on_site_data_removed, ctx);
}

static void on_site_clear_data(GtkButton *button, gpointer data) {
    (void)button;
    SiteCardUi *ui = data;
    WebKitNetworkSession *session = webkit_network_session_get_default();
    WebKitWebsiteDataManager *manager =
        session != NULL ? webkit_network_session_get_website_data_manager(session) : NULL;
    if (manager == NULL) {
        gtk_label_set_text(GTK_LABEL(ui->data_status), "Could not reach the website data manager.");
        return;
    }
    SiteDataCtx *ctx = g_new0(SiteDataCtx, 1);
    ctx->app = ui->app;
    ctx->host = g_strdup(ui->host);
    ctx->status = GTK_LABEL(g_object_ref(ui->data_status));
    gtk_label_set_text(GTK_LABEL(ui->data_status), "Clearing site data…");
    webkit_website_data_manager_fetch(manager, SITE_DATA_TYPES, NULL, on_site_data_fetched, ctx);
}

static void on_site_card_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    gtk_window_destroy(GTK_WINDOW(data));
}

static void on_site_card_closed(GtkWindow *window, gpointer data) {
    (void)window;
    SiteCardUi *ui = data;
    g_free(ui->host);
    g_free(ui);
}

static void open_site_card(App *app, const char *host) {
    if (app == NULL || host == NULL || host[0] == '\0') return;
    SiteCardUi *ui = g_new0(SiteCardUi, 1);
    ui->app = app;
    ui->host = g_strdup(host);

    GtkWidget *win = gtk_window_new();
    ui->window = win;
    gtk_window_set_title(GTK_WINDOW(win), "Site Settings");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 560, 640);
    g_signal_connect(win, "destroy", G_CALLBACK(on_site_card_closed), ui);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_add_css_class(box, "site-card");

    char *title = g_strdup_printf("Site settings for %s", host);
    GtkWidget *heading = gtk_label_new(title);
    g_free(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(heading), TRUE);
    gtk_widget_add_css_class(heading, "heading");
    gtk_widget_add_css_class(heading, "site-card-host");
    gtk_box_append(GTK_BOX(box), heading);
    gtk_box_append(GTK_BOX(box),
                   site_card_hint("Saved in ~/.config/search-linux/sites.ini. "
                                  "Changes apply to open tabs right away."));

    // Trackers and ads, per site.
    gtk_box_append(GTK_BOX(box), site_card_section("Trackers and ads"));
    GtkWidget *ads_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *ads_label = gtk_label_new("Block trackers and ads on this site");
    gtk_label_set_xalign(GTK_LABEL(ads_label), 0.0f);
    gtk_widget_set_hexpand(ads_label, TRUE);
    ui->adblock_switch = gtk_switch_new();
    ui->updating = TRUE;
    gtk_switch_set_active(GTK_SWITCH(ui->adblock_switch),
                          sites_adblock(app->sites, host, app->settings->block_ads));
    ui->updating = FALSE;
    g_signal_connect(ui->adblock_switch, "notify::active", G_CALLBACK(on_site_adblock_changed), ui);
    gtk_box_append(GTK_BOX(ads_row), ads_label);
    gtk_box_append(GTK_BOX(ads_row), ui->adblock_switch);
    gtk_box_append(GTK_BOX(box), ads_row);
    gtk_box_append(GTK_BOX(box), site_card_hint("Off disables the tracker filter for this host only."));

    // Appearance, per site.
    gtk_box_append(GTK_BOX(box), site_card_section("Appearance"));
    GtkWidget *dark_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *dark_label = gtk_label_new("Darken this site's light pages");
    gtk_label_set_xalign(GTK_LABEL(dark_label), 0.0f);
    gtk_widget_set_hexpand(dark_label, TRUE);
    ui->darken_switch = gtk_switch_new();
    ui->updating = TRUE;
    gtk_switch_set_active(GTK_SWITCH(ui->darken_switch),
                          sites_darken(app->sites, host, app->settings->darken_light_pages));
    ui->updating = FALSE;
    g_signal_connect(ui->darken_switch, "notify::active", G_CALLBACK(on_site_darken_changed), ui);
    gtk_box_append(GTK_BOX(dark_row), dark_label);
    gtk_box_append(GTK_BOX(dark_row), ui->darken_switch);
    gtk_box_append(GTK_BOX(box), dark_row);
    gtk_box_append(GTK_BOX(box), site_card_hint("Overrides Settings \xe2\x80\xba Appearance \xe2\x80\xba Darken light pages for this host only, and switches off again on the same switch."));

    // Permissions.
    gtk_box_append(GTK_BOX(box), site_card_section("Permissions"));
    gtk_box_append(GTK_BOX(box), site_card_hint("Decisions are remembered for this site. "
                                               "Reset goes back to asking every time."));
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) {
        SitePermission permission = (SitePermission)i;
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *name = gtk_label_new(site_permission_title(permission));
        gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
        gtk_widget_set_hexpand(name, TRUE);
        ui->perm_state[i] = gtk_label_new("");
        gtk_widget_add_css_class(ui->perm_state[i], "hint");
        gtk_widget_add_css_class(ui->perm_state[i], "site-card-state");
        GtkWidget *allow = gtk_button_new_with_label("Allow");
        g_object_set_data(G_OBJECT(allow), "site-permission", GINT_TO_POINTER((gint)permission));
        g_object_set_data(G_OBJECT(allow), "site-decision", GINT_TO_POINTER(SITE_DECISION_ALLOW));
        g_signal_connect(allow, "clicked", G_CALLBACK(on_site_permission_clicked), ui);
        GtkWidget *block = gtk_button_new_with_label("Block");
        g_object_set_data(G_OBJECT(block), "site-permission", GINT_TO_POINTER((gint)permission));
        g_object_set_data(G_OBJECT(block), "site-decision", GINT_TO_POINTER(SITE_DECISION_DENY));
        g_signal_connect(block, "clicked", G_CALLBACK(on_site_permission_clicked), ui);
        ui->perm_reset[i] = gtk_button_new_with_label("Reset");
        g_object_set_data(G_OBJECT(ui->perm_reset[i]), "site-permission",
                          GINT_TO_POINTER((gint)permission));
        g_object_set_data(G_OBJECT(ui->perm_reset[i]), "site-decision",
                          GINT_TO_POINTER(SITE_DECISION_ASK));
        g_signal_connect(ui->perm_reset[i], "clicked", G_CALLBACK(on_site_permission_clicked), ui);
        gtk_box_append(GTK_BOX(row), name);
        gtk_box_append(GTK_BOX(row), ui->perm_state[i]);
        gtk_box_append(GTK_BOX(row), allow);
        gtk_box_append(GTK_BOX(row), block);
        gtk_box_append(GTK_BOX(row), ui->perm_reset[i]);
        gtk_box_append(GTK_BOX(box), row);
    }
    GtkWidget *reset_all = gtk_button_new_with_label("Reset All Permissions");
    gtk_widget_set_halign(reset_all, GTK_ALIGN_START);
    g_signal_connect(reset_all, "clicked", G_CALLBACK(on_site_reset_permissions), ui);
    gtk_box_append(GTK_BOX(box), reset_all);

    // Hidden rules from hides.ini.
    ui->hidden_heading = site_card_section("Hidden on this site (0)");
    gtk_box_append(GTK_BOX(box), ui->hidden_heading);
    gtk_box_append(GTK_BOX(box),
                   site_card_hint("Rules saved in ~/.config/search-linux/hides.ini. "
                                  "Edit a selector and Save, or Show Again to bring the element back."));
    ui->hidden_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(ui->hidden_list, 4);
    gtk_box_append(GTK_BOX(box), ui->hidden_list);
    ui->hidden_status = site_card_hint("");
    gtk_box_append(GTK_BOX(box), ui->hidden_status);

    // Site data.
    gtk_box_append(GTK_BOX(box), site_card_section("Site data"));
    gtk_box_append(GTK_BOX(box),
                   site_card_hint("Cookies, local storage, caches and service workers for this host."));
    GtkWidget *clear = gtk_button_new_with_label("Clear Site Data");
    gtk_widget_add_css_class(clear, "site-card-clear");
    gtk_widget_set_halign(clear, GTK_ALIGN_START);
    g_signal_connect(clear, "clicked", G_CALLBACK(on_site_clear_data), ui);
    gtk_box_append(GTK_BOX(box), clear);
    ui->data_status = site_card_hint("");
    gtk_box_append(GTK_BOX(box), ui->data_status);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(outer), scroll);
    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_margin_top(close, 8);
    gtk_widget_set_margin_bottom(close, 12);
    gtk_widget_set_margin_end(close, 12);
    g_signal_connect(close, "clicked", G_CALLBACK(on_site_card_close_clicked), win);
    gtk_box_append(GTK_BOX(outer), close);
    gtk_window_set_child(GTK_WINDOW(win), outer);

    site_card_refresh_permissions(ui);
    site_card_fill_hidden(ui);
    gtk_window_present(GTK_WINDOW(win));
}

static void open_site_card_active(App *app) {
    if (app == NULL || app->active == NULL) return;
    char *host = host_of(tab_url(app->active));
    if (host != NULL && host[0] != '\0') open_site_card(app, host);
    g_free(host);
}

static void on_site_button_clicked(GtkButton *button, gpointer data) {
    (void)button;
    open_site_card_active(data);
}

static void on_hide_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (!jsc_value_is_string(value)) return;
    char *selector = jsc_value_to_string(value);
    if (selector == NULL) return;
    g_strstrip(selector);
    char *host = host_of(tab_url(tab));
    if (host && selector[0]) {
        if (privacy_persist_hide(tab->is_private, host, selector)) {
            if (hides_add(tab->app->hides, host, selector)) apply_css_now(tab);
        } else if (tab->is_private) {
            // Kept for this tab only, never written to hides.ini.
            tab_add_private_hide(tab, host, selector);
            apply_css_now(tab);
        }
    }
    g_free(host);
    g_free(selector);
}

static void start_hide_picker(App *app) {
    if (app->active == NULL) return;
    GBytes *bytes = g_resources_lookup_data("/app/search/hide-picker.js", G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (bytes == NULL) return;
    gsize size = 0;
    const char *data = g_bytes_get_data(bytes, &size);
    char *script = g_strndup(data, size);
    g_bytes_unref(bytes);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(app->active->view), script, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(script);
    gtk_widget_grab_focus(app->active->view);
}

// ── dragging tab rows to reorder them ───────────────────────────────────────

static Tab *find_tab_by_ptr(Space *space, gpointer ptr) {
    for (guint i = 0; i < space->tabs->len; i++) {
        Tab *tab = g_ptr_array_index(space->tabs, i);
        if ((gpointer)tab == ptr) return tab;
    }
    return NULL;
}

static GdkContentProvider *on_row_drag_prepare(GtkDragSource *source, double x, double y, gpointer data) {
    (void)source;
    (void)x;
    (void)y;
    Tab *tab = data;
    char buf[32];
    g_snprintf(buf, sizeof buf, "%p", (void *)tab);
    return gdk_content_provider_new_typed(G_TYPE_STRING, buf);
}

static gboolean on_row_drop(GtkDropTarget *target, const GValue *value, double x, double y, gpointer data) {
    (void)target;
    (void)x;
    Tab *dest = data;
    if (!G_VALUE_HOLDS_STRING(value)) return FALSE;
    const char *text = g_value_get_string(value);
    if (text == NULL) return FALSE;
    gpointer ptr = NULL;
    if (sscanf(text, "%p", &ptr) != 1 || ptr == NULL) return FALSE;
    Space *space = dest->space;
    Tab *src = find_tab_by_ptr(space, ptr);
    if (src == NULL || src == dest) return FALSE;

    guint from = 0, to = 0;
    if (!g_ptr_array_find(space->tabs, src, &from) || !g_ptr_array_find(space->tabs, dest, &to)) return FALSE;
    g_ptr_array_remove_index(space->tabs, from);
    g_ptr_array_find(space->tabs, dest, &to);
    double height = (double)gtk_widget_get_height(dest->row);
    gboolean after = y > height / 2.0;
    guint insert_at = to + (after ? 1 : 0);
    g_ptr_array_insert(space->tabs, (gint)insert_at, src);

    // The rows follow the array: take them out, put them back in the new order.
    App *app = dest->app;
    for (guint i = 0; i < space->tabs->len; i++) {
        Tab *tab = g_ptr_array_index(space->tabs, i);
        g_object_ref(tab->row);
        gtk_list_box_remove(app->list, tab->row);
    }
    for (guint i = 0; i < space->tabs->len; i++) {
        Tab *tab = g_ptr_array_index(space->tabs, i);
        gtk_list_box_append(app->list, tab->row);
        g_object_unref(tab->row);
    }
    schedule_save(app);
    return TRUE;
}

// ── permission prompts ──────────────────────────────────────────────────────

static gboolean permission_kind_for(WebKitPermissionRequest *request, SitePermission *out) {
    if (G_TYPE_CHECK_INSTANCE_TYPE(request, webkit_user_media_permission_request_get_type())) {
        if (out) *out = SITE_PERMISSION_MEDIA;
        return TRUE;
    }
    if (G_TYPE_CHECK_INSTANCE_TYPE(request, webkit_notification_permission_request_get_type())) {
        if (out) *out = SITE_PERMISSION_NOTIFICATION;
        return TRUE;
    }
    return FALSE;
}

static void on_permission_answer(GtkButton *button, gpointer data) {
    gboolean allow = GPOINTER_TO_INT(data);
    GtkWidget *dlg = g_object_get_data(G_OBJECT(button), "dlg");
    WebKitPermissionRequest *request = g_object_get_data(G_OBJECT(dlg), "req");
    if (request != NULL) g_object_ref(request);
    App *app = g_object_get_data(G_OBJECT(dlg), "app");
    const char *host = g_object_get_data(G_OBJECT(dlg), "host");
    gint perm = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "perm"));
    if (app != NULL && host != NULL && host[0] != '\0' && perm >= 0 &&
        perm < SITE_PERMISSION_COUNT) {
        sites_set_permission(app->sites, host, (SitePermission)perm,
                             allow ? SITE_DECISION_ALLOW : SITE_DECISION_DENY);
    }
    // Close the dialog before answering; the request keeps its own reference.
    gtk_window_destroy(GTK_WINDOW(dlg));
    if (request != NULL) {
        if (allow) webkit_permission_request_allow(request);
        else webkit_permission_request_deny(request);
        g_object_unref(request);
    }
}

static gboolean on_permission_request(WebKitWebView *view, WebKitPermissionRequest *request, gpointer data) {
    (void)view;
    Tab *tab = data;
    App *app = tab->app;
    SitePermission kind = SITE_PERMISSION_MEDIA;
    gboolean known = permission_kind_for(request, &kind);
    gboolean pointer_lock =
        G_TYPE_CHECK_INSTANCE_TYPE(request, webkit_pointer_lock_permission_request_get_type());
    char *host = host_of(tab_url(tab));
    // Pointer lock is granted like Safari does it: only the tab in front
    // gets the mouse, and the request itself comes from the page's own user
    // gesture (WebKitGTK enforces that). A permission dialog would outlive
    // that activation and make WebKit fire pointerlockerror when answered,
    // so allow/deny here; JS reports the lock state back for Esc.
    if (pointer_lock) {
        if (tab == app->active) webkit_permission_request_allow(request);
        else webkit_permission_request_deny(request);
        g_free(host);
        return TRUE;
    }
    if (known && host != NULL && !tab->is_private) {
        SiteDecision decision = sites_permission(app->sites, host, kind);
        if (decision == SITE_DECISION_ALLOW) {
            webkit_permission_request_allow(request);
            g_free(host);
            return TRUE;
        }
        if (decision == SITE_DECISION_DENY) {
            webkit_permission_request_deny(request);
            g_free(host);
            return TRUE;
        }
    }
    const char *what = "this request";
    if (known && kind == SITE_PERMISSION_MEDIA) {
        what = "the camera and microphone";
    } else if (known && kind == SITE_PERMISSION_NOTIFICATION) {
        what = "show notifications";
    }
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Permission");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 380, -1);
    g_object_set_data_full(G_OBJECT(dlg), "req", g_object_ref(request), g_object_unref);
    g_object_set_data(G_OBJECT(dlg), "app", app);
    if (host != NULL && host[0] != '\0' && !tab->is_private)
        g_object_set_data_full(G_OBJECT(dlg), "host", g_strdup(host), g_free);
    if (known) g_object_set_data(G_OBJECT(dlg), "perm", GINT_TO_POINTER((gint)kind));
    else g_object_set_data(G_OBJECT(dlg), "perm", GINT_TO_POINTER(-1));

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    char *question = g_strdup_printf("Allow %s to use %s?",
                                     tab->name && tab->name[0] ? tab->name : "this site", what);
    GtkWidget *label = gtk_label_new(question);
    g_free(question);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);
    if (host != NULL && host[0] != '\0' && !tab->is_private && known) {
        char *remember = g_strdup_printf(
            "Your answer is remembered for %s. Reset it in Site Settings.", host);
        GtkWidget *hint = gtk_label_new(remember);
        g_free(remember);
        gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
        gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
        gtk_widget_add_css_class(hint, "hint");
        gtk_box_append(GTK_BOX(box), hint);
    }

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *deny = gtk_button_new_with_label("Deny");
    g_object_set_data(G_OBJECT(deny), "dlg", dlg);
    g_signal_connect(deny, "clicked", G_CALLBACK(on_permission_answer), GINT_TO_POINTER(0));
    GtkWidget *allow = gtk_button_new_with_label("Allow");
    g_object_set_data(G_OBJECT(allow), "dlg", dlg);
    g_signal_connect(allow, "clicked", G_CALLBACK(on_permission_answer), GINT_TO_POINTER(1));
    gtk_box_append(GTK_BOX(buttons), deny);
    gtk_box_append(GTK_BOX(buttons), allow);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_present(GTK_WINDOW(dlg));
    g_free(host);
    return TRUE;
}

// ── importing and exporting bookmarks ──────────────────────────────────────

static void on_import_file(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error) {
        g_error_free(error);
        return;
    }
    if (file == NULL) return;
    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (path == NULL) return;
    char *html = NULL;
    if (g_file_get_contents(path, &html, NULL, NULL)) {
        GPtrArray *links = importer_bookmarks_html(html);
        guint added = 0;
        for (guint i = 0; i < links->len; i++) {
            ImportedLink *link = g_ptr_array_index(links, i);
            if (bookmarks_add_in(app->bookmarks, link->url, link->title, link->folder)) added++;
        }
        importer_links_free(links);
        g_free(html);
        bookmarks_ui_refresh(app);
        if (added > 0) {
            gboolean panel_open = gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer)) &&
                                  app->panel_mode == PANEL_BOOKMARKS;
            if (!panel_open) toggle_panel(app, PANEL_BOOKMARKS);
        }
    }
    g_free(path);
}

static void start_bookmark_import(App *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import Bookmarks (HTML)");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL, on_import_file, app);
    g_object_unref(dialog);
}

typedef struct {
    App *app;
    gboolean html;
} ExportCtx;

static void export_bookmarks_to(App *app, const char *path, gboolean html) {
    GError *write_error = NULL;
    gboolean ok = html ? bookmarks_export_html(app->bookmarks, path, &write_error)
                       : bookmarks_export_file(app->bookmarks, path, &write_error);
    if (!ok) {
        g_warning("search: could not export bookmarks to %s: %s", path,
                  write_error ? write_error->message : "unknown error");
        if (write_error) g_error_free(write_error);
    } else {
        g_message("search: bookmarks exported to %s", path);
    }
}

static char *default_export_path(gboolean html) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (dir == NULL || dir[0] == '\0') dir = g_get_home_dir();
    return g_build_filename(dir, html ? "bookmarks.html" : "bookmarks.ini", NULL);
}

static void export_bookmarks_direct(App *app, gboolean html) {
    char *path = default_export_path(html);
    export_bookmarks_to(app, path, html);
    g_free(path);
}

static void on_export_file(GObject *source, GAsyncResult *res, gpointer data) {
    ExportCtx *ctx = data;
    App *app = ctx->app;
    gboolean html = ctx->html;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("search: export dialog failed: %s", error->message);
        g_error_free(error);
        g_free(ctx);
        return;
    }
    if (file != NULL) {
        char *path = g_file_get_path(file);
        g_object_unref(file);
        if (path != NULL) {
            export_bookmarks_to(app, path, html);
            g_free(path);
        }
    }
    g_free(ctx);
}

static void start_bookmark_export(App *app, gboolean html) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, html ? "Export Bookmarks (HTML)" : "Export Bookmark File");
    gtk_file_dialog_set_initial_name(dialog, html ? "bookmarks.html" : "bookmarks.ini");
    ExportCtx *ctx = g_new0(ExportCtx, 1);
    ctx->app = app;
    ctx->html = html;
    gtk_file_dialog_save(dialog, GTK_WINDOW(app->window), NULL, on_export_file, ctx);
    g_object_unref(dialog);
}

// ── welcome, What's New, unified import and export ──────────────────────────

static char *resource_text(const char *resource) {
    GBytes *bytes = g_resources_lookup_data(resource, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (bytes == NULL) return NULL;
    gsize size = 0;
    const char *data = g_bytes_get_data(bytes, &size);
    char *text = g_strndup(data, size);
    g_bytes_unref(bytes);
    return text;
}

static GtkWidget *dialog_window(App *app, const char *title, int width, int height,
                                const char *css_class) {
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), width, height);
    gtk_widget_add_css_class(win, css_class);
    gtk_widget_add_css_class(win, gtk_widget_has_css_class(app->window, "dark") ? "dark" : "light");
    return win;
}

static char *whatsnew_latest_display(void) {
    char *text = resource_text("/app/search/whatsnew.txt");
    if (text == NULL) return g_strdup("No release notes are bundled.");
    GPtrArray *sections = whatsnew_sections_parse(text);
    char *out = NULL;
    if (sections->len > 0) {
        WhatsNewSection *s = g_ptr_array_index(sections, 0);
        out = g_strdup_printf("%s — %s\n\n%s", s->version, s->title, s->body);
    } else {
        out = g_strdup(text);
    }
    whatsnew_sections_free(sections);
    g_free(text);
    return out;
}

static void welcome_mark_seen(App *app) {
    if (app == NULL || app->settings == NULL) return;
    if (!app->settings->welcomed) {
        app->settings->welcomed = TRUE;
        settings_save(app->settings);
    }
}

static gboolean on_welcome_close_request(GtkWindow *window, gpointer data) {
    (void)window;
    welcome_mark_seen(data);
    return FALSE;
}

static void on_welcome_start(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkWidget *win = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    welcome_mark_seen(app);
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
}

static void on_welcome_import(GtkButton *button, gpointer data) {
    App *app = data;
    GtkWidget *win = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    welcome_mark_seen(app);
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
    open_import_dialog(app, MIGRATION_AUTO);
}

static void on_welcome_import_passwords(GtkButton *button, gpointer data) {
    App *app = data;
    GtkWidget *win = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    welcome_mark_seen(app);
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
    open_import_dialog(app, MIGRATION_PASSWORDS_CSV);
}

static void on_welcome_settings(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    GtkWidget *win = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    welcome_mark_seen(app);
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
    open_settings(app);
}

static void open_welcome(App *app) {
    if (app == NULL) return;
    GtkWidget *win = dialog_window(app, "Welcome to Search", 660, 700, "welcome-window");
    g_signal_connect(win, "close-request", G_CALLBACK(on_welcome_close_request), app);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "welcome-box");
    GtkWidget *title = gtk_label_new("Welcome to Search");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "welcome-title");
    gtk_box_append(GTK_BOX(box), title);
    GtkWidget *intro = gtk_label_new(
        "A browser with nothing in the way: tabs down the side, spaces for separate sets of tabs, "
        "and one field. This first-run panel shows how to bring your browsing over and what is new.");
    gtk_label_set_wrap(GTK_LABEL(intro), TRUE);
    gtk_label_set_xalign(GTK_LABEL(intro), 0.0f);
    gtk_widget_add_css_class(intro, "welcome-hint");
    gtk_box_append(GTK_BOX(box), intro);

    GtkWidget *bring = gtk_label_new("Bring your browsing over");
    gtk_label_set_xalign(GTK_LABEL(bring), 0.0f);
    gtk_widget_add_css_class(bring, "welcome-section");
    gtk_box_append(GTK_BOX(box), bring);
    GtkWidget *bring_hint = gtk_label_new(
        "Import bookmarks (Netscape HTML, Chrome/Edge/Brave/Firefox JSON, Safari plist), history "
        "(Chrome/Firefox SQLite or JSON), passwords (CSV) or settings. Everything is read locally; "
        "nothing is uploaded.");
    gtk_label_set_wrap(GTK_LABEL(bring_hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(bring_hint), 0.0f);
    gtk_widget_add_css_class(bring_hint, "welcome-hint");
    gtk_box_append(GTK_BOX(box), bring_hint);
    GtkWidget *shortcuts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *import_btn = gtk_button_new_with_label("Import from Another Browser…");
    gtk_widget_add_css_class(import_btn, "suggested-action");
    g_signal_connect(import_btn, "clicked", G_CALLBACK(on_welcome_import), app);
    GtkWidget *csv_btn = gtk_button_new_with_label("Import Passwords (CSV)…");
    g_signal_connect(csv_btn, "clicked", G_CALLBACK(on_welcome_import_passwords), app);
    GtkWidget *settings_btn = gtk_button_new_with_label("Open Settings…");
    g_signal_connect(settings_btn, "clicked", G_CALLBACK(on_welcome_settings), app);
    gtk_box_append(GTK_BOX(shortcuts), import_btn);
    gtk_box_append(GTK_BOX(shortcuts), csv_btn);
    gtk_box_append(GTK_BOX(shortcuts), settings_btn);
    gtk_box_append(GTK_BOX(box), shortcuts);

    GtkWidget *wn_heading = gtk_label_new("What's New");
    gtk_label_set_xalign(GTK_LABEL(wn_heading), 0.0f);
    gtk_widget_add_css_class(wn_heading, "welcome-section");
    gtk_box_append(GTK_BOX(box), wn_heading);
    char *latest = whatsnew_latest_display();
    GtkWidget *wn_label = gtk_label_new(latest);
    g_free(latest);
    gtk_label_set_wrap(GTK_LABEL(wn_label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(wn_label), 0.0f);
    gtk_widget_add_css_class(wn_label, "whatsnew-text");
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 230);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), wn_label);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    GtkWidget *foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *note = gtk_label_new("You can reopen this panel from Help › Welcome to Search.");
    gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
    gtk_widget_set_hexpand(note, TRUE);
    gtk_widget_add_css_class(note, "welcome-hint");
    GtkWidget *start = gtk_button_new_with_label("Start Browsing");
    gtk_widget_add_css_class(start, "suggested-action");
    g_signal_connect(start, "clicked", G_CALLBACK(on_welcome_start), app);
    gtk_box_append(GTK_BOX(foot), note);
    gtk_box_append(GTK_BOX(foot), start);
    gtk_box_append(GTK_BOX(box), foot);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

static void open_whats_new(App *app) {
    GtkWidget *win = dialog_window(app, "What's New", 620, 560, "whatsnew-window");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "import-box");
    GtkWidget *title = gtk_label_new("What's New in Search");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "import-title");
    gtk_box_append(GTK_BOX(box), title);
    char *text = resource_text("/app/search/whatsnew.txt");
    GtkWidget *label = gtk_label_new(text ? text : "No release notes are bundled.");
    g_free(text);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_add_css_class(label, "whatsnew-text");
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), label);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);
    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), win);
    gtk_box_append(GTK_BOX(box), close);
    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

typedef struct {
    App *app;
    GtkWidget *window;
    GtkWidget *kind_drop;
    GtkWidget *path_entry;
    GtkWidget *status;
} ImportUi;

static void import_ui_free(gpointer data) { g_free(data); }

static void on_import_window_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    ImportUi *ui = data;
    if (ui != NULL && ui->app != NULL && ui->app->import_window == ui->window)
        ui->app->import_window = NULL;
}

typedef struct {
    GtkWidget *window; // ref held while the file chooser is open
} ImportChooseCtx;

static void on_import_choose_file(GObject *source, GAsyncResult *res, gpointer data) {
    ImportChooseCtx *ctx = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error != NULL) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("search: import file dialog failed: %s", error->message);
        g_error_free(error);
    }
    if (file != NULL) {
        char *path = g_file_get_path(file);
        g_object_unref(file);
        if (path != NULL) {
            ImportUi *ui = g_object_get_data(G_OBJECT(ctx->window), "import-ui");
            if (ui != NULL && ui->path_entry != NULL)
                gtk_editable_set_text(GTK_EDITABLE(ui->path_entry), path);
            g_free(path);
        }
    }
    g_object_unref(ctx->window);
    g_free(ctx);
}

static void on_import_choose_clicked(GtkButton *button, gpointer data) {
    (void)button;
    ImportUi *ui = data;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Choose File to Import");
    ImportChooseCtx *ctx = g_new0(ImportChooseCtx, 1);
    ctx->window = g_object_ref(ui->window);
    gtk_file_dialog_open(dialog, GTK_WINDOW(ui->window), NULL, on_import_choose_file, ctx);
    g_object_unref(dialog);
}

static void import_set_status(ImportUi *ui, const char *text) {
    if (ui != NULL && ui->status != NULL)
        gtk_label_set_text(GTK_LABEL(ui->status), text != NULL ? text : "");
}

static void import_dialog_run(ImportUi *ui) {
    App *app = ui->app;
    char *path = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(ui->path_entry))));
    if (path[0] == '\0') {
        import_set_status(ui, "Choose a file to import.");
        g_free(path);
        return;
    }
    GtkStringObject *selected = gtk_drop_down_get_selected_item(GTK_DROP_DOWN(ui->kind_drop));
    const char *selected_id = selected != NULL ? gtk_string_object_get_string(selected) : NULL;
    MigrationKind kind = migration_kind_from_id(selected_id);
    char *data = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    if (!g_file_get_contents(path, &data, &len, &read_error)) {
        char *msg = g_strdup_printf("Could not read %s: %s", path,
                                    read_error ? read_error->message : "error");
        import_set_status(ui, msg);
        g_message("search: import: %s", msg);
        g_free(msg);
        if (read_error) g_error_free(read_error);
        g_free(path);
        return;
    }
    gboolean spaces_file = FALSE;
    if (kind == MIGRATION_AUTO) {
        if (data != NULL && len < 4 * 1024 * 1024 && strstr(data, "search-spaces") != NULL &&
            strstr(data, "\"format\"") != NULL) {
            spaces_file = TRUE;
        } else {
            kind = migration_detect(path, data, len);
        }
        if (kind == MIGRATION_AUTO && !spaces_file) {
            import_set_status(ui, "Could not detect the file type. Choose a source above.");
            g_message("search: import: could not detect file type for %s", path);
            g_free(data);
            g_free(path);
            return;
        }
    }
    if (spaces_file) {
        char *msg = import_spaces_path(app, path);
        if (msg != NULL) {
            import_set_status(ui, msg);
            g_message("search: import spaces: %s", msg);
            g_free(msg);
        } else {
            import_set_status(ui, "Could not import spaces.");
        }
    } else if (migration_kind_is_bookmarks(kind)) {
        GError *error = NULL;
        GPtrArray *links = migration_bookmarks_parse(kind, path, data, len, &error);
        if (links == NULL) {
            char *msg = g_strdup_printf("Could not import bookmarks: %s",
                                        error ? error->message : "unknown error");
            import_set_status(ui, msg);
            g_message("search: import: %s", msg);
            g_free(msg);
            if (error) g_error_free(error);
        } else {
            guint added = 0;
            for (guint i = 0; i < links->len; i++) {
                ImportedLink *link = g_ptr_array_index(links, i);
                if (bookmarks_add_in(app->bookmarks, link->url, link->title, link->folder)) added++;
            }
            guint total = links->len;
            importer_links_free(links);
            bookmarks_ui_refresh(app);
            if (added > 0) {
                gboolean panel_open = gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer)) &&
                                      app->panel_mode == PANEL_BOOKMARKS;
                if (!panel_open) toggle_panel(app, PANEL_BOOKMARKS);
            }
            char *msg = g_strdup_printf("Imported %u of %u %s.", added, total,
                                        total == 1 ? "bookmark" : "bookmarks");
            import_set_status(ui, msg);
            g_message("search: import: %s (%s)", msg, path);
            g_free(msg);
        }
    } else if (migration_kind_is_history(kind)) {
        GError *error = NULL;
        GPtrArray *places = migration_history_parse(kind, path, data, len, &error);
        if (places == NULL) {
            char *msg = g_strdup_printf("Could not import history: %s",
                                        error ? error->message : "unknown error");
            import_set_status(ui, msg);
            g_message("search: import: %s", msg);
            g_free(msg);
            if (error) g_error_free(error);
        } else {
            guint n = places->len;
            const char **urls = g_new0(const char *, n + 1);
            const char **titles = g_new0(const char *, n + 1);
            gint64 *times = g_new0(gint64, n + 1);
            for (guint i = 0; i < n; i++) {
                ImportedPlace *p = g_ptr_array_index(places, i);
                urls[i] = p->url;
                titles[i] = p->title;
                times[i] = p->time > 0 ? p->time : g_get_real_time();
            }
            guint added = history_add_many(app->history, urls, titles, times, n);
            g_free(urls);
            g_free(titles);
            g_free(times);
            migration_places_free(places);
            if (app->panel_mode == PANEL_HISTORY && app->panel_rows != NULL) render_panel(app);
            char *msg = g_strdup_printf("Imported %u history %s.", added,
                                        added == 1 ? "entry" : "entries");
            import_set_status(ui, msg);
            g_message("search: import: %s (%s)", msg, path);
            g_free(msg);
        }
    } else if (migration_kind_is_passwords(kind)) {
        PasswordImport *pim = password_import_csv(data);
        int imported = 0, failed = 0;
        for (guint i = 0; i < pim->credentials->len; i++) {
            ImportedCredential *c = g_ptr_array_index(pim->credentials, i);
            if (secrets_store(app->secrets, c->origin, c->username, c->password)) imported++;
            else failed++;
        }
        GString *text = g_string_new(NULL);
        g_string_append_printf(text, "Imported %d of %d saved %s.", imported, pim->rows,
                               pim->rows == 1 ? "login" : "logins");
        if (failed > 0) g_string_append_printf(text, " %d could not be stored in the keyring.", failed);
        if (pim->errors->len > 0)
            g_string_append_printf(text, " %u %s skipped.", pim->errors->len,
                                   pim->errors->len == 1 ? "row" : "rows");
        import_set_status(ui, text->str);
        g_message("search: import: %s (%s)", text->str, path);
        g_string_free(text, TRUE);
        password_import_free(pim);
    } else if (migration_kind_is_settings(kind)) {
        GError *error = NULL;
        if (!settings_transfer_import(app->settings, app->shortcuts, data, len, &error)) {
            char *msg = g_strdup_printf("Could not import settings: %s",
                                        error ? error->message : "unknown error");
            import_set_status(ui, msg);
            g_message("search: import: %s", msg);
            g_free(msg);
            if (error) g_error_free(error);
        } else {
            settings_save(app->settings);
            shortcuts_save(app->shortcuts);
            apply_all_settings(app);
            import_set_status(ui, "Imported settings and shortcuts.");
            g_message("search: import: settings and shortcuts from %s", path);
        }
    } else {
        import_set_status(ui, "That source is not supported here.");
    }
    menu_refresh(app);
    g_free(data);
    g_free(path);
}

static void on_import_run_clicked(GtkButton *button, gpointer data) {
    (void)button;
    ImportUi *ui = data;
    if (ui != NULL) import_dialog_run(ui);
}

static void on_import_path_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    ImportUi *ui = data;
    if (ui != NULL) import_dialog_run(ui);
}

static void open_import_dialog(App *app, MigrationKind initial_kind) {
    if (app->import_window != NULL) {
        gtk_window_present(GTK_WINDOW(app->import_window));
        ImportUi *existing = g_object_get_data(G_OBJECT(app->import_window), "import-ui");
        if (existing != NULL && initial_kind != MIGRATION_AUTO) {
            for (gsize i = 0; i < migration_kind_count(); i++) {
                if (migration_kind_at(i) == initial_kind)
                    gtk_drop_down_set_selected(GTK_DROP_DOWN(existing->kind_drop), (guint)i);
            }
        }
        return;
    }
    GtkWidget *win = dialog_window(app, "Import", 640, 420, "import-window");
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    app->import_window = win;
    ImportUi *ui = g_new0(ImportUi, 1);
    ui->app = app;
    ui->window = win;
    g_object_set_data_full(G_OBJECT(win), "import-ui", ui, import_ui_free);
    g_signal_connect(win, "destroy", G_CALLBACK(on_import_window_destroy), ui);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "import-box");
    GtkWidget *title = gtk_label_new("Import from Another Browser");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_widget_add_css_class(title, "import-title");
    gtk_box_append(GTK_BOX(box), title);
    GtkWidget *hint = gtk_label_new(
        "Read bookmarks, history, passwords or settings from another browser or a Search export. "
        "The file is read locally only; nothing is uploaded.");
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_widget_add_css_class(hint, "import-hint");
    gtk_box_append(GTK_BOX(box), hint);

    GtkWidget *source_label = gtk_label_new("Source");
    gtk_label_set_xalign(GTK_LABEL(source_label), 0.0f);
    gtk_widget_add_css_class(source_label, "import-label");
    gtk_box_append(GTK_BOX(box), source_label);
    gsize nkinds = migration_kind_count();
    const char **labels = g_new0(const char *, nkinds + 1);
    for (gsize i = 0; i < nkinds; i++) labels[i] = migration_kind_label(migration_kind_at(i));
    ui->kind_drop = gtk_drop_down_new_from_strings(labels);
    g_free(labels);
    for (gsize i = 0; i < nkinds; i++) {
        if (migration_kind_at(i) == initial_kind)
            gtk_drop_down_set_selected(GTK_DROP_DOWN(ui->kind_drop), (guint)i);
    }
    gtk_box_append(GTK_BOX(box), ui->kind_drop);

    GtkWidget *file_label = gtk_label_new("File");
    gtk_label_set_xalign(GTK_LABEL(file_label), 0.0f);
    gtk_widget_add_css_class(file_label, "import-label");
    gtk_box_append(GTK_BOX(box), file_label);
    GtkWidget *file_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    ui->path_entry = gtk_entry_new();
    gtk_editable_set_width_chars(GTK_EDITABLE(ui->path_entry), 44);
    gtk_widget_set_hexpand(ui->path_entry, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui->path_entry), "/path/to/bookmarks.html");
    g_signal_connect(ui->path_entry, "activate", G_CALLBACK(on_import_path_activate), ui);
    GtkWidget *choose = gtk_button_new_with_label("Choose File…");
    g_signal_connect(choose, "clicked", G_CALLBACK(on_import_choose_clicked), ui);
    gtk_box_append(GTK_BOX(file_row), ui->path_entry);
    gtk_box_append(GTK_BOX(file_row), choose);
    gtk_box_append(GTK_BOX(box), file_row);

    GtkWidget *examples = gtk_label_new(
        "Examples: bookmarks.html, Chrome/Edge/Brave Bookmarks, Firefox bookmarks.json, "
        "Safari Bookmarks.plist, Chrome History, Firefox places.sqlite, passwords.csv, "
        "search-settings.ini.");
    gtk_label_set_wrap(GTK_LABEL(examples), TRUE);
    gtk_label_set_xalign(GTK_LABEL(examples), 0.0f);
    gtk_widget_add_css_class(examples, "import-hint");
    gtk_box_append(GTK_BOX(box), examples);

    ui->status = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(ui->status), TRUE);
    gtk_label_set_xalign(GTK_LABEL(ui->status), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(ui->status), TRUE);
    gtk_widget_add_css_class(ui->status, "import-status");
    gtk_box_append(GTK_BOX(box), ui->status);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *close = gtk_button_new_with_label("Close");
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), win);
    GtkWidget *run = gtk_button_new_with_label("Import");
    gtk_widget_add_css_class(run, "suggested-action");
    g_signal_connect(run, "clicked", G_CALLBACK(on_import_run_clicked), ui);
    gtk_box_append(GTK_BOX(buttons), close);
    gtk_box_append(GTK_BOX(buttons), run);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_set_focus(GTK_WINDOW(win), ui->path_entry);
    gtk_window_present(GTK_WINDOW(win));
}

static void on_settings_export_done(const char *path, gpointer data) {
    App *app = data;
    if (path == NULL || app == NULL) return;
    gsize len = 0;
    char *payload = settings_transfer_build(app->settings, app->shortcuts, &len);
    GError *error = NULL;
    gboolean ok = payload != NULL && g_file_set_contents(path, payload, (gssize)len, &error);
    if (!ok) {
        char *msg = g_strdup_printf("Could not export settings: %s",
                                    error ? error->message : "unknown error");
        panel_set_status(app, msg);
        g_message("search: export: %s", msg);
        g_free(msg);
        if (error) g_error_free(error);
    } else {
        char *msg = g_strdup_printf("Exported settings to %s", path);
        panel_set_status(app, msg);
        g_message("search: %s", msg);
        g_free(msg);
    }
    g_free(payload);
}

static void start_settings_export(App *app) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (dir == NULL || dir[0] == '\0') dir = g_get_home_dir();
    save_dialog_run(app, "Export Settings and Shortcuts", "search-settings.ini", dir, FALSE,
                    on_settings_export_done, app);
}

static void on_export_all_folder(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *dir = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error != NULL) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("search: export folder dialog failed: %s", error->message);
        g_error_free(error);
        return;
    }
    if (dir == NULL) return;
    char *folder = g_file_get_path(dir);
    g_object_unref(dir);
    if (folder == NULL) return;
    guint written = 0;
    char *path = g_build_filename(folder, "bookmarks.html", NULL);
    if (bookmarks_export_html(app->bookmarks, path, NULL)) written++;
    g_free(path);

    path = g_build_filename(folder, "history.html", NULL);
    char *history_html = history_export_html(app->history);
    if (g_file_set_contents(path, history_html, -1, NULL)) written++;
    g_free(history_html);
    g_free(path);

    path = g_build_filename(folder, "history.json", NULL);
    char *history_json = history_export_json(app->history);
    if (g_file_set_contents(path, history_json, -1, NULL)) written++;
    g_free(history_json);
    g_free(path);

    path = g_build_filename(folder, "spaces.json", NULL);
    Session *session = session_new();
    collect_session(app, session);
    if (spaces_export_write_file(session, profile_name_for(app, app->profile_id), path, NULL)) written++;
    session_free(session);
    g_free(path);

    path = g_build_filename(folder, "search-settings.ini", NULL);
    gsize len = 0;
    char *settings_data = settings_transfer_build(app->settings, app->shortcuts, &len);
    if (settings_data != NULL && g_file_set_contents(path, settings_data, (gssize)len, NULL)) written++;
    g_free(settings_data);
    g_free(path);

    char *msg = g_strdup_printf("Exported %u files to %s", written, folder);
    panel_set_status(app, msg);
    g_message("search: %s", msg);
    g_free(msg);
    g_free(folder);
}

static void start_export_all(App *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Everything to a Folder");
    gtk_file_dialog_select_folder(dialog, GTK_WINDOW(app->window), NULL, on_export_all_folder, app);
    g_object_unref(dialog);
}

// ── saved passwords ─────────────────────────────────────────────────────────

static void hide_fill_bar(App *app) {
    if (app->fill_revealer) gtk_revealer_set_reveal_child(GTK_REVEALER(app->fill_revealer), FALSE);
}

static void on_fill_close(GtkButton *button, gpointer data) {
    (void)button;
    hide_fill_bar(data);
}

typedef struct {
    App *app;
    Tab *tab;
    char *user;
    char *pass;
} FillChoice;

static void fill_choice_destroy(gpointer data, GClosure *closure) {
    (void)closure;
    FillChoice *c = data;
    g_free(c->user);
    g_free(c->pass);
    g_free(c);
}

static gboolean tab_still_open(App *app, Tab *tab) {
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        if (g_ptr_array_find(space->tabs, tab, NULL)) return TRUE;
    }
    return FALSE;
}

// ── page translation (Google Translate gtx endpoint, async libsoup3) ───────

typedef struct TranslateJob TranslateJob;

typedef struct {
    TranslateJob *job;
    guint work_index;
    guint chunk_index;
    SoupMessage *msg;
} TranslateTask;

typedef struct {
    char *original;
    char *prefix;
    char *core;
    char *suffix;
    GPtrArray *chunks;        // char* of core
    GPtrArray *chunk_results; // char* or NULL, parallel to chunks
    guint chunks_done;
    char *translated_core;
    gboolean done;
} TranslateWork;

struct TranslateJob {
    App *app;
    Tab *tab;
    guint gen;
    char *target;
    char *endpoint;
    gboolean use_cache;
    GPtrArray *originals; // char* from the page
    GPtrArray *works;     // TranslateWork*
    GHashTable *work_by_original; // char* key borrowed from work->original -> TranslateWork*
    GPtrArray *queue;     // TranslateTask*
    guint next_task;
    guint in_flight;
    SoupSession *session;
    gboolean failed;
    char *error;
};

typedef struct {
    App *app;
    Tab *tab;
    guint gen;
    char *target_code;
} TranslateStartCtx;

typedef struct {
    App *app;
    Tab *tab;
    guint gen;
    char *target_code;
} TranslateApplyCtx;

static void job_free(TranslateJob *job);

static void work_free(gpointer data) {
    TranslateWork *w = data;
    if (w == NULL) return;
    g_free(w->original);
    g_free(w->prefix);
    g_free(w->core);
    g_free(w->suffix);
    g_free(w->translated_core);
    if (w->chunks) g_ptr_array_free(w->chunks, TRUE);
    if (w->chunk_results) g_ptr_array_free(w->chunk_results, TRUE);
    g_free(w);
}

static void task_free(gpointer data) {
    TranslateTask *t = data;
    if (t == NULL) return;
    if (t->msg) g_object_unref(t->msg);
    g_free(t);
}

static char *work_final_text(TranslateWork *w) {
    if (w == NULL || !w->done) return NULL;
    if (w->core == NULL || w->core[0] == '\0') return g_strdup(w->original);
    return g_strconcat(w->prefix ? w->prefix : "", w->translated_core ? w->translated_core : "",
                       w->suffix ? w->suffix : "", NULL);
}

static void job_free(TranslateJob *job) {
    if (job == NULL) return;
    if (job->session) g_object_unref(job->session);
    if (job->work_by_original) g_hash_table_destroy(job->work_by_original);
    if (job->works) g_ptr_array_free(job->works, TRUE);
    if (job->queue) g_ptr_array_free(job->queue, TRUE);
    if (job->originals) g_ptr_array_free(job->originals, TRUE);
    g_free(job->target);
    g_free(job->endpoint);
    g_free(job->error);
    g_free(job);
}

static void show_translate_banner(App *app, const char *text, gboolean show_restore) {
    if (app == NULL || app->translate_revealer == NULL) return;
    gtk_label_set_text(app->translate_label, text ? text : "");
    if (app->translate_restore_button)
        gtk_widget_set_visible(app->translate_restore_button, show_restore);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->translate_revealer), TRUE);
}

static void hide_translate_banner(App *app) {
    if (app && app->translate_revealer)
        gtk_revealer_set_reveal_child(GTK_REVEALER(app->translate_revealer), FALSE);
}

static void on_translate_applied(GObject *source, GAsyncResult *res, gpointer data) {
    TranslateApplyCtx *ctx = data;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    gboolean ok = FALSE;
    if (error != NULL) {
        g_error_free(error);
    } else if (value != NULL) {
        if (jsc_value_is_boolean(value)) ok = jsc_value_to_boolean(value);
        else if (jsc_value_is_number(value)) ok = jsc_value_to_int32(value) != 0;
        g_object_unref(value);
    }
    if (tab_still_open(ctx->app, ctx->tab) && ctx->tab->translate_gen == ctx->gen) {
        Tab *tab = ctx->tab;
        if (ok) {
            tab->translated = TRUE;
            g_free(tab->translate_target);
            tab->translate_target = g_strdup(ctx->target_code);
            char *msg = g_strdup_printf("Translated to %s", translate_language_name(ctx->target_code));
            show_translate_banner(ctx->app, msg, TRUE);
            g_free(msg);
            menu_refresh(ctx->app);
        } else {
            tab->translated = FALSE;
            g_free(tab->translate_target);
            tab->translate_target = NULL;
            show_translate_banner(ctx->app,
                                  "Translation failed: the page changed before it could be translated.",
                                  FALSE);
        }
    }
    g_free(ctx->target_code);
    g_free(ctx);
}

static void job_finish_success(TranslateJob *job) {
    App *app = job->app;
    Tab *tab = job->tab;
    guint gen = job->gen;
    if (!tab_still_open(app, tab)) {
        job_free(job);
        return;
    }
    if (tab->translate_gen != gen) {
        job_free(job);
        return;
    }
    GString *json = g_string_new("[");
    for (guint i = 0; i < job->originals->len; i++) {
        const char *orig = g_ptr_array_index(job->originals, i);
        TranslateWork *w = g_hash_table_lookup(job->work_by_original, orig);
        char *final = work_final_text(w);
        char *quoted = translate_json_quote(final ? final : orig);
        if (i > 0) g_string_append_c(json, ',');
        g_string_append(json, quoted);
        g_free(quoted);
        g_free(final);
    }
    g_string_append_c(json, ']');
    char *script = g_strdup_printf(
        "(window.__searchTranslate ? window.__searchTranslate.apply(%s) : false)", json->str);
    g_string_free(json, TRUE);

    TranslateApplyCtx *ctx = g_new0(TranslateApplyCtx, 1);
    ctx->app = app;
    ctx->tab = tab;
    ctx->gen = gen;
    ctx->target_code = g_strdup(job->target);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, TRANSLATE_WORLD, NULL, NULL,
                                        on_translate_applied, ctx);
    g_free(script);
    job_free(job);
}

static void job_finish_failure(TranslateJob *job) {
    App *app = job->app;
    Tab *tab = job->tab;
    guint gen = job->gen;
    if (tab_still_open(app, tab) && tab->translate_gen == gen) {
        show_translate_banner(app, job->error ? job->error : "Translation failed.", FALSE);
    }
    job_free(job);
}

static void job_fail(TranslateJob *job, const char *message) {
    if (job == NULL || job->failed) return;
    job->failed = TRUE;
    g_free(job->error);
    job->error = g_strdup(message ? message : "Translation failed.");
    if (job->session) soup_session_abort(job->session);
    if (job->in_flight == 0) job_finish_failure(job);
}

static gboolean job_all_done(TranslateJob *job) {
    for (guint i = 0; i < job->works->len; i++) {
        TranslateWork *w = g_ptr_array_index(job->works, i);
        if (!w->done) return FALSE;
    }
    return TRUE;
}

static gboolean job_start_next(TranslateJob *job);

static void on_translate_response(GObject *source, GAsyncResult *res, gpointer data) {
    TranslateTask *task = data;
    TranslateJob *job = task->job;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &error);
    guint status = task->msg ? (guint)soup_message_get_status(task->msg) : 0;
    if (task->msg) {
        g_object_unref(task->msg);
        task->msg = NULL;
    }
    job->in_flight--;

    if (job->failed) {
        if (bytes) g_bytes_unref(bytes);
        if (error) g_error_free(error);
        if (job->in_flight == 0) job_finish_failure(job);
        return;
    }

    if (error != NULL) {
        char *msg;
        if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
            msg = g_strdup("Translation timed out. Check the network connection.");
        else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            msg = g_strdup("Translation cancelled.");
        else
            msg = g_strdup_printf("Translation failed: %s", error->message);
        g_error_free(error);
        if (bytes) g_bytes_unref(bytes);
        job_fail(job, msg);
        g_free(msg);
        return;
    }
    if (status != SOUP_STATUS_OK) {
        char *msg = g_strdup_printf("Translation failed (HTTP %u).", status);
        if (bytes) g_bytes_unref(bytes);
        job_fail(job, msg);
        g_free(msg);
        return;
    }
    gsize len = 0;
    const char *body = bytes ? g_bytes_get_data(bytes, &len) : NULL;
    GError *parse_error = NULL;
    char *translated = translate_parse_google_response(body, len, &parse_error);
    if (bytes) g_bytes_unref(bytes);
    if (parse_error != NULL) g_error_free(parse_error);
    if (translated == NULL || translated[0] == '\0') {
        g_free(translated);
        job_fail(job, "Translation failed: invalid response from the translation service.");
        return;
    }

    TranslateWork *work = g_ptr_array_index(job->works, task->work_index);
    if (task->chunk_index < work->chunk_results->len) {
        g_free(g_ptr_array_index(work->chunk_results, task->chunk_index));
        g_ptr_array_index(work->chunk_results, task->chunk_index) = translated;
    } else {
        g_free(translated);
    }
    work->chunks_done++;
    if (work->chunks_done == work->chunks->len) {
        GString *joined = g_string_new(NULL);
        for (guint i = 0; i < work->chunk_results->len; i++) {
            const char *part = g_ptr_array_index(work->chunk_results, i);
            if (part) g_string_append(joined, part);
        }
        g_free(work->translated_core);
        work->translated_core = g_string_free(joined, FALSE);
        work->done = TRUE;
        if (job->use_cache && job->app && job->app->translate_cache)
            translate_cache_insert(job->app->translate_cache, job->target, work->core, work->translated_core);
    }

    if (job_all_done(job)) {
        job_finish_success(job);
        return;
    }
    job_start_next(job);
}

static gboolean job_start_next(TranslateJob *job) {
    if (job == NULL || job->failed) return FALSE;
    if (job_all_done(job)) {
        job_finish_success(job);
        return FALSE;
    }
    while (job->in_flight < TRANSLATE_MAX_REQUESTS && job->next_task < job->queue->len) {
        TranslateTask *task = g_ptr_array_index(job->queue, job->next_task++);
        TranslateWork *work = g_ptr_array_index(job->works, task->work_index);
        const char *chunk = g_ptr_array_index(work->chunks, task->chunk_index);
        char *url = translate_build_url(job->endpoint, job->target, chunk);
        SoupMessage *msg = soup_message_new("GET", url);
        g_free(url);
        if (msg == NULL) {
            job_fail(job, "Translation failed: the configured endpoint is not a valid URL.");
            return FALSE;
        }
        task->msg = msg;
        job->in_flight++;
        soup_session_send_and_read_async(job->session, msg, G_PRIORITY_DEFAULT, NULL,
                                         on_translate_response, task);
    }
    return TRUE;
}

static void on_translate_collect(GObject *source, GAsyncResult *res, gpointer data) {
    TranslateStartCtx *ctx = data;
    App *app = ctx->app;
    Tab *tab = ctx->tab;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    if (!tab_still_open(app, tab) || tab->translate_gen != ctx->gen) {
        if (value) g_object_unref(value);
        if (error) g_error_free(error);
        g_free(ctx->target_code);
        g_free(ctx);
        return;
    }
    if (error != NULL || value == NULL || !jsc_value_is_string(value)) {
        if (error) g_error_free(error);
        if (value) g_object_unref(value);
        show_translate_banner(app, "Translation is not available on this page.", FALSE);
        g_free(ctx->target_code);
        g_free(ctx);
        return;
    }
    char *json = jsc_value_to_string(value);
    g_object_unref(value);
    GError *parse_error = NULL;
    GPtrArray *strings = translate_parse_string_array(json, strlen(json), &parse_error);
    g_free(json);
    if (parse_error != NULL) g_error_free(parse_error);
    if (strings == NULL) {
        show_translate_banner(app, "Translation failed: could not read the page text.", FALSE);
        g_free(ctx->target_code);
        g_free(ctx);
        return;
    }
    if (strings->len == 0) {
        translate_string_array_free(strings);
        show_translate_banner(app, "No text to translate on this page.", FALSE);
        g_free(ctx->target_code);
        g_free(ctx);
        return;
    }

    // collect() restores a previous translation before re-reading the page,
    // so from here the page shows its original text again.
    tab->translated = FALSE;
    g_free(tab->translate_target);
    tab->translate_target = NULL;

    TranslateJob *job = g_new0(TranslateJob, 1);
    job->app = app;
    job->tab = tab;
    job->gen = ctx->gen;
    job->target = g_strdup(ctx->target_code);
    job->endpoint = g_strdup(app->settings->translate_endpoint);
    job->use_cache = !tab->is_private;
    job->originals = strings;
    job->works = g_ptr_array_new_with_free_func(work_free);
    job->work_by_original = g_hash_table_new(g_str_hash, g_str_equal);
    job->queue = g_ptr_array_new_with_free_func(task_free);

    for (guint i = 0; i < job->originals->len; i++) {
        const char *orig = g_ptr_array_index(job->originals, i);
        if (g_hash_table_contains(job->work_by_original, orig)) continue;
        TranslateWork *w = g_new0(TranslateWork, 1);
        w->original = g_strdup(orig);
        const char *start = orig;
        while (*start && g_ascii_isspace(*start)) start++;
        const char *end = orig + strlen(orig);
        while (end > start && g_ascii_isspace(end[-1])) end--;
        w->prefix = g_strndup(orig, (gsize)(start - orig));
        w->suffix = g_strdup(end);
        w->core = g_strndup(start, (gsize)(end - start));

        g_ptr_array_add(job->works, w);
        g_hash_table_insert(job->work_by_original, w->original, w);

        if (w->core[0] == '\0') {
            w->done = TRUE;
            w->translated_core = g_strdup("");
            continue;
        }
        const char *cached = NULL;
        if (job->use_cache && app->translate_cache)
            cached = translate_cache_lookup(app->translate_cache, job->target, w->core);
        if (cached != NULL) {
            w->translated_core = g_strdup(cached);
            w->done = TRUE;
            continue;
        }
        w->chunks = translate_chunk_text(w->core, TRANSLATE_DEFAULT_CHUNK_BYTES);
        w->chunk_results = g_ptr_array_new_with_free_func(g_free);
        g_ptr_array_set_size(w->chunk_results, w->chunks->len);
        guint work_index = job->works->len - 1;
        for (guint c = 0; c < w->chunks->len; c++) {
            TranslateTask *t = g_new0(TranslateTask, 1);
            t->job = job;
            t->work_index = work_index;
            t->chunk_index = c;
            g_ptr_array_add(job->queue, t);
        }
    }

    job->session = soup_session_new();
    soup_session_set_timeout(job->session, 15);
    g_free(ctx->target_code);
    g_free(ctx);

    if (job_all_done(job)) {
        job_finish_success(job);
        return;
    }
    if (!job_start_next(job)) return;
    if (job_all_done(job)) job_finish_success(job);
}

static void start_translation(App *app, Tab *tab, const char *target) {
    if (app == NULL || tab == NULL) return;
    if (!app->settings->translate_enabled) {
        show_translate_banner(app, "Translation is disabled in Settings.", FALSE);
        return;
    }
    const char *uri = tab_url(tab);
    if (uri == NULL || g_str_has_prefix(uri, "search://")) {
        show_translate_banner(app, "This page cannot be translated.", FALSE);
        return;
    }
    if (target == NULL || target[0] == '\0') target = app->settings->translate_target;
    if (!translate_language_known(target)) target = TRANSLATE_DEFAULT_TARGET;
    guint gen = ++tab->translate_gen;
    char *status = g_strdup_printf("Translating to %s\xe2\x80\xa6", translate_language_name(target));
    show_translate_banner(app, status, FALSE);
    g_free(status);

    TranslateStartCtx *ctx = g_new0(TranslateStartCtx, 1);
    ctx->app = app;
    ctx->tab = tab;
    ctx->gen = gen;
    ctx->target_code = g_strdup(target);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view),
                                        "(window.__searchTranslate ? window.__searchTranslate.collect() : null)",
                                        -1, TRANSLATE_WORLD, NULL, NULL, on_translate_collect, ctx);
}

static void restore_translation(App *app, Tab *tab) {
    if (app == NULL || tab == NULL) return;
    if (!tab_still_open(app, tab)) return;
    tab->translate_gen++;
    tab->translated = FALSE;
    g_free(tab->translate_target);
    tab->translate_target = NULL;
    webkit_web_view_evaluate_javascript(
        WEBKIT_WEB_VIEW(tab->view),
        "(window.__searchTranslate ? window.__searchTranslate.restore() : false)", -1, TRANSLATE_WORLD,
        NULL, NULL, NULL, NULL);
    hide_translate_banner(app);
    menu_refresh(app);
}

static void on_translate_restore_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app != NULL && app->active != NULL) restore_translation(app, app->active);
}

static void on_translate_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    hide_translate_banner(data);
}

static void on_fill_clicked(GtkButton *button, gpointer data) {
    (void)button;
    FillChoice *c = data;
    App *app = c->app;
    Tab *tab = c->tab;
    if (!tab_still_open(app, tab)) return;
    char *user = js_quote(c->user);
    char *pass = js_quote(c->pass);
    char *script = g_strdup_printf("window.__searchFill && window.__searchFill(%s, %s);", user, pass);
    g_free(user);
    g_free(pass);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(script);
    hide_fill_bar(app);
    gtk_widget_grab_focus(tab->view);
}

static void clear_fill_buttons(App *app) {
    if (app->fill_buttons == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->fill_buttons)) != NULL) {
        gtk_box_remove(GTK_BOX(app->fill_buttons), child);
    }
}

static void show_fill_bar(App *app, Tab *tab) {
    if (app->fill_buttons == NULL) return;
    clear_fill_buttons(app);
    char *host = host_of(tab_url(tab));
    if (host == NULL) {
        hide_fill_bar(app);
        return;
    }
    GPtrArray *creds = secrets_list(app->secrets, host);
    g_free(host);
    if (creds->len == 0) {
        secrets_credentials_free(creds);
        hide_fill_bar(app);
        return;
    }
    gtk_label_set_text(GTK_LABEL(app->fill_label), "Sign in as");
    for (guint i = 0; i < creds->len; i++) {
        Credential *c = g_ptr_array_index(creds, i);
        GtkWidget *btn = gtk_button_new_with_label(c->username && c->username[0] ? c->username : c->origin);
        gtk_widget_add_css_class(btn, "fillbar-choice");
        gtk_widget_set_focusable(btn, TRUE);
        FillChoice *ctx = g_new0(FillChoice, 1);
        ctx->app = app;
        ctx->tab = tab;
        ctx->user = g_strdup(c->username);
        ctx->pass = g_strdup(c->password);
        g_signal_connect_data(btn, "clicked", G_CALLBACK(on_fill_clicked), ctx, fill_choice_destroy, 0);
        gtk_box_append(GTK_BOX(app->fill_buttons), btn);
    }
    secrets_credentials_free(creds);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->fill_revealer), TRUE);
}

// The tab that owns a view, or NULL once the view's tab has been closed.
// The view pointer is compared, never dereferenced.
static Tab *tab_for_view(App *app, WebKitWebView *view) {
    if (app == NULL || view == NULL) return NULL;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (tab->view == GTK_WIDGET(view)) return tab;
        }
    }
    return NULL;
}

typedef struct {
    App *app;
    WebKitWebView *view;
    char *code;
} OtpChoice;

static void otp_choice_destroy(gpointer data, GClosure *closure) {
    (void)closure;
    OtpChoice *c = data;
    if (c == NULL) return;
    if (c->view != NULL) g_object_unref(c->view);
    g_free(c->code);
    g_free(c);
}

static void on_otp_fill_clicked(GtkButton *button, gpointer data) {
    (void)button;
    OtpChoice *c = data;
    App *app = c->app;
    Tab *tab = tab_for_view(app, c->view);
    if (tab != NULL && tab == app->active) {
        char *code = js_quote(c->code);
        char *script = g_strdup_printf("window.__searchFillOtp && window.__searchFillOtp(%s);", code);
        g_free(code);
        webkit_web_view_evaluate_javascript(c->view, script, -1, NULL, NULL, NULL, NULL, NULL);
        g_free(script);
        hide_fill_bar(app);
        gtk_widget_grab_focus(GTK_WIDGET(c->view));
    }
}

static void show_otp_bar(App *app, WebKitWebView *view, const char *code) {
    if (app->fill_buttons == NULL || code == NULL) return;
    clear_fill_buttons(app);
    gtk_label_set_text(GTK_LABEL(app->fill_label), "Verification code from clipboard");
    char *label = g_strdup_printf("Use %s", code);
    GtkWidget *btn = gtk_button_new_with_label(label);
    g_free(label);
    gtk_widget_add_css_class(btn, "fillbar-choice");
    gtk_widget_set_focusable(btn, TRUE);
    gtk_widget_set_tooltip_text(btn, "Fill this code into the focused field");
    OtpChoice *ctx = g_new0(OtpChoice, 1);
    ctx->app = app;
    ctx->view = WEBKIT_WEB_VIEW(g_object_ref(view));
    ctx->code = g_strdup(code);
    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_otp_fill_clicked), ctx, otp_choice_destroy, 0);
    gtk_box_append(GTK_BOX(app->fill_buttons), btn);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->fill_revealer), TRUE);
}

typedef struct {
    App *app;
    WebKitWebView *view;
    char *uri;
} OtpClipboardCtx;

static void on_otp_clipboard_text(GObject *source, GAsyncResult *res, gpointer data) {
    OtpClipboardCtx *ctx = data;
    GError *error = NULL;
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &error);
    if (error != NULL) g_error_free(error);
    Tab *tab = tab_for_view(ctx->app, ctx->view);
    if (text != NULL && tab != NULL && tab == ctx->app->active &&
        g_strcmp0(tab_url(tab), ctx->uri) == 0) {
        char *code = password_otp_from_text(text);
        if (code != NULL) {
            show_otp_bar(ctx->app, ctx->view, code);
            g_free(code);
        }
    }
    g_free(text);
    g_free(ctx->uri);
    g_object_unref(ctx->view);
    g_free(ctx);
}

// A one-time-code field was focused: read the clipboard, and if it holds an
// unambiguous code, offer it in the bar. Nothing is filled until clicked.
static void offer_otp_from_clipboard(App *app, Tab *tab) {
    if (!privacy_offer_passwords(tab->is_private)) return;
    char *host = host_of(tab_url(tab));
    gboolean has_host = host != NULL;
    g_free(host);
    if (!has_host || tab->view == NULL) return;
    GdkClipboard *clipboard = gtk_widget_get_clipboard(tab->view);
    if (clipboard == NULL) return;
    OtpClipboardCtx *ctx = g_new0(OtpClipboardCtx, 1);
    ctx->app = app;
    ctx->view = WEBKIT_WEB_VIEW(g_object_ref(tab->view));
    ctx->uri = g_strdup(tab_url(tab));
    gdk_clipboard_read_text_async(clipboard, NULL, on_otp_clipboard_text, ctx);
}

// ── saved addresses and payment cards: suggestion bar (click-only) ─────────

typedef struct {
    App *app;
    Tab *tab;
    gboolean card;
    char *json;
} AutofillChoice;

static void autofill_choice_destroy(gpointer data, GClosure *closure) {
    (void)closure;
    AutofillChoice *c = data;
    g_free(c->json);
    g_free(c);
}

static void on_autofill_clicked(GtkButton *button, gpointer data) {
    (void)button;
    AutofillChoice *c = data;
    App *app = c->app;
    Tab *tab = c->tab;
    if (!tab_still_open(app, tab) || !privacy_offer_autofill(tab->is_private)) return;
    char *quoted = js_quote(c->json);
    char *script = g_strdup_printf("window.__searchAutofill && window.__searchAutofill.%s(%s);",
                                   c->card ? "fillCard" : "fillAddress", quoted);
    g_free(quoted);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(script);
    hide_fill_bar(app);
    gtk_widget_grab_focus(tab->view);
}

static void show_autofill_bar(App *app, Tab *tab, const char *kind) {
    if (app == NULL || tab == NULL || app->fill_buttons == NULL) return;
    if (!privacy_offer_autofill(tab->is_private)) {
        hide_fill_bar(app);
        return;
    }
    gboolean card = g_strcmp0(kind, "card") == 0;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->fill_buttons)) != NULL) {
        gtk_box_remove(GTK_BOX(app->fill_buttons), child);
    }
    GPtrArray *items = card ? autofill_secrets_list_cards(app->autofill)
                            : autofill_secrets_list_addresses(app->autofill);
    if (items->len == 0) {
        g_ptr_array_unref(items);
        hide_fill_bar(app);
        return;
    }
    gtk_label_set_text(GTK_LABEL(app->fill_label), card ? "Saved payment cards" : "Saved addresses");
    for (guint i = 0; i < items->len; i++) {
        char *label = NULL;
        char *json = NULL;
        if (card) {
            AutofillCard *entry = g_ptr_array_index(items, i);
            char *mask = autofill_card_mask(entry->number);
            const char *brand = entry->brand && entry->brand[0] ? entry->brand : "Card";
            label = g_strdup_printf("%s %s", brand, mask);
            g_free(mask);
            json = autofill_card_to_json(entry);
        } else {
            AutofillAddress *entry = g_ptr_array_index(items, i);
            const char *name = entry->name && entry->name[0] ? entry->name : entry->street;
            if (entry->city && entry->city[0])
                label = g_strdup_printf("%s — %s", name ? name : "Address", entry->city);
            else
                label = g_strdup(name ? name : "Address");
            json = autofill_address_to_json(entry);
        }
        GtkWidget *btn = gtk_button_new_with_label(label);
        gtk_widget_add_css_class(btn, "fillbar-choice");
        gtk_widget_set_focusable(btn, TRUE);
        AutofillChoice *ctx = g_new0(AutofillChoice, 1);
        ctx->app = app;
        ctx->tab = tab;
        ctx->card = card;
        ctx->json = json;
        g_signal_connect_data(btn, "clicked", G_CALLBACK(on_autofill_clicked), ctx,
                              autofill_choice_destroy, 0);
        gtk_box_append(GTK_BOX(app->fill_buttons), btn);
        g_free(label);
    }
    g_ptr_array_unref(items);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->fill_revealer), TRUE);
}

typedef struct {
    App *app;
    char *host;
    char *user;
    char *pass;
    GtkWidget *window;
} SavePromptCtx;

static void save_prompt_free(gpointer data) {
    SavePromptCtx *ctx = data;
    g_free(ctx->host);
    g_free(ctx->user);
    g_free(ctx->pass);
    g_free(ctx);
}

static void on_save_prompt_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
}

static void on_save_password(GtkButton *button, gpointer data) {
    SavePromptCtx *ctx = data;
    (void)button;
    secrets_store(ctx->app->secrets, ctx->host, ctx->user, ctx->pass);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_skip_password(GtkButton *button, gpointer data) {
    SavePromptCtx *ctx = data;
    (void)button;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void show_save_prompt(App *app, const char *host, const char *username, const char *password) {
    SavePromptCtx *ctx = g_new0(SavePromptCtx, 1);
    ctx->app = app;
    ctx->host = g_strdup(host);
    ctx->user = g_strdup(username ? username : "");
    ctx->pass = g_strdup(password);
    ctx->window = gtk_window_new();
    g_object_set_data_full(G_OBJECT(ctx->window), "ctx", ctx, save_prompt_free);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_save_prompt_destroy), NULL);
    gtk_window_set_title(GTK_WINDOW(ctx->window), "Save Password");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 380, -1);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    char *question = g_strdup_printf("Save the password for %s?", host);
    GtkWidget *label = gtk_label_new(question);
    g_free(question);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_append(GTK_BOX(box), label);
    if (username && username[0]) {
        char *who = g_strdup_printf("Username: %s", username);
        GtkWidget *sub = gtk_label_new(who);
        g_free(who);
        gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
        gtk_widget_add_css_class(sub, "settings-row");
        gtk_box_append(GTK_BOX(box), sub);
    }

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *skip = gtk_button_new_with_label("Not Now");
    g_object_set_data(G_OBJECT(skip), "ctx", ctx);
    g_signal_connect(skip, "clicked", G_CALLBACK(on_skip_password), ctx);
    GtkWidget *save = gtk_button_new_with_label("Save");
    g_object_set_data(G_OBJECT(save), "ctx", ctx);
    g_signal_connect(save, "clicked", G_CALLBACK(on_save_password), ctx);
    gtk_box_append(GTK_BOX(buttons), skip);
    gtk_box_append(GTK_BOX(buttons), save);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
}

static char *jsc_string_prop(JSCValue *obj, const char *name) {
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return NULL;
    if (!jsc_value_is_string(v)) {
        g_object_unref(v);
        return NULL;
    }
    char *s = jsc_value_to_string(v);
    g_object_unref(v);
    return s;
}

static gboolean jsc_bool_prop(JSCValue *obj, const char *name, gboolean fallback) {
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return fallback;
    gboolean b = jsc_value_is_boolean(v) ? jsc_value_to_boolean(v) : fallback;
    g_object_unref(v);
    return b;
}

// ── AI side panel: read the page, ask the endpoint, render the answer ───────

struct AiChat {
    App *app;
    Tab *tab;
    AiAskKind mode;
    AiPageRead *read;
    char *fence;
    GPtrArray *messages; // AiMessage*
    AiStream *stream;
    GString *transcript;
    GString *current_answer;
    glong answer_chars;
    gboolean busy;
    gboolean reading;
};

typedef struct {
    App *app;
    Tab *tab;
    AiAskKind ask;
} AiReadCtx;

static void ai_status(AiChat *chat, const char *text) {
    if (chat == NULL || chat->app == NULL || chat->app->ai_chat != chat) return;
    if (chat->app->ai_panel_status != NULL)
        gtk_label_set_text(chat->app->ai_panel_status, text ? text : "");
}

static void ai_update_busy(AiChat *chat) {
    if (chat == NULL || chat->app == NULL || chat->app->ai_chat != chat) return;
    App *app = chat->app;
    gboolean active = chat->busy && chat->stream != NULL;
    if (app->ai_send_button) gtk_widget_set_sensitive(app->ai_send_button, !chat->busy && chat->read != NULL);
    if (app->ai_question_entry)
        gtk_widget_set_sensitive(GTK_WIDGET(app->ai_question_entry), !chat->busy && chat->read != NULL);
    if (app->ai_stop_button) gtk_widget_set_visible(app->ai_stop_button, active);
    if (app->ai_input_row)
        gtk_widget_set_visible(app->ai_input_row, chat->read != NULL);
}

static void ai_update_answer(AiChat *chat) {
    if (chat == NULL || chat->app == NULL || chat->app->ai_chat != chat) return;
    App *app = chat->app;
    if (app->ai_answer_label != NULL)
        gtk_label_set_text(app->ai_answer_label, chat->transcript ? chat->transcript->str : "");
}

static void ai_chat_free(AiChat *chat) {
    if (chat == NULL) return;
    if (chat->stream != NULL) {
        ai_stream_cancel(chat->stream);
        ai_stream_unref(chat->stream);
        chat->stream = NULL;
    }
    if (chat->read != NULL) ai_page_read_free(chat->read);
    g_free(chat->fence);
    if (chat->messages != NULL) g_ptr_array_free(chat->messages, TRUE);
    if (chat->transcript != NULL) g_string_free(chat->transcript, TRUE);
    if (chat->current_answer != NULL) g_string_free(chat->current_answer, TRUE);
    g_free(chat);
}

static void close_ai_panel(App *app) {
    if (app == NULL) return;
    if (app->ai_chat != NULL) {
        AiChat *chat = app->ai_chat;
        app->ai_chat = NULL;
        ai_chat_free(chat);
    }
    if (app->ai_panel_revealer != NULL)
        gtk_revealer_set_reveal_child(GTK_REVEALER(app->ai_panel_revealer), FALSE);
    if (app->ai_panel_status != NULL) gtk_label_set_text(app->ai_panel_status, "");
    if (app->ai_answer_label != NULL) gtk_label_set_text(app->ai_answer_label, "");
}

static void on_ai_piece(const char *piece, gpointer data) {
    AiChat *chat = data;
    if (chat == NULL || chat->app == NULL || chat->app->ai_chat != chat || piece == NULL) return;
    if (chat->answer_chars >= AI_ANSWER_LIMIT) return;
    glong chars = g_utf8_strlen(piece, -1);
    glong remaining = AI_ANSWER_LIMIT - chat->answer_chars;
    char *owned = NULL;
    if (chars > remaining) {
        const char *end = g_utf8_offset_to_pointer(piece, remaining);
        owned = g_strndup(piece, (gsize)(end - piece));
        piece = owned;
        chars = remaining;
    }
    g_string_append(chat->transcript, piece);
    g_string_append(chat->current_answer, piece);
    chat->answer_chars += chars;
    ai_update_answer(chat);
    g_free(owned);
}

static void on_ai_done(const char *error, gpointer data) {
    AiChat *chat = data;
    if (chat == NULL || chat->app == NULL) return;
    App *app = chat->app;
    if (app->ai_chat != chat) return;
    chat->busy = FALSE;
    if (chat->stream != NULL) {
        ai_stream_unref(chat->stream);
        chat->stream = NULL;
    }
    if (error != NULL) {
        char *msg = g_strdup_printf("AI error: %s", error);
        ai_status(chat, msg);
        g_free(msg);
        // A question that got no answer isn't part of what follows.
        if (chat->current_answer->len == 0 && chat->messages->len > 0) {
            AiMessage *last = g_ptr_array_index(chat->messages, chat->messages->len - 1);
            if (last != NULL && g_strcmp0(last->role, "user") == 0)
                g_ptr_array_remove_index(chat->messages, chat->messages->len - 1);
        }
    } else {
        if (chat->current_answer->len > 0)
            g_ptr_array_add(chat->messages, ai_message_new("assistant", chat->current_answer->str));
        char *id = ai_endpoint_id(app->settings->ai_endpoint);
        char *place = g_strdup_printf("Answer from %s \xc2\xb7 %s \xc2\xb7 may be wrong",
                                      (app->settings->ai_model && app->settings->ai_model[0])
                                          ? app->settings->ai_model
                                          : AI_DEFAULT_MODEL,
                                      id ? id : "endpoint");
        if (chat->read != NULL && chat->read->addressed) {
            char *note = g_strdup_printf("The page has text addressed to an AI. %s", place);
            ai_status(chat, note);
            g_free(note);
        } else {
            ai_status(chat, place);
        }
        g_free(place);
        g_free(id);
    }
    g_string_truncate(chat->current_answer, 0);
    chat->answer_chars = 0;
    ai_update_busy(chat);
}

static void ai_send_request(AiChat *chat, const char *question, AiAskKind ask) {
    if (chat == NULL || chat->app == NULL || chat->app->ai_chat != chat) return;
    App *app = chat->app;
    if (chat->busy || chat->read == NULL) return;
    const char *q = (question && question[0]) ? question : NULL;
    if (chat->messages->len == 0) {
        if (ask == AI_ASK_QUESTION && q == NULL) return;
        char *opening = ai_opening_prompt(chat->read, ask, q, chat->fence);
        if (opening == NULL) return;
        g_ptr_array_add(chat->messages, ai_message_new("user", opening));
        g_free(opening);
    } else {
        if (q == NULL) return;
        g_ptr_array_add(chat->messages, ai_message_new("user", q));
        g_string_append_printf(chat->transcript, "%s> %s\n\n",
                               chat->transcript->len > 0 ? "\n" : "", q);
    }
    chat->busy = TRUE;
    g_string_truncate(chat->current_answer, 0);
    chat->answer_chars = 0;
    char *model_status = g_strdup_printf("Asking %s\xe2\x80\xa6",
                                         (app->settings->ai_model && app->settings->ai_model[0])
                                             ? app->settings->ai_model
                                             : AI_DEFAULT_MODEL);
    ai_status(chat, model_status);
    g_free(model_status);
    ai_update_busy(chat);

    char *json = ai_build_request_json(app->settings->ai_model, ai_system_prompt(), chat->messages, TRUE);
    char *key = ai_secrets_lookup(app->ai_secrets, app->settings->ai_endpoint);
    chat->stream = ai_stream_start(app->settings->ai_endpoint, json, key, on_ai_piece, on_ai_done, chat);
    if (key != NULL) ai_secrets_key_free(key);
    g_free(json);
    ai_update_busy(chat);
}

static GPtrArray *ai_links_from_value(JSCValue *value) {
    GPtrArray *links = g_ptr_array_new_with_free_func(g_free);
    JSCValue *array = jsc_value_object_get_property(value, "links");
    if (array == NULL) return links;
    if (jsc_value_is_array(array)) {
        JSCValue *length = jsc_value_object_get_property(array, "length");
        int count = (length != NULL && jsc_value_is_number(length)) ? jsc_value_to_int32(length) : 0;
        if (length != NULL) g_object_unref(length);
        for (int i = 0; i < count && i < 400; i++) {
            JSCValue *item = jsc_value_object_get_property_at_index(array, (guint)i);
            if (item == NULL) continue;
            if (jsc_value_is_string(item)) {
                char *s = jsc_value_to_string(item);
                if (s != NULL) g_ptr_array_add(links, s);
            }
            g_object_unref(item);
        }
    }
    g_object_unref(array);
    return links;
}

static void on_ai_page_read(GObject *source, GAsyncResult *res, gpointer data) {
    AiReadCtx *ctx = data;
    App *app = ctx->app;
    Tab *tab = ctx->tab;
    GError *error = NULL;
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, &error);
    if (error != NULL) g_error_free(error);
    if (app == NULL || app->ai_chat == NULL || app->ai_chat->tab != tab || !tab_still_open(app, tab)) {
        if (value != NULL) g_object_unref(value);
        g_free(ctx);
        return;
    }
    AiChat *chat = app->ai_chat;
    chat->reading = FALSE;
    if (value == NULL || !jsc_value_is_object(value)) {
        ai_status(chat, "There's nothing on this page to read.");
        chat->busy = FALSE;
        ai_update_busy(chat);
        if (value != NULL) g_object_unref(value);
        g_free(ctx);
        return;
    }
    char *title = jsc_string_prop(value, "title");
    char *text = jsc_string_prop(value, "text");
    GPtrArray *links = ai_links_from_value(value);
    g_object_unref(value);
    char *trimmed = g_strstrip(g_strdup(text ? text : ""));
    g_free(text);
    if (trimmed[0] == '\0') {
        ai_status(chat, "There's nothing on this page to read.");
        g_free(trimmed);
        g_free(title);
        if (links != NULL) g_ptr_array_free(links, TRUE);
        chat->busy = FALSE;
        ai_update_busy(chat);
        g_free(ctx);
        return;
    }
    const char *uri = tab_url(tab);
    if (title == NULL || title[0] == '\0') {
        g_free(title);
        title = g_strdup(tab->name ? tab->name : "");
    }
    chat->read = ai_page_read_new(title, uri ? uri : "", trimmed, links);
    if (links != NULL) g_ptr_array_free(links, TRUE);
    g_free(title);
    g_free(trimmed);
    chat->fence = ai_new_fence();
    chat->messages = ai_messages_new();
    chat->busy = FALSE;
    if (ctx->ask == AI_ASK_QUESTION) {
        ai_status(chat, "Ask a question about this page.");
        ai_update_busy(chat);
        if (app->ai_question_entry != NULL) gtk_widget_grab_focus(GTK_WIDGET(app->ai_question_entry));
    } else {
        ai_send_request(chat, NULL, ctx->ask);
    }
    g_free(ctx);
}

static void ai_show_panel(App *app) {
    if (app != NULL && app->ai_panel_revealer != NULL)
        gtk_revealer_set_reveal_child(GTK_REVEALER(app->ai_panel_revealer), TRUE);
}

static void ai_start(App *app, Tab *tab, AiAskKind ask) {
    if (app == NULL) return;
    if (!app->settings->ai_enabled) {
        open_settings_on(app, "ai");
        return;
    }
    // Asking again on the page a conversation is already about continues it.
    if (ask == AI_ASK_QUESTION && app->ai_chat != NULL && app->ai_chat->tab == tab &&
        app->ai_chat->read != NULL) {
        ai_show_panel(app);
        if (app->ai_question_entry != NULL) gtk_widget_grab_focus(GTK_WIDGET(app->ai_question_entry));
        return;
    }
    close_ai_panel(app);
    AiChat *chat = g_new0(AiChat, 1);
    chat->app = app;
    chat->tab = tab;
    chat->mode = ask;
    chat->transcript = g_string_new(NULL);
    chat->current_answer = g_string_new(NULL);
    app->ai_chat = chat;
    const char *heading = ask == AI_ASK_SUMMARY ? "Summary"
                          : ask == AI_ASK_DRAFT ? "Draft from Page"
                                                : "Ask about this page";
    if (app->ai_panel_title != NULL) gtk_label_set_text(GTK_LABEL(app->ai_panel_title), heading);
    if (app->ai_answer_label != NULL) gtk_label_set_text(app->ai_answer_label, "");
    if (app->ai_question_entry != NULL) gtk_editable_set_text(GTK_EDITABLE(app->ai_question_entry), "");
    ai_show_panel(app);
    if (tab == NULL || tab->view == NULL || !is_web_uri(tab_url(tab))) {
        ai_status(chat, "AI works on web pages.");
        chat->busy = FALSE;
        ai_update_busy(chat);
        return;
    }
    if (tab->is_private) {
        ai_status(chat, "AI is not available in private tabs.");
        chat->busy = FALSE;
        ai_update_busy(chat);
        return;
    }
    if (!ai_url_allowed(ai_chat_url(app->settings->ai_endpoint))) {
        ai_status(chat, "The AI endpoint must use https, or http on this machine. Fix it in Settings \xe2\x80\xba AI.");
        chat->busy = FALSE;
        ai_update_busy(chat);
        return;
    }
    if (app->ai_js == NULL) {
        ai_status(chat, "The page reader is missing.");
        chat->busy = FALSE;
        ai_update_busy(chat);
        return;
    }
    chat->reading = TRUE;
    chat->busy = TRUE;
    ai_status(chat, "Reading page\xe2\x80\xa6");
    ai_update_busy(chat);
    AiReadCtx *rctx = g_new0(AiReadCtx, 1);
    rctx->app = app;
    rctx->tab = tab;
    rctx->ask = ask;
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), app->ai_js, -1, AI_WORLD, NULL, NULL,
                                        on_ai_page_read, rctx);
}

static void ai_submit_question(App *app) {
    if (app == NULL || app->ai_chat == NULL || app->ai_question_entry == NULL) return;
    AiChat *chat = app->ai_chat;
    if (chat->busy || chat->read == NULL) return;
    char *question = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(app->ai_question_entry))));
    if (question[0] == '\0') {
        g_free(question);
        return;
    }
    gtk_editable_set_text(GTK_EDITABLE(app->ai_question_entry), "");
    ai_send_request(chat, question, AI_ASK_QUESTION);
    g_free(question);
}

static void on_ai_question_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    ai_submit_question(data);
}

static void on_ai_send_clicked(GtkButton *button, gpointer data) {
    (void)button;
    ai_submit_question(data);
}

static void on_ai_stop_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    AiChat *chat = app ? app->ai_chat : NULL;
    if (chat == NULL) return;
    if (chat->stream != NULL) {
        ai_stream_cancel(chat->stream);
        ai_stream_unref(chat->stream);
        chat->stream = NULL;
    }
    chat->busy = FALSE;
    ai_status(chat, "Stopped.");
    ai_update_busy(chat);
}

static void on_ai_panel_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    close_ai_panel(data);
}

static void ai_forget_tab(App *app, Tab *tab) {
    if (app != NULL && app->ai_chat != NULL && app->ai_chat->tab == tab) close_ai_panel(app);
}

static void on_media_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (tab == NULL || tab->app == NULL || value == NULL || !jsc_value_is_object(value)) return;
    gboolean active = jsc_bool_prop(value, "active", FALSE);
    gboolean playing = jsc_bool_prop(value, "playing", FALSE);
    gboolean muted = jsc_bool_prop(value, "muted", FALSE);
    char *title = jsc_string_prop(value, "title");
    if (title == NULL) title = g_strdup("");
    gboolean changed = active != tab->media_active || playing != tab->media_playing ||
                       muted != tab->media_muted || g_strcmp0(title, tab->media_title) != 0;
    if (changed) {
        tab->media_active = active;
        tab->media_playing = playing;
        tab->media_muted = muted;
        g_free(tab->media_title);
        tab->media_title = g_steal_pointer(&title);
        rebuild_media_panel(tab->app);
    }
    g_free(title);
}

static void on_login_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (!privacy_offer_passwords(tab->is_private)) return;
    App *app = tab->app;
    char *type = jsc_string_prop(value, "type");
    if (type == NULL) return;
    if (strcmp(type, "focus") == 0) {
        show_fill_bar(app, tab);
    } else if (strcmp(type, "otp") == 0) {
        offer_otp_from_clipboard(app, tab);
    } else if (strcmp(type, "submit") == 0) {
        char *username = jsc_string_prop(value, "username");
        char *password = jsc_string_prop(value, "password");
        char *host = host_of(tab_url(tab));
        if (host && password && password[0]) {
            GPtrArray *creds = secrets_list(app->secrets, host);
            gboolean exists = FALSE;
            for (guint i = 0; i < creds->len; i++) {
                Credential *c = g_ptr_array_index(creds, i);
                if (g_strcmp0(c->username, username ? username : "") == 0 &&
                    g_strcmp0(c->password, password) == 0) {
                    exists = TRUE;
                    break;
                }
            }
            secrets_credentials_free(creds);
            char *sig = g_strdup_printf("%s\n%s", username ? username : "", password);
            if (!exists && g_strcmp0(tab->last_prompt, sig) != 0) {
                g_free(tab->last_prompt);
                tab->last_prompt = g_strdup(sig);
                show_save_prompt(app, host, username ? username : "", password);
            }
            g_free(sig);
        }
        g_free(host);
        g_free(username);
        g_free(password);
    }
    g_free(type);
}

static void on_autofill_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (tab == NULL || !privacy_offer_autofill(tab->is_private)) return;
    App *app = tab->app;
    char *type = jsc_string_prop(value, "type");
    if (type == NULL) return;
    if (strcmp(type, "focus") == 0) {
        char *kind = jsc_string_prop(value, "kind");
        if (kind != NULL && (strcmp(kind, "address") == 0 || strcmp(kind, "card") == 0)) {
            if (app->active == tab) show_autofill_bar(app, tab, kind);
        }
        g_free(kind);
    }
    g_free(type);
}

// ── proxy ───────────────────────────────────────────────────────────────────

static void apply_proxy(App *app) {
    WebKitNetworkSession *session = webkit_network_session_get_default();
    char *proxy = g_strstrip(g_strdup(app->settings->proxy ? app->settings->proxy : ""));
    if (proxy[0] == '\0') {
        webkit_network_session_set_proxy_settings(session, WEBKIT_NETWORK_PROXY_MODE_DEFAULT, NULL);
    } else {
        WebKitNetworkProxySettings *settings = webkit_network_proxy_settings_new(proxy, NULL);
        webkit_network_session_set_proxy_settings(session, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, settings);
        webkit_network_proxy_settings_free(settings);
    }
    if (app->suggest != NULL) suggest_client_set_proxy(app->suggest, proxy);
    g_free(proxy);
}

static void on_proxy_changed(GtkEditable *editable, gpointer data) {
    App *app = data;
    g_free(app->settings->proxy);
    app->settings->proxy = g_strdup(gtk_editable_get_text(editable));
    settings_save(app->settings);
}

static void on_proxy_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    apply_proxy(data);
}

// ── HTTP authentication, proxy auth, client certificates ────────────────────

typedef struct {
    App *app;
    Tab *tab;
    char *key;
    HttpAuthSpace *space;
    GPtrArray *requests; // WebKitAuthenticationRequest*, one per waiting challenge
    GtkWidget *window;
    GtkWidget *user_entry;
    GtkWidget *pass_entry;
    GtkWidget *remember_check;
    gboolean can_persist;
    gboolean handled;
} AuthPrompt;

static void auth_prompt_answer(AuthPrompt *prompt, gboolean accepted);

static void auth_prompt_free(gpointer data) {
    AuthPrompt *prompt = data;
    if (prompt == NULL) return;
    if (!prompt->handled) {
        prompt->handled = TRUE;
        for (guint i = 0; i < prompt->requests->len; i++) {
            WebKitAuthenticationRequest *req = g_ptr_array_index(prompt->requests, i);
            webkit_authentication_request_authenticate(req, NULL);
        }
    }
    if (prompt->app != NULL && prompt->app->auth_prompts != NULL && prompt->key != NULL) {
        AuthPrompt *cur = g_hash_table_lookup(prompt->app->auth_prompts, prompt->key);
        if (cur == prompt) g_hash_table_remove(prompt->app->auth_prompts, prompt->key);
    }
    for (guint i = 0; i < prompt->requests->len; i++) {
        WebKitAuthenticationRequest *req = g_ptr_array_index(prompt->requests, i);
        g_object_unref(req);
    }
    g_ptr_array_unref(prompt->requests);
    http_auth_space_free(prompt->space);
    g_free(prompt->key);
    g_free(prompt);
}

static void on_auth_cancel_clicked(GtkButton *button, gpointer data) {
    (void)button;
    auth_prompt_answer(data, FALSE);
}

static void on_auth_submit_clicked(GtkButton *button, gpointer data) {
    (void)button;
    auth_prompt_answer(data, TRUE);
}

static gboolean on_auth_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                    GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape) {
        auth_prompt_answer(data, FALSE);
        return TRUE;
    }
    return FALSE;
}

static void auth_prompt_answer(AuthPrompt *prompt, gboolean accepted) {
    if (prompt == NULL || prompt->handled) return;
    prompt->handled = TRUE;
    App *app = prompt->app;
    if (app != NULL && app->auth_prompts != NULL && prompt->key != NULL) {
        AuthPrompt *cur = g_hash_table_lookup(app->auth_prompts, prompt->key);
        if (cur == prompt) g_hash_table_remove(app->auth_prompts, prompt->key);
    }
    char *origin = http_auth_origin(prompt->space);
    if (accepted) {
        char *user = g_strdup(gtk_editable_get_text(GTK_EDITABLE(prompt->user_entry)));
        char *pass = g_strdup(gtk_editable_get_text(GTK_EDITABLE(prompt->pass_entry)));
        gboolean remember = gtk_check_button_get_active(GTK_CHECK_BUTTON(prompt->remember_check));
        if (app != NULL && app->auth_vault != NULL && prompt->can_persist)
            http_auth_submit(app->auth_vault, prompt->space, user, pass, remember, TRUE);
        WebKitCredential *credential =
            webkit_credential_new(user, pass, WEBKIT_CREDENTIAL_PERSISTENCE_FOR_SESSION);
        for (guint i = 0; i < prompt->requests->len; i++) {
            WebKitAuthenticationRequest *req = g_ptr_array_index(prompt->requests, i);
            webkit_authentication_request_authenticate(req, credential);
        }
        webkit_credential_free(credential);
        g_message("search: auth submitted origin=%s remember=%d", origin, remember ? 1 : 0);
        g_free(user);
        g_free(pass);
    } else {
        for (guint i = 0; i < prompt->requests->len; i++) {
            WebKitAuthenticationRequest *req = g_ptr_array_index(prompt->requests, i);
            webkit_authentication_request_authenticate(req, NULL);
        }
        g_message("search: auth cancelled origin=%s", origin);
    }
    g_free(origin);
    if (prompt->window != NULL) {
        GtkWidget *window = prompt->window;
        prompt->window = NULL;
        gtk_window_destroy(GTK_WINDOW(window));
    }
}

static void auth_prompts_close_for_tab(App *app, Tab *tab) {
    if (app == NULL || app->auth_prompts == NULL) return;
    for (;;) {
        AuthPrompt *found = NULL;
        GHashTableIter iter;
        gpointer key, value;
        g_hash_table_iter_init(&iter, app->auth_prompts);
        while (g_hash_table_iter_next(&iter, &key, &value)) {
            AuthPrompt *p = value;
            if (p != NULL && p->tab == tab) {
                found = p;
                break;
            }
        }
        if (found == NULL) return;
        auth_prompt_answer(found, FALSE);
    }
}

static GtkWidget *build_auth_prompt(AuthPrompt *prompt, const char *prefill_user,
                                    const char *prefill_pass, gboolean stored_found,
                                    gboolean is_retry) {
    App *app = prompt->app;
    char *title = http_auth_title(prompt->space);
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), title);
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 420, -1);
    prompt->window = dlg;
    g_object_set_data_full(G_OBJECT(dlg), "auth-prompt", prompt, auth_prompt_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(box, "auth-dialog");
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);

    GtkWidget *heading = gtk_label_new(title);
    gtk_widget_add_css_class(heading, "auth-title");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_box_append(GTK_BOX(box), heading);
    g_free(title);

    char *message_text = http_auth_message(prompt->space);
    GtkWidget *message = gtk_label_new(message_text);
    g_free(message_text);
    gtk_label_set_wrap(GTK_LABEL(message), TRUE);
    gtk_label_set_xalign(GTK_LABEL(message), 0.0f);
    gtk_widget_add_css_class(message, "auth-message");
    gtk_box_append(GTK_BOX(box), message);

    char *realm_text = http_auth_realm_message(prompt->space);
    if (realm_text != NULL) {
        GtkWidget *realm = gtk_label_new(realm_text);
        g_free(realm_text);
        gtk_label_set_wrap(GTK_LABEL(realm), TRUE);
        gtk_label_set_xalign(GTK_LABEL(realm), 0.0f);
        gtk_widget_add_css_class(realm, "auth-realm");
        gtk_box_append(GTK_BOX(box), realm);
    }
    if (is_retry) {
        GtkWidget *error = gtk_label_new(http_auth_retry_message());
        gtk_label_set_wrap(GTK_LABEL(error), TRUE);
        gtk_label_set_xalign(GTK_LABEL(error), 0.0f);
        gtk_widget_add_css_class(error, "auth-error");
        gtk_box_append(GTK_BOX(box), error);
    }

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    GtkWidget *user_label = gtk_label_new("Username");
    gtk_label_set_xalign(GTK_LABEL(user_label), 1.0f);
    gtk_widget_add_css_class(user_label, "auth-field-label");
    prompt->user_entry = gtk_entry_new();
    gtk_widget_set_hexpand(prompt->user_entry, TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(prompt->user_entry), TRUE);
    if (prefill_user != NULL) gtk_editable_set_text(GTK_EDITABLE(prompt->user_entry), prefill_user);
    gtk_label_set_mnemonic_widget(GTK_LABEL(user_label), prompt->user_entry);
    GtkWidget *pass_label = gtk_label_new("Password");
    gtk_label_set_xalign(GTK_LABEL(pass_label), 1.0f);
    gtk_widget_add_css_class(pass_label, "auth-field-label");
    prompt->pass_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(prompt->pass_entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(prompt->pass_entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_widget_set_hexpand(prompt->pass_entry, TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(prompt->pass_entry), TRUE);
    if (prefill_pass != NULL) gtk_editable_set_text(GTK_EDITABLE(prompt->pass_entry), prefill_pass);
    gtk_label_set_mnemonic_widget(GTK_LABEL(pass_label), prompt->pass_entry);
    gtk_grid_attach(GTK_GRID(grid), user_label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), prompt->user_entry, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), pass_label, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), prompt->pass_entry, 1, 1, 1, 1);
    prompt->remember_check = gtk_check_button_new_with_label("Remember this sign-in");
    gtk_widget_add_css_class(prompt->remember_check, "auth-remember");
    if (stored_found) gtk_check_button_set_active(GTK_CHECK_BUTTON(prompt->remember_check), TRUE);
    if (!prompt->can_persist) {
        gtk_widget_set_sensitive(prompt->remember_check, FALSE);
        gtk_widget_set_tooltip_text(prompt->remember_check, "This sign-in is for this session only");
    } else {
        gtk_widget_set_tooltip_text(prompt->remember_check, "Keep this sign-in in the system keyring");
    }
    gtk_grid_attach(GTK_GRID(grid), prompt->remember_check, 1, 2, 1, 1);
    gtk_box_append(GTK_BOX(box), grid);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    gtk_widget_add_css_class(buttons, "auth-buttons");
    GtkWidget *cancel = gtk_button_new_with_mnemonic("_Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_auth_cancel_clicked), prompt);
    GtkWidget *submit = gtk_button_new_with_mnemonic("_Sign In");
    gtk_widget_add_css_class(submit, "suggested-action");
    g_signal_connect(submit, "clicked", G_CALLBACK(on_auth_submit_clicked), prompt);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), submit);
    gtk_box_append(GTK_BOX(box), buttons);

    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_set_default_widget(GTK_WINDOW(dlg), submit);
    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_auth_key_pressed), prompt);
    gtk_widget_add_controller(dlg, keys);
    gtk_widget_grab_focus(prompt->user_entry);
    return dlg;
}

static void show_auth_prompt(Tab *tab, WebKitAuthenticationRequest *request,
                             HttpAuthSpace *space, char *key, gboolean is_retry) {
    App *app = tab->app;
    const char *host = webkit_authentication_request_get_host(request);
    guint port = webkit_authentication_request_get_port(request);
    gboolean proxy = webkit_authentication_request_is_for_proxy(request);
    const char *realm = webkit_authentication_request_get_realm(request);
    gboolean private_tab = tab->is_private;
    char *prefill_user = NULL;
    char *prefill_pass = NULL;
    gboolean stored_found = FALSE;
    if (!private_tab && app->auth_vault != NULL)
        stored_found = http_auth_vault_lookup(app->auth_vault, space, &prefill_user, &prefill_pass);
    if (!stored_found) {
        WebKitCredential *proposed = webkit_authentication_request_get_proposed_credential(request);
        if (proposed != NULL) {
            const char *u = webkit_credential_get_username(proposed);
            const char *p = webkit_credential_get_password(proposed);
            if (u != NULL && u[0] != '\0') prefill_user = g_strdup(u);
            if (p != NULL && p[0] != '\0') prefill_pass = g_strdup(p);
            webkit_credential_free(proposed);
        }
    }

    if (http_auth_should_auto_answer(stored_found, is_retry, private_tab)) {
        WebKitCredential *credential =
            webkit_credential_new(prefill_user ? prefill_user : "", prefill_pass ? prefill_pass : "",
                                  WEBKIT_CREDENTIAL_PERSISTENCE_FOR_SESSION);
        webkit_authentication_request_authenticate(request, credential);
        webkit_credential_free(credential);
        char *origin = http_auth_origin(space);
        g_message("search: auth stored origin=%s", origin);
        g_free(origin);
        g_free(prefill_user);
        g_free(prefill_pass);
        http_auth_space_free(space);
        g_free(key);
        return;
    }

    AuthPrompt *existing = g_hash_table_lookup(app->auth_prompts, key);
    if (existing != NULL) {
        g_ptr_array_add(existing->requests, g_object_ref(request));
        gtk_window_present(GTK_WINDOW(existing->window));
        g_free(prefill_user);
        g_free(prefill_pass);
        http_auth_space_free(space);
        g_free(key);
        return;
    }

    AuthPrompt *prompt = g_new0(AuthPrompt, 1);
    prompt->app = app;
    prompt->tab = tab;
    prompt->key = g_strdup(key);
    prompt->space = space;
    prompt->requests = g_ptr_array_new();
    g_ptr_array_add(prompt->requests, g_object_ref(request));
    prompt->can_persist = http_auth_can_remember(space, TRUE, private_tab);
    g_hash_table_insert(app->auth_prompts, g_strdup(key), prompt);

    GtkWidget *dlg = build_auth_prompt(prompt, prefill_user, prefill_pass, stored_found, is_retry);
    gtk_window_present(GTK_WINDOW(dlg));
    g_message("search: auth prompt host=%s port=%u proxy=%d retry=%d realm=%s", host ? host : "",
              port, proxy ? 1 : 0, is_retry ? 1 : 0, realm ? realm : "");
    g_free(prefill_user);
    g_free(prefill_pass);
    g_free(key);
}

typedef struct {
    App *app;
    Tab *tab;
    WebKitAuthenticationRequest *request;
} CertCtx;

static void cert_ctx_free(gpointer data) {
    CertCtx *ctx = data;
    if (ctx == NULL) return;
    if (ctx->request != NULL) g_object_unref(ctx->request);
    g_free(ctx);
}

static GTlsCertificate *load_client_certificate(const char *path, GError **error) {
    GError *local = NULL;
    GTlsCertificate *cert = g_tls_certificate_new_from_file(path, &local);
    if (cert != NULL) return cert;
    char *lower = g_ascii_strdown(path ? path : "", -1);
    if (g_str_has_suffix(lower, ".p12") || g_str_has_suffix(lower, ".pfx")) {
        char *data = NULL;
        gsize length = 0;
        if (g_file_get_contents(path, &data, &length, NULL)) {
            GError *p12_error = NULL;
            cert = g_tls_certificate_new_from_pkcs12((const guint8 *)data, length, NULL, &p12_error);
            g_free(data);
            if (cert != NULL) {
                g_free(lower);
                g_clear_error(&local);
                return cert;
            }
            if (p12_error != NULL) g_error_free(p12_error);
        }
    }
    g_free(lower);
    if (error != NULL) *error = local;
    else if (local != NULL) g_error_free(local);
    return NULL;
}

static void on_cert_file_ready(GObject *source, GAsyncResult *result, gpointer data) {
    (void)data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &error);
    CertCtx *ctx = g_object_get_data(G_OBJECT(source), "cert-ctx");
    if (ctx == NULL) {
        if (file) g_object_unref(file);
        if (error) g_error_free(error);
        return;
    }
    WebKitAuthenticationRequest *request = g_object_ref(ctx->request);
    if (file == NULL) {
        g_message("search: client certificate cancelled%s%s", error ? ": " : "",
                  error ? error->message : "");
        webkit_authentication_request_authenticate(request, NULL);
        g_object_unref(request);
        if (error) g_error_free(error);
        g_object_set_data(G_OBJECT(source), "cert-ctx", NULL);
        return;
    }
    char *path = g_file_get_path(file);
    GError *cert_error = NULL;
    GTlsCertificate *cert = path ? load_client_certificate(path, &cert_error) : NULL;
    if (cert != NULL) {
        WebKitCredential *credential =
            webkit_credential_new_for_certificate(cert, WEBKIT_CREDENTIAL_PERSISTENCE_FOR_SESSION);
        webkit_authentication_request_authenticate(request, credential);
        webkit_credential_free(credential);
        g_object_unref(cert);
        g_message("search: client certificate chosen");
    } else {
        g_warning("search: could not read client certificate %s: %s", path ? path : "",
                  cert_error ? cert_error->message : "unknown error");
        webkit_authentication_request_authenticate(request, NULL);
    }
    if (cert_error) g_error_free(cert_error);
    g_free(path);
    g_object_unref(file);
    g_object_unref(request);
    g_object_set_data(G_OBJECT(source), "cert-ctx", NULL);
}

static void show_client_certificate_picker(Tab *tab, WebKitAuthenticationRequest *request) {
    App *app = tab->app;
    CertCtx *ctx = g_new0(CertCtx, 1);
    ctx->app = app;
    ctx->tab = tab;
    ctx->request = g_object_ref(request);
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Choose Client Certificate");
    GtkFileFilter *filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "Client certificate (PEM or PKCS#12)");
    gtk_file_filter_add_pattern(filter, "*.pem");
    gtk_file_filter_add_pattern(filter, "*.crt");
    gtk_file_filter_add_pattern(filter, "*.p12");
    gtk_file_filter_add_pattern(filter, "*.pfx");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    g_object_unref(filters);
    g_object_unref(filter);
    g_object_set_data_full(G_OBJECT(dialog), "cert-ctx", ctx, cert_ctx_free);
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL, on_cert_file_ready, NULL);
    g_object_unref(dialog);
    g_message("search: client certificate requested host=%s",
              webkit_authentication_request_get_host(request));
}

typedef struct {
    App *app;
    Tab *tab;
    WebKitAuthenticationRequest *request;
    GtkWidget *window;
    GtkWidget *entry;
    gboolean handled;
} PinPrompt;

static void pin_prompt_answer(PinPrompt *prompt, gboolean accepted) {
    if (prompt == NULL || prompt->handled) return;
    prompt->handled = TRUE;
    if (accepted) {
        const char *pin = gtk_editable_get_text(GTK_EDITABLE(prompt->entry));
        WebKitCredential *credential = webkit_credential_new_for_certificate_pin(
            pin ? pin : "", WEBKIT_CREDENTIAL_PERSISTENCE_FOR_SESSION);
        webkit_authentication_request_authenticate(prompt->request, credential);
        webkit_credential_free(credential);
        g_message("search: certificate PIN submitted");
    } else {
        webkit_authentication_request_authenticate(prompt->request, NULL);
        g_message("search: certificate PIN cancelled");
    }
    if (prompt->window != NULL) {
        GtkWidget *window = prompt->window;
        prompt->window = NULL;
        gtk_window_destroy(GTK_WINDOW(window));
    }
}

static void pin_prompt_free(gpointer data) {
    PinPrompt *prompt = data;
    if (prompt == NULL) return;
    if (!prompt->handled) {
        prompt->handled = TRUE;
        webkit_authentication_request_authenticate(prompt->request, NULL);
    }
    if (prompt->request) g_object_unref(prompt->request);
    g_free(prompt);
}

static void on_pin_cancel_clicked(GtkButton *button, gpointer data) {
    (void)button;
    pin_prompt_answer(data, FALSE);
}

static void on_pin_submit_clicked(GtkButton *button, gpointer data) {
    (void)button;
    pin_prompt_answer(data, TRUE);
}

static gboolean on_pin_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                   GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape) {
        pin_prompt_answer(data, FALSE);
        return TRUE;
    }
    return FALSE;
}

static void show_cert_pin_prompt(Tab *tab, WebKitAuthenticationRequest *request, gboolean is_retry) {
    App *app = tab->app;
    PinPrompt *prompt = g_new0(PinPrompt, 1);
    prompt->app = app;
    prompt->tab = tab;
    prompt->request = g_object_ref(request);
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Certificate PIN");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 380, -1);
    prompt->window = dlg;
    g_object_set_data_full(G_OBJECT(dlg), "pin-prompt", prompt, pin_prompt_free);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    GtkWidget *heading = gtk_label_new("Unlock the client certificate");
    gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
    gtk_widget_add_css_class(heading, "auth-title");
    gtk_box_append(GTK_BOX(box), heading);
    const char *realm = webkit_authentication_request_get_realm(request);
    GtkWidget *message = gtk_label_new(realm && realm[0] ? realm : "Enter the certificate PIN or passphrase.");
    gtk_label_set_wrap(GTK_LABEL(message), TRUE);
    gtk_label_set_xalign(GTK_LABEL(message), 0.0f);
    gtk_box_append(GTK_BOX(box), message);
    if (is_retry) {
        GtkWidget *error = gtk_label_new(http_auth_retry_message());
        gtk_label_set_xalign(GTK_LABEL(error), 0.0f);
        gtk_widget_add_css_class(error, "auth-error");
        gtk_box_append(GTK_BOX(box), error);
    }
    prompt->entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(prompt->entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(prompt->entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_activates_default(GTK_ENTRY(prompt->entry), TRUE);
    gtk_box_append(GTK_BOX(box), prompt->entry);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_mnemonic("_Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_pin_cancel_clicked), prompt);
    GtkWidget *submit = gtk_button_new_with_mnemonic("_Unlock");
    gtk_widget_add_css_class(submit, "suggested-action");
    g_signal_connect(submit, "clicked", G_CALLBACK(on_pin_submit_clicked), prompt);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), submit);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    gtk_window_set_default_widget(GTK_WINDOW(dlg), submit);
    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_pin_key_pressed), prompt);
    gtk_widget_add_controller(dlg, keys);
    gtk_widget_grab_focus(prompt->entry);
    gtk_window_present(GTK_WINDOW(dlg));
    g_message("search: certificate PIN requested retry=%d", is_retry ? 1 : 0);
}

static gboolean on_authenticate(WebKitWebView *view, WebKitAuthenticationRequest *request, gpointer data) {
    (void)view;
    Tab *tab = data;
    if (tab == NULL || tab->app == NULL || request == NULL) return FALSE;
    WebKitAuthenticationScheme scheme = webkit_authentication_request_get_scheme(request);
    if (scheme == WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_REQUESTED) {
        show_client_certificate_picker(tab, request);
        return TRUE;
    }
    if (scheme == WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_PIN_REQUESTED) {
        show_cert_pin_prompt(tab, request, webkit_authentication_request_is_retry(request));
        return TRUE;
    }
    const char *host = webkit_authentication_request_get_host(request);
    guint port = webkit_authentication_request_get_port(request);
    const char *realm = webkit_authentication_request_get_realm(request);
    gboolean proxy = webkit_authentication_request_is_for_proxy(request);
    gboolean retry = webkit_authentication_request_is_retry(request);
    WebKitSecurityOrigin *origin = webkit_authentication_request_get_security_origin(request);
    const char *protocol = origin ? webkit_security_origin_get_protocol(origin) : NULL;
    HttpAuthSpace *space = http_auth_space_new(protocol, host, port, realm, proxy);
    if (origin) webkit_security_origin_unref(origin);
    char *key = http_auth_key(space);
    g_message("search: auth challenge host=%s port=%u proxy=%d retry=%d scheme=%d",
              host ? host : "", port, proxy ? 1 : 0, retry ? 1 : 0, (int)scheme);
    show_auth_prompt(tab, request, space, key, retry);
    return TRUE;
}

// ── friendly load errors, DNS retry and captive portal detection ────────────

static void netbar_set(App *app, const char *label, gboolean show_action, gboolean show_retry) {
    if (app == NULL || app->netbar_revealer == NULL) return;
    if (app->netbar_label != NULL)
        gtk_label_set_text(app->netbar_label, label != NULL ? label : "");
    if (app->netbar_action != NULL) gtk_widget_set_visible(app->netbar_action, show_action);
    if (app->netbar_retry != NULL) gtk_widget_set_visible(app->netbar_retry, show_retry);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->netbar_revealer), TRUE);
}

static void netbar_hide(App *app) {
    if (app == NULL || app->netbar_revealer == NULL) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->netbar_revealer), FALSE);
}

static void on_netbar_action_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->portal_url != NULL && (g_str_has_prefix(app->portal_url, "http://") ||
                                    g_str_has_prefix(app->portal_url, "https://"))) {
        app_open_tab(app, app->portal_url);
    }
}

static void on_netbar_retry_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->active != NULL) doc_reload_tab(app->active);
}

static void on_netbar_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    netbar_hide(data);
}

static guint dns_retry_delay_for(int done) {
    const char *override = g_getenv("SEARCH_DNS_RETRY_MS");
    if (override != NULL && override[0] != '\0') {
        char **parts = g_strsplit(override, ",", -1);
        guint ms = 0;
        if (done >= 0 && (guint)done < g_strv_length(parts))
            ms = (guint)g_ascii_strtoull(parts[done], NULL, 10);
        g_strfreev(parts);
        return ms;
    }
    return neterror_retry_delay_ms(done);
}

static gboolean on_dns_retry_timeout(gpointer data) {
    Tab *tab = data;
    tab->error_retry_source = 0;
    if (tab->app == NULL || !tab_still_open(tab->app, tab) || tab->view == NULL ||
        tab->error_uri == NULL)
        return G_SOURCE_REMOVE;
    if (tab->error_showing) {
        // The error page is still settling; try again in a moment so its
        // load events do not race the retry's own.
        tab->error_retry_source = g_timeout_add(50, on_dns_retry_timeout, tab);
        return G_SOURCE_REMOVE;
    }
    tab->error_retries++;
    tab->error_showing = FALSE;
    tab->error_pending_failure = TRUE;
    char *uri = g_strdup(tab->error_uri);
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
    g_free(uri);
    return G_SOURCE_REMOVE;
}

static void tab_render_error_page(Tab *tab, const char *detail, gboolean trying) {
    if (tab == NULL || tab->view == NULL || tab->error_uri == NULL) return;
    App *app = tab->app;
    char *html = neterror_page_html(tab->error_kind, tab->error_uri, detail,
                                    tab->error_kind == NET_ERROR_PORTAL ? app->portal_url : NULL,
                                    app_theme_is_dark(app), app->style_css, trying);
    tab->error_showing = TRUE;
    tab->error_page_started = FALSE;
    webkit_web_view_load_alternate_html(WEBKIT_WEB_VIEW(tab->view), html, tab->error_uri, NULL);
    g_free(html);
}

typedef struct {
    App *app;
    Tab *tab;
    SoupSession *session;
    SoupMessage *message;
    char *probe_url;
    guint token;
} PortalProbe;

static void portal_probe_free(PortalProbe *probe) {
    if (probe == NULL) return;
    if (probe->message != NULL) g_object_unref(probe->message);
    if (probe->session != NULL) g_object_unref(probe->session);
    g_free(probe->probe_url);
    g_free(probe);
}

static void on_portal_probe_done(GObject *source, GAsyncResult *result, gpointer data) {
    (void)source;
    PortalProbe *probe = data;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(probe->session), result, &error);
    if (error != NULL) {
        g_message("search: captive portal probe failed: %s", error->message);
        g_error_free(error);
        if (bytes) g_bytes_unref(bytes);
        portal_probe_free(probe);
        return;
    }
    guint status = probe->message ? soup_message_get_status(probe->message) : 0;
    const char *location = NULL;
    if (probe->message != NULL) {
        SoupMessageHeaders *headers = soup_message_get_response_headers(probe->message);
        location = headers ? soup_message_headers_get_one(headers, "Location") : NULL;
    }
    char *final_uri = NULL;
    if (probe->message != NULL) {
        GUri *uri = soup_message_get_uri(probe->message);
        if (uri != NULL) final_uri = g_uri_to_string(uri);
    }
    const char *body = "";
    gsize length = 0;
    if (bytes != NULL) body = g_bytes_get_data(bytes, &length);
    char *body_text = g_strndup(body ? body : "", length);
    gboolean portal = neterror_probe_looks_like_portal(probe->probe_url, status, location, body_text);
    const char *effective_location = location;
    if ((effective_location == NULL || effective_location[0] == '\0') && final_uri != NULL)
        effective_location = final_uri;
    char *target = portal ? neterror_probe_target_url(probe->probe_url, effective_location) : NULL;
    g_message("search: captive portal probe status=%u portal=%d target=%s", status,
              portal ? 1 : 0, target ? target : "");
    if (portal && probe->app != NULL && probe->tab != NULL && tab_still_open(probe->app, probe->tab) &&
        probe->tab->net_token == probe->token) {
        App *app = probe->app;
        Tab *tab = probe->tab;
        if (tab->error_retry_source) {
            g_source_remove(tab->error_retry_source);
            tab->error_retry_source = 0;
        }
        g_free(app->portal_url);
        app->portal_url = g_strdup(target);
        tab->error_kind = NET_ERROR_PORTAL;
        char *html = neterror_page_html(NET_ERROR_PORTAL, tab->error_uri, NULL, app->portal_url,
                                        app_theme_is_dark(app), app->style_css, FALSE);
        const char *main_open = html ? strstr(html, "<main class=\"neterror\">") : NULL;
        const char *main_close = main_open ? strstr(main_open, "</main>") : NULL;
        if (main_open != NULL && main_close != NULL && tab->view != NULL) {
            const char *inner = main_open + strlen("<main class=\"neterror\">");
            char *fragment = g_strndup(inner, (gsize)(main_close - inner));
            char *quoted = translate_json_quote(fragment);
            char *title_quoted = translate_json_quote("Wi-Fi sign-in required");
            char *class_quoted = translate_json_quote(app_theme_is_dark(app)
                                                           ? "neterror-body dark"
                                                           : "neterror-body light");
            char *script = g_strdup_printf(
                "(function(){var n=document.querySelector('.neterror');"
                "if(n)n.innerHTML=%s;document.title=%s;document.body.className=%s;})()",
                quoted, title_quoted, class_quoted);
            webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL,
                                                NULL, NULL, NULL);
            g_free(script);
            g_free(class_quoted);
            g_free(title_quoted);
            g_free(quoted);
            g_free(fragment);
        }
        g_free(html);
        netbar_set(app, "Wi-Fi sign-in required", TRUE, TRUE);
        g_free(target);
    } else {
        g_free(target);
    }
    g_free(final_uri);
    g_free(body_text);
    if (bytes) g_bytes_unref(bytes);
    portal_probe_free(probe);
}

static void portal_probe_start(App *app, Tab *tab) {
    if (app == NULL || tab == NULL) return;
    if (g_getenv("SEARCH_DISABLE_CAPTIVE_PORTAL") != NULL) return;
    const char *env = g_getenv("SEARCH_CAPTIVE_PROBE_URL");
    char *probe_url = g_strdup(env != NULL && env[0] != '\0'
                                   ? env
                                   : "http://captive.apple.com/hotspot-detect.html");
    SoupMessage *message = soup_message_new("GET", probe_url);
    if (message == NULL) {
        g_free(probe_url);
        return;
    }
    tab->net_token++;
    PortalProbe *probe = g_new0(PortalProbe, 1);
    probe->app = app;
    probe->tab = tab;
    probe->probe_url = g_strdup(probe_url);
    probe->token = tab->net_token;
    probe->message = message;
    probe->session = soup_session_new();
    soup_session_set_timeout(probe->session, 4);
    soup_session_send_and_read_async(probe->session, message, G_PRIORITY_DEFAULT, NULL,
                                     on_portal_probe_done, probe);
    g_free(probe_url);
}

static gboolean on_view_load_failed(WebKitWebView *view, WebKitLoadEvent event, const char *failing_uri,
                                    GError *error, gpointer data) {
    (void)event;
    Tab *tab = data;
    if (tab == NULL || tab->view != GTK_WIDGET(view) || tab->app == NULL) return FALSE;
    if (tab->doc_internal_load || tab->newtab) return FALSE;
    if (failing_uri == NULL || failing_uri[0] == '\0') return FALSE;
    NetErrorKind kind = neterror_classify(error);
    if (!neterror_is_handled(kind)) return FALSE;
    App *app = tab->app;
    g_message("search: load failed kind=%s uri=%s error=%s", neterror_kind_name(kind), failing_uri,
              error ? error->message : "");
    gboolean same = tab->error_uri != NULL && strcmp(tab->error_uri, failing_uri) == 0;
    if (tab->error_retry_source) {
        g_source_remove(tab->error_retry_source);
        tab->error_retry_source = 0;
    }
    if (!same) tab->error_retries = 0;
    g_free(tab->error_uri);
    tab->error_uri = g_strdup(failing_uri);
    tab->error_kind = kind;
    tab->error_pending_failure = FALSE;
    tab->net_token++;
    char *detail = error ? g_strdup(error->message) : NULL;
    gboolean eligible = kind == NET_ERROR_DNS && !tab->is_private &&
                        neterror_may_retry_url(failing_uri);
    guint delay = eligible ? dns_retry_delay_for(tab->error_retries) : 0;
    gboolean trying = delay > 0;
    tab_render_error_page(tab, detail, trying);
    g_free(detail);
    if (delay > 0) {
        tab->error_retry_source = g_timeout_add(delay, on_dns_retry_timeout, tab);
        netbar_set(app, "Couldn't find this site. Trying again\xe2\x80\xa6", FALSE, TRUE);
    } else {
        const char *label = "This page didn't load";
        if (kind == NET_ERROR_DNS) label = "Couldn't find this site";
        else if (kind == NET_ERROR_OFFLINE) label = "This site can't be reached";
        else if (kind == NET_ERROR_TIMEOUT) label = "Connection timed out";
        else if (kind == NET_ERROR_TLS) label = "Secure connection failed";
        netbar_set(app, label, FALSE, TRUE);
    }
    if (kind == NET_ERROR_DNS || kind == NET_ERROR_OFFLINE || kind == NET_ERROR_TIMEOUT ||
        kind == NET_ERROR_TLS)
        portal_probe_start(app, tab);
    return TRUE;
}

// ── search:// pages ─────────────────────────────────────────────────────────

// Whether the frame is drawn dark: the chosen theme, or the desktop's own
// when the theme follows the system.
static gboolean app_theme_is_dark(App *app) {
    if (app == NULL || app->settings == NULL) return FALSE;
    if (app->settings->theme == THEME_DARK) return TRUE;
    if (app->settings->theme == THEME_LIGHT) return FALSE;
    gboolean dark = FALSE;
    GtkSettings *settings = gtk_settings_get_default();
    if (settings == NULL) return FALSE;
    g_object_get(settings, "gtk-application-prefer-dark-theme", &dark, NULL);
    if (!dark) {
        char *theme_name = NULL;
        g_object_get(settings, "gtk-theme-name", &theme_name, NULL);
        if (theme_name && strstr(theme_name, "dark") != NULL) dark = TRUE;
        g_free(theme_name);
    }
    return dark;
}

// A locally cached background image as a data: URL for the new-tab page.
// Embedding it avoids giving search:// file access and keeps the page simple.
static char *file_to_data_uri(const char *path) {
    if (path == NULL || path[0] == '\0') return NULL;
    char *lower = g_ascii_strdown(path, -1);
    const char *mime = NULL;
    if (g_str_has_suffix(lower, ".png")) mime = "image/png";
    else if (g_str_has_suffix(lower, ".jpg") || g_str_has_suffix(lower, ".jpeg")) mime = "image/jpeg";
    else if (g_str_has_suffix(lower, ".webp")) mime = "image/webp";
    else if (g_str_has_suffix(lower, ".gif")) mime = "image/gif";
    g_free(lower);
    if (mime == NULL) return NULL;
    char *data = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &data, &len, NULL)) {
        g_free(data);
        return NULL;
    }
    if (len == 0 || len > 16 * 1024 * 1024) {
        g_free(data);
        return NULL;
    }
    char *b64 = g_base64_encode((const guchar *)data, len);
    g_free(data);
    char *uri = g_strdup_printf("data:%s;base64,%s", mime, b64);
    g_free(b64);
    return uri;
}

static char *newtab_page_html(App *app) {
    Settings *settings = app->settings;
    gboolean dark = app_theme_is_dark(app);
    char *data_uri = NULL;
    if (settings->newtab_bg == NEWTAB_BG_IMAGE) data_uri = file_to_data_uri(settings->newtab_image);
    char *bg_css = settings_newtab_css(settings, dark, data_uri);
    gboolean has_picture = settings->newtab_bg != NEWTAB_BG_PLAIN &&
                           (settings->newtab_bg != NEWTAB_BG_IMAGE || data_uri != NULL);
    g_free(data_uri);
    const char *fg = dark ? "#ededed" : "#171717";
    GString *html = g_string_new(NULL);
    g_string_append(html,
                    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                    "<meta name=\"color-scheme\" content=\"light dark\">"
                    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                    "<title>New Tab</title><style>"
                    "html,body{height:100%;margin:0;padding:0;}"
                    "body{font-family:-apple-system,\"Segoe UI\",Cantarell,sans-serif;");
    g_string_append_printf(html, "color:%s;%s}", fg, bg_css);
    g_free(bg_css);
    if (has_picture) {
        g_string_append(html,
                        "body::before{content:\"\";position:fixed;inset:0;pointer-events:none;"
                        "background:linear-gradient(180deg,rgba(0,0,0,.20) 0%,rgba(0,0,0,.38) 100%);}");
    }
    g_string_append(html,
                    ".newtab-meta{position:fixed;left:0;right:0;bottom:14px;display:flex;"
                    "justify-content:center;pointer-events:none;}"
                    ".newtab-mark{font-size:11px;font-weight:600;letter-spacing:.08em;"
                    "text-transform:uppercase;color:#ffffff;background:rgba(0,0,0,.48);"
                    "padding:5px 11px;border-radius:999px;border:1px solid rgba(255,255,255,.16);}"
                    "</style></head><body><div class=\"newtab-meta\">"
                    "<div class=\"newtab-mark\">Search</div></div></body></html>");
    return g_string_free(html, FALSE);
}

static void on_uri_scheme(WebKitURISchemeRequest *request, gpointer data) {
    (void)data;
    App *app = g_front_app;
    if (app == NULL) return;
    const char *uri = webkit_uri_scheme_request_get_uri(request);
    GUri *parsed = uri ? g_uri_parse(uri, G_URI_FLAGS_NONE, NULL) : NULL;
    const char *page = parsed ? g_uri_get_host(parsed) : NULL;
    if (page == NULL || page[0] == '\0') {
        const char *path = parsed ? g_uri_get_path(parsed) : NULL;
        page = (path && path[0]) ? (path[0] == '/' ? path + 1 : path) : "about";
    }

    if (g_strcmp0(page, "newtab") == 0) {
        char *html = newtab_page_html(app);
        gsize len = strlen(html);
        GInputStream *stream = g_memory_input_stream_new_from_data(html, (gssize)len, g_free);
        webkit_uri_scheme_request_finish(request, stream, (gint64)len, "text/html");
        g_object_unref(stream);
        if (parsed) g_uri_unref(parsed);
        return;
    }

    GPtrArray *rows = NULL;
    GPtrArray *marks = NULL;
    GPtrArray *history = NULL;
    if (g_strcmp0(page, "history") == 0) history = history_suggest(app->history, "", 500);
    else if (g_strcmp0(page, "bookmarks") == 0) marks = bookmarks_all(app->bookmarks);

    guint count = 0;
    if (history) count = history->len;
    else if (marks) count = marks->len;
    else if (g_strcmp0(page, "downloads") == 0) count = app->downloads->len;
    PageLink *links = count ? g_new0(PageLink, count) : NULL;
    if (history) {
        for (guint i = 0; i < history->len; i++) {
            HistoryEntry *e = g_ptr_array_index(history, i);
            links[i].title = e->title;
            links[i].url = e->url;
        }
    } else if (marks) {
        for (guint i = 0; i < marks->len; i++) {
            Bookmark *b = g_ptr_array_index(marks, i);
            links[i].title = b->title;
            links[i].url = b->url;
        }
    } else if (g_strcmp0(page, "downloads") == 0) {
        for (guint i = 0; i < app->downloads->len; i++) {
            DownloadItem *d = g_ptr_array_index(app->downloads, i);
            links[i].title = d->info.name;
            links[i].url = d->info.path;
        }
    }
    char *html = internal_page(page, links, count);
    g_free(links);
    if (history) history_entries_free(history);
    if (marks) bookmarks_entries_free(marks);
    (void)rows;

    GInputStream *stream = g_memory_input_stream_new_from_data(html, (gssize)strlen(html), g_free);
    webkit_uri_scheme_request_finish(request, stream, (gint64)strlen(html), "text/html");
    g_object_unref(stream);
    if (parsed) g_uri_unref(parsed);
}

// ── built-in document views (Markdown, text, archives) ─────────────────────

static void doc_eval_js(Tab *tab, const char *script) {
    if (tab == NULL || tab->view == NULL || script == NULL) return;
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL, NULL, NULL, NULL);
}

static void doc_status(Tab *tab, const char *text, gboolean is_error) {
    if (tab == NULL) return;
    char *quoted = translate_json_quote(text ? text : "");
    char *script = g_strdup_printf("(window.__searchDocStatus ? window.__searchDocStatus(%s,%s) : null)",
                                   quoted, is_error ? "true" : "false");
    doc_eval_js(tab, script);
    g_free(script);
    g_free(quoted);
}

static void doc_set_html(Tab *tab, const char *html) {
    if (tab == NULL) return;
    char *quoted = translate_json_quote(html ? html : "");
    char *script = g_strdup_printf("(window.__searchDocSetHtml ? window.__searchDocSetHtml(%s) : null)", quoted);
    doc_eval_js(tab, script);
    g_free(script);
    g_free(quoted);
}

static void doc_request_save(Tab *tab) {
    if (tab == NULL) return;
    doc_eval_js(tab, "(window.__searchDocSave ? window.__searchDocSave() : null)");
}

// Reload for a document view goes back through its source URI so the file
// is re-read or the remote Markdown refetched instead of reloading about:blank.
static void doc_reload_tab(Tab *tab) {
    if (tab == NULL) return;
    if (tab->error_uri != NULL && tab->error_uri[0] != '\0' && tab->view != NULL) {
        if (tab->error_retry_source) {
            g_source_remove(tab->error_retry_source);
            tab->error_retry_source = 0;
        }
        char *uri = g_strdup(tab->error_uri);
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
        g_free(uri);
        return;
    }
    if (tab->doc_mode != DOC_NONE && tab->doc_uri != NULL && tab->doc_uri[0]) {
        char *uri = g_strdup(tab->doc_uri);
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), uri);
        g_free(uri);
    } else {
        webkit_web_view_reload(WEBKIT_WEB_VIEW(tab->view));
    }
}

static void doc_reset(Tab *tab) {
    if (tab == NULL) return;
    tab->doc_mode = DOC_NONE;
    tab->doc_gen++;
    tab->doc_internal_load = FALSE;
    g_clear_pointer(&tab->doc_path, g_free);
    g_clear_pointer(&tab->doc_uri, g_free);
}

// Load generated HTML into the tab with about:blank as the document URL and
// the source URI as a <base href>, so relative links/images still resolve
// there while WebKit never re-requests the source URL in a navigation loop.
static void doc_load_html(Tab *tab, const char *html, const char *base_uri) {
    if (tab == NULL) return;
    g_free(tab->doc_uri);
    tab->doc_uri = g_strdup(base_uri);
    tab->doc_internal_load = TRUE;
    const char *src = html ? html : "";
    if (base_uri == NULL || base_uri[0] == '\0') {
        webkit_web_view_load_html(WEBKIT_WEB_VIEW(tab->view), src, "about:blank");
        return;
    }
    char *base_esc = internal_html_escape(base_uri);
    GString *doc = g_string_new(NULL);
    const char *head = strstr(src, "<head>");
    if (head != NULL) {
        g_string_append_len(doc, src, (gssize)(head - src) + 6);
        g_string_append_printf(doc, "<base href=\"%s\">", base_esc);
        g_string_append(doc, head + 6);
        webkit_web_view_load_html(WEBKIT_WEB_VIEW(tab->view), doc->str, "about:blank");
    } else {
        webkit_web_view_load_html(WEBKIT_WEB_VIEW(tab->view), src, "about:blank");
    }
    g_free(base_esc);
    g_string_free(doc, TRUE);
}

static void doc_show_message(Tab *tab, const char *title, const char *message, const char *base_uri, gboolean retry) {
    char *html = docview_message_page(title, message, retry, tab->app->doc_js);
    doc_load_html(tab, html, base_uri);
    g_free(html);
}

static void doc_open_local_markdown(Tab *tab, const char *path, const char *uri) {
    GError *error = NULL;
    gchar *contents = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &contents, &len, &error)) {
        char *msg = g_strdup_printf("Could not read this file:\n%s", error ? error->message : "unknown error");
        doc_show_message(tab, "Cannot open Markdown", msg, uri, FALSE);
        g_free(msg);
        g_clear_error(&error);
        return;
    }
    char *encoding = NULL;
    char *text = textfile_decode((const guint8 *)contents, len, &encoding, &error);
    g_free(contents);
    if (text == NULL) {
        char *msg = g_strdup_printf("Could not decode this file:\n%s", error ? error->message : "unknown encoding");
        doc_show_message(tab, "Cannot open Markdown", msg, uri, FALSE);
        g_free(msg);
        g_clear_error(&error);
        g_free(encoding);
        return;
    }
    char *base = g_path_get_basename(path);
    char *html = docview_markdown_page(base, text, TRUE, "Ctrl+S saves", tab->app->doc_js);
    tab->doc_mode = DOC_MD_LOCAL;
    g_free(tab->doc_path);
    tab->doc_path = g_strdup(path);
    doc_load_html(tab, html, uri);
    g_free(html);
    g_free(base);
    g_free(text);
    g_free(encoding);
}

static void doc_open_local_archive(Tab *tab, const char *path, const char *uri) {
    GError *error = NULL;
    Archive *archive = archive_open(path, &error);
    if (archive == NULL) {
        char *msg = g_strdup_printf("%s", error ? error->message : "Not a ZIP or TAR archive.");
        doc_show_message(tab, "Cannot open archive", msg, uri, FALSE);
        g_free(msg);
        g_clear_error(&error);
        return;
    }
    char *base = g_path_get_basename(path);
    char *html = docview_archive_page(base, archive, "", tab->app->doc_js);
    tab->doc_mode = DOC_ARCHIVE;
    g_free(tab->doc_path);
    tab->doc_path = g_strdup(path);
    doc_load_html(tab, html, uri);
    g_free(html);
    g_free(base);
    archive_free(archive);
}

static gboolean doc_open_local_text(Tab *tab, const char *path, const char *uri) {
    GError *error = NULL;
    gchar *contents = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &contents, &len, &error)) {
        char *msg = g_strdup_printf("Could not read this file:\n%s", error ? error->message : "unknown error");
        doc_show_message(tab, "Cannot open text file", msg, uri, FALSE);
        g_free(msg);
        g_clear_error(&error);
        return TRUE;
    }
    if (len > 32u * 1024u * 1024u) {
        g_free(contents);
        doc_show_message(tab, "File too large", "This text file is larger than 32 MB.", uri, FALSE);
        return TRUE;
    }
    gboolean binary = textfile_looks_binary((const guint8 *)contents, len);
    if (binary) {
        gboolean wanted = textfile_extension_supported(path);
        g_free(contents);
        if (!wanted) return FALSE;
        doc_show_message(tab, "Binary file", "This file contains binary data and is not shown as text.", uri, FALSE);
        return TRUE;
    }
    char *encoding = NULL;
    char *text = textfile_decode((const guint8 *)contents, len, &encoding, &error);
    g_free(contents);
    if (text == NULL) {
        char *msg = g_strdup_printf("Could not decode this file:\n%s", error ? error->message : "unknown encoding");
        doc_show_message(tab, "Cannot open text file", msg, uri, FALSE);
        g_free(msg);
        g_clear_error(&error);
        g_free(encoding);
        return TRUE;
    }
    char *base = g_path_get_basename(path);
    char *html = docview_text_page(base, text, encoding ? encoding : "UTF-8", tab->app->doc_js);
    tab->doc_mode = DOC_TEXT;
    g_free(tab->doc_path);
    tab->doc_path = g_strdup(path);
    doc_load_html(tab, html, uri);
    g_free(html);
    g_free(base);
    g_free(text);
    g_free(encoding);
    return TRUE;
}

typedef struct {
    App *app;
    Tab *tab;
    char *uri;
    guint gen;
    SoupMessage *msg;
} DocFetch;

static void doc_fetch_free(DocFetch *f) {
    if (f == NULL) return;
    if (f->msg) g_object_unref(f->msg);
    g_free(f->uri);
    g_free(f);
}

static char *doc_title_from_uri(const char *uri) {
    GUri *parsed = uri ? g_uri_parse(uri, G_URI_FLAGS_NONE, NULL) : NULL;
    const char *path = parsed ? g_uri_get_path(parsed) : NULL;
    char *title = NULL;
    if (path && path[0]) {
        const char *slash = strrchr(path, '/');
        title = g_strdup(slash ? slash + 1 : path);
    }
    if (title == NULL || title[0] == '\0') {
        g_free(title);
        const char *host = parsed ? g_uri_get_host(parsed) : NULL;
        title = g_strdup(host && host[0] ? host : "Markdown");
    }
    if (parsed) g_uri_unref(parsed);
    return title;
}

static void on_doc_fetch_response(GObject *source, GAsyncResult *res, gpointer data) {
    DocFetch *f = data;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &error);
    guint status = f->msg ? (guint)soup_message_get_status(f->msg) : 0;
    if (!tab_still_open(f->app, f->tab) || f->tab->doc_gen != f->gen) {
        if (bytes) g_bytes_unref(bytes);
        if (error) g_error_free(error);
        doc_fetch_free(f);
        return;
    }
    Tab *tab = f->tab;
    char *uri = g_strdup(f->uri);
    if (error != NULL) {
        char *msg = g_strdup_printf("Could not fetch %s:\n%s", uri, error->message ? error->message : "network error");
        doc_show_message(tab, "Markdown fetch failed", msg, uri, TRUE);
        g_free(msg);
        g_error_free(error);
    } else if (!SOUP_STATUS_IS_SUCCESSFUL(status)) {
        char *msg = g_strdup_printf("The server answered HTTP %u.", status);
        doc_show_message(tab, "Markdown fetch failed", msg, uri, TRUE);
        g_free(msg);
    } else {
        gsize len = 0;
        const char *raw = bytes ? g_bytes_get_data(bytes, &len) : NULL;
        if (len > 2u * 1024u * 1024u) {
            doc_show_message(tab, "Markdown too large", "Remote Markdown is limited to 2 MB.", uri, TRUE);
        } else {
            GError *decode_error = NULL;
            char *encoding = NULL;
            char *text = textfile_decode((const guint8 *)(raw ? raw : ""), len, &encoding, &decode_error);
            g_free(encoding);
            if (text == NULL) {
                char *msg = g_strdup_printf("Could not decode the response:\n%s",
                                            decode_error ? decode_error->message : "unknown encoding");
                doc_show_message(tab, "Markdown fetch failed", msg, uri, TRUE);
                g_free(msg);
                g_clear_error(&decode_error);
            } else {
                char *title = doc_title_from_uri(uri);
                char *html = docview_markdown_page(title, text, FALSE, "", tab->app->doc_js);
                tab->doc_mode = DOC_MD_REMOTE;
                doc_load_html(tab, html, uri);
                g_free(html);
                g_free(title);
                g_free(text);
            }
        }
    }
    if (bytes) g_bytes_unref(bytes);
    g_free(uri);
    doc_fetch_free(f);
}

static void doc_fetch_start(Tab *tab, const char *uri) {
    App *app = tab->app;
    if (app->doc_session == NULL) {
        app->doc_session = soup_session_new();
        soup_session_set_timeout(app->doc_session, 20);
    }
    tab->doc_mode = DOC_MD_REMOTE;
    g_clear_pointer(&tab->doc_path, g_free);
    tab->doc_gen++;
    guint gen = tab->doc_gen;
    DocFetch *f = g_new0(DocFetch, 1);
    f->app = app;
    f->tab = tab;
    f->uri = g_strdup(uri);
    f->gen = gen;
    SoupMessage *msg = soup_message_new("GET", uri);
    if (msg == NULL) {
        doc_show_message(tab, "Markdown fetch failed", "The address is not a valid URL.", uri, FALSE);
        doc_fetch_free(f);
        return;
    }
    SoupMessageHeaders *headers = soup_message_get_request_headers(msg);
    soup_message_headers_replace(headers, "Accept", "text/markdown, text/plain, text/x-markdown, */*;q=0.5");
    f->msg = msg;
    char *html = docview_message_page("Loading Markdown", "Fetching the Markdown file…", FALSE, app->doc_js);
    doc_load_html(tab, html, uri);
    g_free(html);
    // doc_load_html does not bump doc_gen, and the loading page keeps the
    // source URI so a later Reload button still knows what to fetch.
    tab->doc_mode = DOC_MD_REMOTE;
    soup_session_send_and_read_async(app->doc_session, msg, G_PRIORITY_DEFAULT, NULL,
                                     on_doc_fetch_response, f);
}

static char *archive_stem(const char *base) {
    const char *strip[] = {".tar.gz", ".markdown", ".zip", ".tar", ".tgz", NULL};
    gsize blen = strlen(base);
    for (int i = 0; strip[i]; i++) {
        gsize slen = strlen(strip[i]);
        if (blen > slen && g_ascii_strcasecmp(base + blen - slen, strip[i]) == 0)
            return g_strndup(base, blen - slen);
    }
    return g_strdup(base);
}

static void doc_extract_archive(Tab *tab) {
    if (tab == NULL || tab->doc_mode != DOC_ARCHIVE || tab->doc_path == NULL) return;
    GError *error = NULL;
    Archive *archive = archive_open(tab->doc_path, &error);
    if (archive == NULL) {
        char *msg = g_strdup_printf("Extract failed: %s", error ? error->message : "cannot open archive");
        doc_status(tab, msg, TRUE);
        g_free(msg);
        g_clear_error(&error);
        doc_eval_js(tab, "(function(){var b=document.getElementById('extract-btn');if(b)b.disabled=false;})()");
        return;
    }
    char *parent = g_path_get_dirname(tab->doc_path);
    char *base = g_path_get_basename(tab->doc_path);
    char *stem = archive_stem(base);
    char *folder = g_strdup_printf("%s-extracted", stem);
    char *target = downloads_unique_path(parent, folder);
    gboolean ok = archive_extract(archive, target, &error);
    if (ok) {
        char *msg = g_strdup_printf("Extracted %u entries to %s", archive_entry_count(archive), target);
        doc_status(tab, msg, FALSE);
        g_free(msg);
    } else {
        char *msg = g_strdup_printf("Extract failed: %s", error ? error->message : "unknown error");
        doc_status(tab, msg, TRUE);
        g_free(msg);
        g_clear_error(&error);
        doc_eval_js(tab, "(function(){var b=document.getElementById('extract-btn');if(b)b.disabled=false;})()");
    }
    archive_free(archive);
    g_free(target);
    g_free(folder);
    g_free(stem);
    g_free(base);
    g_free(parent);
}

static void doc_save_markdown(Tab *tab, const char *content) {
    if (tab == NULL || tab->doc_mode != DOC_MD_LOCAL || tab->doc_path == NULL) return;
    const char *text = content ? content : "";
    GError *error = NULL;
    if (!g_file_set_contents(tab->doc_path, text, -1, &error)) {
        char *msg = g_strdup_printf("Save failed: %s", error ? error->message : "unknown error");
        doc_status(tab, msg, TRUE);
        g_free(msg);
        g_clear_error(&error);
        return;
    }
    char *html = markdown_render(text);
    doc_set_html(tab, html);
    g_free(html);
    doc_status(tab, "Saved", FALSE);
}

static gboolean doc_handle_navigation(Tab *tab, WebKitPolicyDecision *decision, const char *uri) {
    if (tab == NULL || uri == NULL) return FALSE;
    if (g_str_has_prefix(uri, "file://")) {
        char *path = g_filename_from_uri(uri, NULL, NULL);
        if (path == NULL) return FALSE;
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            g_free(path);
            return FALSE;
        }
        if (docview_is_markdown_name(path)) {
            webkit_policy_decision_ignore(decision);
            doc_reset(tab);
            doc_open_local_markdown(tab, path, uri);
            g_free(path);
            return TRUE;
        }
        if (docview_is_archive_name(path)) {
            webkit_policy_decision_ignore(decision);
            doc_reset(tab);
            doc_open_local_archive(tab, path, uri);
            g_free(path);
            return TRUE;
        }
        if (docview_is_pdf_name(path)) {
            // WebKitGTK's built-in PDF view handles file:// .pdf directly.
            g_free(path);
            return FALSE;
        }
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        gboolean text_candidate = textfile_extension_supported(path) || strchr(base, '.') == NULL;
        if (text_candidate) {
            doc_reset(tab);
            if (doc_open_local_text(tab, path, uri)) {
                webkit_policy_decision_ignore(decision);
                g_free(path);
                return TRUE;
            }
        }
        g_free(path);
        return FALSE;
    }
    if ((g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://")) &&
        docview_is_markdown_name(uri)) {
        webkit_policy_decision_ignore(decision);
        doc_reset(tab);
        doc_fetch_start(tab, uri);
        return TRUE;
    }
    return FALSE;
}

static void on_doc_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (tab == NULL || value == NULL || !jsc_value_is_object(value)) return;
    char *action = jsc_string_prop(value, "action");
    if (action == NULL) return;
    if (strcmp(action, "save") == 0) {
        char *content = jsc_string_prop(value, "content");
        doc_save_markdown(tab, content ? content : "");
        g_free(content);
    } else if (strcmp(action, "preview") == 0) {
        if (tab->doc_mode == DOC_MD_LOCAL) {
            char *content = jsc_string_prop(value, "content");
            char *html = markdown_render(content ? content : "");
            doc_set_html(tab, html);
            g_free(html);
            doc_status(tab, "Preview", FALSE);
            g_free(content);
        }
    } else if (strcmp(action, "reload") == 0) {
        if (tab->doc_mode == DOC_MD_REMOTE && tab->doc_uri != NULL) {
            char *uri = g_strdup(tab->doc_uri);
            doc_fetch_start(tab, uri);
            g_free(uri);
        }
    } else if (strcmp(action, "extract") == 0) {
        doc_extract_archive(tab);
    }
    g_free(action);
}

// ── the application menu ────────────────────────────────────────────────────

static gboolean is_web_uri(const char *uri) {
    return uri != NULL && (g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://"));
}

static void menu_fill_context(App *app, MenuContext *ctx) {
    memset(ctx, 0, sizeof(*ctx));
    Tab *tab = app->active;
    ctx->has_tab = tab != NULL;
    ctx->private_tab = tab != NULL && tab->is_private;
    const char *uri = tab ? tab_url(tab) : NULL;
    ctx->web_page = is_web_uri(uri);
    if (tab != NULL) {
        WebKitWebView *view = WEBKIT_WEB_VIEW(tab->view);
        ctx->can_back = webkit_web_view_can_go_back(view);
        ctx->can_forward = webkit_web_view_can_go_forward(view);
        ctx->reader = tab->reader;
        ctx->in_split = tab->split_id != 0;
        ctx->bookmarked = ctx->web_page && bookmarks_contains(app->bookmarks, uri);
    }
    ctx->find_open = find_open(app);
    ctx->closed_tabs = app->closed->len > 0;
    ctx->space_count = app->spaces->len;
    if (app->active_space != NULL) {
        guint space_index = 0;
        if (g_ptr_array_find(app->spaces, app->active_space, &space_index))
            ctx->space_index = space_index + 1;
        ctx->tab_count = app->active_space->tabs->len;
        if (tab != NULL) {
            guint index = 0;
            if (g_ptr_array_find(app->active_space->tabs, tab, &index)) ctx->tab_index = index + 1;
        }
    }
    ctx->sidebar = app->settings->sidebar;
    ctx->compact_sidebar = app->settings->sidebar_icons_only;
    ctx->top_tabs = app->settings->layout == LAYOUT_TOP_TABS;
    ctx->theme = settings_theme_name(app->settings->theme);
    ctx->block_ads = app->settings->block_ads;
    ctx->restore_session = app->settings->restore_session;
    ctx->bookmarks_bar = app->settings->bookmarks_bar;
    ctx->inspector_available = app->settings->web_inspector;
    ctx->developer_mode = app->devmode != NULL &&
                          devmode_is_on(app->devmode, uri, app->settings->developer_local);
    ctx->full_screen = gtk_window_is_fullscreen(GTK_WINDOW(app->window));
    ctx->has_media = tab != NULL && (tab->media_active || tab->pip_state_valid);
    ctx->floating = app->pip_window != NULL && app->pip_tab == tab;
    gboolean panel = gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer));
    ctx->panel_bookmarks = panel && app->panel_mode == PANEL_BOOKMARKS;
    ctx->panel_history = panel && app->panel_mode == PANEL_HISTORY;
    ctx->panel_downloads = panel && app->panel_mode == PANEL_DOWNLOADS;
    ctx->panel_outline = panel && app->panel_mode == PANEL_OUTLINE;
    ctx->autoscroll = tab != NULL && tab->autoscroll;
    ctx->ai_enabled = app->settings->ai_enabled;
}

// ── layouts, top tab strip, media panel, configurable sidebar buttons ──────

static void on_top_tab_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Tab *tab = data;
    if (tab != NULL && tab->app != NULL) activate_tab(tab->app, tab);
}

static void on_top_back_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->active != NULL) webkit_web_view_go_back(WEBKIT_WEB_VIEW(app->active->view));
}

static void on_top_forward_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->active != NULL) webkit_web_view_go_forward(WEBKIT_WEB_VIEW(app->active->view));
}

static void on_top_reload_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->active != NULL) doc_reload_tab(app->active);
}

static void update_top_nav(App *app) {
    if (app->back_button == NULL) return;
    gboolean has = app->active != NULL && app->active->view != NULL;
    WebKitWebView *view = has ? WEBKIT_WEB_VIEW(app->active->view) : NULL;
    gtk_widget_set_sensitive(app->back_button, has && webkit_web_view_can_go_back(view));
    gtk_widget_set_sensitive(app->forward_button, has && webkit_web_view_can_go_forward(view));
    gtk_widget_set_sensitive(app->reload_button, has);
}

static void rebuild_top_tabs(App *app) {
    if (app->top_tabs_box == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->top_tabs_box)) != NULL)
        gtk_box_remove(GTK_BOX(app->top_tabs_box), child);
    Space *space = app->active_space;
    if (space != NULL) {
        for (guint i = 0; i < space->tabs->len; i++) {
            Tab *tab = g_ptr_array_index(space->tabs, i);
            GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
            gtk_widget_add_css_class(box, "top-tab");
            if (tab == space->active || tab == app->active) gtk_widget_add_css_class(box, "active");
            if (tab->is_private) gtk_widget_add_css_class(box, "private");
            char *shown = tab_display_title(tab);
            GtkWidget *title = gtk_button_new_with_label(shown);
            gtk_widget_add_css_class(title, "top-tab-title");
            gtk_widget_set_focusable(title, TRUE);
            GtkWidget *title_label = gtk_button_get_child(GTK_BUTTON(title));
            if (title_label != NULL && GTK_IS_LABEL(title_label)) {
                gtk_label_set_ellipsize(GTK_LABEL(title_label), PANGO_ELLIPSIZE_END);
                gtk_label_set_max_width_chars(GTK_LABEL(title_label), 24);
            }
            const char *uri = tab_url(tab);
            gtk_widget_set_tooltip_text(title, uri && uri[0] ? uri : shown);
            char *tab_acc = g_strdup_printf("Tab: %s", shown);
            widget_set_accessible_label(title, tab_acc);
            g_free(tab_acc);
            g_signal_connect(title, "clicked", G_CALLBACK(on_top_tab_clicked), tab);
            GtkWidget *close = gtk_button_new_with_label("\xe2\x9c\x95");
            gtk_widget_add_css_class(close, "top-tab-close");
            gtk_widget_set_focusable(close, TRUE);
            gtk_widget_set_tooltip_text(close, "Close tab");
            char *top_close_acc = g_strdup_printf("Close tab: %s", shown);
            widget_set_accessible_label(close, top_close_acc);
            g_free(top_close_acc);
            g_signal_connect(close, "clicked", G_CALLBACK(on_close_clicked), tab);
            g_free(shown);
            gtk_box_append(GTK_BOX(box), title);
            gtk_box_append(GTK_BOX(box), close);
            gtk_box_append(GTK_BOX(app->top_tabs_box), box);
        }
    }
    update_top_nav(app);
}

static void on_media_title_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Tab *tab = data;
    if (tab != NULL && tab->app != NULL) activate_tab(tab->app, tab);
}

static void on_media_play_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Tab *tab = data;
    if (tab == NULL || tab->view == NULL) return;
    const char *js = tab->media_playing
        ? "(function(){var m=document.querySelectorAll('audio,video');for(var i=0;i<m.length;i++){try{m[i].pause();}catch(e){}}})()"
        : "(function(){var m=document.querySelectorAll('audio,video');for(var i=0;i<m.length;i++){try{var p=m[i].play();if(p&&p.catch)p.catch(function(){});}catch(e){}}})()";
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
}

static void on_media_mute_clicked(GtkButton *button, gpointer data) {
    (void)button;
    Tab *tab = data;
    if (tab == NULL || tab->view == NULL) return;
    const char *js =
        "(function(){var m=document.querySelectorAll('audio,video');if(!m.length)return;"
        "var muted=m[0].muted;for(var i=0;i<m.length;i++){m[i].muted=!muted;}})()";
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
}

static void rebuild_media_panel(App *app) {
    if (app->media_rows == NULL || app->media_panel == NULL) return;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->media_rows)) != NULL)
        gtk_box_remove(GTK_BOX(app->media_rows), child);
    gboolean any = FALSE;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (!tab->media_active) continue;
            any = TRUE;
            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            gtk_widget_add_css_class(row, "media-row");
            const char *name = tab->media_title && tab->media_title[0] ? tab->media_title : tab->name;
            char *text = g_strdup_printf("%s  %s", tab->media_playing ? "\xe2\x96\xb6" : "\xe2\x8f\xb8", name);
            GtkWidget *title = gtk_button_new_with_label(text);
            g_free(text);
            gtk_widget_add_css_class(title, "media-title");
            gtk_widget_set_focusable(title, TRUE);
            gtk_widget_set_tooltip_text(title, "Go to the tab");
            GtkWidget *title_label = gtk_button_get_child(GTK_BUTTON(title));
            if (title_label != NULL && GTK_IS_LABEL(title_label)) {
                gtk_label_set_ellipsize(GTK_LABEL(title_label), PANGO_ELLIPSIZE_END);
                gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
            }
            g_signal_connect(title, "clicked", G_CALLBACK(on_media_title_clicked), tab);
            gtk_box_append(GTK_BOX(row), title);
            GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
            GtkWidget *play = gtk_button_new_with_label(tab->media_playing ? "Pause" : "Play");
            gtk_widget_add_css_class(play, "media-button");
            gtk_widget_set_focusable(play, TRUE);
            g_signal_connect(play, "clicked", G_CALLBACK(on_media_play_clicked), tab);
            GtkWidget *mute = gtk_button_new_with_label(tab->media_muted ? "Unmute" : "Mute");
            gtk_widget_add_css_class(mute, "media-button");
            gtk_widget_set_focusable(mute, TRUE);
            g_signal_connect(mute, "clicked", G_CALLBACK(on_media_mute_clicked), tab);
            gtk_box_append(GTK_BOX(controls), play);
            gtk_box_append(GTK_BOX(controls), mute);
            gtk_box_append(GTK_BOX(row), controls);
            gtk_box_append(GTK_BOX(app->media_rows), row);
        }
    }
    gtk_widget_set_visible(app->media_panel, any && !app->settings->sidebar_icons_only);
}

// ── Picture in Picture: floating media window, page bridge, MPRIS ─────────
//
// The page's data/pip.js reports the active media and, while the window is
// open, sends ~8 fps of the video as RGBA canvas frames over "searchpip".
// Frames are shown in a small always-on-top GTK window. When a cross-origin
// video taints the canvas, the app falls back to cropping a WebKit snapshot
// of the video's rect (and to a control-only view when that snapshot is
// blank). Audio-only media gets the same window with title, play/pause,
// mute and seek. The web view never leaves its tab, so playback position is
// kept by construction.

static double jsc_double_prop(JSCValue *obj, const char *name, double fallback) {
    JSCValue *v = jsc_value_object_get_property(obj, name);
    if (v == NULL) return fallback;
    double d = fallback;
    if (jsc_value_is_number(v)) d = jsc_value_to_double(v);
    g_object_unref(v);
    return d;
}

static gboolean pip_tab_has_media(Tab *tab) {
    return tab != NULL && (tab->media_active || tab->pip_state_valid);
}

static gboolean pip_tab_playing(Tab *tab) {
    if (tab == NULL) return FALSE;
    return tab->pip_state_valid ? tab->pip_playing : tab->media_playing;
}

// Best-effort always-on-top on X11. GTK 4 dropped gtk_window_set_keep_above;
// on X11 the _NET_WM_STATE_ABOVE atom is set directly and announced to the
// window manager with a ClientMessage. Wayland has no protocol for it, where
// the transient parent still keeps the float with the browser window.
static void pip_x11_above(GtkWidget *win) {
    if (win == NULL || !GTK_IS_NATIVE(win)) return;
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(win));
    if (surface == NULL) return;
    GdkDisplay *display = gdk_surface_get_display(surface);
    if (display == NULL) return;
    GType x11_type = g_type_from_name("GdkX11Display");
    if (x11_type == 0 || !g_type_is_a(G_OBJECT_TYPE(display), x11_type)) return;

    static gpointer (*get_xid)(gpointer) = NULL;
    static gboolean looked_up = FALSE;
    if (!looked_up) {
        looked_up = TRUE;
        GModule *self = g_module_open(NULL, G_MODULE_BIND_LAZY);
        if (self != NULL) {
            union { gpointer fn; gpointer(*typed)(gpointer); } u;
            if (g_module_symbol(self, "gdk_x11_surface_get_xid", &u.fn)) get_xid = u.typed;
        }
    }
    if (get_xid == NULL) return;
    unsigned long xid = (unsigned long)get_xid(surface);
    if (xid == 0) return;

    GModule *xlib = g_module_open("libX11.so.6", G_MODULE_BIND_LAZY);
    if (xlib == NULL) return;
    void *(*open_display)(const char *) = NULL;
    unsigned long (*intern_atom)(void *, const char *, int) = NULL;
    int (*change_property)(void *, unsigned long, unsigned long, unsigned long, int, int,
                           const unsigned char *, int) = NULL;
    int (*send_event)(void *, unsigned long, int, long, void *) = NULL;
    unsigned long (*root_window)(void *) = NULL;
    int (*flush)(void *) = NULL;
    int (*close_display)(void *) = NULL;
    gboolean ok = g_module_symbol(xlib, "XOpenDisplay", (gpointer *)&open_display) &&
                  g_module_symbol(xlib, "XInternAtom", (gpointer *)&intern_atom) &&
                  g_module_symbol(xlib, "XChangeProperty", (gpointer *)&change_property) &&
                  g_module_symbol(xlib, "XSendEvent", (gpointer *)&send_event) &&
                  g_module_symbol(xlib, "XDefaultRootWindow", (gpointer *)&root_window) &&
                  g_module_symbol(xlib, "XFlush", (gpointer *)&flush) &&
                  g_module_symbol(xlib, "XCloseDisplay", (gpointer *)&close_display);
    if (!ok) return;
    void *dpy = open_display(NULL);
    if (dpy == NULL) return;
    unsigned long state_atom = intern_atom(dpy, "_NET_WM_STATE", 0);
    unsigned long above_atom = intern_atom(dpy, "_NET_WM_STATE_ABOVE", 0);
    if (state_atom != 0 && above_atom != 0) {
        // ClientMessage: _NET_WM_STATE_ADD for this window.
        struct {
            int type;
            unsigned long serial;
            int send_event;
            void *display;
            unsigned long window;
            unsigned long message_type;
            int format;
            long data[5];
        } ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = 33; // ClientMessage
        ev.display = dpy;
        ev.window = xid;
        ev.message_type = state_atom;
        ev.format = 32;
        ev.data[0] = 1; // _NET_WM_STATE_ADD
        ev.data[1] = (long)above_atom;
        ev.data[2] = 0;
        ev.data[3] = 1; // source indication: normal app
        unsigned long root = root_window(dpy);
        send_event(dpy, root, 0, 0x180000L, &ev);
        // Also set the property itself, so a window manager without EWMH
        // (and tools like xprop) see the state.
        change_property(dpy, xid, state_atom, 4 /* XA_ATOM */, 32, 0,
                        (const unsigned char *)&above_atom, 1);
    }
    flush(dpy);
    close_display(dpy);
}

static void on_pip_window_map(GtkWidget *widget, gpointer data) {
    (void)data;
    pip_x11_above(widget);
}

static void pip_close(App *app, gboolean return_to_tab);

static void pip_send_command(Tab *tab, PipCommand cmd, double value, gboolean has_value) {
    if (tab == NULL || tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view)) return;
    char *js = pip_js_command(cmd, value, has_value);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);
}

static void pip_refresh_ui(App *app) {
    if (app == NULL || app->pip_window == NULL || app->pip_tab == NULL) return;
    Tab *tab = app->pip_tab;
    if (tab->view == NULL) {
        pip_close(app, FALSE);
        return;
    }
    const char *title = tab->media_title && tab->media_title[0] ? tab->media_title
                        : (tab->name && tab->name[0] ? tab->name : "Media");
    if (app->pip_title != NULL) gtk_label_set_text(GTK_LABEL(app->pip_title), title);
    if (app->pip_host != NULL) {
        const char *host = tab->pip_host != NULL ? tab->pip_host : "";
        gtk_label_set_text(GTK_LABEL(app->pip_host), host);
    }
    if (app->pip_play != NULL)
        gtk_button_set_label(GTK_BUTTON(app->pip_play), pip_tab_playing(tab) ? "Pause" : "Play");
    if (app->pip_mute != NULL)
        gtk_button_set_label(GTK_BUTTON(app->pip_mute),
                             (tab->pip_state_valid ? tab->pip_muted : tab->media_muted) ? "Unmute" : "Mute");
    if (app->pip_skip != NULL)
        gtk_widget_set_visible(app->pip_skip, tab->pip_ad && pip_host_supports_skip_ad(tab->pip_host));
    if (app->pip_time != NULL) {
        char *prog = pip_format_progress(tab->pip_time, tab->pip_duration > 0 ? tab->pip_duration : -1);
        gtk_label_set_text(GTK_LABEL(app->pip_time), prog);
        g_free(prog);
    }
    if (app->pip_scale != NULL) {
        app->pip_scale_updating = TRUE;
        double dur = tab->pip_duration;
        if (dur > 0) {
            gtk_range_set_range(GTK_RANGE(app->pip_scale), 0, dur);
            double t = tab->pip_time;
            if (t < 0) t = 0;
            if (t > dur) t = dur;
            gtk_range_set_value(GTK_RANGE(app->pip_scale), t);
        } else {
            gtk_range_set_range(GTK_RANGE(app->pip_scale), 0, 1);
            gtk_range_set_value(GTK_RANGE(app->pip_scale), 0);
        }
        gtk_widget_set_sensitive(app->pip_scale, dur > 0);
        app->pip_scale_updating = FALSE;
    }
    if (app->pip_placeholder != NULL && app->pip_picture != NULL) {
        if (!tab->pip_has_video) {
            gtk_label_set_text(GTK_LABEL(app->pip_placeholder),
                               pip_tab_playing(tab) ? "\xe2\x99\xaa Audio playing" : "\xe2\x99\xaa Audio paused");
            gtk_widget_set_visible(app->pip_placeholder, TRUE);
            gtk_widget_set_visible(app->pip_picture, FALSE);
        } else if (!app->pip_had_frame) {
            gtk_label_set_text(GTK_LABEL(app->pip_placeholder),
                               app->pip_preview_failed ? "Video preview unavailable \xe2\x80\x94 controls still work"
                                                       : "Starting video\xe2\x80\xa6");
            gtk_widget_set_visible(app->pip_placeholder, TRUE);
            gtk_widget_set_visible(app->pip_picture, FALSE);
        } else {
            gtk_widget_set_visible(app->pip_placeholder, FALSE);
            gtk_widget_set_visible(app->pip_picture, TRUE);
        }
    }
}

static void pip_show_frame(App *app, Tab *tab, const guint8 *rgba, int w, int h) {
    if (app == NULL || tab == NULL || app->pip_window == NULL || app->pip_tab != tab) return;
    if (rgba == NULL || w <= 0 || h <= 0) return;
    GBytes *bytes = g_bytes_new(rgba, (gsize)w * (gsize)h * 4);
    GdkTexture *tex = gdk_memory_texture_new(w, h, GDK_MEMORY_R8G8B8A8, bytes, (gsize)w * 4);
    g_bytes_unref(bytes);
    if (tex == NULL) return;
    gtk_picture_set_paintable(GTK_PICTURE(app->pip_picture), GDK_PAINTABLE(tex));
    g_object_unref(tex);
    app->pip_had_frame = TRUE;
    app->pip_preview_failed = FALSE;
    app->pip_last_frame_us = g_get_monotonic_time();
    gtk_widget_set_visible(app->pip_picture, TRUE);
    gtk_widget_set_visible(app->pip_placeholder, FALSE);
}

typedef struct {
    App *app;
    guint gen;
    guint state_id;
} PipFrameCtx;

static void on_pip_snapshot_ready(GObject *source_object, GAsyncResult *res, gpointer data) {
    PipFrameCtx *ctx = data;
    App *app = ctx->app;
    GError *error = NULL;
    GdkTexture *texture = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source_object), res, &error);
    if (error != NULL) g_error_free(error);
    app->pip_snapshot_pending = FALSE;
    Tab *tab = find_tab_by_state(app, ctx->state_id);
    if (texture != NULL && tab != NULL && app->pip_tab == tab && app->pip_window != NULL &&
        app->pip_gen == ctx->gen) {
        int tw = gdk_texture_get_width(texture);
        int th = gdk_texture_get_height(texture);
        int cx = 0, cy = 0, cw = 0, ch = 0;
        if (tw > 0 && th > 0 &&
            pip_crop_rect(tab->pip_rect_x, tab->pip_rect_y, tab->pip_rect_w, tab->pip_rect_h,
                          tab->pip_vw, tab->pip_vh, tw, th, &cx, &cy, &cw, &ch)) {
            GdkTextureDownloader *dl = gdk_texture_downloader_new(texture);
            gdk_texture_downloader_set_format(dl, GDK_MEMORY_R8G8B8A8);
            gsize stride = 0;
            GBytes *bytes = gdk_texture_downloader_download_bytes(dl, &stride);
            gdk_texture_downloader_free(dl);
            if (bytes != NULL) {
                gsize n = 0;
                const guint8 *raw = g_bytes_get_data(bytes, &n);
                if (raw != NULL && stride >= (gsize)tw * 4 && (gsize)th * stride <= n) {
                    guint8 *tight = NULL;
                    const guint8 *src = raw;
                    if (stride != (gsize)tw * 4) {
                        tight = g_malloc((gsize)tw * 4 * (gsize)th);
                        for (int row = 0; row < th; row++)
                            memcpy(tight + (gsize)row * (gsize)tw * 4, raw + (gsize)row * stride,
                                   (gsize)tw * 4);
                        src = tight;
                    }
                    guint8 *crop = pip_crop_rgba(src, tw, th, cx, cy, cw, ch);
                    if (crop != NULL && g_getenv("SEARCH_PIP_DEBUG") != NULL) {
                        int mn = 255, mx = 0;
                        for (int i = 0; i < cw * ch; i++) {
                            for (int c = 0; c < 3; c++) {
                                int v = crop[i * 4 + c];
                                if (v < mn) mn = v;
                                if (v > mx) mx = v;
                            }
                        }
                        g_printerr("search: pip snapshot %dx%d from %dx%d range=%d dark=%d flat=%d\n",
                                   cw, ch, tw, th, mx - mn, pip_rgba_is_dark(crop, cw, ch),
                                   pip_rgba_is_flat(crop, cw, ch));
                    }
                    if (crop != NULL &&
                        (pip_rgba_is_dark(crop, cw, ch) || pip_rgba_is_flat(crop, cw, ch) ||
                         pip_rgba_is_blank(crop, cw, ch))) {
                        g_free(crop);
                        crop = NULL;
                    }
                    if (crop != NULL) {
                        pip_show_frame(app, tab, crop, cw, ch);
                        g_free(crop);
                    } else if (!app->pip_had_frame) {
                        app->pip_preview_failed = TRUE;
                        pip_refresh_ui(app);
                    }
                    g_free(tight);
                }
                g_bytes_unref(bytes);
            }
        }
    }
    if (texture != NULL) g_object_unref(texture);
    g_free(ctx);
}

static gboolean pip_snapshot_tick(gpointer data) {
    App *app = data;
    if (app->pip_window == NULL || app->pip_tab == NULL) {
        app->pip_snapshot_source = 0;
        return G_SOURCE_REMOVE;
    }
    Tab *tab = app->pip_tab;
    if (tab->view == NULL || !WEBKIT_IS_WEB_VIEW(tab->view) || !tab->pip_has_video) return G_SOURCE_CONTINUE;
    gint64 now = g_get_monotonic_time();
    gboolean canvas_live = tab->pip_canvas && app->pip_had_frame &&
                           (now - app->pip_last_frame_us) < 1500000;
    if (!canvas_live && !app->pip_snapshot_pending &&
        tab->pip_rect_w > 0 && tab->pip_rect_h > 0 && tab->pip_vw > 0 && tab->pip_vh > 0) {
        app->pip_snapshot_pending = TRUE;
        PipFrameCtx *ctx = g_new0(PipFrameCtx, 1);
        ctx->app = app;
        ctx->gen = app->pip_gen;
        ctx->state_id = tab->state_id;
        webkit_web_view_get_snapshot(WEBKIT_WEB_VIEW(tab->view), WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                     WEBKIT_SNAPSHOT_OPTIONS_NONE, NULL, on_pip_snapshot_ready, ctx);
    }
    return G_SOURCE_CONTINUE;
}

static void on_pip_message(WebKitUserContentManager *manager, JSCValue *value, gpointer data) {
    (void)manager;
    Tab *tab = data;
    if (tab == NULL || tab->app == NULL || value == NULL || !jsc_value_is_object(value)) return;
    App *app = tab->app;
    char *type = jsc_string_prop(value, "type");
    if (g_strcmp0(type, "frame") == 0) {
        char *err = jsc_string_prop(value, "error");
        if (err != NULL && err[0] != '\0') {
            tab->pip_canvas = FALSE;
            g_free(err);
        } else {
            g_free(err);
            char *b64 = jsc_string_prop(value, "rgba");
            int w = (int)jsc_double_prop(value, "w", 0);
            int h = (int)jsc_double_prop(value, "h", 0);
            gsize len = 0;
            guint8 *rgba = pip_decode_rgba_frame(b64, w, h, &len);
            if (rgba != NULL) {
                if (g_getenv("SEARCH_PIP_DEBUG") != NULL) {
                    int mn = 255, mx = 0;
                    for (int i = 0; i < w * h; i++) {
                        for (int c = 0; c < 3; c++) {
                            int v = rgba[i * 4 + c];
                            if (v < mn) mn = v;
                            if (v > mx) mx = v;
                        }
                    }
                    g_printerr("search: pip canvas %dx%d range=%d dark=%d flat=%d\n", w, h, mx - mn,
                               pip_rgba_is_dark(rgba, w, h), pip_rgba_is_flat(rgba, w, h));
                }
                if (pip_rgba_is_dark(rgba, w, h)) {
                    // The decoder has not painted (or WebKit's video sink
                    // cannot be read back into a canvas): let the snapshot
                    // crop take over instead of showing a black frame.
                    tab->pip_canvas = FALSE;
                } else if (pip_rgba_is_flat(rgba, w, h)) {
                    // A blank single-colour frame: wait for the next one and
                    // let the snapshot crop try in the meantime.
                    tab->pip_canvas = FALSE;
                } else {
                    tab->pip_canvas = TRUE;
                    if (app->pip_tab == tab && app->pip_window != NULL)
                        pip_show_frame(app, tab, rgba, w, h);
                }
                g_free(rgba);
            } else {
                tab->pip_canvas = FALSE;
            }
            g_free(b64);
        }
        g_free(type);
        return;
    }
    if (g_strcmp0(type, "state") != 0) {
        g_free(type);
        return;
    }
    g_free(type);

    gboolean active = jsc_bool_prop(value, "active", FALSE);
    gboolean was_valid = tab->pip_state_valid;
    gboolean was_playing = tab->pip_playing;
    char *old_title = g_strdup(tab->media_title ? tab->media_title : "");
    gboolean was_ad = tab->pip_ad;

    if (!active) {
        tab->pip_state_valid = FALSE;
        tab->pip_playing = FALSE;
        tab->pip_ad = FALSE;
        tab->pip_canvas = FALSE;
        if (app->pip_tab == tab) pip_close(app, FALSE);
        if (was_valid) {
            rebuild_media_panel(app);
            menu_refresh(app);
            mpris_update(app);
        }
        g_free(old_title);
        return;
    }

    gboolean playing = jsc_bool_prop(value, "playing", FALSE);
    gboolean muted = jsc_bool_prop(value, "muted", FALSE);
    gboolean has_video = jsc_bool_prop(value, "hasVideo", FALSE);
    char *title = jsc_string_prop(value, "title");
    char *host = jsc_string_prop(value, "host");
    double time = jsc_double_prop(value, "time", 0);
    double duration = jsc_double_prop(value, "duration", 0);
    double volume = jsc_double_prop(value, "volume", 1);
    double vw = jsc_double_prop(value, "vw", 0);
    double vh = jsc_double_prop(value, "vh", 0);
    double rx = 0, ry = 0, rw = 0, rh = 0;
    JSCValue *rect = jsc_value_object_get_property(value, "rect");
    if (rect != NULL && jsc_value_is_object(rect)) {
        rx = jsc_double_prop(rect, "x", 0);
        ry = jsc_double_prop(rect, "y", 0);
        rw = jsc_double_prop(rect, "w", 0);
        rh = jsc_double_prop(rect, "h", 0);
    }
    if (rect != NULL) g_object_unref(rect);

    tab->pip_state_valid = TRUE;
    tab->pip_playing = playing;
    tab->pip_muted = muted;
    tab->pip_has_video = has_video;
    tab->pip_time = time;
    if (g_getenv("SEARCH_PIP_DEBUG") != NULL && app->pip_tab == tab)
        g_printerr("search: state time=%.2f dur=%.2f playing=%d\n", time, duration, playing);
    tab->pip_duration = duration;
    tab->pip_volume = volume;
    tab->pip_rect_x = rx;
    tab->pip_rect_y = ry;
    tab->pip_rect_w = rw;
    tab->pip_rect_h = rh;
    tab->pip_vw = vw;
    tab->pip_vh = vh;
    tab->pip_youtube = jsc_bool_prop(value, "youtube", FALSE) || pip_host_is_youtube(host);
    tab->pip_soundcloud = jsc_bool_prop(value, "soundcloud", FALSE) || pip_host_is_soundcloud(host);
    g_free(tab->pip_host);
    tab->pip_host = g_steal_pointer(&host);
    tab->pip_ad = jsc_bool_prop(value, "ad", FALSE) && pip_host_supports_skip_ad(tab->pip_host);

    if (title != NULL && title[0] != '\0' && g_strcmp0(tab->media_title, title) != 0) {
        g_free(tab->media_title);
        tab->media_title = g_steal_pointer(&title);
        rebuild_media_panel(app);
    }
    g_free(title);

    gboolean changed = !was_valid || was_playing != playing || was_ad != tab->pip_ad ||
                       g_strcmp0(old_title, tab->media_title ? tab->media_title : "") != 0 ||
                       muted != tab->media_muted;
    if (!tab->media_active) tab->media_active = TRUE;
    if (changed) {
        menu_refresh(app);
        mpris_update(app);
    }
    if (app->pip_tab == tab && app->pip_window != NULL) pip_refresh_ui(app);
    g_free(old_title);
}

static void on_pip_close_request(GtkWindow *window, gpointer data) {
    (void)window;
    App *app = data;
    pip_close(app, TRUE);
}

static void on_pip_play_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->pip_tab == NULL) return;
    pip_send_command(app->pip_tab, pip_tab_playing(app->pip_tab) ? PIP_CMD_PAUSE : PIP_CMD_PLAY, 0, FALSE);
}

static void on_pip_mute_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    Tab *tab = app->pip_tab;
    if (tab == NULL) return;
    gboolean muted = tab->pip_state_valid ? tab->pip_muted : tab->media_muted;
    pip_send_command(tab, muted ? PIP_CMD_UNMUTE : PIP_CMD_MUTE, 0, FALSE);
}

static void on_pip_skip_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->pip_tab != NULL) pip_send_command(app->pip_tab, PIP_CMD_SKIP_AD, 0, FALSE);
}

static void on_pip_back_clicked(GtkButton *button, gpointer data) {
    (void)button;
    pip_close(data, TRUE);
}

static void on_pip_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    pip_close(data, FALSE);
}

static void on_pip_seek_changed(GtkRange *range, gpointer data) {
    App *app = data;
    if (app->pip_scale_updating || app->pip_tab == NULL) return;
    pip_send_command(app->pip_tab, PIP_CMD_SEEK, gtk_range_get_value(range), TRUE);
}

static void pip_build_window(App *app) {
    GtkWidget *win = gtk_window_new();
    app->pip_window = win;
    gtk_window_set_title(GTK_WINDOW(win), "Picture in Picture");
    gtk_window_set_default_size(GTK_WINDOW(win), 420, 320);
    gtk_window_set_resizable(GTK_WINDOW(win), TRUE);
    if (app->window != NULL) gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_widget_add_css_class(win, "pip-window");
    gtk_widget_add_css_class(win, app_theme_is_dark(app) ? "dark" : "light");
    g_signal_connect(win, "close-request", G_CALLBACK(on_pip_close_request), app);
    g_signal_connect(win, "map", G_CALLBACK(on_pip_window_map), app);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "pip-box");

    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(header, "pip-header");
    app->pip_title = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(app->pip_title), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(app->pip_title), 0.0f);
    gtk_widget_add_css_class(app->pip_title, "pip-title");
    gtk_widget_set_hexpand(app->pip_title, TRUE);
    app->pip_host = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(app->pip_host), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_xalign(GTK_LABEL(app->pip_host), 0.0f);
    gtk_widget_add_css_class(app->pip_host, "pip-host");
    gtk_box_append(GTK_BOX(header), app->pip_title);
    gtk_box_append(GTK_BOX(header), app->pip_host);
    gtk_box_append(GTK_BOX(box), header);

    GtkWidget *stage = gtk_overlay_new();
    gtk_widget_add_css_class(stage, "pip-stage");
    gtk_widget_set_vexpand(stage, TRUE);
    gtk_widget_set_hexpand(stage, TRUE);
    gtk_widget_set_size_request(stage, 400, 225);
    app->pip_picture = gtk_picture_new();
    gtk_picture_set_content_fit(GTK_PICTURE(app->pip_picture), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_hexpand(app->pip_picture, TRUE);
    gtk_widget_set_vexpand(app->pip_picture, TRUE);
    gtk_widget_add_css_class(app->pip_picture, "pip-picture");
    app->pip_placeholder = gtk_label_new("");
    gtk_label_set_justify(GTK_LABEL(app->pip_placeholder), GTK_JUSTIFY_CENTER);
    gtk_label_set_wrap(GTK_LABEL(app->pip_placeholder), TRUE);
    gtk_widget_set_halign(app->pip_placeholder, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->pip_placeholder, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(app->pip_placeholder, "pip-placeholder");
    gtk_overlay_set_child(GTK_OVERLAY(stage), app->pip_picture);
    gtk_overlay_add_overlay(GTK_OVERLAY(stage), app->pip_placeholder);
    gtk_box_append(GTK_BOX(box), stage);

    GtkWidget *seekrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(seekrow, "pip-seekrow");
    app->pip_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 1);
    gtk_scale_set_draw_value(GTK_SCALE(app->pip_scale), FALSE);
    gtk_widget_set_hexpand(app->pip_scale, TRUE);
    gtk_widget_add_css_class(app->pip_scale, "pip-scale");
    g_signal_connect(app->pip_scale, "value-changed", G_CALLBACK(on_pip_seek_changed), app);
    app->pip_time = gtk_label_new("--:-- / --:--");
    gtk_widget_add_css_class(app->pip_time, "pip-time");
    gtk_box_append(GTK_BOX(seekrow), app->pip_scale);
    gtk_box_append(GTK_BOX(seekrow), app->pip_time);
    gtk_box_append(GTK_BOX(box), seekrow);

    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(controls, "pip-controls");
    app->pip_play = gtk_button_new_with_label("Pause");
    gtk_widget_add_css_class(app->pip_play, "pip-button");
    g_signal_connect(app->pip_play, "clicked", G_CALLBACK(on_pip_play_clicked), app);
    app->pip_mute = gtk_button_new_with_label("Mute");
    gtk_widget_add_css_class(app->pip_mute, "pip-button");
    g_signal_connect(app->pip_mute, "clicked", G_CALLBACK(on_pip_mute_clicked), app);
    app->pip_skip = gtk_button_new_with_label("Skip Ad");
    gtk_widget_add_css_class(app->pip_skip, "pip-button");
    gtk_widget_add_css_class(app->pip_skip, "pip-skip");
    g_signal_connect(app->pip_skip, "clicked", G_CALLBACK(on_pip_skip_clicked), app);
    gtk_widget_set_visible(app->pip_skip, FALSE);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    app->pip_back = gtk_button_new_with_label("Back to Tab");
    gtk_widget_add_css_class(app->pip_back, "pip-button");
    g_signal_connect(app->pip_back, "clicked", G_CALLBACK(on_pip_back_clicked), app);
    app->pip_close = gtk_button_new_with_label("Close");
    gtk_widget_add_css_class(app->pip_close, "pip-button");
    g_signal_connect(app->pip_close, "clicked", G_CALLBACK(on_pip_close_clicked), app);
    gtk_box_append(GTK_BOX(controls), app->pip_play);
    gtk_box_append(GTK_BOX(controls), app->pip_mute);
    gtk_box_append(GTK_BOX(controls), app->pip_skip);
    gtk_box_append(GTK_BOX(controls), spacer);
    gtk_box_append(GTK_BOX(controls), app->pip_back);
    gtk_box_append(GTK_BOX(controls), app->pip_close);
    gtk_box_append(GTK_BOX(box), controls);

    gtk_window_set_child(GTK_WINDOW(win), box);
}

static void pip_open(App *app, Tab *tab) {
    if (app == NULL) return;
    if (tab == NULL) tab = app->active;
    if (tab == NULL || tab->view == NULL) return;
    if (app->pip_window != NULL) {
        if (app->pip_tab == tab) return;
        pip_close(app, FALSE);
    }
    if (!pip_tab_has_media(tab)) return;

    pip_build_window(app);
    app->pip_tab = tab;
    app->pip_gen++;
    app->pip_had_frame = FALSE;
    app->pip_preview_failed = FALSE;
    app->pip_snapshot_pending = FALSE;
    app->pip_last_frame_us = 0;
    if (!tab->pip_state_valid) tab->pip_canvas = TRUE;
    pip_refresh_ui(app);

    // Ask the page for a fresh state and start video frames.
    char *js = pip_js_probe();
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);
    js = pip_js_frames(TRUE, 8);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(js);

    if (app->pip_snapshot_source == 0)
        app->pip_snapshot_source = g_timeout_add(150, pip_snapshot_tick, app);

    gtk_window_present(GTK_WINDOW(app->pip_window));
    menu_refresh(app);
    mpris_update(app);
}

static void pip_close(App *app, gboolean return_to_tab) {
    if (app == NULL) return;
    Tab *tab = app->pip_tab;
    app->pip_gen++;
    if (app->pip_snapshot_source != 0) {
        g_source_remove(app->pip_snapshot_source);
        app->pip_snapshot_source = 0;
    }
    app->pip_snapshot_pending = FALSE;
    if (tab != NULL && tab->view != NULL && WEBKIT_IS_WEB_VIEW(tab->view)) {
        char *js = pip_js_frames(FALSE, 8);
        webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), js, -1, NULL, NULL, NULL, NULL, NULL);
        g_free(js);
    }
    GtkWidget *win = app->pip_window;
    app->pip_window = NULL;
    app->pip_tab = NULL;
    app->pip_picture = NULL;
    app->pip_placeholder = NULL;
    app->pip_title = NULL;
    app->pip_host = NULL;
    app->pip_time = NULL;
    app->pip_scale = NULL;
    app->pip_play = NULL;
    app->pip_mute = NULL;
    app->pip_skip = NULL;
    app->pip_back = NULL;
    app->pip_close = NULL;
    app->pip_scale_updating = FALSE;
    app->pip_had_frame = FALSE;
    app->pip_preview_failed = FALSE;
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
    if (return_to_tab && tab != NULL && tab_still_open(app, tab)) activate_tab(app, tab);
    menu_refresh(app);
    mpris_update(app);
}

static void pip_toggle(App *app) {
    if (app == NULL) return;
    if (app->pip_window != NULL && app->pip_tab == app->active) {
        pip_close(app, TRUE);
        return;
    }
    if (app->active != NULL && pip_tab_has_media(app->active)) {
        pip_open(app, app->active);
        return;
    }
    if (app->pip_window != NULL) pip_close(app, FALSE);
}

// ── MPRIS (org.mpris.MediaPlayer2.search): media keys on Linux desktops ────
//
// Desktop shells route play/pause/next media keys to the active MPRIS player,
// so exposing this interface is what makes the hardware media keys work.
// Playback state comes from data/pip.js; PlayPause/Pause/Play/Next/Seek are
// forwarded to the page over the same bridge as the float window.

static const char MPRIS_XML[] =
    "<node>"
    " <interface name='org.mpris.MediaPlayer2'>"
    "  <method name='Raise'/>"
    "  <method name='Quit'/>"
    "  <property name='CanQuit' type='b' access='read'/>"
    "  <property name='CanRaise' type='b' access='read'/>"
    "  <property name='HasTrackList' type='b' access='read'/>"
    "  <property name='Identity' type='s' access='read'/>"
    "  <property name='DesktopEntry' type='s' access='read'/>"
    "  <property name='SupportedUriSchemes' type='as' access='read'/>"
    "  <property name='SupportedMimeTypes' type='as' access='read'/>"
    " </interface>"
    " <interface name='org.mpris.MediaPlayer2.Player'>"
    "  <method name='Next'/>"
    "  <method name='Previous'/>"
    "  <method name='Pause'/>"
    "  <method name='PlayPause'/>"
    "  <method name='Stop'/>"
    "  <method name='Play'/>"
    "  <method name='Seek'><arg name='Offset' type='x' direction='in'/></method>"
    "  <method name='SetPosition'>"
    "   <arg name='TrackId' type='o' direction='in'/>"
    "   <arg name='Position' type='x' direction='in'/>"
    "  </method>"
    "  <method name='OpenUri'><arg name='Uri' type='s' direction='in'/></method>"
    "  <signal name='Seeked'><arg name='Position' type='x'/></signal>"
    "  <property name='PlaybackStatus' type='s' access='read'/>"
    "  <property name='LoopStatus' type='s' access='readwrite'/>"
    "  <property name='Rate' type='d' access='readwrite'/>"
    "  <property name='Shuffle' type='b' access='readwrite'/>"
    "  <property name='Metadata' type='a{sv}' access='read'/>"
    "  <property name='Volume' type='d' access='readwrite'/>"
    "  <property name='Position' type='x' access='read'/>"
    "  <property name='MinimumRate' type='d' access='read'/>"
    "  <property name='MaximumRate' type='d' access='read'/>"
    "  <property name='CanGoNext' type='b' access='read'/>"
    "  <property name='CanGoPrevious' type='b' access='read'/>"
    "  <property name='CanPlay' type='b' access='read'/>"
    "  <property name='CanPause' type='b' access='read'/>"
    "  <property name='CanSeek' type='b' access='read'/>"
    "  <property name='CanControl' type='b' access='read'/>"
    " </interface>"
    "</node>";

static GDBusConnection *g_mpris_conn = NULL;
static gboolean g_mpris_registered = FALSE;

static Tab *mpris_media_tab(App *app) {
    if (app == NULL) return NULL;
    if (app->pip_tab != NULL && app->pip_tab->view != NULL) return app->pip_tab;
    if (app->active != NULL && pip_tab_has_media(app->active)) return app->active;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (pip_tab_has_media(tab)) return tab;
        }
    }
    return NULL;
}

static gboolean mpris_playing(App *app, Tab *tab) {
    (void)app;
    if (tab == NULL) return FALSE;
    return pip_tab_playing(tab);
}

static GVariant *mpris_metadata(App *app, Tab *tab) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    const char *uri = tab != NULL ? tab_url(tab) : NULL;
    char *track = pip_mpris_track_id(uri != NULL ? uri : "");
    g_variant_builder_add(&b, "{sv}", "mpris:trackid", g_variant_new_object_path(track));
    g_free(track);
    const char *title = tab != NULL && tab->media_title && tab->media_title[0]
                            ? tab->media_title
                            : (tab != NULL && tab->name ? tab->name : "");
    g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(title ? title : ""));
    if (tab != NULL && tab->pip_duration > 0) {
        gint64 length = (gint64)(tab->pip_duration * 1000000.0);
        g_variant_builder_add(&b, "{sv}", "mpris:length", g_variant_new_int64(length));
    }
    if (uri != NULL && uri[0] != '\0')
        g_variant_builder_add(&b, "{sv}", "xesam:url", g_variant_new_string(uri));
    (void)app;
    return g_variant_ref_sink(g_variant_builder_end(&b));
}

static GVariant *mpris_get_property(GDBusConnection *connection, const gchar *sender,
                                    const gchar *object_path, const gchar *interface_name,
                                    const gchar *property_name, GError **error, gpointer data) {
    (void)connection; (void)sender; (void)object_path; (void)data;
    App *app = g_front_app;
    Tab *tab = mpris_media_tab(app);
    gboolean active = tab != NULL && pip_tab_has_media(tab);
    if (g_strcmp0(interface_name, "org.mpris.MediaPlayer2") == 0) {
        if (g_strcmp0(property_name, "CanQuit") == 0) return g_variant_new_boolean(TRUE);
        if (g_strcmp0(property_name, "CanRaise") == 0) return g_variant_new_boolean(TRUE);
        if (g_strcmp0(property_name, "HasTrackList") == 0) return g_variant_new_boolean(FALSE);
        if (g_strcmp0(property_name, "Identity") == 0) return g_variant_new_string("Search");
        if (g_strcmp0(property_name, "DesktopEntry") == 0) return g_variant_new_string("search");
        if (g_strcmp0(property_name, "SupportedUriSchemes") == 0) {
            const char *schemes[] = { "http", "https", "file", NULL };
            return g_variant_new_strv(schemes, -1);
        }
        if (g_strcmp0(property_name, "SupportedMimeTypes") == 0) {
            const char *none[] = { NULL };
            return g_variant_new_strv(none, 0);
        }
    } else if (g_strcmp0(interface_name, "org.mpris.MediaPlayer2.Player") == 0) {
        if (g_strcmp0(property_name, "PlaybackStatus") == 0)
            return g_variant_new_string(pip_mpris_status(active, mpris_playing(app, tab)));
        if (g_strcmp0(property_name, "LoopStatus") == 0) return g_variant_new_string("None");
        if (g_strcmp0(property_name, "Rate") == 0) return g_variant_new_double(1.0);
        if (g_strcmp0(property_name, "Shuffle") == 0) return g_variant_new_boolean(FALSE);
        if (g_strcmp0(property_name, "Metadata") == 0) return mpris_metadata(app, tab);
        if (g_strcmp0(property_name, "Volume") == 0) {
            double vol = tab != NULL ? tab->pip_volume : 1.0;
            if (vol < 0) vol = 0;
            if (vol > 1) vol = 1;
            return g_variant_new_double(vol);
        }
        if (g_strcmp0(property_name, "Position") == 0) {
            gint64 pos = tab != NULL ? (gint64)(tab->pip_time * 1000000.0) : 0;
            return g_variant_new_int64(pos);
        }
        if (g_strcmp0(property_name, "MinimumRate") == 0) return g_variant_new_double(1.0);
        if (g_strcmp0(property_name, "MaximumRate") == 0) return g_variant_new_double(1.0);
        if (g_strcmp0(property_name, "CanGoNext") == 0 || g_strcmp0(property_name, "CanGoPrevious") == 0 ||
            g_strcmp0(property_name, "CanPlay") == 0 || g_strcmp0(property_name, "CanPause") == 0 ||
            g_strcmp0(property_name, "CanSeek") == 0 || g_strcmp0(property_name, "CanControl") == 0)
            return g_variant_new_boolean(TRUE);
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "No such property: %s", property_name);
    return NULL;
}

static void mpris_send_for_tab(App *app, Tab *tab, const char *method,
                               GVariant *params, GDBusMethodInvocation *inv) {
    (void)params;
    if (g_strcmp0(method, "Play") == 0 && tab != NULL)
        pip_send_command(tab, PIP_CMD_PLAY, 0, FALSE);
    else if (g_strcmp0(method, "Pause") == 0 && tab != NULL)
        pip_send_command(tab, PIP_CMD_PAUSE, 0, FALSE);
    else if (g_strcmp0(method, "PlayPause") == 0 && tab != NULL)
        pip_send_command(tab, pip_tab_playing(tab) ? PIP_CMD_PAUSE : PIP_CMD_PLAY, 0, FALSE);
    else if (g_strcmp0(method, "Stop") == 0 && tab != NULL)
        pip_send_command(tab, PIP_CMD_STOP, 0, FALSE);
    else if (g_strcmp0(method, "Next") == 0 && tab != NULL)
        pip_send_command(tab, PIP_CMD_NEXT, 0, FALSE);
    else if (g_strcmp0(method, "Previous") == 0 && tab != NULL)
        pip_send_command(tab, PIP_CMD_PREVIOUS, 0, FALSE);
    (void)app;
    g_dbus_method_invocation_return_value(inv, NULL);
}

static void mpris_method_call(GDBusConnection *connection, const gchar *sender,
                              const gchar *object_path, const gchar *interface_name,
                              const gchar *method_name, GVariant *parameters,
                              GDBusMethodInvocation *invocation, gpointer data) {
    (void)connection; (void)sender; (void)object_path; (void)data;
    App *app = g_front_app;
    if (g_strcmp0(interface_name, "org.mpris.MediaPlayer2") == 0) {
        if (g_strcmp0(method_name, "Raise") == 0) {
            if (app != NULL && app->window != NULL) gtk_window_present(GTK_WINDOW(app->window));
            g_dbus_method_invocation_return_value(invocation, NULL);
            return;
        }
        if (g_strcmp0(method_name, "Quit") == 0) {
            if (app != NULL && app->gapp != NULL) g_application_quit(G_APPLICATION(app->gapp));
            g_dbus_method_invocation_return_value(invocation, NULL);
            return;
        }
        g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method_name);
        return;
    }
    if (g_strcmp0(interface_name, "org.mpris.MediaPlayer2.Player") != 0) {
        g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
                                              "Unknown method %s", method_name);
        return;
    }
    Tab *tab = mpris_media_tab(app);
    if (g_strcmp0(method_name, "Seek") == 0) {
        gint64 offset = 0;
        g_variant_get(parameters, "(x)", &offset);
        if (tab != NULL) {
            double target = tab->pip_time + (double)offset / 1000000.0;
            if (target < 0) target = 0;
            if (tab->pip_duration > 0 && target > tab->pip_duration) target = tab->pip_duration;
            pip_send_command(tab, PIP_CMD_SEEK, target, TRUE);
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (g_strcmp0(method_name, "SetPosition") == 0) {
        const char *track = NULL;
        gint64 pos = 0;
        g_variant_get(parameters, "(&ox)", &track, &pos);
        if (tab != NULL) {
            if (g_getenv("SEARCH_PIP_DEBUG") != NULL)
                g_printerr("search: mpris SetPosition pos=%lld target=%.3f\n", (long long)pos,
                           (double)pos / 1000000.0);
            double target = (double)pos / 1000000.0;
            if (target < 0) target = 0;
            if (tab->pip_duration > 0 && target > tab->pip_duration) target = tab->pip_duration;
            pip_send_command(tab, PIP_CMD_SEEK, target, TRUE);
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (g_strcmp0(method_name, "OpenUri") == 0) {
        const char *uri = NULL;
        g_variant_get(parameters, "(&s)", &uri);
        if (app != NULL && uri != NULL && uri[0] != '\0') app_open_tab(app, uri);
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    mpris_send_for_tab(app, tab, method_name, parameters, invocation);
}

static const GDBusInterfaceVTable mpris_root_vtable = {
    .method_call = mpris_method_call,
    .get_property = mpris_get_property,
};
static const GDBusInterfaceVTable mpris_player_vtable = {
    .method_call = mpris_method_call,
    .get_property = mpris_get_property,
};

static void mpris_setup(App *app) {
    if (g_mpris_registered) return;
    const char *bus = g_getenv("DBUS_SESSION_BUS_ADDRESS");
    if (bus == NULL || bus[0] == '\0') return; // headless/test run without a session bus
    g_mpris_registered = TRUE;
    GError *error = NULL;
    GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error);
    if (conn == NULL) {
        if (error != NULL) g_error_free(error);
        return;
    }
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(MPRIS_XML, &error);
    if (node == NULL) {
        if (error != NULL) g_error_free(error);
        g_object_unref(conn);
        return;
    }
    // Keep the node info alive: the vtable references its interface data.
    static GDBusNodeInfo *kept = NULL;
    if (kept != NULL) g_dbus_node_info_unref(kept);
    kept = node;
    guint root_id = g_dbus_connection_register_object(conn, "/org/mpris/MediaPlayer2",
                                                      node->interfaces[0], &mpris_root_vtable,
                                                      NULL, NULL, &error);
    if (root_id == 0 && error != NULL) {
        g_error_free(error);
        error = NULL;
    }
    guint player_id = g_dbus_connection_register_object(conn, "/org/mpris/MediaPlayer2",
                                                        node->interfaces[1], &mpris_player_vtable,
                                                        NULL, NULL, &error);
    if (player_id == 0 && error != NULL) {
        g_error_free(error);
        error = NULL;
    }
    // Own the well-known name; GLib keeps the connection alive.
    g_bus_own_name_on_connection(conn, "org.mpris.MediaPlayer2.search", G_BUS_NAME_OWNER_FLAGS_NONE,
                                 NULL, NULL, NULL, NULL);
    app->mpris_ready = TRUE;
    app->mpris_player_reg = player_id;
    app->mpris_root_reg = root_id;
    g_mpris_conn = conn; // connection ref is owned for the process lifetime
    mpris_update(app);
}

static void mpris_update(App *app) {
    if (!g_mpris_registered || g_mpris_conn == NULL) return;
    if (app == NULL) app = g_front_app;
    Tab *tab = mpris_media_tab(app);
    gboolean active = tab != NULL && pip_tab_has_media(tab);
    const char *status = pip_mpris_status(active, mpris_playing(app, tab));
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&b, "{sv}", "PlaybackStatus", g_variant_new_string(status));
    GVariant *metadata = mpris_metadata(app, tab);
    g_variant_builder_add(&b, "{sv}", "Metadata", metadata);
    GVariant *changed = g_variant_builder_end(&b);
    static const gchar *no_invalidated[] = { NULL };
    g_dbus_connection_emit_signal(g_mpris_conn, NULL, "/org/mpris/MediaPlayer2",
                                  "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                  g_variant_new("(s@a{sv}@as)", "org.mpris.MediaPlayer2.Player",
                                                changed, g_variant_new_strv(no_invalidated, 0)),
                                  NULL);
}

// ── HTML5 video fullscreen ──────────────────────────────────────────────────

static gboolean on_video_enter_fullscreen(WebKitWebView *view, gpointer data) {
    (void)view;
    Tab *tab = data;
    App *app = tab != NULL ? tab->app : NULL;
    if (app == NULL || app->window == NULL) return TRUE;
    app->video_fullscreen = TRUE;
    app->video_fs_sidebar = app->sidebar != NULL && gtk_widget_get_visible(app->sidebar);
    app->video_fs_top_strip = app->top_strip != NULL && gtk_widget_get_visible(app->top_strip);
    app->video_fs_bookmarks = app->bookmarks_bar != NULL && gtk_widget_get_visible(app->bookmarks_bar);
    if (app->sidebar != NULL) gtk_widget_set_visible(app->sidebar, FALSE);
    if (app->top_strip != NULL) gtk_widget_set_visible(app->top_strip, FALSE);
    if (app->bookmarks_bar != NULL) gtk_widget_set_visible(app->bookmarks_bar, FALSE);
    gtk_window_fullscreen(GTK_WINDOW(app->window));
    return TRUE;
}

static gboolean on_video_leave_fullscreen(WebKitWebView *view, gpointer data) {
    (void)view;
    Tab *tab = data;
    App *app = tab != NULL ? tab->app : NULL;
    if (app == NULL || app->window == NULL) return TRUE;
    if (!app->video_fullscreen) return TRUE;
    app->video_fullscreen = FALSE;
    if (app->sidebar != NULL) gtk_widget_set_visible(app->sidebar, app->video_fs_sidebar);
    if (app->top_strip != NULL) gtk_widget_set_visible(app->top_strip, app->video_fs_top_strip);
    if (app->bookmarks_bar != NULL) gtk_widget_set_visible(app->bookmarks_bar, app->video_fs_bookmarks);
    gtk_window_unfullscreen(GTK_WINDOW(app->window));
    apply_layout(app);
    return TRUE;
}

static void update_sidebar_buttons(App *app) {
    if (app->sidebar == NULL || app->settings == NULL) return;
    gboolean icons = app->settings->sidebar_icons_only;
    if (app->newtab_button) {
        gtk_button_set_label(GTK_BUTTON(app->newtab_button), icons ? "+" : "+  New tab");
        gtk_widget_set_visible(app->newtab_button, app->settings->sidebar_show_newtab);
    }
    if (app->new_private_button) {
        gtk_button_set_label(GTK_BUTTON(app->new_private_button),
                             icons ? "\xe2\x8a\x98" : "\xe2\x8a\x98  New private tab");
        gtk_widget_set_visible(app->new_private_button, app->settings->sidebar_show_newtab);
    }
    if (app->bookmarks_button) {
        gtk_button_set_label(GTK_BUTTON(app->bookmarks_button),
                             icons ? "\xe2\x98\x85" : "\xe2\x98\x85  Bookmarks");
        gtk_widget_set_visible(app->bookmarks_button, app->settings->sidebar_show_bookmarks);
    }
    if (app->profile_button) {
        if (icons) {
            gtk_button_set_label(GTK_BUTTON(app->profile_button), "\xe2\x97\x89");
        } else {
            char *profile_label = g_strdup_printf("\xe2\x97\x89  Profile: %s",
                                                  profile_name_for(app, app->profile_id));
            gtk_button_set_label(GTK_BUTTON(app->profile_button), profile_label);
            g_free(profile_label);
        }
        gtk_widget_set_visible(app->profile_button, app->settings->sidebar_show_profile);
    }
}

static void apply_layout(App *app) {
    if (app == NULL || app->settings == NULL) return;
    gboolean top = app->settings->layout == LAYOUT_TOP_TABS;
    gboolean fullscreen = app->window != NULL &&
                          gtk_window_is_fullscreen(GTK_WINDOW(app->window));
    gboolean hide_chrome = fullscreen && app->settings->fullscreen_hide_sidebar;
    gboolean show_sidebar = !top && app->settings->sidebar && !hide_chrome;
    gboolean icons = app->settings->sidebar_icons_only;
    if (app->sidebar != NULL) {
        gtk_widget_set_visible(app->sidebar, show_sidebar);
        gtk_widget_set_size_request(app->sidebar, icons ? SIDEBAR_ICONS_WIDTH : SIDEBAR_WIDTH, -1);
        if (icons) gtk_widget_add_css_class(app->sidebar, "icons-only");
        else gtk_widget_remove_css_class(app->sidebar, "icons-only");
    }
    if (app->sidebar_header != NULL) {
        gtk_widget_set_valign(app->sidebar_header_buttons,
                              icons ? GTK_ALIGN_END : GTK_ALIGN_START);
        gtk_widget_set_halign(app->sidebar_header_buttons,
                              icons ? GTK_ALIGN_CENTER : GTK_ALIGN_END);
        gtk_box_set_spacing(GTK_BOX(app->sidebar_header_buttons), icons ? 0 : 2);
        if (app->menu_button != NULL) {
            gtk_widget_set_margin_end(app->menu_button, icons ? 0 : 6);
            gtk_widget_set_margin_top(app->menu_button, icons ? 0 : 4);
        }
        gtk_widget_set_size_request(app->sidebar_header, -1, icons ? 96 : -1);
    }
    if (app->spaces_box != NULL)
        gtk_orientable_set_orientation(GTK_ORIENTABLE(app->spaces_box),
                                       icons ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    if (app->pins_box != NULL && GTK_IS_FLOW_BOX(app->pins_box))
        gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(app->pins_box), icons ? 1 : 5);
    if (app->top_strip != NULL) gtk_widget_set_visible(app->top_strip, top && !hide_chrome);
    gboolean standard_menu = app->settings->standard_menu;
    if (app->menubar != NULL)
        gtk_widget_set_visible(app->menubar, standard_menu && !hide_chrome);
    if (app->menu_button != NULL) gtk_widget_set_visible(app->menu_button, !standard_menu);
    if (app->top_menu_button != NULL)
        gtk_widget_set_visible(app->top_menu_button, !standard_menu);
    if (app->menu_button_float != NULL)
        gtk_widget_set_visible(app->menu_button_float,
                               !standard_menu && !show_sidebar && (!top || hide_chrome));
    if (app->sidebar_toggle != NULL) {
        gtk_button_set_label(GTK_BUTTON(app->sidebar_toggle), icons ? "\xe2\x87\xa5" : "\xe2\x87\xa4");
        gtk_widget_set_tooltip_text(app->sidebar_toggle,
                                    icons ? "Expand sidebar" : "Collapse sidebar to icons");
    }
    if (app->window != NULL) {
        gtk_widget_add_css_class(app->window,
                                 top ? "top-tabs-layout" : "sidebar-layout");
        if (!top) gtk_widget_remove_css_class(app->window, "top-tabs-layout");
        else gtk_widget_remove_css_class(app->window, "sidebar-layout");
        apply_accessibility_classes(app->window, app->settings);
    }
    if (app->settings_window != NULL)
        apply_accessibility_classes(app->settings_window, app->settings);
    GtkSettings *gtk_settings = gtk_settings_get_default();
    if (gtk_settings != NULL)
        g_object_set(gtk_settings, "gtk-enable-animations",
                     !app->settings->reduced_motion, NULL);
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            tab_sync_title_label(tab);
            if (tab->title != NULL) gtk_widget_set_visible(tab->title, !icons);
            if (tab->close_button != NULL) gtk_widget_set_visible(tab->close_button, !icons);
            if (tab->icon_close_button != NULL && !icons) {
                gtk_widget_set_opacity(tab->icon_close_button, 0.0);
                gtk_widget_set_can_target(tab->icon_close_button, FALSE);
            }
            if (tab->icon_close_timeout && !icons) {
                g_source_remove(tab->icon_close_timeout);
                tab->icon_close_timeout = 0;
            }
            if (tab->private_badge != NULL) gtk_widget_set_visible(tab->private_badge, !icons);
            if (tab->line != NULL)
                gtk_widget_set_halign(tab->line, icons ? GTK_ALIGN_CENTER : GTK_ALIGN_FILL);
        }
    }
    update_sidebar_buttons(app);
    update_downloads_button(app);
    rebuild_top_tabs(app);
    rebuild_media_panel(app);
    update_top_nav(app);
    apply_surface_settings(app);
    menu_refresh(app);
}

static void menu_apply_sidebar(App *app) {
    apply_layout(app);
}

static void menu_refresh(App *app) {
    if (app == NULL) return;
    update_site_button(app);
    if (!app->menu_ready || app->window == NULL) return;
    MenuContext ctx;
    menu_fill_context(app, &ctx);
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    for (gsize i = 0; i < count; i++) {
        const MenuItem *it = &items[i];
        if (it->action == NULL) continue;
        GAction *ga = g_action_map_lookup_action(G_ACTION_MAP(app->window), it->action);
        if (ga == NULL || !G_IS_SIMPLE_ACTION(ga)) continue;
        GSimpleAction *sa = G_SIMPLE_ACTION(ga);
        g_simple_action_set_enabled(sa, menu_item_enabled(it, &ctx));
        if (it->kind == MENU_ITEM_CHECK) {
            gboolean on = menu_item_checked(it, &ctx);
            GVariant *cur = g_action_get_state(ga);
            gboolean cur_on = cur != NULL && g_variant_is_of_type(cur, G_VARIANT_TYPE_BOOLEAN) &&
                              g_variant_get_boolean(cur);
            if (cur != NULL) g_variant_unref(cur);
            if (cur_on != on) g_simple_action_set_state(sa, g_variant_new_boolean(on));
        } else if (it->kind == MENU_ITEM_RADIO) {
            if (!menu_item_checked(it, &ctx)) continue;
            GVariant *cur = g_action_get_state(ga);
            gboolean same = cur != NULL && g_variant_is_of_type(cur, G_VARIANT_TYPE_STRING) &&
                            g_strcmp0(g_variant_get_string(cur, NULL), it->target) == 0;
            if (cur != NULL) g_variant_unref(cur);
            if (!same) g_simple_action_set_state(sa, g_variant_new_string(it->target));
        }
    }
}

static void menu_set_panel(App *app, enum PanelMode mode, gboolean open) {
    gboolean visible = gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer));
    if (open) {
        if (!(visible && app->panel_mode == mode)) toggle_panel(app, mode);
    } else if (visible && app->panel_mode == mode) {
        close_panel(app);
    }
}

static void menu_editing_command(App *app, const char *command) {
    if (app->active == NULL) return;
    gtk_widget_grab_focus(app->active->view);
    webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(app->active->view), command);
}

// ── windows and profiles ────────────────────────────────────────────────────

static const char *profile_name_for(App *app, const char *profile_id) {
    if (app == NULL || app->profiles == NULL) return profile_id ? profile_id : "Personal";
    Profile *p = profiles_find(app->profiles, profile_id);
    return p != NULL && p->name != NULL ? p->name : (profile_id ? profile_id : "Personal");
}

static void open_window_for_profile(App *app, const char *profile_id, gboolean present_existing) {
    Runtime *rt = app_runtime(app);
    if (rt == NULL) return;
    Profile *profile = profiles_find(rt->profiles, profile_id);
    if (profile == NULL) return;
    profiles_set_active(rt->profiles, profile->id);
    if (present_existing) {
        for (guint i = 0; i < rt->apps->len; i++) {
            App *other = g_ptr_array_index(rt->apps, i);
            if (strcmp(other->profile_id, profile->id) == 0 && other->window != NULL) {
                gtk_window_present(GTK_WINDOW(other->window));
                return;
            }
        }
    }
    App *win = app_new_window(app->gapp, profile->id, TRUE);
    if (win != NULL && win->window != NULL) gtk_window_present(GTK_WINDOW(win->window));
}

// Ctrl+N / File › New Window: another window in the same profile, its own
// tab stack and space view, sharing that profile's history, bookmarks and
// settings. The window does not read or overwrite session.ini.
static void open_new_window(App *source) {
    App *win = app_new_window(source->gapp, source->profile_id, FALSE);
    if (win != NULL && win->window != NULL) gtk_window_present(GTK_WINDOW(win->window));
}

typedef struct {
    App *app;
    char *profile_id;
} ProfileChoice;

static void profile_choice_free(gpointer data) {
    ProfileChoice *pc = data;
    g_free(pc->profile_id);
    g_free(pc);
}

static void on_profile_choice(GtkButton *button, gpointer data) {
    ProfileChoice *pc = data;
    popdown_from(GTK_WIDGET(button));
    open_window_for_profile(pc->app, pc->profile_id, TRUE);
}

typedef struct {
    App *app;
    GtkWidget *window;
    GtkWidget *entry;
} ProfileDialogCtx;

static void on_new_profile_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    ProfileDialogCtx *ctx = data;
    g_free(ctx);
}

static void on_new_profile_cancel(GtkButton *button, gpointer data) {
    (void)button;
    ProfileDialogCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_new_profile_ok(GtkButton *button, gpointer data) {
    (void)button;
    ProfileDialogCtx *ctx = data;
    char *name = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(ctx->entry))));
    if (name[0]) {
        Profile *profile = profiles_add(ctx->app->profiles, name);
        if (profile != NULL) {
            profiles_set_active(ctx->app->profiles, profile->id);
            open_window_for_profile(ctx->app, profile->id, FALSE);
        }
    }
    g_free(name);
    gtk_window_destroy(GTK_WINDOW(ctx->window));
}

static void on_new_profile_activate(GtkEntry *entry, gpointer data) {
    (void)entry;
    on_new_profile_ok(NULL, data);
}

static void open_new_profile_dialog(App *app) {
    ProfileDialogCtx *ctx = g_new0(ProfileDialogCtx, 1);
    ctx->app = app;
    ctx->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->window), "New Profile");
    gtk_window_set_transient_for(GTK_WINDOW(ctx->window), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->window), 340, -1);
    g_signal_connect(ctx->window, "destroy", G_CALLBACK(on_new_profile_destroy), ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    GtkWidget *hint = gtk_label_new("A profile has its own bookmarks, history, settings, spaces and saved logins.");
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    ctx->entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->entry), "Profile name");
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_new_profile_activate), ctx);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_new_profile_cancel), ctx);
    GtkWidget *ok = gtk_button_new_with_label("Create");
    g_signal_connect(ok, "clicked", G_CALLBACK(on_new_profile_ok), ctx);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), ok);
    gtk_box_append(GTK_BOX(box), hint);
    gtk_box_append(GTK_BOX(box), ctx->entry);
    gtk_box_append(GTK_BOX(box), buttons);
    gtk_window_set_child(GTK_WINDOW(ctx->window), box);
    gtk_window_present(GTK_WINDOW(ctx->window));
    gtk_widget_grab_focus(ctx->entry);
}

typedef struct {
    App *app;
    GtkWidget *list;
} ProfilesDialogCtx;

typedef struct {
    App *app;
    char *profile_id;
} ProfileRow;

static void profile_row_free(gpointer data) {
    ProfileRow *row = data;
    g_free(row->profile_id);
    g_free(row);
}

static void on_manage_profile_open(GtkButton *button, gpointer data) {
    ProfileRow *row = data;
    popdown_from(GTK_WIDGET(button));
    GtkWidget *win = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_WINDOW);
    open_window_for_profile(row->app, row->profile_id, TRUE);
    if (win != NULL) gtk_window_destroy(GTK_WINDOW(win));
}

static void on_manage_profile_delete(GtkButton *button, gpointer data) {
    ProfileRow *row = data;
    if (strcmp(row->profile_id, PROFILE_DEFAULT_ID) == 0) return;
    if (profiles_delete(row->app->profiles, row->profile_id)) {
        GtkWidget *row_widget = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_LIST_BOX_ROW);
        if (row_widget != NULL && GTK_IS_LIST_BOX_ROW(row_widget))
            gtk_list_box_remove(GTK_LIST_BOX(gtk_widget_get_parent(row_widget)), row_widget);
    }
}

static void profile_rows_fill(App *app, GtkWidget *list) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(list)) != NULL) gtk_list_box_remove(GTK_LIST_BOX(list), child);
    for (guint i = 0; i < app->profiles->list->len; i++) {
        Profile *p = g_ptr_array_index(app->profiles->list, i);
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_top(box, 6);
        gtk_widget_set_margin_bottom(box, 6);
        gtk_widget_set_margin_start(box, 8);
        gtk_widget_set_margin_end(box, 8);
        char *dir = profile_config_dir(app->profiles, p->id);
        char *sub = g_strdup_printf("%s — %s", p->name, dir);
        g_free(dir);
        GtkWidget *label = gtk_label_new(sub);
        g_free(sub);
        gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
        gtk_widget_set_hexpand(label, TRUE);
        ProfileRow *open_row = g_new0(ProfileRow, 1);
        open_row->app = app;
        open_row->profile_id = g_strdup(p->id);
        GtkWidget *open = gtk_button_new_with_label("Open Window");
        g_object_set_data_full(G_OBJECT(open), "profile-row", open_row, profile_row_free);
        g_signal_connect(open, "clicked", G_CALLBACK(on_manage_profile_open), open_row);
        gtk_box_append(GTK_BOX(box), label);
        gtk_box_append(GTK_BOX(box), open);
        if (strcmp(p->id, PROFILE_DEFAULT_ID) != 0) {
            ProfileRow *del_row = g_new0(ProfileRow, 1);
            del_row->app = app;
            del_row->profile_id = g_strdup(p->id);
            GtkWidget *del = gtk_button_new_with_label("Delete");
            g_object_set_data_full(G_OBJECT(del), "profile-row", del_row, profile_row_free);
            g_signal_connect(del, "clicked", G_CALLBACK(on_manage_profile_delete), del_row);
            gtk_box_append(GTK_BOX(box), del);
        }
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        gtk_list_box_append(GTK_LIST_BOX(list), row);
    }
}

static void open_profiles_dialog(App *app) {
    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Profiles");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 520, 360);
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(outer, 12);
    gtk_widget_set_margin_bottom(outer, 12);
    gtk_widget_set_margin_start(outer, 12);
    gtk_widget_set_margin_end(outer, 12);
    GtkWidget *hint = gtk_label_new("Each profile keeps its own bookmarks, history, settings, spaces, session and keyring namespace. "
                                    "A window belongs to one profile; switching opens that profile's window.");
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    GtkWidget *list = gtk_list_box_new();
    profile_rows_fill(app, list);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *add = gtk_button_new_with_label("New Profile…");
    g_signal_connect_swapped(add, "clicked", G_CALLBACK(open_new_profile_dialog), app);
    GtkWidget *close = gtk_button_new_with_label("Close");
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dlg);
    gtk_box_append(GTK_BOX(buttons), add);
    gtk_box_append(GTK_BOX(buttons), close);
    gtk_box_append(GTK_BOX(outer), hint);
    gtk_box_append(GTK_BOX(outer), scroll);
    gtk_box_append(GTK_BOX(outer), buttons);
    gtk_window_set_child(GTK_WINDOW(dlg), outer);
    gtk_window_present(GTK_WINDOW(dlg));
}

static GtkWidget *build_profiles_page(App *app) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-box");
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);

    char *dir = profile_config_dir(app->profiles, app->profile_id);
    char *hint_text = g_strdup_printf(
        "This window belongs to “%s”. Each profile has its own bookmarks, history, settings, session and "
        "keyring namespace; its config lives in %s. Switching opens that profile's window.",
        profile_name_for(app, app->profile_id), dir);
    g_free(dir);
    GtkWidget *hint = gtk_label_new(hint_text);
    g_free(hint_text);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "hint");
    gtk_box_append(GTK_BOX(box), hint);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *add = gtk_button_new_with_label("New Profile…");
    g_signal_connect_swapped(add, "clicked", G_CALLBACK(open_new_profile_dialog), app);
    GtkWidget *manage = gtk_button_new_with_label("Manage Profiles…");
    g_signal_connect_swapped(manage, "clicked", G_CALLBACK(open_profiles_dialog), app);
    gtk_box_append(GTK_BOX(actions), add);
    gtk_box_append(GTK_BOX(actions), manage);
    gtk_box_append(GTK_BOX(box), actions);

    GtkWidget *list = gtk_list_box_new();
    gtk_widget_add_css_class(list, "profile-list");
    profile_rows_fill(app, list);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);
    return box;
}

static void on_profile_menu_settings(GtkButton *button, gpointer data) {
    App *app = data;
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_POPOVER);
    if (pop != NULL) gtk_popover_popdown(GTK_POPOVER(pop));
    open_settings(app);
}

static void on_profile_menu_private(GtkButton *button, gpointer data) {
    App *app = data;
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_POPOVER);
    if (pop != NULL) gtk_popover_popdown(GTK_POPOVER(pop));
    open_private_tab(app, app->active_space, NULL, NULL);
}

static void profile_menu_show(App *app, GtkWidget *anchor) {
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "popover-box");
    for (guint i = 0; i < app->profiles->list->len; i++) {
        Profile *p = g_ptr_array_index(app->profiles->list, i);
        gboolean current = strcmp(p->id, app->profile_id) == 0;
        char *label = current ? g_strdup_printf("• %s", p->name) : g_strdup(p->name);
        GtkWidget *item = gtk_button_new_with_label(label);
        g_free(label);
        gtk_widget_set_focusable(item, TRUE);
        ProfileChoice *pc = g_new0(ProfileChoice, 1);
        pc->app = app;
        pc->profile_id = g_strdup(p->id);
        g_object_set_data_full(G_OBJECT(item), "profile-choice", pc, profile_choice_free);
        g_signal_connect(item, "clicked", G_CALLBACK(on_profile_choice), pc);
        gtk_box_append(GTK_BOX(box), item);
    }
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(box), sep);
    GtkWidget *newp = gtk_button_new_with_label("New Profile…");
    gtk_widget_set_focusable(newp, TRUE);
    g_signal_connect_swapped(newp, "clicked", G_CALLBACK(open_new_profile_dialog), app);
    GtkWidget *manage = gtk_button_new_with_label("Manage Profiles…");
    gtk_widget_set_focusable(manage, TRUE);
    g_signal_connect_swapped(manage, "clicked", G_CALLBACK(open_profiles_dialog), app);
    GtkWidget *settings = gtk_button_new_with_label("Settings…");
    gtk_widget_set_focusable(settings, TRUE);
    g_signal_connect(settings, "clicked", G_CALLBACK(on_profile_menu_settings), app);
    GtkWidget *priv = gtk_button_new_with_label("New Private Tab");
    gtk_widget_set_focusable(priv, TRUE);
    g_signal_connect(priv, "clicked", G_CALLBACK(on_profile_menu_private), app);
    gtk_box_append(GTK_BOX(box), newp);
    gtk_box_append(GTK_BOX(box), manage);
    gtk_box_append(GTK_BOX(box), settings);
    gtk_box_append(GTK_BOX(box), priv);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(on_menu_closed), NULL);
    gtk_widget_set_parent(pop, anchor);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void on_profile_button_clicked(GtkButton *button, gpointer data) {
    profile_menu_show(data, GTK_WIDGET(button));
}

// ── export / import spaces ──────────────────────────────────────────────────

static void on_spaces_export_ready(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file != NULL) {
        char *path = g_file_get_path(file);
        if (path != NULL) {
            Session *session = session_new();
            collect_session(app, session);
            const char *pname = profile_name_for(app, app->profile_id);
            GError *werr = NULL;
            if (spaces_export_write_file(session, pname, path, &werr)) {
                char *msg = g_strdup_printf("Exported %u spaces to %s", session->spaces->len, path);
                panel_set_status(app, msg);
                g_free(msg);
            } else {
                char *msg = g_strdup_printf("Could not export spaces: %s", werr ? werr->message : "unknown error");
                panel_set_status(app, msg);
                g_free(msg);
                if (werr) g_error_free(werr);
            }
            session_free(session);
            g_free(path);
        }
        g_object_unref(file);
    }
    if (error != NULL) g_error_free(error);
}

static void start_spaces_export(App *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Spaces");
    gtk_file_dialog_set_initial_name(dialog, "spaces.json");
    gtk_file_dialog_save(dialog, GTK_WINDOW(app->window), NULL, on_spaces_export_ready, app);
    g_object_unref(dialog);
}

static char *import_spaces_path(App *app, const char *path) {
    char *pname = NULL;
    GError *ierr = NULL;
    Session *imported = spaces_import_file(path, &pname, &ierr);
    if (imported == NULL) {
        char *msg = g_strdup_printf("Could not import spaces: %s", ierr ? ierr->message : "unknown error");
        if (ierr) g_error_free(ierr);
        g_free(pname);
        return msg;
    }
    guint new_spaces = 0, added_tabs = 0;
    Space *first_new = NULL;
    for (guint i = 0; i < imported->spaces->len; i++) {
        SessionSpace *ss = g_ptr_array_index(imported->spaces, i);
        Space *space = NULL;
        for (guint j = 0; j < app->spaces->len; j++) {
            Space *cand = g_ptr_array_index(app->spaces, j);
            if (g_strcmp0(cand->name, ss->name) == 0) {
                space = cand;
                break;
            }
        }
        if (space == NULL) {
            space = add_space_ui(app, ss->name, FALSE);
            new_spaces++;
            if (first_new == NULL) first_new = space;
        }
        space->color = ss->color;
        g_free(space->icon);
        space->icon = g_strdup(ss->icon);
        for (guint k = 0; k < 3; k++) {
            g_free(space->grad_colours[k]);
            space->grad_colours[k] = NULL;
        }
        space->grad_count = 0;
        if (ss->gradient_count >= 2) {
            for (guint k = 0; k < ss->gradient_count && k < 3; k++)
                space->grad_colours[k] = g_strdup(ss->gradient[k]);
            space->grad_count = ss->gradient_count;
            space->grad_angle = ss->gradient_angle;
            space->grad_grain = ss->gradient_grain;
        }
        apply_space_style(space);
        // Groups get fresh ids in the destination space; tabs map to them.
        GHashTable *group_map = g_hash_table_new(g_direct_hash, g_direct_equal);
        int next_group = space->next_group;
        for (guint j = 0; j < space->groups->len; j++) {
            Group *cg = g_ptr_array_index(space->groups, j);
            if (cg->id > next_group) next_group = cg->id;
        }
        for (guint j = 0; j < ss->groups->len; j++) {
            SessionGroup *sg = g_ptr_array_index(ss->groups, j);
            int new_id = ++next_group;
            Group *g = g_new0(Group, 1);
            g->space = space;
            g->id = new_id;
            g->name = g_strdup(sg->name);
            g->color = sg->color;
            g->collapsed = sg->collapsed;
            g_ptr_array_add(space->groups, g);
            g_hash_table_insert(group_map, GINT_TO_POINTER(sg->id), GINT_TO_POINTER(new_id));
        }
        space->next_group = next_group;
        for (guint j = 0; j < ss->tabs->len; j++) {
            SessionPage *p = g_ptr_array_index(ss->tabs, j);
            if (p->url == NULL || !p->url[0]) continue;
            Tab *tab = app_open_tab_in(app, space, p->url, TRUE, p->title);
            int mapped = GPOINTER_TO_INT(g_hash_table_lookup(group_map, GINT_TO_POINTER(p->group)));
            tab->group = mapped;
            added_tabs++;
        }
        g_hash_table_unref(group_map);
    }
    for (guint i = 0; i < imported->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(imported->pins, i);
        if (!pin_contains(app, p->url)) pin_add(app, p->url, p->title);
    }
    rebuild_sidebar(app);
    schedule_save(app);
    if (first_new != NULL) switch_space(app, first_new);
    char *msg = g_strdup_printf("Imported %u spaces, %u tabs from %s", new_spaces, added_tabs,
                                pname ? pname : "file");
    session_free(imported);
    g_free(pname);
    return msg;
}

static void on_spaces_import_ready(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file != NULL) {
        char *path = g_file_get_path(file);
        if (path != NULL) {
            char *msg = import_spaces_path(app, path);
            panel_set_status(app, msg);
            g_free(msg);
            g_free(path);
        }
        g_object_unref(file);
    }
    if (error != NULL) g_error_free(error);
}

static void start_spaces_import(App *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import Spaces");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL, on_spaces_import_ready, app);
    g_object_unref(dialog);
}

static void focus_split_pane(App *app, gboolean left) {
    Tab *tab = app->active;
    if (tab == NULL || tab->split_id == 0) return;
    Split *split = split_find(tab->space, tab->split_id);
    if (split == NULL || split->tabs->len < 2) return;
    guint index = 0;
    if (!g_ptr_array_find(split->tabs, tab, &index)) return;
    guint target_index = left ? (index == 0 ? index : index - 1)
                              : (index + 1 < split->tabs->len ? index + 1 : index);
    if (target_index == index) return;
    Tab *target = g_ptr_array_index(split->tabs, target_index);
    activate_tab(app, target);
    if (target->view != NULL) gtk_widget_grab_focus(target->view);
    split_update_focus(app);
}

static void close_focused_pane(App *app) {
    Tab *tab = app->active;
    if (tab == NULL || tab->split_id == 0) return;
    Split *split = split_find(tab->space, tab->split_id);
    if (split == NULL || split->tabs->len < 2) return;
    close_tab(app, tab);
}

static void on_clipboard_paste_go(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &error);
    if (text != NULL) {
        g_strstrip(text);
        if (text[0] != '\0') {
            if (app->active != NULL && app->active->is_private)
                open_private_tab(app, app->active->space, text, app->active->network_session);
            else
                app_open_tab(app, text);
        }
        g_free(text);
    }
    if (error != NULL) g_error_free(error);
}

static void paste_and_go(App *app) {
    GdkClipboard *clipboard = gtk_widget_get_clipboard(app->window);
    if (clipboard == NULL) return;
    gdk_clipboard_read_text_async(clipboard, NULL, on_clipboard_paste_go, app);
}

static void menu_perform(App *app, const char *id, GVariant *value) {
    if (id == NULL) return;
    gboolean state = value != NULL && g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN)
                         ? g_variant_get_boolean(value)
                         : FALSE;
    const char *text = value != NULL && g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)
                           ? g_variant_get_string(value, NULL)
                           : NULL;
    Tab *tab = app->active;

    if (strcmp(id, "new-tab") == 0) {
        app_open_tab(app, NULL);
    } else if (strcmp(id, "new-private-tab") == 0) {
        open_private_tab(app, app->active_space, NULL, NULL);
    } else if (strcmp(id, "new-window") == 0) {
        open_new_window(app);
    } else if (strcmp(id, "new-profile") == 0) {
        open_new_profile_dialog(app);
    } else if (strcmp(id, "manage-profiles") == 0) {
        open_profiles_dialog(app);
    } else if (strcmp(id, "export-spaces") == 0) {
        start_spaces_export(app);
    } else if (strcmp(id, "import-spaces") == 0) {
        start_spaces_import(app);
    } else if (strcmp(id, "new-space") == 0) {
        char *name = unique_space_name(app);
        Space *space = add_space_ui(app, name, FALSE);
        g_free(name);
        switch_space(app, space);
    } else if (strcmp(id, "reopen-tab") == 0) {
        reopen_closed_tab(app);
    } else if (strcmp(id, "open-address") == 0) {
        if (app->active != NULL) {
            const char *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(app->active->view));
            gtk_editable_set_text(GTK_EDITABLE(app->entry), uri ? uri : "");
            show_entry(app, FALSE);
        }
    } else if (strcmp(id, "open-file") == 0) {
        open_file_dialog(app);
    } else if (strcmp(id, "import-bookmarks") == 0) {
        start_bookmark_import(app);
    } else if (strcmp(id, "import") == 0) {
        open_import_dialog(app, MIGRATION_AUTO);
    } else if (strcmp(id, "export-bookmarks-html") == 0) {
        start_bookmark_export(app, TRUE);
    } else if (strcmp(id, "export-bookmarks-file") == 0) {
        start_bookmark_export(app, FALSE);
    } else if (strcmp(id, "export-history-html") == 0) {
        start_history_export(app, TRUE);
    } else if (strcmp(id, "export-history-json") == 0) {
        start_history_export(app, FALSE);
    } else if (strcmp(id, "export-settings") == 0) {
        start_settings_export(app);
    } else if (strcmp(id, "export-all") == 0) {
        start_export_all(app);
    } else if (strcmp(id, "whats-new") == 0) {
        open_whats_new(app);
    } else if (strcmp(id, "welcome") == 0) {
        open_welcome(app);
    } else if (strcmp(id, "close-tab") == 0) {
        if (tab != NULL) close_tab(app, tab);
    } else if (strcmp(id, "close-window") == 0) {
        gtk_window_close(GTK_WINDOW(app->window));
    } else if (strcmp(id, "print") == 0) {
        if (tab != NULL && is_web_uri(tab_url(tab))) {
            WebKitPrintOperation *op = webkit_print_operation_new(WEBKIT_WEB_VIEW(tab->view));
            webkit_print_operation_run_dialog(op, GTK_WINDOW(app->window));
            g_object_unref(op);
        }
    } else if (strcmp(id, "take-screenshot") == 0) {
        take_screenshot(app);
    } else if (strcmp(id, "undo") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_UNDO);
    } else if (strcmp(id, "redo") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_REDO);
    } else if (strcmp(id, "cut") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_CUT);
    } else if (strcmp(id, "copy") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_COPY);
    } else if (strcmp(id, "paste") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_PASTE);
    } else if (strcmp(id, "paste-match") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_PASTE_AS_PLAIN_TEXT);
    } else if (strcmp(id, "select-all") == 0) {
        menu_editing_command(app, WEBKIT_EDITING_COMMAND_SELECT_ALL);
    } else if (strcmp(id, "find") == 0) {
        open_find(app);
    } else if (strcmp(id, "find-next") == 0) {
        find_step(app, FALSE);
    } else if (strcmp(id, "find-previous") == 0) {
        find_step(app, TRUE);
    } else if (strcmp(id, "show-sidebar") == 0) {
        app->settings->sidebar = state;
        settings_save(app->settings);
        menu_apply_sidebar(app);
    } else if (strcmp(id, "hide-sidebar") == 0) {
        app->settings->sidebar = !app->settings->sidebar;
        settings_save(app->settings);
        menu_apply_sidebar(app);
    } else if (strcmp(id, "compact-sidebar") == 0) {
        app->settings->sidebar_icons_only = state;
        settings_save(app->settings);
        apply_layout(app);
    } else if (strcmp(id, "tabs-on-top") == 0) {
        app->settings->layout = state ? LAYOUT_TOP_TABS : LAYOUT_SIDEBAR;
        settings_save(app->settings);
        apply_layout(app);
    } else if (strcmp(id, "hidden-on-site") == 0) {
        if (tab == NULL || !tab->is_private) open_hidden_dialog(app);
    } else if (strcmp(id, "site-settings") == 0) {
        open_site_card_active(app);
    } else if (strcmp(id, "theme") == 0) {
        app->settings->theme = settings_theme_from_name(text ? text : "system");
        settings_save(app->settings);
        apply_theme(app);
    } else if (strcmp(id, "zoom-in") == 0) {
        if (tab != NULL) apply_zoom(app, tab->zoom * 1.1);
    } else if (strcmp(id, "zoom-out") == 0) {
        if (tab != NULL) apply_zoom(app, tab->zoom / 1.1);
    } else if (strcmp(id, "actual-size") == 0) {
        if (tab != NULL) apply_zoom(app, 1.0);
    } else if (strcmp(id, "reload") == 0) {
        if (tab != NULL) doc_reload_tab(tab);
    } else if (strcmp(id, "reload-origin") == 0) {
        if (tab != NULL) doc_reload_tab(tab);
    } else if (strcmp(id, "reader") == 0) {
        gboolean want = value == NULL ? !(tab != NULL && tab->reader) : state;
        if (tab != NULL && is_web_uri(tab_url(tab)) && tab->reader != want) toggle_reader(app);
    } else if (strcmp(id, "page-outline") == 0) {
        menu_set_panel(app, PANEL_OUTLINE, state);
    } else if (strcmp(id, "summarize-page") == 0) {
        ai_start(app, tab, AI_ASK_SUMMARY);
    } else if (strcmp(id, "ask-about-page") == 0) {
        ai_start(app, tab, AI_ASK_QUESTION);
    } else if (strcmp(id, "draft-from-page") == 0) {
        ai_start(app, tab, AI_ASK_DRAFT);
    } else if (strcmp(id, "auto-scroll") == 0) {
        if (tab != NULL && is_web_uri(tab_url(tab))) {
            tab->autoscroll = state;
            char *script = g_strdup_printf("(window.__searchAutoScroll && window.__searchAutoScroll.set(%s))",
                                           state ? "true" : "false");
            webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(tab->view), script, -1, NULL, NULL,
                                                NULL, NULL, NULL);
            g_free(script);
        }
    } else if (strcmp(id, "hide-elements") == 0) {
        start_hide_picker(app);
    } else if (strcmp(id, "web-inspector") == 0) {
        if (tab != NULL && app->settings->web_inspector) {
            if (tab->inspector_open) {
                WebKitWebInspector *inspector = tab_inspector(tab);
                if (inspector != NULL) webkit_web_inspector_close(inspector);
                tab->inspector_open = FALSE;
            } else {
                tab_show_inspector(tab);
            }
        }
    } else if (strcmp(id, "javascript-console") == 0) {
        // WebKitGTK's public inspector API only offers show/close; the
        // developer extras bring the inspector, where Console sits.
        if (tab != NULL) tab_show_inspector(tab);
    } else if (strcmp(id, "inspect-element") == 0) {
        // Picking a specific element happens in the page's right-click menu.
        // From the menu or its key, show the inspector of the active tab.
        if (tab != NULL) tab_show_inspector(tab);
    } else if (strcmp(id, "developer-mode") == 0) {
        const char *uri = tab ? tab_url(tab) : NULL;
        if (uri != NULL && is_web_uri(uri) && app->devmode != NULL) {
            gboolean want = value == NULL
                                ? !devmode_is_on(app->devmode, uri, app->settings->developer_local)
                                : state;
            devmode_set(app->devmode, uri, want, app->settings->developer_local);
            devmode_save(app->devmode);
        }
    } else if (strcmp(id, "full-screen") == 0) {
        gboolean want = value == NULL ? !gtk_window_is_fullscreen(GTK_WINDOW(app->window)) : state;
        if (want) gtk_window_fullscreen(GTK_WINDOW(app->window));
        else gtk_window_unfullscreen(GTK_WINDOW(app->window));
    } else if (strcmp(id, "float-video") == 0) {
        if (value == NULL) {
            pip_toggle(app);
        } else if (state) {
            pip_open(app, app->active);
        } else {
            pip_close(app, TRUE);
        }
    } else if (strcmp(id, "block-ads") == 0) {
        app->settings->block_ads = state;
        settings_save(app->settings);
        apply_block_ads(app);
    } else if (strcmp(id, "restore-session") == 0) {
        app->settings->restore_session = state;
        settings_save(app->settings);
    } else if (strcmp(id, "split-view") == 0) {
        split_active_tab(app);
    } else if (strcmp(id, "separate-split") == 0) {
        if (tab != NULL) separate_split(app, tab);
    } else if (strcmp(id, "previous-tab") == 0) {
        cycle_tab(app, -1);
    } else if (strcmp(id, "next-tab") == 0) {
        cycle_tab(app, 1);
    } else if (strcmp(id, "switch-tab") == 0) {
        open_switcher(app);
    } else if (strcmp(id, "duplicate-tab") == 0) {
        if (tab != NULL) duplicate_tab(app, tab);
    } else if (strcmp(id, "copy-address") == 0) {
        if (tab != NULL) {
            const char *url = tab_url(tab);
            GdkClipboard *clipboard = gtk_widget_get_clipboard(app->window);
            if (url != NULL && clipboard != NULL) {
                if (app->settings->clean_links) {
                    char *clean = clean_link(url);
                    gdk_clipboard_set_text(clipboard, clean);
                    g_free(clean);
                } else {
                    gdk_clipboard_set_text(clipboard, url);
                }
            }
        }
    } else if (strcmp(id, "copy-clean-link") == 0) {
        if (tab != NULL) {
            const char *url = tab_url(tab);
            GdkClipboard *clipboard = gtk_widget_get_clipboard(app->window);
            if (url != NULL && clipboard != NULL) {
                char *clean = clean_link(url);
                gdk_clipboard_set_text(clipboard, clean);
                g_free(clean);
            }
        }
    } else if (strcmp(id, "paste-and-go") == 0) {
        paste_and_go(app);
    } else if (strcmp(id, "focus-left-pane") == 0) {
        focus_split_pane(app, TRUE);
    } else if (strcmp(id, "focus-right-pane") == 0) {
        focus_split_pane(app, FALSE);
    } else if (strcmp(id, "close-pane") == 0) {
        close_focused_pane(app);
    } else if (g_str_has_prefix(id, "goto-tab-") && id[9] >= '1' && id[9] <= '9') {
        guint index = (guint)(id[9] - '1');
        if (app->active_space != NULL && index < app->active_space->tabs->len)
            activate_tab(app, g_ptr_array_index(app->active_space->tabs, index));
    } else if (g_str_has_prefix(id, "goto-space-") && id[11] >= '1' && id[11] <= '9') {
        guint index = (guint)(id[11] - '1');
        if (index < app->spaces->len) switch_space(app, g_ptr_array_index(app->spaces, index));
    } else if (strcmp(id, "bookmark-this-page") == 0) {
        if (tab != NULL && is_web_uri(tab_url(tab))) {
            gboolean have = bookmarks_contains(app->bookmarks, tab_url(tab));
            if (have != state) toggle_bookmark(app);
        }
    } else if (strcmp(id, "show-bookmarks") == 0) {
        menu_set_panel(app, PANEL_BOOKMARKS, value == NULL ? TRUE : state);
    } else if (strcmp(id, "bookmarks-bar") == 0) {
        app->settings->bookmarks_bar = state;
        settings_save(app->settings);
        render_bookmarks_bar(app);
    } else if (strcmp(id, "back") == 0) {
        if (tab != NULL) webkit_web_view_go_back(WEBKIT_WEB_VIEW(tab->view));
    } else if (strcmp(id, "forward") == 0) {
        if (tab != NULL) webkit_web_view_go_forward(WEBKIT_WEB_VIEW(tab->view));
    } else if (strcmp(id, "show-history") == 0) {
        menu_set_panel(app, PANEL_HISTORY, value == NULL ? TRUE : state);
    } else if (strcmp(id, "show-downloads") == 0) {
        menu_set_panel(app, PANEL_DOWNLOADS, value == NULL ? TRUE : state);
    } else if (strcmp(id, "minimize") == 0) {
        gtk_window_minimize(GTK_WINDOW(app->window));
    } else if (strcmp(id, "zoom-window") == 0) {
        if (gtk_window_is_maximized(GTK_WINDOW(app->window))) gtk_window_unmaximize(GTK_WINDOW(app->window));
        else gtk_window_maximize(GTK_WINDOW(app->window));
    } else if (strcmp(id, "shortcuts") == 0) {
        open_shortcuts(app);
    } else if (strcmp(id, "about") == 0) {
        app_open_tab(app, "search://about");
    } else if (strcmp(id, "relaunch") == 0) {
        relaunch_app(app);
    } else if (strcmp(id, "settings") == 0) {
        open_settings(app);
    } else if (strcmp(id, "quit") == 0) {
        g_application_quit(G_APPLICATION(app->gapp));
    } else {
        g_warning("search: no handler for menu action %s", id);
    }
}

static void on_menu_action(GSimpleAction *action, GVariant *parameter, gpointer data) {
    (void)parameter;
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(action), "menu-action-id");
    menu_perform(app, id, NULL);
    if (g_strcmp0(id, "quit") != 0) menu_refresh(app);
}

static void on_menu_state(GSimpleAction *action, GVariant *value, gpointer data) {
    App *app = data;
    const char *id = g_object_get_data(G_OBJECT(action), "menu-action-id");
    g_simple_action_set_state(action, value);
    menu_perform(app, id, value);
    menu_refresh(app);
}

static void on_menu_button_active(GObject *button, GParamSpec *spec, gpointer data) {
    (void)spec;
    if (gtk_menu_button_get_active(GTK_MENU_BUTTON(button))) menu_refresh(data);
}

static void menu_register_actions(App *app) {
    gsize count = 0;
    const MenuItem *items = menu_items(&count);
    MenuContext ctx;
    menu_fill_context(app, &ctx);
    for (gsize i = 0; i < count; i++) {
        const MenuItem *it = &items[i];
        if (it->action == NULL) continue;
        if (g_action_map_lookup_action(G_ACTION_MAP(app->window), it->action) != NULL) continue;
        GSimpleAction *action = NULL;
        if (it->kind == MENU_ITEM_CHECK) {
            action = g_simple_action_new_stateful(it->action, NULL,
                                                 g_variant_new_boolean(menu_item_checked(it, &ctx)));
        } else if (it->kind == MENU_ITEM_RADIO) {
            const char *initial = "system";
            for (gsize j = 0; j < count; j++) {
                if (items[j].kind == MENU_ITEM_RADIO && items[j].action &&
                    strcmp(items[j].action, it->action) == 0 && menu_item_checked(&items[j], &ctx)) {
                    initial = items[j].target;
                    break;
                }
            }
            action = g_simple_action_new_stateful(it->action, G_VARIANT_TYPE_STRING,
                                                 g_variant_new_string(initial));
        } else {
            action = g_simple_action_new(it->action, NULL);
        }
        g_object_set_data_full(G_OBJECT(action), "menu-action-id", g_strdup(it->action), g_free);
        if (it->kind == MENU_ITEM_CHECK || it->kind == MENU_ITEM_RADIO)
            g_signal_connect(action, "change-state", G_CALLBACK(on_menu_state), app);
        else
            g_signal_connect(action, "activate", G_CALLBACK(on_menu_action), app);
        g_action_map_add_action(G_ACTION_MAP(app->window), G_ACTION(action));
        g_object_unref(action);
    }
    // The keys the menus show come from the shortcut table, so a key the
    // person recorded in Settings › Keyboard & Mouse is the one the menu
    // prints and the one the handler matches.
    shortcuts_apply_accels(app);
}

static void menu_toggle(App *app) {
    if (app != NULL && app->settings != NULL && app->settings->standard_menu &&
        app->menubar != NULL) {
        gtk_widget_child_focus(app->menubar, GTK_DIR_TAB_FORWARD);
        return;
    }
    GtkWidget *btn = app->menu_button;
    if (btn == NULL || !gtk_widget_get_visible(btn)) btn = app->menu_button_float;
    if (btn == NULL) return;
    GtkMenuButton *button = GTK_MENU_BUTTON(btn);
    if (gtk_menu_button_get_active(button)) gtk_menu_button_popdown(button);
    else gtk_menu_button_popup(button);
}

static gboolean menu_toggle_idle(gpointer data) {
    menu_toggle(data);
    return G_SOURCE_REMOVE;
}

// Popups opened from a key event are closed again by that same event's
// release, so open after the event has been handled.
static void menu_toggle_from_key(App *app) {
    g_idle_add(menu_toggle_idle, app);
}

static void separate_split(App *app, Tab *tab) {
    if (tab == NULL || tab->split_id == 0) return;
    Space *space = tab->space;
    Split *s = split_find(space, tab->split_id);
    if (s == NULL) {
        tab->split_id = 0;
        return;
    }
    split_dissolve(app, s);
    activate_tab(app, tab);
    split_update_focus(app);
    schedule_save(app);
}

static void cycle_tab(App *app, int delta) {
    Space *space = app->active_space;
    if (space == NULL || space->tabs->len < 2 || app->active == NULL) return;
    guint index = 0;
    if (!g_ptr_array_find(space->tabs, app->active, &index)) return;
    guint n = space->tabs->len;
    guint next = delta > 0 ? (index + 1) % n : (index + n - 1) % n;
    activate_tab(app, g_ptr_array_index(space->tabs, next));
}

static void on_open_file_ready(GObject *source, GAsyncResult *res, gpointer data) {
    App *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file != NULL) {
        char *path = g_file_get_path(file);
        if (path != NULL) {
            char *uri = g_filename_to_uri(path, NULL, NULL);
            if (uri != NULL) {
                app_open_tab(app, uri);
                g_free(uri);
            }
            g_free(path);
        }
        g_object_unref(file);
    }
    if (error != NULL) g_error_free(error);
}

static void open_file_dialog(App *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Open File");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL, on_open_file_ready, app);
    g_object_unref(dialog);
}

static void on_shortcuts_closed(GtkWindow *window, gpointer data) {
    (void)window;
    App *app = data;
    app->shortcuts_window = NULL;
}

static void on_shortcuts_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    if (app->shortcuts_window != NULL) gtk_window_destroy(GTK_WINDOW(app->shortcuts_window));
}

static void open_shortcuts(App *app) {
    if (app->shortcuts_window != NULL) {
        gtk_window_present(GTK_WINDOW(app->shortcuts_window));
        return;
    }
    GtkWidget *win = gtk_window_new();
    app->shortcuts_window = win;
    gtk_window_set_title(GTK_WINDOW(win), "Keyboard Shortcuts");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_default_size(GTK_WINDOW(win), 460, 600);
    g_signal_connect(win, "destroy", G_CALLBACK(on_shortcuts_closed), app);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "settings-box");
    GtkWidget *note = gtk_label_new("Change these, or record new ones, in Settings › Keyboard & Mouse.");
    gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_add_css_class(note, "hint");
    gtk_widget_set_margin_bottom(note, 10);
    gtk_box_append(GTK_BOX(box), note);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_box_append(GTK_BOX(box), grid);

    int row = 0;
    MenuSection last = MENU_NONE;
    gsize count = shortcuts_specs_count();
    const ShortcutSpec *specs = shortcuts_specs();
    for (gsize i = 0; i < count; i++) {
        const ShortcutSpec *spec = &specs[i];
        if (spec->section != last) {
            last = spec->section;
            const char *heading = shortcuts_section_title(last);
            GtkWidget *h = gtk_label_new(heading);
            gtk_label_set_xalign(GTK_LABEL(h), 0.0f);
            gtk_widget_add_css_class(h, "heading");
            gtk_widget_set_margin_top(h, row == 0 ? 0 : 10);
            gtk_grid_attach(GTK_GRID(grid), h, 0, row, 2, 1);
            row++;
        }
        KeyCombo combo = shortcuts_combo(app->shortcuts, spec);
        char *display = keycombo_display(combo);
        GtkWidget *name = gtk_label_new(spec->title);
        gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
        gtk_widget_set_hexpand(name, TRUE);
        GtkWidget *keys = gtk_label_new(display);
        gtk_label_set_xalign(GTK_LABEL(keys), 1.0f);
        gtk_widget_add_css_class(keys, "hint");
        g_free(display);
        gtk_grid_attach(GTK_GRID(grid), name, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), keys, 1, row, 1, 1);
        row++;
    }
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(outer), scroll);
    GtkWidget *close = gtk_button_new_with_label("Close");
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_margin_top(close, 8);
    gtk_widget_set_margin_bottom(close, 12);
    gtk_widget_set_margin_end(close, 12);
    g_signal_connect(close, "clicked", G_CALLBACK(on_shortcuts_close_clicked), app);
    gtk_box_append(GTK_BOX(outer), close);
    gtk_window_set_child(GTK_WINDOW(win), outer);
    gtk_window_present(GTK_WINDOW(win));
}

static void on_fullscreen_changed(GObject *window, GParamSpec *spec, gpointer data) {
    (void)window;
    (void)spec;
    App *app = data;
    if (app == NULL || app->window == NULL) return;
    if (gtk_window_is_fullscreen(GTK_WINDOW(app->window)) && entry_shown(app)) hide_entry(app);
    apply_layout(app);
    menu_refresh(app);
}

// ── keys ────────────────────────────────────────────────────────────────────

// The combo a key event means, read through the same parser shortcuts.ini
// uses: GDK's keyval names (Left, comma, ISO_Left_Tab, braceleft, …) map to
// the canonical names, and Shift says nothing about "+" and "-".
static gboolean shortcut_combo_from_event(guint keyval, GdkModifierType state, KeyCombo *out) {
    const char *name = gdk_keyval_name(keyval);
    if (name == NULL) return FALSE;
    GString *text = g_string_new(NULL);
    if (state & GDK_CONTROL_MASK) g_string_append(text, "Ctrl+");
    if (state & GDK_ALT_MASK) g_string_append(text, "Alt+");
    if (state & GDK_SHIFT_MASK) g_string_append(text, "Shift+");
    if (state & GDK_SUPER_MASK) g_string_append(text, "Super+");
    g_string_append(text, name);
    gboolean ok = keycombo_parse(text->str, out);
    g_string_free(text, TRUE);
    return ok;
}

static gboolean focus_is_text(App *app) {
    GtkWidget *focus = gtk_root_get_focus(GTK_ROOT(app->window));
    return focus != NULL && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT(focus));
}

// Runs a command the way its menu entry would: a check entry toggles, the
// others act.
static void run_shortcut(App *app, const ShortcutSpec *spec) {
    if (spec == NULL) return;
    const MenuItem *item = menu_item_find(spec->id);
    if (item != NULL && item->kind == MENU_ITEM_CHECK) {
        MenuContext ctx;
        menu_fill_context(app, &ctx);
        GVariant *value = g_variant_ref_sink(g_variant_new_boolean(!menu_item_checked(item, &ctx)));
        menu_perform(app, spec->id, value);
        g_variant_unref(value);
    } else {
        menu_perform(app, spec->id, NULL);
    }
    menu_refresh(app);
}

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                               GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    App *app = data;
    gboolean ctrl = (state & GDK_CONTROL_MASK) != 0;
    gboolean alt = (state & GDK_ALT_MASK) != 0;
    gboolean shift = (state & GDK_SHIFT_MASK) != 0;
    gboolean super = (state & GDK_SUPER_MASK) != 0;

    if (keyval == GDK_KEY_F10 && !ctrl && !alt && !super) {
        menu_toggle_from_key(app);
        return TRUE;
    }
    if (keyval == GDK_KEY_Alt_L || keyval == GDK_KEY_Alt_R) {
        if (!ctrl && !shift && !super) app->alt_alone = TRUE;
        return FALSE;
    }
    app->alt_alone = FALSE;

    if (!ctrl && !alt && !super) {
        if (keyval == GDK_KEY_Escape) {
            // While a page holds pointer lock, Escape is the page's: WebKit
            // releases the pointer on it, before Search's own Escape jobs.
            if (app->active != NULL && app->active->pointer_locked) return FALSE;
            if (switcher_open(app)) {
                close_switcher(app);
                return TRUE;
            }
            if (find_open(app)) {
                close_find(app);
                return TRUE;
            }
            if (entry_shown(app)) {
                hide_entry(app);
                return TRUE;
            }
            if (app->ai_panel_revealer != NULL &&
                gtk_revealer_get_reveal_child(GTK_REVEALER(app->ai_panel_revealer))) {
                close_ai_panel(app);
                return TRUE;
            }
            if (gtk_revealer_get_reveal_child(GTK_REVEALER(app->panel_revealer))) {
                close_panel(app);
                return TRUE;
            }
            if (gtk_window_is_fullscreen(GTK_WINDOW(app->window))) {
                gtk_window_unfullscreen(GTK_WINDOW(app->window));
                return TRUE;
            }
            return FALSE;
        }
        if (keyval == GDK_KEY_Return && shift && find_open(app) && app->active) {
            find_step(app, TRUE);
            return TRUE;
        }
    }

    // Markdown editor: Ctrl+S saves the local file instead of hiding the
    // sidebar, and reaches the page controller while the textarea has focus.
    if (ctrl && !alt && !super && !shift && (keyval == GDK_KEY_s || keyval == GDK_KEY_S) &&
        app->active != NULL && app->active->doc_mode == DOC_MD_LOCAL) {
        doc_request_save(app->active);
        return TRUE;
    }

    // Every command key comes from the shortcut table — the same table the
    // menus print and Settings › Keyboard & Mouse edits.
    KeyCombo combo;
    if (shortcut_combo_from_event(keyval, state, &combo)) {
        const ShortcutSpec *spec = shortcuts_lookup(app->shortcuts, combo);
        if (spec != NULL) {
            // Cut, Copy, Paste … stay with the field while the caret is in one.
            if (spec->role == SHORTCUT_ROLE_TEXT_EDIT && focus_is_text(app)) return FALSE;
            // Ctrl+Shift+P floats media when the page has some; on any other
            // page the same key takes a screenshot (both share one combo
            // because the menu table has one unique default per key).
            if (strcmp(spec->id, "float-video") == 0) {
                MenuContext ctx;
                menu_fill_context(app, &ctx);
                const MenuItem *float_item = menu_item_find("float-video");
                const MenuItem *shot_item = menu_item_find("take-screenshot");
                if (float_item != NULL && !menu_item_enabled(float_item, &ctx) &&
                    shot_item != NULL && menu_item_enabled(shot_item, &ctx)) {
                    menu_perform(app, "take-screenshot", NULL);
                    menu_refresh(app);
                    return TRUE;
                }
            }
            run_shortcut(app, spec);
            return TRUE;
        }
        // Fixed aliases beside the table, used only while no command holds the
        // combo: Mac's ⌥←/→ and ⌃Tab, which were here before the table.
        if (!ctrl && alt && !super && !shift) {
            if (keyval == GDK_KEY_Left) {
                menu_perform(app, "back", NULL);
                menu_refresh(app);
                return TRUE;
            }
            if (keyval == GDK_KEY_Right) {
                menu_perform(app, "forward", NULL);
                menu_refresh(app);
                return TRUE;
            }
        }
        if (ctrl && !alt && !super && (keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab)) {
            menu_perform(app, shift ? "previous-tab" : "next-tab", NULL);
            menu_refresh(app);
            return TRUE;
        }
    }
    return FALSE;
}

// Alt pressed and released on its own opens the menu; any other key in
// between (Alt+Left, Alt+Tab, ...) cancels that.
static gboolean on_key_released(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                GdkModifierType state, gpointer data) {
    (void)controller;
    (void)keycode;
    (void)state;
    App *app = data;
    if ((keyval == GDK_KEY_Alt_L || keyval == GDK_KEY_Alt_R) && app->alt_alone) {
        app->alt_alone = FALSE;
        menu_toggle_from_key(app);
        return TRUE;
    }
    return FALSE;
}

// ── the frame ───────────────────────────────────────────────────────────────

static void refresh_newtab_pages(App *app) {
    if (app == NULL || app->spaces == NULL) return;
    for (guint i = 0; i < app->spaces->len; i++) {
        Space *space = g_ptr_array_index(app->spaces, i);
        for (guint j = 0; j < space->tabs->len; j++) {
            Tab *tab = g_ptr_array_index(space->tabs, j);
            if (!tab->newtab || tab->view == NULL) continue;
            webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), "search://newtab");
        }
    }
}

// Light, dark or the desktop's own: the same greys Design.swift uses.
static void apply_theme(App *app) {
    gboolean dark = app_theme_is_dark(app);
    gtk_widget_remove_css_class(app->window, "light");
    gtk_widget_remove_css_class(app->window, "dark");
    gtk_widget_add_css_class(app->window, dark ? "dark" : "light");
    refresh_newtab_pages(app);
    if (app->settings_window != NULL) {
        gtk_widget_remove_css_class(app->settings_window, "light");
        gtk_widget_remove_css_class(app->settings_window, "dark");
        gtk_widget_add_css_class(app->settings_window, dark ? "dark" : "light");
    }
    if (app->pip_window != NULL) {
        gtk_widget_remove_css_class(app->pip_window, "light");
        gtk_widget_remove_css_class(app->pip_window, "dark");
        gtk_widget_add_css_class(app->pip_window, dark ? "dark" : "light");
    }
    apply_surface_settings(app);
    menu_refresh(app);
}

static void on_settings_changed(GObject *settings, GParamSpec *spec, gpointer data) {
    (void)settings;
    (void)spec;
    apply_theme(data);
}

static char **startup_urls = NULL; // links handed to the program on the command line

static void open_cli_urls(App *app, char **urls) {
    if (app == NULL || urls == NULL) return;
    for (int i = 0; urls[i]; i++) {
        char *url = address_url_from_text(urls[i], settings_engine_template(app->settings->engine));
        if (url == NULL) continue;
        Tab *tab = app->active;
        const char *current = tab ? tab_url(tab) : NULL;
        if (tab && current == NULL) {
            tab->newtab = FALSE;
            hide_entry(app);
            webkit_web_view_load_uri(WEBKIT_WEB_VIEW(tab->view), url);
        } else {
            app_open_tab(app, url);
        }
        g_free(url);
    }
}

static void open_startup_urls(App *app) {
    open_cli_urls(app, startup_urls);
}

static App *app_first_for_profile(Runtime *rt, const char *profile_id) {
    if (rt == NULL) return NULL;
    for (guint i = 0; i < rt->apps->len; i++) {
        App *a = g_ptr_array_index(rt->apps, i);
        if (strcmp(a->profile_id, profile_id) == 0) return a;
    }
    return NULL;
}

static gboolean on_window_close(GtkWindow *window, gpointer data) {
    (void)window;
    App *app = data;
    if (app->ai_chat != NULL) close_ai_panel(app);
    Runtime *rt = app_runtime(app);
    if (app->owns_session) save_session_now(app);
    update_schedule_cancel(app);
    if (app->update_client != NULL) update_client_cancel(app->update_client);
    if (app->save_source) {
        g_source_remove(app->save_source);
        app->save_source = 0;
    }
    if (app->pip_tab != NULL || app->pip_window != NULL) pip_close(app, FALSE);
    if (rt != NULL) {
        for (guint i = 0; i < rt->apps->len; i++) {
            if (g_ptr_array_index(rt->apps, i) == app) {
                g_ptr_array_remove_index(rt->apps, i);
                break;
            }
        }
        if (app->owns_session) {
            App *next = app_first_for_profile(rt, app->profile_id);
            if (next != NULL) next->owns_session = TRUE;
        }
    }
    if (g_front_app == app) {
        g_front_app = rt != NULL && rt->apps->len > 0 ? g_ptr_array_index(rt->apps, rt->apps->len - 1) : NULL;
    }
    app->window = NULL;
    return FALSE;
}

static void on_window_focus(GObject *window, GParamSpec *spec, gpointer data) {
    (void)spec;
    if (gtk_window_is_active(GTK_WINDOW(window))) {
        App *app = data;
        g_front_app = app;
    }
}

static void connect_download_signals(App *app) {
    Runtime *rt = app_runtime(app);
    if (rt != NULL) {
        if (rt->downloads_connected) return; // one download listener for all windows
        rt->downloads_connected = TRUE;
    }
    app = NULL; // handler reads the front window when a download starts
    WebKitWebContext *context = webkit_web_context_get_default();
    WebKitNetworkSession *session = webkit_network_session_get_default();
    if (g_signal_lookup("download-started", G_OBJECT_TYPE(context)) != 0) {
        g_signal_connect(context, "download-started", G_CALLBACK(on_download_started), app);
    }
    if (session && g_signal_lookup("download-started", G_OBJECT_TYPE(session)) != 0) {
        g_signal_connect(session, "download-started", G_CALLBACK(on_download_started), app);
    }
}

static void on_downloads_button_clicked(GtkButton *button, gpointer data) {
    (void)button;
    toggle_panel(data, PANEL_DOWNLOADS);
}

static void on_bookmarks_button_clicked(GtkButton *button, gpointer data) {
    (void)button;
    toggle_panel(data, PANEL_BOOKMARKS);
}

static void on_sidebar_toggle_clicked(GtkButton *button, gpointer data) {
    (void)button;
    App *app = data;
    app->settings->sidebar_icons_only = !app->settings->sidebar_icons_only;
    settings_save(app->settings);
    apply_layout(app);
}


static void app_build_window(App *app, gboolean restore);

static Runtime *runtime_create(GtkApplication *gapp) {
    Runtime *rt = g_new0(Runtime, 1);
    char *config_root = g_build_filename(g_get_user_config_dir(), "search-linux", NULL);
    char *data_root = g_build_filename(g_get_user_data_dir(), "search-linux", NULL);
    rt->config_root = config_root;
    rt->data_root = data_root;
    rt->profiles = profiles_open(config_root, data_root);
    // Existing config/data trees may have been created with a permissive
    // umask; tighten them to 0700 directories and 0600 files at start-up.
    atrest_secure_tree(config_root);
    atrest_secure_tree(data_root);
    rt->shared = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    rt->apps = g_ptr_array_new();
    g_object_set_data(G_OBJECT(gapp), "search-runtime", rt);
    return rt;
}

static Shared *shared_for_profile(Runtime *rt, const char *profile_id) {
    Shared *shared = g_hash_table_lookup(rt->shared, profile_id);
    if (shared != NULL) return shared;
    shared = g_new0(Shared, 1);
    char *path;
    path = profile_config_path(rt->profiles, profile_id, "settings.ini");
    shared->settings = settings_open(path);
    g_free(path);
    shared->secrets = secrets_new_for_profile(profile_id);
    gboolean encrypt = shared->settings->encrypt_at_rest &&
                       shared_atrest_key_ensure(rt, shared, profile_id);
    path = profile_data_path(rt->profiles, profile_id, "history.jsonl");
    shared->history = history_open_ex(path, encrypt ? shared->atrest_key : NULL, encrypt);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "keywords.ini");
    shared->keywords = keyword_book_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "bookmarks.ini");
    shared->bookmarks = bookmarks_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "hides.ini");
    shared->hides = hides_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "sites.ini");
    shared->sites = sites_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "zooms.ini");
    shared->zooms = zoom_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "shortcuts.ini");
    shared->shortcuts = shortcuts_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "custom-filters.txt");
    shared->custom = custom_filters_open(path);
    g_free(path);
    path = profile_config_path(rt->profiles, profile_id, "devmode.ini");
    shared->devmode = devmode_open(path);
    g_free(path);
    shared->translate_cache = translate_cache_new();
    shared->ai_secrets = ai_secrets_new();
    g_hash_table_insert(rt->shared, g_strdup(profile_id), shared);
    return shared;
}

static Shared *app_shared(App *app) {
    if (app == NULL) return NULL;
    Runtime *rt = app_runtime(app);
    if (rt == NULL) return NULL;
    return g_hash_table_lookup(rt->shared, app->profile_id);
}

// Loads (or creates) the per-profile 256-bit at-rest key. The desktop keyring
// is preferred; a 0600 key file is the fallback when no Secret Service runs.
static gboolean shared_atrest_key_ensure(Runtime *rt, Shared *shared, const char *profile_id) {
    if (rt == NULL || shared == NULL) return FALSE;
    if (shared->atrest_key_ready) return TRUE;

    char *b64 = secrets_vault_key_load(shared->secrets, profile_id);
    if (b64 != NULL) {
        if (atrest_key_from_base64(b64, shared->atrest_key)) {
            g_free(b64);
            shared->atrest_key_ready = TRUE;
            shared->atrest_key_from_keyring = TRUE;
            return TRUE;
        }
        g_free(b64);
    }

    char *keyfile = profile_config_path(rt->profiles, profile_id, "atrest.key");
    if (g_file_test(keyfile, G_FILE_TEST_EXISTS)) {
        GError *error = NULL;
        if (atrest_key_load_or_create(keyfile, shared->atrest_key, NULL, &error)) {
            shared->atrest_key_ready = TRUE;
            shared->atrest_key_from_file = TRUE;
            g_free(keyfile);
            return TRUE;
        }
        if (error != NULL) {
            g_warning("search: could not read the at-rest key file: %s", error->message);
            g_error_free(error);
        }
        g_free(keyfile);
        return FALSE;
    }

    GError *error = NULL;
    if (!atrest_key_generate(shared->atrest_key, &error)) {
        if (error != NULL) {
            g_warning("search: could not create the at-rest key: %s", error->message);
            g_error_free(error);
        }
        g_free(keyfile);
        return FALSE;
    }
    char *new_b64 = atrest_key_to_base64(shared->atrest_key);
    if (secrets_vault_key_store(shared->secrets, profile_id, new_b64)) {
        shared->atrest_key_from_keyring = TRUE;
    } else if (atrest_key_save_file(keyfile, shared->atrest_key, &error)) {
        shared->atrest_key_from_file = TRUE;
    } else {
        if (error != NULL) {
            g_warning("search: could not save the at-rest key: %s", error->message);
            g_error_free(error);
        }
        g_free(new_b64);
        g_free(keyfile);
        memset(shared->atrest_key, 0, sizeof shared->atrest_key);
        return FALSE;
    }
    g_free(new_b64);
    g_free(keyfile);
    shared->atrest_key_ready = TRUE;
    return TRUE;
}

static char *load_script(const char *resource) {
    GBytes *bytes = g_resources_lookup_data(resource, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (bytes == NULL) return NULL;
    gsize size = 0;
    const char *data = g_bytes_get_data(bytes, &size);
    char *text = g_strndup(data, size);
    g_bytes_unref(bytes);
    return text;
}

static App *app_new_window(GtkApplication *gapp, const char *profile_id, gboolean restore) {
    Runtime *rt = runtime_of(gapp);
    if (rt == NULL) return NULL;
    const char *pid = profile_id;
    if (pid == NULL || pid[0] == '\0' || profiles_find(rt->profiles, pid) == NULL) pid = PROFILE_DEFAULT_ID;
    App *app = g_new0(App, 1);
    app->gapp = gapp;
    app->profiles = rt->profiles;
    app->profile_id = g_strdup(pid);
    app->owns_session = app_first_for_profile(rt, pid) == NULL;
    app->spaces = g_ptr_array_new();
    app->pins = g_ptr_array_new();
    app->closed = g_ptr_array_new();
    app->downloads = g_ptr_array_new_with_free_func(download_item_free);
    app->switch_tabs = g_ptr_array_new();
    app->panel_mode = PANEL_NONE;
    app->tabstates = tabstate_new();
    app->pin_folders_collapsed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    app->blocked_popups = g_ptr_array_new_with_free_func(g_free);
    char *ext_registry = app_config_path(app, "extensions.ini");
    app->extensions = extensions_store_open(ext_registry);
    g_free(ext_registry);
    char *ext_storage_path = app_data_path(app, "extension-storage.ini");
    app->extension_storage = extension_storage_open(ext_storage_path);
    g_free(ext_storage_path);

    Shared *shared = shared_for_profile(rt, pid);
    app->history = shared->history;
    app->bookmarks = shared->bookmarks;
    app->settings = shared->settings;
    app->keywords = shared->keywords;
    app->shortcuts = shared->shortcuts;
    app->devmode = shared->devmode;
    app->hides = shared->hides;
    app->sites = shared->sites;
    app->secrets = shared->secrets;
    app->zooms = shared->zooms;
    app->custom = shared->custom;
    app->translate_cache = shared->translate_cache;
    app->ai_secrets = shared->ai_secrets;

    app->suggest = suggest_client_new();
    const char *testing = g_getenv("SEARCH_TESTING");
    if (testing != NULL && testing[0] != '\0') {
        suggest_client_set_allow_http_loopback(app->suggest, TRUE);
    }
    app->update_client = update_client_new();
    if (testing != NULL && testing[0] != '\0')
        update_client_set_allow_http_loopback(app->update_client, TRUE);
    update_client_set_proxy(app->update_client, app->settings->proxy);
    app->reader_js = load_script("/app/search/reader.js");
    app->login_js = load_script("/app/search/login.js");
    app->peek_js = load_script("/app/search/peek.js");
    app->translate_js = load_script("/app/search/translate.js");
    app->pip_js = load_script("/app/search/pip.js");

    GBytes *autofill = g_resources_lookup_data("/app/search/autofill.js", G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (autofill) {
        gsize size = 0;
        const char *data_js = g_bytes_get_data(autofill, &size);
        app->autofill_js = g_strndup(data_js, size);
        g_bytes_unref(autofill);
    }
    app->autofill = autofill_secrets_new();
    app->auth_vault = http_auth_vault_new_libsecret(pid);
    app->auth_prompts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    app->style_css = load_script("/app/search/style.css");
    app->outline_js = load_script("/app/search/outline.js");
    app->find_js = load_script("/app/search/find.js");
    app->autoscroll_js = load_script("/app/search/autoscroll.js");
    app->scroll_js = load_script("/app/search/scroll.js");
    app->doc_js = load_script("/app/search/doc.js");
    app->ai_js = load_script("/app/search/ai-page.js");
    app->doc_session = soup_session_new();
    soup_session_set_timeout(app->doc_session, 20);

    g_ptr_array_add(rt->apps, app);
    g_front_app = app;
    app_build_window(app, restore);
    return app;
}

static void on_activate(GtkApplication *gapp, gpointer data) {
    (void)data;
    Runtime *rt = runtime_of(gapp);
    if (rt == NULL) rt = runtime_create(gapp);
    if (rt->apps->len > 0 && g_front_app != NULL && g_front_app->window != NULL) {
        gtk_window_present(GTK_WINDOW(g_front_app->window));
        return;
    }
    const char *wanted = g_getenv("SEARCH_PROFILE");
    if (wanted == NULL || profiles_find(rt->profiles, wanted) == NULL) wanted = rt->profiles->active;
    if (wanted == NULL || profiles_find(rt->profiles, wanted) == NULL) wanted = PROFILE_DEFAULT_ID;
    app_new_window(gapp, wanted, TRUE);
}

// Every invocation reaches the primary process here: a second `search URL`
// from a desktop link opens in the running browser instead of starting a
// second process (single instance via the GtkApplication id), and a second
// `search` with no links opens another window.
static gint on_command_line(GApplication *application, GApplicationCommandLine *cmdline, gpointer data) {
    (void)data;
    GtkApplication *gapp = GTK_APPLICATION(application);
    Runtime *rt = runtime_of(gapp);
    if (rt == NULL) rt = runtime_create(gapp);
    int argc = 0;
    char **argv = g_application_command_line_get_arguments(cmdline, &argc);
    GPtrArray *urls = g_ptr_array_new();
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        g_ptr_array_add(urls, argv[i]);
    }
    g_ptr_array_add(urls, NULL);

    const char *wanted = g_application_command_line_getenv(cmdline, "SEARCH_PROFILE");
    if (wanted == NULL || profiles_find(rt->profiles, wanted) == NULL) wanted = rt->profiles->active;
    if (wanted == NULL || profiles_find(rt->profiles, wanted) == NULL) wanted = PROFILE_DEFAULT_ID;

    if (urls->len > 1) {
        App *target = NULL;
        if (g_front_app != NULL && g_front_app->window != NULL &&
            g_strcmp0(g_front_app->profile_id, wanted) == 0)
            target = g_front_app;
        else
            target = app_first_for_profile(rt, wanted);
        if (target != NULL) {
            open_cli_urls(target, (char **)urls->pdata);
            if (target->window != NULL) gtk_window_present(GTK_WINDOW(target->window));
        } else {
            char **saved = startup_urls;
            startup_urls = (char **)urls->pdata;
            app_new_window(gapp, wanted, TRUE);
            startup_urls = saved;
        }
    } else {
        app_new_window(gapp, wanted, TRUE);
    }
    g_ptr_array_free(urls, TRUE);
    g_strfreev(argv);
    return 0;
}

static void app_build_window(App *app, gboolean restore) {
    GtkApplication *gapp = app->gapp;
    Runtime *rt = runtime_of(gapp);

    app->window = gtk_application_window_new(gapp);
    gtk_window_set_title(GTK_WINDOW(app->window), "Search");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1200, 800);
    g_signal_connect(app->window, "close-request", G_CALLBACK(on_window_close), app);
    g_signal_connect(app->window, "notify::is-active", G_CALLBACK(on_window_focus), app);

    if (rt == NULL || !rt->css_loaded) {
        GtkCssProvider *css = gtk_css_provider_new();
        gtk_css_provider_load_from_resource(css, "/app/search/style.css");
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_object_unref(css);
        if (rt != NULL) rt->css_loaded = TRUE;
    }

    GtkSettings *gtk_settings = gtk_settings_get_default();
    g_signal_connect(gtk_settings, "notify::gtk-application-prefer-dark-theme", G_CALLBACK(on_settings_changed), app);

    app->window_shell = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->window_shell, "window-shell");
    GMenuModel *bar_model = menu_build_bar_model();
    app->menubar = gtk_popover_menu_bar_new_from_model(bar_model);
    g_object_unref(bar_model);
    gtk_widget_add_css_class(app->menubar, "standard-menubar");
    gtk_widget_set_visible(app->menubar, app->settings->standard_menu);
    gtk_box_append(GTK_BOX(app->window_shell), app->menubar);

    app->root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(app->root, "root");

    // The column: spaces chips, pins, tabs, then "New tab".
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    app->sidebar = sidebar;
    gtk_widget_add_css_class(sidebar, "sidebar");
    gtk_widget_set_size_request(sidebar, SIDEBAR_WIDTH, -1);
    {
        GtkGesture *sidebar_rc = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(sidebar_rc), GDK_BUTTON_SECONDARY);
        g_signal_connect(sidebar_rc, "pressed", G_CALLBACK(on_sidebar_right_click), app);
        gtk_widget_add_controller(sidebar, GTK_EVENT_CONTROLLER(sidebar_rc));
    }

    app->spaces_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(app->spaces_box, "spaces");

    // The main menu: a ☰ button at the top right of the column.
    GMenuModel *menu_model = menu_build_model();
    app->menu_button = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(app->menu_button), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(app->menu_button), menu_model);
    gtk_widget_set_tooltip_text(app->menu_button, "Main menu (F10)");
    gtk_widget_add_css_class(app->menu_button, "menu-button");
    widget_set_accessible_label(app->menu_button, "Main menu");
    gtk_widget_set_focusable(app->menu_button, TRUE);
    gtk_widget_set_halign(app->menu_button, GTK_ALIGN_END);
    gtk_widget_set_valign(app->menu_button, GTK_ALIGN_START);
    gtk_widget_set_margin_end(app->menu_button, 6);
    gtk_widget_set_margin_top(app->menu_button, 4);
    g_signal_connect(app->menu_button, "notify::active", G_CALLBACK(on_menu_button_active), app);

    // The same menu floating over the page while the sidebar is hidden, so
    // it stays one click away.
    app->menu_button_float = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(app->menu_button_float), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(app->menu_button_float), menu_model);
    gtk_widget_set_tooltip_text(app->menu_button_float, "Main menu (F10)");
    gtk_widget_add_css_class(app->menu_button_float, "menu-button");
    gtk_widget_add_css_class(app->menu_button_float, "floating-menu");
    widget_set_accessible_label(app->menu_button_float, "Main menu");
    gtk_widget_set_focusable(app->menu_button_float, TRUE);
    gtk_widget_set_halign(app->menu_button_float, GTK_ALIGN_START);
    gtk_widget_set_valign(app->menu_button_float, GTK_ALIGN_START);
    gtk_widget_set_margin_start(app->menu_button_float, 10);
    gtk_widget_set_margin_top(app->menu_button_float, 10);
    g_signal_connect(app->menu_button_float, "notify::active", G_CALLBACK(on_menu_button_active), app);
    g_object_unref(menu_model);

    app->sidebar_toggle = gtk_button_new_with_label("\xe2\x87\xa4");
    gtk_widget_add_css_class(app->sidebar_toggle, "menu-button");
    gtk_widget_set_tooltip_text(app->sidebar_toggle, "Collapse sidebar to icons");
    widget_set_accessible_label(app->sidebar_toggle, "Collapse or expand sidebar");
    gtk_widget_set_focusable(app->sidebar_toggle, TRUE);
    g_signal_connect(app->sidebar_toggle, "clicked", G_CALLBACK(on_sidebar_toggle_clicked), app);

    app->sidebar_header_buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(app->sidebar_header_buttons, "header-buttons");
    gtk_widget_set_valign(app->sidebar_header_buttons, GTK_ALIGN_START);
    gtk_widget_set_halign(app->sidebar_header_buttons, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(app->sidebar_header_buttons), app->sidebar_toggle);
    gtk_box_append(GTK_BOX(app->sidebar_header_buttons), app->menu_button);

    GtkWidget *topbar = gtk_overlay_new();
    gtk_widget_add_css_class(topbar, "topbar");
    app->sidebar_header = topbar;
    gtk_overlay_set_child(GTK_OVERLAY(topbar), app->spaces_box);
    gtk_overlay_add_overlay(GTK_OVERLAY(topbar), app->sidebar_header_buttons);

    app->pins_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->pins_box, "pins");
    app->pin_folders_collapsed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    app->list = GTK_LIST_BOX(gtk_list_box_new());
    gtk_widget_add_css_class(GTK_WIDGET(app->list), "tabs");
    gtk_list_box_set_selection_mode(app->list, GTK_SELECTION_NONE);
    gtk_widget_set_valign(GTK_WIDGET(app->list), GTK_ALIGN_START);
    g_signal_connect(app->list, "row-activated", G_CALLBACK(on_row_activated), app);

    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(column), topbar);
    gtk_box_append(GTK_BOX(column), app->pins_box);
    gtk_box_append(GTK_BOX(column), GTK_WIDGET(app->list));
    GtkWidget *newtab = gtk_button_new_with_label("+  New tab");
    gtk_widget_add_css_class(newtab, "newtab");
    gtk_widget_set_halign(newtab, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(newtab, "New Tab (Ctrl+T)");
    widget_set_accessible_label(newtab, "New tab");
    gtk_widget_set_focusable(newtab, TRUE);
    g_signal_connect(newtab, "clicked", G_CALLBACK(on_newtab_clicked), app);
    app->newtab_button = newtab;
    gtk_box_append(GTK_BOX(column), newtab);
    GtkWidget *newpriv = gtk_button_new_with_label("\xe2\x8a\x98  New private tab");
    gtk_widget_add_css_class(newpriv, "newtab");
    gtk_widget_add_css_class(newpriv, "new-private");
    gtk_widget_set_halign(newpriv, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(newpriv, "New Private Tab (Ctrl+Shift+N)");
    widget_set_accessible_label(newpriv, "New private tab");
    gtk_widget_set_focusable(newpriv, TRUE);
    g_signal_connect(newpriv, "clicked", G_CALLBACK(on_new_private_tab_clicked), app);
    app->new_private_button = newpriv;
    gtk_box_append(GTK_BOX(column), newpriv);
    GtkWidget *bm_btn = gtk_button_new_with_label("\xe2\x98\x85  Bookmarks");
    gtk_widget_add_css_class(bm_btn, "downloads-button");
    gtk_widget_set_halign(bm_btn, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(bm_btn, "Show bookmarks (Ctrl+Shift+B)");
    widget_set_accessible_label(bm_btn, "Show bookmarks");
    gtk_widget_set_focusable(bm_btn, TRUE);
    g_signal_connect(bm_btn, "clicked", G_CALLBACK(on_bookmarks_button_clicked), app);
    app->bookmarks_button = bm_btn;
    gtk_box_append(GTK_BOX(column), bm_btn);
    GtkWidget *dl_btn = gtk_button_new_with_label("\xe2\xac\x87  Downloads");
    gtk_widget_add_css_class(dl_btn, "downloads-button");
    gtk_widget_set_halign(dl_btn, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(dl_btn, "Show downloads (Ctrl+J)");
    widget_set_accessible_label(dl_btn, "Show downloads");
    gtk_widget_set_focusable(dl_btn, TRUE);
    gtk_widget_set_visible(dl_btn, FALSE);
    g_signal_connect(dl_btn, "clicked", G_CALLBACK(on_downloads_button_clicked), app);
    app->downloads_button = dl_btn;
    gtk_box_append(GTK_BOX(column), dl_btn);
    char *profile_label = g_strdup_printf("\xe2\x97\x89  Profile: %s", profile_name_for(app, app->profile_id));
    app->profile_button = gtk_button_new_with_label(profile_label);
    g_free(profile_label);
    gtk_widget_add_css_class(app->profile_button, "profile-button");
    gtk_widget_set_halign(app->profile_button, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text(app->profile_button, "Switch profile");
    widget_set_accessible_label(app->profile_button, "Switch profile");
    gtk_widget_set_focusable(app->profile_button, TRUE);
    g_signal_connect(app->profile_button, "clicked", G_CALLBACK(on_profile_button_clicked), app);
    gtk_box_append(GTK_BOX(column), app->profile_button);
    app->extensions_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(app->extensions_bar, "extensions-bar");
    gtk_widget_set_halign(app->extensions_bar, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(column), app->extensions_bar);
    extensions_refresh_sidebar(app);

    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), column);
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_box_append(GTK_BOX(sidebar), scrolled);

    // "What's playing": appears at the foot of the sidebar when a page is
    // playing (or has loaded) media. The page script reports it over JS.
    app->media_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(app->media_panel, "media-panel");
    gtk_widget_set_visible(app->media_panel, FALSE);
    GtkWidget *media_heading = gtk_label_new("What's playing");
    gtk_widget_add_css_class(media_heading, "media-heading");
    gtk_label_set_xalign(GTK_LABEL(media_heading), 0.0f);
    gtk_box_append(GTK_BOX(app->media_panel), media_heading);
    app->media_rows = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_box_append(GTK_BOX(app->media_panel), app->media_rows);
    gtk_box_append(GTK_BOX(sidebar), app->media_panel);
    gtk_box_append(GTK_BOX(app->root), sidebar);

    // The pages, with the field, find bar, panels and switcher floating over,
    // and the bookmarks bar above them.
    GtkWidget *mainbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(mainbox, TRUE);
    gtk_widget_set_vexpand(mainbox, TRUE);

    // Top tabs layout: back/forward/reload on the left, then tabs. Hidden
    // while the sidebar layout is active.
    app->top_strip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(app->top_strip, "top-tabs-bar");
    GtkWidget *nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(nav, "top-nav");
    app->back_button = gtk_button_new_with_label("\xe2\x80\xb9");
    gtk_widget_add_css_class(app->back_button, "top-nav-button");
    gtk_widget_set_tooltip_text(app->back_button, "Back (Ctrl+[)");
    widget_set_accessible_label(app->back_button, "Back");
    gtk_widget_set_focusable(app->back_button, TRUE);
    g_signal_connect(app->back_button, "clicked", G_CALLBACK(on_top_back_clicked), app);
    app->forward_button = gtk_button_new_with_label("\xe2\x80\xba");
    gtk_widget_add_css_class(app->forward_button, "top-nav-button");
    gtk_widget_set_tooltip_text(app->forward_button, "Forward (Ctrl+])");
    widget_set_accessible_label(app->forward_button, "Forward");
    gtk_widget_set_focusable(app->forward_button, TRUE);
    g_signal_connect(app->forward_button, "clicked", G_CALLBACK(on_top_forward_clicked), app);
    app->reload_button = gtk_button_new_with_label("\xe2\x9f\xb3");
    gtk_widget_add_css_class(app->reload_button, "top-nav-button");
    gtk_widget_set_tooltip_text(app->reload_button, "Reload (Ctrl+R)");
    widget_set_accessible_label(app->reload_button, "Reload");
    gtk_widget_set_focusable(app->reload_button, TRUE);
    g_signal_connect(app->reload_button, "clicked", G_CALLBACK(on_top_reload_clicked), app);
    gtk_box_append(GTK_BOX(nav), app->back_button);
    gtk_box_append(GTK_BOX(nav), app->forward_button);
    gtk_box_append(GTK_BOX(nav), app->reload_button);
    gtk_box_append(GTK_BOX(app->top_strip), nav);
    GtkWidget *top_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(top_scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_widget_set_hexpand(top_scroll, TRUE);
    gtk_widget_set_size_request(top_scroll, -1, 34);
    app->top_tabs_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(app->top_tabs_box, "top-tabs");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(top_scroll), app->top_tabs_box);
    gtk_box_append(GTK_BOX(app->top_strip), top_scroll);
    GMenuModel *top_model = menu_build_model();
    GtkWidget *top_menu = gtk_menu_button_new();
    app->top_menu_button = top_menu;
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(top_menu), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(top_menu), top_model);
    g_object_unref(top_model);
    gtk_widget_add_css_class(top_menu, "menu-button");
    gtk_widget_set_focusable(top_menu, TRUE);
    gtk_widget_set_tooltip_text(top_menu, "Main menu (F10)");
    widget_set_accessible_label(top_menu, "Main menu");
    gtk_box_append(GTK_BOX(app->top_strip), top_menu);
    gtk_widget_set_visible(app->top_strip, FALSE);
    gtk_box_append(GTK_BOX(mainbox), app->top_strip);

    app->bookmarks_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(app->bookmarks_bar, "bookmarks-bar");
    gtk_box_append(GTK_BOX(mainbox), app->bookmarks_bar);

    app->stack = gtk_stack_new();
    gtk_widget_set_hexpand(app->stack, TRUE);
    gtk_widget_set_vexpand(app->stack, TRUE);
    gtk_widget_add_css_class(app->stack, "pages");

    app->content_overlay = gtk_overlay_new();
    gtk_widget_set_hexpand(app->content_overlay, TRUE);
    gtk_widget_set_vexpand(app->content_overlay, TRUE);
    gtk_overlay_set_child(GTK_OVERLAY(app->content_overlay), app->stack);
    GtkDropTarget *content_drop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(content_drop), GTK_PHASE_CAPTURE);
    g_signal_connect(content_drop, "drop", G_CALLBACK(on_content_drop), app);
    gtk_widget_add_controller(app->content_overlay, GTK_EVENT_CONTROLLER(content_drop));
    gtk_box_append(GTK_BOX(mainbox), app->content_overlay);

    // The field
    app->entry_wrap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_halign(app->entry_wrap, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->entry_wrap, GTK_ALIGN_CENTER);
    app->entry = GTK_ENTRY(gtk_entry_new());
    gtk_widget_add_css_class(GTK_WIDGET(app->entry), "omnibox-entry");
    gtk_editable_set_width_chars(GTK_EDITABLE(app->entry), 52);
    gtk_widget_set_size_request(GTK_WIDGET(app->entry), 520, -1);
    app->entry_private_chip = gtk_label_new("\xe2\x8a\x98 Private");
    gtk_widget_add_css_class(app->entry_private_chip, "private-chip");
    gtk_widget_set_valign(app->entry_private_chip, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_end(app->entry_private_chip, 8);
    gtk_widget_set_tooltip_text(app->entry_private_chip, "Private tab — nothing is saved");
    gtk_widget_set_visible(app->entry_private_chip, FALSE);
    g_signal_connect(app->entry, "activate", G_CALLBACK(on_entry_activate), app);
    g_signal_connect(app->entry, "changed", G_CALLBACK(on_entry_changed), app);

    app->completion_model = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
    app->completion = gtk_entry_completion_new();
    gtk_entry_completion_set_model(app->completion, GTK_TREE_MODEL(app->completion_model));
    gtk_entry_completion_set_text_column(app->completion, 0);
    gtk_entry_completion_set_minimum_key_length(app->completion, 1);
    gtk_entry_completion_set_match_func(app->completion, match_all, NULL, NULL);
    gtk_entry_set_completion(app->entry, app->completion);

    gtk_box_append(GTK_BOX(app->entry_wrap), app->entry_private_chip);
    app->site_button = gtk_button_new_with_label("\xe2\x93\x98"); // ⓘ
    gtk_widget_add_css_class(app->site_button, "site-card-button");
    gtk_widget_set_tooltip_text(app->site_button, "Site settings");
    widget_set_accessible_label(app->site_button, "Site settings");
    gtk_widget_set_focusable(app->site_button, TRUE);
    gtk_widget_set_valign(app->site_button, GTK_ALIGN_CENTER);
    g_signal_connect(app->site_button, "clicked", G_CALLBACK(on_site_button_clicked), app);
    gtk_box_append(GTK_BOX(app->entry_wrap), GTK_WIDGET(app->entry));
    gtk_box_append(GTK_BOX(app->entry_wrap), app->site_button);
    app->revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_revealer_set_child(GTK_REVEALER(app->revealer), app->entry_wrap);
    watch_revealer(app->revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->revealer);

    // Find bar
    GtkWidget *find_wrap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(find_wrap, "findbar");
    app->find_entry = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(app->find_entry, "Find in page");
    g_signal_connect(app->find_entry, "changed", G_CALLBACK(on_find_changed), app);
    g_signal_connect(app->find_entry, "activate", G_CALLBACK(on_find_activate), app);
    app->find_label = GTK_LABEL(gtk_label_new(""));
    gtk_widget_add_css_class(GTK_WIDGET(app->find_label), "find-count");
    gtk_box_append(GTK_BOX(find_wrap), GTK_WIDGET(app->find_entry));
    gtk_box_append(GTK_BOX(find_wrap), GTK_WIDGET(app->find_label));
    app->find_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->find_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->find_revealer, GTK_ALIGN_END);
    gtk_widget_set_valign(app->find_revealer, GTK_ALIGN_START);
    gtk_revealer_set_child(GTK_REVEALER(app->find_revealer), find_wrap);
    watch_revealer(app->find_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->find_revealer);

    // Panel
    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(panel, "panel");
    gtk_widget_set_size_request(panel, 340, -1);
    gtk_widget_set_vexpand(panel, TRUE);
    GtkWidget *pheader = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(pheader, "panel-header");
    app->panel_title = gtk_label_new("Bookmarks");
    gtk_widget_add_css_class(app->panel_title, "panel-title");
    gtk_label_set_xalign(GTK_LABEL(app->panel_title), 0.0f);
    gtk_widget_set_hexpand(app->panel_title, TRUE);
    GtkWidget *pclose = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(pclose, "panel-close");
    gtk_widget_set_tooltip_text(pclose, "Close panel");
    widget_set_accessible_label(pclose, "Close panel");
    gtk_widget_set_focusable(pclose, TRUE);
    g_signal_connect(pclose, "clicked", G_CALLBACK(on_panel_close), app);
    gtk_box_append(GTK_BOX(pheader), app->panel_title);
    gtk_box_append(GTK_BOX(pheader), pclose);
    gtk_box_append(GTK_BOX(panel), pheader);

    GtkWidget *pfilter = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(pfilter, "panel-filter");
    app->panel_filter = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(app->panel_filter, "Filter");
    g_signal_connect(app->panel_filter, "changed", G_CALLBACK(on_panel_filter_changed), app);
    gtk_box_append(GTK_BOX(pfilter), GTK_WIDGET(app->panel_filter));
    gtk_box_append(GTK_BOX(panel), pfilter);

    // Bookmarks panel tools: folders, sorting, import/export.
    GtkWidget *tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(tools, "panel-tools");
    GtkWidget *nb = gtk_button_new_with_label("+ Folder");
    gtk_widget_add_css_class(nb, "panel-tool");
    gtk_widget_set_focusable(nb, TRUE);
    gtk_widget_set_tooltip_text(nb, "New bookmark folder");
    g_signal_connect(nb, "clicked", G_CALLBACK(on_bm_new_folder_btn), app);
    GtkWidget *sort = gtk_button_new_with_label("Sort");
    gtk_widget_add_css_class(sort, "panel-tool");
    gtk_widget_set_focusable(sort, TRUE);
    gtk_widget_set_tooltip_text(sort, "Sort bookmarks");
    g_object_set_data(G_OBJECT(sort), "bm-app", app);
    g_signal_connect(sort, "clicked", G_CALLBACK(on_bm_sort_btn), NULL);
    GtkWidget *exp = gtk_button_new_with_label("Export");
    gtk_widget_add_css_class(exp, "panel-tool");
    gtk_widget_set_focusable(exp, TRUE);
    gtk_widget_set_tooltip_text(exp, "Export bookmarks");
    g_object_set_data(G_OBJECT(exp), "bm-app", app);
    g_signal_connect(exp, "clicked", G_CALLBACK(on_bm_export_btn), NULL);
    GtkWidget *imp = gtk_button_new_with_label("Import");
    gtk_widget_add_css_class(imp, "panel-tool");
    gtk_widget_set_focusable(imp, TRUE);
    gtk_widget_set_tooltip_text(imp, "Import bookmarks from HTML");
    g_signal_connect(imp, "clicked", G_CALLBACK(on_bm_import_btn), app);
    gtk_box_append(GTK_BOX(tools), nb);
    gtk_box_append(GTK_BOX(tools), sort);
    gtk_box_append(GTK_BOX(tools), exp);
    gtk_box_append(GTK_BOX(tools), imp);
    app->bookmark_panel_tools = tools;
    gtk_box_append(GTK_BOX(panel), tools);

    app->panel_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(app->panel_actions, "panel-actions");
    gtk_widget_set_visible(app->panel_actions, FALSE);
    gtk_box_append(GTK_BOX(panel), app->panel_actions);

    app->panel_status = gtk_label_new("");
    gtk_widget_add_css_class(app->panel_status, "panel-status");
    gtk_label_set_xalign(GTK_LABEL(app->panel_status), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(app->panel_status), PANGO_ELLIPSIZE_END);
    gtk_widget_set_visible(app->panel_status, FALSE);
    gtk_box_append(GTK_BOX(panel), app->panel_status);

    app->panel_rows = GTK_LIST_BOX(gtk_list_box_new());
    gtk_widget_add_css_class(GTK_WIDGET(app->panel_rows), "panel-rows");
    gtk_list_box_set_selection_mode(app->panel_rows, GTK_SELECTION_NONE);
    g_signal_connect(app->panel_rows, "row-activated", G_CALLBACK(on_panel_row_activated), app);
    GtkWidget *pscroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(pscroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(pscroll), GTK_WIDGET(app->panel_rows));
    gtk_widget_set_vexpand(pscroll, TRUE);
    gtk_box_append(GTK_BOX(panel), pscroll);

    app->panel_revealer = gtk_revealer_new();
    gtk_widget_set_halign(app->panel_revealer, GTK_ALIGN_END);
    gtk_widget_set_valign(app->panel_revealer, GTK_ALIGN_FILL);
    gtk_revealer_set_transition_type(GTK_REVEALER(app->panel_revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
    gtk_revealer_set_child(GTK_REVEALER(app->panel_revealer), panel);
    watch_revealer(app->panel_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->panel_revealer);

    // Tab switcher
    GtkWidget *swbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(swbox, "switcher-box");
    gtk_widget_set_size_request(swbox, 480, -1);
    app->switch_entry = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(app->switch_entry, "Switch to tab");
    g_signal_connect(app->switch_entry, "changed", G_CALLBACK(on_switcher_changed), app);
    g_signal_connect(app->switch_entry, "activate", G_CALLBACK(on_switcher_activate), app);
    GtkEventController *swkeys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(swkeys, GTK_PHASE_CAPTURE);
    g_signal_connect(swkeys, "key-pressed", G_CALLBACK(on_switch_entry_key), app);
    gtk_widget_add_controller(GTK_WIDGET(app->switch_entry), swkeys);
    app->switch_list = GTK_LIST_BOX(gtk_list_box_new());
    gtk_widget_add_css_class(GTK_WIDGET(app->switch_list), "switcher-list");
    gtk_list_box_set_selection_mode(app->switch_list, GTK_SELECTION_NONE);
    g_signal_connect(app->switch_list, "row-activated", G_CALLBACK(on_switch_row_activated), app);
    GtkWidget *swscroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(swscroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(swscroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(swscroll), 320);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(swscroll), GTK_WIDGET(app->switch_list));
    gtk_box_append(GTK_BOX(swbox), GTK_WIDGET(app->switch_entry));
    gtk_box_append(GTK_BOX(swbox), swscroll);
    app->switch_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->switch_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->switch_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->switch_revealer, GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->switch_revealer, 90);
    gtk_revealer_set_child(GTK_REVEALER(app->switch_revealer), swbox);
    watch_revealer(app->switch_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->switch_revealer);

    // Saved logins under the top edge: shown only when the person clicks
    // into a login form and something is saved for the site.
    GtkWidget *fillbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(fillbar, "fillbar");
    gtk_widget_set_halign(fillbar, GTK_ALIGN_CENTER);
    app->fill_label = GTK_LABEL(gtk_label_new("Sign in as"));
    gtk_widget_add_css_class(GTK_WIDGET(app->fill_label), "fillbar-label");
    app->fill_buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *fill_close = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(fill_close, "fillbar-close");
    gtk_widget_set_tooltip_text(fill_close, "Dismiss");
    widget_set_accessible_label(fill_close, "Dismiss sign-in bar");
    gtk_widget_set_focusable(fill_close, TRUE);
    g_signal_connect(fill_close, "clicked", G_CALLBACK(on_fill_close), app);
    gtk_box_append(GTK_BOX(fillbar), GTK_WIDGET(app->fill_label));
    gtk_box_append(GTK_BOX(fillbar), app->fill_buttons);
    gtk_box_append(GTK_BOX(fillbar), fill_close);
    app->fill_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->fill_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->fill_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->fill_revealer, GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->fill_revealer, 10);
    gtk_revealer_set_child(GTK_REVEALER(app->fill_revealer), fillbar);
    watch_revealer(app->fill_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->fill_revealer);

    // Blocked popup bar: says a popup was stopped and can open the list.
    GtkWidget *popbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(popbar, "popupbar");
    gtk_widget_set_halign(popbar, GTK_ALIGN_CENTER);
    app->popup_label = GTK_LABEL(gtk_label_new("Popup blocked"));
    gtk_widget_add_css_class(GTK_WIDGET(app->popup_label), "popupbar-label");
    GtkWidget *popup_show = gtk_button_new_with_label("Show blocked popups");
    gtk_widget_add_css_class(popup_show, "popupbar-choice");
    gtk_widget_set_focusable(popup_show, TRUE);
    g_signal_connect(popup_show, "clicked", G_CALLBACK(on_popup_show_clicked), app);
    GtkWidget *popup_close = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(popup_close, "popupbar-close");
    gtk_widget_set_tooltip_text(popup_close, "Dismiss");
    widget_set_accessible_label(popup_close, "Dismiss blocked popup bar");
    gtk_widget_set_focusable(popup_close, TRUE);
    g_signal_connect(popup_close, "clicked", G_CALLBACK(on_popup_dismiss_clicked), app);
    gtk_box_append(GTK_BOX(popbar), GTK_WIDGET(app->popup_label));
    gtk_box_append(GTK_BOX(popbar), popup_show);
    gtk_box_append(GTK_BOX(popbar), popup_close);
    app->popup_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->popup_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->popup_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->popup_revealer, GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->popup_revealer, 54);
    gtk_revealer_set_child(GTK_REVEALER(app->popup_revealer), popbar);
    watch_revealer(app->popup_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->popup_revealer);

    // Network error / captive portal bar: friendly message, login and Retry.
    GtkWidget *netbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(netbar, "netbar");
    gtk_widget_set_halign(netbar, GTK_ALIGN_CENTER);
    app->netbar_label = GTK_LABEL(gtk_label_new("Network error"));
    gtk_widget_add_css_class(GTK_WIDGET(app->netbar_label), "netbar-label");
    app->netbar_action = gtk_button_new_with_label("Open Login Page");
    gtk_widget_add_css_class(app->netbar_action, "netbar-choice");
    gtk_widget_set_focusable(app->netbar_action, FALSE);
    g_signal_connect(app->netbar_action, "clicked", G_CALLBACK(on_netbar_action_clicked), app);
    gtk_widget_set_visible(app->netbar_action, FALSE);
    app->netbar_retry = gtk_button_new_with_label("Retry");
    gtk_widget_add_css_class(app->netbar_retry, "netbar-choice");
    gtk_widget_set_focusable(app->netbar_retry, FALSE);
    g_signal_connect(app->netbar_retry, "clicked", G_CALLBACK(on_netbar_retry_clicked), app);
    GtkWidget *netbar_close = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(netbar_close, "netbar-close");
    gtk_widget_set_focusable(netbar_close, FALSE);
    g_signal_connect(netbar_close, "clicked", G_CALLBACK(on_netbar_close_clicked), app);
    gtk_box_append(GTK_BOX(netbar), GTK_WIDGET(app->netbar_label));
    gtk_box_append(GTK_BOX(netbar), app->netbar_action);
    gtk_box_append(GTK_BOX(netbar), app->netbar_retry);
    gtk_box_append(GTK_BOX(netbar), netbar_close);
    app->netbar_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->netbar_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->netbar_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->netbar_revealer, GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->netbar_revealer, 10);
    gtk_revealer_set_child(GTK_REVEALER(app->netbar_revealer), netbar);
    watch_revealer(app->netbar_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->netbar_revealer);

    // Translation status/error bar over the page.
    GtkWidget *tbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(tbar, "fillbar");
    gtk_widget_add_css_class(tbar, "translatebar");
    gtk_widget_set_halign(tbar, GTK_ALIGN_CENTER);
    app->translate_label = GTK_LABEL(gtk_label_new(""));
    gtk_widget_add_css_class(GTK_WIDGET(app->translate_label), "fillbar-label");
    app->translate_restore_button = gtk_button_new_with_label("Show Original");
    gtk_widget_add_css_class(app->translate_restore_button, "fillbar-choice");
    gtk_widget_set_focusable(app->translate_restore_button, TRUE);
    g_signal_connect(app->translate_restore_button, "clicked", G_CALLBACK(on_translate_restore_clicked),
                     app);
    GtkWidget *translate_close = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(translate_close, "fillbar-close");
    gtk_widget_set_tooltip_text(translate_close, "Dismiss");
    widget_set_accessible_label(translate_close, "Dismiss translation bar");
    gtk_widget_set_focusable(translate_close, TRUE);
    g_signal_connect(translate_close, "clicked", G_CALLBACK(on_translate_close_clicked), app);
    gtk_box_append(GTK_BOX(tbar), GTK_WIDGET(app->translate_label));
    gtk_box_append(GTK_BOX(tbar), app->translate_restore_button);
    gtk_box_append(GTK_BOX(tbar), translate_close);
    app->translate_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->translate_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->translate_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->translate_revealer, GTK_ALIGN_START);
    gtk_widget_set_margin_top(app->translate_revealer, 10);
    gtk_revealer_set_child(GTK_REVEALER(app->translate_revealer), tbar);
    watch_revealer(app->translate_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->translate_revealer);

    // AI side panel: title, status, answer and question field. Hidden until
    // Summarize Page / Ask About This Page / Draft from Page is used.
    GtkWidget *aipanel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(aipanel, "panel");
    gtk_widget_add_css_class(aipanel, "ai-panel");
    gtk_widget_set_size_request(aipanel, 390, -1);
    gtk_widget_set_vexpand(aipanel, TRUE);
    GtkWidget *aiheader = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(aiheader, "panel-header");
    app->ai_panel_title = gtk_label_new("Ask about this page");
    gtk_widget_add_css_class(app->ai_panel_title, "panel-title");
    gtk_label_set_xalign(GTK_LABEL(app->ai_panel_title), 0.0f);
    gtk_widget_set_hexpand(app->ai_panel_title, TRUE);
    GtkWidget *aiclose = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(aiclose, "panel-close");
    gtk_widget_set_focusable(aiclose, FALSE);
    g_signal_connect(aiclose, "clicked", G_CALLBACK(on_ai_panel_close_clicked), app);
    gtk_box_append(GTK_BOX(aiheader), app->ai_panel_title);
    gtk_box_append(GTK_BOX(aiheader), aiclose);
    gtk_box_append(GTK_BOX(aipanel), aiheader);

    app->ai_panel_status = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_xalign(app->ai_panel_status, 0.0f);
    gtk_label_set_wrap(GTK_LABEL(app->ai_panel_status), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(app->ai_panel_status), PANGO_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(GTK_WIDGET(app->ai_panel_status), "ai-status");
    gtk_box_append(GTK_BOX(aipanel), GTK_WIDGET(app->ai_panel_status));

    app->ai_answer_label = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_xalign(app->ai_answer_label, 0.0f);
    gtk_label_set_yalign(app->ai_answer_label, 0.0f);
    gtk_label_set_wrap(GTK_LABEL(app->ai_answer_label), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(app->ai_answer_label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(app->ai_answer_label), TRUE);
    gtk_widget_add_css_class(GTK_WIDGET(app->ai_answer_label), "ai-answer");
    GtkWidget *ais = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(ais), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(ais, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ais), GTK_WIDGET(app->ai_answer_label));
    gtk_box_append(GTK_BOX(aipanel), ais);

    app->ai_input_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(app->ai_input_row, "ai-input");
    app->ai_question_entry = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(app->ai_question_entry, "Ask about this page\xe2\x80\xa6");
    g_signal_connect(app->ai_question_entry, "activate", G_CALLBACK(on_ai_question_activate), app);
    app->ai_send_button = gtk_button_new_with_label("Send");
    gtk_widget_add_css_class(app->ai_send_button, "ai-send");
    gtk_widget_set_focusable(app->ai_send_button, FALSE);
    g_signal_connect(app->ai_send_button, "clicked", G_CALLBACK(on_ai_send_clicked), app);
    app->ai_stop_button = gtk_button_new_with_label("Stop");
    gtk_widget_add_css_class(app->ai_stop_button, "ai-stop");
    gtk_widget_set_focusable(app->ai_stop_button, FALSE);
    gtk_widget_set_visible(app->ai_stop_button, FALSE);
    g_signal_connect(app->ai_stop_button, "clicked", G_CALLBACK(on_ai_stop_clicked), app);
    gtk_box_append(GTK_BOX(app->ai_input_row), GTK_WIDGET(app->ai_question_entry));
    gtk_box_append(GTK_BOX(app->ai_input_row), app->ai_send_button);
    gtk_box_append(GTK_BOX(app->ai_input_row), app->ai_stop_button);
    gtk_box_append(GTK_BOX(aipanel), app->ai_input_row);

    app->ai_panel_revealer = gtk_revealer_new();
    gtk_widget_set_halign(app->ai_panel_revealer, GTK_ALIGN_END);
    gtk_widget_set_valign(app->ai_panel_revealer, GTK_ALIGN_FILL);
    gtk_revealer_set_transition_type(GTK_REVEALER(app->ai_panel_revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
    gtk_revealer_set_child(GTK_REVEALER(app->ai_panel_revealer), aipanel);
    watch_revealer(app->ai_panel_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->ai_panel_revealer);

    // Update-available bar: unobtrusive, bottom centre over the page.
    GtkWidget *ubar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(ubar, "fillbar");
    gtk_widget_add_css_class(ubar, "updatebar");
    gtk_widget_set_halign(ubar, GTK_ALIGN_CENTER);
    app->update_label = GTK_LABEL(gtk_label_new(""));
    gtk_widget_add_css_class(GTK_WIDGET(app->update_label), "fillbar-label");
    app->update_release_button = gtk_button_new_with_label("Release Notes");
    gtk_widget_add_css_class(app->update_release_button, "fillbar-choice");
    gtk_widget_set_focusable(app->update_release_button, FALSE);
    g_signal_connect(app->update_release_button, "clicked", G_CALLBACK(on_update_release_clicked), app);
    app->update_download_button = gtk_button_new_with_label("Download Tarball");
    gtk_widget_add_css_class(app->update_download_button, "fillbar-choice");
    gtk_widget_set_focusable(app->update_download_button, FALSE);
    g_signal_connect(app->update_download_button, "clicked", G_CALLBACK(on_update_download_clicked), app);
    app->update_relaunch_button = gtk_button_new_with_label("Relaunch");
    gtk_widget_add_css_class(app->update_relaunch_button, "fillbar-choice");
    gtk_widget_set_focusable(app->update_relaunch_button, FALSE);
    g_signal_connect(app->update_relaunch_button, "clicked", G_CALLBACK(on_update_relaunch_clicked), app);
    GtkWidget *update_close = gtk_button_new_with_label("\xe2\x9c\x95");
    gtk_widget_add_css_class(update_close, "fillbar-close");
    gtk_widget_set_focusable(update_close, FALSE);
    g_signal_connect(update_close, "clicked", G_CALLBACK(on_update_banner_close_clicked), app);
    gtk_box_append(GTK_BOX(ubar), GTK_WIDGET(app->update_label));
    gtk_box_append(GTK_BOX(ubar), app->update_release_button);
    gtk_box_append(GTK_BOX(ubar), app->update_download_button);
    gtk_box_append(GTK_BOX(ubar), app->update_relaunch_button);
    gtk_box_append(GTK_BOX(ubar), update_close);
    app->update_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->update_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_halign(app->update_revealer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->update_revealer, GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(app->update_revealer, 14);
    gtk_revealer_set_child(GTK_REVEALER(app->update_revealer), ubar);
    watch_revealer(app->update_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->update_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(app->content_overlay), app->menu_button_float);

    gtk_box_append(GTK_BOX(app->root), mainbox);
    gtk_widget_set_vexpand(app->root, TRUE);
    gtk_box_append(GTK_BOX(app->window_shell), app->root);
    gtk_window_set_child(GTK_WINDOW(app->window), app->window_shell);

    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key_pressed), app);
    g_signal_connect(keys, "key-released", G_CALLBACK(on_key_released), app);
    gtk_widget_add_controller(app->window, keys);
    g_signal_connect(app->window, "notify::fullscreened", G_CALLBACK(on_fullscreen_changed), app);

    apply_theme(app);
    connect_download_signals(app);
    setup_adblock(app);
    recompile_custom_filters(app);
    apply_proxy(app);
    if (rt == NULL || !rt->scheme_registered) {
        webkit_web_context_register_uri_scheme(webkit_web_context_get_default(), "search", on_uri_scheme, NULL, NULL);
        if (rt != NULL) rt->scheme_registered = TRUE;
    }

    gboolean restored = FALSE;
    if (restore && app->settings->restore_session) restored = restore_session(app);
    if (!restored) {
        Space *space = add_space_ui(app, "Personal", FALSE);
        app->active_space = space;
        Tab *tab = app_open_tab_in(app, space, NULL, FALSE, NULL);
        activate_tab(app, tab);
    }
    app->add_space_button = gtk_button_new_with_label("+");
    gtk_widget_add_css_class(app->add_space_button, "space-chip");
    gtk_widget_set_tooltip_text(app->add_space_button, "New Space");
    widget_set_accessible_label(app->add_space_button, "New space");
    gtk_widget_set_focusable(app->add_space_button, TRUE);
    g_signal_connect(app->add_space_button, "clicked", G_CALLBACK(on_add_space_clicked), app);
    gtk_box_append(GTK_BOX(app->spaces_box), app->add_space_button);
    open_startup_urls(app);
    update_downloads_button(app);
    menu_apply_sidebar(app);
    render_bookmarks_bar(app);
    menu_register_actions(app);
    app->menu_ready = TRUE;
    menu_refresh(app);
    mpris_setup(app);
    app->sleep_source = g_timeout_add_seconds(5, on_sleep_tick, app);
    if (app->settings->check_for_updates) update_schedule_next(app, 2);
    gtk_window_present(GTK_WINDOW(app->window));
    if (app->settings->first_run && !app->settings->welcomed) open_welcome(app);
}

static int desktop_cli_main(int argc, char **argv) {
    gboolean install = FALSE, set_default = FALSE, status = FALSE, print_entry = FALSE;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--install-desktop") == 0) install = TRUE;
        else if (strcmp(argv[i], "--set-default-browser") == 0) set_default = TRUE;
        else if (strcmp(argv[i], "--desktop-status") == 0) status = TRUE;
        else if (strcmp(argv[i], "--print-desktop") == 0) print_entry = TRUE;
    }
    if (!install && !set_default && !status && !print_entry) return -1;
    char *launcher = desktop_launcher_path(argv[0]);
    int rc = 0;
    if (print_entry) {
        char *content = desktop_entry_content(launcher);
        fputs(content, stdout);
        g_free(content);
    }
    if (status && !install && !set_default) {
        char *text = desktop_status_text();
        printf("%s\n", text);
        g_free(text);
    }
    if (install || set_default) {
        char *path = NULL;
        GError *error = NULL;
        if (!desktop_install_entry(launcher, &path, &error)) {
            fprintf(stderr, "search: could not install desktop entry: %s\n",
                    error ? error->message : "unknown error");
            rc = 1;
        } else {
            printf("Installed %s\n", path);
            if (set_default) {
                g_clear_error(&error);
                if (!desktop_register_default(&error)) {
                    fprintf(stderr, "search: %s\n", error ? error->message : "registration failed");
                    rc = 1;
                } else {
                    printf("Registered Search for x-scheme-handler/http, x-scheme-handler/https "
                           "and text/html and set it as default-web-browser.\n");
                }
            }
            g_free(path);
        }
        g_clear_error(&error);
        if (status || set_default) {
            char *text = desktop_status_text();
            printf("%s\n", text);
            g_free(text);
        }
    }
    fflush(stdout);
    g_free(launcher);
    return rc;
}

int main(int argc, char **argv) {
    int desktop_status = desktop_cli_main(argc, argv);
    if (desktop_status >= 0) return desktop_status;
    i18n_init_from_environment();
    // Picture-in-Picture reads the playing video's frames through a canvas
    // in the page. WebKitGTK's GL video sink keeps frames in a hardware
    // overlay on some setups (Xvfb, software GL, some drivers), where neither
    // a canvas nor a snapshot can see them; the CPU sink always can. Users
    // who prefer the GL sink can set SEARCH_GL_VIDEO_SINK=1.
    if (g_getenv("SEARCH_GL_VIDEO_SINK") == NULL &&
        g_getenv("WEBKIT_GST_DISABLE_GL_SINK") == NULL)
        g_setenv("WEBKIT_GST_DISABLE_GL_SINK", "1", FALSE);
    // Addresses on the command line open as tabs: search heise.de, or a link
    // handed over by another program. GApplication forwards them to the
    // primary instance (single instance via the desktop id below).
    GtkApplication *gapp =
        gtk_application_new(DESKTOP_APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE | G_APPLICATION_SEND_ENVIRONMENT);
    g_signal_connect(gapp, "command-line", G_CALLBACK(on_command_line), NULL);
    g_signal_connect(gapp, "activate", G_CALLBACK(on_activate), NULL);
    int status = g_application_run(G_APPLICATION(gapp), argc, argv);
    g_object_unref(gapp);
    return status;
}
