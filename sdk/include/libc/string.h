/* <string.h> plus what the P4's C library has and glibc 2.36 has not. Found before the system's own. */
#pragma once
#include_next <string.h>
#ifdef __cplusplus
extern "C" {
#endif
size_t strlcpy(char *dst, const char *src, size_t size);
size_t strlcat(char *dst, const char *src, size_t size);
#ifdef __cplusplus
}
#endif
