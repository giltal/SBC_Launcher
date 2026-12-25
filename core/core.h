/* lx-core: the parts and what they offer each other. One thread, one poll() loop, no GL. */
#pragma once
#define _GNU_SOURCE
#include "lx_proto.h"
#include "lx_shm.h"
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>

void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int64_t now_us(void);

typedef struct {                             /* boards/<name>.toml */
	char board[32], app_plane[32], mode[32], sound[64];
	int max_upscale, app_mem_mb;
} profile_t;
extern profile_t g_profile;

/* -- display.c, with one backend: kms.c or headless.c -- */
typedef struct fb {
	uint32_t w, h, stride, offset, format;
	uint8_t *map; size_t map_len;        /* for screenshots; NULL if it cannot be mapped */
	uint32_t kms_fb, kms_handle;
	uint32_t id;                         /* the app's number */
	bool from_app, dropped;
	int64_t shown_us;
	struct fb *next;
} fb_t;
typedef struct { int x, y, w, h; } rect_t;

typedef struct {
	const char *name;
	int  (*init)(int *w, int *h, int *hz);    /* 0, -1, or -2 = there is no monitor */
	int  (*fd)(void);                    /* readable: call dispatch */
	void (*dispatch)(void);              /* calls display_flipped() */
	int  (*import)(fb_t *b, int fd);     /* b has size and format; does not take fd */
	int  (*alloc)(fb_t *b);              /* a buffer of lx-core's own, mapped, XRGB8888 */
	void (*release)(fb_t *b);
	int  (*commit)(fb_t *b, rect_t to, int fence);    /* 0 = display_flipped() will follow */
	int  (*app_fd)(void);                /* a descriptor without display rights for the app, or -1 */
	void (*close)(void);
} backend_t;
extern const backend_t backend_kms, backend_headless;

extern int g_disp_w, g_disp_h, g_disp_hz;
int   display_init(const backend_t *b);      /* 0, -1, or -2 = there is no monitor */
extern const char *g_home_text;              /* file: its lines are shown on the home picture */
void  display_home_changed(void);            /* that file has changed */
void  ctl_first_picture(void);
void  display_close(void);
int   display_pollfd(struct pollfd *p);
void  display_dispatch(void);
void  display_flipped(int64_t t_us);         /* from the backend: the last commit is on the screen */
fb_t *display_add(uint32_t id, uint32_t w, uint32_t h, uint32_t stride, uint32_t offset, uint32_t format, int fd);
fb_t *display_find(uint32_t id);
int   display_app_buffers(void);
void  display_drop(fb_t *b);                 /* freed once it is off the screen */
void  display_present(fb_t *b, int w, int h, int scale, int interval, int fence);     /* takes fence */
void  display_home(void);                    /* the launcher's own picture; drops every app buffer */
bool  display_app_visible(void);
pid_t display_shot(const char *path);        /* PNG of what is on the screen now, by a child: ctl_child_ended() */
int   display_app_fd(void);
rect_t scale_rect(int w, int h, int scale, int max_up);
extern unsigned long g_frames, g_replaced;
extern uint64_t g_present_us;                /* of all app pictures: from the app's present to the screen */

/* -- app.c: the running app -- */
typedef struct {
	bool running, exited, failed, forced, oom;
	int  code, signal;
	char why[200];
	long frames; int run_ms;
} app_result_t;
int  app_init(const char *lx_run, const char *cgroup);     /* cgroup NULL: without control groups (PC tests only) */
int  app_start(int argc, char **argv);       /* 0, or -errno */
bool app_running(void);
void app_stop(int grace_ms);
int  app_freeze(bool on);
void app_buffer_released(uint32_t id, int64_t shown_us);
int  app_pollfds(struct pollfd *p);          /* fills up to 2 */
void app_dispatch(const struct pollfd *p, int n);
void app_reap(void);                         /* after SIGCHLD */
int  app_tick(void);                         /* timers; ms until it wants to be called again, -1 = never */
void app_status(char *buf, size_t n);
void app_shutdown(void);

/* -- audio.c: the mixer, on a thread of its own; alsa.c: the real output -- */
enum { AUDIO_RATE = 48000, AUDIO_BLOCK = 240 };
typedef struct {
	const char *name;
	int  (*open)(void);                  /* 0, or -1: asked again a second later */
	int  (*write)(const int16_t *frames);     /* one block; waits for room. Times it broke off, -1 = close me */
	void (*close)(void);
} audio_out_t;
extern const audio_out_t audio_alsa;
int  audio_init(const audio_out_t *out);     /* NULL: a clock */
void audio_quit(void);
int  audio_open(uint32_t id, uint32_t rate, uint32_t frames, int fd);     /* does not take fd */
void audio_close(uint32_t id);
void audio_close_all(void);
void audio_hold(bool on);                    /* silence; the rings keep what they have */
void audio_volume(int percent);
void audio_status(char *b, size_t n);
int  audio_record(const char *path, int seconds);     /* a WAV of the output */
int  audio_pollfd(struct pollfd *p);
pid_t audio_recorded(void);                  /* after its fd: the child that writes it, 0 = none */

/* -- input.c -- */
enum { INPUT_MAX_FDS = 33 };
void  input_reload(void);                    /* read the pad mappings again */
int  input_init(bool devices, const char *own_maps, const char *shipped_maps, void (*home)(void));
int  input_shm(void);                        /* for the app: cannot be written through it */
int  input_pollfds(struct pollfd *p);        /* up to INPUT_MAX_FDS */
void input_dispatch(const struct pollfd *p, int n);
int  input_tick(void);
void input_focus(bool on);
void input_app_ended(void);
void input_rumble(int player, uint16_t strong, uint16_t weak, uint32_t ms);
int  input_inject(int argc, char **argv);
void input_status(char *b, size_t n);

/* -- main.c: whoever is listening on the control socket -- */
void ctl_app_log(const char *line, size_t n);
void ctl_app_started(const char *path);
void ctl_app_ended(const char *path, const app_result_t *r);
void ctl_child_ended(pid_t p, int status);

int  png_write(const char *path, const uint32_t *xrgb, int w, int h);
