/* Settings and the list of recently used emoji, kept in plain text files:
 *   $XDG_CONFIG_HOME/emoji-pick-me/config   key=value lines
 *   $XDG_DATA_HOME/emoji-pick-me/recent     one emoji per line
 * Files are replaced atomically (write a temporary file, then rename). */
#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

#define RECENT_LIMIT 200

struct config {
    bool recent_enabled;
    int recent_max;    /* 1..RECENT_LIMIT */
    char language[32]; /* "auto" or a language code ("ru", "sr_Latn") */
};

void config_load(struct config *c);
bool config_save(const struct config *c);

/* Recent emoji as indices into the data (unknown lines are dropped). */
int recent_load(int *out, int max);
bool recent_save(const int *idx, int n);

#endif
