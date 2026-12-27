/* What Duke Nukem 3D's papp_syscalls.c has besides the C library: no network game, no DOS console. */
#include <stdarg.h>
void STUBBED(const char *m) { (void)m; }
void sendlogon(void) {}
void sendlogoff(void) {}
void flushpackets(void) {}
void sendpacket(int to, const void *b, int n) { (void)to; (void)b; (void)n; }
int  getpacket(int *from, void *b) { (void)from; (void)b; return 0; }
int  getoutputcirclesize(void) { return 0; }
void setpackettimeout(int a, int b) { (void)a; (void)b; }
void genericmultifunction(int to, const void *b, int n, int c) { (void)to; (void)b; (void)n; (void)c; }
void initmultiplayers(int argc, char **argv, int a, int b, int c) { (void)argc; (void)argv; (void)a; (void)b; (void)c; }
void uninitmultiplayers(void) {}
int  getch(void) { return 'y'; }
void SDL_InitSD(void) {}
int  Z_AvailHeap(void) { return 8 * 1024 * 1024; }                /* for the engine's cache of pictures, as on the P4 */
void ESP_LOGV(const char *tag, const char *f, ...) { (void)tag; (void)f; }
