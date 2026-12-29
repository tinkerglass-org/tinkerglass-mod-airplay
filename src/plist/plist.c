// SPDX-License-Identifier: AGPL-3.0-or-later
#include "plist.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { K_DICT, K_ARRAY, K_STRING, K_UINT, K_REAL, K_BOOL, K_DATA };

typedef struct node {
    int kind;
    uint64_t u;             /* K_UINT, K_BOOL */
    double r;
    char *s;                /* K_STRING (NUL-terminated), K_DATA; len bytes */
    size_t len;
    struct node **item;     /* K_ARRAY, K_DICT: n entries */
    char **key;             /* K_DICT */
    uint32_t *kidx;         /* K_DICT: the key objects' numbers while a binary plist is written */
    uint32_t idx;
    size_t n, cap;
} node;

#define MAX_DEPTH 32
#define MAX_NODES 100000        /* what one parsed plist may build, however its references point */
#define MAX_PLIST (16u << 20)

static node *mk(int kind) {
    node *n = calloc(1, sizeof *n);
    if (n) n->kind = kind;
    return n;
}

plist_t plist_new_dict(void) { return mk(K_DICT); }
plist_t plist_new_array(void) { return mk(K_ARRAY); }

plist_t plist_new_string(const char *val) {
    node *n = mk(K_STRING);
    if (!n) return NULL;
    n->len = val ? strlen(val) : 0;
    n->s = malloc(n->len + 1);
    if (!n->s) { free(n); return NULL; }
    memcpy(n->s, val ? val : "", n->len);
    n->s[n->len] = 0;
    return n;
}

plist_t plist_new_uint(uint64_t val) {
    node *n = mk(K_UINT);
    if (n) n->u = val;
    return n;
}

plist_t plist_new_real(double val) {
    node *n = mk(K_REAL);
    if (n) n->r = val;
    return n;
}

plist_t plist_new_bool(uint8_t val) {
    node *n = mk(K_BOOL);
    if (n) n->u = val ? 1 : 0;
    return n;
}

plist_t plist_new_data(const char *val, uint64_t length) {
    node *n = mk(K_DATA);
    if (!n) return NULL;
    n->s = malloc(length ? (size_t)length : 1);
    if (!n->s) { free(n); return NULL; }
    if (length) memcpy(n->s, val, (size_t)length);
    n->len = (size_t)length;
    return n;
}

static int grow(node *p) {
    if (p->n < p->cap) return 0;
    size_t cap = p->cap ? p->cap * 2 : 8;
    node **it = realloc(p->item, cap * sizeof *it);
    if (!it) return -1;
    p->item = it;
    if (p->kind == K_DICT) {
        char **k = realloc(p->key, cap * sizeof *k);
        if (!k) return -1;
        p->key = k;
    }
    p->cap = cap;
    return 0;
}

void plist_free(plist_t plist) {
    node *p = plist;
    if (!p) return;
    for (size_t i = 0; i < p->n; i++) {
        plist_free(p->item[i]);
        if (p->kind == K_DICT) free(p->key[i]);
    }
    free(p->item);
    free(p->key);
    free(p->kidx);
    free(p->s);
    free(p);
}

void plist_mem_free(void *ptr) { free(ptr); }

void plist_dict_set_item(plist_t node_, const char *key, plist_t item) {
    node *p = node_;
    if (!p || p->kind != K_DICT || !key || !item) return;
    for (size_t i = 0; i < p->n; i++)
        if (!strcmp(p->key[i], key)) {
            if (p->item[i] != item) plist_free(p->item[i]);
            p->item[i] = item;
            return;
        }
    char *k = strdup(key);
    if (!k || grow(p) < 0) { free(k); plist_free(item); return; }
    p->key[p->n] = k;
    p->item[p->n++] = item;
}

plist_t plist_dict_get_item(plist_t node_, const char *key) {
    node *p = node_;
    if (!p || p->kind != K_DICT || !key) return NULL;
    for (size_t i = 0; i < p->n; i++)
        if (!strcmp(p->key[i], key)) return p->item[i];
    return NULL;
}

void plist_array_append_item(plist_t node_, plist_t item) {
    node *p = node_;
    if (!p || p->kind != K_ARRAY || !item) return;
    if (grow(p) < 0) { plist_free(item); return; }
    p->item[p->n++] = item;
}

plist_t plist_array_get_item(plist_t node_, uint32_t i) {
    node *p = node_;
    return p && p->kind == K_ARRAY && i < p->n ? p->item[i] : NULL;
}

uint32_t plist_array_get_size(plist_t node_) {
    node *p = node_;
    return p && p->kind == K_ARRAY ? (uint32_t)p->n : 0;
}

int plist_is_array(plist_t n) { return n && ((node *)n)->kind == K_ARRAY; }
int plist_is_dict(plist_t n) { return n && ((node *)n)->kind == K_DICT; }
int plist_is_string(plist_t n) { return n && ((node *)n)->kind == K_STRING; }
int plist_is_data(plist_t n) { return n && ((node *)n)->kind == K_DATA; }

void plist_get_string_val(plist_t node_, char **val) {
    node *p = node_;
    *val = NULL;
    if (p && p->kind == K_STRING) *val = strdup(p->s);
}

void plist_get_uint_val(plist_t node_, uint64_t *val) {
    node *p = node_;
    if (p && p->kind == K_UINT) *val = p->u;
}

void plist_get_real_val(plist_t node_, double *val) {
    node *p = node_;
    if (!p) return;
    if (p->kind == K_REAL) *val = p->r;
    else if (p->kind == K_UINT) *val = (double)p->u;
}

void plist_get_bool_val(plist_t node_, uint8_t *val) {
    node *p = node_;
    if (p && p->kind == K_BOOL) *val = (uint8_t)p->u;
}

void plist_get_data_val(plist_t node_, char **val, uint64_t *length) {
    node *p = node_;
    *val = NULL;
    *length = 0;
    if (!p || p->kind != K_DATA) return;
    *val = malloc(p->len ? p->len : 1);
    if (!*val) return;
    memcpy(*val, p->s, p->len);
    *length = p->len;
}

const char *plist_get_data_ptr(plist_t node_, uint64_t *length) {
    node *p = node_;
    *length = 0;
    if (!p || p->kind != K_DATA) return NULL;
    *length = p->len;
    return p->s;
}

/* ---- binary plists, read ------------------------------------------------ */

typedef struct {
    const uint8_t *d;
    size_t len, table;      /* the offset table's place, the end of the objects */
    uint32_t count, top;
    int osz, rsz;
    size_t built;
} rd_t;

static int be(const uint8_t *p, int n, uint64_t *v) {
    *v = 0;
    for (int i = 0; i < n; i++) *v = *v << 8 | p[i];
    return 0;
}

static node *parse(rd_t *r, uint64_t ref, int depth);

/* the count that follows a marker whose low nibble is 15 */
static int count_of(rd_t *r, size_t *pos, unsigned low, uint64_t *count) {
    if (low != 15) { *count = low; return 0; }
    if (*pos >= r->table) return -1;
    uint8_t m = r->d[(*pos)++];
    if ((m >> 4) != 1 || (m & 15) > 3) return -1;
    size_t n = (size_t)1 << (m & 15);
    if (r->table - *pos < n) return -1;
    be(r->d + *pos, (int)n, count);
    *pos += n;
    return 0;
}

static int utf8_put(char *out, uint32_t c) {
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xc0 | c >> 6); out[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { out[0] = (char)(0xe0 | c >> 12); out[1] = (char)(0x80 | (c >> 6 & 63)); out[2] = (char)(0x80 | (c & 63)); return 3; }
    out[0] = (char)(0xf0 | c >> 18); out[1] = (char)(0x80 | (c >> 12 & 63)); out[2] = (char)(0x80 | (c >> 6 & 63)); out[3] = (char)(0x80 | (c & 63));
    return 4;
}

static node *parse(rd_t *r, uint64_t ref, int depth) {
    if (depth > MAX_DEPTH || ref >= r->count || ++r->built > MAX_NODES) return NULL;
    uint64_t off;
    be(r->d + r->table + ref * (size_t)r->osz, r->osz, &off);
    if (off < 8 || off >= r->table) return NULL;
    size_t pos = (size_t)off;
    uint8_t m = r->d[pos++];
    unsigned type = m >> 4, low = m & 15;
    uint64_t cnt;
    node *n = NULL;
    switch (type) {
    case 0:
        if (low > 9 || (low != 0 && low != 8 && low != 9)) return NULL;
        return plist_new_bool(low == 9);
    case 1: {
        size_t sz = (size_t)1 << low;
        if (low > 4 || r->table - pos < sz) return NULL;
        uint64_t v;
        be(r->d + pos + (sz > 8 ? sz - 8 : 0), sz > 8 ? 8 : (int)sz, &v);
        return plist_new_uint(v);
    }
    case 2: {
        size_t sz = (size_t)1 << low;
        if ((sz != 4 && sz != 8) || r->table - pos < sz) return NULL;
        uint64_t v;
        be(r->d + pos, (int)sz, &v);
        double dv;
        if (sz == 4) { uint32_t b = (uint32_t)v; float f; memcpy(&f, &b, 4); dv = f; }
        else memcpy(&dv, &v, 8);
        return plist_new_real(dv);
    }
    case 3:
        if (low != 3 || r->table - pos < 8) return NULL;
        { uint64_t v; double dv; be(r->d + pos, 8, &v); memcpy(&dv, &v, 8); return plist_new_real(dv); }
    case 8: {
        size_t sz = (size_t)low + 1;
        if (sz > 8 || r->table - pos < sz) return NULL;
        uint64_t v;
        be(r->d + pos, (int)sz, &v);
        return plist_new_uint(v);
    }
    case 4: case 5: case 6:
        if (count_of(r, &pos, low, &cnt) < 0) return NULL;
        if (cnt > r->table - pos || (type == 6 && cnt * 2 > r->table - pos)) return NULL;
        if (type == 4) return plist_new_data((const char *)r->d + pos, cnt);
        if (type == 5) {
            char *tmp = malloc((size_t)cnt + 1);
            if (!tmp) return NULL;
            memcpy(tmp, r->d + pos, (size_t)cnt);
            tmp[cnt] = 0;
            for (uint64_t i = 0; i < cnt; i++) if (!tmp[i]) tmp[i] = '?';
            n = plist_new_string(tmp);
            free(tmp);
            return n;
        } else {
            char *tmp = malloc((size_t)cnt * 3 + 1);
            if (!tmp) return NULL;
            size_t o = 0;
            for (uint64_t i = 0; i < cnt; i++) {
                uint32_t c = (uint32_t)(r->d[pos + 2 * i] << 8 | r->d[pos + 2 * i + 1]);
                if (c >= 0xd800 && c < 0xdc00 && i + 1 < cnt) {
                    uint32_t lo = (uint32_t)(r->d[pos + 2 * i + 2] << 8 | r->d[pos + 2 * i + 3]);
                    if (lo >= 0xdc00 && lo < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00); i++; }
                }
                if (!c) c = '?';
                o += (size_t)utf8_put(tmp + o, c);
            }
            tmp[o] = 0;
            n = plist_new_string(tmp);
            free(tmp);
            return n;
        }
    case 10: case 13: {
        if (count_of(r, &pos, low, &cnt) < 0) return NULL;
        uint64_t refs = type == 13 ? cnt * 2 : cnt;
        if (cnt > r->count || refs > (r->table - pos) / (size_t)r->rsz) return NULL;
        n = mk(type == 13 ? K_DICT : K_ARRAY);
        if (!n) return NULL;
        for (uint64_t i = 0; i < cnt; i++) {
            uint64_t kref, vref;
            be(r->d + pos + i * (size_t)r->rsz, r->rsz, &kref);
            node *k = NULL, *v;
            if (type == 13) {
                be(r->d + pos + (cnt + i) * (size_t)r->rsz, r->rsz, &vref);
                k = parse(r, kref, depth + 1);
                if (!k || k->kind != K_STRING) { plist_free(k); plist_free(n); return NULL; }
                v = parse(r, vref, depth + 1);
            } else {
                v = parse(r, kref, depth + 1);
            }
            if (!v) { plist_free(k); plist_free(n); return NULL; }
            if (type == 13) { plist_dict_set_item(n, k->s, v); plist_free(k); }
            else plist_array_append_item(n, v);
        }
        return n;
    }
    default:
        return NULL;
    }
}

int plist_from_bin(const char *data, uint32_t length, plist_t *plist) {
    *plist = NULL;
    const uint8_t *d = (const uint8_t *)data;
    if (!d || length < 8 + 1 + 32 || length > MAX_PLIST || memcmp(d, "bplist00", 8)) return -1;
    const uint8_t *t = d + length - 32;
    rd_t r = { .d = d, .len = length };
    uint64_t count, top, table;
    r.osz = t[6];
    r.rsz = t[7];
    be(t + 8, 8, &count);
    be(t + 16, 8, &top);
    be(t + 24, 8, &table);
    if (r.osz < 1 || r.osz > 8 || r.rsz < 1 || r.rsz > 8 || !count || count > MAX_NODES || top >= count) return -1;
    if (table < 9 || table > length - 32 || (length - 32 - table) / (size_t)r.osz < count) return -1;
    r.count = (uint32_t)count;
    r.top = (uint32_t)top;
    r.table = (size_t)table;
    *plist = parse(&r, top, 0);
    return *plist ? 0 : -1;
}

/* ---- writing ------------------------------------------------------------- */

typedef struct { uint8_t *p; size_t n, cap; int bad; } buf_t;

static void put(buf_t *b, const void *d, size_t k) {
    if (b->bad) return;
    if (b->n + k > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + k) cap *= 2;
        uint8_t *p = realloc(b->p, cap);
        if (!p) { b->bad = 1; return; }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, d, k);
    b->n += k;
}

static void put_str(buf_t *b, const char *s) { put(b, s, strlen(s)); }

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void xml_text(buf_t *b, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '&') put_str(b, "&amp;");
        else if (s[i] == '<') put_str(b, "&lt;");
        else if (s[i] == '>') put_str(b, "&gt;");
        else put(b, s + i, 1);
    }
}

static void xml_node(buf_t *b, const node *p, int depth) {
    char t[64];
    for (int i = 0; i < depth; i++) put(b, "\t", 1);
    switch (p->kind) {
    case K_DICT:
        if (!p->n) { put_str(b, "<dict/>\n"); return; }
        put_str(b, "<dict>\n");
        for (size_t i = 0; i < p->n; i++) {
            for (int k = 0; k <= depth; k++) put(b, "\t", 1);
            put_str(b, "<key>");
            xml_text(b, p->key[i], strlen(p->key[i]));
            put_str(b, "</key>\n");
            xml_node(b, p->item[i], depth + 1);
        }
        for (int i = 0; i < depth; i++) put(b, "\t", 1);
        put_str(b, "</dict>\n");
        return;
    case K_ARRAY:
        if (!p->n) { put_str(b, "<array/>\n"); return; }
        put_str(b, "<array>\n");
        for (size_t i = 0; i < p->n; i++) xml_node(b, p->item[i], depth + 1);
        for (int i = 0; i < depth; i++) put(b, "\t", 1);
        put_str(b, "</array>\n");
        return;
    case K_STRING:
        put_str(b, "<string>");
        xml_text(b, p->s, p->len);
        put_str(b, "</string>\n");
        return;
    case K_UINT:
        snprintf(t, sizeof t, "<integer>%llu</integer>\n", (unsigned long long)p->u);
        put_str(b, t);
        return;
    case K_REAL:
        snprintf(t, sizeof t, "<real>%.17g</real>\n", p->r);
        put_str(b, t);
        return;
    case K_BOOL:
        put_str(b, p->u ? "<true/>\n" : "<false/>\n");
        return;
    default: {
        put_str(b, "<data>");
        for (size_t i = 0; i < p->len; i += 3) {
            uint32_t v = (uint32_t)(uint8_t)p->s[i] << 16 | (i + 1 < p->len ? (uint32_t)(uint8_t)p->s[i + 1] << 8 : 0) |
                         (i + 2 < p->len ? (uint8_t)p->s[i + 2] : 0);
            char q[4] = { B64[v >> 18 & 63], B64[v >> 12 & 63], i + 1 < p->len ? B64[v >> 6 & 63] : '=', i + 2 < p->len ? B64[v & 63] : '=' };
            put(b, q, 4);
        }
        put_str(b, "</data>\n");
    }
    }
}

void plist_to_xml(plist_t plist, char **out, uint32_t *length) {
    buf_t b = { 0 };
    *out = NULL;
    *length = 0;
    if (!plist) return;
    put_str(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                "<plist version=\"1.0\">\n");
    xml_node(&b, plist, 0);
    put_str(&b, "</plist>\n");
    if (b.bad || b.n >= UINT32_MAX) { free(b.p); return; }
    put(&b, "", 1);
    b.n--;
    *out = (char *)b.p;
    *length = (uint32_t)b.n;
}

typedef struct { buf_t b; size_t *off; uint32_t count; int rsz; int bad; } wr_t;

static uint32_t number(node *p, uint32_t *next) {
    p->idx = (*next)++;
    if (p->kind == K_DICT) {
        free(p->kidx);
        p->kidx = p->n ? malloc(p->n * sizeof *p->kidx) : NULL;
        if (p->n && !p->kidx) return 0;
        for (size_t i = 0; i < p->n; i++) p->kidx[i] = (*next)++;
    }
    if (p->kind == K_DICT || p->kind == K_ARRAY)
        for (size_t i = 0; i < p->n; i++) number(p->item[i], next);
    return p->idx;
}

static void put_be(buf_t *b, uint64_t v, int n) {
    uint8_t q[8];
    for (int i = 0; i < n; i++) q[i] = (uint8_t)(v >> 8 * (n - 1 - i));
    put(b, q, (size_t)n);
}

static void put_head(buf_t *b, unsigned type, size_t cnt) {
    if (cnt < 15) { uint8_t m = (uint8_t)(type << 4 | cnt); put(b, &m, 1); return; }
    uint8_t m = (uint8_t)(type << 4 | 15);
    put(b, &m, 1);
    if (cnt < 256) { put(b, "\x10", 1); put_be(b, cnt, 1); }
    else if (cnt < 65536) { put(b, "\x11", 1); put_be(b, cnt, 2); }
    else { put(b, "\x12", 1); put_be(b, cnt, 4); }
}

static void put_string(wr_t *w, const char *s, size_t n) {
    int ascii = 1;
    for (size_t i = 0; i < n; i++) ascii &= (uint8_t)s[i] < 0x80;
    if (ascii) { put_head(&w->b, 5, n); put(&w->b, s, n); return; }
    uint16_t *u = malloc(n * sizeof *u);
    if (!u) { w->bad = 1; return; }
    size_t k = 0;
    for (size_t i = 0; i < n;) {
        uint8_t c = (uint8_t)s[i];
        int len = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        uint32_t cp = len == 1 ? c : len == 2 ? c & 0x1f : len == 3 ? c & 0x0f : c & 0x07;
        if (i + (size_t)len > n) len = 1, cp = '?';
        for (int j = 1; j < len; j++) cp = cp << 6 | ((uint8_t)s[i + (size_t)j] & 63);
        i += (size_t)len;
        if (cp >= 0x10000) { cp -= 0x10000; u[k++] = (uint16_t)(0xd800 | cp >> 10); u[k++] = (uint16_t)(0xdc00 | (cp & 0x3ff)); }
        else u[k++] = (uint16_t)cp;
    }
    put_head(&w->b, 6, k);
    for (size_t i = 0; i < k; i++) put_be(&w->b, u[i], 2);
    free(u);
}

static void emit(wr_t *w, const node *p) {
    w->off[p->idx] = w->b.n;
    switch (p->kind) {
    case K_BOOL: put(&w->b, p->u ? "\x09" : "\x08", 1); break;
    case K_UINT:
        if (p->u <= 0xff) { put(&w->b, "\x10", 1); put_be(&w->b, p->u, 1); }
        else if (p->u <= 0xffff) { put(&w->b, "\x11", 1); put_be(&w->b, p->u, 2); }
        else if (p->u <= 0xffffffffu) { put(&w->b, "\x12", 1); put_be(&w->b, p->u, 4); }
        else { put(&w->b, "\x13", 1); put_be(&w->b, p->u, 8); }
        break;
    case K_REAL: {
        uint64_t v;
        memcpy(&v, &p->r, 8);
        put(&w->b, "\x23", 1);
        put_be(&w->b, v, 8);
        break;
    }
    case K_DATA: put_head(&w->b, 4, p->len); put(&w->b, p->s, p->len); break;
    case K_STRING: put_string(w, p->s, p->len); break;
    case K_ARRAY:
        put_head(&w->b, 10, p->n);
        for (size_t i = 0; i < p->n; i++) put_be(&w->b, p->item[i]->idx, w->rsz);
        break;
    default:
        put_head(&w->b, 13, p->n);
        for (size_t i = 0; i < p->n; i++) put_be(&w->b, p->kidx[i], w->rsz);
        for (size_t i = 0; i < p->n; i++) put_be(&w->b, p->item[i]->idx, w->rsz);
    }
    if (p->kind == K_DICT) {
        for (size_t i = 0; i < p->n; i++) {
            w->off[p->kidx[i]] = w->b.n;
            put_string(w, p->key[i], strlen(p->key[i]));
        }
    }
    if (p->kind == K_DICT || p->kind == K_ARRAY)
        for (size_t i = 0; i < p->n; i++) emit(w, p->item[i]);
}

void plist_to_bin(plist_t plist, char **out, uint32_t *length) {
    *out = NULL;
    *length = 0;
    if (!plist) return;
    uint32_t count = 0;
    number(plist, &count);
    wr_t w = { .count = count, .rsz = count < 256 ? 1 : count < 65536 ? 2 : 4 };
    w.off = calloc(count, sizeof *w.off);
    if (!w.off) return;
    put(&w.b, "bplist00", 8);
    emit(&w, plist);
    size_t table = w.b.n;
    int osz = table < 256 ? 1 : table < 65536 ? 2 : 4;
    for (uint32_t i = 0; i < count; i++) put_be(&w.b, w.off[i], osz);
    uint8_t trailer[32] = { 0 };
    trailer[6] = (uint8_t)osz;
    trailer[7] = (uint8_t)w.rsz;
    for (int i = 0; i < 8; i++) trailer[8 + i] = (uint8_t)((uint64_t)count >> 8 * (7 - i));
    for (int i = 0; i < 8; i++) trailer[24 + i] = (uint8_t)((uint64_t)table >> 8 * (7 - i));
    put(&w.b, trailer, 32);
    free(w.off);
    if (w.b.bad || w.bad || w.b.n >= UINT32_MAX) { free(w.b.p); return; }
    *out = (char *)w.b.p;
    *length = (uint32_t)w.b.n;
}
