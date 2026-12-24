#define _GNU_SOURCE
#include "papp_abi.h"
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
_Static_assert(sizeof(papp_cpu_t)==8,"cpu");_Static_assert(sizeof(papp_cpu_info_t)==144,"info");
static int kcpu[PAPP_MAX_CPUS];
static long rd(const char*r,int c,const char*n){char p[200];snprintf(p,200,"%s/cpu%d/%s",r,c,n);FILE*f=fopen(p,"r");long v=-1;if(f){if(fscanf(f,"%li",&v)!=1)v=-1;fclose(f);}return v;}
static int speed(const papp_cpu_t*c){return c->capacity;}
int cpu_scan(const char*root,papp_cpu_info_t*o){memset(o,0,sizeof*o);long cap,mhz,midr,max=0;
 for(int c=0;c<PAPP_MAX_CPUS;c++){mhz=rd(root,c,"cpufreq/cpuinfo_max_freq");cap=rd(root,c,"cpu_capacity");midr=rd(root,c,"regs/identification/midr_el1");if(mhz<0&&cap<0)continue;
  papp_cpu_t t={0};t.part=midr<0?0:(midr>>4)&0xfff;t.max_mhz=mhz<0?0:mhz/1000;
  if(cap<0){int w=t.part==0xd0b?4:t.part==0xd05?2:t.part==0xd03?2:3;cap=w*(long)(t.max_mhz?t.max_mhz:1000)/8;}
  t.capacity=cap;t.cluster=rd(root,c,"topology/cluster_id")<0?0:rd(root,c,"topology/cluster_id");if(cap>max)max=cap;int i=o->count++;while(i&&speed(&o->cpu[i-1])<speed(&t)){o->cpu[i]=o->cpu[i-1];kcpu[i]=kcpu[i-1];i--;}o->cpu[i]=t;kcpu[i]=c;}
 for(int i=0;i<o->count;i++){papp_cpu_t*t=&o->cpu[i];t->capacity=t->capacity*1024L/max;t->kind=t->capacity>=870?PAPP_CPU_PERFORMANCE:PAPP_CPU_EFFICIENCY;*(t->kind?&o->efficiency_mask:&o->performance_mask)|=1u<<i;}return o->count?0:-1;}
int main(int n,char**v){(void)n;papp_cpu_info_t i;cpu_scan(v[1],&i);printf("%s: %d cores, perf %#x eff %#x; order:",v[2],i.count,i.performance_mask,i.efficiency_mask);for(int k=0;k<i.count;k++)printf(" %d->cpu%d(%x)",k,kcpu[k],i.cpu[k].part);puts("");
 if(v[3]){for(int c=0;c<2;c++){cpu_set_t s;CPU_ZERO(&s);CPU_SET(c,&s);int e=sched_setaffinity(0,sizeof s,&s);int ok=1;for(int k=0;k<200000;k++)if(sched_getcpu()!=c)ok=0;printf("pin to cpu%d: %s\n",c,!e&&ok?"stays":"FAILED");}}}
