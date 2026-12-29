// SPDX-License-Identifier: AGPL-3.0-or-later
#include "guide.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "ap.h"
#include "tg_contract.h"
#include "tg_popup.h"
#include "tg_ui.h"

#define AMBER 0xffffb020u

static void line(tg_ui *ui, int font, int x, int y, int w, const char *s, uint32_t color) {
    (void)w;
    tg_ui_text(ui, font, x, y, s, color);
}

void guide_draw(tg_ui *ui, int x, int y, int w, int h, const char *name, int network) {
    uint32_t *px = tg_ui_pixels(ui);
    for (int r = y; r < y + h; r++) memset(px + (size_t)r * TG_UI_W + x, 0, (size_t)w * 4);
    tg_ui_rect(ui, x, y, w, h, 34, tg_ui_color(ui, TG_PAL_CARD));
    tg_ui_outline(ui, x, y, w, h, 34, 3, tg_ui_color(ui, TG_PAL_CARD_EDGE));
    const uint32_t text = tg_ui_color(ui, TG_PAL_TEXT), muted = tg_ui_color(ui, TG_PAL_MUTED), accent = tg_ui_color(ui, TG_PAL_ACCENT);

    const int pad = 56, step = 66;
    int cy = y + 40;
    line(ui, TG_FONT_TITLE, x + pad, cy, w - 2 * pad, "AirPlay is ready", text);
    cy += tg_ui_line_height(ui, TG_FONT_TITLE) + 26;

    char row[160];
    const char *steps[3];
    steps[0] = "Join the same Wi-Fi network as the goggles";
    steps[1] = "Open Control Center and tap Screen Mirroring";
    snprintf(row, sizeof row, "Choose \"%s\"", name);
    steps[2] = row;
    for (int i = 0; i < 3; i++) {
        char n[4];
        snprintf(n, sizeof n, "%d", i + 1);
        const int d = 44, cx = x + pad, ty = cy + i * step;
        tg_ui_rect(ui, cx, ty, d, d, d / 2, accent);
        tg_ui_text(ui, TG_FONT_STRONG, cx + (d - tg_ui_text_width(ui, TG_FONT_STRONG, n)) / 2, ty + (d - tg_ui_line_height(ui, TG_FONT_STRONG)) / 2, n,
                   tg_ui_color(ui, TG_PAL_ACCENT_INK));
        line(ui, TG_FONT_BODY, cx + d + 24, ty + (d - tg_ui_line_height(ui, TG_FONT_BODY)) / 2, w - 2 * pad - d - 24, steps[i], text);
    }
    cy += 3 * step + 10;

    if (!network) {
        line(ui, TG_FONT_SMALL, x + pad, cy, w - 2 * pad, "Wi-Fi is not active: switch on the Network link (More > tinkerglass > Mods > Network)", AMBER);
    } else {
        line(ui, TG_FONT_SMALL, x + pad, cy, w - 2 * pad, "Choose another aircraft to stop AirPlay.", muted);
    }
}

/* ---- the card on the screen ---------------------------------------------------------------------------------- */

static char g_name[64] = "AirPlay";
static tg_ui *g_ui;
static int g_ui_failed;
static int g_lock = -1;
static tg_popup_hdr *g_map;
static size_t g_len;
static char g_path[300];
static long long g_refreshed;
static int g_net;

void guide_name(const char *name) { snprintf(g_name, sizeof g_name, "%s", name); }

static long long mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void paths(char *lock, size_t n) {
    const char *root = getenv("TG_RUN_ROOT");
    if (!root || !*root) root = TG_PATH_RUN;
    snprintf(g_path, sizeof g_path, "%s/%s", root, TG_FILE_OVERLAY);
    snprintf(lock, n, "%s/%s", root, TG_FILE_OVERLAY_LOCK);
}

/* 1 while a Wi-Fi interface (wlan*) is up and running with an IPv4 address: the Network link is on */
static void look_network(void) {
    struct ifaddrs *all;
    g_net = 0;
    if (getifaddrs(&all) < 0) return;
    for (struct ifaddrs *a = all; a; a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && (a->ifa_flags & IFF_UP) && (a->ifa_flags & IFF_RUNNING) &&
            !strncmp(a->ifa_name, "wlan", 4)) {
            g_net = 1;
            break;
        }
    freeifaddrs(all);
}

static void withdraw(void) {
    if (g_map) { munmap(g_map, g_len); g_map = NULL; }
    if (g_path[0]) unlink(g_path);
    if (g_lock >= 0) { close(g_lock); g_lock = -1; }      /* the lock goes with the descriptor: the overlay is free again */
    g_refreshed = 0;
}

/* a new file, complete before it is renamed into place (core.display takes a new place as a new file) */
static int create(void) {
    char lock[300], tmp[320];
    paths(lock, sizeof lock);
    g_lock = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (g_lock < 0 || flock(g_lock, LOCK_EX | LOCK_NB) < 0) {
        if (g_lock >= 0) { close(g_lock); g_lock = -1; }
        return -1;
    }
    unlink(g_path);
    snprintf(tmp, sizeof tmp, "%s.new", g_path);
    g_len = sizeof(tg_popup_hdr) + (size_t)GUIDE_W * GUIDE_H * 4;
    int fd = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    void *m = posix_fallocate(fd, 0, (off_t)g_len) == 0 ? mmap(NULL, g_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    if (m == MAP_FAILED) { unlink(tmp); return -1; }
    g_map = m;
    *g_map = (tg_popup_hdr){ .magic = TG_POPUP_MAGIC, .x = (TG_UI_W - GUIDE_W) / 2, .y = (TG_UI_H - GUIDE_H) / 2, .w = GUIDE_W, .h = GUIDE_H };
    return 0;
}

static void publish(void) {
    guide_draw(g_ui, g_map->x, g_map->y, GUIDE_W, GUIDE_H, g_name, g_net);
    int first = tg_popup_begin(g_map) == 0;
    tg_popup_write(g_map, tg_ui_pixels(g_ui), TG_UI_W);
    if (first) {
        char tmp[320];
        snprintf(tmp, sizeof tmp, "%s.new", g_path);
        if (rename(tmp, g_path) < 0) ap_log("guide: cannot publish the card: %s", strerror(errno));
    }
}

void guide_update(int show) {
    if (!show) {
        if (g_map) withdraw();
        return;
    }
    long long now = mono_ms();
    if (g_map && now - g_refreshed < 1000) return;
    if (g_ui_failed) return;
    if (!g_ui && !(g_ui = tg_ui_open_canvas("airplay"))) {
        g_ui_failed = 1;
        ap_log("guide: no fonts: the instructions are not shown");
        return;
    }
    if (!g_map) {
        if (create() < 0) {
            static int said;
            if (!said++) ap_log("guide: the overlay is not free (another mod shows its card): the instructions are not shown");
            withdraw();
            g_refreshed = now + 4000;      /* looked at again in 5 s */
            return;
        }
    }
    look_network();
    publish();
    g_refreshed = now;
}

void guide_stop(void) {
    withdraw();
    if (g_ui) { tg_ui_close(g_ui); g_ui = NULL; }
}
