// SPDX-License-Identifier: AGPL-3.0-or-later
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ap.h"
#include "tg_airplay_contract.h"
#include "vout.h"

#ifndef F_SETPIPE_SZ
#define F_SETPIPE_SZ 1031
#endif

/* ---- the receiver's side ------------------------------------------------------------------------- */

static pid_t g_pid;
static int g_fd = -1;

typedef struct __attribute__((packed)) { uint32_t len; uint64_t pts_us; } unit_head;

static int write_all(int fd, const void *p, size_t n) {
    const uint8_t *b = p;
    int stalls = 0;
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno == EAGAIN) {
            /* a decoder that takes nothing for a second is as good as gone */
            struct pollfd pf = { .fd = fd, .events = POLLOUT };
            if (++stalls > 10 || poll(&pf, 1, 100) < 0) return -1;
            continue;
        }
        if (w <= 0) return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

int dec_start(int hevc, int width, int height) {
    dec_stop();
    int p[2];
    if (pipe(p) < 0) return -1;
    fcntl(p[1], F_SETPIPE_SZ, TG_AIRPLAY_PIPE_BYTES);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFL, fcntl(p[1], F_GETFL) | O_NONBLOCK);
    char self[256], fd[16], h[4], w[16], ht[16];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) { close(p[0]); close(p[1]); return -1; }
    self[n] = 0;
    snprintf(fd, sizeof fd, "%d", p[0]);
    snprintf(h, sizeof h, "%d", hevc ? 1 : 0);
    snprintf(w, sizeof w, "%d", width);
    snprintf(ht, sizeof ht, "%d", height);
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return -1; }
    if (pid == 0) {
        setsid();
        if (ap_log_fd() >= 0) dup2(ap_log_fd(), 2);
        execl(self, self, "--decode", fd, h, w, ht, (char *)NULL);
        _exit(127);
    }
    close(p[0]);
    g_pid = pid;
    g_fd = p[1];
    ap_log("decoder process %d: %s %dx%d", (int)pid, hevc ? "H.265" : "H.264", width, height);
    return 0;
}

int dec_running(void) {
    if (g_pid <= 0) return 0;
    int st;
    if (waitpid(g_pid, &st, WNOHANG) == 0) return 1;
    ap_log("decoder process %d ended (status %d)", (int)g_pid, st);
    g_pid = 0;
    if (g_fd >= 0) close(g_fd);
    g_fd = -1;
    return 0;
}

int dec_send(const uint8_t *unit, size_t len, uint64_t pts_us) {
    if (g_fd < 0 || len > TG_AIRPLAY_UNIT_MAX) return -1;
    unit_head h = { (uint32_t)len, pts_us };
    if (write_all(g_fd, &h, sizeof h) < 0 || write_all(g_fd, unit, len) < 0) return -1;
    return 0;
}

void dec_stop(void) {
    if (g_fd >= 0) close(g_fd);
    g_fd = -1;
    if (g_pid <= 0) return;
    /* it ends at the end of its input; a decoder that does not is killed after a second */
    for (int i = 0; i < 50; i++) {
        if (waitpid(g_pid, NULL, WNOHANG) != 0) { g_pid = 0; return; }
        usleep(20000);
    }
    kill(g_pid, SIGKILL);
    waitpid(g_pid, NULL, 0);
    g_pid = 0;
}

/* ---- the decoder process ---------------------------------------------------------------------------- */

static int read_all(int fd, void *p, size_t n) {
    uint8_t *b = p;
    while (n) {
        ssize_t r = read(fd, b, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        b += r;
        n -= (size_t)r;
    }
    return 0;
}

static void vout_line(const char *line) { ap_log("%s", line); }

int dec_main(int argc, char **argv) {
    if (argc != 6) return 2;
    int fd = atoi(argv[2]), hevc = atoi(argv[3]), w = atoi(argv[4]), h = atoi(argv[5]);
    if (fd < 3 || w < 16 || h < 16 || w > TG_AIRPLAY_DECODE_MAX || h > TG_AIRPLAY_DECODE_MAX) return 2;
    vout_set_log(vout_line);
    vout_prepare();                       /* before the first thread */
    vout *v = vout_open(hevc, w, h, TG_AIRPLAY_DECODER_FRAMES, 0);
    if (!v) { ap_log("decoder: no decoder or video plane"); return 1; }
    uint8_t *buf = malloc(TG_AIRPLAY_UNIT_MAX);
    if (!buf) return 1;
    unit_head head;
    unsigned long long units = 0, refused = 0;
    while (read_all(fd, &head, sizeof head) == 0) {
        if (head.len > TG_AIRPLAY_UNIT_MAX || read_all(fd, buf, head.len) < 0) break;
        units++;
        /* no hold time: a mirrored screen is shown as soon as it is decoded */
        if (vout_submit(v, buf, head.len, head.pts_us, 0) < 0) refused++;
    }
    ap_log("decoder: %llu units, %llu refused, %llu shown", units, refused, vout_shown(v));
    return 0;                             /* the process ends: the decoder cannot be closed */
}
