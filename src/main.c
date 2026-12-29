// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * airplay — the AirPlay receiver (mirroring, video only for now) on the goggles' hardware decoder.
 *
 *   airplay toggle [start|stop]   the menu entry and the Select Aircraft row: starts the receiver, or stops it
 *   airplay up | down | status    the same for scripts
 *   airplay run                   the receiver in the foreground
 *   airplay probe                 whether the firmware has the crypto library the receiver needs
 *   airplay --decode ...          the decoder process of one stream (decode.c)
 *
 * The AirPlay protocol is UxPlay's lib/ (src/uxplay, see THIRD-PARTY-NOTICES). It hands over H.264 or H.265
 * access units; they go to a decoder process that shows them on the VIDEO0 plane. While a client mirrors, this
 * process holds core.display's GUI lease (the UI is hidden) and Back ends the session.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ap.h"
#include "guide.h"
#include "keys.h"
#include "lease.h"
#include "logger.h"
#include "ossl/ossl.h"
#include "raop.h"
#include "tg_airplay_contract.h"
#include "tg_mdns.h"
#include "tg_status.h"

#define PROGRAM "airplay"

/* ---- log -------------------------------------------------------------------------------------------- */

static FILE *g_log;
static size_t g_logged;
static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER;

int ap_log_fd(void) { return g_log ? fileno(g_log) : -1; }

void ap_log(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_log_mu);
    FILE *f = g_log ? g_log : stderr;
    if (!g_log || g_logged < TG_AIRPLAY_LOG_MAX_BYTES) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        struct tm tm;
        localtime_r(&t.tv_sec, &tm);
        g_logged += (size_t)fprintf(f, "%02d:%02d:%02d.%03d %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(t.tv_nsec / 1000000), line);
        fflush(f);
    }
    pthread_mutex_unlock(&g_log_mu);
}

/* ---- environment: folders, settings, the device -------------------------------------------------------- */

static const char *run_dir(void) { const char *d = getenv("TG_RUN_DIR"); return d && *d ? d : "."; }
static const char *data_dir(void) { const char *d = getenv("TG_DATA_DIR"); return d && *d ? d : "."; }

static void path_in(char *out, size_t n, const char *dir, const char *file) { snprintf(out, n, "%s/%s", dir, file); }

/* key=value lines of the mod's settings file; only what is stored (the defaults are here, mod.json has the same) */
static int setting(const char *key, char *out, size_t n) {
    const char *file = getenv("TG_CONFIG_FILE");
    FILE *f = file ? fopen(file, "re") : NULL;
    if (!f) return -1;
    char line[256];
    size_t kl = strlen(key);
    int found = -1;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, key, kl) && line[kl] == '=') {
            line[strcspn(line, "\r\n")] = 0;
            snprintf(out, n, "%s", line + kl + 1);
            found = 0;
        }
    fclose(f);
    return found;
}

static int hex_nibble(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* The receiver's 6 byte device ID: the Wi-Fi MAC as DJI keeps it, else a random one kept in the data folder. */
static void device_id(uint8_t id[6]) {
    FILE *f = fopen(TG_AIRPLAY_MAC_FILE, "rbe");
    if (f) {
        size_t n = fread(id, 1, 6, f);
        fclose(f);
        if (n == 6) return;
    }
    char path[300], text[32] = "";
    path_in(path, sizeof path, data_dir(), TG_AIRPLAY_DEVICE_ID_FILE);
    f = fopen(path, "re");
    if (f) { if (!fgets(text, sizeof text, f)) text[0] = 0; fclose(f); }
    int ok = strlen(text) >= 12;
    for (int i = 0; ok && i < 6; i++) {
        int a = hex_nibble(text[2 * i]), b = hex_nibble(text[2 * i + 1]);
        if (a < 0 || b < 0) ok = 0; else id[i] = (uint8_t)(a << 4 | b);
    }
    if (ok) return;
    f = fopen("/dev/urandom", "rbe");
    if (!f || fread(id, 1, 6, f) != 6) srand((unsigned)time(NULL)), id[0] = (uint8_t)rand();
    if (f) fclose(f);
    id[0] = (uint8_t)((id[0] & 0xfe) | 0x02);       /* locally administered, unicast */
    f = fopen(path, "we");
    if (f) {
        fprintf(f, "%02x%02x%02x%02x%02x%02x\n", id[0], id[1], id[2], id[3], id[4], id[5]);
        fclose(f);
    }
}

/* ---- status file ---------------------------------------------------------------------------------------- */

static char g_status_text[512];

static void publish(const char *tone, const char *value, const char *detail) {
    char text[512], path[300];
    int k = tg_status_self(text, sizeof text);
    k += snprintf(text + k, sizeof text - (size_t)k, "tone=%s\nvalue=%s\n", tone, value);
    if (detail && *detail) snprintf(text + k, sizeof text - (size_t)k, "detail=%s\n", detail);
    if (!strcmp(text, g_status_text)) return;
    path_in(path, sizeof path, run_dir(), TG_AIRPLAY_STATUS_FILE);
    if (tg_status_store(path, text) < 0) ap_log("cannot write %s: %s", path, strerror(errno));
    else snprintf(g_status_text, sizeof g_status_text, "%s", text);
}

/* ---- the session ------------------------------------------------------------------------------------------ */

static raop_t *g_raop;
static dnssd_t *g_dnssd;
static volatile sig_atomic_t g_stop, g_back;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_conns, g_mirroring, g_leased, g_dead;
static char g_client[48] = "";
static uint64_t g_units;
static int g_mdns;                   /* what tg_mdns_ensure returned */

static void on_signal(int sig) { (void)sig; g_stop = 1; }

/* g_mu held */
static void session_end_locked(void) {
    dec_stop();
    if (g_mirroring) keys_stop();
    if (g_leased) lease_end();
    g_leased = g_mirroring = 0;
}

static void conn_init(void *cls) {
    (void)cls;
    pthread_mutex_lock(&g_mu);
    g_conns++;
    pthread_mutex_unlock(&g_mu);
}

static void conn_destroy(void *cls) {
    (void)cls;
    pthread_mutex_lock(&g_mu);
    if (g_conns > 0) g_conns--;
    if (!g_conns) {
        session_end_locked();
        g_client[0] = 0;
    }
    pthread_mutex_unlock(&g_mu);
}

static void conn_noop(void *cls) { (void)cls; }
static void conn_reset(void *cls, int reason) { (void)cls; ap_log("connection reset (%d)", reason); }

static void video_reset(void *cls, reset_type_t type) {
    (void)cls;
    ap_log("video reset (%d)", (int)type);
    pthread_mutex_lock(&g_mu);
    session_end_locked();
    pthread_mutex_unlock(&g_mu);
}

static int video_set_codec_and_size(void *cls, video_codec_t codec, unsigned short width_source, unsigned short height_source,
                                    unsigned short x_offset, unsigned short y_offset, unsigned short width, unsigned short height) {
    (void)cls; (void)x_offset; (void)y_offset;
    int w = width_source ? width_source : width, h = height_source ? height_source : height;
    ap_log("stream: %s %dx%d", codec == VIDEO_CODEC_H265 ? "H.265" : "H.264", w, h);
    if (w < 16 || h < 16 || w > TG_AIRPLAY_DECODE_MAX || h > TG_AIRPLAY_DECODE_MAX) {
        ap_log("stream size not supported");
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    int r = -1;
    dec_stop();
    if (!g_leased && lease_begin() == 0) g_leased = 1;
    if (!g_leased) ap_log("core.display did not hide the UI");
    else if (dec_start(codec == VIDEO_CODEC_H265, w, h) == 0) {
        if (!g_mirroring && keys_start(&g_back) == 0) g_mirroring = 1;
        else if (!g_mirroring) ap_log("buttons cannot be read: Back does not end the session");
        r = 0;
    }
    if (r < 0) session_end_locked();
    g_dead = r < 0;
    pthread_mutex_unlock(&g_mu);
    return r;
}

static void video_process(void *cls, raop_ntp_t *ntp, video_decode_struct *data) {
    (void)cls; (void)ntp;
    pthread_mutex_lock(&g_mu);
    if (g_leased && dec_send(data->data, (size_t)data->data_len, data->ntp_time_remote / 1000) < 0 && !g_dead) {
        ap_log("the decoder takes nothing: ending the session");
        g_dead = 1;
    }
    g_units++;
    pthread_mutex_unlock(&g_mu);
}

static void audio_process(void *cls, raop_ntp_t *ntp, audio_decode_struct *data) { (void)cls; (void)ntp; (void)data; }
static void audio_flush(void *cls) { (void)cls; }
static void audio_set_volume(void *cls, float volume) { (void)cls; (void)volume; }
static double audio_set_client_volume(void *cls) { (void)cls; return 0.0; }
static void audio_get_format(void *cls, unsigned char *ct, unsigned short *spf, bool *screen, bool *media, uint64_t *format) {
    (void)cls; (void)ct; (void)spf; (void)screen; (void)media; (void)format;
}
static void audio_set_metadata(void *cls, const void *b, int n) { (void)cls; (void)b; (void)n; }
static void audio_set_coverart(void *cls, const void *b, int n) { (void)cls; (void)b; (void)n; }
static void audio_set_progress(void *cls, uint32_t *s, uint32_t *c, uint32_t *e) { (void)cls; (void)s; (void)c; (void)e; }
static void display_pin(void *cls, char *pin) { (void)cls; (void)pin; }

static void report_client_request(void *cls, char *deviceid, char *model, char *name, bool *admit) {
    (void)cls;
    *admit = true;
    pthread_mutex_lock(&g_mu);
    snprintf(g_client, sizeof g_client, "%s", name ? name : "");
    pthread_mutex_unlock(&g_mu);
    ap_log("connection request from %s (%s, %s)", name ? name : "?", model ? model : "?", deviceid ? deviceid : "no device ID");
}

static void raop_log(void *cls, int level, const char *msg) {
    (void)cls;
    if (level <= LOGGER_INFO) ap_log("%s", msg);
}

/* ---- the receiver ------------------------------------------------------------------------------------------- */

/* UxPlay's choice of the AirPlay feature bits, with the bits for HLS video off (no player here) and H.265 as set. */
static void set_features(dnssd_t *d, int hevc) {
    static const int on[] = { 1, 2, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 25, 28, 30 };
    for (int bit = 0; bit < 32; bit++) dnssd_set_airplay_features(d, bit, 0);
    for (unsigned i = 0; i < sizeof on / sizeof *on; i++) dnssd_set_airplay_features(d, on[i], 1);
    dnssd_set_airplay_features(d, 42, hevc);
}

static int start_receiver(unsigned short *port) {
    char name[TG_AIRPLAY_NAME_MAX + 1] = TG_AIRPLAY_NAME_DEFAULT, v[32];
    if (setting("name", name, sizeof name) < 0 || !*name) snprintf(name, sizeof name, "%s", TG_AIRPLAY_NAME_DEFAULT);
    int hevc = !(setting("hevc", v, sizeof v) == 0 && (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off")));

    uint8_t id[6];
    device_id(id);
    char mac[18], key[300];
    snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", id[0], id[1], id[2], id[3], id[4], id[5]);
    path_in(key, sizeof key, data_dir(), TG_AIRPLAY_KEY_FILE);

    int err = 0;
    g_dnssd = dnssd_init(name, (int)strlen(name), (const char *)id, 6, 0, &err);
    if (!g_dnssd) { ap_log("cannot describe the service (error %d)", err); return -1; }
    set_features(g_dnssd, hevc);
    guide_name(name);

    raop_callbacks_t cb;
    memset(&cb, 0, sizeof cb);
    cb.conn_init = conn_init;
    cb.conn_destroy = conn_destroy;
    cb.conn_reset = conn_reset;
    cb.conn_feedback = conn_noop;
    cb.audio_process = audio_process;
    cb.video_process = video_process;
    cb.audio_flush = audio_flush;
    cb.video_flush = conn_noop;
    cb.video_pause = conn_noop;
    cb.video_resume = conn_noop;
    cb.audio_set_client_volume = audio_set_client_volume;
    cb.audio_set_volume = audio_set_volume;
    cb.audio_get_format = audio_get_format;
    cb.audio_set_metadata = audio_set_metadata;
    cb.audio_set_coverart = audio_set_coverart;
    cb.audio_set_progress = audio_set_progress;
    cb.report_client_request = report_client_request;
    cb.display_pin = display_pin;
    cb.video_reset = video_reset;
    cb.video_set_codec_and_size = video_set_codec_and_size;

    ntp_global_init();
    g_raop = raop_init(&cb);
    if (!g_raop) { ap_log("cannot start the AirPlay server"); return -1; }
    raop_set_log_callback(g_raop, raop_log, NULL);
    raop_set_log_level(g_raop, LOGGER_INFO);
    /* nohold: a new client takes the screen from the one that has it */
    if (raop_init2(g_raop, 1, mac, key)) { ap_log("cannot start the AirPlay server (pairing key %s)", key); return -1; }
    raop_set_plist(g_raop, "width", TG_AIRPLAY_DISPLAY_WIDTH);
    raop_set_plist(g_raop, "height", TG_AIRPLAY_DISPLAY_HEIGHT);
    raop_set_plist(g_raop, "refreshRate", TG_AIRPLAY_DISPLAY_REFRESH);
    raop_set_plist(g_raop, "maxFPS", TG_AIRPLAY_DISPLAY_FPS);
    unsigned short tcp[3] = { 0, 0, 0 }, udp[3] = { 0, 0, 0 };
    raop_set_tcp_ports(g_raop, tcp);
    raop_set_udp_ports(g_raop, udp);
    *port = raop_get_port(g_raop);
    raop_start_httpd(g_raop, port);
    raop_set_port(g_raop, *port);
    raop_set_dnssd(g_raop, g_dnssd);
    if (dnssd_register_raop(g_dnssd, *port) || dnssd_register_airplay(g_dnssd, *port)) {
        ap_log("cannot register the service");
        return -1;
    }
    g_mdns = tg_mdns_ensure(TG_AIRPLAY_MDNS_WAIT_MS);
    if (g_mdns < 0) ap_log("the mDNS responder does not run: the name is not announced");
    ap_log("receiver \"%s\" (%s) on port %u, H.265 %s", name, mac, *port, hevc ? "on" : "off");
    return 0;
}

static int run(void) {
    char path[300];
    path_in(path, sizeof path, run_dir(), TG_AIRPLAY_LOG_FILE);
    g_log = fopen(path, "we");
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    char why[160];
    if (!ossl_load(why, sizeof why)) {
        ap_log("%s", why);
        publish("red", "Failed", "no crypto library");
        return 1;
    }
    unsigned short port = 0;
    if (start_receiver(&port) < 0) {
        publish("red", "Failed", "see the log");
        return 1;
    }
    publish("green", "Ready", "waiting for an AirPlay client");
    while (!g_stop) {
        usleep(200 * 1000);
        pthread_mutex_lock(&g_mu);
        int end = g_back || g_dead || (g_mirroring && !dec_running());
        char client[sizeof g_client];
        snprintf(client, sizeof client, "%s", g_client);
        int mirroring = g_mirroring;
        /* the instructions stay until a session has started (the lease is taken at its first stream), and come back
         * when it ends; they go for good when the receiver is stopped (another aircraft chosen) */
        int idle = !g_leased;
        pthread_mutex_unlock(&g_mu);
        guide_update(idle && !end);
        if (end) {
            ap_log(g_back ? "Back: ending the session" : "ending the session");
            pthread_mutex_lock(&g_mu);
            session_end_locked();
            g_back = g_dead = 0;
            pthread_mutex_unlock(&g_mu);
            /* the lib closes its connections only from a stopped server */
            raop_stop_httpd(g_raop);
            raop_remove_known_connections(g_raop);
            raop_start_httpd(g_raop, &port);
            raop_set_port(g_raop, port);
            publish("green", "Ready", "waiting for an AirPlay client");
        } else if (mirroring) {
            publish("blue", "Mirroring", client);
        } else {
            publish("green", "Ready", "waiting for an AirPlay client");
        }
    }
    ap_log("stopping");
    guide_stop();
    pthread_mutex_lock(&g_mu);
    session_end_locked();
    pthread_mutex_unlock(&g_mu);
    dnssd_unregister(g_dnssd);
    tg_mdns_release(g_mdns);
    raop_stop_httpd(g_raop);
    raop_destroy(g_raop);
    dnssd_destroy(g_dnssd);
    path_in(path, sizeof path, run_dir(), TG_AIRPLAY_STATUS_FILE);
    unlink(path);
    return 0;
}

/* ---- switch -------------------------------------------------------------------------------------------------- */

static long running(void) {
    char path[300];
    path_in(path, sizeof path, run_dir(), TG_AIRPLAY_STATUS_FILE);
    struct stat last;
    tg_status s;
    memset(&last, 0, sizeof last);
    memset(&s, 0, sizeof s);
    if (tg_status_load(path, &last, &s) < 0 || s.pid <= 1) return 0;
    return tg_status_writer_alive(&s) ? s.pid : 0;
}

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int cmd_up(void) {
    long pid = running();
    if (pid) { printf("running=1\npid=%ld\nchanged=0\n", pid); return 0; }
    fflush(NULL);
    pid = fork();
    if (pid < 0) { fprintf(stderr, PROGRAM ": cannot start: %s\n", strerror(errno)); return 1; }
    if (pid == 0) {
        setsid();
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
        _exit(run());
    }
    for (long long end = now_ms() + TG_AIRPLAY_UP_WAIT_MS; now_ms() < end; usleep(50000)) {
        if (running() == pid) { printf("running=1\npid=%ld\nchanged=1\n", pid); return 0; }
        if (waitpid((pid_t)pid, NULL, WNOHANG) != 0) break;
    }
    fprintf(stderr, PROGRAM ": did not start, see run/airplay/" TG_AIRPLAY_LOG_FILE "\n");
    return 1;
}

static int cmd_down(void) {
    long pid = running();
    if (pid) {
        kill((pid_t)pid, SIGTERM);
        for (long long end = now_ms() + TG_AIRPLAY_STOP_WAIT_MS; running() == pid && now_ms() < end;) usleep(20000);
        if (running() == pid) kill((pid_t)pid, SIGKILL);
    }
    printf("running=0\nchanged=%d\n", pid ? 1 : 0);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "--decode")) return dec_main(argc, argv);
    const char *cmd = argc > 1 ? argv[1] : "";
    if (!strcmp(cmd, "toggle")) {
        const char *want = argc > 2 ? argv[2] : "";
        if (!strcmp(want, "start")) return cmd_up();
        if (!strcmp(want, "stop")) return cmd_down();
        return running() ? cmd_down() : cmd_up();
    }
    if (argc == 2 && !strcmp(cmd, "up")) return cmd_up();
    if (argc == 2 && !strcmp(cmd, "down")) return cmd_down();
    if (argc == 2 && !strcmp(cmd, "status")) { long pid = running(); printf("running=%d\n", pid ? 1 : 0); return 0; }
    if (argc == 2 && !strcmp(cmd, "probe")) return ossl_probe(stdout);
    if (argc == 2 && !strcmp(cmd, "run")) return running() ? 1 : run();
    fprintf(stderr, "usage: " PROGRAM " toggle [start|stop] | up | down | status | probe | run\n");
    return 2;
}
