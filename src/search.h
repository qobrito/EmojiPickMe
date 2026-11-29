/* Searching emoji by name, keyword and shortcode. */
#ifndef SEARCH_H
#define SEARCH_H

#include <stddef.h>

/* Lowercases and strips diacritics (via the font's charmap), so "Ёлка",
 * "ёлка" and "елка" are the same; writes at most cap bytes (NUL
 * included) and returns the length. */
size_t search_fold(const char *in, char *out, size_t cap);

/* Fills out[] with emoji indices matching the query, best first; recent[]
 * (indices, most recent first) are shown on top when the query is empty
 * and win ties otherwise. Returns how many were written (<= max). */
int search_run(const char *query, const int *recent, int n_recent, int *out, int max);

#endif
