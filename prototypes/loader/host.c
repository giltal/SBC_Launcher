#define _GNU_SOURCE
#include "papp_abi_sbc.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/mman.h>
static volatile sig_atomic_t quit; static void onterm(int s){(void)s;quit=1;}
static int64_t us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000LL+t.tv_nsec/1000;}
static void lw(const char*s,size_t n){fwrite(s,1,n,stdout);} static int lv(const char*f,va_list a){return vprintf(f,a);}
static void dl(uint32_t ms){usleep(ms*1000);} static bool ex(void){return quit;} static const char*bd(void){return "proto_arm64";}
static papp_if_sys_t SYS_={{PAPP_IF_SYS,1,sizeof SYS_},0x00030000,lw,lv,us,dl,ex,bd};
static void*al(size_t s,uint32_t c,size_t a){(void)c;void*p=0;return posix_memalign(&p,a<64?64:a,s)?0:p;}
static size_t fs(uint32_t c){(void)c;return 700u<<20;}
static papp_if_mem_t MEM_={{PAPP_IF_MEM,1,sizeof MEM_},al,realloc,free,fs};
static int glcalls; static void fclear(unsigned m){(void)m;glcalls++;} static void fcol(float r,float g,float b,float a){(void)r;(void)g;(void)b;(void)a;glcalls++;}
static papp_gl_proc_t gp(const char*n){if(!strcmp(n,"glClear"))return(papp_gl_proc_t)fclear;if(!strcmp(n,"glClearColor"))return(papp_gl_proc_t)fcol;return 0;}
static int gi(papp_gpu_info_t*o){memset(o,0,sizeof*o);o->api_mask=1u<<PAPP_GL_ES2;strcpy(o->renderer,"fake");return 0;}
static papp_if_gpu_t GPU_={{PAPP_IF_GPU,1,sizeof GPU_},gi,0,0,0,0,gp,0,0,0};
static const papp_iface_hdr_t*reg[]={&SYS_.hdr,&MEM_.hdr,&GPU_.hdr}; static int bound;
__attribute__((visibility("default"))) void papp_host_bind(papp_module_t*m){
  if(m->magic!=PAPP_MODULE_MAGIC||m->fmt_version!=PAPP_MODULE_FMT){printf("lx-run: not a module\n");fflush(stdout);_exit(126);}
  for(int i=0;i<m->import_count;i++){papp_import_t*p=&m->imports[i];p->iface=0;
    for(unsigned k=0;k<3;k++)if(reg[k]->id==p->id&&reg[k]->version>=p->min_version)p->iface=reg[k];
    if(!p->iface&&p->flags==PAPP_IMPORT_REQUIRED){printf("lx-run: app requires '%.4s' v%d\n",(char*)&p->id,p->min_version);fflush(stdout);_exit(125);}}
  bound=1;}
static int run(int argc,char**argv){signal(SIGTERM,onterm);if(getenv("NO_MEM"))reg[1]=&SYS_.hdr;
  void*h=dlopen(argv[0],RTLD_NOW|RTLD_LOCAL);if(!h){printf("dlopen: %s\n",dlerror());return 124;}
  papp_module_t*m=dlsym(h,"papp_module");if(!m||!bound)return 123;
  printf("[%s %s] ",m->manifest->id,m->manifest->version);int r=m->main(argc,argv);if(glcalls)printf("host saw %d GL calls\n",glcalls);fflush(stdout);return r;}
static int launch(int argc,char**argv,int killms,int grace,int*sig){fflush(stdout);pid_t p=fork();if(!p){exit(run(argc,argv));}
  int st;if(killms){usleep(killms*1000);kill(p,SIGTERM);int64_t t=us();while(!waitpid(p,&st,WNOHANG)){if(us()-t>grace*1000LL){kill(p,SIGKILL);waitpid(p,&st,0);break;}usleep(1000);}}else waitpid(p,&st,0);
  *sig=WIFSIGNALED(st)?WTERMSIG(st):0;return WIFEXITED(st)?WEXITSTATUS(st):-1;}
int main(int c,char**v){int s,r;char*a=v[1];(void)c;
 #define T(name,k,...) {char*x[]={__VA_ARGS__};r=launch(sizeof x/sizeof*x,x,k,300,&s);printf("== %s: exit %d signal %d\n",name,r,s);}
 T("hello",0,a) T("crash",0,a,"crash") T("after crash",0,a) T("loop, asked to stop",250,a,"loop") T("hang, forced",250,a,"hang")
 T("C++ constructors + GL table",0,v[2]) setenv("NO_MEM","1",1); T("missing required interface",0,a) unsetenv("NO_MEM");
 freopen("/dev/null","w",stdout);int64_t t=us();int bad=0;for(int i=0;i<200;i++){char*x[]={a};if(launch(1,x,0,0,&s))bad++;}t=us()-t;
 fprintf(stderr,"== 200 launches: %d failures, %.1f ms each (emulated)\n",bad,t/200e3);
 int fd=memfd_create("frame",0);ftruncate(fd,640*480*2);uint16_t*px=mmap(0,614400,3,1,fd,0);int sv[2];socketpair(1,SOCK_SEQPACKET,0,sv);
 if(!fork()){char cb[64]={0},b[1];struct iovec io={b,1};struct msghdr h={0};h.msg_iov=&io;h.msg_iovlen=1;h.msg_control=cb;h.msg_controllen=64;recvmsg(sv[1],&h,0);int f;memcpy(&f,CMSG_DATA(CMSG_FIRSTHDR(&h)),4);uint16_t*q=mmap(0,614400,3,1,f,0);for(int i=0;i<307200;i++)q[i]=0xF81F;send(sv[1],"P",1,0);_exit(0);}
 char cb[CMSG_SPACE(4)]={0},b[1]={1};struct iovec io={b,1};struct msghdr h={0};h.msg_iov=&io;h.msg_iovlen=1;h.msg_control=cb;h.msg_controllen=sizeof cb;struct cmsghdr*m=CMSG_FIRSTHDR(&h);m->cmsg_level=SOL_SOCKET;m->cmsg_type=SCM_RIGHTS;m->cmsg_len=CMSG_LEN(4);memcpy(CMSG_DATA(m),&fd,4);sendmsg(sv[0],&h,0);recv(sv[0],b,1,0);
 fprintf(stderr,"== shared frame buffer from app process: %s\n",px[307199]==0xF81F?"ok":"BAD");}
