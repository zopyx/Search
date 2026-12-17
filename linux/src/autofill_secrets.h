// Saved addresses and payment cards in the desktop keyring through libsecret
// (Secret Service), schema app.searchbrowser.SearchLinux.Autofill.
#ifndef SEARCH_AUTOFILL_SECRETS_H
#define SEARCH_AUTOFILL_SECRETS_H

#include <glib.h>

#include "autofill.h"

typedef struct AutofillSecrets AutofillSecrets;

AutofillSecrets *autofill_secrets_new(void);
void autofill_secrets_free(AutofillSecrets *secrets);

// Saves an address; a new id is generated when address->id is empty.
gboolean autofill_secrets_save_address(AutofillSecrets *secrets, AutofillAddress *address);
// Saves a card; a new id is generated when card->id is empty.
gboolean autofill_secrets_save_card(AutofillSecrets *secrets, AutofillCard *card);
// Free results with g_ptr_array_unref().
GPtrArray *autofill_secrets_list_addresses(AutofillSecrets *secrets);
GPtrArray *autofill_secrets_list_cards(AutofillSecrets *secrets);
gboolean autofill_secrets_remove(AutofillSecrets *secrets, const char *kind, const char *id);

#endif
