// Per-site settings ("site card"): permission decisions and the tracker/ad
// blocking override for a host, saved in ~/.config/search-linux/sites.ini.
// The module is plain GLib so the rules and the file format are unit tested
// headless.
#ifndef SEARCH_SITES_H
#define SEARCH_SITES_H

#include <glib.h>

typedef enum {
    SITE_PERMISSION_MEDIA = 0,     // camera and microphone
    SITE_PERMISSION_NOTIFICATION,  // desktop notifications
    SITE_PERMISSION_COUNT
} SitePermission;

typedef enum {
    SITE_DECISION_ASK = 0, // ask every time
    SITE_DECISION_ALLOW,
    SITE_DECISION_DENY,
} SiteDecision;

typedef struct {
    char *host;
    SiteDecision permissions[SITE_PERMISSION_COUNT];
    gboolean adblock;      // only meaningful when has_adblock is TRUE
    gboolean has_adblock;  // an explicit per-site override is stored
    gboolean darken;       // only meaningful when has_darken is TRUE
    gboolean has_darken;   // an explicit dark-mode override is stored
    gboolean reach_local;  // https site may reach http servers on this computer
    gboolean has_reach_local; // stored (it is off for every site by default)
} SiteEntry;

typedef struct Sites Sites;

Sites *sites_open(const char *path);
void sites_free(Sites *sites);

const char *sites_permission_name(SitePermission permission);
gboolean sites_permission_from_name(const char *name, SitePermission *out);
const char *sites_decision_name(SiteDecision decision);
SiteDecision sites_decision_from_name(const char *name); // "allow"/"deny"/anything -> ask

// The stored decision for a host and permission; ASK when nothing was saved.
SiteDecision sites_permission(const Sites *sites, const char *host, SitePermission permission);
void sites_set_permission(Sites *sites, const char *host, SitePermission permission, SiteDecision decision);
void sites_reset_permissions(Sites *sites, const char *host);

// Effective tracker/ad blocking for a host. A stored per-site override wins
// over the global switch; without one the global setting is used.
gboolean sites_adblock(const Sites *sites, const char *host, gboolean global_on);
void sites_set_adblock(Sites *sites, const char *host, gboolean enabled);
void sites_reset_adblock(Sites *sites, const char *host);
gboolean sites_adblock_overridden(const Sites *sites, const char *host, gboolean *enabled);

// Effective dark-page filter for a host. A stored per-site override wins over
// the global setting; without one the global setting is used.
gboolean sites_darken(const Sites *sites, const char *host, gboolean global_on);
void sites_set_darken(Sites *sites, const char *host, gboolean enabled);
void sites_reset_darken(Sites *sites, const char *host);
gboolean sites_darken_overridden(const Sites *sites, const char *host, gboolean *enabled);

// "Reach Servers on This Computer": off for every site unless switched on
// for an https site in Developer Mode (the site card stores it in sites.ini).
gboolean sites_reach_local(const Sites *sites, const char *host);
void sites_set_reach_local(Sites *sites, const char *host, gboolean enabled);

// Clears every stored setting for the host (used by Settings › Site permissions).
void sites_reset_host(Sites *sites, const char *host);
gboolean sites_has_exceptions(const Sites *sites, const char *host);

// Every host with at least one stored exception, in the order first stored.
// Free with sites_entries_free().
GPtrArray *sites_entries(const Sites *sites);
void sites_entries_free(GPtrArray *entries);

#endif
