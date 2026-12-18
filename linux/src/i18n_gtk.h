// Sends GTK widget text through i18n_tr() without touching every call site:
// these macros shadow the GTK constructors and setters for literal labels,
// button texts, window/dialog titles, placeholders, tooltips and file filter
// names. i18n_tr_opt() returns the text unchanged when no catalogue entry
// exists (and NULL stays NULL), so untranslated strings keep working.
//
// Include this after the GTK headers: a macro defined before <gtk/gtk.h>
// would also rewrite the declarations in that header.
#ifndef SEARCH_I18N_GTK_H
#define SEARCH_I18N_GTK_H

#include "i18n.h"

#define gtk_label_new(text) gtk_label_new(i18n_tr_opt(text))
#define gtk_label_set_text(label, text) gtk_label_set_text(label, i18n_tr_opt(text))
#define gtk_button_new_with_label(text) gtk_button_new_with_label(i18n_tr_opt(text))
#define gtk_button_new_with_mnemonic(text) gtk_button_new_with_mnemonic(i18n_tr_opt(text))
#define gtk_button_set_label(button, text) gtk_button_set_label(button, i18n_tr_opt(text))
#define gtk_check_button_new_with_label(text) gtk_check_button_new_with_label(i18n_tr_opt(text))
#define gtk_check_button_set_label(button, text) gtk_check_button_set_label(button, i18n_tr_opt(text))
#define gtk_window_set_title(window, title) gtk_window_set_title(window, i18n_tr_opt(title))
#define gtk_entry_set_placeholder_text(entry, text) \
    gtk_entry_set_placeholder_text(entry, i18n_tr_opt(text))
#define gtk_search_entry_set_placeholder_text(entry, text) \
    gtk_search_entry_set_placeholder_text(entry, i18n_tr_opt(text))
#define gtk_widget_set_tooltip_text(widget, text) \
    gtk_widget_set_tooltip_text(widget, i18n_tr_opt(text))
#define gtk_file_dialog_set_title(dialog, title) gtk_file_dialog_set_title(dialog, i18n_tr_opt(title))
#define gtk_file_filter_set_name(filter, name) gtk_file_filter_set_name(filter, i18n_tr_opt(name))

// A GtkDropDown whose option labels go through i18n_tr() as well. Selection
// stays index-based (gtk_drop_down_get_selected), so translating the visible
// strings does not change what a choice stores. gtk_string_list_new() copies
// the strings, so the temporary array is freed right away.
static inline GtkWidget *i18n_drop_down_new_from_strings(const char *const *strings) {
    guint n = 0;
    while (strings != NULL && strings[n] != NULL) n++;
    const char **translated = g_new0(const char *, n + 1);
    for (guint i = 0; i < n; i++) translated[i] = i18n_tr(strings[i]);
    GtkWidget *dropdown = gtk_drop_down_new_from_strings(translated);
    g_free(translated);
    return dropdown;
}
#define gtk_drop_down_new_from_strings(strings) i18n_drop_down_new_from_strings(strings)

// Formatted UI messages ("Cleared %u history entries.") get the same lookup:
// a format string without a catalogue entry formats unchanged.
#define g_strdup_printf i18n_printf

#endif
