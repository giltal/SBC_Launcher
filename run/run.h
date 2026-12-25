/* lx-run: the process an app lives in. Each file offers one interface table. */
#pragma once
#define _GNU_SOURCE
#include "lx_proto.h"
#include "lx_shm.h"
#include "papp_abi_sbc.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>

extern const papp_if_sys_t  g_if_sys;
extern const papp_if_mem_t  g_if_mem;
extern const papp_if_fs_t   g_if_fs;
extern const papp_if_thrd_t g_if_thrd;
extern const papp_if_disp_t g_if_disp;
extern const papp_if_audi_t g_if_audi;
extern const papp_if_inpt_t g_if_inpt;

extern atomic_bool g_exit;                   /* the app is asked to end */
extern struct run_cfg { uint16_t w, h, hz, max_up; uint64_t mem_limit; char board[32]; int drm; uint32_t audio_rate; } g_cfg;

int  core_send(const lx_msg_t *m, int fd);
void disp_released(uint32_t id);             /* from the socket thread */
void disp_wake(void);                        /* g_exit has changed */
void thrd_init(void);
int  inpt_init(int fd);
int  cpu_scan(const char *root, papp_cpu_info_t *out, int kernel_cpu[PAPP_MAX_CPUS]);

static inline struct timespec deadline(uint32_t ms)
{
	struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
	t.tv_sec += ms / 1000; t.tv_nsec += (ms % 1000) * 1000000L;
	if (t.tv_nsec >= 1000000000L) { t.tv_nsec -= 1000000000L; t.tv_sec++; }
	return t;
}
