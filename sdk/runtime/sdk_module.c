#include "papp_api_sbc.c"
#ifndef PAPP_CLOCK                                   /* papp_build.py --clock */
#define PAPP_CLOCK PAPP_CLOCK_AUTO
#endif
#ifndef PAPP_MENU                                    /* --menu */
#define PAPP_MENU 0
#endif
extern const papp_manifest_t __papp_manifest;
int papp_main(int, char **);
__attribute__((visibility("default"))) papp_module_t papp_module = {
    PAPP_MODULE_MAGIC, PAPP_MODULE_FMT, sizeof(__papp_imports)/sizeof(__papp_imports[0]),
    __papp_imports, &__papp_manifest, papp_main, PAPP_CLOCK, PAPP_MENU, {0} };
__attribute__((constructor(101))) static void bind(void) { papp_host_bind(&papp_module); }
const papp_if_gpu_t *papp_gpu(void) { return __papp_imports[18].iface; }
void papp_exit(int c){ extern void exit(int); exit(c); }
