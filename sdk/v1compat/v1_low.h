/* Included before every source of a game that keeps addresses in 32 bits ("low" in games.py): its memory comes from below 2 GB. */
#pragma once
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
void *v1_low_malloc(size_t n);
void *v1_low_calloc(size_t n, size_t each);
void *v1_low_realloc(void *p, size_t n);
void  v1_low_free(void *p);
char *v1_low_strdup(const char *s);
#undef strdup
#define malloc  v1_low_malloc
#define calloc  v1_low_calloc
#define realloc v1_low_realloc
#define free    v1_low_free
#define strdup  v1_low_strdup
/* What the launcher gives, too. papp.h may come after this: its declarations then become these. It is aligned to 16; more only mattered to the P4's DMA */
#define papp_alloc(n, where, align) v1_low_malloc(n)
#define papp_realloc v1_low_realloc
#define papp_free    v1_low_free
