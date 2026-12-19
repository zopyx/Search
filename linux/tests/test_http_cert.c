#include "http_cert.h"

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

int main(void) {
    // ── site keys ───────────────────────────────────────────────────────────
    char *site = http_cert_site_key("Example.COM", 443);
    EXPECT(site != NULL && strcmp(site, "https://example.com") == 0,
           "default port omitted and host lowercased");
    g_free(site);
    site = http_cert_site_key("example.com", 8443);
    EXPECT(site != NULL && strcmp(site, "https://example.com:8443") == 0,
           "non-default port kept");
    g_free(site);
    site = http_cert_site_key("example.com", 0);
    EXPECT(site != NULL && strcmp(site, "https://example.com") == 0,
           "port 0 uses https default");
    g_free(site);
    site = http_cert_site_key("::1", 443);
    EXPECT(site != NULL && strcmp(site, "https://[::1]") == 0, "IPv6 host bracketed");
    g_free(site);
    site = http_cert_site_key("[::1]", 9443);
    EXPECT(site != NULL && strcmp(site, "https://[::1]:9443") == 0,
           "already bracketed IPv6 host kept");
    g_free(site);
    EXPECT(http_cert_site_key(NULL, 443) == NULL, "null host refused");
    EXPECT(http_cert_site_key("", 443) == NULL, "empty host refused");
    EXPECT(http_cert_site_key(" example.com ", 443) != NULL, "host with spaces trimmed");
    EXPECT(http_cert_site_key("example.com/path", 443) == NULL, "host with path refused");
    EXPECT(http_cert_site_key("user@example.com", 443) == NULL, "host with userinfo refused");
    EXPECT(http_cert_site_key("exam\nple.com", 443) == NULL, "control character host refused");

    // ── labels and entry validation ─────────────────────────────────────────
    char *label = http_cert_default_label("/home/alice/keys/client.pem");
    EXPECT(label != NULL && strcmp(label, "client.pem") == 0, "label is the file name");
    g_free(label);
    label = http_cert_default_label("/home/alice/keys/");
    EXPECT(label != NULL && strcmp(label, "Client certificate") == 0,
           "directory path falls back to default label");
    g_free(label);
    label = http_cert_default_label(NULL);
    EXPECT(label != NULL && strcmp(label, "Client certificate") == 0, "null path label");
    g_free(label);

    HttpCertEntry *entry = http_cert_entry_new("https://example.com", "/keys/client.pem", NULL);
    EXPECT(entry != NULL && strcmp(entry->label, "client.pem") == 0,
           "entry derives its label");
    http_cert_entry_free(entry);
    entry = http_cert_entry_new("https://example.com", "/keys/client.pem", "  Work cert  ");
    EXPECT(entry != NULL && strcmp(entry->label, "Work cert") == 0, "label trimmed");
    http_cert_entry_free(entry);
    entry = http_cert_entry_new("https://example.com", "/keys/client.pem", "   ");
    EXPECT(entry != NULL && strcmp(entry->label, "client.pem") == 0,
           "blank label falls back to file name");
    http_cert_entry_free(entry);
    EXPECT(http_cert_entry_new("", "/keys/client.pem", NULL) == NULL, "empty site refused");
    EXPECT(http_cert_entry_new("https://example.com", "", NULL) == NULL, "empty path refused");
    EXPECT(http_cert_entry_new("https://example.com", NULL, NULL) == NULL, "null path refused");
    EXPECT(http_cert_entry_new("https://example.com", "/keys/a\nb.pem", NULL) == NULL,
           "path newline refused");
    EXPECT(http_cert_entry_new("https://example.com", "/keys/a\rb.pem", NULL) == NULL,
           "path carriage return refused");
    EXPECT(http_cert_entry_new("https://exa\nmple.com", "/keys/client.pem", NULL) == NULL,
           "control site refused");
    entry = http_cert_entry_new("https://example.com", "/keys/client.pem", "bad\nlabel");
    EXPECT(entry != NULL && strcmp(entry->label, "client.pem") == 0,
           "label with newline falls back");
    http_cert_entry_free(entry);

    // ── keyring payload encoding and error cases ────────────────────────────
    char *payload = http_cert_payload_encode("/keys/client.pem", "Work cert");
    EXPECT(payload != NULL && strchr(payload, '\n') == NULL, "payload is single-line base64");
    char *path = NULL;
    char *dec_label = NULL;
    EXPECT(http_cert_payload_decode(payload, &path, &dec_label), "payload decodes");
    EXPECT(path != NULL && strcmp(path, "/keys/client.pem") == 0, "payload path round-trip");
    EXPECT(dec_label != NULL && strcmp(dec_label, "Work cert") == 0,
           "payload label round-trip");
    g_free(path);
    g_free(dec_label);
    g_free(payload);

    payload = http_cert_payload_encode("/keys/client.pem", NULL);
    path = dec_label = NULL;
    EXPECT(http_cert_payload_decode(payload, &path, &dec_label), "payload without label decodes");
    EXPECT(path != NULL && strcmp(path, "/keys/client.pem") == 0, "default label payload path");
    EXPECT(dec_label != NULL && strcmp(dec_label, "client.pem") == 0,
           "default label payload uses file name");
    g_free(path);
    g_free(dec_label);
    g_free(payload);

    EXPECT(http_cert_payload_encode("", "label") == NULL, "encode empty path refused");
    EXPECT(http_cert_payload_encode("/a\nb", "label") == NULL, "encode newline path refused");
    EXPECT(http_cert_payload_encode(NULL, "label") == NULL, "encode null path refused");
    EXPECT(!http_cert_payload_decode(NULL, &path, &dec_label), "decode null refused");
    EXPECT(!http_cert_payload_decode("", &path, &dec_label), "decode empty refused");
    EXPECT(!http_cert_payload_decode("not base64!", &path, &dec_label),
           "decode malformed base64 refused");
    char *no_newline = g_base64_encode((const guchar *)"/keys/client.pem",
                                       strlen("/keys/client.pem"));
    EXPECT(!http_cert_payload_decode(no_newline, &path, &dec_label),
           "decode payload without separator refused");
    g_free(no_newline);
    char *empty_path = g_base64_encode((const guchar *)"\nlabel", strlen("\nlabel"));
    EXPECT(!http_cert_payload_decode(empty_path, &path, &dec_label),
           "decode payload with empty path refused");
    g_free(empty_path);
    char *cr_path = g_base64_encode((const guchar *)"/keys/a\rb\nlabel",
                                    strlen("/keys/a\rb\nlabel"));
    EXPECT(!http_cert_payload_decode(cr_path, &path, &dec_label),
           "decode payload with carriage return refused");
    g_free(cr_path);

    // ── remember / auto-answer policy ───────────────────────────────────────
    EXPECT(http_cert_can_remember(TRUE, FALSE), "normal tab can remember");
    EXPECT(!http_cert_can_remember(TRUE, TRUE), "private tab cannot remember");
    EXPECT(!http_cert_can_remember(FALSE, FALSE), "session refusing save cannot remember");
    EXPECT(http_cert_should_auto_answer(TRUE, FALSE, FALSE), "stored choice auto answers");
    EXPECT(!http_cert_should_auto_answer(TRUE, TRUE, FALSE), "retry asks again");
    EXPECT(!http_cert_should_auto_answer(TRUE, FALSE, TRUE),
           "private tab does not auto answer");
    EXPECT(!http_cert_should_auto_answer(FALSE, FALSE, FALSE), "no stored choice asks");

    // ── in-memory vault: save, lookup, overwrite, list, forget ──────────────
    HttpCertVault *vault = http_cert_vault_new_memory();
    EXPECT(vault != NULL, "memory vault created");
    EXPECT(!http_cert_vault_lookup(vault, "https://a.example", &path, &dec_label),
           "absent lookup fails");
    EXPECT(path == NULL && dec_label == NULL, "absent lookup clears outputs");
    EXPECT(http_cert_submit(vault, "https://a.example", "/keys/a.pem", "Alpha", TRUE, TRUE),
           "remember saves a certificate choice");
    EXPECT(http_cert_vault_lookup(vault, "https://a.example", &path, &dec_label),
           "saved choice found");
    EXPECT(path != NULL && strcmp(path, "/keys/a.pem") == 0, "saved path round-trip");
    EXPECT(dec_label != NULL && strcmp(dec_label, "Alpha") == 0, "saved label round-trip");
    g_free(path);
    g_free(dec_label);

    EXPECT(http_cert_submit(vault, "https://b.example", "/keys/b.p12", NULL, TRUE, TRUE),
           "second choice saved");
    EXPECT(http_cert_submit(vault, "https://a.example", "/keys/a2.pem", "Alpha 2", TRUE, TRUE),
           "overwrite saves");
    EXPECT(http_cert_vault_lookup(vault, "https://a.example", &path, &dec_label),
           "overwritten choice found");
    EXPECT(path != NULL && strcmp(path, "/keys/a2.pem") == 0 &&
               dec_label != NULL && strcmp(dec_label, "Alpha 2") == 0,
           "overwritten values");
    g_free(path);
    g_free(dec_label);

    GPtrArray *list = http_cert_vault_list(vault);
    EXPECT(list != NULL && list->len == 2, "list enumerates saved choices");
    if (list != NULL && list->len == 2) {
        HttpCertEntry *first = g_ptr_array_index(list, 0);
        HttpCertEntry *second = g_ptr_array_index(list, 1);
        EXPECT(strcmp(first->site, "https://a.example") == 0 &&
                   strcmp(first->path, "/keys/a2.pem") == 0,
               "list sorted by site (first)");
        EXPECT(strcmp(second->site, "https://b.example") == 0 &&
                   strcmp(second->label, "b.p12") == 0,
               "list sorted by site (second)");
    }
    g_ptr_array_unref(list);

    // Unchecked Remember forgets the saved choice for that site.
    EXPECT(http_cert_submit(vault, "https://a.example", "/keys/a.pem", "Alpha", FALSE, TRUE),
           "unchecked remember forgets");
    EXPECT(!http_cert_vault_lookup(vault, "https://a.example", &path, &dec_label),
           "forgotten choice gone");
    EXPECT(http_cert_vault_lookup(vault, "https://b.example", &path, &dec_label),
           "other site's choice remains");
    g_free(path);
    g_free(dec_label);
    list = http_cert_vault_list(vault);
    EXPECT(list != NULL && list->len == 1, "forget removes only one choice");
    if (list != NULL) g_ptr_array_unref(list);

    // Private tabs never store or clear.
    EXPECT(!http_cert_submit(vault, "https://private.example", "/keys/p.pem", "P", TRUE, FALSE),
           "private save refused");
    EXPECT(!http_cert_submit(vault, "https://b.example", "/keys/b.p12", NULL, FALSE, FALSE),
           "private forget refused");
    EXPECT(http_cert_vault_lookup(vault, "https://b.example", &path, &dec_label),
           "public choice untouched by private tab");
    EXPECT(path != NULL && strcmp(path, "/keys/b.p12") == 0, "public path untouched");
    g_free(path);
    g_free(dec_label);

    // Validation and error cases on the vault API.
    EXPECT(!http_cert_submit(vault, "https://c.example", "", "C", TRUE, TRUE),
           "empty path not saved");
    EXPECT(!http_cert_submit(vault, "https://c.example", "/keys/c.pem", "C", TRUE, FALSE),
           "cannot persist refused");
    EXPECT(!http_cert_vault_save(vault, NULL), "null entry save refused");
    EXPECT(!http_cert_vault_lookup(vault, "", &path, &dec_label), "empty site lookup refused");
    EXPECT(!http_cert_vault_lookup(NULL, "https://b.example", &path, &dec_label),
           "null vault lookup refused");
    EXPECT(!http_cert_vault_forget(vault, ""), "empty site forget refused");
    EXPECT(http_cert_vault_forget(vault, "https://never.example"),
           "forget absent choice succeeds harmlessly");
    EXPECT(http_cert_vault_forget(vault, "https://b.example"), "forget existing choice");
    list = http_cert_vault_list(vault);
    EXPECT(list != NULL && list->len == 0, "all choices forgotten");
    if (list != NULL) g_ptr_array_unref(list);
    http_cert_vault_free(vault);

    // ── keyring degradation (no Secret Service in headless tests) ───────────
    HttpCertVault *keyring = http_cert_vault_new_libsecret("http-cert-unit-test-profile");
    EXPECT(keyring != NULL, "keyring vault can be created without a running service");
    list = http_cert_vault_list(keyring);
    EXPECT(list != NULL && list->len == 0, "listing degrades to empty without a keyring");
    if (list != NULL) g_ptr_array_unref(list);
    EXPECT(!http_cert_vault_lookup(keyring, "https://keyring.example", &path, &dec_label),
           "lookup degrades to not-found without a keyring");
    http_cert_vault_free(keyring);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("http_cert: all passed\n");
    return 0;
}
