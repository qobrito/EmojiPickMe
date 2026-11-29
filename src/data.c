#include "data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "search.h"

extern const unsigned char emoji_blob[], emoji_blob_end[];

static struct emoji *list;
static int count;
static char *main_tsv, *lang_tsv, *langs_tsv;
static struct atlas atlas;
static const char *lang_codes[256], *lang_names[256];
static int n_langs;
static char current_lang[32] = "en";

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Finds an entry of data/emoji.dat and inflates it (NUL-terminated). */
static char *unpack(const char *name, size_t *len_out)
{
    const unsigned char *b = emoji_blob;
    size_t total = (size_t)(emoji_blob_end - emoji_blob);
    if (total < 12 || memcmp(b, "EPMD", 4) != 0 || le32(b + 4) != 1)
        return NULL;
    uint32_t n = le32(b + 8);
    for (uint32_t i = 0; i < n && 12 + (i + 1) * 36 <= total; i++) {
        const unsigned char *e = b + 12 + i * 36;
        if (strncmp((const char *)e, name, 24) != 0)
            continue;
        uint32_t off = le32(e + 24), zsize = le32(e + 28), size = le32(e + 32);
        if ((size_t)off + zsize > total)
            return NULL;
        char *out = malloc((size_t)size + 1);
        uLongf got = size;
        if (!out || uncompress((Bytef *)out, &got, b + off, zsize) != Z_OK || got != size) {
            free(out);
            return NULL;
        }
        out[size] = 0;
        if (len_out)
            *len_out = size;
        return out;
    }
    return NULL;
}

/* Splits a line into tab-separated fields in place. */
static int split(char *line, char **fields, int max)
{
    int n = 0;
    fields[n++] = line;
    for (char *p = line; *p && n < max; p++)
        if (*p == '\t') {
            *p = 0;
            fields[n++] = p + 1;
        }
    for (int i = n; i < max; i++)
        fields[i] = "";
    return n;
}

/* A growing string. */
struct buf {
    char *s;
    size_t len, cap;
};

static void buf_fold(struct buf *b, const char *field, size_t n)
{
    /* folding never more than doubles the size; +2 for '\n' and NUL */
    if (b->len + n * 2 + 2 > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 256) + n * 2 + 2;
        char *s = realloc(b->s, cap);
        if (!s)
            return;
        b->s = s;
        b->cap = cap;
    }
    char tmp[512];
    if (n >= sizeof tmp)
        n = sizeof tmp - 1;
    memcpy(tmp, field, n);
    tmp[n] = 0;
    b->len += search_fold(tmp, b->s + b->len, b->cap - b->len - 1);
    b->s[b->len++] = '\n';
    b->s[b->len] = 0;
}

/* Appends every '|'-separated part of text as its own field. */
static void buf_fields(struct buf *b, const char *text)
{
    for (const char *p = text; *p;) {
        const char *end = strchr(p, '|');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n)
            buf_fold(b, p, n);
        if (!end)
            break;
        p = end + 1;
    }
}

/* Builds the main search text of emoji i: English and, if given, the
 * current language. */
static void build_haystack(int i, const char *kw_en, const char *codes, const char *lname,
                           const char *lkw)
{
    struct buf b = {0};
    const char *parts[] = {list[i].name_en, kw_en, codes, lname, lkw};
    for (int k = 0; k < 5; k++)
        buf_fields(&b, parts[k]);
    free(list[i].haystack);
    list[i].haystack = b.s ? b.s : calloc(1, 1);
}

/* haystack_all comes ready-made from the generator (entry "search"): the
 * folded names and keywords of all languages, one record per emoji ending
 * with \x1e; the records are cut in place. */
static char *search_blob;

static void load_all_languages(void)
{
    search_blob = unpack("search", NULL);
    char *p = search_blob;
    for (int i = 0; i < count; i++) {
        char *end = p ? strchr(p, '\x1e') : NULL;
        if (!end) {
            list[i].haystack_all = "";
            continue;
        }
        *end = 0;
        list[i].haystack_all = p;
        p = end + 1;
    }
}

static char **en_kw, **en_codes; /* kept to rebuild haystacks on language change */

bool data_set_lang(const char *lang)
{
    char *tsv = NULL;
    if (lang && *lang && strcmp(lang, "en") != 0) {
        char name[32];
        snprintf(name, sizeof name, "lang/%s", lang);
        tsv = unpack(name, NULL);
        if (!tsv)
            return false;
    }
    free(lang_tsv);
    lang_tsv = tsv;
    snprintf(current_lang, sizeof current_lang, "%s", tsv ? lang : "en");

    char *line = lang_tsv;
    for (int i = 0; i < count; i++) {
        char *f[2] = {"", ""};
        if (line && *line) {
            char *nl = strchr(line, '\n');
            if (nl)
                *nl = 0;
            split(line, f, 2);
            line = nl ? nl + 1 : NULL;
        }
        list[i].name = f[0];
        build_haystack(i, en_kw[i], en_codes[i], f[0], f[1]);
    }
    return true;
}

const char *data_lang(void) { return current_lang; }

bool data_init(const char *lang)
{
    main_tsv = unpack("emoji", NULL);
    langs_tsv = unpack("langs", NULL);
    size_t atlas_len = 0;
    unsigned char *a = (unsigned char *)unpack("atlas", &atlas_len);
    if (!main_tsv || !langs_tsv || !a || atlas_len < 6) {
        fprintf(stderr, "emoji-pick-me: the embedded data is damaged\n");
        return false;
    }
    atlas.cell = a[0] | a[1] << 8;
    atlas.cols = a[2] | a[3] << 8;
    atlas.rows = a[4] | a[5] << 8;
    atlas.w = atlas.cell * atlas.cols;
    atlas.h = atlas.cell * atlas.rows;
    if (atlas_len != 6 + (size_t)atlas.w * (size_t)atlas.h * 4) {
        fprintf(stderr, "emoji-pick-me: the embedded atlas is damaged\n");
        return false;
    }
    /* move the pixels to an aligned buffer */
    uint32_t *px = malloc((size_t)atlas.w * (size_t)atlas.h * 4);
    if (!px)
        return false;
    memcpy(px, a + 6, (size_t)atlas.w * (size_t)atlas.h * 4);
    free(a);
    atlas.px = px;

    for (char *p = main_tsv; *p; p++)
        count += *p == '\n';
    list = calloc((size_t)count, sizeof *list);
    en_kw = calloc((size_t)count, sizeof *en_kw);
    en_codes = calloc((size_t)count, sizeof *en_codes);
    if (!list || !en_kw || !en_codes)
        return false;
    char *line = main_tsv;
    for (int i = 0; i < count; i++) {
        char *nl = strchr(line, '\n');
        *nl = 0;
        char *f[5];
        split(line, f, 5);
        list[i] = (struct emoji){
            .str = f[0], .group = f[1], .name_en = f[2], .name = "", .codes = f[4]};
        en_kw[i] = f[3];
        en_codes[i] = f[4];
        line = nl + 1;
    }

    for (char *p = langs_tsv; *p && n_langs < 256;) {
        char *nl = strchr(p, '\n');
        if (nl)
            *nl = 0;
        char *f[2];
        split(p, f, 2);
        lang_codes[n_langs] = f[0];
        lang_names[n_langs++] = f[1];
        if (!nl)
            break;
        p = nl + 1;
    }

    load_all_languages();
    if (!data_set_lang(lang))
        data_set_lang("en");
    return true;
}

int data_count(void) { return count; }
const struct emoji *data_get(int i) { return i >= 0 && i < count ? &list[i] : NULL; }
const struct atlas *data_atlas(void) { return &atlas; }
int data_lang_count(void) { return n_langs; }

void data_lang_at(int i, const char **code, const char **name)
{
    *code = lang_codes[i];
    *name = lang_names[i];
}

/* compares two emoji strings ignoring U+FE0F (EF B8 8F) */
static bool same_emoji(const char *a, const char *b)
{
    for (;;) {
        while (!strncmp(a, "\xEF\xB8\x8F", 3))
            a += 3;
        while (!strncmp(b, "\xEF\xB8\x8F", 3))
            b += 3;
        if (*a != *b)
            return false;
        if (!*a)
            return true;
        a++;
        b++;
    }
}

int data_find(const char *utf8)
{
    for (int i = 0; i < count; i++)
        if (same_emoji(list[i].str, utf8))
            return i;
    return -1;
}

static bool has_lang(const char *code)
{
    for (int i = 0; i < n_langs; i++)
        if (!strcmp(lang_codes[i], code))
            return true;
    return false;
}

const char *data_lang_from_env(void)
{
    static char out[32];
    const char *vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (int v = 0; v < 3; v++) {
        const char *s = getenv(vars[v]);
        if (!s || !*s || !strcmp(s, "C") || !strncmp(s, "C.", 2) || !strcmp(s, "POSIX"))
            continue;
        char lang[16] = "";
        size_t n = strcspn(s, "_.@");
        if (n == 0 || n >= sizeof lang)
            continue;
        memcpy(lang, s, n);
        /* sr_RS@latin, uz_UZ@cyrillic */
        const char *mod = strchr(s, '@');
        if (mod) {
            const char *script = !strcmp(mod + 1, "latin")      ? "Latn"
                                 : !strcmp(mod + 1, "cyrillic") ? "Cyrl"
                                                                : NULL;
            if (script) {
                snprintf(out, sizeof out, "%s_%s", lang, script);
                if (has_lang(out))
                    return out;
            }
        }
        if (has_lang(lang)) {
            snprintf(out, sizeof out, "%s", lang);
            return out;
        }
    }
    return "en";
}
