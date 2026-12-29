// SPDX-License-Identifier: AGPL-3.0-or-later
/* Registering the receiver's services (_airplay._tcp, _raop._tcp) with the network mod's mDNS responder, which
 * announces them (tg_mdns.h, core.network 1.1.0 or later). */
#ifndef AP_ANNOUNCE_H
#define AP_ANNOUNCE_H
#include <stddef.h>

/* txt: the DNS TXT record as the AirPlay code builds it, strings each led by a length byte. 0, or -1. */
int announce_put(const char *file, const char *type, const char *instance, unsigned short port, const unsigned char *txt, size_t txt_len);
void announce_remove(const char *file);

#endif
