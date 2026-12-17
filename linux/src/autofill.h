// Saved addresses and payment cards for form autofill. Plain glib, no GTK or
// libsecret, so validation, masking and payload serialization run headless.
#ifndef SEARCH_AUTOFILL_H
#define SEARCH_AUTOFILL_H

#include <glib.h>

typedef struct {
    char *id; // keyring item id, empty until saved
    char *name;
    char *email;
    char *phone;
    char *street;
    char *city;
    char *zip;
    char *country;
} AutofillAddress;

typedef struct {
    char *id; // keyring item id, empty until saved
    char *brand;
    char *number; // digits only after validation
    char *expiry; // MM/YY after validation
    char *cardholder;
} AutofillCard;

AutofillAddress *autofill_address_new(void);
void autofill_address_free(gpointer data);
AutofillCard *autofill_card_new(void);
void autofill_card_free(gpointer data);

// Validates an address; requires name, street and city, checks email/phone
// shape when present. *error_out is a newly allocated message on failure.
gboolean autofill_address_validate(const AutofillAddress *address, char **error_out);

// Validates a card and normalizes number (digits), expiry (MM/YY) and brand
// (detected from the number when empty). Uses the Luhn check.
gboolean autofill_card_validate(AutofillCard *card, char **error_out);

char *autofill_card_digits(const char *number);
gboolean autofill_card_luhn(const char *number);
const char *autofill_card_brand_for_number(const char *number);
// "4242 4242 4242 4242" / "4242424242424242" -> "4242424242424242".
char *autofill_card_normalize_expiry(const char *expiry);
// "4242424242424242" -> "•••• 4242".
char *autofill_card_mask(const char *number);

// JSON objects for the page fill functions (keys match data/autofill.js).
char *autofill_address_to_json(const AutofillAddress *address);
char *autofill_card_to_json(const AutofillCard *card);

// Store payloads kept in the keyring secret (GKeyFile text). Round-trip safe
// for quotes, newlines and non-ASCII text.
char *autofill_address_to_store(const AutofillAddress *address);
AutofillAddress *autofill_address_from_store(const char *text);
char *autofill_card_to_store(const AutofillCard *card);
AutofillCard *autofill_card_from_store(const char *text);

#endif
