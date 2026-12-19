#include "internal.h"
#include "updater.h"

#include <string.h>

char *internal_html_escape(const char *text) {
    GString *out = g_string_new(NULL);
    for (const char *p = text ? text : ""; *p; p++) {
        switch (*p) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        case '\'': g_string_append(out, "&#39;"); break;
        default: g_string_append_c(out, *p);
        }
    }
    return g_string_free(out, FALSE);
}

static const char *page_title(const char *name) {
    if (strcmp(name, "history") == 0) return "History";
    if (strcmp(name, "bookmarks") == 0) return "Bookmarks";
    if (strcmp(name, "downloads") == 0) return "Downloads";
    if (strcmp(name, "about") == 0) return "About";
    return NULL;
}

char *internal_page(const char *name, const PageLink *links, guint count) {
    const char *title = page_title(name ? name : "");
    GString *html = g_string_new(NULL);
    g_string_append(html,
                    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                    "<meta name=\"color-scheme\" content=\"light dark\">"
                    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
    if (title == NULL) {
        g_string_append(html, "<title>Not found</title></head><body>"
                              "<div class=\"wrap\"><h1>Not found</h1>"
                              "<p>There is no such page.</p></div></body></html>");
        return g_string_free(html, FALSE);
    }
    char *title_esc = internal_html_escape(title);
    g_string_append_printf(html, "<title>%s</title>", title_esc);
    g_free(title_esc);
    g_string_append(html,
                    "<style>"
                    ":root { color-scheme: light dark; }"
                    "body { font: 14px/1.45 -apple-system, \"Segoe UI\", Cantarell, sans-serif; margin: 0; }"
                    "@media (prefers-color-scheme: light) { body { background: #ffffff; color: #171717; } a { color: #171717; } .url { color: #8c8c8c; } li { border-color: #e8e8e8; } }"
                    "@media (prefers-color-scheme: dark) { body { background: #1c1c1c; color: #ededed; } a { color: #ededed; } .url { color: #949494; } li { border-color: #333333; } }"
                    "h1 { font-size: 22px; font-weight: 600; margin: 0 0 16px; }"
                    ".version { font-size: 15px; font-weight: 600; margin: 0 0 12px; }"
                    ".wrap { max-width: 860px; margin: 0 auto; padding: 32px 24px 64px; }"
                    "ul { list-style: none; margin: 0; padding: 0; }"
                    "li { padding: 8px 0; border-bottom: 1px solid; }"
                    "a { text-decoration: none; display: block; }"
                    "a:hover { text-decoration: underline; }"
                    ".author { margin: 0 0 12px; }"
                    ".author a { display: inline; }"
                    ".title { font-size: 14px; }"
                    ".url { font-size: 12px; margin-top: 2px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }"
                    ".empty { opacity: .6; }"
                    "</style></head><body><div class=\"wrap\">");
    g_string_append_printf(html, "<h1>%s</h1>", title_esc = g_markup_escape_text(title, -1));
    g_free(title_esc);

    if (strcmp(name, "about") == 0) {
        g_string_append(html,
                        "<p>Search for Linux — a small, quiet browser on GTK 4 and WebKitGTK 6.0.</p>");
        g_string_append_printf(html,
                               "<p class=\"version\">Version %s</p>"
                               "<p><a href=\"%s\">Releases on GitHub</a></p>",
                               SEARCH_LINUX_VERSION, UPDATER_RELEASES_URL);
        g_string_append(html,
                        "<p class=\"author\"><strong>Andreas Jung</strong><br>"
                        "<a href=\"mailto:andreas@andreas-jung.com\">andreas@andreas-jung.com</a> · "
                        "<a href=\"https://www.andreas-jung.com\">www.andreas-jung.com</a></p>"
                        "<p class=\"url\">The Search Linux version has been accomplished with human "
                        "assistance by AI.</p>");
        g_string_append(html,
                        "<p class=\"url\">Updates are checked from GitHub Releases (stable or beta "
                        "channel, optional target version) and only downloaded or installed when you "
                        "ask; nothing is installed silently. The tarball is verified against its "
                        "Ed25519-signed SHA-256 checksum with the built-in release key; Install Update "
                        "unpacks the verified tarball into ~/.local/share/search-linux/installed.</p>"
                        "<p class=\"url\">Tabs on the left, spaces and groups, split view, reader, "
                        "ad blocking, saved passwords in the system keyring. Passkeys (WebAuthn) "
                        "are not available on Linux: WebKitGTK 2.54.5 (stable) is built without "
                        "WebAuthn (ENABLE_WEB_AUTHN is off for the GTK port) and the 2.55 "
                        "development series has no public GTK/GLib WebAuthn API yet and "
                        "rejects every passkey request. Sites cannot create or use passkeys "
                        "here — sign in with your password, a clipboard one-time code "
                        "or a local TOTP code. "
                        "Passkeys from iCloud Keychain and one-time codes from Messages are "
                        "macOS-only.</p>"
                        "<p class=\"url\">Settings › Security shows the vault status: history, session "
                        "and closed tabs can be sealed at rest with AES-256-GCM (key in the desktop "
                        "keyring or a 0600 key file); config and data files are kept at 0600.</p>"
                        "<p class=\"url\">macOS-only services are not available on Linux: iCloud sync "
                        "(folder sync is out of scope; use bookmark/space/settings export and import), "
                        "Handoff, Messages verification codes, Apple Passwords/Keychain shared groups, "
                        "the App Store and the Mac auto-updater. Default browser registration uses the "
                        "freedesktop .desktop entry with xdg-mime and xdg-settings "
                        "(Settings › Integration).</p>");
    } else if (count == 0) {
        g_string_append(html, "<p class=\"empty\">Nothing here yet.</p>");
    } else {
        g_string_append(html, "<ul>");
        for (guint i = 0; i < count; i++) {
            const char *link_title = links[i].title && links[i].title[0] ? links[i].title : links[i].url;
            char *t = internal_html_escape(link_title ? link_title : "");
            char *u = internal_html_escape(links[i].url ? links[i].url : "");
            if (links[i].url && (g_str_has_prefix(links[i].url, "http://") ||
                                 g_str_has_prefix(links[i].url, "https://"))) {
                g_string_append_printf(html,
                                       "<li><a href=\"%s\"><div class=\"title\">%s</div>"
                                       "<div class=\"url\">%s</div></a></li>",
                                       u, t, u);
            } else {
                g_string_append_printf(html,
                                       "<li><div class=\"title\">%s</div><div class=\"url\">%s</div></li>", t,
                                       u);
            }
            g_free(t);
            g_free(u);
        }
        g_string_append(html, "</ul>");
    }
    g_string_append(html, "</div></body></html>");
    return g_string_free(html, FALSE);
}
