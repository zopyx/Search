#include "http_auth.h"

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
    // ── origins and defaults ────────────────────────────────────────────────
    HttpAuthSpace *http = http_auth_space_new("http", "Example.COM", 8080, "Search Test", FALSE);
    char *origin = http_auth_origin(http);
    EXPECT(strcmp(origin, "http://example.com:8080") == 0, "origin keeps non-default port");
    g_free(origin);
    HttpAuthSpace *dns = http_auth_space_new("http", "example.com", 80, "", FALSE);
    origin = http_auth_origin(dns);
    EXPECT(strcmp(origin, "http://example.com") == 0, "origin omits http default port");
    g_free(origin);
    HttpAuthSpace *tls = http_auth_space_new("HTTPS", "example.com", 443, NULL, FALSE);
    origin = http_auth_origin(tls);
    EXPECT(strcmp(origin, "https://example.com") == 0, "origin omits https default port");
    g_free(origin);
    HttpAuthSpace *zero = http_auth_space_new("https", "example.com", 0, NULL, FALSE);
    origin = http_auth_origin(zero);
    EXPECT(strcmp(origin, "https://example.com") == 0, "port 0 uses scheme default");
    g_free(origin);
    HttpAuthSpace *proxy = http_auth_space_new("http", "127.0.0.1", 3128, "Corp Proxy", TRUE);
    origin = http_auth_origin(proxy);
    EXPECT(strcmp(origin, "proxy://127.0.0.1:3128") == 0, "proxy origin separate namespace");
    g_free(origin);

    // ── prompt wording ──────────────────────────────────────────────────────
    char *title = http_auth_title(http);
    EXPECT(strcmp(title, "Sign In") == 0, "server dialog title");
    g_free(title);
    title = http_auth_title(proxy);
    EXPECT(strcmp(title, "Proxy Sign-In") == 0, "proxy dialog title");
    g_free(title);
    char *message = http_auth_message(http);
    EXPECT(strstr(message, "example.com:8080") != NULL &&
               strstr(message, "asks you to sign in") != NULL,
           "server message names host and port");
    g_free(message);
    message = http_auth_message(dns);
    EXPECT(strstr(message, "example.com asks you to sign in") != NULL,
           "default port message omits port");
    g_free(message);
    message = http_auth_message(proxy);
    EXPECT(strstr(message, "proxy at 127.0.0.1:3128") != NULL, "proxy message names proxy");
    g_free(message);
    char *realm = http_auth_realm_message(http);
    EXPECT(realm != NULL && strstr(realm, "Search Test") != NULL, "realm message includes realm");
    g_free(realm);
    realm = http_auth_realm_message(dns);
    EXPECT(realm == NULL, "empty realm has no message");
    EXPECT(strstr(http_auth_retry_message(), "wasn't accepted") != NULL, "retry wording");

    // ── decisions ───────────────────────────────────────────────────────────
    EXPECT(http_auth_can_remember(http, TRUE, FALSE), "normal tab can remember");
    EXPECT(!http_auth_can_remember(http, TRUE, TRUE), "private tab cannot remember");
    EXPECT(!http_auth_can_remember(http, FALSE, FALSE), "session refusing save cannot remember");
    EXPECT(http_auth_can_remember(proxy, TRUE, FALSE), "proxy can remember");
    EXPECT(http_auth_should_auto_answer(TRUE, FALSE, FALSE), "stored sign-in auto answers");
    EXPECT(!http_auth_should_auto_answer(TRUE, TRUE, FALSE), "retry asks again");
    EXPECT(!http_auth_should_auto_answer(TRUE, FALSE, TRUE), "private tab does not auto answer");
    EXPECT(!http_auth_should_auto_answer(FALSE, FALSE, FALSE), "no stored sign-in asks");

    // ── keyring storage policy (in-memory backend) ──────────────────────────
    HttpAuthVault *vault = http_auth_vault_new_memory();
    EXPECT(vault != NULL, "memory vault created");
    char *key = http_auth_key(http);
    EXPECT(strstr(key, "http://example.com:8080\nSearch Test") != NULL, "prompt key");
    g_free(key);

    EXPECT(http_auth_submit(vault, http, "alice", "s3cret", TRUE, TRUE), "remember saves");
    char *user = NULL;
    char *pass = NULL;
    EXPECT(http_auth_vault_lookup(vault, http, &user, &pass), "saved sign-in found");
    EXPECT(user != NULL && strcmp(user, "alice") == 0, "saved username round-trip");
    EXPECT(pass != NULL && strcmp(pass, "s3cret") == 0, "saved password round-trip");
    g_free(user);
    g_free(pass);

    // Same password is visible for a different realm or the proxy namespace?
    HttpAuthSpace *other_realm = http_auth_space_new("http", "example.com", 8080, "Other", FALSE);
    EXPECT(!http_auth_vault_lookup(vault, other_realm, &user, &pass), "realm separates credentials");
    EXPECT(strstr(http_auth_key(other_realm), "Other") != NULL, "other realm key differs");
    HttpAuthSpace *same_host_proxy = http_auth_space_new("http", "example.com", 8080, "Search Test", TRUE);
    EXPECT(!http_auth_vault_lookup(vault, same_host_proxy, &user, &pass),
           "proxy namespace separates credentials");

    // Overwrite with another user.
    EXPECT(http_auth_submit(vault, http, "alice2", "newpass", TRUE, TRUE), "remember overwrites");
    EXPECT(http_auth_vault_lookup(vault, http, &user, &pass), "overwritten sign-in found");
    EXPECT(strcmp(user, "alice2") == 0 && strcmp(pass, "newpass") == 0, "overwritten values");
    g_free(user);
    g_free(pass);

    // Unchecked Remember forgets the saved one.
    EXPECT(http_auth_submit(vault, http, "alice2", "", FALSE, TRUE), "unchecked remember forgets");
    EXPECT(!http_auth_vault_lookup(vault, http, &user, &pass), "forgotten sign-in gone");

    // Private tabs never store and never clear a public saved sign-in.
    EXPECT(http_auth_submit(vault, http, "alice", "s3cret", TRUE, TRUE), "save for private check");
    EXPECT(!http_auth_submit(vault, http, "private", "nope", TRUE, FALSE), "private save refused");
    EXPECT(!http_auth_submit(vault, http, "private", "nope", FALSE, FALSE), "private forget refused");
    EXPECT(http_auth_vault_lookup(vault, http, &user, &pass), "public sign-in untouched by private");
    EXPECT(strcmp(user, "alice") == 0 && strcmp(pass, "s3cret") == 0, "public values untouched");
    g_free(user);
    g_free(pass);

    // Proxy credentials round-trip independently.
    EXPECT(http_auth_submit(vault, proxy, "bob", "proxysecret", TRUE, TRUE), "proxy save");
    EXPECT(http_auth_vault_lookup(vault, proxy, &user, &pass), "proxy lookup");
    EXPECT(strcmp(user, "bob") == 0 && strcmp(pass, "proxysecret") == 0, "proxy values");
    g_free(user);
    g_free(pass);
    EXPECT(http_auth_vault_lookup(vault, http, &user, &pass), "http still after proxy");
    g_free(user);
    g_free(pass);

    // Empty passwords are not remembered.
    EXPECT(!http_auth_submit(vault, other_realm, "empty", "", TRUE, TRUE), "empty password not saved");
    EXPECT(!http_auth_vault_lookup(vault, other_realm, &user, &pass), "empty password absent");

    // Forgetting an absent entry succeeds harmlessly.
    HttpAuthSpace *never = http_auth_space_new("https", "never.example", 443, "R", FALSE);
    EXPECT(http_auth_vault_forget(vault, never), "forget absent sign-in succeeds");
    EXPECT(!http_auth_vault_lookup(vault, never, &user, &pass), "absent sign-in remains gone");

    http_auth_vault_free(vault);
    http_auth_space_free(http);
    http_auth_space_free(dns);
    http_auth_space_free(tls);
    http_auth_space_free(zero);
    http_auth_space_free(proxy);
    http_auth_space_free(other_realm);
    http_auth_space_free(same_host_proxy);
    http_auth_space_free(never);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("http_auth: all passed\n");
    return 0;
}
