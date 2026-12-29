// SPDX-License-Identifier: AGPL-3.0-or-later
/* The part of OpenSSL's API that the AirPlay code (src/uxplay, src/crypto.c) uses, with OpenSSL's names.
 * A mod may link only libc, libdl, libm and liblog, so none of it is linked: ossl.c defines each function
 * as a stub that calls the one of the same name in the firmware's own libcrypto.so (Android's BoringSSL),
 * loaded with dlopen on first use. `airplay probe` says whether that library is there and has every
 * function. Only what BoringSSL and OpenSSL 1.1 share is declared; the numbers of the key types are
 * BoringSSL's (NID_X25519 and NID_ED25519), and where the two differ in a parameter's width (size_t in
 * BoringSSL, int in OpenSSL 1.1: BN_bin2bn, HMAC, RAND_bytes) the declaration is BoringSSL's. */
#ifndef AP_OSSL_H
#define AP_OSSL_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct bignum_st BIGNUM;
typedef struct bignum_ctx BN_CTX;
typedef struct env_md_st EVP_MD;
typedef struct env_md_ctx_st EVP_MD_CTX;
typedef struct evp_cipher_st EVP_CIPHER;
typedef struct evp_cipher_ctx_st EVP_CIPHER_CTX;
typedef struct evp_pkey_st EVP_PKEY;
typedef struct evp_pkey_ctx_st EVP_PKEY_CTX;
typedef struct engine_st ENGINE;

#define EVP_PKEY_X25519 948
#define EVP_PKEY_ED25519 949
#define EVP_CTRL_GCM_SET_IVLEN 0x9
#define EVP_CTRL_GCM_GET_TAG 0x10
#define EVP_CTRL_GCM_SET_TAG 0x11

#define SHA_DIGEST_LENGTH 20
#define SHA224_DIGEST_LENGTH 28
#define SHA256_DIGEST_LENGTH 32
#define SHA384_DIGEST_LENGTH 48
#define SHA512_DIGEST_LENGTH 64

/* every function: result, name, parameters, arguments (V: no result) */
#define OSSL_FUNCTIONS(F, V) \
    F(BIGNUM *, BN_new, (void), ()) \
    V(BN_free, (BIGNUM *a), (a)) \
    F(BIGNUM *, BN_bin2bn, (const unsigned char *s, size_t len, BIGNUM *ret), (s, len, ret)) \
    F(int, BN_bn2bin, (const BIGNUM *a, unsigned char *to), (a, to)) \
    F(int, BN_num_bits, (const BIGNUM *a), (a)) \
    F(int, BN_hex2bn, (BIGNUM **a, const char *str), (a, str)) \
    F(int, BN_is_zero, (const BIGNUM *a), (a)) \
    F(int, BN_add, (BIGNUM *r, const BIGNUM *a, const BIGNUM *b), (r, a, b)) \
    F(int, BN_sub, (BIGNUM *r, const BIGNUM *a, const BIGNUM *b), (r, a, b)) \
    F(int, BN_mul, (BIGNUM *r, const BIGNUM *a, const BIGNUM *b, BN_CTX *ctx), (r, a, b, ctx)) \
    F(int, BN_div, (BIGNUM *dv, BIGNUM *rem, const BIGNUM *a, const BIGNUM *d, BN_CTX *ctx), (dv, rem, a, d, ctx)) \
    F(int, BN_mod_add, (BIGNUM *r, const BIGNUM *a, const BIGNUM *b, const BIGNUM *m, BN_CTX *ctx), (r, a, b, m, ctx)) \
    F(int, BN_mod_mul, (BIGNUM *r, const BIGNUM *a, const BIGNUM *b, const BIGNUM *m, BN_CTX *ctx), (r, a, b, m, ctx)) \
    F(int, BN_mod_exp, (BIGNUM *r, const BIGNUM *a, const BIGNUM *p, const BIGNUM *m, BN_CTX *ctx), (r, a, p, m, ctx)) \
    F(int, BN_rand, (BIGNUM *rnd, int bits, int top, int bottom), (rnd, bits, top, bottom)) \
    F(BN_CTX *, BN_CTX_new, (void), ()) \
    V(BN_CTX_free, (BN_CTX *c), (c)) \
    F(EVP_MD_CTX *, EVP_MD_CTX_new, (void), ()) \
    V(EVP_MD_CTX_free, (EVP_MD_CTX *c), (c)) \
    F(int, EVP_MD_CTX_reset, (EVP_MD_CTX *c), (c)) \
    F(int, EVP_DigestInit_ex, (EVP_MD_CTX *c, const EVP_MD *t, ENGINE *e), (c, t, e)) \
    F(int, EVP_DigestUpdate, (EVP_MD_CTX *c, const void *d, size_t n), (c, d, n)) \
    F(int, EVP_DigestFinal_ex, (EVP_MD_CTX *c, unsigned char *md, unsigned int *s), (c, md, s)) \
    F(const EVP_MD *, EVP_md5, (void), ()) \
    F(const EVP_MD *, EVP_sha1, (void), ()) \
    F(const EVP_MD *, EVP_sha224, (void), ()) \
    F(const EVP_MD *, EVP_sha256, (void), ()) \
    F(const EVP_MD *, EVP_sha384, (void), ()) \
    F(const EVP_MD *, EVP_sha512, (void), ()) \
    F(EVP_CIPHER_CTX *, EVP_CIPHER_CTX_new, (void), ()) \
    V(EVP_CIPHER_CTX_free, (EVP_CIPHER_CTX *c), (c)) \
    F(int, EVP_CIPHER_CTX_set_padding, (EVP_CIPHER_CTX *c, int pad), (c, pad)) \
    F(int, EVP_CIPHER_CTX_ctrl, (EVP_CIPHER_CTX *c, int type, int arg, void *ptr), (c, type, arg, ptr)) \
    F(const EVP_CIPHER *, EVP_aes_128_ecb, (void), ()) \
    F(const EVP_CIPHER *, EVP_aes_128_cbc, (void), ()) \
    F(const EVP_CIPHER *, EVP_aes_128_ctr, (void), ()) \
    F(const EVP_CIPHER *, EVP_aes_128_gcm, (void), ()) \
    F(int, EVP_EncryptInit_ex, (EVP_CIPHER_CTX *c, const EVP_CIPHER *t, ENGINE *e, const unsigned char *key, const unsigned char *iv), (c, t, e, key, iv)) \
    F(int, EVP_EncryptUpdate, (EVP_CIPHER_CTX *c, unsigned char *out, int *outl, const unsigned char *in, int inl), (c, out, outl, in, inl)) \
    F(int, EVP_EncryptFinal_ex, (EVP_CIPHER_CTX *c, unsigned char *out, int *outl), (c, out, outl)) \
    F(int, EVP_DecryptInit_ex, (EVP_CIPHER_CTX *c, const EVP_CIPHER *t, ENGINE *e, const unsigned char *key, const unsigned char *iv), (c, t, e, key, iv)) \
    F(int, EVP_DecryptUpdate, (EVP_CIPHER_CTX *c, unsigned char *out, int *outl, const unsigned char *in, int inl), (c, out, outl, in, inl)) \
    F(int, EVP_DecryptFinal_ex, (EVP_CIPHER_CTX *c, unsigned char *out, int *outl), (c, out, outl)) \
    F(EVP_PKEY_CTX *, EVP_PKEY_CTX_new_id, (int id, ENGINE *e), (id, e)) \
    F(EVP_PKEY_CTX *, EVP_PKEY_CTX_new, (EVP_PKEY *pkey, ENGINE *e), (pkey, e)) \
    V(EVP_PKEY_CTX_free, (EVP_PKEY_CTX *c), (c)) \
    F(int, EVP_PKEY_keygen_init, (EVP_PKEY_CTX *c), (c)) \
    F(int, EVP_PKEY_keygen, (EVP_PKEY_CTX *c, EVP_PKEY **ppkey), (c, ppkey)) \
    F(EVP_PKEY *, EVP_PKEY_new_raw_public_key, (int type, ENGINE *e, const unsigned char *key, size_t len), (type, e, key, len)) \
    F(EVP_PKEY *, EVP_PKEY_new_raw_private_key, (int type, ENGINE *e, const unsigned char *key, size_t len), (type, e, key, len)) \
    F(int, EVP_PKEY_get_raw_public_key, (const EVP_PKEY *pkey, unsigned char *pub, size_t *len), (pkey, pub, len)) \
    V(EVP_PKEY_free, (EVP_PKEY *k), (k)) \
    F(int, EVP_PKEY_up_ref, (EVP_PKEY *k), (k)) \
    F(int, EVP_PKEY_derive_init, (EVP_PKEY_CTX *c), (c)) \
    F(int, EVP_PKEY_derive_set_peer, (EVP_PKEY_CTX *c, EVP_PKEY *peer), (c, peer)) \
    F(int, EVP_PKEY_derive, (EVP_PKEY_CTX *c, unsigned char *key, size_t *keylen), (c, key, keylen)) \
    F(int, EVP_DigestSignInit, (EVP_MD_CTX *c, EVP_PKEY_CTX **pctx, const EVP_MD *t, ENGINE *e, EVP_PKEY *pkey), (c, pctx, t, e, pkey)) \
    F(int, EVP_DigestSign, (EVP_MD_CTX *c, unsigned char *sig, size_t *siglen, const unsigned char *tbs, size_t tbslen), (c, sig, siglen, tbs, tbslen)) \
    F(int, EVP_DigestVerifyInit, (EVP_MD_CTX *c, EVP_PKEY_CTX **pctx, const EVP_MD *t, ENGINE *e, EVP_PKEY *pkey), (c, pctx, t, e, pkey)) \
    F(int, EVP_DigestVerify, (EVP_MD_CTX *c, const unsigned char *sig, size_t siglen, const unsigned char *tbs, size_t tbslen), (c, sig, siglen, tbs, tbslen)) \
    F(unsigned char *, HMAC, (const EVP_MD *md, const void *key, size_t key_len, const unsigned char *d, size_t n, unsigned char *out, unsigned int *out_len), (md, key, key_len, d, n, out, out_len)) \
    F(unsigned char *, SHA1, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md)) \
    F(unsigned char *, SHA224, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md)) \
    F(unsigned char *, SHA256, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md)) \
    F(unsigned char *, SHA384, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md)) \
    F(unsigned char *, SHA512, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md)) \
    F(int, RAND_bytes, (unsigned char *buf, size_t num), (buf, num)) \
    F(unsigned long, ERR_get_error, (void), ()) \
    F(char *, ERR_error_string, (unsigned long e, char *buf), (e, buf)) \
    V(OPENSSL_cleanse, (void *ptr, size_t len), (ptr, len)) \
    F(int, CRYPTO_memcmp, (const void *a, const void *b, size_t len), (a, b, len))

#define OSSL_DECLARE_F(ret, name, params, args) ret name params;
#define OSSL_DECLARE_V(name, params, args) void name params;
OSSL_FUNCTIONS(OSSL_DECLARE_F, OSSL_DECLARE_V)

/* OpenSSL has these as macros, BoringSSL as functions: the same here for both */
#define BN_mod(rem, a, d, ctx) BN_div(NULL, (rem), (a), (d), (ctx))
static inline int BN_num_bytes(const BIGNUM *a) { return (BN_num_bits(a) + 7) / 8; }
static inline void RAND_seed(const void *buf, int num) { (void)buf; (void)num; }   /* the library seeds itself */

/* Loads libcrypto.so; 1 when it is there and has every function above, else 0 and `why` says what is missing. */
int ossl_load(char *why, size_t n);
/* Lists on out each candidate library, whether it loads and which functions it lacks; 0 when one is complete. */
int ossl_probe(FILE *out);

#endif
