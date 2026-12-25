/* Put before every source of an app: its main() becomes papp_main(), which the module record points to.
 * And the types that the P4's C library brings in with every header. */
#ifndef __ASSEMBLER__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE       /* the whole C library: an app that asks for it later would be too late */
#endif
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" int papp_main(int argc, char **argv);
#else
int papp_main();          /* main(void) is fine too */
#endif
#endif
