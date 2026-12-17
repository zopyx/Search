#include "autofill.h"

#include <string.h>

// ── lifecycle ───────────────────────────────────────────────────────────────

AutofillAddress *autofill_address_new(void) {
    AutofillAddress *a = g_new0(AutofillAddress, 1);
    a->id = g_strdup("");
    a->name = g_strdup("");
    a->email = g_strdup("");
    a->phone = g_strdup("");
    a->street = g_strdup("");
    a->city = g_strdup("");
    a->zip = g_strdup("");
    a->country = g_strdup("");
    return a;
}

void autofill_address_free(gpointer data) {
    AutofillAddress *a = data;
    if (a == NULL) return;
    g_free(a->id);
    g_free(a->name);
    g_free(a->email);
    g_free(a->phone);
    g_free(a->street);
    g_free(a->city);
    g_free(a->zip);
    g_free(a->country);
    g_free(a);
}

AutofillCard *autofill_card_new(void) {
    AutofillCard *c = g_new0(AutofillCard, 1);
    c->id = g_strdup("");
    c->brand = g_strdup("");
    c->number = g_strdup("");
    c->expiry = g_strdup("");
    c->cardholder = g_strdup("");
    return c;
}

void autofill_card_free(gpointer data) {
    AutofillCard *c = data;
    if (c == NULL) return;
    g_free(c->id);
    g_free(c->brand);
    g_free(c->number);
    g_free(c->expiry);
    g_free(c->cardholder);
    g_free(c);
}

// ── helpers ─────────────────────────────────────────────────────────────────

static gboolean has_text(const char *text) {
    if (text == NULL) return FALSE;
    for (const char *p = text; *p; p++) {
        if (!g_ascii_isspace(*p)) return TRUE;
    }
    return FALSE;
}

static void set_error(char **error_out, const char *message) {
    if (error_out != NULL) *error_out = g_strdup(message);
}

static gboolean valid_email(const char *text) {
    const char *at = strchr(text, '@');
    if (at == NULL || at == text) return FALSE;
    if (strchr(at + 1, '@') != NULL) return FALSE;
    if (strchr(at + 1, '.') == NULL) return FALSE;
    if (at[1] == '.' || strchr(at + 1, ' ') != NULL) return FALSE;
    return TRUE;
}

static gboolean valid_phone(const char *text) {
    guint digits = 0;
    for (const char *p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (g_ascii_isdigit(c)) {
            digits++;
        } else if (c != ' ' && c != '+' && c != '-' && c != '(' && c != ')' && c != '.' && c != '/') {
            return FALSE;
        }
    }
    return digits >= 5 && digits <= 20;
}

static char *json_quote(const char *text) {
    GString *out = g_string_new("\"");
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) {
        switch (*p) {
        case '\\': g_string_append(out, "\\\\"); break;
        case '"': g_string_append(out, "\\\""); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        default:
            if (*p < 0x20) {
                g_string_append_printf(out, "\\u%04x", (unsigned)*p);
            } else {
                g_string_append_c(out, (char)*p);
            }
        }
    }
    g_string_append_c(out, '"');
    return g_string_free(out, FALSE);
}

// ── addresses ───────────────────────────────────────────────────────────────

gboolean autofill_address_validate(const AutofillAddress *a, char **error_out) {
    if (error_out != NULL) *error_out = NULL;
    if (a == NULL) {
        set_error(error_out, "No address to save.");
        return FALSE;
    }
    if (!has_text(a->name)) {
        set_error(error_out, "Name is required.");
        return FALSE;
    }
    if (!has_text(a->street)) {
        set_error(error_out, "Street is required.");
        return FALSE;
    }
    if (!has_text(a->city)) {
        set_error(error_out, "City is required.");
        return FALSE;
    }
    if (has_text(a->email) && !valid_email(a->email)) {
        set_error(error_out, "Enter a valid email address.");
        return FALSE;
    }
    if (has_text(a->phone) && !valid_phone(a->phone)) {
        set_error(error_out, "Enter a valid phone number.");
        return FALSE;
    }
    return TRUE;
}

char *autofill_address_to_json(const AutofillAddress *a) {
    if (a == NULL) return g_strdup("{}");
    char *id = json_quote(a->id);
    char *name = json_quote(a->name);
    char *email = json_quote(a->email);
    char *phone = json_quote(a->phone);
    char *street = json_quote(a->street);
    char *city = json_quote(a->city);
    char *zip = json_quote(a->zip);
    char *country = json_quote(a->country);
    char *out = g_strdup_printf(
        "{\"id\":%s,\"name\":%s,\"email\":%s,\"phone\":%s,\"street\":%s,"
        "\"city\":%s,\"zip\":%s,\"country\":%s}",
        id, name, email, phone, street, city, zip, country);
    g_free(id);
    g_free(name);
    g_free(email);
    g_free(phone);
    g_free(street);
    g_free(city);
    g_free(zip);
    g_free(country);
    return out;
}

char *autofill_address_to_store(const AutofillAddress *a) {
    if (a == NULL) return NULL;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, "autofill", "id", a->id ? a->id : "");
    g_key_file_set_string(file, "autofill", "name", a->name ? a->name : "");
    g_key_file_set_string(file, "autofill", "email", a->email ? a->email : "");
    g_key_file_set_string(file, "autofill", "phone", a->phone ? a->phone : "");
    g_key_file_set_string(file, "autofill", "street", a->street ? a->street : "");
    g_key_file_set_string(file, "autofill", "city", a->city ? a->city : "");
    g_key_file_set_string(file, "autofill", "zip", a->zip ? a->zip : "");
    g_key_file_set_string(file, "autofill", "country", a->country ? a->country : "");
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    return data;
}

static char *keyfile_string(GKeyFile *file, const char *group, const char *key) {
    char *value = g_key_file_get_string(file, group, key, NULL);
    return value != NULL ? value : g_strdup("");
}

AutofillAddress *autofill_address_from_store(const char *text) {
    if (text == NULL || text[0] == '\0') return NULL;
    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (!g_key_file_load_from_data(file, text, -1, G_KEY_FILE_NONE, &error)) {
        if (error) g_error_free(error);
        g_key_file_free(file);
        return NULL;
    }
    if (!g_key_file_has_group(file, "autofill")) {
        g_key_file_free(file);
        return NULL;
    }
    AutofillAddress *a = autofill_address_new();
    g_free(a->id); a->id = keyfile_string(file, "autofill", "id");
    g_free(a->name); a->name = keyfile_string(file, "autofill", "name");
    g_free(a->email); a->email = keyfile_string(file, "autofill", "email");
    g_free(a->phone); a->phone = keyfile_string(file, "autofill", "phone");
    g_free(a->street); a->street = keyfile_string(file, "autofill", "street");
    g_free(a->city); a->city = keyfile_string(file, "autofill", "city");
    g_free(a->zip); a->zip = keyfile_string(file, "autofill", "zip");
    g_free(a->country); a->country = keyfile_string(file, "autofill", "country");
    g_key_file_free(file);
    return a;
}

// ── payment cards ───────────────────────────────────────────────────────────

char *autofill_card_digits(const char *number) {
    GString *out = g_string_new(NULL);
    for (const char *p = number ? number : ""; *p; p++) {
        if (g_ascii_isdigit(*p)) g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

gboolean autofill_card_luhn(const char *number) {
    char *digits = autofill_card_digits(number);
    gsize len = strlen(digits);
    if (len < 13 || len > 19) {
        g_free(digits);
        return FALSE;
    }
    int sum = 0;
    gboolean double_it = FALSE;
    for (gsize i = len; i > 0; i--) {
        int d = digits[i - 1] - '0';
        if (double_it) {
            d *= 2;
            if (d > 9) d -= 9;
        }
        sum += d;
        double_it = !double_it;
    }
    g_free(digits);
    return sum % 10 == 0;
}

static gboolean prefix_range(const char *digits, int prefix_len, int low, int high) {
    if ((int)strlen(digits) < prefix_len) return FALSE;
    char *part = g_strndup(digits, (gsize)prefix_len);
    int value = atoi(part);
    g_free(part);
    return value >= low && value <= high;
}

const char *autofill_card_brand_for_number(const char *number) {
    char *digits = autofill_card_digits(number);
    const char *brand = "Card";
    if (digits[0] == '4') {
        brand = "Visa";
    } else if (prefix_range(digits, 2, 34, 34) || prefix_range(digits, 2, 37, 37)) {
        brand = "American Express";
    } else if (prefix_range(digits, 2, 51, 55) || prefix_range(digits, 4, 2221, 2720)) {
        brand = "Mastercard";
    } else if (prefix_range(digits, 4, 6011, 6011) || prefix_range(digits, 2, 65, 65) ||
               prefix_range(digits, 3, 644, 649)) {
        brand = "Discover";
    } else if (prefix_range(digits, 4, 3528, 3589)) {
        brand = "JCB";
    } else if (prefix_range(digits, 3, 300, 305) || prefix_range(digits, 2, 36, 36) ||
               prefix_range(digits, 2, 38, 38)) {
        brand = "Diners Club";
    } else if (prefix_range(digits, 2, 62, 62)) {
        brand = "UnionPay";
    }
    g_free(digits);
    return brand;
}

char *autofill_card_normalize_expiry(const char *expiry) {
    if (expiry == NULL) return NULL;
    GString *clean = g_string_new(NULL);
    for (const char *p = expiry; *p; p++) {
        if (g_ascii_isspace(*p)) continue;
        g_string_append_c(clean, *p);
    }
    char *text = g_string_free(clean, FALSE);
    int month = 0;
    int year = -1;
    const char *slash = strchr(text, '/');
    if (slash != NULL) {
        char *left = g_strndup(text, (gsize)(slash - text));
        const char *right = slash + 1;
        gboolean left_ok = left[0] != '\0' && strlen(left) <= 2;
        for (const char *p = left; left_ok && *p; p++) {
            if (!g_ascii_isdigit(*p)) left_ok = FALSE;
        }
        gboolean right_ok = strlen(right) == 2 || strlen(right) == 4;
        for (const char *p = right; right_ok && *p; p++) {
            if (!g_ascii_isdigit(*p)) right_ok = FALSE;
        }
        if (left_ok) month = atoi(left);
        if (right_ok) {
            gsize rlen = strlen(right);
            year = atoi(right + (rlen - 2));
        }
        g_free(left);
    } else {
        gsize len = strlen(text);
        for (gsize i = 0; i < len; i++) {
            if (!g_ascii_isdigit(text[i])) {
                g_free(text);
                return NULL;
            }
        }
        if (len == 4) {
            char mbuf[3] = {text[0], text[1], '\0'};
            month = atoi(mbuf);
            year = atoi(text + 2);
        } else if (len == 6) {
            char mbuf[3] = {text[0], text[1], '\0'};
            month = atoi(mbuf);
            year = atoi(text + 4);
        } else {
            g_free(text);
            return NULL;
        }
    }
    g_free(text);
    if (month < 1 || month > 12 || year < 0 || year > 99) return NULL;
    return g_strdup_printf("%02d/%02d", month, year);
}

gboolean autofill_card_validate(AutofillCard *card, char **error_out) {
    if (error_out != NULL) *error_out = NULL;
    if (card == NULL) {
        set_error(error_out, "No card to save.");
        return FALSE;
    }
    if (!has_text(card->cardholder)) {
        set_error(error_out, "Cardholder is required.");
        return FALSE;
    }
    char *digits = autofill_card_digits(card->number);
    if (!autofill_card_luhn(digits)) {
        g_free(digits);
        set_error(error_out, "Enter a valid card number.");
        return FALSE;
    }
    char *expiry = autofill_card_normalize_expiry(card->expiry);
    if (expiry == NULL) {
        g_free(digits);
        set_error(error_out, "Enter the expiry as MM/YY.");
        return FALSE;
    }
    const char *detected = autofill_card_brand_for_number(digits);
    if (!has_text(card->brand)) {
        g_free(card->brand);
        card->brand = g_strdup(detected);
    } else {
        char *brand = g_strstrip(g_strdup(card->brand));
        g_free(card->brand);
        card->brand = brand;
    }
    g_free(card->number);
    card->number = digits;
    g_free(card->expiry);
    card->expiry = expiry;
    return TRUE;
}

char *autofill_card_mask(const char *number) {
    char *digits = autofill_card_digits(number);
    gsize len = strlen(digits);
    char *mask;
    if (len <= 4) {
        mask = g_strdup("\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2");
    } else {
        mask = g_strdup_printf("\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2 %s", digits + len - 4);
    }
    g_free(digits);
    return mask;
}

char *autofill_card_to_json(const AutofillCard *c) {
    if (c == NULL) return g_strdup("{}");
    char *id = json_quote(c->id);
    char *brand = json_quote(c->brand);
    char *number = json_quote(c->number);
    char *expiry = json_quote(c->expiry);
    char *holder = json_quote(c->cardholder);
    char *out = g_strdup_printf(
        "{\"id\":%s,\"brand\":%s,\"number\":%s,\"expiry\":%s,\"cardholder\":%s}",
        id, brand, number, expiry, holder);
    g_free(id);
    g_free(brand);
    g_free(number);
    g_free(expiry);
    g_free(holder);
    return out;
}

char *autofill_card_to_store(const AutofillCard *c) {
    if (c == NULL) return NULL;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, "autofill", "id", c->id ? c->id : "");
    g_key_file_set_string(file, "autofill", "brand", c->brand ? c->brand : "");
    g_key_file_set_string(file, "autofill", "number", c->number ? c->number : "");
    g_key_file_set_string(file, "autofill", "expiry", c->expiry ? c->expiry : "");
    g_key_file_set_string(file, "autofill", "cardholder", c->cardholder ? c->cardholder : "");
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    return data;
}

AutofillCard *autofill_card_from_store(const char *text) {
    if (text == NULL || text[0] == '\0') return NULL;
    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (!g_key_file_load_from_data(file, text, -1, G_KEY_FILE_NONE, &error)) {
        if (error) g_error_free(error);
        g_key_file_free(file);
        return NULL;
    }
    if (!g_key_file_has_group(file, "autofill")) {
        g_key_file_free(file);
        return NULL;
    }
    AutofillCard *c = autofill_card_new();
    g_free(c->id); c->id = keyfile_string(file, "autofill", "id");
    g_free(c->brand); c->brand = keyfile_string(file, "autofill", "brand");
    g_free(c->number); c->number = keyfile_string(file, "autofill", "number");
    g_free(c->expiry); c->expiry = keyfile_string(file, "autofill", "expiry");
    g_free(c->cardholder); c->cardholder = keyfile_string(file, "autofill", "cardholder");
    g_key_file_free(file);
    return c;
}
