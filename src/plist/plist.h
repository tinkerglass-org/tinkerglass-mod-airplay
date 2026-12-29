// SPDX-License-Identifier: AGPL-3.0-or-later
/* The part of libplist's API that the AirPlay code uses (names and argument types as in libplist 2.3):
 * dictionaries, arrays, strings, integers, reals, booleans and data; binary plists are read and written,
 * XML plists only written. Everything that comes from the network goes through plist_from_bin, which
 * checks every offset and bounds depth and size. */
#ifndef AP_PLIST_H
#define AP_PLIST_H
#include <stdint.h>

typedef void *plist_t;

plist_t plist_new_dict(void);
plist_t plist_new_array(void);
plist_t plist_new_string(const char *val);
plist_t plist_new_uint(uint64_t val);
plist_t plist_new_real(double val);
plist_t plist_new_bool(uint8_t val);
plist_t plist_new_data(const char *val, uint64_t length);

/* The dictionary or array takes the item; a key that is there already is replaced. */
void plist_dict_set_item(plist_t node, const char *key, plist_t item);
plist_t plist_dict_get_item(plist_t node, const char *key);
void plist_array_append_item(plist_t node, plist_t item);
plist_t plist_array_get_item(plist_t node, uint32_t n);
uint32_t plist_array_get_size(plist_t node);

/* The *_val functions leave a number untouched and set a pointer to NULL when node is not of that kind. */
void plist_get_string_val(plist_t node, char **val);
void plist_get_uint_val(plist_t node, uint64_t *val);
void plist_get_real_val(plist_t node, double *val);
void plist_get_bool_val(plist_t node, uint8_t *val);
void plist_get_data_val(plist_t node, char **val, uint64_t *length);
const char *plist_get_data_ptr(plist_t node, uint64_t *length);

/* the kind of a node (NULL is none of them) */
int plist_is_array(plist_t node);
int plist_is_dict(plist_t node);
int plist_is_string(plist_t node);
int plist_is_data(plist_t node);
#define PLIST_IS_ARRAY(n) plist_is_array(n)
#define PLIST_IS_DICT(n) plist_is_dict(n)
#define PLIST_IS_STRING(n) plist_is_string(n)
#define PLIST_IS_DATA(n) plist_is_data(n)

/* 0 when parsed; *plist is NULL otherwise. */
int plist_from_bin(const char *data, uint32_t length, plist_t *plist);
void plist_to_xml(plist_t plist, char **plist_xml, uint32_t *length);
void plist_to_bin(plist_t plist, char **plist_bin, uint32_t *length);

void plist_free(plist_t plist);
void plist_mem_free(void *ptr);

#endif
