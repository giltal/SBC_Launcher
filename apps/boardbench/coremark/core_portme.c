/* CoreMark port for boardbench. The other files here are EEMBC's, unchanged (VERSION.txt, LICENSE.md). */
#include "coremark.h"
#include "papp/papp.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

volatile ee_s32 seed1_volatile = 0, seed2_volatile = 0, seed3_volatile = 0x66, seed4_volatile = 0, seed5_volatile = 0;      /* a performance run, about 10 s */
ee_u32 default_num_contexts = 1;
double cm_iter_per_sec; int cm_valid; const int8_t *cm_cores;      /* results; the core of each context */
static int64_t s_start, s_stop; static int s_next;

void start_time(void) { s_next = 0; s_start = papp_time_us(); }
void stop_time(void) { s_stop = papp_time_us(); }
CORE_TICKS get_time(void) { return (CORE_TICKS)((s_stop - s_start) / 1000); }
secs_ret time_in_secs(CORE_TICKS t) { return (secs_ret)t / 1000.0; }

int ee_printf(const char *fmt, ...)       /* line by line into the log; the results are kept */
{
	static char line[192]; static size_t n; char buf[256]; va_list ap; va_start(ap, fmt); int len = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
	for (const char *p = buf; *p; p++) {
		if (*p != '\n') { if (n < sizeof line - 1) line[n++] = *p; continue; }
		line[n] = 0; n = 0; const char *v = strchr(line, ':');
		if (!strncmp(line, "Iterations/Sec", 14) && v) sscanf(v + 1, "%lf", &cm_iter_per_sec);
		if (strstr(line, "Correct operation validated")) cm_valid = 1;
		papp_log("coremark: %s\n", line);
	}
	return len;
}
void portable_init(core_portable *p, int *argc, char *argv[]) { (void)argc; (void)argv; p->portable_id = 1; }
void portable_fini(core_portable *p) { p->portable_id = 0; }
static int context(void *a) { iterate(a); return 0; }
ee_u8 core_start_parallel(core_results *r)
{
	papp_thread_cfg_t c = { .name = "coremark", .stack_size = 65536, .prio = PAPP_PRIO_NORMAL, .core = cm_cores[s_next++] };
	r->port.thread = papp_thread_create(context, r, &c); return r->port.thread != NULL;
}
ee_u8 core_stop_parallel(core_results *r) { if (r->port.thread) papp_thread_join(r->port.thread, PAPP_WAIT_FOREVER, NULL); r->port.thread = NULL; return 1; }
