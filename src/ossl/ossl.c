// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ossl.h"

#include <dlfcn.h>
#include <pthread.h>
#include <string.h>

static const char *const LIBS[] = {
    "libcrypto.so",
    "/system/lib64/libcrypto.so",
    "/apex/com.android.conscrypt/lib64/libcrypto.so",
    "/vendor/lib64/libcrypto.so",
};
#define NLIBS (sizeof LIBS / sizeof *LIBS)

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static void *g_lib;

/* the first candidate that loads and has every function; the handle stays open for the life of the process */
static void *library(void) {
    pthread_mutex_lock(&g_mu);
    if (!g_lib) {
        for (size_t i = 0; i < NLIBS && !g_lib; i++) {
            void *h = dlopen(LIBS[i], RTLD_NOW | RTLD_LOCAL);
            if (!h) continue;
#define OSSL_CHECK_F(ret, name, params, args) if (!dlsym(h, #name)) { dlclose(h); continue; }
#define OSSL_CHECK_V(name, params, args) if (!dlsym(h, #name)) { dlclose(h); continue; }
            /* a `continue` inside the macros goes on with the next candidate */
            OSSL_FUNCTIONS(OSSL_CHECK_F, OSSL_CHECK_V)
            g_lib = h;
        }
    }
    void *l = g_lib;
    pthread_mutex_unlock(&g_mu);
    return l;
}

/* Called before the first use: a stub whose function is missing returns 0 or NULL, which the callers
 * treat as a failure; ossl_load tells the receiver at start so that it never gets there. */
#define OSSL_DEFINE_F(ret, name, params, args) \
    ret name params { \
        static ret (*f) params; \
        if (!f) { void *l = library(); if (l) *(void **)&f = dlsym(l, #name); } \
        return f ? f args : (ret)0; \
    }
#define OSSL_DEFINE_V(name, params, args) \
    void name params { \
        static void (*f) params; \
        if (!f) { void *l = library(); if (l) *(void **)&f = dlsym(l, #name); } \
        if (f) f args; \
    }
OSSL_FUNCTIONS(OSSL_DEFINE_F, OSSL_DEFINE_V)

int ossl_load(char *why, size_t n) {
    if (library()) return 1;
    snprintf(why, n, "no libcrypto.so with every function the receiver needs (run `airplay probe`)");
    return 0;
}

int ossl_probe(FILE *out) {
    int complete = 0;
    for (size_t i = 0; i < NLIBS; i++) {
        void *h = dlopen(LIBS[i], RTLD_NOW | RTLD_LOCAL);
        if (!h) { fprintf(out, "%s: not loaded (%s)\n", LIBS[i], dlerror()); continue; }
        int missing = 0;
#define OSSL_LIST_F(ret, name, params, args) if (!dlsym(h, #name)) { fprintf(out, "%s: missing %s\n", LIBS[i], #name); missing++; }
#define OSSL_LIST_V(name, params, args) if (!dlsym(h, #name)) { fprintf(out, "%s: missing %s\n", LIBS[i], #name); missing++; }
        OSSL_FUNCTIONS(OSSL_LIST_F, OSSL_LIST_V)
        fprintf(out, "%s: %s\n", LIBS[i], missing ? "incomplete" : "complete");
        complete |= !missing;
        dlclose(h);
    }
    return complete ? 0 : 1;
}
