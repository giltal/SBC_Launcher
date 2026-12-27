/* Duke Nukem 3D: names its papp_syscalls.c has, called without a declaration. An undeclared function gives back an int: half an address. */
#pragma once
#include "v1_low.h"
#define kkmalloc(n) malloc(n)
#define kmalloc(n)  malloc(n)
#define kkfree(p)   free(p)
#define kfree(p)    free(p)
#define heap_caps_print_heap_info(caps) ((void)0)
void v1_duke3d_pad(void *state);       /* v1_duke3d_pad.c, called after each reading of the pad */
