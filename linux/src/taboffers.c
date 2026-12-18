#include "taboffers.h"

#include "address.h"

#include <string.h>

static void offer_free(gpointer data) {
    TabOffer *offer = data;
    if (offer == NULL) return;
    g_free(offer->id);
    g_free(offer->label);
    g_free(offer->address);
    g_free(offer);
}

// The typed words, trimmed, lowercased and split on whitespace.
static char **typed_words(const char *typed, guint *count) {
    *count = 0;
    if (typed == NULL) return g_new0(char *, 1);
    char *trimmed = g_strstrip(g_strdup(typed));
    char **raw = g_strsplit_set(trimmed, " \t\n\r", -1);
    g_free(trimmed);
    GPtrArray *words = g_ptr_array_new();
    for (int i = 0; raw[i] != NULL; i++) {
        if (raw[i][0] == '\0') continue;
        g_ptr_array_add(words, g_utf8_strdown(raw[i], -1));
    }
    g_strfreev(raw);
    *count = words->len;
    g_ptr_array_add(words, NULL);
    return (char **)g_ptr_array_free(words, FALSE);
}

static gboolean is_part_char(gunichar c) {
    // Letters and numbers of any script, as Swift's Character.isLetter /
    // isNumber are: everything else splits a word.
    return g_unichar_isalnum(c);
}

// Splits `text` into its runs of letters and numbers.
static GPtrArray *text_parts(const char *text) {
    GPtrArray *parts = g_ptr_array_new_with_free_func(g_free);
    GString *part = g_string_new(NULL);
    for (const char *p = text; *p != '\0';) {
        gunichar c = g_utf8_get_char_validated(p, -1);
        if (c == (gunichar)-1 || c == (gunichar)-2) break;
        if (is_part_char(c)) {
            g_string_append_unichar(part, c);
        } else if (part->len > 0) {
            g_ptr_array_add(parts, g_strdup(part->str));
            g_string_truncate(part, 0);
        }
        p = g_utf8_next_char(p);
    }
    if (part->len > 0) g_ptr_array_add(parts, g_strdup(part->str));
    g_string_free(part, TRUE);
    return parts;
}

static gboolean every_word_starts_part(const char *text, char **words, guint count) {
    GPtrArray *parts = text_parts(text);
    gboolean ok = TRUE;
    for (guint i = 0; i < count && ok; i++) {
        gboolean found = FALSE;
        for (guint j = 0; j < parts->len && !found; j++) {
            if (g_str_has_prefix(g_ptr_array_index(parts, j), words[i])) found = TRUE;
        }
        if (!found) ok = FALSE;
    }
    g_ptr_array_unref(parts);
    return ok;
}

static gboolean every_word_somewhere(const char *text, char **words, guint count) {
    for (guint i = 0; i < count; i++) {
        if (strstr(text, words[i]) == NULL) return FALSE;
    }
    return TRUE;
}

int taboffers_relevance(const char *label, const char *address, const char *typed) {
    if (typed == NULL) return 0;
    guint count = 0;
    char **words = typed_words(typed, &count);
    if (count == 0) {
        g_free(words);
        return 0;
    }
    // `whole` is the trimmed, lowercased text, whitespace between words kept.
    char *trimmed = g_strstrip(g_strdup(typed));
    char *whole = g_utf8_strdown(trimmed, -1);
    g_free(trimmed);
    char *name = g_utf8_strdown(label != NULL ? label : "", -1);
    char *raw_address = address_pretty(address != NULL ? address : "");
    char *shown = g_utf8_strdown(raw_address, -1);
    g_free(raw_address);
    // Linux tabs carry one title (the page's); there is no name apart from
    // it, unlike the Mac's Tab.name over Tab.title.
    int score = 0;
    if (g_str_has_prefix(name, whole) || g_str_has_prefix(shown, whole)) {
        score = 3;
    } else {
        char *text = g_strdup_printf("%s %s", name, shown);
        if (every_word_starts_part(text, words, count)) {
            score = 2;
        } else if (g_utf8_strlen(whole, -1) >= 2 && every_word_somewhere(text, words, count)) {
            score = 1;
        }
        g_free(text);
    }
    g_free(shown);
    g_free(name);
    g_free(whole);
    for (guint i = 0; i < count; i++) g_free(words[i]);
    g_free(words);
    return score;
}

typedef struct {
    guint index;
    int score;
    gint64 touched;
} Scored;

// Higher score first; between equals, the tab looked at last.
static int compare_scored(gconstpointer a, gconstpointer b) {
    const Scored *x = a;
    const Scored *y = b;
    if (x->score != y->score) return y->score - x->score;
    if (x->touched != y->touched) return x->touched > y->touched ? -1 : 1;
    return x->index < y->index ? -1 : (x->index > y->index ? 1 : 0);
}

static TabOffer *offer_from(const TabOfferInput *tab) {
    TabOffer *offer = g_new0(TabOffer, 1);
    offer->id = g_strdup(tab->id);
    offer->label = g_strdup(tab->label != NULL ? tab->label : "");
    offer->address = address_pretty(tab->address);
    offer->pinned = tab->pinned;
    return offer;
}

GPtrArray *taboffers_collect(const TabOfferInput *tabs, guint count, const char *active_id,
                             const char *typed) {
    GPtrArray *offers = g_ptr_array_new_with_free_func(offer_free);
    if (tabs == NULL || count == 0) return offers;
    GArray *scored = g_array_new(FALSE, FALSE, sizeof(Scored));
    for (guint i = 0; i < count; i++) {
        const TabOfferInput *tab = &tabs[i];
        if (tab->blank) continue;
        if (tab->address == NULL || tab->address[0] == '\0') continue;
        if (active_id != NULL && tab->id != NULL && strcmp(tab->id, active_id) == 0) continue;
        int score = taboffers_relevance(tab->label, tab->address, typed);
        if (score <= 0) continue;
        Scored entry = {i, score, tab->touched};
        g_array_append_val(scored, entry);
    }
    g_array_sort(scored, compare_scored);
    // Open tabs first, then pins: at most three of the one and two of the other.
    guint open = 0, pins = 0;
    for (int pass = 0; pass < 2; pass++) {
        gboolean want_pins = pass == 1;
        for (guint i = 0; i < scored->len; i++) {
            Scored *entry = &g_array_index(scored, Scored, i);
            const TabOfferInput *tab = &tabs[entry->index];
            if (tab->pinned != want_pins) continue;
            if (!want_pins && open >= TABOFFERS_MAX_OPEN) continue;
            if (want_pins && pins >= TABOFFERS_MAX_PINS) continue;
            g_ptr_array_add(offers, offer_from(tab));
            if (want_pins) pins++;
            else open++;
        }
    }
    g_array_free(scored, TRUE);
    return offers;
}
