// SPDX-License-Identifier: AGPL-3.0-or-later
/* The crypto.h interface of the AirPlay code (src/uxplay/crypto.h: AES-CTR and CBC, X25519, AES-GCM, Ed25519,
 * SHA-512, MD5, base64) on the EVP functions of ossl.h. The pairing key is a raw 32 byte Ed25519 seed in its own
 * file. */
#include "crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>

/* ---- AES ----------------------------------------------------------------------------------------- */

struct aes_ctx_s {
    EVP_CIPHER_CTX *ctx;
    uint8_t key[AES_128_BLOCK_SIZE], iv[AES_128_BLOCK_SIZE];
    aes_direction_t dir;
    int cbc;
    unsigned long pos;
};

static int aes_start(aes_ctx_t *c) {
    const EVP_CIPHER *mode = c->cbc ? EVP_aes_128_cbc() : EVP_aes_128_ctr();
    int ok = c->dir == AES_ENCRYPT ? EVP_EncryptInit_ex(c->ctx, mode, NULL, c->key, c->iv)
                                   : EVP_DecryptInit_ex(c->ctx, mode, NULL, c->key, c->iv);
    if (ok == 1 && c->cbc) EVP_CIPHER_CTX_set_padding(c->ctx, 0);
    c->pos = 0;
    return ok == 1 ? 0 : -1;
}

static aes_ctx_t *aes_new(const uint8_t *key, const uint8_t *iv, aes_direction_t dir, int cbc) {
    aes_ctx_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->ctx = EVP_CIPHER_CTX_new();
    memcpy(c->key, key, sizeof c->key);
    memcpy(c->iv, iv, sizeof c->iv);
    c->dir = dir;
    c->cbc = cbc;
    if (!c->ctx || aes_start(c) < 0) {
        if (c->ctx) EVP_CIPHER_CTX_free(c->ctx);
        free(c);
        return NULL;
    }
    return c;
}

static void aes_free(aes_ctx_t *c) {
    if (!c) return;
    EVP_CIPHER_CTX_free(c->ctx);
    OPENSSL_cleanse(c, sizeof *c);
    free(c);
}

static void aes_update(aes_ctx_t *c, const uint8_t *in, uint8_t *out, int len) {
    int n = 0;
    if (c->dir == AES_ENCRYPT) EVP_EncryptUpdate(c->ctx, out, &n, in, len);
    else EVP_DecryptUpdate(c->ctx, out, &n, in, len);
    c->pos += (unsigned long)len;
}

aes_ctx_t *aes_ctr_init(const uint8_t *key, const uint8_t *iv) { return aes_new(key, iv, AES_ENCRYPT, 0); }
void aes_ctr_reset(aes_ctx_t *c) { aes_start(c); }
void aes_ctr_encrypt(aes_ctx_t *c, const uint8_t *in, uint8_t *out, int len) { aes_update(c, in, out, len); }
void aes_ctr_decrypt(aes_ctx_t *c, const uint8_t *in, uint8_t *out, int len) { aes_update(c, in, out, len); }   /* CTR is its own inverse */

/* The next byte of the stream starts a new block: what is left of the current one is used up. */
void aes_ctr_start_fresh_block(aes_ctx_t *c) {
    unsigned rest = (unsigned)(c->pos % AES_128_BLOCK_SIZE);
    if (!rest) return;
    uint8_t skip[AES_128_BLOCK_SIZE] = { 0 }, sink[AES_128_BLOCK_SIZE];
    aes_update(c, skip, sink, (int)(AES_128_BLOCK_SIZE - rest));
}

void aes_ctr_destroy(aes_ctx_t *c) { aes_free(c); }

aes_ctx_t *aes_cbc_init(const uint8_t *key, const uint8_t *iv, aes_direction_t dir) { return aes_new(key, iv, dir, 1); }
void aes_cbc_reset(aes_ctx_t *c) { aes_start(c); }
void aes_cbc_encrypt(aes_ctx_t *c, const uint8_t *in, uint8_t *out, int len) { aes_update(c, in, out, len); }
void aes_cbc_decrypt(aes_ctx_t *c, const uint8_t *in, uint8_t *out, int len) { aes_update(c, in, out, len); }
void aes_cbc_destroy(aes_ctx_t *c) { aes_free(c); }

/* ---- random, base64 --------------------------------------------------------------------------------- */

int get_random_bytes(unsigned char *buf, int num) { return num > 0 ? RAND_bytes(buf, (size_t)num) : 0; }

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void pk_to_base64(const unsigned char *pk, int pk_len, char *out, int len) {
    int o = 0;
    for (int i = 0; i < pk_len; i += 3) {
        uint32_t v = (uint32_t)pk[i] << 16 | (i + 1 < pk_len ? (uint32_t)pk[i + 1] << 8 : 0) | (i + 2 < pk_len ? pk[i + 2] : 0);
        if (o + 4 >= len) break;
        out[o++] = B64[v >> 18 & 63];
        out[o++] = B64[v >> 12 & 63];
        out[o++] = i + 1 < pk_len ? B64[v >> 6 & 63] : '=';
        out[o++] = i + 2 < pk_len ? B64[v & 63] : '=';
    }
    if (o < len) out[o] = 0;
}

/* The decoded size, or -1 when the text is not base64 or does not fit. Padding is optional; spaces and line breaks are skipped. */
int airplay_b64_decode(const char *in, unsigned char *out, size_t cap) {
    if (!in) return -1;
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (; *in; in++) {
        if (*in == '=' || *in == '\n' || *in == '\r' || *in == ' ') continue;
        const char *p = memchr(B64, *in, 64);
        if (!p) return -1;
        acc = acc << 6 | (uint32_t)(p - B64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= cap) return -1;
            out[n++] = (uint8_t)(acc >> bits);
        }
    }
    return (int)n;
}

/* ---- X25519 --------------------------------------------------------------------------------------------- */

struct x25519_key_s { EVP_PKEY *pkey; };

static x25519_key_t *x25519_wrap(EVP_PKEY *pkey) {
    if (!pkey) return NULL;
    x25519_key_t *k = calloc(1, sizeof *k);
    if (!k) { EVP_PKEY_free(pkey); return NULL; }
    k->pkey = pkey;
    return k;
}

x25519_key_t *x25519_key_generate(void) {
    EVP_PKEY *pkey = NULL;
    EVP_PKEY_CTX *c = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, NULL);
    if (c && EVP_PKEY_keygen_init(c) == 1 && EVP_PKEY_keygen(c, &pkey) != 1) pkey = NULL;
    if (c) EVP_PKEY_CTX_free(c);
    return x25519_wrap(pkey);
}

x25519_key_t *x25519_key_from_raw(const unsigned char data[X25519_KEY_SIZE]) {
    return x25519_wrap(EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, data, X25519_KEY_SIZE));
}

void x25519_key_get_raw(unsigned char data[X25519_KEY_SIZE], const x25519_key_t *key) {
    size_t n = X25519_KEY_SIZE;
    if (EVP_PKEY_get_raw_public_key(key->pkey, data, &n) != 1) memset(data, 0, X25519_KEY_SIZE);
}

void x25519_key_destroy(x25519_key_t *key) {
    if (!key) return;
    EVP_PKEY_free(key->pkey);
    free(key);
}

void x25519_derive_secret(unsigned char secret[X25519_KEY_SIZE], const x25519_key_t *ours, const x25519_key_t *theirs) {
    size_t n = X25519_KEY_SIZE;
    EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(ours->pkey, NULL);
    int ok = c && EVP_PKEY_derive_init(c) == 1 && EVP_PKEY_derive_set_peer(c, theirs->pkey) == 1 && EVP_PKEY_derive(c, secret, &n) == 1;
    if (c) EVP_PKEY_CTX_free(c);
    if (!ok) memset(secret, 0, X25519_KEY_SIZE);
}

/* ---- AES-GCM -------------------------------------------------------------------------------------------- */

#define GCM_IV 12
#define GCM_TAG 16

int gcm_encrypt(const unsigned char *plaintext, int plaintext_len, unsigned char *ciphertext,
                unsigned char *key, unsigned char *iv, unsigned char *tag) {
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    int n = 0, total = -1, fin = 0;
    if (!c) return -1;
    if (EVP_EncryptInit_ex(c, EVP_aes_128_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, GCM_IV, NULL) == 1 &&
        EVP_EncryptInit_ex(c, NULL, NULL, key, iv) == 1 &&
        EVP_EncryptUpdate(c, ciphertext, &n, plaintext, plaintext_len) == 1 &&
        EVP_EncryptFinal_ex(c, ciphertext + n, &fin) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, GCM_TAG, tag) == 1)
        total = n + fin;
    EVP_CIPHER_CTX_free(c);
    return total;
}

/* the plaintext's size, or -1 when the tag does not match */
int gcm_decrypt(unsigned char *ciphertext, int ciphertext_len, unsigned char *plaintext,
                unsigned char *key, unsigned char *iv, unsigned char *tag) {
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    int n = 0, total = -1, fin = 0;
    if (!c) return -1;
    if (EVP_DecryptInit_ex(c, EVP_aes_128_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, GCM_IV, NULL) == 1 &&
        EVP_DecryptInit_ex(c, NULL, NULL, key, iv) == 1 &&
        EVP_DecryptUpdate(c, plaintext, &n, ciphertext, ciphertext_len) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, GCM_TAG, tag) == 1 &&
        EVP_DecryptFinal_ex(c, plaintext + n, &fin) > 0)
        total = n + fin;
    EVP_CIPHER_CTX_free(c);
    return total;
}

/* ---- Ed25519 -------------------------------------------------------------------------------------------- */

struct ed25519_key_s { EVP_PKEY *pkey; };

static ed25519_key_t *ed_wrap(EVP_PKEY *pkey) {
    if (!pkey) return NULL;
    ed25519_key_t *k = calloc(1, sizeof *k);
    if (!k) { EVP_PKEY_free(pkey); return NULL; }
    k->pkey = pkey;
    return k;
}

/* The key is the seed in keyfile; a missing file makes a new seed (*result 1). A file that is not a seed is an error
 * (NULL): a key is never replaced. */
ed25519_key_t *ed25519_key_generate(const char *device_id, const char *keyfile, int *result) {
    (void)device_id;
    unsigned char seed[ED25519_KEY_SIZE];
    *result = 0;
    int fd = open(keyfile, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, seed, sizeof seed);
        char extra;
        int ok = n == (ssize_t)sizeof seed && read(fd, &extra, 1) == 0;
        close(fd);
        if (!ok) return NULL;
    } else if (errno == ENOENT) {
        if (RAND_bytes(seed, sizeof seed) != 1) return NULL;
        fd = open(keyfile, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0) return NULL;
        int ok = write(fd, seed, sizeof seed) == (ssize_t)sizeof seed;
        if (close(fd) < 0) ok = 0;
        if (!ok) { unlink(keyfile); return NULL; }
        *result = 1;
    } else {
        return NULL;
    }
    ed25519_key_t *k = ed_wrap(EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, sizeof seed));
    OPENSSL_cleanse(seed, sizeof seed);
    return k;
}

ed25519_key_t *ed25519_key_from_raw(const unsigned char data[ED25519_KEY_SIZE]) {
    return ed_wrap(EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, data, ED25519_KEY_SIZE));
}

void ed25519_key_get_raw(unsigned char data[ED25519_KEY_SIZE], const ed25519_key_t *key) {
    size_t n = ED25519_KEY_SIZE;
    if (EVP_PKEY_get_raw_public_key(key->pkey, data, &n) != 1) memset(data, 0, ED25519_KEY_SIZE);
}

ed25519_key_t *ed25519_key_copy(const ed25519_key_t *key) {
    if (!key || EVP_PKEY_up_ref(key->pkey) != 1) return NULL;
    return ed_wrap(key->pkey);
}

void ed25519_key_destroy(ed25519_key_t *key) {
    if (!key) return;
    EVP_PKEY_free(key->pkey);
    free(key);
}

void ed25519_sign(unsigned char *signature, size_t signature_len, const unsigned char *data, size_t data_len, const ed25519_key_t *key) {
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    size_t n = signature_len;
    if (!c || EVP_DigestSignInit(c, NULL, NULL, NULL, key->pkey) != 1 || EVP_DigestSign(c, signature, &n, data, data_len) != 1)
        memset(signature, 0, signature_len);
    if (c) EVP_MD_CTX_free(c);
}

int ed25519_verify(const unsigned char *signature, size_t signature_len, const unsigned char *data, size_t data_len, const ed25519_key_t *key) {
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    int ok = c && EVP_DigestVerifyInit(c, NULL, NULL, NULL, key->pkey) == 1 &&
             EVP_DigestVerify(c, signature, signature_len, data, data_len) == 1;
    if (c) EVP_MD_CTX_free(c);
    return ok ? 1 : 0;
}

/* ---- SHA-512, MD5 ----------------------------------------------------------------------------------------- */

struct sha_ctx_s { EVP_MD_CTX *ctx; };
struct md5_ctx_s { EVP_MD_CTX *ctx; };

static EVP_MD_CTX *digest_new(const EVP_MD *md) {
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    if (c && EVP_DigestInit_ex(c, md, NULL) != 1) { EVP_MD_CTX_free(c); c = NULL; }
    return c;
}

static void digest_final(EVP_MD_CTX *c, uint8_t *out, unsigned *len) {
    unsigned n = 0;
    EVP_DigestFinal_ex(c, out, len ? len : &n);
}

sha_ctx_t *sha_init() {
    sha_ctx_t *s = calloc(1, sizeof *s);
    if (s && !(s->ctx = digest_new(EVP_sha512()))) { free(s); s = NULL; }
    return s;
}
void sha_update(sha_ctx_t *s, const uint8_t *in, int len) { EVP_DigestUpdate(s->ctx, in, (size_t)len); }
void sha_final(sha_ctx_t *s, uint8_t *out, unsigned int *len) { digest_final(s->ctx, out, len); }
void sha_reset(sha_ctx_t *s) { EVP_MD_CTX_reset(s->ctx); EVP_DigestInit_ex(s->ctx, EVP_sha512(), NULL); }
void sha_destroy(sha_ctx_t *s) { if (s) { EVP_MD_CTX_free(s->ctx); free(s); } }

md5_ctx_t *md5_init() {
    md5_ctx_t *s = calloc(1, sizeof *s);
    if (s && !(s->ctx = digest_new(EVP_md5()))) { free(s); s = NULL; }
    return s;
}
void md5_update(md5_ctx_t *s, const uint8_t *in, int len) { EVP_DigestUpdate(s->ctx, in, (size_t)len); }
void md5_final(md5_ctx_t *s, uint8_t *out, unsigned int *len) { digest_final(s->ctx, out, len); }
void md5_reset(md5_ctx_t *s) { EVP_MD_CTX_reset(s->ctx); EVP_DigestInit_ex(s->ctx, EVP_md5(), NULL); }
void md5_destroy(md5_ctx_t *s) { if (s) { EVP_MD_CTX_free(s->ctx); free(s); } }

/* the MD5 of the string as 32 lowercase hex digits (the caller frees it), NULL on failure */
char *get_md5(char *string) {
    md5_ctx_t *c = md5_init();
    uint8_t h[16];
    unsigned n = 0;
    if (!c) return NULL;
    md5_update(c, (const uint8_t *)string, (int)strlen(string));
    md5_final(c, h, &n);
    md5_destroy(c);
    char *hex = calloc(33, 1);
    if (!hex || n != 16) { free(hex); return NULL; }
    for (int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
    return hex;
}
