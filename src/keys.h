// SPDX-License-Identifier: AGPL-3.0-or-later
#ifndef AP_KEYS_H
#define AP_KEYS_H
#include <signal.h>

/* Starts a thread that sets *stop when the Back button is clicked. 0, or -1 when the buttons
 * cannot be read (the player then runs to the end of the stream). */
int keys_start(volatile sig_atomic_t *stop);
/* Ends the thread (a session's Back handler) and closes the device. */
void keys_stop(void);

#endif
