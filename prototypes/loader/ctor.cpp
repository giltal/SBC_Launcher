#include "papp/papp.h"
#include "papp_abi_sbc.h"
extern "C" const papp_if_gpu_t *papp_gpu(void);
extern "C" { extern const papp_manifest_t __papp_manifest; __attribute__((section(".papp_manifest"),used)) const papp_manifest_t __papp_manifest={PAPP_MANIFEST_MAGIC,PAPP_SDK_VERSION,"test.ctor","Ctor","1.0.0",0,0,{0}}; }
struct Early { int64_t t; Early():t(papp_time_us()){} };          // uses the ABI before main
static Early early;
extern "C" int papp_main(int,char**){ auto*g=papp_gpu(); if(!g||!early.t)return 9; papp_gpu_info_t i; g->info(&i);
 auto cc=(void(*)(float,float,float,float))g->get_proc("glClearColor"); auto cl=(void(*)(unsigned))g->get_proc("glClear"); cc(0,0,0,1); cl(0x4000); papp_log("ctor ran at %s, GPU \"%s\", ES2 %d GL21 %d\n",early.t?"bind time":"?",i.renderer,PAPP_GL_HAS(&i,PAPP_GL_ES2),PAPP_GL_HAS(&i,PAPP_GL_21)); return 0;}
