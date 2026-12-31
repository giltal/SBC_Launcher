/* Board Benchmark: what a board can do, with the same program on each. docs/BENCHMARKS.md says what each number means. */
#pragma once
#include "papp/papp.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ── results: "cpu.fast.coremark" = 1234.5. In the order they came */
typedef struct { char key[40]; const char *unit; double v; } res_t;
extern res_t g_res[256]; extern int g_nres;
void   res_set(const char *key, double v, const char *unit);
double res_get(const char *key);                       /* 0: not measured */

/* ── what main.c does while the others measure */
bool step(const char *group, const char *what);        /* shows it, once, before the clock runs; false: the user wants to stop */
bool stopped(void);
extern bool g_brief;                                    /* for the tests: everything runs, for a moment only. Its numbers mean nothing */

/* ── cores */
extern papp_cpu_info_t g_cpu; extern int g_small;      /* the first small core, -1: there is one kind */
#define MAX_T 16
typedef double (*work_t)(void *st);                    /* one small piece of work, about 1 ms or less: returns how much it was */
double measure(work_t w, void *const *st, const int8_t *cores, int n, int warm_ms, int ms, int times);      /* units a second, all threads together, the best of `times` */
extern const char *const g_kind[3];                    /* "fast", "small", "all" */
int    cores_of(int kind, int8_t *cores);              /* how many threads and where; 0: the board has no such kind */
void  *keep_busy_start(void); double keep_busy_units(void *b); void keep_busy_stop(void *b);       /* all cores, for the heat test */

void cpu_run(void);
void mem_run(void);
void card_run(void);
#define CURVE 14                                       /* 8 KB, 16 KB ... 64 MB */
#define CURVE_BYTES(i) ((size_t)8192 << (i))

/* ── GPU: the context is main.c's window too */
bool gpu_open(void); void gpu_close(void); bool gpu_show(const uint16_t *px, int w, int h);           /* the user's screen; false: end */
void gpu_run(void);
const char *gpu_name(void);
void heat_begin(void); bool heat_frame(float t); void heat_show(void); void heat_end(void);     /* the scene, for the heat test */
