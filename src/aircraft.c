// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * airplay (preload) — the AirPlay row in DJI's Select Aircraft list.
 *
 * How the list works is in mods/analog/RE-aircraft-switch.md (firmware 01.00.1600, build 38460): one radio
 * group is fed by DuStatusMenuUavSwitchItemMenuDataSource (Size and At), asks DuStatusMenuUavSwitchDataSource's
 * OnGetToSetUavType which row is marked and reports a press through OnSetToSetUavType(index). DJI's
 * libew_gls.so binds all four by symbol, so this library wraps them by exporting functions of the same names,
 * as aircraft_list does, and calls the next definition (DJI's, or another mod's wrapper) for everything else:
 *
 *   Size   stock count + 1
 *   At     the extra index returns a copy of a stock tile titled AirPlay; the radio group skips a NULL
 *   OnGet  the AirPlay row is the marked one while the receiver runs (the status file of this mod says so)
 *   OnSet  a press on AirPlay asks the receiver to start (a launch request for core.menu) and closes the
 *          menus; a press on an aircraft while the receiver runs stops it first, then DJI's setter or, for the
 *          aircraft the UI still has, the menus are closed as the stock setter would
 *
 * Nothing is written into DJI's memory. The row is a selection like an aircraft: it stays marked while the
 * receiver runs. The receiver itself is the program `airplay` (src/main.c).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tg.h"
#include "tg_airplay_contract.h"
#include "tg_request.h"
#include "tg_status.h"
#include "tg_sym.h"

TG_MOD("airplay");

#define EXPORT __attribute__((visibility("default")))

/* MxBindableMenuItemData (analog's RE notes) */
#define TILE_VALUE 32
#define TILE_TITLE 128
#define TILE_IDENT 136
#define TILE_TYPE 144
#define TILE_TYPE_UAV_SWITCH 0x17
/* DuStatusMenuUavSwitchDataSource: the aircraft the UI has */
#define UAV_INDEX 0x230

typedef struct { void *obj; void *fn; } slot_t;      /* an EW slot, by value */

static const tg_host *H;
static int g_ok;                    /* the build is the one these offsets are for */
static volatile int g_on;           /* the receiver runs */
static volatile int g_row = -1;     /* index of the AirPlay row last handed to the radio group */
static char g_status[256];

#define NOTE(lvl, ...) do { if (H) TG_LOG(H, lvl, __VA_ARGS__); } while (0)

/* The wrappers are preloaded into dji_glasses' children too, where tg_mod_init never ran: g_ok stays 0 there. */
#define NEXT(var, name) (var ? var : (var = (__typeof__(var))dlsym(RTLD_NEXT, name)))

/* ---- the receiver ------------------------------------------------------------------------------------ */

static void ask(const char *what)
{
    char prefix[256], line[64], path[TG_REQUEST_PATH];
    snprintf(prefix, sizeof prefix, "%s/%s", TG_PATH_RUN, TG_FILE_LAUNCH);
    int n = snprintf(line, sizeof line, "%s %s\n", H->mod_id, what);
    if (tg_request_put(prefix, H->mod_id, line, (size_t)n, path, sizeof path) < 0)
        NOTE(TG_WARN, "cannot leave the %s request", what);
}

static void *watch(void *arg)
{
    (void)arg;
    struct stat last;
    tg_status s;
    memset(&last, 0, sizeof last);
    memset(&s, 0, sizeof s);
    for (;;) {
        int r = tg_status_load(g_status, &last, &s);
        g_on = r >= 0 && tg_status_writer_alive(&s);
        usleep(TG_AIRPLAY_POLL_MS * 1000);
    }
    return NULL;
}

/* ---- symbols of DJI's UI ----------------------------------------------------------------------------- */

static void *(*s_new_str)(const char *);
static void *(*s_share_str)(void *);
static void *(*s_new_obj)(const void *cls, long arg);
static void *(*s_copy_tile)(void *tile);
static void (*s_post)(slot_t slot, void *sender);
static void *s_dismiss;
static const void *s_value_class;

/* ---- the tile's picture: assets/tile.rgba (NC01: size, straight RGBA) as an EW bitmap, as analog does it ---- */

#define TILE_W 200      /* of DuStatusMenuUavSwitchIndexedImageMenuItem's image */
#define TILE_H 120
static unsigned char g_icon[TILE_W * TILE_H * 4];       /* premultiplied BGRA, as the UI keeps pictures */
static int g_icon_state;                                /* 0 not read yet, 1 ready, -1 none */
static void *(*s_create_bmp)(int, uint64_t, uint64_t, int);
static void *(*s_lock_bmp)(void *, int, uint64_t, uint64_t, int, int);
static void (*s_unlock_bmp)(void *);
static const void *s_res_bmp;
static void (*s_set_bitmap)(void *value, void *bitmap);

static uint64_t xy(int x, int y) { return (uint32_t)x | (uint64_t)(uint32_t)y << 32; }

static void icon_load(void)
{
    static unsigned char line[TILE_W * 4];
    unsigned char h[12];
    char p[256];
    g_icon_state = -1;
    if (H->path(TG_PATH_KIND_FILES, NULL, p, (int)sizeof p - 24) < 0) return;
    strcat(p, "/assets/tile.rgba");
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    if (read(fd, h, 12) == 12 && !memcmp(h, "NC01", 4)) {
        const int w = h[4] | h[5] << 8, n = h[8] | h[9] << 8, x0 = (TILE_W - w) / 2, y0 = (TILE_H - n) / 2;
        int ok = w > 0 && n > 0 && w <= TILE_W && n <= TILE_H;
        for (int y = 0; ok && y < n; y++) {
            if (read(fd, line, (size_t)w * 4) != w * 4) { ok = 0; break; }
            for (int x = 0; x < w; x++) {
                unsigned char *d = g_icon + ((y0 + y) * TILE_W + x0 + x) * 4;
                const unsigned a = line[4 * x + 3];
                for (int c = 0; c < 3; c++) d[c] = (unsigned char)((line[4 * x + 2 - c] * a + 127) / 255);
                d[3] = (unsigned char)a;
            }
        }
        if (ok) g_icon_state = 1;
    }
    close(fd);
}

/* A new bitmap object for each tile (EW collects what no live object refers to), or NULL: the tile keeps an empty picture. */
static void *icon_bitmap(void)
{
    if (!g_icon_state) icon_load();
    if (g_icon_state < 0) return NULL;
    if (!s_create_bmp || !s_lock_bmp || !s_unlock_bmp || !s_res_bmp || !s_set_bitmap) {
        *(void **)&s_create_bmp = tg_sym("EwCreateBitmap");
        *(void **)&s_lock_bmp = tg_sym("EwLockBitmap");
        *(void **)&s_unlock_bmp = tg_sym("EwUnlockBitmap");
        s_res_bmp = tg_sym("__vmt_ResourcesBitmap");
        *(void **)&s_set_bitmap = tg_sym("MxBindableMenuItemIndexedImageValue_OnSetBitmap");
        if (!s_create_bmp || !s_lock_bmp || !s_unlock_bmp || !s_res_bmp || !s_set_bitmap) return NULL;
    }
    unsigned char *raw = s_create_bmp(0, xy(TILE_W, TILE_H), 0, 1);
    unsigned char *lk = raw ? s_lock_bmp(raw, 0, 0, xy(TILE_W, TILE_H), 0, 1) : NULL;
    if (!lk) return NULL;
    unsigned char *px = *(unsigned char **)lk;
    const int dx = *(int *)(lk + 8), dy = *(int *)(lk + 12), ok = px && dx == 4 && dy >= TILE_W * 4;
    for (int y = 0; ok && y < TILE_H; y++) memcpy(px + (long)y * dy, g_icon + y * TILE_W * 4, TILE_W * 4);
    s_unlock_bmp(lk);
    unsigned char *o = ok ? s_new_obj(s_res_bmp, 0) : NULL;
    if (!o) return NULL;
    *(void **)(o + 40) = raw;           /* a ResourcesBitmap around it, as core.menu does for its icons */
    memcpy(o + 48, raw + 12, 4);
    memcpy(o + 52, raw + 20, 4);
    memcpy(o + 56, raw + 4, 8);
    o[65] = 1;
    return o;
}

static int ew_ready(void)
{
    if (s_new_str && s_share_str && s_new_obj && s_copy_tile && s_post && s_dismiss && s_value_class) return 1;
    *(void **)&s_new_str = tg_sym("EwNewStringAnsi");
    *(void **)&s_share_str = tg_sym("EwShareString");
    *(void **)&s_new_obj = tg_sym("EwNewObjectIndirect");
    *(void **)&s_copy_tile = tg_sym("MxBindableMenuItemData_CreateCopy");
    *(void **)&s_post = tg_sym("EwPostSignal");
    s_dismiss = tg_sym("DuStatusMenuUavSwitchDataSource_DismissCurrentMenu");
    s_value_class = tg_sym("__vmt_MxBindableMenuItemIndexedImageValue");
    return s_new_str && s_share_str && s_new_obj && s_copy_tile && s_post && s_dismiss && s_value_class;
}

typedef int (*size_fn)(void *);
typedef void *(*at_fn)(void *, int);
typedef int (*get_fn)(void *);
typedef void (*set_fn)(void *, int);
static size_fn n_size;
static at_fn n_at;
static get_fn n_get;
static set_fn n_set;

/* Built anew for every list: EW collects strings and objects that no live object refers to. The first aircraft
 * tile is the template; a mod below may leave rows out (NULL), so row 0 may have none. */
static void *make_tile(void *ds)
{
    char *stock = NULL;
    for (int i = 0, n = n_size(ds); i < n && !stock; i++) {
        char *t = n_at(ds, i);
        if (t && *(int32_t *)(t + TILE_TYPE) == TILE_TYPE_UAV_SWITCH) stock = t;
    }
    if (!stock || !ew_ready()) return NULL;
    void *title = s_new_str(TG_AIRPLAY_ROW_TITLE);
    void *value = s_new_obj(s_value_class, 0);
    void *icon = value ? icon_bitmap() : NULL;
    if (icon) s_set_bitmap(value, icon);
    char *tile = title && value ? s_copy_tile(stock) : NULL;
    if (!tile) return NULL;
    title = s_share_str(title);
    *(void **)(tile + TILE_TITLE) = title;
    *(void **)(tile + TILE_IDENT) = title;
    *(void **)(tile + TILE_VALUE) = value;
    return tile;
}

/* ---- hooks (UI thread) -------------------------------------------------------------------------------- */

EXPORT int DuStatusMenuUavSwitchItemMenuDataSource_Size(void *ds)
{
    if (!NEXT(n_size, "DuStatusMenuUavSwitchItemMenuDataSource_Size")) return 0;
    int n = n_size(ds);
    return g_ok && n > 0 ? n + 1 : n;
}

/* AirPlay is index n, after the table: the radio group numbers its rows by the index it asked At for. */
EXPORT void *DuStatusMenuUavSwitchItemMenuDataSource_At(void *ds, int index)
{
    if (!NEXT(n_size, "DuStatusMenuUavSwitchItemMenuDataSource_Size") ||
        !NEXT(n_at, "DuStatusMenuUavSwitchItemMenuDataSource_At")) return NULL;
    if (!g_ok || index != n_size(ds)) return n_at(ds, index);
    void *tile = make_tile(ds);
    g_row = tile ? index : -1;
    if (!tile) NOTE(TG_INFO, "no AirPlay row: tile not built");
    return tile;
}

EXPORT int DuStatusMenuUavSwitchDataSource_OnGetToSetUavType(void *self)
{
    if (!NEXT(n_get, "DuStatusMenuUavSwitchDataSource_OnGetToSetUavType")) return -1;
    if (g_ok && g_on && g_row >= 0) return g_row;
    return n_get(self);
}

EXPORT void DuStatusMenuUavSwitchDataSource_OnSetToSetUavType(void *self, int index)
{
    if (!NEXT(n_set, "DuStatusMenuUavSwitchDataSource_OnSetToSetUavType")) return;
    if (!g_ok || !ew_ready()) { n_set(self, index); return; }
    if (g_row >= 0 && index == g_row) {
        NOTE(TG_INFO, "AirPlay pressed");
        ask(g_on ? "toggle stop" : "toggle start");
        /* posted, not called: the pressed row is still on the stack */
        s_post((slot_t){ self, s_dismiss }, self);
        return;
    }
    if (g_on) {
        NOTE(TG_INFO, "an aircraft was chosen: stopping AirPlay");
        ask("toggle stop");
        g_on = 0;
        /* the UI's own aircraft again: the stock setter sees nothing to do, so the menus are closed here */
        if (*(int32_t *)((char *)self + UAV_INDEX) == index) {
            s_post((slot_t){ self, s_dismiss }, self);
            return;
        }
    }
    n_set(self, index);
}

/* ---- start --------------------------------------------------------------------------------------------- */

static int build_ok(void)
{
    char buf[16384], want[96];
    int fd = open("/system/build.prop", O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close(fd);
    buf[n > 0 ? n : 0] = 0;
    size_t len = (size_t)snprintf(want, sizeof want, "ro.build.version.incremental=%s", TG_STOCK_MENU_BUILD);
    for (const char *p = buf; p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
        if (!strncmp(p, want, len) && (p[len] == 0 || p[len] == '\n' || p[len] == '\r')) return 1;
    return 0;
}

EXPORT int tg_mod_init(const tg_host *host)
{
    H = host;
    if (!build_ok()) {
        TG_LOG(H, TG_WARN, "off: needs the firmware of build " TG_STOCK_MENU_BUILD);
        return 0;      /* it only declined: the start stays healthy */
    }
    char dir[200];
    if (H->path(TG_PATH_KIND_RUN, NULL, dir, sizeof dir) < 0) return 0;
    snprintf(g_status, sizeof g_status, "%s/%s", dir, TG_AIRPLAY_STATUS_FILE);
    g_ok = 1;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, watch, NULL) != 0) {
        TG_LOG(H, TG_ERROR, "off: no watch thread");
        g_ok = 0;
    }
    pthread_attr_destroy(&a);
    if (g_ok) TG_LOG(H, TG_INFO, "AirPlay row ready");
    return 0;
}
