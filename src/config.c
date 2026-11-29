#define _GNU_SOURCE
#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "data.h"

/* $XDG_<kind>_HOME/emoji-pick-me/<name>, falling back to ~/<fallback> */
static bool path_of(char *out, size_t cap, const char *env, const char *fallback,
                    const char *name)
{
    const char *base = getenv(env);
    if (base && *base == '/')
        return snprintf(out, cap, "%s/emoji-pick-me/%s", base, name) < (int)cap;
    const char *home = getenv("HOME");
    if (!home || !*home)
        return false;
    return snprintf(out, cap, "%s/%s/emoji-pick-me/%s", home, fallback, name) < (int)cap;
}

/* mkdir -p of the directory part of path */
static void make_dirs(const char *path)
{
    char tmp[4096];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = 0;
        if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
            return;
        *p = '/';
    }
}

static bool write_atomic(const char *path, const char *text)
{
    char tmp[4200];
    snprintf(tmp, sizeof tmp, "%s.tmp.%d", path, (int)getpid());
    make_dirs(path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return false;
    bool ok = fputs(text, f) >= 0;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (ok && rename(tmp, path) == 0)
        return true;
    unlink(tmp);
    return false;
}

void config_load(struct config *c)
{
    *c = (struct config){.recent_enabled = true, .recent_max = 24};
    snprintf(c->language, sizeof c->language, "auto");
    char path[4096];
    if (!path_of(path, sizeof path, "XDG_CONFIG_HOME", ".config", "config"))
        return;
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "recent_enabled"))
            c->recent_enabled = strcmp(v, "false") != 0;
        else if (!strcmp(k, "recent_max")) {
            int n = atoi(v);
            c->recent_max = n < 1 ? 1 : n > RECENT_LIMIT ? RECENT_LIMIT : n;
        } else if (!strcmp(k, "language") && *v && strlen(v) < sizeof c->language &&
                   strspn(v, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_") == strlen(v))
            snprintf(c->language, sizeof c->language, "%s", v);
    }
    fclose(f);
}

bool config_save(const struct config *c)
{
    char path[4096], text[256];
    if (!path_of(path, sizeof path, "XDG_CONFIG_HOME", ".config", "config"))
        return false;
    snprintf(text, sizeof text, "recent_enabled=%s\nrecent_max=%d\nlanguage=%s\n",
             c->recent_enabled ? "true" : "false", c->recent_max, c->language);
    return write_atomic(path, text);
}

int recent_load(int *out, int max)
{
    char path[4096];
    if (!path_of(path, sizeof path, "XDG_DATA_HOME", ".local/share", "recent"))
        return 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    int n = 0;
    char line[256];
    while (n < max && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        int idx = *line ? data_find(line) : -1;
        bool dup = false;
        for (int i = 0; i < n; i++)
            dup |= out[i] == idx;
        if (idx >= 0 && !dup)
            out[n++] = idx;
    }
    fclose(f);
    return n;
}

bool recent_save(const int *idx, int n)
{
    char path[4096];
    if (!path_of(path, sizeof path, "XDG_DATA_HOME", ".local/share", "recent"))
        return false;
    size_t cap = (size_t)n * 64 + 1, len = 0;
    char *text = malloc(cap);
    if (!text)
        return false;
    text[0] = 0;
    for (int i = 0; i < n; i++) {
        const struct emoji *e = data_get(idx[i]);
        if (e)
            len += (size_t)snprintf(text + len, cap - len, "%s\n", e->str);
    }
    bool ok = write_atomic(path, text);
    free(text);
    return ok;
}
