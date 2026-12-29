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
#include "tg_mdns.h"

/* The files are "<mod id>.<name>" in the network mod's service folder (tg_mdns.h); the contract holds the names. */
int announce_put(const char *file, const char *type, const char *instance, unsigned short port, const unsigned char *txt, size_t txt_len) {
    return tg_mdns_publish_dns_txt(file, type, instance, port, txt, txt_len);
}

void announce_remove(const char *file) { tg_mdns_withdraw(file); }
