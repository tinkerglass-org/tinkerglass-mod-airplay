// SPDX-License-Identifier: AGPL-3.0-or-later
/* Registering the receiver's services (_airplay._tcp, _raop._tcp) for the network mod's mDNS responder.
 * Each service is one file below the run root (contract airplay.announce_dir), written whole and starting with
 * this process's pid= and start= lines, so a service whose writer is gone does not count:
 *
 *   type=_airplay._tcp
 *   instance=<name>
 *   port=<n>
 *   txt=<key>=<value>        one line for each TXT entry
 *
 * The responder does not read these files yet (the network mod announces its own service only): until it
 * does, nothing is announced and a client has to be given the address by other means. */
#ifndef AP_ANNOUNCE_H
#define AP_ANNOUNCE_H
#include <stddef.h>

/* txt: the DNS TXT record as the AirPlay code builds it, strings each led by a length byte. 0, or -1. */
int announce_put(const char *file, const char *type, const char *instance, unsigned short port, const unsigned char *txt, size_t txt_len);
void announce_remove(const char *file);

#endif
