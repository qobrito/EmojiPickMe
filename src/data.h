/* The embedded emoji data: list, names in many languages, pictures. */
#ifndef DATA_H
#define DATA_H

#include <stdbool.h>
#include <stdint.h>

struct emoji {
    const char *str;     /* the emoji itself, UTF-8, fully qualified */
    const char *group;   /* Unicode group, e.g. "Smileys & Emotion" */
    const char *name_en; /* CLDR English name */
    const char *name;    /* name in the current language ("" if none) */
    const char *codes;   /* gemoji shortcodes separated by '|' ("" if none) */
    /* names, keywords and shortcodes folded for search (see search.c),
     * separated by '\n': English and the current language ... */
    char *haystack;
    /* ... and all the other languages, so that a query in any language
     * finds the emoji whatever the interface language is */
    char *haystack_all;
};

/* Unpacks the data and selects a language ("ru", "sr_Latn"; NULL, ""
 * or an unknown code = English only). */
bool data_init(const char *lang);
/* Switches the language the names are shown in (search always covers
 * every language); returns false if there is no such language. */
bool data_set_lang(const char *lang);
const char *data_lang(void);

int data_count(void);
const struct emoji *data_get(int i);
/* Index of an emoji by its text (with or without U+FE0F), -1 if unknown. */
int data_find(const char *utf8);

int data_lang_count(void);
void data_lang_at(int i, const char **code, const char **name);
/* Picks the language from $LC_ALL / $LC_MESSAGES / $LANG ("ru_RU.UTF-8"
 * -> "ru", "sr_RS@latin" -> "sr_Latn"); "en" if nothing matches. */
const char *data_lang_from_env(void);

/* Picture atlas: RGBA, emoji i is the cell (i % cols, i / cols). */
struct atlas {
    const uint32_t *px;
    int cell, cols, rows, w, h;
};
const struct atlas *data_atlas(void);

#endif
