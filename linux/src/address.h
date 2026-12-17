// What was typed into the one field, turned into a place to go.
// The same rules as Sources/Search/Address.swift and Engine.swift:
// an address when it looks like one, a search for the words otherwise.
#ifndef SEARCH_ADDRESS_H
#define SEARCH_ADDRESS_H

// The search engine's template, with %s where the words go.
#define SEARCH_DEFAULT_ENGINE "https://www.google.com/search?q=%s"

// A URL to open for `typed`, or NULL for nothing. Never returns NULL for
// non-empty text: anything that is not an address is searched for.
char *address_url_from_text(const char *typed, const char *template);

// The words, percent-encoded the way a query string needs them.
char *address_escape_words(const char *words);

#endif
