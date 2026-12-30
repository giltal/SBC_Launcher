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
extern const papp_if_ui_t   g_if_ui;
extern const papp_if_gpu_t  g_if_gpu;
extern const papp_if_espn_t g_if_espn;
extern const papp_if_net_t  g_if_net;

extern atomic_bool g_exit;                   /* the app is asked to end */
extern struct run_cfg { uint16_t w, h, hz, max_up; uint64_t mem_limit; char board[32]; int drm; uint32_t audio_rate; char sd[96]; uint16_t safe_w, safe_h; uint8_t tier; } g_cfg;

int  core_send(const lx_msg_t *m, int fd);
void disp_released(uint32_t id);             /* from the socket thread */
void disp_wake(void);                        /* g_exit has changed */
uint32_t disp_new_id(void);                  /* for a buffer; DISP and GPU share the numbers */
void gpu_released(uint32_t id, int64_t shown_us);     /* from the socket thread */
void gpu_wake(void);
void espn_init(void);
void espn_radio(int fd);                     /* from the socket thread; takes fd, -1 = none */
void espn_wake(void);                        /* g_exit has changed */
void net_init(void);
void net_wake(void);                         /* g_exit has changed */
void thrd_init(void);
int  inpt_init(int fd);
void ui_answer(const lx_msg_t *m);           /* from the socket thread; NULL = g_exit has changed */
bool ext_in(const char *list, const char *ext);     /* ".nes" in ".nes,.fds" */
bool zip_ext(const char *zip, const char *exts, char ext[16]);     /* of the first file in it the list names */
int  cpu_scan(const char *root, papp_cpu_info_t *out, int kernel_cpu[PAPP_MAX_CPUS]);

static inline int64_t papp_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
static inline struct timespec deadline(uint32_t ms)
{
	struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
	t.tv_sec += ms / 1000; t.tv_nsec += (ms % 1000) * 1000000L;
	if (t.tv_nsec >= 1000000000L) { t.tv_nsec -= 1000000000L; t.tv_sec++; }
	return t;
}
