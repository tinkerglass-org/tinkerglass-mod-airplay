// SPDX-License-Identifier: AGPL-3.0-or-later
#ifndef AP_H
#define AP_H
#include <stddef.h>
#include <stdint.h>

/* Log line (printf style) into the receiver's log file, or stderr in the decoder process. */
void ap_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* The log file's descriptor (2 in the decoder process), for a child's stderr. */
int ap_log_fd(void);

/* ---- the decoder process (decode.c) ----------------------------------------------------------
 * The goggles' decoder cannot be closed and opened again, so each stream size and codec has a decoder
 * process of its own: the receiver starts it (this program with --decode), writes access units to its
 * pipe, and ends it when the stream ends or changes. A unit is a header of unit_len (u32, little endian)
 * and pts_us (u64) and then unit_len bytes of Annex B. */
int dec_start(int hevc, int width, int height);
/* 0, or -1 when no decoder runs or it is gone. */
int dec_send(const uint8_t *unit, size_t len, uint64_t pts_us);
void dec_stop(void);
/* 1 while a decoder process runs; 0 once it ended by itself (and it is collected). */
int dec_running(void);
/* The decoder process's main: argv is ["--decode", fd, hevc, width, height]. */
int dec_main(int argc, char **argv);

#endif
