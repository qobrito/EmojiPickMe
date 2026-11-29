/* Every word of the query must match (AND), in any language. A word scores:
 *   0  equal to a whole name/keyword ("fire")
 *   1  the start of a word in it ("fir" in "fire engine")
 *   2  anywhere inside ("ire")
 * plus 3 if it matched only in a language other than English and the
 * current one: any match in your own languages comes first (Norwegian
 * "fire" means four). Results are sorted by the sum, then by recent use,
 * then by shorter name. */
#include "search.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "data.h"
#include "font.h"
#include "utf8.h"

size_t search_fold(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap)
        return 0;
    for (const char *p = in; *p;) {
        uint32_t cp = font_fold(utf8_next(&p));
        char buf[4];
        int len = utf8_put(buf, cp);
        if (n + (size_t)len + 1 > cap)
            break;
        memcpy(out + n, buf, (size_t)len);
        n += (size_t)len;
    }
    out[n] = 0;
    return n;
}

/* Is the code point that ends right before p a word separator? Spaces,
 * ASCII punctuation, typographic quotes and dashes are; letters, digits
 * and everything else (emoji, CJK) are not. */
static bool after_sep(const char *field, const char *p)
{
    if (p == field)
        return true;
    const char *q = p - 1;
    while (q > field && ((unsigned char)*q & 0xC0) == 0x80)
        q--;
    uint32_t cp = utf8_next(&q);
    if (cp < 0x80)
        return !((cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z'));
    return cp == 0x00A0 || cp == 0x00AB || cp == 0x00BB || (cp >= 0x2010 && cp <= 0x2027);
}

/* Score of one query word against the haystack, -1 = no match. */
static int word_score(const char *hay, const char *w, size_t wlen)
{
    int best = -1;
    for (const char *f = hay; *f;) {
        const char *end = strchr(f, '\n');
        size_t flen = end ? (size_t)(end - f) : strlen(f);
        if (flen == wlen && !memcmp(f, w, wlen))
            return 0;
        for (const char *p = f; p + wlen <= f + flen && best != 1; p++) {
            if (memcmp(p, w, wlen) != 0)
                continue;
            int s = after_sep(f, p) ? 1 : 2;
            if (best < 0 || s < best)
                best = s;
        }
        if (!end)
            break;
        f = end + 1;
    }
    return best;
}

struct hit {
    int idx, score, recent, len;
};

static int cmp_hit(const void *a, const void *b)
{
    const struct hit *x = a, *y = b;
    if (x->score != y->score)
        return x->score - y->score;
    if (x->recent != y->recent)
        return x->recent - y->recent;
    if (x->len != y->len)
        return x->len - y->len;
    return x->idx - y->idx;
}

int search_run(const char *query, const int *recent, int n_recent, int *out, int max)
{
    int n = data_count(), found = 0;
    char q[256];
    search_fold(query, q, sizeof q);

    /* words of the query */
    const char *words[16];
    size_t lens[16];
    int nw = 0;
    /* ":thumbs_up:" is typed like a shortcode, but searched as words */
#define QSEP(c) ((c) == ' ' || (c) == ':' || (c) == '_')
    for (char *p = q; *p && nw < 16;) {
        while (QSEP(*p))
            p++;
        if (!*p)
            break;
        char *s = p;
        while (*p && !QSEP(*p))
            p++;
        words[nw] = s;
        lens[nw++] = (size_t)(p - s);
    }

    if (nw == 0) {
        bool *used = calloc((size_t)n, 1);
        for (int i = 0; i < n_recent && found < max; i++)
            if (recent[i] >= 0 && recent[i] < n && !(used && used[recent[i]])) {
                out[found++] = recent[i];
                if (used)
                    used[recent[i]] = true;
            }
        for (int i = 0; i < n && found < max; i++)
            if (!(used && used[i]))
                out[found++] = i;
        free(used);
        return found;
    }

    struct hit *hits = malloc(sizeof *hits * (size_t)n);
    if (!hits)
        return 0;
    int nh = 0;
    for (int i = 0; i < n; i++) {
        const struct emoji *e = data_get(i);
        if (!e->haystack)
            continue;
        int total = 0;
        bool ok = true;
        for (int k = 0; k < nw && ok; k++) {
            int s = word_score(e->haystack, words[k], lens[k]);
            if (s < 0 && e->haystack_all) {
                s = word_score(e->haystack_all, words[k], lens[k]);
                if (s >= 0)
                    s += 3;
            }
            ok = s >= 0;
            total += s;
        }
        if (!ok)
            continue;
        int r = n_recent;
        for (int k = 0; k < n_recent; k++)
            if (recent[k] == i) {
                r = k;
                break;
            }
        const char *shown = *e->name ? e->name : e->name_en;
        hits[nh++] = (struct hit){i, total, r, (int)strlen(shown)};
    }
    qsort(hits, (size_t)nh, sizeof *hits, cmp_hit);
    for (int i = 0; i < nh && found < max; i++)
        out[found++] = hits[i].idx;
    free(hits);
    return found;
}
