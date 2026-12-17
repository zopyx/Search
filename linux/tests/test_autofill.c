#include "autofill.h"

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

static void fill_address(AutofillAddress *a) {
    g_free(a->name); a->name = g_strdup("Alice Example");
    g_free(a->email); a->email = g_strdup("alice@example.com");
    g_free(a->phone); a->phone = g_strdup("+49 30 123456");
    g_free(a->street); a->street = g_strdup("Musterstrasse 12");
    g_free(a->city); a->city = g_strdup("Berlin");
    g_free(a->zip); a->zip = g_strdup("10115");
    g_free(a->country); a->country = g_strdup("Germany");
}

static void fill_card(AutofillCard *c) {
    g_free(c->cardholder); c->cardholder = g_strdup("Alice Example");
    g_free(c->brand); c->brand = g_strdup("");
    g_free(c->number); c->number = g_strdup("4242 4242 4242 4242");
    g_free(c->expiry); c->expiry = g_strdup("12/29");
}

int main(void) {
    // ── address validation ─────────────────────────────────────────────────
    AutofillAddress *a = autofill_address_new();
    char *err = NULL;
    EXPECT(!autofill_address_validate(a, &err), "empty address rejected");
    EXPECT(err != NULL && strstr(err, "Name") != NULL, "empty address names Name");
    g_clear_pointer(&err, g_free);

    fill_address(a);
    EXPECT(autofill_address_validate(a, &err), "full address valid");
    EXPECT(err == NULL, "valid address no error");
    g_free(a->name); a->name = g_strdup("   ");
    EXPECT(!autofill_address_validate(a, &err), "blank name rejected");
    EXPECT(err != NULL && strstr(err, "Name") != NULL, "blank name message");
    g_clear_pointer(&err, g_free);
    g_free(a->name); a->name = g_strdup("Alice Example");

    g_free(a->street); a->street = g_strdup("");
    EXPECT(!autofill_address_validate(a, &err), "missing street rejected");
    EXPECT(err != NULL && strstr(err, "Street") != NULL, "missing street message");
    g_clear_pointer(&err, g_free);
    g_free(a->street); a->street = g_strdup("Musterstrasse 12");

    g_free(a->city); a->city = g_strdup("");
    EXPECT(!autofill_address_validate(a, &err), "missing city rejected");
    EXPECT(err != NULL && strstr(err, "City") != NULL, "missing city message");
    g_clear_pointer(&err, g_free);
    g_free(a->city); a->city = g_strdup("Berlin");

    g_free(a->email); a->email = g_strdup("not-an-email");
    EXPECT(!autofill_address_validate(a, &err), "bad email rejected");
    EXPECT(err != NULL && strstr(err, "email") != NULL, "bad email message");
    g_clear_pointer(&err, g_free);
    g_free(a->email); a->email = g_strdup("");

    g_free(a->phone); a->phone = g_strdup("abc");
    EXPECT(!autofill_address_validate(a, &err), "bad phone rejected");
    EXPECT(err != NULL && strstr(err, "phone") != NULL, "bad phone message");
    g_clear_pointer(&err, g_free);
    g_free(a->phone); a->phone = g_strdup("");

    EXPECT(autofill_address_validate(a, &err), "optional email/phone empty ok");
    g_clear_pointer(&err, g_free);

    // ── card validation / Luhn / brand / masking ───────────────────────────
    EXPECT(autofill_card_luhn("4242424242424242"), "visa test number luhn");
    EXPECT(autofill_card_luhn("4111 1111 1111 1111"), "spaces ignored");
    EXPECT(!autofill_card_luhn("4242424242424241"), "bad luhn rejected");
    EXPECT(!autofill_card_luhn("1234"), "short number rejected");
    EXPECT(!autofill_card_luhn("42424242424242424242"), "too long rejected");
    EXPECT(!autofill_card_luhn(""), "empty number rejected");

    EXPECT(strcmp(autofill_card_brand_for_number("4242424242424242"), "Visa") == 0, "visa brand");
    EXPECT(strcmp(autofill_card_brand_for_number("5555555555554444"), "Mastercard") == 0, "mastercard brand");
    EXPECT(strcmp(autofill_card_brand_for_number("2221000000000009"), "Mastercard") == 0, "mastercard 2-series");
    EXPECT(strcmp(autofill_card_brand_for_number("378282246310005"), "American Express") == 0, "amex brand");
    EXPECT(strcmp(autofill_card_brand_for_number("6011111111111117"), "Discover") == 0, "discover brand");
    EXPECT(strcmp(autofill_card_brand_for_number("3528000000000007"), "JCB") == 0, "jcb brand");
    EXPECT(strcmp(autofill_card_brand_for_number("30569309025904"), "Diners Club") == 0, "diners brand");
    EXPECT(strcmp(autofill_card_brand_for_number("6212000000000000"), "UnionPay") == 0, "unionpay brand");
    EXPECT(strcmp(autofill_card_brand_for_number("9999000000000000"), "Card") == 0, "unknown brand");

    char *exp = autofill_card_normalize_expiry("12/29");
    EXPECT(exp != NULL && strcmp(exp, "12/29") == 0, "expiry MM/YY");
    g_free(exp);
    exp = autofill_card_normalize_expiry("1/29");
    EXPECT(exp != NULL && strcmp(exp, "01/29") == 0, "expiry M/YY padded");
    g_free(exp);
    exp = autofill_card_normalize_expiry("1229");
    EXPECT(exp != NULL && strcmp(exp, "12/29") == 0, "expiry MMYY");
    g_free(exp);
    exp = autofill_card_normalize_expiry("12/2029");
    EXPECT(exp != NULL && strcmp(exp, "12/29") == 0, "expiry MM/YYYY");
    g_free(exp);
    EXPECT(autofill_card_normalize_expiry("13/29") == NULL, "month 13 rejected");
    EXPECT(autofill_card_normalize_expiry("00/29") == NULL, "month 0 rejected");
    EXPECT(autofill_card_normalize_expiry("12/2") == NULL, "short year rejected");
    EXPECT(autofill_card_normalize_expiry("ab/cd") == NULL, "letters rejected");

    char *mask = autofill_card_mask("4242 4242 4242 4242");
    EXPECT(mask != NULL && strcmp(mask, "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2 4242") == 0,
           "card mask keeps last four");
    EXPECT(mask != NULL && strstr(mask, "4242 4242") == NULL, "card mask hides middle");
    g_free(mask);
    mask = autofill_card_mask("1234");
    EXPECT(mask != NULL && strcmp(mask, "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2") == 0,
           "short card fully masked");
    g_free(mask);

    AutofillCard *c = autofill_card_new();
    fill_card(c);
    EXPECT(autofill_card_validate(c, &err), "valid card accepted");
    EXPECT(err == NULL, "valid card no error");
    EXPECT(strcmp(c->number, "4242424242424242") == 0, "card number normalized to digits");
    EXPECT(strcmp(c->expiry, "12/29") == 0, "card expiry normalized");
    EXPECT(strcmp(c->brand, "Visa") == 0, "empty brand detected");

    g_free(c->cardholder); c->cardholder = g_strdup("");
    EXPECT(!autofill_card_validate(c, &err), "missing cardholder rejected");
    EXPECT(err != NULL && strstr(err, "Cardholder") != NULL, "cardholder message");
    g_clear_pointer(&err, g_free);
    g_free(c->cardholder); c->cardholder = g_strdup("Alice Example");

    g_free(c->number); c->number = g_strdup("4242424242424241");
    EXPECT(!autofill_card_validate(c, &err), "bad card number rejected");
    EXPECT(err != NULL && strstr(err, "card number") != NULL, "bad number message");
    g_clear_pointer(&err, g_free);
    g_free(c->number); c->number = g_strdup("4242424242424242");

    g_free(c->expiry); c->expiry = g_strdup("13/29");
    EXPECT(!autofill_card_validate(c, &err), "bad expiry rejected");
    EXPECT(err != NULL && strstr(err, "expiry") != NULL, "bad expiry message");
    g_clear_pointer(&err, g_free);
    g_free(c->expiry); c->expiry = g_strdup("12/29");

    // ── JSON payloads for the page fill functions ──────────────────────────
    char *json = autofill_address_to_json(a);
    EXPECT(json != NULL && strstr(json, "\"name\":\"Alice Example\"") != NULL, "address json name");
    EXPECT(json != NULL && strstr(json, "\"street\":\"Musterstrasse 12\"") != NULL, "address json street");
    EXPECT(json != NULL && strstr(json, "\"zip\":\"10115\"") != NULL, "address json zip");
    EXPECT(json != NULL && strstr(json, "\"country\":\"Germany\"") != NULL, "address json country");
    g_free(json);

    json = autofill_card_to_json(c);
    EXPECT(json != NULL && strstr(json, "\"number\":\"4242424242424242\"") != NULL, "card json number");
    EXPECT(json != NULL && strstr(json, "\"brand\":\"Visa\"") != NULL, "card json brand");
    EXPECT(json != NULL && strstr(json, "\"expiry\":\"12/29\"") != NULL, "card json expiry");
    EXPECT(json != NULL && strstr(json, "\"cardholder\":\"Alice Example\"") != NULL, "card json holder");
    g_free(json);

    // Quotes/backslashes/newlines must be JSON-escaped.
    g_free(a->name); a->name = g_strdup("Al \"Q\" \\ Back\nLine");
    json = autofill_address_to_json(a);
    EXPECT(json != NULL && strstr(json, "\"name\":\"Al \\\"Q\\\" \\\\ Back\\nLine\"") != NULL,
           "address json escapes control characters");
    g_free(json);
    g_free(a->name); a->name = g_strdup("Alice Example");

    // ── store payload round-trip (keyring secret) ──────────────────────────
    g_free(a->street); a->street = g_strdup("Strasse \"Süd\"\nLine 2");
    g_free(a->zip); a->zip = g_strdup("10115");
    char *store = autofill_address_to_store(a);
    EXPECT(store != NULL && strstr(store, "[autofill]") != NULL, "address store has group");
    AutofillAddress *a2 = autofill_address_from_store(store);
    g_free(store);
    EXPECT(a2 != NULL, "address store parses");
    if (a2 != NULL) {
        EXPECT(strcmp(a2->name, a->name) == 0, "address store name round-trip");
        EXPECT(strcmp(a2->email, a->email) == 0, "address store email round-trip");
        EXPECT(strcmp(a2->phone, a->phone) == 0, "address store phone round-trip");
        EXPECT(strcmp(a2->street, a->street) == 0, "address store special chars round-trip");
        EXPECT(strcmp(a2->city, a->city) == 0, "address store city round-trip");
        EXPECT(strcmp(a2->zip, a->zip) == 0, "address store zip round-trip");
        EXPECT(strcmp(a2->country, a->country) == 0, "address store country round-trip");
    }
    autofill_address_free(a2);

    store = autofill_card_to_store(c);
    EXPECT(store != NULL, "card store built");
    AutofillCard *c2 = autofill_card_from_store(store);
    g_free(store);
    EXPECT(c2 != NULL, "card store parses");
    if (c2 != NULL) {
        EXPECT(strcmp(c2->brand, c->brand) == 0, "card store brand round-trip");
        EXPECT(strcmp(c2->number, c->number) == 0, "card store number round-trip");
        EXPECT(strcmp(c2->expiry, c->expiry) == 0, "card store expiry round-trip");
        EXPECT(strcmp(c2->cardholder, c->cardholder) == 0, "card store holder round-trip");
    }
    autofill_card_free(c2);

    EXPECT(autofill_address_from_store("") == NULL, "empty store rejected");
    EXPECT(autofill_address_from_store("not a key file without group") == NULL, "bad store rejected");
    EXPECT(autofill_card_from_store(NULL) == NULL, "null store rejected");

    autofill_card_free(c);
    autofill_address_free(a);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("autofill: all passed\n");
    return 0;
}
