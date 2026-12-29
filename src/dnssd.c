// SPDX-License-Identifier: AGPL-3.0-or-later
/* The AirPlay code's service description (dnssd.h): the TXT records of _raop._tcp and _airplay._tcp, built the
 * way UxPlay's lib/dnssd.c and its mDNS backends build them, and published through announce.c instead of by a
 * responder of its own. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "announce.h"
#include "dnssd.h"
#include "dnssdint.h"
#include "tg_airplay_contract.h"
#include "utils.h"

#define TXT_MAX 1024

typedef struct {
    unsigned char bytes[TXT_MAX];
    size_t length;
} txt_t;

typedef struct {
    txt_t raop, airplay;
    unsigned short raop_port, airplay_port;
    int raop_registered, airplay_registered;
    char raop_name[128], airplay_name[96];
} priv_t;

static int txt_add(txt_t *t, const char *key, const char *value) {
    size_t kl = strlen(key), vl = strlen(value);
    if (kl + vl + 1 > 255 || t->length + kl + vl + 2 > TXT_MAX) return -1;
    t->bytes[t->length++] = (unsigned char)(kl + vl + 1);
    memcpy(t->bytes + t->length, key, kl);
    t->length += kl;
    t->bytes[t->length++] = '=';
    memcpy(t->bytes + t->length, value, vl);
    t->length += vl;
    return 0;
}

static int build_raop(dnssd_t *d) {
    priv_t *p = d->dnssd_private;
    char features[22];
    const char *pw = "false", *sf = RAOP_SF;
    if (d->pin_pw == 1) { pw = "true"; sf = "0x8c"; }
    else if (d->pin_pw >= 2) { pw = "true"; sf = "0x84"; }
    snprintf(features, sizeof features, "0x%X,0x%X", d->features1, d->features2);
    p->raop.length = 0;
    return txt_add(&p->raop, "ch", RAOP_CH) || txt_add(&p->raop, "cn", RAOP_CN) || txt_add(&p->raop, "da", RAOP_DA) ||
           txt_add(&p->raop, "et", RAOP_ET) || txt_add(&p->raop, "vv", RAOP_VV) || txt_add(&p->raop, "ft", features) ||
           txt_add(&p->raop, "am", GLOBAL_MODEL) || txt_add(&p->raop, "md", RAOP_MD) || txt_add(&p->raop, "rhd", RAOP_RHD) ||
           txt_add(&p->raop, "pw", pw) || txt_add(&p->raop, "sr", RAOP_SR) || txt_add(&p->raop, "ss", RAOP_SS) ||
           txt_add(&p->raop, "sv", RAOP_SV) || txt_add(&p->raop, "tp", RAOP_TP) || txt_add(&p->raop, "txtvers", RAOP_TXTVERS) ||
           txt_add(&p->raop, "sf", sf) || txt_add(&p->raop, "vs", RAOP_VS) || txt_add(&p->raop, "vn", RAOP_VN) ||
           txt_add(&p->raop, "pk", d->pk ? d->pk : "");
}

static int build_airplay(dnssd_t *d) {
    priv_t *p = d->dnssd_private;
    char id[3 * MAX_HWADDR_LEN], features[22];
    if (utils_hwaddr_airplay(id, sizeof id, d->hw_addr, d->hw_addr_len) < 0) return -1;
    snprintf(features, sizeof features, "0x%X,0x%X", d->features1, d->features2);
    p->airplay.length = 0;
    return txt_add(&p->airplay, "deviceid", id) || txt_add(&p->airplay, "features", features) ||
           txt_add(&p->airplay, "pw", d->pin_pw ? "true" : "false") || txt_add(&p->airplay, "flags", "0x4") ||
           txt_add(&p->airplay, "model", GLOBAL_MODEL) || txt_add(&p->airplay, "pk", d->pk ? d->pk : "") ||
           txt_add(&p->airplay, "pi", AIRPLAY_PI) || txt_add(&p->airplay, "srcvers", AIRPLAY_SRCVERS) ||
           txt_add(&p->airplay, "vv", AIRPLAY_VV);
}

void *dnssd_private_init(dnssd_t *d, int *error) {
    char hw[2 * MAX_HWADDR_LEN + 1];
    if (error) *error = DNSSD_ERROR_NOERROR;
    priv_t *p = calloc(1, sizeof *p);
    if (!p) { if (error) *error = DNSSD_ERROR_OUTOFMEM; return NULL; }
    if (utils_hwaddr_raop(hw, sizeof hw, d->hw_addr, d->hw_addr_len) < 0 ||
        snprintf(p->raop_name, sizeof p->raop_name, "%s@%s", hw, d->name) >= (int)sizeof p->raop_name ||
        snprintf(p->airplay_name, sizeof p->airplay_name, "%s", d->name) >= (int)sizeof p->airplay_name) {
        free(p);
        if (error) *error = DNSSD_ERROR_HWADDRLEN;
        return NULL;
    }
    return p;
}

void dnssd_private_unregister(void *private) {
    priv_t *p = private;
    if (!p) return;
    if (p->raop_registered) announce_remove(TG_AIRPLAY_ANNOUNCE_RAOP);
    if (p->airplay_registered) announce_remove(TG_AIRPLAY_ANNOUNCE_AIRPLAY);
    p->raop_registered = p->airplay_registered = 0;
}

void dnssd_private_destroy(void *private) {
    dnssd_private_unregister(private);
    free(private);
}

void dnssd_unregister(dnssd_t *d) {
    if (d && d->dnssd_private) dnssd_private_unregister(d->dnssd_private);
}

dnssd_t *dnssd_init(const char *name, int name_len, const char *hw_addr, int hw_addr_len, unsigned char pin_pw, int *error) {
    if (error) *error = DNSSD_ERROR_NOERROR;
    /* a name that is not one string of name_len bytes, or only ".local", is refused; the part from ".local" on is dropped */
    if (name[name_len] != '\0' || name_len != (int)strlen(name) || !strcmp(name, ".local")) {
        if (error) *error = DNSSD_ERROR_BADNAME;
        return NULL;
    }
    const char *dot = strstr(name, ".local");
    if (dot) name_len = (int)(dot - name);
    dnssd_t *d = calloc(1, sizeof *d);
    if (!d) { if (error) *error = DNSSD_ERROR_OUTOFMEM; return NULL; }
    d->pin_pw = pin_pw;
    d->features1 = (uint32_t)strtoul(FEATURES_1, NULL, 16);
    d->features2 = (uint32_t)strtoul(FEATURES_2, NULL, 16);
    d->name_len = name_len;
    d->name = calloc(1, (size_t)name_len + 1);
    d->hw_addr_len = hw_addr_len;
    d->hw_addr = calloc(1, (size_t)hw_addr_len);
    if (!d->name || !d->hw_addr) {
        free(d->name); free(d->hw_addr); free(d);
        if (error) *error = DNSSD_ERROR_OUTOFMEM;
        return NULL;
    }
    memcpy(d->name, name, (size_t)name_len);
    memcpy(d->hw_addr, hw_addr, (size_t)hw_addr_len);
    d->dnssd_private = dnssd_private_init(d, error);
    if (!d->dnssd_private) { free(d->name); free(d->hw_addr); free(d); return NULL; }
    return d;
}

void dnssd_destroy(dnssd_t *d) {
    if (!d) return;
    if (d->dnssd_private) dnssd_private_destroy(d->dnssd_private);
    free(d->hw_addr);
    free(d->name);
    free(d);
}

int dnssd_register_raop(dnssd_t *d, unsigned short port) {
    priv_t *p = d->dnssd_private;
    if (build_raop(d)) return -1;
    p->raop_port = port;
    p->raop_registered = 1;
    return announce_put(TG_AIRPLAY_ANNOUNCE_RAOP, "_raop._tcp", p->raop_name, port, p->raop.bytes, p->raop.length);
}

int dnssd_register_airplay(dnssd_t *d, unsigned short port) {
    priv_t *p = d->dnssd_private;
    if (build_airplay(d)) return -1;
    p->airplay_port = port;
    p->airplay_registered = 1;
    return announce_put(TG_AIRPLAY_ANNOUNCE_AIRPLAY, "_airplay._tcp", p->airplay_name, port, p->airplay.bytes, p->airplay.length);
}

void dnssd_unregister_raop(dnssd_t *d) {
    priv_t *p = d->dnssd_private;
    if (p->raop_registered) announce_remove(TG_AIRPLAY_ANNOUNCE_RAOP);
    p->raop_registered = 0;
}

void dnssd_unregister_airplay(dnssd_t *d) {
    priv_t *p = d->dnssd_private;
    if (p->airplay_registered) announce_remove(TG_AIRPLAY_ANNOUNCE_AIRPLAY);
    p->airplay_registered = 0;
}

const char *dnssd_get_raop_txt(dnssd_t *d, int *length) {
    priv_t *p = d->dnssd_private;
    *length = (int)p->raop.length;
    return (const char *)p->raop.bytes;
}

const char *dnssd_get_airplay_txt(dnssd_t *d, int *length) {
    priv_t *p = d->dnssd_private;
    *length = (int)p->airplay.length;
    return (const char *)p->airplay.bytes;
}

const char *dnssd_get_name(dnssd_t *d, int *length) {
    *length = d->name_len;
    return d->name;
}

const char *dnssd_get_hw_addr(dnssd_t *d, int *length) {
    *length = d->hw_addr_len;
    return d->hw_addr;
}

uint64_t dnssd_get_airplay_features(dnssd_t *d) { return (uint64_t)d->features2 << 32 | d->features1; }

void dnssd_set_pk(dnssd_t *d, char *pk) { d->pk = pk; }

void dnssd_set_airplay_features(dnssd_t *d, int bit, int val) {
    if (bit < 0 || bit > 63 || val < 0 || val > 1) return;
    uint32_t *f = bit >= 32 ? &d->features2 : &d->features1;
    uint32_t mask = 1u << (bit & 31);
    *f = val ? *f | mask : *f & ~mask;
}

/* Nothing here is serviced through a socket. */
int dnssd_get_service_fd(dnssd_t *d, int service) { (void)d; (void)service; return -1; }
int dnssd_process_service(dnssd_t *d, int service) { (void)d; (void)service; return 0; }

void dnssd_error_text(int *error, const char *appname) {
    (void)appname;
    (void)error;
}
