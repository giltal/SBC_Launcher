/* The P4's RetroESP32 v1 games (Doom, Quake, Duke 3D, OpenTyrian) on Linux. Their own papp_syscalls.c puts
 * the P4's C library on top of the launcher; here glibc does all of that, so this small file replaces it. */
#include "papp/papp.h"
#include <stdlib.h>

void papp_cleanup_fds(void) {}                                 /* the process ends: files and memory go with it */
void papp_cleanup_heap(void) {}
void *heap_caps_malloc(size_t n, uint32_t caps) { (void)caps; return malloc(n); }
void heap_caps_free(void *p) { free(p); }
