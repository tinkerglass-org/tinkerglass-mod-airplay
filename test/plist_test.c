// SPDX-License-Identifier: AGPL-3.0-or-later
/* Host test of src/plist: round trip through the binary format, XML output, and hostile input. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/plist/plist.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

static plist_t sample(void) {
    plist_t d = plist_new_dict(), a = plist_new_array(), sub = plist_new_dict();
    plist_dict_set_item(d, "name", plist_new_string("AirPlay"));
    plist_dict_set_item(d, "uni", plist_new_string("G\xc3\xb6ggles \xf0\x9f\x98\x80"));
    plist_dict_set_item(d, "small", plist_new_uint(7));
    plist_dict_set_item(d, "big", plist_new_uint(0x123456789abcULL));
    plist_dict_set_item(d, "rate", plist_new_real(1.0 / 60));
    plist_dict_set_item(d, "yes", plist_new_bool(1));
    plist_dict_set_item(d, "no", plist_new_bool(0));
    plist_dict_set_item(d, "data", plist_new_data("\x00\x01\xfe\xff", 4));
    plist_dict_set_item(sub, "k", plist_new_uint(300));
    plist_array_append_item(a, sub);
    plist_array_append_item(a, plist_new_string("x"));
    plist_dict_set_item(d, "list", a);
    plist_dict_set_item(d, "name", plist_new_string("AirPlay 2"));
    return d;
}

int main(void) {
    plist_t d = sample();
    char *bin; uint32_t n;
    plist_to_bin(d, &bin, &n);
    CHECK(bin && n > 40 && !memcmp(bin, "bplist00", 8));

    plist_t r;
    CHECK(plist_from_bin(bin, n, &r) == 0 && r);
    char *s = NULL; uint64_t u = 0; double f = 0; uint8_t b = 9; char *dv; uint64_t dl;
    plist_get_string_val(plist_dict_get_item(r, "name"), &s);
    CHECK(s && !strcmp(s, "AirPlay 2")); plist_mem_free(s);
    plist_get_string_val(plist_dict_get_item(r, "uni"), &s);
    CHECK(s && !strcmp(s, "G\xc3\xb6ggles \xf0\x9f\x98\x80")); plist_mem_free(s);
    plist_get_uint_val(plist_dict_get_item(r, "small"), &u); CHECK(u == 7);
    plist_get_uint_val(plist_dict_get_item(r, "big"), &u); CHECK(u == 0x123456789abcULL);
    plist_get_real_val(plist_dict_get_item(r, "rate"), &f); CHECK(f == 1.0 / 60);
    plist_get_bool_val(plist_dict_get_item(r, "yes"), &b); CHECK(b == 1);
    plist_get_bool_val(plist_dict_get_item(r, "no"), &b); CHECK(b == 0);
    plist_get_data_val(plist_dict_get_item(r, "data"), &dv, &dl);
    CHECK(dl == 4 && !memcmp(dv, "\x00\x01\xfe\xff", 4)); plist_mem_free(dv);
    plist_t list = plist_dict_get_item(r, "list");
    CHECK(plist_array_get_size(list) == 2);
    plist_get_uint_val(plist_dict_get_item(plist_array_get_item(list, 0), "k"), &u); CHECK(u == 300);
    CHECK(!plist_dict_get_item(r, "missing") && !plist_array_get_item(list, 2));
    plist_get_string_val(plist_dict_get_item(r, "small"), &s); CHECK(!s);

    char *xml; uint32_t xl;
    plist_to_xml(r, &xml, &xl);
    CHECK(xml && strstr(xml, "<key>name</key>\n\t<string>AirPlay 2</string>") && strstr(xml, "<data>AAH+/w==</data>"));
    plist_mem_free(xml);

    /* hostile input: every truncation and every single-byte change must parse or fail, never crash */
    for (uint32_t cut = 0; cut < n; cut++) { plist_t t; if (plist_from_bin(bin, cut, &t) == 0) plist_free(t); }
    for (uint32_t i = 0; i < n; i++) {
        char save = bin[i];
        for (int v = 0; v < 256; v += 17) {
            bin[i] = (char)v;
            plist_t t;
            if (plist_from_bin(bin, n, &t) == 0) plist_free(t);
        }
        bin[i] = save;
    }
    /* an array that contains itself: bounded by the depth limit */
    char loop[8 + 2 + 1 + 32] = "bplist00";
    loop[8] = (char)0xa1; loop[9] = 0; loop[10] = 8;
    char *tr = loop + 11;
    memset(tr, 0, 32);
    tr[6] = 1; tr[7] = 1; tr[15] = 1; tr[31] = 10;
    plist_t t;
    CHECK(plist_from_bin(loop, sizeof loop, &t) != 0 && !t);

    plist_free(r); plist_free(d); plist_mem_free(bin);
    puts("ok");
    return 0;
}
