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
	char board[32], name[48], app_plane[32], menu_plane[32], mode[32], sound[128];
	int max_upscale, app_mem_mb, safe_w, safe_h, tier, steady_mhz;
	bool bt_stops_24ghz;                 /* beside a connected Bluetooth pad Wi-Fi on 2.4 GHz is slow or stops; sbc-wifi-band reads it too */
	char gpu_clock[48];                  /* its name in /sys/class/devfreq */
	int  espnow_max;                     /* the largest ESP-NOW packet the Wi-Fi chip sends, 0 = all of ESP-NOW's 1470 bytes */
	char espnow[96];                     /* the Wi-Fi driver's setting for ESP-NOW, a file in /sys; "none" = it needs none; empty = no ESP-NOW */
	char gpu_env[160];                   /* more variables for apps: settings of the GPU driver, NAME=value NAME=value */
} profile_t;
extern profile_t g_profile;

typedef struct { int x, y, w, h; } rect_t;

/* -- display.c, with one backend: kms.c or headless.c -- */
typedef struct fb {
	uint32_t w, h, stride, offset, format;
	uint8_t *map; size_t map_len;        /* for screenshots; NULL if it cannot be mapped */
	uint32_t kms_fb, kms_handle;
	uint32_t id;                         /* the app's number */
	bool from_app, dropped;
	rect_t part;                         /* lx-core's own, over an app: only this part of it is shown, in its place. w = 0: all */
	int64_t shown_us;
	struct fb *next;
} fb_t;

typedef struct {
	const char *name;
	int  (*init)(int *w, int *h, int *hz);    /* 0, -1, or -2 = there is no monitor */
	int  (*fd)(void);                    /* readable: call dispatch */
	void (*dispatch)(void);              /* calls display_flipped() */
	int  (*import)(fb_t *b, int fd);     /* b has size and format; does not take fd */
	int  (*alloc)(fb_t *b);              /* a buffer of lx-core's own, mapped, XRGB8888 */
	void (*release)(fb_t *b);
	int  (*commit)(fb_t *b, rect_t to, int fence, fb_t *menu);    /* 0 = display_flipped() will follow. menu: over it, the whole screen or its part; NULL = none */
	bool (*has_menu)(void);              /* is there a second plane */
	int  (*app_fd)(void);                /* a descriptor without display rights for the app, or -1 */
	void (*close)(void);
} backend_t;
extern const backend_t backend_kms, backend_headless;

extern int g_disp_w, g_disp_h, g_disp_hz;
int   display_init(const backend_t *b);      /* 0, -1, or -2 = there is no monitor */
void  ctl_first_picture(void);
void  display_close(void);
int   display_pollfd(struct pollfd *p);
int   display_fence(struct pollfd *p);       /* a picture that waits for the GPU; readable: call display_fence_done() */
void  display_fence_done(void);
void  display_dispatch(void);
void  display_flipped(int64_t t_us);         /* from the backend: the last commit is on the screen */
fb_t *display_add(uint32_t id, uint32_t w, uint32_t h, uint32_t stride, uint32_t offset, uint32_t format, int fd);
fb_t *display_find(uint32_t id);
int   display_app_buffers(void);
void  display_drop(fb_t *b);                 /* freed once it is off the screen */
void  display_present(fb_t *b, int w, int h, int scale, int interval, int fence);     /* takes fence */
void  display_home(void);                    /* the launcher's own picture; drops every app buffer */
void  display_next_app(void);                /* drops them too, but the last picture stays until the next app has one */
bool  display_app_visible(void);             /* a picture of the app that runs now */
enum { UI_W = 1280, UI_H = 720, UI_HOME = 0, UI_MENU = 1 };
bool  display_has_menu(void);
bool  display_ui_ready(int which);           /* may ui.c show a new picture now? display_flipped() may change it */
void  display_ui_frame(int which, const uint32_t *px, rect_t changed);     /* UI_W x UI_H; the menu with alpha, not premultiplied */
void  display_menu_off(void);
void  display_menu_part(rect_t part);        /* of the pictures for the menu's plane from now on: the speed display is a small part, and comes with an app's picture so that it delays none. {0} = all */
void  display_menu_due(void);                /* no picture of the app came: show the part without one */
extern int64_t g_menu_asked, g_menu_us;      /* when HOME was pressed; how long until the menu was on the screen */
pid_t display_shot(const char *path, bool with_menu);        /* PNG of what is on the screen now, by a child: ctl_child_ended() */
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
int  app_init(const char *lx_run, const char *cgroup, const char *data, const char *espnow, const char *wifi);     /* cgroup NULL: without control groups (PC tests only) */
int  app_start(int argc, char **argv);       /* 0, or -errno */
bool app_running(void);
void app_stop(int grace_ms);
int  app_freeze(bool on);
uint32_t app_menu(void);                     /* what opens its own menu, PAPP_BTN_*; 0 = it has none */
void app_answer(int what, int index);        /* to what the app asked: ui_ask() */
int  app_open(const char *path, const char *arg, const char *back);     /* run this once the app ends with PAPP_EXIT_OPEN_APP. back: then the app again, with this argument; or NULL */
bool app_frozen(void);
bool app_stopping(void);
void app_buffer_released(uint32_t id, int64_t shown_us);
int  app_pollfds(struct pollfd *p);          /* fills up to 2 */
void app_dispatch(const struct pollfd *p, int n);
void app_reap(void);                         /* after SIGCHLD */
int  app_tick(void);                         /* timers; ms until it wants to be called again, -1 = never */
void app_status(char *buf, size_t n);
void app_shutdown(void);

/* -- clock.c -- */
enum { CLOCK_AUTO, CLOCK_STEADY, CLOCK_FULL };       /* PAPP_CLOCK_* */
void clock_init(const char *sys);            /* "/sys" */
void clock_app(int level);                   /* what the app that starts now asks for */
void clock_on(bool on);                      /* false: it is frozen or has ended */
const char *clock_name(void);
int  clock_cpu_mhz(void);                    /* now; 0 = not known */
int  clock_gpu_mhz(void);
typedef struct { const char *name; int part, cores, mhz, top_mhz; } clock_kind_t;      /* "A76"; mhz: now */
int  clock_kinds(clock_kind_t *k, int max);  /* fastest first; 2 where there are big and small cores */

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
typedef struct {                             /* what happens while no app has the input; pad: always, so that it knows what is held */
	void (*home)(void);                  /* the HOME button or its chord: always */
	void (*pad)(int player, uint32_t buttons, int lx, int ly);
	void (*key)(uint8_t usage, bool down, int text);
	void (*mouse)(int dx, int dy, int wheel, uint32_t buttons);
	void (*power)(void);                 /* the board's own power button */
} input_ui_t;
int  input_init(bool devices, const char *own_maps, const char *shipped_maps, const input_ui_t *ui);
bool input_keyboard(void);
int  input_pads(void);
typedef struct { char name[80]; uint16_t vid, pid; int kind; bool own, wheel, bt; uint32_t raw; int range, spring; } input_pad_t;     /* own: the user mapped it; raw: buttons before the mapping */
bool input_pad(int player, input_pad_t *o);
pid_t input_pad_wheel(int player, int range, int spring);     /* likewise: a wheel's degrees and strength in percent */
pid_t input_pad_map(int player, const uint8_t *btn);     /* a mapping of 20 buttons, NULL = the user's goes. input_reload() when the child is done */
int  input_shm(void);                        /* for the app: cannot be written through it */
int  input_pollfds(struct pollfd *p);        /* up to INPUT_MAX_FDS */
void input_dispatch(const struct pollfd *p, int n);
int  input_tick(void);
void input_focus(bool on);
void input_press(uint32_t buttons);          /* for the app only, by the first player, for a moment or until it asks something */
void input_app_ended(void);
void input_rumble(int player, uint16_t strong, uint16_t weak, uint32_t ms);
void input_wheel(int player, int what, int value);      /* LX_WHEEL_*: what the app asks of a wheel, until it ends */
int  input_inject(int argc, char **argv);
void input_status(char *b, size_t n);

/* -- wifi.c: networks, through wpa_supplicant -- */
enum { WIFI_NETS = 32 };
typedef struct { char ssid[33]; int signal; bool lock, other, known, on; } wifi_net_t;       /* signal: dBm; other: a kind that a password alone does not open */
typedef struct { bool there, scanned, off, on; int n, nknown, mhz; unsigned gen; char ssid[33], ip[46], note[80]; wifi_net_t net[WIFI_NETS]; } wifi_t;      /* gen: goes up with every change */
void wifi_init(const char *dir);             /* the folder of wpa_supplicant's sockets */
void wifi_use(bool on, bool scan);           /* somebody looks at it; at the list of networks */
const wifi_t *wifi_state(void);
void wifi_join(const char *ssid, const char *psk);       /* psk NULL: an open network, or one it knows */
void wifi_forget(const char *ssid);
void wifi_off(bool off);
int  wifi_pollfd(struct pollfd *p);
void wifi_dispatch(void);
int  wifi_tick(void);                        /* ms until it wants to be called again, -1 = never */

/* -- bt.c: controllers, keyboards and mice over Bluetooth, through lx-bt -- */
enum { BT_DEVS = 32 };
typedef struct { char addr[18], name[64], kind[12]; bool paired, on; int signal; } bt_dev_t;      /* kind: pad, keyboard or mouse */
typedef struct { bool there, known, busy; int n; unsigned gen; char note[160], key[20]; bt_dev_t dev[BT_DEVS]; } bt_t;       /* there: an adapter, once known; key: to be typed on the keyboard that is being paired */
void bt_init(const char *prog);
void bt_use(bool on, bool scan);
const bt_t *bt_state(void);
void bt_pair(const char *addr);
void bt_connect(const char *addr);
void bt_forget(const char *addr);
int  bt_pollfd(struct pollfd *p);
void bt_dispatch(void);
int  bt_tick(void);

/* -- store.c: apps from the internet, through lx-store -- */
typedef struct { char id[32], dir[40], name[40], version[16], cat[16], license[60], source[200], text[240]; long long size; bool usable, icon; } store_app_t;      /* usable: this launcher has what it needs */
typedef struct { bool ready, failed; int n, known, busy, percent, last; unsigned gen, moved, done; long long serial; char note[200]; store_app_t app[500]; } store_t;      /* busy: being installed, or -1; done: how many were installed, last: which one; gen: goes up with every change, moved: with the percent; known: app[0..known) stays true after the Store was closed */
void store_init(const char *prog, const char *conf, const char *data);
void store_use(bool on);
const store_t *store_state(void);
const uint32_t *store_icon(int i);           /* SCAN_ICON x SCAN_ICON, ARGB */
void store_serial(long long seen);           /* from the settings: the highest number of a list so far */
void store_get(int i, const char *have);     /* have: the .papp to replace, or "" */
void store_stop(void);
void store_again(void);
int  store_pollfd(struct pollfd *p);
void store_dispatch(void);

/* -- sysup.c: a new system from the internet, through lx-update -- */
enum { SYS_IDLE, SYS_LOOKING, SYS_NEWEST, SYS_OFFER, SYS_WORKING, SYS_READY, SYS_FAILED };
typedef struct { int state, percent; unsigned gen; char now[40], next[40], text[300], note[200]; } sysup_t;      /* note: why it failed, or what became of the last update */
void sysup_init(const char *prog);
const sysup_t *sysup_state(void);
void sysup_run(bool install);                /* false: only look */
void sysup_stop(void);
int  sysup_pollfd(struct pollfd *p);
void sysup_dispatch(void);

/* -- ui.c: home, settings and the HOME menu, with LVGL -- */
typedef struct { const char *sd, *data, *scan, *text, *boot, *icons, *setup; } ui_paths_t;      /* card, settings folder, lx-scan, file with the board's address, file that says the app for the start was seen to, pictures for apps without one, file that says how far the card is: with it, a new system begins with the setup */
void no_rights(void);                        /* for a child that works on the card */
extern const input_ui_t ui_input;
extern const char *g_sd;                     /* the card */
bool ui_ask(int fd);                         /* the app wants a list, menu, message or volume shown: lx_ask_t. false = nonsense */
bool ui_asking(void);                        /* it has not said that it is done: the input is ours */
void ui_ask_done(bool loading);
int  ui_init(const ui_paths_t *p);
int  ui_tick(void);                          /* draws; ms until it wants to be called again, -1 = never */
int  ui_pollfd(struct pollfd *p);
void ui_dispatch(void);                      /* the apps on the card have changed */
void ui_card(void);                          /* the card or the settings folder has come */
void ui_text_changed(void);
void ui_quit(void);                          /* writes what waits to be saved */
void ui_app_started(const char *path);
void ui_app_ended(const char *path, const app_result_t *r);
bool ui_child_ended(pid_t p, int status);
void ui_status(char *b, size_t n);

/* -- main.c: whoever is listening on the control socket -- */
void ctl_app_log(const char *line, size_t n);
void ctl_app_started(const char *path);
void ctl_app_ended(const char *path, const app_result_t *r);
void ctl_child_ended(pid_t p, int status);
const char *ctl_crash(void);                 /* the report of the last app that ended badly */

int  png_write(const char *path, const uint32_t *xrgb, int w, int h);
