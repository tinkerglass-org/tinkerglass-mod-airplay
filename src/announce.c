// SPDX-License-Identifier: AGPL-3.0-or-later
#include "announce.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tg_contract.h"
#include "tg_airplay_contract.h"
#include "tg_status.h"

#define FILE_MAX 4096

static int path_of(const char *file, char *out, size_t n, int make) {
    const char *root = getenv("TG_RUN_ROOT");
    if (!root || !*root) root = TG_PATH_RUN;
    char dir[256];
    if (snprintf(dir, sizeof dir, "%s/%s", root, TG_AIRPLAY_ANNOUNCE_DIR) >= (int)sizeof dir) return -1;
    if (make) {
        /* the network mod owns the folder; a missing one only means it has not run yet */
        char up[256];
        snprintf(up, sizeof up, "%s", dir);
        char *slash = strrchr(up, '/');
        if (slash) { *slash = 0; mkdir(up, 0771); }
        mkdir(dir, 0771);
    }
    return snprintf(out, n, "%s/%s", dir, file) < (int)n ? 0 : -1;
}

int announce_put(const char *file, const char *type, const char *instance, unsigned short port, const unsigned char *txt, size_t txt_len) {
    char path[512], text[FILE_MAX];
    if (path_of(file, path, sizeof path, 1) < 0) return -1;
    int k = tg_status_self(text, sizeof text);
    k += snprintf(text + k, sizeof text - (size_t)k, "type=%s\ninstance=%s\nport=%u\n", type, instance, port);
    for (size_t i = 0; i < txt_len;) {
        size_t n = txt[i++];
        if (!n) continue;
        if (n > txt_len - i) return -1;
        /* a line holds text: bytes that are not printable would end it early */
        for (size_t j = 0; j < n; j++)
            if (txt[i + j] < 0x20 || txt[i + j] > 0x7e) return -1;
        if ((size_t)k + n + 8 >= sizeof text) return -1;
        k += snprintf(text + k, sizeof text - (size_t)k, "txt=%.*s\n", (int)n, txt + i);
        i += n;
    }
    return tg_status_store(path, text);
}

void announce_remove(const char *file) {
    char path[512];
    if (path_of(file, path, sizeof path, 0) == 0) unlink(path);
}
