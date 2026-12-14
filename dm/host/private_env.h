// Environment values the log names but does not show: what the player typed or who they are. The log is a file players hand over (dm/mac/launcher.c, dm/ios/Sources/main.m).
#pragma once
#include <string.h>

static inline int dm_env_private(const char *key) {
    static const char *const start[] = {"DM_KBD", "DM_NICK", "DM_USER_", "DM_NEXTENDO_", "DM_NET_DISCOVERY_PEER", "DM_SW2_HOST", "DM_LAUNCH_METRICS_FILE"};
    static const char *const part[] = {"TOKEN", "SECRET", "PASSWORD", "MAIL"};
    for (size_t i = 0; i < sizeof start / sizeof *start; i++) if (!strncmp(key, start[i], strlen(start[i]))) return 1;
    for (size_t i = 0; i < sizeof part / sizeof *part; i++) if (strstr(key, part[i])) return 1;
    return 0;
}
static inline const char *dm_env_shown(const char *key, const char *value) { return dm_env_private(key) ? "(set, not shown)" : value; }
