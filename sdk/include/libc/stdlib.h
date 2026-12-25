/* <stdlib.h> plus what the P4's C library has and glibc has not. Found before the system's own. */
#pragma once
#include_next <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif
char *itoa(int value, char *str, int base);
char *utoa(unsigned value, char *str, int base);
#ifdef __cplusplus
}
#endif
