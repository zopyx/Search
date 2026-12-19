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

// Only an address: the URL address_url_from_text would open for `typed` when
// it is one, NULL when it would search instead. No file system lookup is
// skipped: a path that exists is still an address.
char *address_url_if_address(const char *typed);

// The words, percent-encoded the way a query string needs them.
char *address_escape_words(const char *words);

// An address as a row shows it: host without a leading www., and the path
// when it is more than the bare "/" (Address.pretty in Swift).
char *address_pretty(const char *url);

// A page's address as the field in a tab shows it for editing: the scheme
// left off only when sending the short form back reaches the same page
// (Address.editable in Swift).
char *address_editable(const char *url);

#endif
