/* The home screen, as on the P4: tiles, folders, search, settings; and the HOME menu over a frozen app.
 * LVGL draws both in ordinary memory, without the GPU; display.c copies what changed. Only this file calls LVGL.
 * Pad and keyboard move a ring to the nearest thing in the direction pressed; whatever can have it is marked GOAL. */
#include "core.h"
#include "papp_abi_sbc.h"
#include "scan.h"
#include "store.h"
#include "lvgl.h"
#include "src/misc/lv_timer_private.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <grp.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <time.h>

#define C(x) lv_color_hex(x)
#define C_TOP C(0x0B1630)
#define C_BOTTOM C(0x050A14)
#define C_PANEL C(0x0E1A30)
#define C_FIELD C(0x16243D)
#define C_BORDER C(0x24406E)
#define C_ACCENT C(0x3BC9F5)
#define C_BLUE C(0x1E6FFF)
#define C_TEXT C(0xFFFFFF)
#define C_DIM C(0x8FA3BF)
#define C_GREEN C(0x3DDC84)
#define C_FOCUS C(0x1B3A70)
#define C_RED C(0xD9453B)
#define C_WARN C(0xFFC15C)
#define GOAL LV_OBJ_FLAG_USER_1
#define F(n) (&lv_font_montserrat_##n)
enum { AUTO_US = 2500000 };
enum { EDGE = 48, MAX_NAME = 24, REPEAT_FIRST = 350, REPEAT = 130 };

/* what a button does; carried as its user data */
enum { A_NONE, A_CLOSE, A_OPEN, A_RENAME, A_DELETE, A_DELETE_YES, A_REMOVE, A_REMOVE_YES, A_PICK, A_OUT, A_NEW_MOVE, A_NEW, A_SETTINGS, A_BACK, A_FIND, A_ZONE, A_AUTO, A_AUTO_PICK, A_AUTO_NONE, A_AGAIN, A_DETAILS, A_PADS, A_MAP, A_UNMAP, A_ROTATION, A_FORCE, A_MAP_STOP, A_WIFI, A_WIFI_JOIN, A_WIFI_FORGET, A_BT, A_BT_JOIN, A_BT_FORGET, A_STORE, A_ST_GET, A_ST_STOP, A_ST_START, A_ST_AGAIN, A_SETUP, A_OFF, A_OFF_YES, A_RESTART_YES, A_SYS, A_SYS_GET, A_SYS_STOP,
	A_CARD, A_GAME_MENU, A_RESUME, A_SHOT, A_QUIT, A_PK_OK, A_PK_RUN, A_PK_FAV, A_PK_FIND, A_PK_BACK, A_TO_FOLDER = 1000, A_SET_ZONE = 2000, A_TAB = 3000, A_ST_TAB = 3500, A_SU = 3600, A_ANSWER = 4000 };
enum { SU_CARD, SU_FIND, SU_PAD, SU_HELLO, SU_ZONE, SU_NET, SU_CLOCK, SU_SYS, SU_PICK, SU_GET, SU_DONE, SU_N };      /* the steps of the setup */
/* what a press means */
enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_MENU, K_RUN, K_FAV, K_SEARCH, K_TABP, K_TABN, K_PGUP, K_PGDN, K_CANCEL };

static ui_paths_t s_path;
static lv_display_t *s_disp[2]; static uint32_t *s_px[2]; static lv_timer_t *s_refr[2]; static bool s_dirty[2]; static rect_t s_changed[2];
static lv_obj_t *s_home, *s_set, *s_find, *s_name, *s_menu_scr;                  /* the screens; the last is the HOME menu */
static lv_obj_t *s_grid, *s_title, *s_new, *s_clock, *s_date, *s_free, *s_napps, *s_state, *s_sys[5], *s_find_btn;
static lv_obj_t *s_modal, *s_focus, *s_modal_back;                                /* s_focus: has the ring */
static lv_obj_t *s_vol, *s_vol_val, *s_dev, *s_auto_btn, *s_auto_scr, *s_auto_text, *s_auto_bar, *s_zone, *s_pads, *s_info;
static lv_obj_t *s_find_text, *s_find_grid, *s_find_note, *s_find_kb, *s_name_text, *s_name_title, *s_name_kb;
static lv_obj_t *s_menu_part[6];                     /* of the HOME menu: Resume, Game menu, and what is below it */
static lv_obj_t *s_menu_box, *s_menu_title, *s_menu_vol, *s_menu_vol_val, *s_menu_note;
static bool s_menu_on, s_by_pad, s_kb_wanted,        /* the last press came from a pad; show the keyboard on the screen also when there is a real one */
	 s_hold_click,
	 s_asking, s_due, s_hold, s_ask_modal, s_typing;      /* an app's questions: it asks and has not said it is done; an answer is due; the wait for its first picture
	                                                         after a choice; s_modal is one of them; the picker shows its keyboard */
static lx_ask_t *s_open; static int64_t s_vol_until; static lv_obj_t *s_pk, *s_pk_kb, *s_ask_vol, *s_ask_vol_val;
static lv_obj_t *s_under;                                                         /* its screen, also while the HOME menu is over it */

static const scan_app_t *s_app, *s_recs; static size_t s_app_len; static int s_n; static int *s_order;
static lv_image_dsc_t *s_img, s_store_img; static lv_obj_t *s_badge;
enum { STORE_TILE = -1 }; static const char k_store[] = "store";      /* in place of an app's number and path */
static char s_folder[40], s_last[224], s_running[224], s_now[224], s_target[224], s_target_name[40]; static bool s_target_move, s_renaming;
static lv_obj_t *s_meter_scr, *s_meter_sw, *s_meter_val[3]; static bool s_meter, s_meter_up; static int64_t s_meter_at, s_meter_from; static unsigned long s_meter_frames;     /* the speed display; up: it has the plane */
static int s_volume = 100, s_zone_i = -1; static bool s_show_dev;
static pid_t s_scan_pid, s_rm_pid, s_shot_pid; static int s_scan_fd = -1, s_watch = -1; static bool s_again, s_scanned; static char s_shot[300];
static char s_auto[224], s_again_path[224]; static bool s_auto_pick, s_auto_read; static int64_t s_auto_until;      /* the app that starts at boot */
static int64_t s_start, s_save_at, s_scan_at, s_status_at, s_note_at;
static uint32_t s_prev[PAPP_MAX_PLAYERS]; static uint32_t s_held; static int64_t s_repeat_at; static int s_stick[PAPP_MAX_PLAYERS];
static lv_indev_t *s_mouse; static lv_obj_t *s_cursor[2]; static int s_mx = UI_W / 2, s_my = UI_H / 2; static uint32_t s_mb; static int64_t s_mouse_at;

static const struct { const char *name, *tz; } k_zone[] = {      /* by name, with the summer time rules of 2026 */
	{ "UTC", "UTC0" }, { "Los Angeles", "PST8PDT,M3.2.0,M11.1.0" }, { "Denver", "MST7MDT,M3.2.0,M11.1.0" }, { "Chicago", "CST6CDT,M3.2.0,M11.1.0" }, { "New York", "EST5EDT,M3.2.0,M11.1.0" },
	{ "Sao Paulo", "<-03>3" }, { "London", "GMT0BST,M3.5.0/1,M10.5.0" }, { "Paris, Berlin, Rome", "CET-1CEST,M3.5.0,M10.5.0/3" }, { "Athens, Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
	{ "Jerusalem", "IST-2IDT,M3.4.4/26,M10.5.0" }, { "Istanbul, Moscow", "<+03>-3" }, { "Dubai", "<+04>-4" }, { "India", "IST-5:30" }, { "Bangkok, Jakarta", "<+07>-7" },
	{ "China, Singapore", "CST-8" }, { "Tokyo, Seoul", "JST-9" }, { "Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3" }, { "Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3" } };
enum { ZONES = sizeof k_zone / sizeof *k_zone };

static lv_obj_t *s_su; static int s_su_step = -1;                                 /* the setup: its screen; -1 = it is not on */
static bool su_on(int step) { return s_su_step == step && lv_display_get_screen_active(s_disp[0]) == s_su; }
static void su_show(void);
static void su_go(int step);
static void su_mapped(bool again);
static void act(int a);
static void press(int k);
static void home_show(const char *focus);
static void modal_close(void);
static void tile_menu(int i);
static void find_open(const char *text);
static void menu_close(bool resume);
static void settings_show(void);
static void auto_read(void);
static void auto_choose(const char *path);
static void wifi_show(void);
static void pw_done(void);
static void open_answer(bool last);
static void store_draw(void);
static void st_scanned(void);
static bool s_st_open;
static void store_show(const char *id);
static bool s_sys_open;
static bool over(void) { return s_menu_on || s_asking || s_hold; }        /* the plane over the app is in use */
static lv_obj_t *scr_now(void) { return lv_display_get_screen_active(s_disp[over()]); }

/* -- small helpers -- */
static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);
	lv_obj_remove_style_all(o); lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	return o;
}
static void fill(lv_obj_t *o, lv_color_t c, int radius, int border)
{
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(o, c, 0); lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_border_width(o, border, 0); lv_obj_set_style_border_color(o, C_BORDER, 0);
}
static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
	lv_obj_t *l = lv_label_create(parent);
	lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, c, 0); lv_label_set_text(l, t);
	return l;
}
static void hide(lv_obj_t *o, bool on) { if (on != lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { if (on) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); } }
static void put(lv_obj_t *l, const char *t) { if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t); }      /* the same text again would draw it again */
static void goal(lv_obj_t *o, int radius)              /* can have the ring */
{
	lv_obj_add_flag(o, GOAL | LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_radius(o, radius, 0); lv_obj_set_style_outline_width(o, 4, LV_STATE_FOCUSED); lv_obj_set_style_outline_color(o, C_ACCENT, LV_STATE_FOCUSED);
	lv_obj_set_style_outline_pad(o, 2, LV_STATE_FOCUSED);
}
static void on_act(lv_event_t *e) { act((int)(intptr_t)lv_event_get_user_data(e)); }
static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, const char *t, int a)
{
	lv_obj_t *b = box(parent, x, y, w, h);
	fill(b, c, 12, 0); goal(b, 12); lv_obj_set_style_bg_color(b, C_FOCUS, LV_STATE_PRESSED);
	lv_obj_t *l = label(b, F(20), C_TEXT, t); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_style_max_width(l, w > 24 ? w - 16 : w, 0); lv_obj_center(l);
	lv_obj_add_event_cb(b, on_act, LV_EVENT_CLICKED, (void *)(intptr_t)a);
	return b;
}
static lv_obj_t *screen(void)
{
	lv_obj_t *s = lv_obj_create(NULL);
	lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_bg_color(s, C_TOP, 0); lv_obj_set_style_bg_grad_color(s, C_BOTTOM, 0); lv_obj_set_style_bg_grad_dir(s, LV_GRAD_DIR_VER, 0);
	return s;
}
static lv_obj_t *grid(lv_obj_t *parent, int y, int h)
{
	lv_obj_t *g = box(parent, EDGE - 8, y, UI_W - 2 * EDGE + 16, h);
	lv_obj_add_flag(g, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP); lv_obj_set_style_pad_all(g, 8, 0); lv_obj_set_style_pad_column(g, 4, 0); lv_obj_set_style_pad_row(g, 4, 0);
	lv_obj_set_scroll_dir(g, LV_DIR_VER); lv_obj_set_scrollbar_mode(g, LV_SCROLLBAR_MODE_ACTIVE);
	return g;
}
static lv_obj_t *slider(lv_obj_t *parent, int x, int y, int w)
{
	lv_obj_t *s = lv_slider_create(parent);
	lv_obj_set_pos(s, x, y); lv_obj_set_size(s, w, 14); lv_slider_set_range(s, 0, 100); lv_obj_set_ext_click_area(s, 14);
	goal(s, 7); lv_obj_set_style_outline_pad(s, 10, LV_STATE_FOCUSED);
	lv_obj_set_style_bg_color(s, C(0x0A2A4A), 0); lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(s, C_BLUE, LV_PART_INDICATOR); lv_obj_set_style_bg_color(s, C_TEXT, LV_PART_KNOB);
	return s;
}

/* -- the ring -- */
static lv_obj_t *root(void) { return s_menu_on ? s_menu_scr : s_modal ? s_modal : scr_now(); }
static void focus(lv_obj_t *o)
{
	if (s_focus == o) return;
	if (s_focus) lv_obj_remove_state(s_focus, LV_STATE_FOCUSED);
	if ((s_focus = o)) { lv_obj_add_state(o, LV_STATE_FOCUSED); lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF); }
}
static void on_gone(lv_event_t *e) { if (lv_event_get_target_obj(e) == s_focus) s_focus = NULL; }
static lv_obj_t *first_goal(lv_obj_t *o)
{
	if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return NULL;
	if (lv_obj_has_flag(o, GOAL)) return o;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) { lv_obj_t *r = first_goal(lv_obj_get_child(o, i)); if (r) return r; }
	return NULL;
}
static void nearest(lv_obj_t *o, const lv_area_t *a, int dx, int dy, lv_obj_t **best, int *score)
{
	if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
	if (lv_obj_has_flag(o, GOAL) && o != s_focus) {
		lv_area_t b; lv_obj_get_coords(o, &b);
		int ox = (b.x1 + b.x2 - a->x1 - a->x2) / 2, oy = (b.y1 + b.y2 - a->y1 - a->y2) / 2, along = ox * dx + oy * dy, across = abs(dx ? oy : ox);
		/* something in the same row or column wins over a nearer one beside it */
		bool in = dx ? b.y1 <= a->y2 && b.y2 >= a->y1 : b.x1 <= a->x2 && b.x2 >= a->x1;
		int s = in ? along * 4 + across : 100000 + along + 3 * across;
		if (along > 0 && s < *score) { *score = s; *best = o; }
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) nearest(lv_obj_get_child(o, i), a, dx, dy, best, score);
}
static void focus_move(int dx, int dy)
{
	if (!s_focus) { focus(first_goal(root())); return; }
	lv_area_t a; lv_obj_t *best = NULL; int score = 1 << 30;
	lv_obj_update_layout(s_focus); lv_obj_get_coords(s_focus, &a);
	nearest(root(), &a, dx, dy, &best, &score);
	if (best) focus(best);
}

/* -- settings, kept in <data>/launcher.conf -- */
static void zone_set(int i) { if (i < 0 || i >= ZONES) return; s_zone_i = i; setenv("TZ", k_zone[i].tz, 1); tzset(); s_status_at = 0; }
static void conf_load(void)
{
	char p[300], l[300]; snprintf(p, sizeof p, "%s/launcher.conf", s_path.data);
	FILE *f = fopen(p, "re");
	while (f && fgets(l, sizeof l, f)) {
		l[strcspn(l, "\r\n")] = 0;
		if (!strncmp(l, "volume ", 7)) { int v = atoi(l + 7); if (v >= 0 && v <= 100) audio_volume(s_volume = v); }
		if (!strncmp(l, "hidden ", 7)) s_show_dev = atoi(l + 7);
		if (!strncmp(l, "meter ", 6)) s_meter = atoi(l + 6);
		if (!strncmp(l, "last ", 5)) snprintf(s_last, sizeof s_last, "%.223s", l + 5);
		if (!strncmp(l, "store ", 6)) store_serial(atoll(l + 6));
		if (!strncmp(l, "zone ", 5)) for (int i = 0; i < ZONES; i++) if (!strcmp(k_zone[i].name, l + 5)) zone_set(i);
	}
	if (f) fclose(f);
}
static void conf_save(void)                            /* by a child: the card may take its time */
{
	if (fork()) return;
	char p[300], t[310]; snprintf(p, sizeof p, "%s/launcher.conf", s_path.data); snprintf(t, sizeof t, "%s.new", p);
	FILE *f = fopen(t, "we"); if (!f) _exit(1);
	fprintf(f, "volume %d\nhidden %d\nmeter %d\nlast %s\n", s_volume, s_show_dev, s_meter, s_last); if (s_zone_i >= 0) fprintf(f, "zone %s\n", k_zone[s_zone_i].name);
	if (store_state()->serial) fprintf(f, "store %lld\n", store_state()->serial);
	int bad = fflush(f) || fsync(fileno(f));
	_exit(bad || rename(t, p));
}
static void save_soon(void) { s_save_at = now_us() + 1000000; }

/* -- reading the card: lx-scan, a program without rights, writes what it finds into a file in memory -- */
void no_rights(void) { if (geteuid() == 0 && (setgroups(0, NULL) || setresgid(65534, 65534, 65534) || setresuid(65534, 65534, 65534))) _exit(126); }
static bool watch(bool again)                                /* tells us when something changes there: DevLink, an app, a file manager */
{
	char d[300]; const uint32_t w = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR;
	static int last; int before;                       /* the same directory gets the same number: a higher one is new */
	if (again) {
		if (s_watch >= 0) close(s_watch);
		if ((s_watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK)) < 0) return false;
		snprintf(d, sizeof d, "%s/apps", s_path.sd); last = inotify_add_watch(s_watch, d, w);
	}
	before = last;
	for (int i = 0; i < s_n; i++) { snprintf(d, sizeof d, "%s", s_app[i].path); if (!s_app[i].folder) *strrchr(d, '/') = 0; int k = inotify_add_watch(s_watch, d, w); if (k > last) last = k; }
	return last > before;
}
static void scan(void)
{
	s_scan_at = 0;
	if (s_scan_pid) { s_again = true; return; }
	char d[300]; snprintf(d, sizeof d, "%s/apps", s_path.sd);
	int fd = memfd_create("apps", MFD_CLOEXEC); if (fd < 0) return;
	watch(true);                                       /* before it looks, so that nothing slips through */
	pid_t p = fork();
	if (!p) {
		sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
		dup2(fd, 1); close_range(3, ~0u, 0); no_rights();
		execl(s_path.scan, "lx-scan", "--icons", s_path.icons, d, (char *)NULL); dprintf(2, "lx-core: %s: %s\n", s_path.scan, strerror(errno)); _exit(127);
	}
	if (p < 0) close(fd); else { s_scan_pid = p; s_scan_fd = fd; }
}
static int by_name(const void *a, const void *b)
{
	const scan_app_t *x = &s_app[*(const int *)a], *y = &s_app[*(const int *)b];
	bool lx = !strcmp(x->path, s_last), ly = !strcmp(y->path, s_last);        /* the last one that ran comes first */
	if (lx != ly) return ly - lx;
	if (x->folder != y->folder) return y->folder - x->folder;
	int r = strcasecmp(x->name, y->name);
	return r ? r : strcmp(x->path, y->path);
}
static lv_image_dsc_t picture_of(const uint32_t *px) { return (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, .w = SCAN_ICON, .h = SCAN_ICON, .stride = SCAN_ICON * 4 }, .data_size = SCAN_ICON * SCAN_ICON * 4, .data = (const uint8_t *)px }; }
static void scanned(int status)
{
	struct stat st; bool none = !s_n; int fd = s_scan_fd; s_scan_fd = -1; s_scan_pid = 0;
	char keep[224] = ""; int f = s_focus && lv_obj_get_parent(s_focus) == s_grid ? (int)(intptr_t)lv_obj_get_user_data(s_focus) : -1;
	if (f >= 0 && f < s_n) snprintf(keep, sizeof keep, "%s", s_app[f].path);
	else if (f == STORE_TILE && s_focus && lv_obj_get_parent(s_focus) == s_grid) strcpy(keep, k_store);
	if (status) logf_("lx-scan: %s %d", WIFSIGNALED(status) ? "signal" : "exit code", WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
	if (!fstat(fd, &st)) {                             /* also what it had found before it failed */
		int n = st.st_size / sizeof(scan_app_t); size_t len = n * sizeof(scan_app_t);
		scan_app_t *m = n ? mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) : NULL;
		if (m != MAP_FAILED) {
			lv_obj_clean(s_grid); lv_obj_clean(s_find_grid);          /* they show pictures of the old one */
			if (s_recs) munmap((void *)s_recs, s_app_len);
			free(s_img); free(s_order);
			s_recs = s_app = m; s_app_len = len; s_n = 0; s_store_img = (lv_image_dsc_t){0};
			if (m && m->store) { if (m->done && m->has_icon) s_store_img = picture_of(m->icon); s_app++; n--; } s_img = calloc(n + 1, sizeof *s_img); s_order = calloc(n + 1, sizeof *s_order);
			for (int i = 0; m && s_img && s_order && i < n; i++) {
				scan_app_t *a = (scan_app_t *)&s_app[i];
				a->path[sizeof a->path - 1] = a->name[sizeof a->name - 1] = a->id[sizeof a->id - 1] = a->version[sizeof a->version - 1] = a->parent[sizeof a->parent - 1] = 0;
				if (!a->done || !strchr(a->path, '/')) break;
				s_img[i] = picture_of(a->icon);
				s_order[i] = i; s_n++;
			}
			qsort(s_order, s_n, sizeof *s_order, by_name);
		}
	}
	close(fd); s_status_at = 0;
	if (none && s_focus == s_find_btn) focus(NULL);      /* it had the ring for want of tiles */
	char d[300]; snprintf(d, sizeof d, "%s/apps", s_path.sd);
	s_scanned = s_n || !access(d, F_OK) || now_us() > s_start + 10000000;       /* the card comes a little later than we do */
	if (!s_scanned) s_scan_at = s_start + 10100000;
	if (watch(false)) s_scan_at = now_us() + 700000;   /* now also in the folders it found; what came there meanwhile: look once more */
	if (none) *keep = 0;                               /* the first look: the ring goes to the app that ran last */
	home_show(*keep ? keep : NULL); if (s_again) store_draw(); else st_scanned();
	if (s_again) { s_again = false; scan(); }
	if (s_open) open_answer(true);
	if (s_n && !s_auto_read) auto_read();
}
int ui_pollfd(struct pollfd *p) { *p = (struct pollfd){ s_watch, POLLIN, 0 }; return 1; }
void ui_dispatch(void)
{
	char b[4096]; while (read(s_watch, b, sizeof b) > 0) {}
	s_scan_at = now_us() + 700000;                     /* once it is quiet */
}

/* -- tiles -- */
static void app_open_from_here(int i)
{
	const scan_app_t *a = &s_app[i]; char *v[1] = { (char *)a->path }, t[80]; int r = app_start(1, v);
	if (r) { snprintf(t, sizeof t, LV_SYMBOL_WARNING " %s: %s", a->name, strerror(-r)); put(s_state, t); s_note_at = now_us() + 5000000; return; }
	snprintf(s_running, sizeof s_running, "%s", a->path); snprintf(s_last, sizeof s_last, "%s", a->path); save_soon();
	snprintf(t, sizeof t, LV_SYMBOL_PLAY " Starting %s", a->name); put(s_state, t); s_note_at = now_us() + 5000000;
}
static int app_at(const char *path) { for (int i = 0; i < s_n; i++) if (!strcmp(s_app[i].path, path)) return i; return -1; }
static void on_tile(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	if (i == STORE_TILE) { act(A_STORE); return; }
	if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) { s_hold_click = true; tile_menu(i); return; }
	if (s_hold_click) { s_hold_click = false; return; }        /* the end of a long press is no click */
	const scan_app_t *a = &s_app[i];
	if (a->folder) { snprintf(s_folder, sizeof s_folder, "%s", a->name); home_show(NULL); return; }
	if (s_auto_pick) auto_choose(a->path); else app_open_from_here(i);
}
static lv_obj_t *tile(lv_obj_t *parent, int i)
{
	static const uint32_t col[] = { 0x2F7BF6, 0x8E44EC, 0x22B35E, 0xF39C12, 0x12A7A7, 0xE8457C, 0x5B4BDB, 0x3B4A63 };
	const scan_app_t *a = i == STORE_TILE ? NULL : &s_app[i];
	lv_obj_t *t = box(parent, 0, 0, 144, 156);
	goal(t, 20); lv_obj_set_style_bg_color(t, C_FOCUS, 0); lv_obj_set_style_bg_opa(t, LV_OPA_COVER, LV_STATE_FOCUSED); lv_obj_set_style_bg_opa(t, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_t *ic;
	if (!a && !s_store_img.data) { ic = box(t, 0, 0, SCAN_ICON, SCAN_ICON); fill(ic, C_BLUE, SCAN_ICON / 5, 0); lv_obj_center(label(ic, F(48), C_TEXT, LV_SYMBOL_DOWNLOAD)); }
	else if (!a || a->has_icon) { ic = lv_image_create(t); lv_image_set_src(ic, a ? &s_img[i] : &s_store_img); }
	else {
		uint32_t h = 5381; for (const char *p = *a->id ? a->id : a->name; *p; p++) h = h * 33 + (uint8_t)*p;
		uint32_t c = a->folder ? 0xD9921A : col[h % 8]; char first[2] = { toupper((unsigned char)*a->name), 0 };
		ic = box(t, 0, 0, SCAN_ICON, SCAN_ICON); fill(ic, lv_color_lighten(C(c), 40), SCAN_ICON / 5, 0);
		lv_obj_set_style_bg_grad_color(ic, C(c), 0); lv_obj_set_style_bg_grad_dir(ic, LV_GRAD_DIR_VER, 0);
		lv_obj_center(label(ic, F(48), C_TEXT, a->folder ? LV_SYMBOL_DIRECTORY : first));
	}
	lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 8);
	lv_obj_t *l = label(t, F(16), C_TEXT, a ? a->name : "Store");      /* a long name takes two lines, the upper one over the picture's edge, as on the P4 */
	lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_width(l, 136); lv_obj_set_style_max_height(l, 2 * lv_font_get_line_height(F(16)), 0); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -7);
	lv_obj_set_user_data(t, (void *)(intptr_t)i);
	lv_obj_add_event_cb(t, on_tile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
	if (a && parent == s_grid) lv_obj_add_event_cb(t, on_tile, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
	lv_obj_add_event_cb(t, on_gone, LV_EVENT_DELETE, NULL);
	return t;
}
static int st_updates(void);
static void badge(void)                                /* how many apps have an update, as far as the Store was asked */
{
	int n = st_updates(); char t[12]; snprintf(t, sizeof t, "%d", n);
	if (s_badge) { put(s_badge, t); hide(s_badge, !n); }
}
static bool shown(const scan_app_t *a) { return !a->hidden || s_show_dev; }
static void grid_fill(const char *focus_path)          /* the tiles of the folder that is open */
{
	bool here = !*s_folder; int n = 0, apps = 0; lv_obj_t *f = NULL; char t[80];
	for (int i = 0; i < s_n; i++) here |= s_app[i].folder && !strcmp(s_app[i].name, s_folder);
	if (!here) *s_folder = 0;
	lv_obj_clean(s_grid); s_badge = NULL;
	if (!*s_folder) {                                  /* the Store comes first */
		lv_obj_t *o = tile(s_grid, STORE_TILE); if (focus_path && !strcmp(focus_path, k_store)) f = o;
		s_badge = label(o, F(16), C_TEXT, ""); lv_obj_set_style_bg_opa(s_badge, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(s_badge, C_RED, 0); lv_obj_set_style_radius(s_badge, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_min_width(s_badge, 28, 0);
		lv_obj_set_style_pad_ver(s_badge, 4, 0); lv_obj_set_style_pad_hor(s_badge, 7, 0); lv_obj_set_style_text_align(s_badge, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(s_badge, LV_ALIGN_TOP_RIGHT, -4, 0); badge();
	}
	for (int k = 0; k < s_n; k++) {
		const scan_app_t *a = &s_app[s_order[k]];
		apps += !a->folder && shown(a);
		if (!shown(a) || strcmp(a->parent, s_folder)) continue;
		lv_obj_t *o = tile(s_grid, s_order[k]); n++;
		if (focus_path && !strcmp(a->path, focus_path)) f = o;
	}
	if (!n) {
		lv_obj_t *l = label(s_grid, F(20), C_DIM, *s_folder ? "This folder is empty. To add an app: hold its tile, or press X on it, on the main page." :
			!s_scanned ? "Reading the card..." : access(s_path.sd, X_OK) || !strcmp(lv_label_get_text(s_free), "no card") ? "There is no card that can be read." : "No apps yet: open the Store to get some, or send one from a PC with papp_dev.py.");
		lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, *s_folder ? 1000 : 700); lv_obj_set_style_pad_top(l, 40, 0);
	}
	if (*s_folder) { snprintf(t, sizeof t, LV_SYMBOL_DIRECTORY "  %s", s_folder); put(s_title, t); put(s_new, LV_SYMBOL_LEFT " Back"); }
	else { put(s_title, "Applications"); put(s_new, LV_SYMBOL_PLUS " New folder"); }
	snprintf(t, sizeof t, "%d app%s installed", apps, apps == 1 ? "" : "s"); put(s_napps, t);
	if (lv_display_get_screen_active(s_disp[0]) == s_home && !s_modal && !over()) {
		if (f) focus(f); else if (!s_focus || focus_path) { lv_obj_t *g = n && !*s_folder ? lv_obj_get_child(s_grid, 1) : first_goal(s_grid); focus(g); }      /* the app that ran last, not the Store */
		if (!s_focus) focus(s_find_btn);
	}
}
static void home_show(const char *path)
{
	if (over()) { grid_fill(NULL); return; }
	bool there = lv_display_get_screen_active(s_disp[0]) == s_home;
	if (!there && !path) { grid_fill(NULL); return; }   /* another screen stays; its tiles are ready when it goes */
	if (!there) lv_screen_load(s_home);
	if (s_focus && lv_obj_get_screen(s_focus) != s_home) focus(NULL);
	if (!path && s_focus && lv_obj_get_parent(s_focus) == s_grid) focus(NULL);
	grid_fill(path);
}
static void go_home(void)
{
	s_auto_pick = false; focus(NULL); lv_screen_load(s_home); grid_fill(NULL);
}
static lv_obj_t *s_bt, *s_bt_scr, *s_bt_list, *s_bt_note, *s_bt_key, *s_bt_wait;
static lv_obj_t *s_st_scr, *s_st_list, *s_st_note, *s_st_tabs;
static lv_obj_t *s_wifi, *s_wifi_scr, *s_wifi_sw, *s_wifi_list, *s_wifi_note; static bool s_pw;      /* the screen for typing takes a password */
static void go_back(void)
{
	lv_obj_t *s = lv_display_get_screen_active(s_disp[0]);
	if (s == s_name && s_pw) { wifi_show(); return; }
	if (s == s_wifi_scr && s_su_step >= 0) { su_show(); return; }
	if (s == s_wifi_scr) { settings_show(); focus(s_wifi); return; }
	if (s == s_bt_scr) { settings_show(); focus(s_bt); return; }
	if (s_auto_pick) { settings_show(); focus(s_auto_btn); } else { go_home(); if (s == s_st_scr) grid_fill(k_store); }
}

/* -- boxes with choices -- */
static void modal_open(const char *title, const char *text)
{
	if (s_modal) modal_close();
	s_modal_back = s_focus; focus(NULL);
	s_modal = box(lv_display_get_layer_top(s_disp[s_ask_modal]), 0, 0, UI_W, UI_H);
	lv_obj_set_style_bg_color(s_modal, C(0), 0); lv_obj_set_style_bg_opa(s_modal, LV_OPA_60, 0); lv_obj_add_flag(s_modal, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_t *b = box(s_modal, 0, 0, 620, LV_SIZE_CONTENT);
	fill(b, C_PANEL, 18, 2); lv_obj_center(b); lv_obj_set_style_max_height(b, 640, 0); lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(b, LV_DIR_VER);
	lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_all(b, 24, 0); lv_obj_set_style_pad_row(b, 12, 0);
	lv_obj_t *l = label(b, F(28), C_TEXT, title); lv_obj_set_width(l, 572); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
	if (text) { l = label(b, F(20), C_DIM, text); lv_obj_set_width(l, 572); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); }
}
static void modal_add(const char *t, int a, bool red)
{
	lv_obj_t *b = button(lv_obj_get_child(s_modal, 0), 0, 0, 572, 52, red ? C_RED : C_BLUE, t, a);
	if (!s_focus) focus(b);
}
static void modal_close(void)
{
	if (!s_modal) return;
	focus(NULL); lv_obj_delete_async(s_modal); lv_obj_add_flag(s_modal, LV_OBJ_FLAG_HIDDEN); s_modal = NULL; s_hold_click = s_st_open = s_sys_open = false;
	if (s_modal_back && lv_obj_is_valid(s_modal_back)) focus(s_modal_back); else focus(first_goal(root()));
	s_modal_back = NULL;
}
static void message(const char *title, const char *text) { modal_open(title, text); modal_add("OK", A_CLOSE, false); }

/* -- a new system: Settings -> System update -- */
static unsigned s_sys_gen;
static void sys_page(void)
{
	const sysup_t *s = sysup_state(); char t[700]; bool told = *s->note && (s->state == SYS_NEWEST || s->state == SYS_OFFER);
	int n = snprintf(t, sizeof t, "This system: %s\n%s%s\n", *s->now ? s->now : "unknown", told ? s->note : "", told ? "\n" : ""); s_sys_gen = s->gen;
	switch (s->state) {
	case SYS_LOOKING: snprintf(t + n, sizeof t - n, "Looking for a newer one..."); break;
	case SYS_NEWEST: snprintf(t + n, sizeof t - n, "It is the newest."); break;
	case SYS_OFFER: snprintf(t + n, sizeof t - n, "New: %s\n%s\n\nApps, games, saves and settings stay. You can play while it is being installed. If it does not start, this system comes back by itself.", s->next, s->text); break;
	case SYS_WORKING: snprintf(t + n, sizeof t - n, "Installing %s: %d%%", *s->next ? s->next : "the new system", s->percent); break;
	case SYS_READY: snprintf(t + n, sizeof t - n, "The new system is installed. It starts when the board is restarted."); break;
	default: snprintf(t + n, sizeof t - n, "%s", s->note);
	}
	modal_open("System update", t);
	if (s->state == SYS_OFFER) modal_add(LV_SYMBOL_DOWNLOAD " Install", A_SYS_GET, false);
	if (s->state == SYS_READY) modal_add(LV_SYMBOL_REFRESH " Restart now", A_RESTART_YES, false);
	if (s->state == SYS_FAILED) modal_add("Try again", A_SYS, false);
	modal_add(s->state == SYS_WORKING ? "Go on in the background" : "Close", A_CLOSE, false);
	if (s->state == SYS_WORKING) modal_add("Stop", A_SYS_STOP, true);
	s_sys_open = true;
}
static void sys_look(void)                             /* the box follows what lx-update says */
{
	const sysup_t *s = sysup_state(); if (s->gen == s_sys_gen) return;
	if (s_sys_open && s_modal) { bool stop = s->state == SYS_WORKING && s_focus && s_focus == lv_obj_get_child(lv_obj_get_child(s_modal, 0), -1); sys_page(); if (stop) focus(lv_obj_get_child(lv_obj_get_child(s_modal, 0), -1)); }
	else if (s->state == SYS_READY && s_su_step < 0 && !s_modal && !app_running() && !over()) sys_page();
	else if (s->state != SYS_READY) s_sys_gen = s->gen;
}

static void tile_menu(int i)
{
	const scan_app_t *a = &s_app[i]; char t[48];
	snprintf(s_target, sizeof s_target, "%s", a->path); snprintf(s_target_name, sizeof s_target_name, "%s", a->name);
	if (a->folder) { modal_open(a->name, NULL); modal_add("Open", A_OPEN, false); modal_add("Rename", A_RENAME, false); modal_add("Delete", A_DELETE, false); }
	else {
		snprintf(t, sizeof t, "Version %s", *a->version ? a->version : "unknown");
		modal_open(a->name, t); modal_add("Start", A_OPEN, false); modal_add("Move to folder", A_PICK, false);
		if (*s_folder) modal_add("Move to main page", A_OUT, false);
		modal_add(LV_SYMBOL_TRASH " Remove", A_REMOVE, true);
	}
	modal_add("Cancel", A_CLOSE, false);
}

/* -- Settings -> At boot: config/autostart.txt on the card holds the app's path, as on the P4 -- */
static void auto_told(void) { int i = app_at(s_auto); put(lv_obj_get_child(s_auto_btn, 0), !*s_auto ? "None" : i >= 0 ? s_app[i].name : "Not on the card"); }
static void auto_save(void)
{
	if (fork()) return;
	char p[300]; no_rights(); umask(0);
	snprintf(p, sizeof p, "%s/config", s_path.sd); mkdir(p, 0777); snprintf(p, sizeof p, "%s/config/autostart.txt", s_path.sd);
	if (!*s_auto) _exit(unlink(p) != 0);
	FILE *f = fopen(p, "we"); if (!f) _exit(1);
	fprintf(f, "%s\n", s_auto); _exit(fclose(f) != 0);
}
static void auto_choose(const char *path) { snprintf(s_auto, sizeof s_auto, "%s", path); auto_save(); settings_show(); focus(s_auto_btn); }
static void auto_stop(void) { s_auto_until = 0; go_home(); }
static void auto_read(void)                            /* once the apps are known */
{
	char p[300], t[80]; input_pad_t d; bool held = false; int once = -1;
	s_auto_read = true; *s_auto = 0;
	snprintf(p, sizeof p, "%s/config/autostart.txt", s_path.sd); FILE *f = fopen(p, "re");
	if (f) { if (fgets(s_auto, sizeof s_auto, f)) s_auto[strcspn(s_auto, "\r\n")] = 0; fclose(f); }
	auto_told();
	/* once for each start of the board: not again when lx-core itself had to be started again */
	if (s_path.boot && (once = open(s_path.boot, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)) >= 0) close(once);
	int i = app_at(s_auto);
	if (once < 0 || i < 0 || s_su_step >= 0 || app_running() || s_modal || lv_display_get_screen_active(s_disp[0]) != s_home) return;
	for (int k = 0; k < PAPP_MAX_PLAYERS; k++) held |= input_pad(k, &d) && d.raw;
	if (held) return;
	snprintf(t, sizeof t, "Starting %.60s", s_app[i].name); put(s_auto_text, t);
	focus(NULL); lv_bar_set_value(s_auto_bar, 0, LV_ANIM_OFF); lv_screen_load(s_auto_scr); s_auto_until = now_us() + AUTO_US;
}
static void auto_tick(void)
{
	int64_t left = s_auto_until - now_us(); int i;
	if (left > 0) { lv_bar_set_value(s_auto_bar, 100 - left * 100 / AUTO_US, LV_ANIM_OFF); return; }
	auto_stop(); if ((i = app_at(s_auto)) >= 0) app_open_from_here(i);
}

/* -- files: folders are directories in <card>/apps -- */
static void moved(const char *from, const char *to)    /* a folder is somewhere else now: what we remember goes with it */
{
	char *const k[2] = { s_last, s_auto }; size_t n = strlen(from);
	for (int i = 0; i < 2; i++) if (!strncmp(k[i], from, n) && k[i][n] == '/') {
		char t[520]; if (snprintf(t, sizeof t, "%s%s", to, k[i] + n) >= (int)sizeof s_last) continue;
		strcpy(k[i], t); if (i) auto_save(); else save_soon();
	}
}
static void move_app(const char *folder)
{
	char dir[224], to[520]; struct stat st; snprintf(dir, sizeof dir, "%s", s_target); *strrchr(dir, '/') = 0;
	const char *base = strrchr(dir, '/') + 1;
	snprintf(to, sizeof to, "%s/apps/%s%s%s", s_path.sd, folder, *folder ? "/" : "", base);
	bool taken = !lstat(to, &st);
	if (taken || rename(dir, to)) { message("Cannot move the app", taken ? "An app with the same directory name is already there." : strerror(errno)); return; }
	moved(dir, to);
	scan();
}
/* Only the empty folder goes: its apps return to the main page. Anything else in it is kept, and then the folder stays. */
static void folder_delete(void)
{
	char from[520], to[520]; struct stat st; struct dirent *e;
	for (;;) {
		DIR *d = opendir(s_target); *from = 0;
		while (d && (e = readdir(d))) if (*e->d_name != '.') {
			snprintf(from, sizeof from, "%s/%s", s_target, e->d_name); snprintf(to, sizeof to, "%s/apps/%s", s_path.sd, e->d_name);
			if (!lstat(from, &st) && S_ISDIR(st.st_mode)) break;
			*from = 0;
		}
		if (d) closedir(d);                            /* never rename while reading */
		if (!*from) break;
		if (!lstat(to, &st) || rename(from, to)) { scan(); message("Cannot delete the folder", "An app inside has the same directory name as one on the main page."); return; }
		moved(from, to);
	}
	snprintf(from, sizeof from, "%s/icon.png", s_target); unlink(from);
	bool ok = !rmdir(s_target);
	scan();
	if (!ok) message("Folder kept", "Its apps are back on the main page, but it still holds other files.");
}
static void name_open(const char *title, const char *text, bool rename_it)
{
	s_renaming = rename_it; s_pw = false; lv_textarea_set_max_length(s_name_text, MAX_NAME); put(s_name_title, title); lv_textarea_set_text(s_name_text, text);
	focus(NULL); lv_screen_load(s_name); lv_obj_add_state(s_name_text, LV_STATE_FOCUSED); s_kb_wanted = s_by_pad;
}
static void name_done(void)
{
	if (s_pw) { pw_done(); return; }
	char n[MAX_NAME * 4 + 1], p[520]; struct stat st; const char *t = lv_textarea_get_text(s_name_text);
	while (*t == ' ') t++;
	snprintf(n, sizeof n, "%s", t); size_t k = strlen(n); while (k && n[k - 1] == ' ') n[--k] = 0;
	bool bad = !k || k >= 32 || *n == '.' || n[k - 1] == '.' || strpbrk(n, "/\\:*?\"<>|");
	go_home();
	if (bad) { message("Cannot use this name", "A name cannot be empty or long, start or end with a dot, or use / \\ : * ? \" < > |"); return; }
	snprintf(p, sizeof p, "%s/apps", s_path.sd); mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/apps/%s", s_path.sd, n);
	if (!(s_renaming && !strcasecmp(n, s_target_name)) && !lstat(p, &st)) { message("Cannot use this name", "A folder or app directory already has this name."); return; }
	if (s_renaming ? rename(s_target, p) : mkdir(p, 0777)) { message(s_renaming ? "Cannot rename the folder" : "Cannot create the folder", strerror(errno)); return; }
	if (s_renaming) moved(s_target, p); else chmod(p, 0777);
	if (!s_renaming && s_target_move) move_app(n); else scan();
	s_target_move = false;
}
static int rm_one(const char *p, const struct stat *st, int t, struct FTW *f) { (void)st; (void)t; (void)f; return remove(p); }
static void remove_app(void)
{
	if (s_rm_pid) { message("Please wait", "Another app is still being removed."); return; }
	char dir[224], apps[300]; snprintf(dir, sizeof dir, "%s", s_target); *strrchr(dir, '/') = 0;
	snprintf(apps, sizeof apps, "%s/apps/", s_path.sd);
	if (strncmp(dir, apps, strlen(apps)) || !dir[strlen(apps)] || strstr(dir, "/../")) return;
	if ((s_rm_pid = fork())) { if (s_rm_pid < 0) s_rm_pid = 0; return; }
	no_rights(); _exit(nftw(dir, rm_one, 16, FTW_DEPTH | FTW_PHYS) ? 1 : 0);
}

/* -- search and typing -- */
static void find_update(void)
{
	const char *q = lv_textarea_get_text(s_find_text); int n = 0; size_t k = strlen(q); char t[40];
	focus(NULL); lv_obj_clean(s_find_grid);
	for (int i = 0; i < s_n; i++) {
		const scan_app_t *a = &s_app[s_order[i]]; bool hit = !k;
		if (a->folder || !shown(a)) continue;
		for (const char *p = a->name; *p && !hit; p++) hit = !strncasecmp(p, q, k);
		if (hit) { tile(s_find_grid, s_order[i]); n++; }
	}
	if (k && !s_auto_pick && !strncasecmp(k_store, q, k)) { tile(s_find_grid, STORE_TILE); n++; }
	if (n || !k) snprintf(t, sizeof t, k ? "%d found" : "%d apps", n); else snprintf(t, sizeof t, "No app matches");
	put(s_find_note, t);
	lv_obj_scroll_to_y(s_find_grid, 0, LV_ANIM_OFF);
	if (n) focus(lv_obj_get_child(s_find_grid, 0));
}
static void find_open(const char *text)
{
	lv_textarea_set_placeholder_text(s_find_text, s_auto_pick ? "App to start at boot" : "Search apps");
	focus(NULL); s_kb_wanted = s_by_pad; lv_textarea_set_text(s_find_text, text); lv_obj_add_state(s_find_text, LV_STATE_FOCUSED);
	lv_screen_load(s_find); find_update();
}
static void find_go(void) { lv_obj_t *t = s_focus && lv_obj_get_screen(s_focus) == s_find ? s_focus : lv_obj_get_child(s_find_grid, 0); if (t) lv_obj_send_event(t, LV_EVENT_CLICKED, NULL); }
static void on_text(lv_event_t *e) { (void)e; if (lv_display_get_screen_active(s_disp[0]) == s_find) find_update(); }
static void on_kb(lv_event_t *e)
{
	bool ok = lv_event_get_code(e) == LV_EVENT_READY;
	if (scr_now() == s_under) press(ok ? K_RUN : K_CANCEL);      /* the picker: closes its keyboard */
	else if (lv_event_get_target_obj(e) == s_find_kb) { if (ok) find_go(); else go_back(); } else if (ok) name_done(); else go_back();
}
static void on_field(lv_event_t *e) { (void)e; s_kb_wanted = true; }
static lv_obj_t *field(lv_obj_t *scr, int y, const char *hint, int max, lv_obj_t **kb, int kb_h)
{
	lv_obj_t *t = lv_textarea_create(scr);
	lv_obj_set_pos(t, EDGE + 80, y); lv_obj_set_size(t, 760, 56); lv_textarea_set_one_line(t, true); lv_textarea_set_max_length(t, max); lv_textarea_set_placeholder_text(t, hint);
	lv_obj_set_style_text_font(t, F(24), 0); lv_obj_set_style_bg_color(t, C_FIELD, 0); lv_obj_set_style_border_color(t, C_BORDER, 0);
	lv_obj_add_event_cb(t, on_field, LV_EVENT_PRESSED, NULL);
	*kb = lv_keyboard_create(scr);
	lv_obj_set_size(*kb, UI_W - 2 * EDGE, kb_h); lv_obj_align(*kb, LV_ALIGN_BOTTOM_MID, 0, -24); lv_obj_set_style_text_font(*kb, F(24), LV_PART_ITEMS); lv_keyboard_set_textarea(*kb, t);
	lv_obj_set_style_bg_color(*kb, C_ACCENT, LV_PART_ITEMS | LV_STATE_FOCUSED); lv_obj_set_style_text_color(*kb, C_TOP, LV_PART_ITEMS | LV_STATE_FOCUSED);
	lv_obj_add_event_cb(*kb, on_kb, LV_EVENT_READY, NULL); lv_obj_add_event_cb(*kb, on_kb, LV_EVENT_CANCEL, NULL);
	return t;
}
static lv_obj_t *kb_now(void)                          /* the keyboard on the screen, if this screen shows one */
{
	if (over()) return s_typing && !s_menu_on && !s_modal ? s_pk_kb : NULL;
	lv_obj_t *s = lv_display_get_screen_active(s_disp[0]), *kb = s == s_find ? s_find_kb : s == s_name ? s_name_kb : NULL;
	if (!kb || s_modal || s_menu_on) return NULL;
	bool hide = input_keyboard() && !s_kb_wanted;      /* a real one types by itself. But receivers of pads claim to be one too */
	if (hide != lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN)) { if (hide) lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN); }
	if (s == s_find) lv_obj_set_height(s_find_grid, hide ? 580 : 340);
	return hide ? NULL : kb;
}

/* -- status: clock, card, the bar at the bottom -- */
static bool file_line(const char *path, int line, char *b, size_t n)
{
	FILE *f = path ? fopen(path, "re") : NULL; bool ok = f != NULL;
	*b = 0;
	for (int i = 0; ok && i <= line; i++) ok = fgets(b, n, f) != NULL;
	if (f) fclose(f);
	if (!ok) *b = 0;
	b[strcspn(b, "\r\n")] = 0;
	return ok;
}
static void status(void)
{
	char b[200], l[100]; time_t now = time(NULL); struct tm tm; struct statvfs v; struct sysinfo si; static int slow; long mem = 0, all = 0;
	localtime_r(&now, &tm);
	if (now > 1700000000) { strftime(b, sizeof b, "%H:%M", &tm); put(s_clock, b); strftime(b, sizeof b, "%a, %d %b %Y", &tm); put(s_date, b); }
	else { put(s_clock, "--:--"); put(s_date, "Clock not set"); }
	if (slow++ % 5 == 0) {
		if (!statvfs(s_path.sd, &v) && v.f_blocks) { snprintf(b, sizeof b, "%.1f GB free", (double)v.f_bavail * v.f_frsize / 1e9); put(s_free, b); } else put(s_free, "no card");
		clock_kind_t k[2]; int n = clock_kinds(k, 2);
		if (n == 2) snprintf(b, sizeof b, "%dx %s %d + %dx %s %d MHz", k[0].cores, k[0].name, k[0].mhz, k[1].cores, k[1].name, k[1].mhz);
		else if (n) snprintf(b, sizeof b, "%d MHz x%ld", k[0].mhz, sysconf(_SC_NPROCESSORS_ONLN)); else snprintf(b, sizeof b, "%ld cores", sysconf(_SC_NPROCESSORS_ONLN));
		put(s_sys[0], b);
	}
	FILE *f = fopen("/proc/meminfo", "re");
	while (f && fgets(l, sizeof l, f)) { sscanf(l, "MemAvailable: %ld", &mem); sscanf(l, "MemTotal: %ld", &all); }
	if (f) fclose(f);
	snprintf(b, sizeof b, "%ld MB free", mem / 1024); put(s_sys[1], b);
	if (file_line("/sys/class/thermal/thermal_zone0/temp", 0, l, sizeof l)) { snprintf(b, sizeof b, "Chip %ld C", atol(l) / 1000); put(s_sys[2], b); }
	snprintf(b, sizeof b, LV_SYMBOL_USB " %d pad%s", input_pads(), input_pads() == 1 ? "" : "s"); put(s_sys[3], b);
	file_line(s_path.text, 1, l, sizeof l); put(s_sys[4], l);
	if (s_note_at && now_us() > s_note_at) { s_note_at = 0; put(s_state, LV_SYMBOL_OK " System ready"); }
	if (lv_display_get_screen_active(s_disp[0]) == s_set) {
		char in[600], net[100], pin[100], cpu[120] = "", t[1700]; clock_kind_t k[4]; int n = clock_kinds(k, 4);
		for (int i = 0, at = 0; i < n && at < (int)sizeof cpu - 40; i++) at += snprintf(cpu + at, sizeof cpu - at, "%s%dx %s up to %d MHz", i ? " + " : ", ", k[i].cores, k[i].name, k[i].top_mhz);
		input_status(in, sizeof in); file_line(s_path.text, 1, net, sizeof net); file_line(s_path.text, 2, pin, sizeof pin); sysinfo(&si);
		snprintf(t, sizeof t, "%s%s\n%dx%d, %d Hz\n%ld MB free of %ld MB\n%s, %s\n%s   %s\n%s\n%ld h %ld min",
			*g_profile.name ? g_profile.name : g_profile.board, cpu, g_disp_w, g_disp_h, g_disp_hz, mem / 1024, all / 1024, lv_label_get_text(s_free), lv_label_get_text(s_napps), *net ? net : "none", pin, in, si.uptime / 3600, si.uptime / 60 % 60);
		put(s_info, t);
	}
}

/* -- settings -- */
static void volume(int v) { char t[8]; s_volume = v; audio_volume(v); snprintf(t, sizeof t, "%d%%", v); put(s_vol_val, t); put(s_menu_vol_val, t); put(s_ask_vol_val, t); lv_slider_set_value(s_ask_vol, v, LV_ANIM_OFF); s_vol_until = now_us() + 3000000; lv_slider_set_value(s_vol, v, LV_ANIM_OFF); lv_slider_set_value(s_menu_vol, v, LV_ANIM_OFF); save_soon(); }
static void volume_told(void) { int64_t due = s_save_at; volume(s_volume); s_save_at = due; }      /* only shown: nothing new to save, but what waits to be saved still is */
static void on_volume(lv_event_t *e) { volume(lv_slider_get_value(lv_event_get_target_obj(e))); }
static void on_dev(lv_event_t *e) { (void)e; s_show_dev = lv_obj_has_state(s_dev, LV_STATE_CHECKED); save_soon(); grid_fill(NULL); }
static void on_meter(lv_event_t *e) { (void)e; s_meter = lv_obj_has_state(s_meter_sw, LV_STATE_CHECKED); save_soon(); }
static void pads_told(void);
static void wifi_told(void);
static void bt_told(void);
static void settings_show(void)
{
	char t[60]; focus(NULL); volume_told();
	if (s_show_dev) lv_obj_add_state(s_dev, LV_STATE_CHECKED); else lv_obj_remove_state(s_dev, LV_STATE_CHECKED);
	if (s_meter) lv_obj_add_state(s_meter_sw, LV_STATE_CHECKED); else lv_obj_remove_state(s_meter_sw, LV_STATE_CHECKED);
	snprintf(t, sizeof t, "%s", s_zone_i < 0 ? "Not set (UTC)" : k_zone[s_zone_i].name); put(lv_obj_get_child(s_zone, 0), t); pads_told(); auto_told(); wifi_told(); bt_told(); s_auto_pick = false;
	lv_screen_load(s_set); focus(s_vol); s_status_at = 0;
}

/* -- Settings -> Controller: every button is asked for once, on a drawing of the controller. The file is the P4 Launcher's -- */
/* Wi-Fi: the list is made again whenever something changed; the ring stays on its network */
static wifi_net_t s_nets[WIFI_NETS], s_net; static int s_nnets; static unsigned s_wifi_gen;
static void wifi_told(void) { const wifi_t *w = wifi_state(); put(lv_obj_get_child(s_wifi, 0), !w->there ? "Not available" : w->on ? w->ssid : w->off ? "Off" : "Not connected"); }
static void on_net(lv_event_t *e)
{
	const wifi_t *w = wifi_state(); char t[160]; s_net = s_nets[(int)(intptr_t)lv_obj_get_user_data(lv_event_get_target_obj(e))];
	if (s_net.known) {
		if (s_net.on) snprintf(t, sizeof t, "Connected.\nAddress: %s", *w->ip ? w->ip : "none yet"); else snprintf(t, sizeof t, "This network and its password are known.");
		modal_open(s_net.ssid, t); if (s_net.on) modal_add("OK", A_CLOSE, false); else modal_add("Connect", A_WIFI_JOIN, false);
		modal_add("Forget", A_WIFI_FORGET, true); if (!s_net.on) modal_add("Cancel", A_CLOSE, false);
	} else if (s_net.other) message(s_net.ssid, "It cannot be used: it needs more than a password, or a kind of protection this board does not have.");
	else if (!s_net.lock) { snprintf(t, sizeof t, "This network has no password: others can read what is sent."); modal_open(s_net.ssid, t); modal_add("Connect", A_WIFI_JOIN, false); modal_add("Cancel", A_CLOSE, false); }
	else { snprintf(t, sizeof t, "Password of %s", s_net.ssid); name_open(t, "", false); s_pw = true; lv_textarea_set_max_length(s_name_text, 64); }
}
static void pw_done(void)
{
	char p[80]; snprintf(p, sizeof p, "%s", lv_textarea_get_text(s_name_text)); size_t k = strlen(p);
	if (k < 8 || (k == 64 && strspn(p, "0123456789abcdefABCDEF") < 64)) { message("Wi-Fi", "The password has at least 8 and at most 63 characters."); return; }
	lv_textarea_set_text(s_name_text, ""); wifi_join(s_net.ssid, p); explicit_bzero(p, sizeof p); wifi_show();
}
static void on_wifi_sw(lv_event_t *e) { (void)e; wifi_off(!lv_obj_has_state(s_wifi_sw, LV_STATE_CHECKED)); }
static lv_obj_t *list_row(lv_obj_t *list, int i, const char *name, const char *right, int dbm, const char *sym, bool on, lv_event_cb_t cb)      /* sym in place of the bars */
{
	int bars = dbm > -55 ? 4 : dbm > -65 ? 3 : dbm > -75 ? 2 : 1;
	lv_obj_t *r = box(list, 0, 0, UI_W - 2 * EDGE, 56); fill(r, C_PANEL, 12, 1); goal(r, 12); lv_obj_set_style_bg_color(r, C_FOCUS, LV_STATE_PRESSED);
	lv_obj_set_user_data(r, (void *)(intptr_t)i); lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *l = label(r, F(24), on ? C_ACCENT : C_TEXT, name); lv_obj_set_width(l, 760); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_align(l, LV_ALIGN_LEFT_MID, 84, 0);
	lv_obj_align(label(r, F(20), C_DIM, right), LV_ALIGN_RIGHT_MID, -22, 0);
	if (sym) lv_obj_align(label(r, F(24), C_ACCENT, sym), LV_ALIGN_LEFT_MID, 26, 0);
	else for (int k = 0; k < 4; k++) fill(box(r, 24 + k * 10, 32 - k * 7, 7, 10 + k * 7), k < bars ? C_ACCENT : C_FIELD, 2, 0);
	return r;
}
/* Where Bluetooth and Wi-Fi share a radio that cannot do both at once: said on the Wi-Fi screen, and once for some seconds on the home screen */
#define RADIO_TEXT "Bluetooth gamepad: Wi-Fi on 2.4 GHz may be slow or stop. Use 5 GHz, a cable or a USB gamepad."
enum { RADIO_WAIT_US = 40000000, RADIO_GIVE_UP_US = 120000000, RADIO_SHOW_US = 12000000 };      /* after joining, sbc-wifi-band needs up to 30 s to go to 5 GHz */
static lv_obj_t *s_radio_box, *s_wifi_warn; static bool s_radio_ask, s_radio_told, s_radio_done; static int64_t s_radio_from, s_radio_since, s_radio_until;
static bool radio_bt_pad(void) { input_pad_t d; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (input_pad(i, &d) && d.bt) return true; return false; }
static bool radio_shared(void) { const wifi_t *w = wifi_state(); return g_profile.bt_stops_24ghz && w->on && w->mhz && w->mhz < 3000 && radio_bt_pad(); }
static bool radio_cable(void) { char l[100]; const char *ip = wifi_state()->ip; return *ip && file_line(s_path.text, 1, l, sizeof l) && *l && strncmp(l, "no network", 10) && strcmp(l, ip); }      /* it has another address than Wi-Fi's */
static void radio_look(int64_t now, int64_t *next)
{
	if (!g_profile.bt_stops_24ghz) return;
	const wifi_t *w = wifi_state(); bool home = !app_running() && lv_display_get_screen_active(s_disp[0]) == s_home && !s_modal && !over();
	if (s_radio_until && (now >= s_radio_until || !home)) { s_radio_until = 0; hide(s_radio_box, true); }
	if (s_radio_until && s_radio_until < *next) *next = s_radio_until;
	if (!radio_bt_pad()) { s_radio_done = s_radio_ask = false; s_radio_from = 0; return; }
	s_radio_ask = home && !s_radio_told && !s_radio_done;
	if (!s_radio_ask) { s_radio_from = 0; return; }
	if (!s_radio_from) { s_radio_from = now; s_radio_since = 0; }
	if (w->there && w->on && w->mhz) {
		if (w->mhz >= 3000 || radio_cable()) { s_radio_done = true; s_radio_ask = false; return; }
		if (!s_radio_since) s_radio_since = now;
		if (now - s_radio_since >= RADIO_WAIT_US) { s_radio_told = true; s_radio_ask = false; s_radio_until = now + RADIO_SHOW_US; hide(s_radio_box, false); lv_obj_move_foreground(s_radio_box); if (s_radio_until < *next) *next = s_radio_until; return; }
		if (s_radio_since + RADIO_WAIT_US < *next) *next = s_radio_since + RADIO_WAIT_US;
	} else s_radio_since = 0;
	if (!s_radio_since && now - s_radio_from >= RADIO_GIVE_UP_US) s_radio_done = true;      /* no Wi-Fi here */
}
static void wifi_draw(void)
{
	const wifi_t *w = wifi_state(); char t[200], at[33] = ""; int y = lv_obj_get_scroll_y(s_wifi_list); bool in = s_focus && lv_obj_get_parent(s_focus) == s_wifi_list;
	if (in) snprintf(at, sizeof at, "%s", s_nets[(int)(intptr_t)lv_obj_get_user_data(s_focus)].ssid);
	s_wifi_gen = w->gen; hide(s_wifi_sw, !w->there || !w->nknown);
	if (w->off) lv_obj_remove_state(s_wifi_sw, LV_STATE_CHECKED); else lv_obj_add_state(s_wifi_sw, LV_STATE_CHECKED);
	if (!w->there) snprintf(t, sizeof t, "Wi-Fi is not available"); else if (*w->note) snprintf(t, sizeof t, "%s", w->note);
	else if (w->on) snprintf(t, sizeof t, "Connected to %s%s%s", w->ssid, *w->ip ? ", address " : ", waiting for an address", w->ip);
	else snprintf(t, sizeof t, w->off ? "Wi-Fi is off" : !w->scanned ? "Looking for networks" : w->n ? "Choose a network" : "No network found");
	put(s_wifi_note, t);
	bool warn = radio_shared() && !w->off; hide(s_wifi_warn, !warn); lv_obj_set_pos(s_wifi_list, EDGE - 8, warn ? 132 : 104); lv_obj_set_height(s_wifi_list, UI_H - (warn ? 140 : 112));
	if (in) focus(NULL);
	lv_obj_clean(s_wifi_list); s_nnets = w->there && !w->off ? w->n : 0; memcpy(s_nets, w->net, sizeof s_nets);
	for (int i = 0; i < s_nnets; i++) {
		const wifi_net_t *n = &s_nets[i];
		lv_obj_t *r = list_row(s_wifi_list, i, n->ssid, n->on ? "Connected" : n->known ? "Known" : n->lock ? "" : "No password", n->signal, NULL, n->on, on_net);
		if (in && !strcmp(at, n->ssid)) focus(r);
	}
	lv_obj_update_layout(s_wifi_list); lv_obj_scroll_to_y(s_wifi_list, y, LV_ANIM_OFF); if (s_focus && lv_obj_get_parent(s_focus) == s_wifi_list) lv_obj_scroll_to_view(s_focus, LV_ANIM_OFF);
	if (!s_focus && !s_modal && s_nnets) focus(lv_obj_get_child(s_wifi_list, 0));
}
static void wifi_show(void) { focus(NULL); s_pw = false; lv_textarea_set_text(s_name_text, ""); lv_screen_load(s_wifi_scr); wifi_use(true, true); wifi_draw(); }
static void wifi_look(void)                            /* asks only while its screen or the settings are shown */
{
	lv_obj_t *s = lv_display_get_screen_active(s_disp[0]); bool idle = !app_running(), l = idle && s == s_wifi_scr;
	wifi_use(l || s_radio_ask || (idle && (s == s_set || su_on(SU_NET) || (s == s_name && s_pw))), l);
	if (wifi_state()->gen != s_wifi_gen) { if (l) wifi_draw(); else if (s == s_set) { s_wifi_gen = wifi_state()->gen; wifi_told(); } }
}

/* Bluetooth: like Wi-Fi, but choosing one that is not paired yet pairs it at once */
static bt_dev_t s_btds[BT_DEVS], s_btd; static unsigned s_bt_gen;
static void bt_told(void)
{
	const bt_t *b = bt_state(); int on = 0; const char *n = ""; char t[80]; for (int i = 0; i < b->n; i++) if (b->dev[i].on && !on++) n = b->dev[i].name;
	if (!b->there) snprintf(t, sizeof t, "%s", b->known ? "Not available" : "..."); else if (on == 1) snprintf(t, sizeof t, "%s", n); else if (on) snprintf(t, sizeof t, "%d connected", on); else snprintf(t, sizeof t, "Nothing connected");
	put(lv_obj_get_child(s_bt, 0), t);
}
static void on_bt(lv_event_t *e)
{
	s_btd = s_btds[(int)(intptr_t)lv_obj_get_user_data(lv_event_get_target_obj(e))];
	if (bt_state()->busy) return;
	if (!s_btd.paired) { bt_pair(s_btd.addr); return; }
	modal_open(s_btd.name, s_btd.on ? "Connected." : "It is known here. Switch it on, and it connects by itself."); if (s_btd.on) modal_add("OK", A_CLOSE, false); else modal_add("Connect", A_BT_JOIN, false);
	modal_add("Forget", A_BT_FORGET, true); if (!s_btd.on) modal_add("Cancel", A_CLOSE, false);
}
static void bt_draw(void)
{
	const bt_t *b = bt_state(); char at[18] = "", t[200]; int y = lv_obj_get_scroll_y(s_bt_list); bool in = s_focus && lv_obj_get_parent(s_focus) == s_bt_list;
	if (in) snprintf(at, sizeof at, "%s", s_btds[(int)(intptr_t)lv_obj_get_user_data(s_focus)].addr);
	s_bt_gen = b->gen;
	if (*b->key) snprintf(t, sizeof t, "Type this on the new keyboard, then press Enter: %s", b->key); else snprintf(t, sizeof t, "%s", *b->note ? b->note : !b->known ? "" : b->there ? "Looking for controllers, keyboards and mice" : "Bluetooth is not available");
	put(s_bt_note, t); put(s_bt_key, b->key); hide(s_bt_wait, b->n || !b->there);
	if (in) focus(NULL);
	lv_obj_clean(s_bt_list); memcpy(s_btds, b->dev, sizeof s_btds);
	for (int i = 0; i < b->n; i++) {
		const bt_dev_t *d = &s_btds[i]; lv_obj_t *r = list_row(s_bt_list, i, d->name, d->on ? "Connected" : d->paired ? "Known" : "New", 0, *d->kind == 'k' ? LV_SYMBOL_KEYBOARD : *d->kind == 'm' ? LV_SYMBOL_GPS : LV_SYMBOL_PLAY, d->on, on_bt);
		if (in && !strcmp(at, d->addr)) focus(r);
	}
	lv_obj_update_layout(s_bt_list); lv_obj_scroll_to_y(s_bt_list, y, LV_ANIM_OFF); if (s_focus && lv_obj_get_parent(s_focus) == s_bt_list) lv_obj_scroll_to_view(s_focus, LV_ANIM_OFF);
	if (!s_focus && !s_modal && b->n) focus(lv_obj_get_child(s_bt_list, 0));
}
static void bt_show(void) { focus(NULL); lv_screen_load(s_bt_scr); bt_use(true, true); bt_draw(); }
static void bt_look(void)
{
	lv_obj_t *s = lv_display_get_screen_active(s_disp[0]); bool idle = !app_running(), l = idle && s == s_bt_scr;
	bool su = idle && su_on(SU_FIND); bt_use(l || su || (idle && s == s_set), l || su);
	if (bt_state()->gen != s_bt_gen) { if (l) bt_draw(); else if (s == s_set) { s_bt_gen = bt_state()->gen; bt_told(); } }
}

/* The Store: the list of lx-store, by category. What is installed is known from the card: same id. */
static char s_st_id[32], s_st_want[32], s_st_tab[16]; static unsigned s_st_gen, s_st_moved; static lv_obj_t *s_st_busy; static lv_image_dsc_t *s_st_img; static long long s_st_serial;
static char s_st_fresh[32]; static unsigned s_st_done;      /* just installed: the card was not read again yet; an app's page is open */
static bool st_fresh(const store_app_t *a) { return !strcmp(a->id, s_st_fresh); }
static int st_have(const store_app_t *a) { for (int i = 0; i < s_n; i++) if (!s_app[i].folder && !strcmp(s_app[i].id, a->id)) return i; return -1; }
static bool st_newer(const char *a, const char *b)      /* 1.10 is newer than 1.9 */
{
	for (;;) {
		while (*a && !isdigit((unsigned char)*a)) a++;
		while (*b && !isdigit((unsigned char)*b)) b++;
		if (!*a) return false;
		if (!*b) { while (*a) if (strchr("123456789", *a)) return true; else a++; return false; }       /* 1.0.0 is not newer than 1.0 */
		char *x, *y; unsigned long i = strtoul(a, &x, 10), j = strtoul(b, &y, 10); if (i != j) return i > j;
		a = x; b = y;
	}
}
static bool st_update(const store_app_t *a) { int i = st_have(a); return i >= 0 && !st_fresh(a) && st_newer(a->version, s_app[i].version); }
static int st_updates(void) { const store_t *s = store_state(); int n = 0; for (int i = 0; i < s->known; i++) n += st_update(&s->app[i]); return n; }
static void st_size(char *t, size_t n, long long b) { snprintf(t, n, b < 1000000 ? "%.0f kB" : b < 100000000 ? "%.1f MB" : "%.0f MB", b < 1000000 ? (b + 999) / 1000.0 : b / 1e6); }
static void st_right(char *t, size_t n, int i)
{
	const store_t *s = store_state(); const store_app_t *a = &s->app[i];
	if (s->busy == i) snprintf(t, n, "%d%%", s->percent); else if (st_have(a) >= 0 || st_fresh(a)) snprintf(t, n, "%s", st_update(a) ? "Update" : "Installed");
	else if (!a->usable) snprintf(t, n, "Needs a newer launcher"); else st_size(t, n, a->size);
}
static void st_page(int i)
{
	const store_t *s = store_state(); const store_app_t *a = &s->app[i]; char t[700], z[24]; int h = st_have(a); bool up = st_update(a); st_size(z, sizeof z, a->size); snprintf(s_st_id, sizeof s_st_id, "%s", a->id);
	int n = snprintf(t, sizeof t, "%s\n\nVersion %s, %s", a->text, a->version, z); if (up) n += snprintf(t + n, sizeof t - n, ". On the card: %s", *s_app[h].version ? s_app[h].version : "unknown");
	snprintf(t + n, sizeof t - n, "\nLicence: %s\nSource: %s", a->license, a->source);
	modal_open(a->name, t);
	if (s->busy == i) modal_add("Stop", A_ST_STOP, true);
	else {
		if (a->usable && s->busy < 0 && !st_fresh(a) && (h < 0 || up)) modal_add(up ? LV_SYMBOL_DOWNLOAD " Update" : LV_SYMBOL_DOWNLOAD " Install", A_ST_GET, false);
		if (h >= 0) { snprintf(s_target, sizeof s_target, "%s", s_app[h].path); snprintf(s_target_name, sizeof s_target_name, "%s", s_app[h].name); modal_add(LV_SYMBOL_PLAY " Start", A_ST_START, false); modal_add(LV_SYMBOL_TRASH " Remove", A_REMOVE, true); }
	}
	modal_add("Close", A_CLOSE, false); s_st_open = true;
}
static void on_st(lv_event_t *e) { st_page((int)(intptr_t)lv_obj_get_user_data(lv_event_get_target_obj(e))); }
static int st_cats(const char *c[8])                   /* in the order of the list; "All" is number 0, and what can be updated is last */
{
	const store_t *s = store_state(); int n = 1; bool up = false; c[0] = "All";
	for (int i = 0; i < s->n; i++) { up |= st_update(&s->app[i]); int k = 1; while (k < n && strcmp(c[k], s->app[i].cat)) k++; if (k == n && n < 7 && *s->app[i].cat) c[n++] = s->app[i].cat; }
	if (up) c[n++] = "updates";
	return n;
}
static void st_tab(int k) { const char *c[8]; int n = st_cats(c); snprintf(s_st_tab, sizeof s_st_tab, "%s", c[(k + n) % n]); *s_st_id = 0; focus(NULL); lv_obj_scroll_to_y(s_st_list, 0, LV_ANIM_OFF); store_draw(); }
static int st_tab_now(void) { const char *c[8]; int n = st_cats(c); for (int i = 0; i < n; i++) if (!strcmp(c[i], s_st_tab)) return i; return 0; }
static void st_scanned(void)                           /* the card was read: what was installed is an app now */
{
	bool page = *s_st_fresh && s_st_open && s_modal && !strcmp(s_st_fresh, s_st_id); *s_st_fresh = 0; store_draw();
	for (int i = 0; page && i < store_state()->n; i++) if (!strcmp(store_state()->app[i].id, s_st_id)) { st_page(i); break; }
}
static void store_draw(void)
{
	if (lv_display_get_screen_active(s_disp[0]) != s_st_scr) return;
	const store_t *s = store_state(); const char *c[8]; int n = st_cats(c), tab = st_tab_now(), y = lv_obj_get_scroll_y(s_st_list), shown = 0; char t[200]; bool up = !strcmp(c[tab], "updates"), in = s_focus && lv_obj_get_parent(s_focus) == s_st_list, on_tab = s_focus && lv_obj_get_parent(s_focus) == s_st_tabs; lv_obj_t *f = NULL;
	s_st_gen = s->gen; s_st_busy = NULL;
	if (in || on_tab) { if (in && !lv_obj_get_user_data(s_focus) && !s->n) in = false; focus(NULL); }
	if (*s->note) snprintf(t, sizeof t, "%s", s->note); else if (s->busy >= 0) snprintf(t, sizeof t, "Installing %s", s->app[s->busy].name); else snprintf(t, sizeof t, "%d app%s for this board", s->n, s->n == 1 ? "" : "s");
	put(s_st_note, t); lv_obj_clean(s_st_list); lv_obj_clean(s_st_tabs);
	for (int i = 0; s->n && i < n; i++) { snprintf(t, sizeof t, "%c%s", toupper((unsigned char)*c[i]), c[i] + 1); lv_obj_t *b = button(s_st_tabs, 0, 0, 140, 40, i == tab ? C_BLUE : C_FIELD, t, A_ST_TAB + i); lv_obj_add_event_cb(b, on_gone, LV_EVENT_DELETE, NULL); if (on_tab && i == tab) f = b; }
	if (s->failed) { lv_obj_t *b = button(s_st_list, 0, 0, 220, 52, C_BLUE, LV_SYMBOL_REFRESH " Try again", A_ST_AGAIN); lv_obj_add_event_cb(b, on_gone, LV_EVENT_DELETE, NULL); f = b; }
	for (int i = 0; i < s->n; i++) {
		const store_app_t *a = &s->app[i]; if (up ? !st_update(a) : tab && strcmp(a->cat, c[tab])) continue;
		lv_obj_t *r = box(s_st_list, 0, 0, UI_W - 2 * EDGE, 76); fill(r, C_PANEL, 12, 1); goal(r, 12); lv_obj_set_style_bg_color(r, C_FOCUS, LV_STATE_PRESSED); lv_obj_set_user_data(r, (void *)(intptr_t)i); lv_obj_add_event_cb(r, on_st, LV_EVENT_CLICKED, NULL); lv_obj_add_event_cb(r, on_gone, LV_EVENT_DELETE, NULL);
		if (a->icon && s_st_img) {
			s_st_img[i] = (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, .w = SCAN_ICON, .h = SCAN_ICON, .stride = SCAN_ICON * 4 }, .data_size = SCAN_ICON * SCAN_ICON * 4, .data = (const uint8_t *)store_icon(i) };
			lv_obj_t *p = lv_image_create(r); lv_image_set_src(p, &s_st_img[i]); lv_obj_set_size(p, 60, 60); lv_image_set_inner_align(p, LV_IMAGE_ALIGN_STRETCH); lv_obj_align(p, LV_ALIGN_LEFT_MID, 10, 0);
		} else { lv_obj_t *p = box(r, 10, 8, 60, 60); char first[2] = { toupper((unsigned char)*a->name), 0 }; fill(p, C_FIELD, 12, 0); lv_obj_center(label(p, F(28), C_DIM, first)); }
		lv_obj_t *l = label(r, F(24), C_TEXT, a->name); lv_obj_set_pos(l, 88, 10); lv_obj_set_size(l, 800, 30); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
		l = label(r, F(16), C_DIM, a->text); lv_obj_set_pos(l, 88, 44); lv_obj_set_size(l, 830, 20); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
		st_right(t, sizeof t, i); l = label(r, F(20), s->busy == i || st_update(a) ? C_ACCENT : st_have(a) >= 0 || st_fresh(a) ? C_GREEN : C_DIM, t); lv_obj_align(l, LV_ALIGN_RIGHT_MID, -22, 0);
		if (s->busy == i) s_st_busy = l;
		if ((!f && !on_tab && !shown++) || (!on_tab && !strcmp(a->id, s_st_id))) f = r;
	}
	lv_obj_update_layout(s_st_list); lv_obj_scroll_to_y(s_st_list, y, LV_ANIM_OFF);
	if (s_modal) { if (f) s_modal_back = f; } else if (!s_focus || in) focus(f);
	if (f && lv_obj_get_parent(f) == s_st_list) lv_obj_scroll_to_view(f, LV_ANIM_OFF);
	(void)in;
}
static void store_show(const char *id)
{
	focus(NULL); *s_st_tab = 0; snprintf(s_st_want, sizeof s_st_want, "%s", id ? id : ""); if (!s_st_img) s_st_img = calloc(STORE_MAX, sizeof *s_st_img);
	lv_obj_clean(s_st_list); lv_screen_load(s_st_scr); store_use(true); store_draw();
}
static void store_look(void)
{
	const store_t *s = store_state(); lv_obj_t *now = lv_display_get_screen_active(s_disp[0]); bool on = !app_running() && (now == s_st_scr || su_on(SU_PICK) || su_on(SU_GET));
	if (now == s_st_scr && !on && s->busy < 0 && s->n) { focus(NULL); lv_obj_clean(s_st_list); }      /* its pictures go with lx-store */
	store_use(on);
	if (s->serial != s_st_serial) { s_st_serial = s->serial; save_soon(); }
	if (!on) return;
	if (s_focus && lv_obj_get_parent(s_focus) == s_st_list && s->n) snprintf(s_st_id, sizeof s_st_id, "%s", s->app[(int)(intptr_t)lv_obj_get_user_data(s_focus)].id);
	if (s->done != s_st_done) { s_st_done = s->done; if (s->last < s->n) snprintf(s_st_fresh, sizeof s_st_fresh, "%s", s->app[s->last].id); s_scan_at = now_us(); }
	if (s->gen != s_st_gen) store_draw();
	if (s->moved != s_st_moved) { s_st_moved = s->moved; char t[60]; if (s_st_busy) { st_right(t, sizeof t, s->busy); put(s_st_busy, t); } }
	if (*s_st_want && s->ready && s_scanned && !s_modal) {
		int i = 0; while (i < s->n && strcmp(s->app[i].id, s_st_want)) i++;
		*s_st_want = 0; if (i < s->n) { snprintf(s_st_id, sizeof s_st_id, "%s", s->app[i].id); store_draw(); st_page(i); } else message("Store", "This app is not in the Store.");
	}
}

enum { STEPS = 16, STEP_US = 6000000, STOP_US = 2000000 };
static const struct { const char *name, *sony, *text; uint8_t bit; struct { int16_t x, y, rx, ry; } at[2]; } k_step[STEPS] = {      /* where it is, in 400 x 220: Xbox style, PlayStation */
	{ "D-pad up", NULL, "", 16, { { 150, 137, 11, 11 }, { 104, 87, 11, 11 } } },   { "D-pad down", NULL, "", 17, { { 150, 163, 11, 11 }, { 104, 113, 11, 11 } } },
	{ "D-pad left", NULL, "", 18, { { 137, 150, 11, 11 }, { 91, 100, 11, 11 } } }, { "D-pad right", NULL, "", 19, { { 163, 150, 11, 11 }, { 117, 100, 11, 11 } } },
	{ "A", "A (cross)", "A", 0, { { 296, 119, 13, 13 }, { 296, 119, 13, 13 } } },  { "B", "B (circle)", "B", 1, { { 315, 100, 13, 13 }, { 315, 100, 13, 13 } } },
	{ "X", "X (square)", "X", 2, { { 277, 100, 13, 13 }, { 277, 100, 13, 13 } } }, { "Y", "Y (triangle)", "Y", 3, { { 296, 81, 13, 13 }, { 296, 81, 13, 13 } } },
	{ "L1", NULL, "L1", 4, { { 102, 47, 36, 11 }, { 102, 47, 36, 11 } } }, { "R1", NULL, "R1", 5, { { 298, 47, 36, 11 }, { 298, 47, 36, 11 } } },
	{ "L2", NULL, "L2", 6, { { 100, 22, 26, 12 }, { 100, 22, 26, 12 } } }, { "R2", NULL, "R2", 7, { { 300, 22, 26, 12 }, { 300, 22, 26, 12 } } },
	{ "SELECT", "SELECT (Share)", "", 8, { { 176, 100, 14, 8 }, { 146, 72, 8, 12 } } }, { "START", "START (Options)", "", 9, { { 224, 100, 14, 8 }, { 254, 72, 8, 12 } } },
	{ "L3: push the left stick in", NULL, "L3", 10, { { 110, 100, 21, 21 }, { 154, 150, 21, 21 } } }, { "R3: push the right stick in", NULL, "R3", 11, { { 250, 150, 21, 21 }, { 246, 150, 21, 21 } } },
};
static lv_obj_t *s_map_scr, *s_map_title, *s_map_pic, *s_map_key[STEPS], *s_map_text, *s_map_note, *s_map_bar;
static int s_step = -1, s_map_player, s_last_pad, s_mapped_n; static uint8_t s_map[20]; static bool s_armed, s_unmap, s_map_quiet; static int64_t s_step_at, s_down_at; static pid_t s_map_pid;

static int pad_chosen(input_pad_t *o)                  /* the one that was used last, else the first; -1 = none */
{
	if (input_pad(s_last_pad, o)) return s_last_pad;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (input_pad(i, o)) return i;
	return -1;
}
static void pads_told(void) { input_pad_t d; char t[100]; if (pad_chosen(&d) < 0) snprintf(t, sizeof t, "None connected"); else snprintf(t, sizeof t, "%.60s", d.name); put(lv_obj_get_child(s_pads, 0), t); }
static void pads_menu(void)
{
	input_pad_t d; char t[120]; s_map_player = pad_chosen(&d);
	if (s_map_player < 0) { message("Controller", "Connect a controller first."); return; }
	snprintf(t, sizeof t, "Player %d: %s", s_map_player + 1, d.name);
	modal_open(t, d.own ? "Its buttons are as you have set them." : "If its buttons do the wrong things, press them one by one here. This is kept for all controllers of this model.");
	if (d.wheel) {
		snprintf(t, sizeof t, "Rotation: %d degrees", d.range); modal_add(t, A_ROTATION, false);
		snprintf(t, sizeof t, "Force strength: %s", !d.spring ? "Off" : d.spring < 38 ? "Light" : d.spring < 63 ? "Medium" : "Strong"); modal_add(t, A_FORCE, false);
	}
	modal_add("Set its buttons", A_MAP, false); if (d.own) modal_add("Remove my settings", A_UNMAP, false);
	modal_add("Cancel", A_CLOSE, false);
}
static void wheel_next(int a)                          /* 200, 500, 900 degrees; off, light, medium, strong as on the P4. Felt at once */
{
	input_pad_t d;
	if (s_map_pid || !input_pad(s_map_player, &d) || !d.wheel) return;
	if (a == A_ROTATION) d.range = d.range < 500 ? 500 : d.range < 900 ? 900 : 200;
	else d.spring = !d.spring ? 25 : d.spring < 38 ? 50 : d.spring < 63 ? 75 : 0;
	s_map_quiet = true; s_unmap = false; s_map_pid = input_pad_wheel(s_map_player, d.range, d.spring);
	lv_obj_t *back = s_modal_back; pads_menu(); s_modal_back = back;
	if (a == A_FORCE) { lv_obj_t *b = lv_obj_get_child(s_modal, 0); focus(lv_obj_get_child(b, 3)); }
}
static void step_show(void)
{
	input_pad_t d; char t[80]; bool sony = input_pad(s_map_player, &d) && d.vid == 0x054C && k_step[s_step].sony;
	snprintf(t, sizeof t, "Press %s", sony ? k_step[s_step].sony : k_step[s_step].name); put(s_map_text, t);
	snprintf(t, sizeof t, "Button %d of %d. No such button? Wait a moment.", s_step + 1, STEPS); put(s_map_note, t);
	for (int i = 0; i < STEPS; i++) {
		bool done = false; for (int k = 0; k < 20; k++) done |= s_map[k] == k_step[i].bit;
		lv_obj_set_style_bg_color(s_map_key[i], i == s_step ? C_ACCENT : done ? C_GREEN : C_FIELD, 0);
		lv_obj_set_style_text_color(s_map_key[i], i == s_step || done ? C(0) : C_TEXT, 0);
	}
	lv_bar_set_value(s_map_bar, s_step, LV_ANIM_OFF); s_step_at = now_us();
}
static void map_begin(void)
{
	input_pad_t d;
	if (!input_pad(s_map_player, &d)) { pads_menu(); return; }
	bool drawn = d.kind == PAPP_PAD_GAMEPAD; int ps = d.vid == 0x054C;
	memset(s_map, 0xFF, sizeof s_map); s_mapped_n = 0; s_armed = false; s_down_at = 0; s_step = 0; s_held = 0; focus(NULL);
	hide(s_map_pic, !drawn);
	for (int i = 0; i < STEPS; i++) { lv_obj_set_pos(s_map_key[i], 2 * (k_step[i].at[ps].x - k_step[i].at[ps].rx), 2 * (k_step[i].at[ps].y - k_step[i].at[ps].ry)); lv_obj_set_size(s_map_key[i], 4 * k_step[i].at[ps].rx, 4 * k_step[i].at[ps].ry); }
	lv_obj_align(s_map_text, LV_ALIGN_TOP_MID, 0, drawn ? 520 : 270); lv_obj_align(s_map_note, LV_ALIGN_TOP_MID, 0, drawn ? 588 : 340); lv_obj_align(s_map_bar, LV_ALIGN_TOP_MID, 0, drawn ? 628 : 380);
	put(s_map_title, d.name); step_show(); lv_screen_load(s_map_scr);
}
static void map_end(const char *text) { s_step = -1; if (s_su_step >= 0) { su_show(); if (text) message("Controller", text); su_mapped(text); return; } settings_show(); focus(s_pads); if (text) message("Controller", text); }
static void map_feed(void)                             /* a button went down or up, or time passed */
{
	input_pad_t d; int64_t now = now_us(); bool next;
	if (s_step < 0) return;
	if (!input_pad(s_map_player, &d)) { map_end("The controller is gone. Nothing was changed."); return; }
	if (!d.raw) { s_armed = true; s_down_at = 0; }
	else if (s_down_at && now - s_down_at >= STOP_US) { map_end(NULL); return; }
	next = s_step < STEPS && now - s_step_at >= STEP_US;
	if (s_armed && d.raw) {
		int b = __builtin_ctz(d.raw); s_armed = false; s_down_at = now;
		if (s_step < STEPS && b < 20 && s_map[b] == 0xFF) { s_map[b] = k_step[s_step].bit; s_mapped_n++; next = true; }
	}
	if (next && ++s_step < STEPS) step_show();
	if (s_step < STEPS || d.raw) return;                 /* done once the last one is let go: it must not be a press in the settings */
	if (s_mapped_n < 4) { map_end("Fewer than 4 buttons were pressed. Nothing was changed."); return; }
	for (int i = 0; i < 20; i++) if (s_map[i] == 0xFF) {   /* not asked for or not pressed: as it was, unless another button does that now */
		bool taken = false; for (int k = 0; k < 20; k++) taken |= s_map[k] == i;
		if (!taken) s_map[i] = i;
	}
	map_end(NULL); s_unmap = false; s_map_pid = input_pad_map(s_map_player, s_map);
}
static void map_saved(int st)
{
	int r = WIFEXITED(st) ? WEXITSTATUS(st) : 1; s_map_pid = 0;
	if (!r) input_reload();
	if (s_map_quiet) { s_map_quiet = false; if (!r) { input_pad_t d; if (s_modal && input_pad(s_map_player, &d) && d.wheel) pads_told(); return; } }
	if (app_running() || (s_su_step >= 0 && !r)) return;
	message("Controller", r == 2 ? "Without a card this lasts until the controller is disconnected." : r ? "The settings could not be written to the card." : s_unmap ? "Your settings for it are removed." : "The buttons are set. They are kept on the card, in config/gamepads_mine.txt.");
}

/* -- the first start, as the P4's setup: the card, a controller, time zone, network, clock, newer system, apps. A new system knows no controller yet, so
 *    everything up to there goes on by itself. The start-up scripts say in a file (--setup) how far the card is; how far we are is in <data>/setup.txt -- */
enum { SU_NEXT = A_SU, SU_BACK, SU_SKIP, SU_WIFI, SU_AGAIN, SU_GET_SYS, SU_RESTART, SU_GET_APPS, SU_STOP, SU_FIELD, SU_CAT = SU_FIELD + 5, SU_CATS = 7 };
enum { MAP_WAIT_US = 30000000, CLOCK_WAIT_US = 15000000, LOOK_WAIT_US = 25000000, GONE_US = 5000000, LOST_US = 10000000 };
static int s_su_back = SU_HELLO, s_su_focus, s_su_cur = -1, s_su_left, s_su_all, s_su_ncat; static bool s_su_dirty, s_su_checked, s_su_mapped, s_su_nopad, s_su_armed, s_su_made, s_su_again, s_su_install, s_su_picked;
static int64_t s_su_at, s_su_seen, s_su_bt_at, s_su_gone; static unsigned s_su_gen, s_su_done; static char s_su_card[200], s_su_bad[400]; static struct tm s_su_tm;
/* the same search without the rest: s_su_only, whenever the launcher has nobody to press its buttons */
static bool s_su_only, s_su_paired; static lv_obj_t *s_su_prev; static char s_su_old[18]; static int64_t s_su_old_at;
static lv_obj_t *s_su_text, *s_su_big, *s_su_bar; static struct { char name[16]; bool on; } s_su_cat[SU_CATS]; static uint8_t *s_su_q;      /* s_su_q: the apps that are still to come */

static bool su_online(void) { char l[100]; return file_line(s_path.text, 1, l, sizeof l) && *l && strncmp(l, "no network", 10); }
static bool su_clock(void) { return time(NULL) > 1700000000; }
static void su_save(const char *t)
{
	char p[300], n[310]; snprintf(p, sizeof p, "%s/setup.txt", s_path.data); snprintf(n, sizeof n, "%s.new", p);
	FILE *f = fopen(n, "we"); if (!f) return;
	bool bad = fprintf(f, "%s\n", t) < 0 || fflush(f) || fsync(fileno(f)); bad |= fclose(f) != 0; if (bad || rename(n, p)) unlink(n);
}
static void su_go(int step)
{
	char t[20]; s_su_step = step; s_su_at = now_us(); s_su_dirty = true; s_su_focus = 0; if (s_focus && lv_obj_get_screen(s_focus) == s_su) focus(NULL); s_su_seen = s_su_gone = 0; s_su_armed = false;
	if (!s_su_only && step != SU_FIND && step != SU_PAD && !(s_su_again && step == SU_HELLO)) { snprintf(t, sizeof t, "step %d", step); su_save(t); }
	if (step == SU_CLOCK) { time_t b = 1798761600, now = su_clock() ? time(NULL) : b; localtime_r(&now, &s_su_tm); }
	if (step == SU_SYS) s_su_install = false;
	if (step == SU_PICK) s_su_picked = false;
}
static void su_show(void) { focus(NULL); lv_screen_load(s_su); s_su_dirty = true; }
static void su_end(const char *how) { char t[60]; snprintf(t, sizeof t, "%s %s", how, *sysup_state()->now ? sysup_state()->now : "-"); su_save(t); s_su_step = -1; focus(NULL); lv_obj_clean(s_su); s_su_text = s_su_big = s_su_bar = NULL; free(s_su_q); s_su_q = NULL; go_home(); }
static void su_ask(void)
{
	s_su_only = true; s_su_paired = false; s_su_prev = lv_display_get_screen_active(s_disp[0]); *s_su_old = 0; if (s_modal) modal_close();
	logf_("no controller: looking for one"); su_go(SU_FIND); su_show();
}
static void su_leave(void)                             /* back to where it came from */
{
	if (!s_su_only) { su_go(s_su_back); return; }
	s_su_only = false; s_su_step = -1; s_su_gone = 0; focus(NULL); lv_obj_clean(s_su); s_su_text = s_su_big = s_su_bar = NULL;
	if (s_su_prev == s_home || !s_su_prev) go_home(); else { lv_screen_load(s_su_prev); focus(first_goal(s_su_prev)); }
}
static void su_folders(void)                           /* one for each system: made where missing, nothing is ever removed */
{
	static const char *const f[] = { "apps", "config", "saves", "data", "bios", "roms", "a26", "a78", "a800", "arcade", "col", "dc", "descent", "descent2", "doom", "duke3d", "fba", "gb", "gba", "gbc", "gen", "gg", "lynx", "n64", "neogeo", "nes",
		"pce", "psp", "psx", "quake", "sgx", "sms", "snes", "spectrum" };
	if (fork()) return;
	no_rights(); umask(0); char p[300];
	for (size_t i = 0; i < sizeof f / sizeof *f; i++) { snprintf(p, sizeof p, "%s/%s%s", s_path.sd, i > 5 ? "roms/" : "", f[i]); mkdir(p, 0777); }
	_exit(0);
}

/* What can be had: by the Store's categories, tools ticked */
static bool su_wanted(int i) { const store_app_t *a = &store_state()->app[i]; return a->usable && !st_fresh(a) && (st_have(a) < 0 || st_update(a)); }
static void su_cats(void)
{
	const store_t *s = store_state(); s_su_ncat = 0;
	for (int i = 0; i < s->n; i++) if (su_wanted(i)) {
		int k = 0; while (k < s_su_ncat && strcmp(s_su_cat[k].name, s->app[i].cat)) k++;
		if (k == s_su_ncat && k < SU_CATS) { snprintf(s_su_cat[k].name, sizeof s_su_cat[k].name, "%s", s->app[i].cat); s_su_cat[k].on = !strcmp(s->app[i].cat, "tools"); s_su_ncat++; }
	}
}
static int su_sum(int cat, long long *size, char *names, size_t n)        /* cat -1: all that is ticked */
{
	const store_t *s = store_state(); int c = 0; size_t k = 0; *size = 0; if (n) *names = 0;
	for (int i = 0; i < s->n; i++) if (su_wanted(i)) for (int j = 0; j < s_su_ncat; j++) if (!strcmp(s_su_cat[j].name, s->app[i].cat) && (cat < 0 ? s_su_cat[j].on : j == cat)) {
		if (k < n) k += snprintf(names + k, n - k, "%s%s", c ? ", " : "", s->app[i].name);
		c++; *size += s->app[i].size;
	}
	return c;
}
static void su_queue(void)
{
	const store_t *s = store_state(); if (!s_su_q) s_su_q = calloc(STORE_MAX, 1);
	if (!s_su_q) return;
	memset(s_su_q, 0, STORE_MAX); s_su_left = 0; *s_su_bad = 0; s_su_cur = -1;
	for (int i = 0; i < s->n; i++) if (su_wanted(i)) for (int j = 0; j < s_su_ncat; j++) if (s_su_cat[j].on && !strcmp(s_su_cat[j].name, s->app[i].cat)) { s_su_q[i] = 1; s_su_left++; }
	s_su_all = s_su_left;
}
static void su_failed(int i) { size_t k = strlen(s_su_bad); if (i < store_state()->n) snprintf(s_su_bad + k, sizeof s_su_bad - k, "%s%s", k ? ", " : "", store_state()->app[i].name); else if (!k) snprintf(s_su_bad, sizeof s_su_bad, "some apps"); }
static void su_get(void)                               /* one after another; what fails is passed over and told at the end */
{
	const store_t *s = store_state(); char t[200]; if (!s_su_q || !s_su_left) return;
	if (s->failed || !s->n) { if (!*s_su_bad || s_su_cur >= 0) su_failed(s_su_cur >= 0 ? s_su_cur : STORE_MAX); s_su_left = 0; s_su_cur = -1; s_su_dirty = true; return; }
	if (s_su_cur >= 0) {
		if (s->busy == s_su_cur) { snprintf(t, sizeof t, "%d of %d: %s, %d%%", s_su_all - s_su_left + 1, s_su_all, s->app[s_su_cur].name, s->percent); if (s_su_text) put(s_su_text, t); if (s_su_bar) lv_bar_set_value(s_su_bar, ((s_su_all - s_su_left) * 100 + s->percent) / s_su_all, LV_ANIM_OFF); return; }
		if (s->done == s_su_done) su_failed(s_su_cur);
		s_su_cur = -1; if (!--s_su_left) { s_su_dirty = true; return; }
	}
	for (int i = 0; i < s->n && s->busy < 0; i++) if (s_su_q[i]) {
		int h = st_have(&s->app[i]); s_su_q[i] = 0; s_su_done = s->done; store_get(i, h >= 0 ? s_app[h].path : ""); s_su_cur = i;      /* one that could not be asked for is not busy: failed, at the next look */
		return;
	}
}

static void su_title(const char *t, const char *text)
{
	char b[30]; snprintf(b, sizeof b, "Setup  %d / %d", s_su_step + 1, SU_N); if (!s_su_only) lv_obj_align(label(s_su, F(20), C_DIM, b), LV_ALIGN_TOP_RIGHT, -EDGE, 40);
	lv_obj_set_pos(label(s_su, F(48), C_ACCENT, t), EDGE + 32, 24);
	s_su_text = label(s_su, F(24), C_TEXT, text); lv_obj_set_pos(s_su_text, EDGE + 32, 104); lv_obj_set_width(s_su_text, UI_W - 2 * EDGE - 64); lv_label_set_long_mode(s_su_text, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_line_space(s_su_text, 8, 0);
}
static lv_obj_t *su_button(int x, int w, bool first, const char *t, int a)      /* in the row at the bottom; the first one gets the ring */
{
	lv_obj_t *b = button(s_su, x, 620, w, 60, first ? C_BLUE : C_FIELD, t, a); lv_obj_set_user_data(b, (void *)(intptr_t)a);
	if (a == s_su_focus || (first && !s_focus)) focus(b);
	return b;
}
enum { SU_L = EDGE + 32, SU_R = UI_W - EDGE - 32 };
static void su_bar(int y, int max) { s_su_bar = lv_bar_create(s_su); lv_obj_set_size(s_su_bar, 760, 12); lv_obj_align(s_su_bar, LV_ALIGN_TOP_MID, 0, y); lv_bar_set_range(s_su_bar, 0, max); lv_obj_set_style_bg_color(s_su_bar, C_FIELD, 0); lv_obj_set_style_bg_color(s_su_bar, C_ACCENT, LV_PART_INDICATOR); }
static void su_draw(void)
{
	char t[900], z[24]; input_pad_t d; const wifi_t *w = wifi_state(); const store_t *s = store_state(); const sysup_t *u = sysup_state(); long long size; struct statvfs v;
	s_su_dirty = false; if (s_focus && lv_obj_get_screen(s_focus) == s_su) focus(NULL);
	lv_obj_clean(s_su); s_su_text = s_su_big = s_su_bar = NULL;
	switch (s_su_step) {
	case SU_CARD:
		if (!strncmp(s_su_card, "failed", 6)) {
			snprintf(t, sizeof t, "The place for apps and games could not be made ready:\n%s\n\nTry again with the board restarted, or with another card.", s_su_card[6] ? s_su_card + 7 : "the card does not answer"); su_title("Memory card", t);
			su_button(SU_R - 260, 260, true, LV_SYMBOL_REFRESH " Restart", SU_RESTART); su_button(SU_L, 260, false, "Go on without it", SU_NEXT);
		} else if (!strncmp(s_su_card, "ready", 5)) {
			if (!statvfs(s_path.sd, &v)) snprintf(t, sizeof t, "The place for apps and games is ready: %.1f GB free.", (double)v.f_bavail * v.f_frsize / 1e9); else snprintf(t, sizeof t, "The place for apps and games is ready.");
			su_title("Memory card", t);
		} else if (strncmp(s_su_card, "making", 6)) su_title("Memory card", "Looking at the card...");
		else { su_title("Memory card", "Making a place for apps and games in the rest of the card.\nThis happens once, on the first start. Please leave the power on."); su_bar(330, 100); }
		break;
	case SU_FIND:
		su_title(s_su_only ? "No controller" : "Controller", s_su_only ? "Switch your controller on with its HOME button: one that was used here connects by itself.\n\nA new one, or one that was used elsewhere since: hold its pairing button until its light blinks quickly.\nPlayStation: SHARE and PS together.   Xbox: the small button at the back.   8BitDo: the pairing button.\nA cable or a USB receiver works too." : "Hold the pairing button of your controller until its light blinks quickly: it is found and connected by itself.\n\nPlayStation: SHARE and PS together.   Xbox: the small button at the back.   8BitDo: the pairing button.\nA controller with a cable or a USB receiver: just plug it in.");
		s_su_big = label(s_su, F(28), C_ACCENT, ""); lv_obj_set_width(s_su_big, UI_W - 2 * EDGE); lv_obj_set_style_text_align(s_su_big, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(s_su_big, LV_ALIGN_TOP_MID, 0, 410);
		su_button(SU_R - 400, 400, true, "Go on with keyboard or mouse", SU_NEXT); break;
	case SU_PAD:
		*t = 0; for (int i = 0; i < PAPP_MAX_PLAYERS && !*t; i++) if (input_pad(i, &d)) snprintf(t, sizeof t, "%.60s is connected.\n\nPress any button on it to set its buttons, one by one.\nWithout a press it gets the layout of a PlayStation controller.", d.name);
		su_title("Controller", t); s_su_big = label(s_su, F(48), C_ACCENT, ""); lv_obj_align(s_su_big, LV_ALIGN_TOP_MID, 0, 370); su_bar(460, MAP_WAIT_US / 1000);
		su_button(SU_R - 320, 320, true, "PlayStation layout now", SU_NEXT); break;
	case SU_HELLO:
		su_title("Let's set up your board", "A few quick questions: your time zone, the network and the clock.\nThen you pick the apps, emulators and games to download.\n\nYou can run it again from the settings.");
		su_button(SU_R - 260, 260, true, "Start", SU_NEXT); su_button(SU_L, 260, false, s_su_again ? "Leave" : "Skip setup", SU_SKIP); break;
	case SU_ZONE: {
		su_title("Time zone", "Where are you? The clock follows the zone, summer time included.");
		lv_obj_t *b = button(s_su, SU_L, 220, 560, 70, C_FIELD, s_zone_i < 0 ? "Choose" : k_zone[s_zone_i].name, A_ZONE); lv_obj_set_user_data(b, (void *)(intptr_t)A_ZONE); if (s_su_focus == A_ZONE || (!s_su_focus && s_zone_i < 0)) focus(b);
		su_button(SU_R - 260, 260, true, "Next", SU_NEXT); su_button(SU_L, 200, false, "Back", SU_BACK); break; }
	case SU_NET: {
		bool wifi = w->there && w->on, net = su_online();
		if (wifi) snprintf(t, sizeof t, "Connected to %s%s%s.\nThe board joins this network at every start.", w->ssid, *w->ip ? ", address " : "", w->ip);
		else snprintf(t, sizeof t, "%s", net ? "Connected by cable.\nNothing to set up here: the Store and the clock use the cable." : "Wi-Fi brings the Store, updates and the time. No network? Skip it.");
		su_title("Network", t); su_button(SU_R - 380, 380, true, wifi || net ? "Next" : LV_SYMBOL_WIFI " Choose a network", wifi || net ? SU_NEXT : SU_WIFI);
		su_button(SU_R - 380 - 320, 300, false, wifi || net ? LV_SYMBOL_WIFI " Another network" : "Skip: no network", wifi || net ? SU_WIFI : SU_NEXT); su_button(SU_L, 200, false, "Back", SU_BACK); break; }
	case SU_CLOCK:
		if (su_clock()) { time_t now = time(NULL); struct tm m; localtime_r(&now, &m); strftime(t, sizeof t, "%A, %d %B %Y", &m); su_title("Clock", t); s_su_big = label(s_su, F(48), C_TEXT, ""); lv_obj_align(s_su_big, LV_ALIGN_TOP_MID, 0, 270); }
		else if (su_online() && now_us() - s_su_at < CLOCK_WAIT_US) su_title("Clock", "Getting the time from the internet...");
		else {
			static const char *const n[] = { "Year", "Month", "Day", "Hour", "Minute" }; int f[] = { s_su_tm.tm_year + 1900, s_su_tm.tm_mon + 1, s_su_tm.tm_mday, s_su_tm.tm_hour, s_su_tm.tm_min };
			su_title("Clock", "The time did not come from the internet: set it here. Left and right choose, up and down change.\nIt is lost when the power goes, until there is a network.");
			for (int i = 0; i < 5; i++) { snprintf(z, sizeof z, i ? "%02d" : "%d", f[i]); lv_obj_t *b = button(s_su, SU_L + i * 180, 330, 160, 90, C_FIELD, z, SU_FIELD + i); lv_obj_set_user_data(b, (void *)(intptr_t)(SU_FIELD + i)); lv_obj_set_style_text_font(lv_obj_get_child(b, 0), F(28), 0); lv_obj_set_pos(label(s_su, F(20), C_DIM, n[i]), SU_L + i * 180 + 6, 296); if (s_su_focus == SU_FIELD + i || (!s_su_focus && !i)) focus(b); }
		}
		su_button(SU_R - 200, 200, true, "Next", SU_NEXT); su_button(SU_L, 200, false, "Back", SU_BACK); break;
	case SU_SYS:
		if (u->state == SYS_OFFER) { snprintf(t, sizeof t, "A newer system is out: %s. This board has %s.\n%s\n\nInstall it first? The board restarts, and the setup goes on where it was.", u->next, u->now, u->text); su_title("System", t); su_button(SU_R - 260, 260, true, LV_SYMBOL_DOWNLOAD " Install", SU_GET_SYS); su_button(SU_L, 260, false, "Not now", SU_NEXT); }
		else if (u->state == SYS_WORKING) { snprintf(t, sizeof t, "Installing %s", *u->next ? u->next : "the new system"); su_title("System", t); su_bar(330, 100); lv_bar_set_value(s_su_bar, u->percent, LV_ANIM_OFF); }
		else if (u->state == SYS_READY) { su_title("System", "The new system is installed. It starts when the board restarts, and the setup goes on."); su_button(SU_R - 260, 260, true, LV_SYMBOL_REFRESH " Restart now", SU_RESTART); }
		else if (u->state == SYS_FAILED && s_su_install) { su_title("System", u->note); su_button(SU_R - 260, 260, true, "Go on", SU_NEXT); su_button(SU_L, 260, false, "Try again", SU_GET_SYS); }
		else su_title("System", "Looking for a newer system...");
		s_su_gen = u->gen; break;
	case SU_PICK:
		s_su_gen = s->gen;
		if (s->failed) { su_title("Apps", s->note); su_button(SU_R - 260, 260, true, "Try again", SU_AGAIN); su_button(SU_L, 260, false, "Skip", SU_SKIP); break; }
		if (!s->ready || !s_scanned) { su_title("Apps", "Reading the list of apps..."); su_button(SU_L, 260, true, "Skip", SU_SKIP); break; }
		if (!s_su_picked) { s_su_picked = true; su_cats(); }
		su_title("Apps", s_su_ncat ? "Pick what to get now; the Store has the rest any time." : "Everything in the Store is on the card already.");
		for (int i = 0; i < s_su_ncat; i++) {
			int n = su_sum(i, &size, t, 300); lv_obj_t *r = box(s_su, SU_L, 152 + i * 64, SU_R - SU_L, 58); fill(r, C_PANEL, 12, 1); goal(r, 12); lv_obj_add_event_cb(r, on_act, LV_EVENT_CLICKED, (void *)(intptr_t)(SU_CAT + i)); lv_obj_set_user_data(r, (void *)(intptr_t)(SU_CAT + i));
			lv_obj_t *k = box(r, 16, 14, 30, 30); fill(k, s_su_cat[i].on ? C_BLUE : C_FIELD, 6, 1); if (s_su_cat[i].on) lv_obj_center(label(k, F(20), C_TEXT, LV_SYMBOL_OK));
			lv_obj_t *l = label(r, F(16), C_DIM, t); lv_obj_set_pos(l, 300, 20); lv_obj_set_size(l, 620, 20); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
			snprintf(t, sizeof t, "%c%s (%d)", toupper((unsigned char)*s_su_cat[i].name), s_su_cat[i].name + 1, n); lv_obj_set_pos(label(r, F(24), C_TEXT, t), 64, 14);
			st_size(z, sizeof z, size); lv_obj_align(label(r, F(20), C_DIM, z), LV_ALIGN_RIGHT_MID, -20, 0); if (s_su_focus == SU_CAT + i) focus(r);
		}
		{ int n = su_sum(-1, &size, NULL, 0); st_size(z, sizeof z, size); if (n) snprintf(t, sizeof t, LV_SYMBOL_DOWNLOAD " Install %d, %s", n, z); else snprintf(t, sizeof t, "Next"); su_button(SU_R - 380, 380, true, t, n ? SU_GET_APPS : SU_SKIP); }
		su_button(SU_L, 200, false, "Back", SU_BACK); break;
	case SU_GET:
		if (s_su_left) { su_title("Installing", ""); su_bar(330, 100); su_button(SU_R - 260, 260, true, "Stop", SU_STOP); }
		else { snprintf(t, sizeof t, "These could not be installed: %s.\n%s", s_su_bad, s->note); su_title("Installing", t); su_button(SU_R - 260, 260, true, "Go on", SU_NEXT); su_button(SU_L, 260, false, "Try again", SU_AGAIN); }
		break;
	case SU_DONE:
		snprintf(t, sizeof t, "%sGames: switch the board off and put the card in a PC. They go into the folder roms, one folder for each system.\n\nMenu in a game: the HOME button, or SELECT and START together for a second.\n\nMore apps and updates: the Store. More controllers: Settings, Bluetooth.",
			su_online() ? "" : "There is no network yet: run the setup again from the settings once there is one.\n\n");
		su_title("Ready", t); su_button(SU_R - 260, 260, true, "Finish", SU_NEXT);
	}
	if (s_modal && s_focus && lv_obj_get_screen(s_focus) == s_su) { s_modal_back = s_focus; focus(first_goal(s_modal)); }
}
static void su_act(int a)
{
	s_su_dirty = true;
	if (a >= SU_CAT && a < SU_CAT + SU_CATS) { s_su_cat[a - SU_CAT].on ^= true; return; }
	if (a >= SU_FIELD && a < SU_FIELD + 5) { s_su_focus = a == SU_FIELD + 4 ? SU_NEXT : a + 1; focus(NULL); return; }
	switch (a) {
	case SU_NEXT:
		if (s_su_step == SU_FIND) { s_su_nopad = true; su_leave(); }
		else if (s_su_step == SU_PAD) { s_su_mapped = true; su_leave(); }
		else if (s_su_step == SU_DONE) su_end("done");
		else if (s_su_step == SU_CLOCK && !su_clock()) {
			struct tm m = s_su_tm; m.tm_isdst = -1; struct timespec now = { mktime(&m), 0 };
			if (clock_settime(CLOCK_REALTIME, &now)) message("Clock", "The clock could not be set."); else { s_status_at = 0; su_go(SU_SYS); }
		} else su_go(s_su_step + 1);
		break;
	case SU_BACK: if (s_su_step == SU_PICK) su_go(SU_CLOCK); else if (s_su_step > SU_HELLO && s_su_step < SU_SYS) su_go(s_su_step - 1); break;
	case SU_SKIP: if (s_su_step == SU_HELLO) su_end(s_su_again ? "done" : "skipped"); else su_go(SU_DONE); break;
	case SU_WIFI: wifi_show(); break;
	case SU_AGAIN: if (s_su_step == SU_GET || store_state()->failed) store_again(); su_go(SU_PICK); break;
	case SU_GET_SYS: s_su_install = true; sysup_run(true); break;
	case SU_RESTART: act(A_RESTART_YES); break;
	case SU_GET_APPS: su_queue(); su_go(SU_GET); break;
	case SU_STOP: if (s_su_q) memset(s_su_q, 0, STORE_MAX); s_su_left = 0; s_su_cur = -1; store_stop(); su_go(SU_DONE); break;
	}
}
static bool su_press(int k)                            /* true: it was for the clock, or for nobody */
{
	int a = s_focus ? (int)(intptr_t)lv_obj_get_user_data(s_focus) - SU_FIELD : -1;
	if (k == K_BACK && s_su_only) { su_act(SU_NEXT); return true; }
	if (k == K_BACK) { su_act(SU_BACK); if (s_su_again && s_su_step == SU_HELLO) su_act(SU_SKIP); return true; }
	if (s_su_step != SU_CLOCK || a < 0 || a > 4 || (k != K_UP && k != K_DOWN)) return false;
	int by = k == K_UP ? 1 : -1; struct tm *m = &s_su_tm;
	if (a == 0) { m->tm_year += by; if (m->tm_year < 126) m->tm_year = 137; if (m->tm_year > 137) m->tm_year = 126; }
	if (a == 1) m->tm_mon = (m->tm_mon + by + 12) % 12;
	int y = m->tm_year + 1900, days = m->tm_mon == 1 ? 28 + (y % 4 == 0) : 30 + ((m->tm_mon + (m->tm_mon > 6)) % 2 == 0);
	if (a == 2) m->tm_mday = (m->tm_mday - 1 + by + days) % days + 1; else if (m->tm_mday > days) m->tm_mday = days;
	if (a == 3) m->tm_hour = (m->tm_hour + by + 24) % 24;
	if (a == 4) m->tm_min = (m->tm_min + by + 60) % 60;
	m->tm_sec = 0; s_su_focus = SU_FIELD + a; s_su_dirty = true; return true;
}
static bool su_known(void)                             /* its buttons were set before the card was written anew: gamepads_mine.txt is kept */
{
	input_pad_t d; for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (input_pad(i, &d)) return d.own;
	return false;
}
static void su_pad(void)                               /* a press on any controller: ask for its buttons */
{
	input_pad_t d; bool any = false;
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) if (input_pad(i, &d) && d.raw) { any = true; if (s_su_armed) { s_map_player = i; map_begin(); return; } }
	if (!any) s_su_armed = true;
}
static void su_find(int64_t now)                       /* the nearest controller that wants to be paired is taken, without a question: there is nothing yet to answer with */
{
	const bt_t *b = bt_state(); int i = 0; char t[200];
	while (i < b->n && (b->dev[i].paired || b->dev[i].on || strcmp(b->dev[i].kind, "pad"))) i++;      /* they are in the order of their signal */
	if (i == b->n) s_su_seen = 0; else if (!s_su_seen) s_su_seen = now;
	if (b->busy) s_su_bt_at = now + GONE_US;            /* one that refused is asked again, but its message stays for a moment */
	else if (i < b->n && now - s_su_seen > 1500000 && now >= s_su_bt_at) { s_su_paired = true; bt_pair(b->dev[i].addr); }
	else if (i == b->n) {                              /* one that is known here, is near and does not come: it has forgotten us, or it was paired elsewhere. Known no more, it is a new one */
		int o = 0; while (o < b->n && (!b->dev[o].paired || b->dev[o].on || !b->dev[o].signal || strcmp(b->dev[o].kind, "pad"))) o++;
		if (o == b->n) s_su_old_at = 0; else if (!s_su_old_at) s_su_old_at = now;
		else if (now - s_su_old_at > 8000000 && now >= s_su_bt_at) {
			if (!strcmp(s_su_old, b->dev[o].addr)) { logf_("bluetooth: %s does not come any more: forgotten", b->dev[o].name); *s_su_old = 0; s_su_old_at = 0; bt_forget(b->dev[o].addr); }
			else { snprintf(s_su_old, sizeof s_su_old, "%s", b->dev[o].addr); bt_connect(b->dev[o].addr); }
		}
	}
	if (*b->note && (b->busy || now < s_su_bt_at)) snprintf(t, sizeof t, "%s", b->note);
	else if (b->n && b->dev[0].on && !strcmp(b->dev[0].kind, "pad")) snprintf(t, sizeof t, "%s is connected", b->dev[0].name);
	else snprintf(t, sizeof t, "%s", b->there ? "Looking for a controller..." : b->known ? "Bluetooth is not there yet. A controller with a cable works." : "Starting Bluetooth...");
	put(s_su_big, t);
}
static void su_begin(void)                             /* is this a new system? */
{
	char p[300], l[60]; int step = SU_CARD; s_su_checked = true;
	snprintf(p, sizeof p, "%s/setup.txt", s_path.data);
	if (file_line(p, 0, l, sizeof l)) { if (sscanf(l, "step %d", &step) != 1) return; if (step > SU_PAD && step < SU_N) { s_su_back = step == SU_GET ? SU_PICK : step; s_su_mapped = true; } }
	else { snprintf(p, sizeof p, "%s/launcher.conf", s_path.data); if (!access(p, F_OK)) return; }      /* it was in use before there was a setup */
	if (s_modal) modal_close();
	if (s_auto_until) s_auto_until = 0;
	logf_("setup: from step %d", s_su_back); s_su_step = SU_CARD; su_save("step 0"); if (s_su_mapped) { snprintf(l, sizeof l, "step %d", s_su_back); su_save(l); }
	s_su_at = now_us(); su_show();
}
static void su_tick(int64_t now, int64_t *next)
{
	char l[200]; if (!s_path.setup) return;
	if (app_running()) { s_su_gone = 0; return; }
	if (!s_su_checked) { if (access(s_path.setup, R_OK)) { if (now + 200000 < *next) *next = now + 200000; return; } su_begin(); }
	if (s_su_step < 0) {
		int u = sysup_state()->state;
		if (input_pads()) s_su_nopad = false;
		if (input_pads() || input_keyboard() || s_su_nopad || s_auto_until || s_step >= 0 || u == SYS_WORKING || u == SYS_READY) s_su_gone = 0;
		else if (!s_su_gone) s_su_gone = now;
		else if (now - s_su_gone > LOST_US) su_ask();
		if (s_su_step < 0) { if (s_su_gone && s_su_gone + LOST_US + 1000 < *next) *next = s_su_gone + LOST_US + 1000; return; }
	}
	if (now + 200000 < *next) *next = now + 200000;
	if (s_su_step == SU_GET) su_get();
	lv_obj_t *on = lv_display_get_screen_active(s_disp[0]);
	if (on == s_wifi_scr && s_su_step == SU_NET && !s_modal && wifi_state()->on && *wifi_state()->ip) { su_show(); s_su_focus = SU_NEXT; }
	else if (on != s_su) return;
	bool pads = input_pads() > 0; if (pads) s_su_nopad = false;
	if (s_su_step > SU_PAD && s_su_step != SU_GET && !pads && !s_su_nopad) { if (!s_su_gone) s_su_gone = now; else if (now - s_su_gone > GONE_US) { s_su_back = s_su_step; if (s_modal) modal_close(); su_go(SU_FIND); } } else if (pads) s_su_gone = 0;
	switch (s_su_step) {
	case SU_CARD:
		file_line(s_path.setup, 0, l, sizeof l); if (strcmp(l, s_su_card)) { snprintf(s_su_card, sizeof s_su_card, "%s", l); s_su_at = now; s_su_dirty = true; if (!strncmp(l, "making", 6)) s_su_made = true; if (!strncmp(l, "ready", 5)) su_folders(); }
		if (s_su_bar) lv_bar_set_value(s_su_bar, (now - s_su_at) / 50000 % 101, LV_ANIM_OFF);
		if (!strncmp(s_su_card, "ready", 5) && now - s_su_at > (s_su_made ? 2000000 : 0)) su_go(SU_FIND);
		break;
	case SU_FIND:                                       /* the buttons are there before the pairing is over: to leave now would break it off. It always ends: lx-bt gives up after a while */
		if (pads && !bt_state()->busy) { if (s_su_only ? !s_su_paired : s_su_mapped) su_leave(); else su_go(SU_PAD); } else if (s_su_big) su_find(now); break;
	case SU_PAD:
		if (!pads) { su_go(SU_FIND); break; }
		if (su_known() || now - s_su_at >= MAP_WAIT_US) { su_act(SU_NEXT); break; }       /* without lines of its own a controller has that layout already: see pad_view() */
		if (s_su_big) { snprintf(l, sizeof l, "%d", (int)((MAP_WAIT_US - (now - s_su_at) + 999999) / 1000000)); put(s_su_big, l); lv_bar_set_value(s_su_bar, (now - s_su_at) / 1000, LV_ANIM_OFF); }
		su_pad(); break;
	case SU_NET: { static unsigned g; static int was; int o = su_online() | wifi_state()->on << 1; if (g != wifi_state()->gen || was != o) { if (o && was != o && s_focus) { focus(NULL); s_su_focus = SU_NEXT; } g = wifi_state()->gen; was = o; s_su_dirty = true; } break; }
	case SU_CLOCK: { static int was; int o = su_clock() ? 2 : su_online() && now - s_su_at < CLOCK_WAIT_US; if (o != was) { was = o; s_su_dirty = true; }
		if (s_su_big) { time_t c = time(NULL); struct tm m; localtime_r(&c, &m); strftime(l, sizeof l, "%H:%M", &m); put(s_su_big, l); } break; }
	case SU_SYS: {
		const sysup_t *u = sysup_state(); if (u->gen != s_su_gen) s_su_dirty = true;
		if (u->state == SYS_WORKING || u->state == SYS_READY || u->state == SYS_OFFER || s_su_install) break;
		if (!su_online() || !su_clock() || now - s_su_at > LOOK_WAIT_US) su_go(SU_PICK);
		else if (u->state != SYS_LOOKING) { if (s_su_seen) su_go(SU_PICK); else { s_su_seen = now; sysup_run(false); } }
		break; }
	case SU_PICK: if (!su_online() || !su_clock()) su_go(SU_DONE); else if (store_state()->gen != s_su_gen || (s_scanned && !s_su_picked && store_state()->ready)) s_su_dirty = true; break;
	case SU_GET: if (!s_su_left && !*s_su_bad) su_go(SU_DONE); break;
	}
	if (s_su_step >= 0 && s_su_dirty) { if (s_focus && lv_obj_get_screen(s_focus) == s_su && lv_obj_get_user_data(s_focus)) s_su_focus = (int)(intptr_t)lv_obj_get_user_data(s_focus); su_draw(); }
}
static void su_mapped(bool again) { if (again) { su_go(SU_PAD); return; } s_su_mapped = true; su_leave(); }      /* again: it did not work out */

/* -- what an app asks for: the file picker, menus, messages, volume. Drawn on the menu's plane, over its picture -- */
enum { ROW = 44, ROWS = 13, LIST_END = 660 };
static lv_obj_t *s_pk_title, *s_pk_tab[3], *s_pk_text, *s_pk_note, *s_pk_none, *s_pk_foot, *s_pk_pos, *s_pk_row[ROWS], *s_pk_name[ROWS], *s_pk_fav[ROWS], *s_pk_save[ROWS], *s_clear, *s_load, *s_volscr;
static lx_ask_t *s_list; static int *s_view, s_nview, s_sel, s_top;
/* the cover of the game the bar is on, right of the list, if the card has covers for this list. lx-scan reads it, as it does the icons */
enum { COVER_W = 380, COVER_X = UI_W - EDGE - COVER_W + 12, COVER_WAIT = 120000 };
static lv_obj_t *s_cv; static lv_image_dsc_t s_cv_img; static void *s_cv_map; static size_t s_cv_len;
static char s_cv_want[124], s_cv_reads[124]; static int64_t s_cv_at; static pid_t s_cv_pid; static int s_cv_fd = -1;

bool ui_asking(void) { return s_asking; }
static const lx_ask_item_t *items(const lx_ask_t *q) { return (const lx_ask_item_t *)(q + 1); }
static void answer(int what, int index) { if (s_due) { s_due = false; app_answer(what, index); } }
static int chosen(void) { return s_nview ? s_view[s_sel] : -1; }
static bool picking(void) { return s_asking && !s_menu_on && !s_modal && s_under == s_pk; }
static int list_top(void) { return s_typing || *lv_textarea_get_text(s_pk_text) ? 146 : 84; }
static int list_rows(void) { int n = ((s_typing ? 424 : LIST_END) - list_top()) / ROW; return n > ROWS ? ROWS : n; }
static void cover_drop(void)
{
	hide(s_cv, true); lv_image_set_src(s_cv, NULL); if (s_cv_map) { lv_image_cache_drop(&s_cv_img); munmap(s_cv_map, s_cv_len); s_cv_map = NULL; }
}
static void cover_look(void)                           /* the bar may be on another game now */
{
	int i = chosen(); const lx_ask_item_t *e = s_list && *s_list->covers && i >= 0 ? &items(s_list)[i] : NULL; const char *n = e ? e->cover : "";
	hide(s_cv, !s_cv_map || s_typing);
	if (!strcmp(n, s_cv_want)) return;
	bool first = !*s_cv_want; snprintf(s_cv_want, sizeof s_cv_want, "%s", n);
	if (!*n) { s_cv_at = 0; cover_drop(); return; }
	lv_obj_set_style_opa(s_cv, LV_OPA_40, 0);              /* the one before stays, dimmed, until the new one is there */
	s_cv_at = now_us() + (first ? 0 : COVER_WAIT);         /* not one for every line the bar runs over */
}
static void cover_read(void)
{
	char p[500], w[8], h[8]; s_cv_at = 0; if (!s_list || !*s_cv_want) return;
	if (strchr(s_list->covers, '/') || *s_list->covers == '.' || strchr(s_cv_want, '/')) return;       /* an app wrote these */
	snprintf(p, sizeof p, "%s/covers/%s/%s", s_path.sd, s_list->covers, s_cv_want); snprintf(w, sizeof w, "%d", COVER_W); snprintf(h, sizeof h, "%d", LIST_END - 96);
	int fd = memfd_create("cover", MFD_CLOEXEC); if (fd < 0) return;
	strcpy(s_cv_reads, s_cv_want); pid_t c = fork();
	if (!c) {
		sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
		dup2(fd, 1); close_range(3, ~0u, 0); no_rights(); execl(s_path.scan, "lx-scan", "--cover", p, w, h, (char *)NULL); _exit(127);
	}
	if (c < 0) close(fd); else { s_cv_pid = c; s_cv_fd = fd; }
}
static void cover_came(int status)
{
	struct stat st; int fd = s_cv_fd; cover_t t; s_cv_pid = 0; s_cv_fd = -1;
	if (!strcmp(s_cv_reads, s_cv_want)) {                  /* else the bar has moved on: the next one is due already */
		cover_drop();
		if (!status && s_list && !fstat(fd, &st) && pread(fd, &t, sizeof t, 0) == sizeof t && t.magic == COVER_MAGIC && t.w && t.h && t.w <= COVER_MAX && t.h <= COVER_MAX && st.st_size == (off_t)(sizeof t + (uint64_t)t.w * t.h * 4)
		    && (s_cv_map = mmap(NULL, s_cv_len = st.st_size, PROT_READ, MAP_PRIVATE, fd, 0)) != MAP_FAILED) {
			s_cv_img = (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_XRGB8888, .w = t.w, .h = t.h, .stride = t.w * 4 }, .data_size = t.w * t.h * 4, .data = (const uint8_t *)s_cv_map + sizeof t };
			lv_image_set_src(s_cv, &s_cv_img); lv_obj_set_pos(s_cv, COVER_X + (COVER_W - (int)t.w) / 2, 84 + (LIST_END - 96 - (int)t.h) / 2);
			lv_obj_set_style_opa(s_cv, LV_OPA_COVER, 0); hide(s_cv, s_typing);
			lv_obj_update_layout(s_cv); lv_obj_invalidate(s_cv);       /* the first one had no size when it was shown: nothing else would have it drawn */
		} else s_cv_map = NULL;
	}
	close(fd);
}
static void pick_draw(void)                            /* only the rows on the screen exist */
{
	char t[60]; int y = list_top(), n = list_rows(); const char *q = lv_textarea_get_text(s_pk_text);
	if (s_sel < s_top) s_top = s_sel;
	if (s_sel >= s_top + n) s_top = s_sel - n + 1;
	if (s_top > s_nview - n) s_top = s_nview - n;
	if (s_top < 0) s_top = 0;
	hide(s_pk_text, y == 84); hide(s_pk_note, y == 84); hide(s_pk_kb, !s_typing); hide(s_pk_foot, s_typing);
	snprintf(t, sizeof t, "%d match%s", s_nview, s_nview == 1 ? "" : "es"); put(s_pk_note, t);
	snprintf(t, sizeof t, "%d / %d", s_nview ? s_sel + 1 : 0, s_nview); put(s_pk_pos, t);
	hide(s_pk_none, s_nview); if (!s_nview) { put(s_pk_none, *q ? "No matches" : s_list ? s_list->text : ""); lv_obj_set_y(s_pk_none, y + 30); }
	for (int i = 0; i < ROWS; i++) {
		bool on = i < n && s_top + i < s_nview; hide(s_pk_row[i], !on);
		if (!on) continue;
		const lx_ask_item_t *e = &items(s_list)[s_view[s_top + i]]; bool dir = e->flags & LX_IT_DIR; char b[140];
		if (dir) snprintf(b, sizeof b, LV_SYMBOL_DIRECTORY "  %s", e->name); else snprintf(b, sizeof b, "%s", e->name);
		put(s_pk_name[i], b); lv_obj_set_y(s_pk_row[i], y + i * ROW);
		lv_obj_set_style_text_color(s_pk_name[i], dir ? C_ACCENT : C_TEXT, 0); hide(s_pk_fav[i], !(e->flags & LX_IT_FAV)); hide(s_pk_save[i], !(e->flags & LX_IT_SAVE));
		lv_obj_set_style_bg_opa(s_pk_row[i], s_top + i == s_sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	}
	cover_look();
}
static void pick_filter(int want)                      /* want: the entry to stand on, if it is still there */
{
	const char *q = lv_textarea_get_text(s_pk_text); s_nview = s_sel = 0;
	for (int i = 0; s_list && i < (int)s_list->n; i++) if (strcasestr(items(s_list)[i].name, q)) { if (i == want) s_sel = s_nview; s_view[s_nview++] = i; }
	pick_draw();
}
static void on_pick_text(lv_event_t *e) { (void)e; if (s_list) pick_filter(chosen()); }
static void pick_clear(void) { int i = chosen(); lv_textarea_set_text(s_pk_text, ""); pick_filter(i); }
static void on_row(lv_event_t *e) { int i = s_top + (int)(intptr_t)lv_event_get_user_data(e); if (i == s_sel) answer(LX_LIST_OK, chosen()); else { s_sel = i; pick_draw(); } }
static void pick_press(int k)
{
	int n = list_rows(); const char *q = lv_textarea_get_text(s_pk_text);
	switch (k) {
	case K_UP: if (s_nview) s_sel = (s_sel + s_nview - 1) % s_nview; break;
	case K_DOWN: if (s_nview) s_sel = (s_sel + 1) % s_nview; break;
	case K_LEFT: case K_PGUP: s_sel = s_sel > n ? s_sel - n : 0; break;
	case K_RIGHT: case K_PGDN: s_sel = s_sel + n < s_nview ? s_sel + n : s_nview ? s_nview - 1 : 0; break;
	case K_OK: answer(LX_LIST_OK, chosen()); return;
	case K_RUN: if (s_typing) { s_typing = false; break; } answer(LX_LIST_RUN, chosen()); return;
	case K_FAV: answer(LX_LIST_FAV, chosen()); return;
	case K_SEARCH: s_typing = !s_typing; break;
	case K_CANCEL: s_typing = false; pick_clear(); return;
	case K_TABP: case K_TABN: if (s_list) answer(LX_LIST_TAB, (s_list->tab + (k == K_TABN ? 1 : 2)) % 3); return;
	case K_BACK: if (s_typing) { s_typing = false; break; } if (*q) { pick_clear(); return; } answer(LX_LIST_BACK, chosen()); return;
	}
	pick_draw();
}
static void ask_modal_done(int i) { if (!s_ask_modal || !s_due) return; modal_close(); s_ask_modal = false; if (s_under == s_pk) lv_obj_invalidate(s_pk); answer(0, i); }
static void ask_vol_done(void) { answer(0, s_volume); }

static void under(void)                                /* what belongs on the plane once the HOME menu is not there */
{
	lv_screen_load(s_under); if (s_modal && s_ask_modal) hide(s_modal, false);
	focus(s_modal || s_under == s_volscr ? first_goal(root()) : NULL); s_vol_until = now_us() + 3000000; lv_obj_invalidate(s_under);
}
static void ask_reset(void)
{
	if (s_ask_modal) { modal_close(); s_ask_modal = false; }
	if (s_asking || s_hold) display_menu_off();
	s_asking = s_due = s_hold = s_typing = false; free(s_list); free(s_open); s_list = s_open = NULL; s_nview = s_sel = s_top = 0; *s_cv_want = 0; s_cv_at = 0; cover_drop();
}
static char s_st_app[32];                              /* open_store: the page for when the app has ended */
static void open_answer(bool last)
{
	const char *t = s_open->title; int r = PAPP_E_NOT_FOUND;
	if (s_open->flags & LX_ASK_STORE) { snprintf(s_st_app, sizeof s_st_app, "%.31s", t); free(s_open); s_open = NULL; app_answer(0, 0); return; }
	if (*t != '/') { for (int i = 0; i < s_n && r; i++) if (!s_app[i].folder && !strcmp(s_app[i].id, t)) { t = s_app[i].path; r = 0; } } else r = 0;
	if (r && !last && (s_scan_at || s_scan_pid)) { scan(); return; }        /* it may have come a moment ago: scanned() asks again */
	if (!r) r = app_open(t, s_open->text, s_open->flags & LX_ASK_KEEP ? s_open->arg : NULL);
	free(s_open); s_open = NULL; app_answer(0, r);
}
bool ui_ask(int fd)
{
	struct stat st; lx_ask_t *q;
	/* a file in memory, or reading it could take for ever; and a copy, because the app can still change it */
	if (fcntl(fd, F_GET_SEALS) < 0 || fstat(fd, &st) || st.st_size < (off_t)sizeof *q || st.st_size > (off_t)(sizeof *q + LX_ASK_MAX * sizeof(lx_ask_item_t)) || !(q = malloc(st.st_size))) return false;
	bool ok = pread(fd, q, st.st_size, 0) == st.st_size && st.st_size == (off_t)(sizeof *q + (uint64_t)q->n * sizeof(lx_ask_item_t));
	if (!ok || q->kind < LX_ASK_LIST || q->kind > LX_ASK_OPEN || (q->kind != LX_ASK_LIST && q->n > 7) || (q->kind == LX_ASK_MENU && !q->n)) { free(q); return false; }
	q->title[sizeof q->title - 1] = q->text[sizeof q->text - 1] = q->arg[sizeof q->arg - 1] = 0; q->tab %= 3;
	for (uint32_t i = 0; i < q->n; i++) ((lx_ask_item_t *)items(q))[i].name[sizeof items(q)->name - 1] = ((lx_ask_item_t *)items(q))[i].cover[sizeof items(q)->cover - 1] = 0;
	if (q->kind == LX_ASK_OPEN) { free(s_open); s_open = q; open_answer(false); return true; }
	if (s_ask_modal) { modal_close(); s_ask_modal = false; } else if (s_modal) modal_close();
	if (!s_asking) { s_asking = true; s_hold = false; s_under = s_clear; s_held = 0; input_focus(false); if (!s_menu_on) lv_screen_load(s_clear); }
	s_due = true;
	if (q->kind == LX_ASK_LIST) {
		bool keep = q->flags & LX_ASK_KEEP && s_list; int *v = realloc(s_view, (q->n + 1) * sizeof *v); if (!v) { free(q); return false; }
		s_view = v; free(s_list); s_list = NULL;
		if (!keep) { s_typing = false; lv_textarea_set_text(s_pk_text, ""); s_top = 0; }
		s_list = q; s_under = s_pk; put(s_pk_title, q->title); q->covers[sizeof q->covers - 1] = 0;
		int rw = *q->covers ? COVER_X - EDGE - 8 : UI_W - 2 * EDGE + 24;
		for (int i = 0; i < ROWS; i++) { lv_obj_set_width(s_pk_row[i], rw); lv_obj_set_width(s_pk_name[i], rw - 84); }
		for (int i = 0; i < 3; i++) lv_obj_set_style_bg_color(s_pk_tab[i], (int)q->tab == i ? C_BLUE : C_FIELD, 0);
		pick_filter(q->sel);
	} else if (q->kind == LX_ASK_VOLUME) { s_under = s_volscr; volume_told(); free(q); }
	else {
		s_ask_modal = true; modal_open(q->title, q->kind == LX_ASK_MESSAGE ? q->text : NULL);
		if (q->kind == LX_ASK_MESSAGE) { modal_add("OK", A_ANSWER, false); lv_obj_scroll_to_y(lv_obj_get_child(s_modal, 0), 0, LV_ANIM_OFF); }
		else { lv_obj_t *f = NULL; for (int i = 0; i < (int)q->n; i++) { modal_add(items(q)[i].name, A_ANSWER + i, false); if (i == q->sel) f = lv_obj_get_child(lv_obj_get_child(s_modal, 0), -1); } if (f) focus(f); }
		if (s_menu_on) hide(s_modal, true);
		free(q);
	}
	if (!s_menu_on) { if (s_ask_modal) { lv_screen_load(s_under); lv_obj_invalidate(s_under); } else under(); } else focus(first_goal(s_menu_scr));
	return true;
}
void ui_ask_done(bool loading)
{
	if (!s_asking) return;
	bool menu = s_menu_on; ask_reset();
	if (loading && !display_app_visible()) { s_hold = true; s_under = s_load; if (!menu) under(); }       /* else the home screen would flash up */
	input_focus(!app_frozen());
}

/* -- the HOME menu, on its own plane over the frozen app -- */
static void menu_note(const char *t) { put(s_menu_note, t); }
static void menu_layout(void)                          /* an app with a menu of its own has one button more; not while it is asking something already */
{
	bool game = app_menu() && !s_asking && !s_hold; int y = 82;
	hide(s_menu_part[1], !game);
	for (int i = 0; i < 6; i++) if (i != 1 || game) { lv_obj_set_y(s_menu_part[i], y); y += i < 4 ? 70 : 80; }
	lv_obj_set_size(s_menu_box, 560, game ? 490 : 420); lv_obj_set_y(s_menu_box, game ? 115 : 150);
}
static void menu_open(void)
{
	char t[60]; const char *n = strrchr(s_now, '/') ? strrchr(s_now, '/') + 1 : s_now;
	for (int i = 0; i < s_n; i++) if (!strcmp(s_app[i].path, s_now)) n = s_app[i].name;
	g_menu_asked = now_us();
	if (app_freeze(true)) { app_stop(2000); return; }
	s_menu_on = true; focus(NULL); if (s_ask_modal) lv_obj_add_flag(s_modal, LV_OBJ_FLAG_HIDDEN);
	lv_screen_load(s_menu_scr);
	snprintf(t, sizeof t, "%.45s is paused", n); put(s_menu_title, t); menu_note(""); volume_told();
	menu_layout(); focus(first_goal(s_menu_scr)); lv_obj_invalidate(s_menu_scr);
}
static void menu_close(bool resume)
{
	if (!s_menu_on) return;
	s_menu_on = false; focus(NULL); if (s_asking || s_hold) under(); else display_menu_off();
	if (resume && app_running()) app_freeze(false);
}
static void screenshot(void)
{
	time_t now = time(NULL); struct tm tm; char w[32], n[60]; localtime_r(&now, &tm); strftime(w, sizeof w, "%Y%m%d-%H%M%S", &tm);
	const char *b = strrchr(s_now, '/') ? strrchr(s_now, '/') + 1 : "app"; snprintf(n, sizeof n, "%.*s", (int)strcspn(b, "."), b);
	snprintf(s_shot, sizeof s_shot, "%s/screenshots", s_path.sd); mkdir(s_shot, 0777);
	snprintf(s_shot, sizeof s_shot, "%.200s/screenshots/%.50s-%s.png", s_path.sd, n, w);
	if (s_shot_pid) return;
	pid_t p = display_shot(s_shot, false);
	if (p > 0) { s_shot_pid = p; menu_note("Saving the picture..."); } else menu_note("No picture to save");
}
static int64_t s_off_at;                               /* the power button was pressed: when it is done at the latest */
static void turn_off(bool restart)
{
	if (s_save_at) conf_save();
	put(s_state, restart ? "Restarting" : "Shutting down");
	if (!restart) { int fd = open("/run/lx-poweroff", O_WRONLY | O_CREAT | O_CLOEXEC, 0644); if (fd >= 0) close(fd); }      /* init cannot tell its last steps which of the two it is: "lx-update last" */
	if (!fork()) { sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL); const char *p = restart ? "reboot" : "poweroff"; execlp(p, p, (char *)NULL); _exit(127); }
}
static void on_power(void)                             /* shuts down without asking; an app may save first */
{
	if (s_off_at) return;
	s_off_at = now_us() + 4000000; if (app_running()) { ask_reset(); menu_close(false); app_stop(3000); }
}
static void on_home(void)
{
	if (s_auto_until) { auto_stop(); return; }
	if (s_step >= 0 || s_su_step >= 0) return;           /* it is one of the buttons to press */
	if (s_menu_on) menu_close(true);
	else if (app_running()) { if (!app_stopping()) { if (display_has_menu()) menu_open(); else { logf_("HOME: ending the app"); app_stop(2000); } } }
	else { if (s_modal) modal_close(); if (lv_display_get_screen_active(s_disp[0]) != s_home || *s_folder) { *s_folder = 0; go_home(); } }
}

/* -- every button -- */
static void act(int a)
{
	if (a >= A_ANSWER - 1) { ask_modal_done(a - A_ANSWER); return; }
	if (a >= A_SU) { su_act(a); return; }
	if (a >= A_ST_TAB) { st_tab(a - A_ST_TAB); return; }
	if (a >= A_TAB) { answer(LX_LIST_TAB, a - A_TAB); return; }
	if (a >= A_PK_OK && a <= A_PK_BACK) { static const int k[] = { K_OK, K_RUN, K_FAV, K_SEARCH, K_BACK }; pick_press(k[a - A_PK_OK]); return; }
	bool in_modal = s_modal != NULL && !s_menu_on; int zone = a - A_SET_ZONE, to = a - A_TO_FOLDER; char t[600];
	if (in_modal) modal_close();
	switch (a) {
	case A_OPEN: for (int i = 0; i < s_n; i++) if (!strcmp(s_app[i].path, s_target)) for (uint32_t k = 0; k < lv_obj_get_child_count(s_grid); k++) { lv_obj_t *o = lv_obj_get_child(s_grid, k); if (lv_obj_has_flag(o, GOAL) && (int)(intptr_t)lv_obj_get_user_data(o) == i) { lv_obj_send_event(o, LV_EVENT_CLICKED, NULL); return; } } break;
	case A_RENAME: name_open("New name of the folder", s_target_name, true); break;
	case A_DELETE: modal_open("Delete this folder?", "Its apps go back to the main page. No app is deleted."); modal_add("Cancel", A_CLOSE, false); modal_add("Delete", A_DELETE_YES, true); break;
	case A_DELETE_YES: folder_delete(); break;
	case A_REMOVE: snprintf(t, sizeof t, "Remove %s?", s_target_name); { char d[224], x[340]; snprintf(d, sizeof d, "%s", s_target); *strrchr(d, '/') = 0; snprintf(x, sizeof x, "This deletes %s and everything in it. ROMs and saves kept elsewhere stay.", d); modal_open(t, x); }
		modal_add("Cancel", A_CLOSE, false); modal_add(LV_SYMBOL_TRASH " Remove", A_REMOVE_YES, true); break;
	case A_REMOVE_YES: remove_app(); break;
	case A_PICK: modal_open("Move to folder", NULL);
		for (int k = 0; k < s_n; k++) { int i = s_order[k]; if (s_app[i].folder && strcmp(s_app[i].name, s_folder)) modal_add(s_app[i].name, A_TO_FOLDER + i, false); }
		modal_add(LV_SYMBOL_PLUS " New folder", A_NEW_MOVE, false); modal_add("Cancel", A_CLOSE, false); break;
	case A_OUT: move_app(""); break;
	case A_NEW_MOVE: s_target_move = true; name_open("Name of the new folder", "New folder", false); break;
	case A_NEW: if (*s_folder) { snprintf(t, sizeof t, "%s/apps/%s", s_path.sd, s_folder); *s_folder = 0; focus(NULL); home_show(t); } else { s_target_move = false; name_open("Name of the new folder", "New folder", false); } break;
	case A_SETTINGS: settings_show(); break;
	case A_SETUP: s_su_only = false; s_su_again = s_su_mapped = true; s_su_nopad = !input_pads(); s_su_back = SU_HELLO; su_go(SU_HELLO); su_show(); break;
	case A_BACK: go_back(); break;
	case A_FIND: find_open(""); break;
	case A_CARD: snprintf(t, sizeof t, "%s, %s.\nThe card can be read in a PC: apps are in \"apps\", games in \"roms\".", lv_label_get_text(s_free), lv_label_get_text(s_napps)); message("SD card", t); break;
	case A_ZONE: modal_open("Time zone", NULL); for (int i = 0; i < ZONES; i++) modal_add(k_zone[i].name, A_SET_ZONE + i, false); break;
	case A_AUTO:
		if (*s_auto) { modal_open("At boot", "This app starts by itself when the board is switched on."); modal_add("Choose another app", A_AUTO_PICK, false); modal_add("None", A_AUTO_NONE, false); modal_add("Cancel", A_CLOSE, false); break; }
		/* fall through */
	case A_AUTO_PICK: s_auto_pick = true; find_open(""); break;
	case A_AUTO_NONE: auto_choose(""); break;
	case A_AGAIN: { int i = app_at(s_again_path); if (i >= 0) app_open_from_here(i); break; }
	case A_DETAILS: modal_open("Report", ctl_crash()); modal_add("OK", A_CLOSE, false); lv_obj_scroll_to_y(lv_obj_get_child(s_modal, 0), 0, LV_ANIM_OFF); break;
	case A_PADS: pads_menu(); break;
	case A_MAP: map_begin(); break;
	case A_ROTATION: case A_FORCE: wheel_next(a); break;
	case A_UNMAP: if (!s_map_pid) { s_unmap = true; s_map_pid = input_pad_map(s_map_player, NULL); } break;
	case A_MAP_STOP: map_end(NULL); break;
	case A_BT: bt_show(); break;
	case A_BT_JOIN: bt_connect(s_btd.addr); break;
	case A_BT_FORGET: bt_forget(s_btd.addr); break;
	case A_STORE: store_show(NULL); break;
	case A_ST_GET: for (int i = 0; i < store_state()->n; i++) if (!strcmp(store_state()->app[i].id, s_st_id)) { int h = st_have(&store_state()->app[i]); store_get(i, h >= 0 ? s_app[h].path : ""); } break;
	case A_ST_STOP: store_stop(); break;
	case A_ST_START: { int i = app_at(s_target); if (i >= 0) app_open_from_here(i); break; }
	case A_ST_AGAIN: store_again(); break;
	case A_WIFI: wifi_show(); break;
	case A_WIFI_JOIN: wifi_join(s_net.ssid, NULL); break;
	case A_WIFI_FORGET: wifi_forget(s_net.ssid); break;
	case A_OFF: modal_open("Shut down?", "Wait for the picture to go before you unplug the power."); modal_add("Cancel", A_CLOSE, false); modal_add(LV_SYMBOL_REFRESH " Restart", A_RESTART_YES, false); modal_add(LV_SYMBOL_POWER " Shut down", A_OFF_YES, true); break;
	case A_OFF_YES: case A_RESTART_YES:
		turn_off(a == A_RESTART_YES); break;
	case A_SYS: { int s = sysup_state()->state; if (s != SYS_WORKING && s != SYS_READY && s != SYS_LOOKING) sysup_run(false); sys_page(); break; }
	case A_SYS_GET: sysup_run(true); sys_page(); break;
	case A_SYS_STOP: sysup_stop(); sys_page(); break;
	case A_RESUME: menu_close(true); break;
	case A_GAME_MENU: menu_close(true); input_press(app_menu()); break;
	case A_SHOT: screenshot(); break;
	case A_QUIT: ask_reset(); menu_close(false); app_stop(2000); break;
	default:
		if (zone >= 0 && zone < ZONES) { zone_set(zone); put(lv_obj_get_child(s_zone, 0), k_zone[zone].name); save_soon(); if (s_su_step >= 0) { s_su_focus = SU_NEXT; if (s_focus && lv_obj_get_screen(s_focus) == s_su) focus(NULL); s_su_dirty = true; } }
		else if (to >= 0 && to < s_n) { char n[40]; snprintf(n, sizeof n, "%s", s_app[to].name); move_app(n); }
	}
}

/* -- input: what a press means -- */
static void press(int k)
{
	lv_obj_t *kb = kb_now(), *scr = scr_now(); uint32_t code;
	if (scr == s_su && !s_modal && !s_menu_on && su_press(k)) return;
	if (s_asking && !s_menu_on && s_under == s_volscr && !s_modal) {
		if (k > K_RIGHT) ask_vol_done(); else { int v = s_volume + (k == K_RIGHT || k == K_UP ? 5 : -5); volume(v < 0 ? 0 : v > 100 ? 100 : v); }
		return;
	}
	if (s_step >= 0) { if (k == K_BACK) map_end(NULL); return; }
	int dx = (k == K_RIGHT) - (k == K_LEFT), dy = (k == K_DOWN) - (k == K_UP);
	if (kb && k <= K_OK) {
		static const uint32_t key[] = { 0, LV_KEY_UP, LV_KEY_DOWN, LV_KEY_LEFT, LV_KEY_RIGHT };
		lv_obj_add_state(kb, LV_STATE_FOCUSED);
		if (k == K_OK && lv_buttonmatrix_get_selected_button(kb) != LV_BUTTONMATRIX_BUTTON_NONE) lv_obj_send_event(kb, LV_EVENT_VALUE_CHANGED, NULL);
		else { code = k == K_OK ? LV_KEY_RIGHT : key[k]; lv_obj_send_event(kb, LV_EVENT_KEY, &code); }
		return;
	}
	if (picking()) { pick_press(k); return; }
	if (s_modal && !s_menu_on && dy) {                 /* a long message moves; in a menu, the ring does */
		lv_obj_t *b = lv_obj_get_child(s_modal, 0), *f = s_focus; focus_move(0, dy);
		if (f == s_focus) lv_obj_scroll_by_bounded(b, 0, -dy * 80, LV_ANIM_OFF);
		return;
	}
	if ((dx || dy) && s_focus && dx && lv_obj_check_type(s_focus, &lv_slider_class)) { int v = s_volume + dx * 5; volume(v < 0 ? 0 : v > 100 ? 100 : v); }
	else if (dx || dy) focus_move(dx, dy);
	else if (k == K_OK) {
		if (!s_focus) { if (scr == s_name && !s_modal && !s_menu_on) s_kb_wanted = true; else focus_move(0, 1); }
		else if (lv_obj_check_type(s_focus, &lv_switch_class)) { if (lv_obj_has_state(s_focus, LV_STATE_CHECKED)) lv_obj_remove_state(s_focus, LV_STATE_CHECKED); else lv_obj_add_state(s_focus, LV_STATE_CHECKED); lv_obj_send_event(s_focus, LV_EVENT_VALUE_CHANGED, NULL); }
		else lv_obj_send_event(s_focus, LV_EVENT_CLICKED, NULL);
	}
	else if (k == K_BACK) {
		if (s_menu_on) menu_close(true); else if (s_ask_modal) act(A_ANSWER - 1); else if (s_modal) modal_close(); else if (scr != s_home) { if (scr == s_name) s_target_move = false; go_back(); } else if (*s_folder) act(A_NEW);
	}
	else if (k == K_MENU && !s_menu_on && !s_modal && scr == s_home && s_focus && lv_obj_get_parent(s_focus) == s_grid && (int)(intptr_t)lv_obj_get_user_data(s_focus) != STORE_TILE) tile_menu((int)(intptr_t)lv_obj_get_user_data(s_focus));
}
static bool mine(void) { return s_menu_on || s_asking || !app_running(); }      /* else an app is starting or ending: nobody listens */
static void on_pad(int p, uint32_t b, int lx, int ly)
{
	uint32_t was = s_prev[p], now;
	const uint32_t dpad = PAPP_BTN_UP | PAPP_BTN_DOWN | PAPP_BTN_LEFT | PAPP_BTN_RIGHT;
	int dead = s_stick[p] ? 12000 : 16000;             /* the left stick is a D-pad too */
	if (!(b & dpad)) { if (abs(lx) > abs(ly)) { if (abs(lx) > dead) b |= lx < 0 ? PAPP_BTN_LEFT : PAPP_BTN_RIGHT; } else if (abs(ly) > dead) b |= ly < 0 ? PAPP_BTN_UP : PAPP_BTN_DOWN; s_stick[p] = !!(b & dpad); }
	s_prev[p] = b; now = b & ~was;
	if (!mine()) { s_held = 0; return; }
	if (s_auto_until) { if (now) auto_stop(); return; }
	if (s_step >= 0 && p == s_map_player) { map_feed(); return; }
	if (now) { s_by_pad = true; s_last_pad = p; }
	if (su_on(SU_PAD) && !s_modal) { su_pad(); return; }
	int k = now & PAPP_BTN_UP ? K_UP : now & PAPP_BTN_DOWN ? K_DOWN : now & PAPP_BTN_LEFT ? K_LEFT : now & PAPP_BTN_RIGHT ? K_RIGHT : 0;
	if (k) { s_held = k; s_repeat_at = now_us() + REPEAT_FIRST * 1000; press(k); }
	else if (!(b & dpad)) s_held = 0;
	if (picking() && !kb_now() && now & (PAPP_BTN_X | PAPP_BTN_L1 | PAPP_BTN_R1 | PAPP_BTN_L2 | PAPP_BTN_R2)) {
		press(now & PAPP_BTN_X ? K_FAV : now & PAPP_BTN_L1 ? K_TABP : now & PAPP_BTN_R1 ? K_TABN : now & PAPP_BTN_L2 ? K_PGUP : K_PGDN); return;
	}
	if (picking() && now & (PAPP_BTN_START | PAPP_BTN_Y)) { press(now & PAPP_BTN_Y ? K_SEARCH : K_RUN); return; }
	if (scr_now() == s_st_scr && !s_modal && now & (PAPP_BTN_L1 | PAPP_BTN_R1)) { st_tab(st_tab_now() + (now & PAPP_BTN_R1 ? 1 : -1)); return; }
	if (now & (PAPP_BTN_A | PAPP_BTN_START) && !(b & PAPP_BTN_SELECT)) press(K_OK);
	if (now & PAPP_BTN_B) press(K_BACK);
	if (now & (PAPP_BTN_X | PAPP_BTN_Y)) press(K_MENU);
}
static void on_key(uint8_t u, bool down, int text)
{
	lv_obj_t *scr = scr_now(), *t = s_modal || s_menu_on ? NULL : scr == s_find ? s_find_text : scr == s_name ? s_name_text : NULL;
	int k = u == 0x52 ? K_UP : u == 0x51 ? K_DOWN : u == 0x50 ? K_LEFT : u == 0x4F ? K_RIGHT : 0; bool arrow = k;
	if (!down) { if (k == (int)s_held) s_held = 0; return; }
	if (!mine()) return;
	if (s_su_step < 0) s_su_nopad = true;                /* somebody gets along without a controller */
	s_by_pad = s_kb_wanted = false;
	if (s_auto_until) { auto_stop(); return; }
	if (picking()) {
		if (s_typing) { s_typing = false; pick_draw(); }    /* here the letters always go to the search */
		if (arrow) { s_held = k; s_repeat_at = now_us() + REPEAT_FIRST * 1000; }
		if (!k) k = u == 0x28 || u == 0x58 ? K_OK : u == 0x29 ? K_BACK : u == 0x4B ? K_PGUP : u == 0x4E ? K_PGDN : u == 0x2B ? K_TABN : 0;
		if (k) press(k); else if (u == 0x2A) lv_textarea_delete_char(s_pk_text); else if (u == 0x4C) pick_clear();
		else if (text > 32 && text != 127) lv_textarea_add_char(s_pk_text, text); else if (text == 32 && *lv_textarea_get_text(s_pk_text)) lv_textarea_add_char(s_pk_text, ' ');
		return;
	}
	if (t && !(arrow && (scr == s_find && k <= K_DOWN))) {     /* typing. Up and down choose among what was found */
		if (k == K_LEFT) lv_textarea_cursor_left(t); else if (k == K_RIGHT) lv_textarea_cursor_right(t);
		else if (u == 0x28 || u == 0x58) { if (t == s_find_text) find_go(); else name_done(); }
		else if (u == 0x2A) lv_textarea_delete_char(t); else if (u == 0x4C) lv_textarea_delete_char_forward(t);
		else if (u == 0x29) { s_target_move = false; go_back(); }
		else if (text >= 32 && text != 127) lv_textarea_add_char(t, text);
		return;
	}
	if (t) { if (s_focus) focus_move(0, k == K_DOWN ? 1 : -1); return; }
	if (!s_modal && !s_menu_on && scr == s_home && text > 32 && text < 127 && isalnum(text)) { char first[2] = { text, 0 }; find_open(first); return; }
	if (!k) k = u == 0x28 || u == 0x58 || u == 0x2C ? K_OK : u == 0x29 || u == 0x2A ? K_BACK : u == 0x2B || u == 0x65 ? K_MENU : 0;
	if (arrow) { s_held = k; s_repeat_at = now_us() + REPEAT_FIRST * 1000; }
	if (k) press(k);
}
static void mouse_read(lv_indev_t *i, lv_indev_data_t *d) { (void)i; d->point.x = s_mx; d->point.y = s_my; d->state = s_mb & 1 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED; }
static void on_mouse(int dx, int dy, int wheel, uint32_t b)
{
	uint32_t was = s_mb; if (b != ~0u) s_mb = b;
	if (!mine()) return;
	if (s_su_step < 0) s_su_nopad = true;
	s_by_pad = false;
	if (s_auto_until && s_mb) { auto_stop(); return; }
	int k = over(); lv_obj_t *c = s_cursor[k], *g = lv_display_get_screen_active(s_disp[0]) == s_find ? s_find_grid : s_modal ? lv_obj_get_child(s_modal, 0) : lv_display_get_screen_active(s_disp[0]) == s_wifi_scr ? s_wifi_list : lv_display_get_screen_active(s_disp[0]) == s_bt_scr ? s_bt_list : lv_display_get_screen_active(s_disp[0]) == s_st_scr ? s_st_list : s_grid;
	s_mx += dx * UI_W / g_disp_w; s_my += dy * UI_H / g_disp_h;
	if (dx && !(dx * UI_W / g_disp_w)) s_mx += dx < 0 ? -1 : 1;
	if (dy && !(dy * UI_H / g_disp_h)) s_my += dy < 0 ? -1 : 1;
	s_mx = s_mx < 0 ? 0 : s_mx >= UI_W ? UI_W - 1 : s_mx; s_my = s_my < 0 ? 0 : s_my >= UI_H ? UI_H - 1 : s_my;
	if (lv_indev_get_display(s_mouse) != s_disp[k]) { lv_indev_set_display(s_mouse, s_disp[k]); lv_indev_reset(s_mouse, NULL); }
	lv_obj_set_pos(c, s_mx, s_my); lv_obj_remove_flag(c, LV_OBJ_FLAG_HIDDEN); s_mouse_at = now_us() + 5000000;
	if (wheel && picking()) { s_sel -= wheel * 3; s_sel = s_sel >= s_nview ? s_nview - 1 : s_sel; if (s_sel < 0) s_sel = 0; pick_draw(); }
	else if (wheel && !k) lv_obj_scroll_by_bounded(g, 0, wheel * 80, LV_ANIM_OFF);
	if (s_mb & 2 && !(was & 2)) { press(K_BACK); return; }
	lv_indev_read(s_mouse);
}
const input_ui_t ui_input = { on_home, on_pad, on_key, on_mouse, on_power };

/* -- the rest of lx-core -- */
void ui_card(void) { s_auto_read = false; conf_load(); if (!app_running()) scan(); else s_scan_at = 1; }
void ui_quit(void) { if (s_save_at) { s_save_at = 0; conf_save(); } }
void ui_text_changed(void) { s_status_at = 0; }
void ui_app_started(const char *path) { if (s_auto_until) auto_stop(); if (s_step >= 0) map_end(NULL); snprintf(s_now, sizeof s_now, "%s", path); s_held = 0; if (*s_running) snprintf(s_running, sizeof s_running, "%s", path); ask_reset(); menu_close(false); }     /* the next of a chain that began here */
void ui_app_ended(const char *path, const app_result_t *r)
{
	bool from_here = *s_running && !strcmp(path, s_running); const char *n = strrchr(path, '/') ? strrchr(path, '/') + 1 : path; char t[80], x[500];
	for (int i = 0; i < s_n; i++) if (!strcmp(s_app[i].path, path)) n = s_app[i].name;
	ask_reset(); menu_close(false); *s_running = 0; s_note_at = 1; s_status_at = 0;
	bool to_store = *s_st_app && r->code == PAPP_EXIT_OPEN_APP && !r->signal; if (to_store) { if (s_modal) modal_close(); store_show(s_st_app); }
	*s_st_app = 0; if (to_store) return;
	if (!from_here) return;                            /* started from a PC: that is where its end is told */
	if (s_order) qsort(s_order, s_n, sizeof *s_order, by_name);
	if (lv_display_get_screen_active(s_disp[0]) == s_home) { focus(NULL); grid_fill(s_last); }
	if (r->oom) { snprintf(t, sizeof t, "%.40s needed too much memory", n); snprintf(x, sizeof x, "It was ended at %d MB, the most one app may use.", g_profile.app_mem_mb); message(t, x); }
	else if (r->signal && !r->forced) { snprintf(t, sizeof t, "%.40s stopped working", n); snprintf(x, sizeof x, "%s\nA report is on the card, in crash_reports.", *r->why ? r->why : "It crashed."); modal_open(t, x); modal_add("OK", A_CLOSE, false); snprintf(s_again_path, sizeof s_again_path, "%s", path); modal_add("Start it again", A_AGAIN, false); modal_add("Details", A_DETAILS, false); }
	else if (r->failed || (*r->why && !r->forced)) { snprintf(t, sizeof t, "%.40s cannot start", n); message(t, r->why); }
}
bool ui_child_ended(pid_t p, int st)
{
	if (p == s_scan_pid) scanned(st);
	else if (p == s_cv_pid) cover_came(st);
	else if (p == s_map_pid) map_saved(st);
	else if (p == s_rm_pid) { s_rm_pid = 0; scan(); if (st && !app_running()) message("Some files are left", "Not all files of the app could be removed."); }
	else if (p == s_shot_pid) { char t[330]; s_shot_pid = 0; if (st) snprintf(t, sizeof t, "The picture could not be saved"); else snprintf(t, sizeof t, "Saved: screenshots/%s", strrchr(s_shot, '/') + 1); menu_note(t); }
	else return false;
	return true;
}

/* -- the speed display: clocks and pictures a second in a corner, over a running app -- */
static rect_t s_meter_rect = { 836, 12, 432, 36 };    /* all of it can be divided by 4: whole pixels on every screen */
static void build_meter(void)
{
	int w[3] = { 160, 156, 100 }; clock_kind_t k[2];
	if (clock_kinds(k, 2) == 2) { w[0] += 104; s_meter_rect.x -= 104; s_meter_rect.w += 104; }     /* two clocks */
	s_meter_scr = lv_obj_create(NULL); lv_obj_remove_style_all(s_meter_scr); lv_obj_remove_flag(s_meter_scr, LV_OBJ_FLAG_SCROLLABLE);
	for (int i = 0, x = s_meter_rect.x; i < 3; x += w[i++] + 8) {
		lv_obj_t *b = box(s_meter_scr, x, s_meter_rect.y, w[i], s_meter_rect.h); lv_obj_set_style_bg_color(b, C(0), 0); lv_obj_set_style_bg_opa(b, LV_OPA_40, 0); lv_obj_set_style_radius(b, 10, 0);
		s_meter_val[i] = label(b, F(20), C_TEXT, ""); lv_obj_center(s_meter_val[i]);
	}
}
static void meter_tick(int64_t now, int64_t *next)
{
	bool on = s_meter && app_running() && !app_stopping() && !over() && display_has_menu() && display_app_visible();
	if (!on && s_meter_up && !over()) display_menu_off();
	if (on && !s_meter_up) { lv_screen_load(s_meter_scr); lv_obj_invalidate(s_meter_scr); s_meter_at = 0; s_meter_from = 0; }
	s_meter_up = on;
	if (!on) return;
	if (now >= s_meter_at) {
		char t[40]; clock_kind_t k[2]; int c = clock_cpu_mhz(), g = clock_gpu_mhz();
		display_menu_due();
		if (c && clock_kinds(k, 2) == 2) snprintf(t, sizeof t, "%s %d, %s %d MHz", k[0].name, k[0].mhz, k[1].name, k[1].mhz);
		else if (c) snprintf(t, sizeof t, "CPU %d MHz", c); else snprintf(t, sizeof t, "CPU --");
		put(s_meter_val[0], t);
		if (g) snprintf(t, sizeof t, "GPU %d MHz", g); else snprintf(t, sizeof t, "GPU --");
		put(s_meter_val[1], t);
		if (s_meter_from) snprintf(t, sizeof t, "%d FPS", (int)(((g_frames - s_meter_frames) * 1000000 + (now - s_meter_from) / 2) / (now - s_meter_from))); else snprintf(t, sizeof t, "-- FPS");
		put(s_meter_val[2], t);
		s_meter_from = now; s_meter_frames = g_frames; s_meter_at = now + 1000000;
	}
	if (s_meter_at < *next) *next = s_meter_at;
}

static int64_t s_draw_us, s_draw_max; static unsigned s_draws;
int ui_tick(void)
{
	int64_t now = now_us(), next = now + 60000000;
	bool idle = !app_running();
	if (s_menu_on && !app_frozen()) menu_close(false);         /* thawed or stopped by somebody else */
	if (s_save_at && now >= s_save_at) { s_save_at = 0; conf_save(); }
	if (s_off_at) { if (idle || now >= s_off_at) { s_off_at = 0; turn_off(false); } else if (s_off_at < next) next = s_off_at; }
	if (s_scan_at && idle && now >= s_scan_at) scan();
	if (idle && now >= s_status_at) { s_status_at = now + 1000000; status(); }
	if (s_cv_at && !s_cv_pid && now >= s_cv_at) cover_read();
	if (s_hold && display_app_visible()) { s_hold = false; if (!s_menu_on) display_menu_off(); }
	if (s_asking && s_due && !s_menu_on && s_under == s_volscr) { if (now >= s_vol_until) ask_vol_done(); else if (s_vol_until < next) next = s_vol_until; }
	if (s_held && mine() && now >= s_repeat_at) { s_repeat_at = now + (picking() ? 60 : REPEAT) * 1000; press(s_held); }
	if (s_auto_until) { auto_tick(); if (s_auto_until) next = now + 40000; idle = !app_running(); }
	if (s_step >= 0) { map_feed(); int64_t e = s_step_at + STEP_US; if (s_down_at && s_down_at + STOP_US < e) e = s_down_at + STOP_US; if (s_step >= 0 && e < next) next = e; }
	if (s_mouse_at && now >= s_mouse_at) { s_mouse_at = 0; for (int k = 0; k < 2; k++) lv_obj_add_flag(s_cursor[k], LV_OBJ_FLAG_HIDDEN); }
	if (s_mb & 1 && mine()) lv_indev_read(s_mouse);             /* a held button may become a long press */
	radio_look(now, &next); wifi_look(); bt_look(); store_look(); sys_look(); su_tick(now, &next);
	meter_tick(now, &next);
	if (idle || over() || s_meter_up) {
		kb_now();
		uint32_t t = lv_timer_handler(); int k = over() || s_meter_up ? UI_MENU : UI_HOME;
		if (t != LV_NO_TIMER_READY && now + t * 1000LL < next) next = now + t * 1000LL;
		if (s_dirty[k] && display_ui_ready(k)) {
			int64_t a = now_us(); s_dirty[k] = false; display_menu_part(s_meter_up ? s_meter_rect : (rect_t){0});
			lv_display_refr_timer(s_refr[k]);
			s_draw_us = now_us() - a; s_draws++; if (s_draw_us > s_draw_max) s_draw_max = s_draw_us;
		}
	}
	if (s_save_at && s_save_at < next) next = s_save_at;
	if (s_cv_at && !s_cv_pid && s_cv_at < next) next = s_cv_at;
	if (idle && s_scan_at && s_scan_at < next) next = s_scan_at;
	if (idle && s_status_at < next) next = s_status_at;
	if (s_held && mine() && s_repeat_at < next) next = s_repeat_at;
	if (s_mb & 1 && mine() && now + 30000 < next) next = now + 30000;
	now = now_us();
	return next <= now ? 0 : (next - now) / 1000 + 1;
}

/* What is on the screen, as text: for tests, and for anybody without a screen */
static void tell(lv_obj_t *o, char *b, size_t n)
{
	size_t k = strlen(b);
	if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || k + 80 > n) return;
	bool sel = picking() && s_nview && o == s_pk_row[s_sel - s_top];
	if (o == s_cv) { snprintf(b + k, n - k, "(cover %s %dx%d%s)\n", s_cv_reads, (int)s_cv_img.header.w, (int)s_cv_img.header.h, lv_obj_get_style_opa(o, 0) == LV_OPA_COVER ? "" : " old"); return; }
	if (o == s_focus || sel) { strcat(b, "> "); k += 2; }
	for (int i = 0; i < ROWS; i++) if (o == s_pk_row[i]) { snprintf(b + k, n - k, "%s%s%.70s\n", lv_obj_has_flag(s_pk_fav[i], LV_OBJ_FLAG_HIDDEN) ? "" : "(favorite) ", lv_obj_has_flag(s_pk_save[i], LV_OBJ_FLAG_HIDDEN) ? "" : "(save) ", lv_label_get_text(s_pk_name[i])); return; }
	if (lv_obj_has_flag(o, GOAL) && (lv_obj_get_parent(o) == s_grid || lv_obj_get_parent(o) == s_find_grid)) { if ((int)(intptr_t)lv_obj_get_user_data(o) == STORE_TILE) { int u = st_updates(); if (u) snprintf(b + k, n - k, "Store\n(%d)\n", u); else strcat(b, "Store\n"); } else snprintf(b + k, n - k, "%s%s\n", s_app[(int)(intptr_t)lv_obj_get_user_data(o)].folder ? "folder " : "", s_app[(int)(intptr_t)lv_obj_get_user_data(o)].name); return; }
	if (lv_obj_check_type(o, &lv_switch_class)) { strcat(b, lv_obj_has_state(o, LV_STATE_CHECKED) ? "(on)\n" : "(off)\n"); return; }
	if (lv_obj_check_type(o, &lv_label_class) && *lv_label_get_text(o)) snprintf(b + k, n - k, "%.*s\n", o == s_su_text ? 500 : 70, lv_label_get_text(o));
	else if (lv_obj_check_type(o, &lv_textarea_class) && o == s_name_text && s_pw) { snprintf(b + k, n - k, "[%zu characters]\n", strlen(lv_textarea_get_text(o))); return; }      /* not for a log */
	else if (lv_obj_check_type(o, &lv_textarea_class)) { snprintf(b + k, n - k, "[%.70s]\n", lv_textarea_get_text(o)); return; }
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) tell(lv_obj_get_child(o, i), b, n);
}
void ui_status(char *b, size_t n)
{
	lv_obj_t *s = scr_now();
	snprintf(b, n, "screen %s draws %u last_us %lld max_us %lld menu_us %lld\n", s_menu_on ? "menu" : s_modal ? "box" : s == s_pk ? "pick" : s == s_volscr ? "volume" : over() ? "loading" : s == s_home ? "home" : s == s_set ? "settings" : s == s_map_scr ? "map" : s == s_auto_scr ? "starting" : s == s_find ? "search" : s == s_wifi_scr ? "wifi" : s == s_bt_scr ? "bluetooth" : s == s_st_scr ? "store" : s == s_su ? "setup" : s_pw ? "password" : "name", s_draws, (long long)s_draw_us, (long long)s_draw_max, (long long)g_menu_us);
	s_draw_max = 0; tell(root(), b, n);
	if (s_meter_up) { size_t k = strlen(b); snprintf(b + k, n - k, "over the app: %s, %s, %s\n", lv_label_get_text(s_meter_val[0]), lv_label_get_text(s_meter_val[1]), lv_label_get_text(s_meter_val[2])); }
}

static uint32_t tick_ms(void) { return now_us() / 1000; }
static void on_dirty(lv_event_t *e) { s_dirty[(int)(intptr_t)lv_event_get_user_data(e)] = true; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
	int k = d == s_disp[1]; rect_t *c = &s_changed[k];
	if (!c->w) *c = (rect_t){ a->x1, a->y1, a->x2, a->y2 };     /* corners until the last piece */
	else { if (a->x1 < c->x) c->x = a->x1; if (a->y1 < c->y) c->y = a->y1; if (a->x2 > c->w) c->w = a->x2; if (a->y2 > c->h) c->h = a->y2; }
	(void)px;
	if (lv_display_flush_is_last(d)) { display_ui_frame(k, s_px[k], (rect_t){ c->x, c->y, c->w - c->x + 1, c->h - c->y + 1 }); *c = (rect_t){0}; }
	lv_display_flush_ready(d);
}
static void build_home(void)
{
	char t[80]; lv_obj_t *o; s_home = screen();
	o = label(s_home, F(48), C_ACCENT, "SBC"); lv_obj_set_pos(o, EDGE, 20); lv_obj_update_layout(o);
	int x = EDGE + lv_obj_get_width(o) + 14; lv_obj_set_pos(label(s_home, F(48), C_TEXT, "Launcher"), x, 20);
	snprintf(t, sizeof t, "%s  Application Hub", *g_profile.name ? g_profile.name : g_profile.board); lv_obj_set_pos(label(s_home, F(16), C_DIM, t), EDGE + 2, 78);
	s_clock = label(s_home, F(48), C_TEXT, "--:--"); lv_obj_set_pos(s_clock, 570, 20);
	s_date = label(s_home, F(16), C_DIM, ""); lv_obj_set_pos(s_date, 574, 78);
	o = box(s_home, 890, 22, 256, 80); fill(o, C_PANEL, 16, 1); goal(o, 16); lv_obj_add_event_cb(o, on_act, LV_EVENT_CLICKED, (void *)A_CARD);
	lv_obj_set_pos(label(o, F(28), C_GREEN, LV_SYMBOL_SD_CARD), 16, 22); lv_obj_set_pos(label(o, F(16), C_TEXT, "SD Card"), 58, 8);
	s_free = label(o, F(16), C_GREEN, ""); lv_obj_set_pos(s_free, 58, 30); s_napps = label(o, F(14), C_DIM, ""); lv_obj_set_pos(s_napps, 58, 53);
	o = box(s_home, 1164, 28, 68, 68); fill(o, C_FIELD, 16, 1); goal(o, 16); lv_obj_center(label(o, F(28), C_TEXT, LV_SYMBOL_SETTINGS)); lv_obj_add_event_cb(o, on_act, LV_EVENT_CLICKED, (void *)A_SETTINGS);
	s_title = label(s_home, F(24), C_TEXT, "Applications"); lv_obj_set_pos(s_title, EDGE, 122); lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT); lv_obj_set_size(s_title, 440, 30);
	o = s_find_btn = box(s_home, 510, 118, 260, 38); fill(o, C_FIELD, 19, 1); goal(o, 19); lv_obj_add_event_cb(o, on_act, LV_EVENT_CLICKED, (void *)A_FIND);
	lv_obj_t *r = box(o, 16, 9, 15, 15); lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_border_width(r, 2, 0); lv_obj_set_style_border_color(r, C_DIM, 0);
	static const lv_point_precise_t h[] = { { 0, 0 }, { 5, 5 } }; r = lv_line_create(o); lv_line_set_points(r, h, 2); lv_obj_set_pos(r, 28, 21); lv_obj_set_style_line_width(r, 3, 0); lv_obj_set_style_line_color(r, C_DIM, 0);
	lv_obj_set_pos(label(o, F(16), C_DIM, "Search apps"), 48, 9);
	o = box(s_home, 1072, 118, 160, 38); goal(o, 10); lv_obj_add_event_cb(o, on_act, LV_EVENT_CLICKED, (void *)A_NEW); s_new = label(o, F(20), C(0x6F8FC0), ""); lv_obj_center(s_new);
	s_grid = grid(s_home, 160, 486);
	o = box(s_home, EDGE, 652, UI_W - 2 * EDGE, 44); fill(o, C_PANEL, 14, 1); lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(o, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	for (int i = 0; i < 5; i++) s_sys[i] = label(o, F(16), C_TEXT, "");
	s_state = label(o, F(16), C_GREEN, LV_SYMBOL_OK " System ready");
	o = s_radio_box = box(s_home, 100, 584, UI_W - 200, 56); fill(o, C_PANEL, 14, 1); lv_obj_center(label(o, F(20), C_WARN, RADIO_TEXT)); hide(o, true);
}
static lv_obj_t *row(int y, const char *sym, const char *t)
{
	lv_obj_t *r = box(s_set, EDGE, y, UI_W - 2 * EDGE, 60); fill(r, C_PANEL, 14, 1);
	lv_obj_align(label(r, F(24), C_ACCENT, sym), LV_ALIGN_LEFT_MID, 22, 0); lv_obj_align(label(r, F(24), C_TEXT, t), LV_ALIGN_LEFT_MID, 72, 0);
	return r;
}
static void build_settings(void)
{
	lv_obj_t *r; s_set = screen();
	button(s_set, EDGE, 24, 64, 64, C_FIELD, LV_SYMBOL_LEFT, A_BACK); lv_obj_set_pos(label(s_set, F(28), C_TEXT, "Settings"), EDGE + 88, 38);
	button(s_set, UI_W - EDGE - 220, 28, 220, 56, C_RED, LV_SYMBOL_POWER " Shut down", A_OFF);
	button(s_set, UI_W - EDGE - 220 - 12 - 270, 28, 270, 56, C_BLUE, LV_SYMBOL_REFRESH " System update", A_SYS); button(s_set, UI_W - EDGE - 220 - 12 - 270 - 12 - 190, 28, 190, 56, C_FIELD, LV_SYMBOL_HOME " Run setup", A_SETUP);
	r = row(108, LV_SYMBOL_VOLUME_MAX, "Volume"); s_vol = slider(r, 330, 23, UI_W - 2 * EDGE - 330 - 36); lv_obj_add_event_cb(s_vol, on_volume, LV_EVENT_VALUE_CHANGED, NULL); s_vol_val = label(r, F(24), C_DIM, ""); lv_obj_align(s_vol_val, LV_ALIGN_LEFT_MID, 226, 0);
	enum { HALF = (UI_W - 2 * EDGE - 12) / 2 };
	r = row(176, LV_SYMBOL_PLAY, "At boot"); lv_obj_set_width(r, HALF); s_auto_btn = button(r, 210, 5, HALF - 232, 50, C_BLUE, "", A_AUTO);
	r = row(176, LV_SYMBOL_LIST, "Developer apps"); lv_obj_set_width(r, HALF); lv_obj_set_x(r, EDGE + HALF + 12); s_dev = lv_switch_create(r); lv_obj_set_size(s_dev, 72, 38); lv_obj_align(s_dev, LV_ALIGN_RIGHT_MID, -22, 0); goal(s_dev, 19); lv_obj_add_event_cb(s_dev, on_dev, LV_EVENT_VALUE_CHANGED, NULL);
	r = row(244, LV_SYMBOL_WIFI, "Wi-Fi"); lv_obj_set_width(r, HALF); s_wifi = button(r, 210, 5, HALF - 232, 50, C_BLUE, "", A_WIFI);
	r = row(244, LV_SYMBOL_BELL, "Time zone"); lv_obj_set_width(r, HALF); lv_obj_set_x(r, EDGE + HALF + 12); s_zone = button(r, 230, 5, HALF - 252, 50, C_BLUE, "", A_ZONE);
	r = row(312, LV_SYMBOL_BLUETOOTH, "Bluetooth"); lv_obj_set_width(r, HALF); s_bt = button(r, 210, 5, HALF - 232, 50, C_BLUE, "", A_BT);
	r = row(312, LV_SYMBOL_KEYBOARD, "Controller"); lv_obj_set_width(r, HALF); lv_obj_set_x(r, EDGE + HALF + 12); s_pads = button(r, 230, 5, HALF - 252, 50, C_BLUE, "", A_PADS);
	r = row(380, LV_SYMBOL_EYE_OPEN, "Speed display"); lv_obj_align(label(r, F(20), C_DIM, "Clocks and pictures a second, over a running app"), LV_ALIGN_LEFT_MID, 290, 0); s_meter_sw = lv_switch_create(r); lv_obj_set_size(s_meter_sw, 72, 38); lv_obj_align(s_meter_sw, LV_ALIGN_RIGHT_MID, -22, 0); goal(s_meter_sw, 19); lv_obj_add_event_cb(s_meter_sw, on_meter, LV_EVENT_VALUE_CHANGED, NULL);
	r = box(s_set, EDGE, 448, UI_W - 2 * EDGE, 254); fill(r, C_PANEL, 14, 1); lv_obj_t *k = label(r, F(20), C_DIM, "Board\nScreen\nMemory\nCard\nNetwork\nInput\nRunning"); lv_obj_set_pos(k, 24, 18); lv_obj_set_style_text_line_space(k, 11, 0);
	s_info = label(r, F(20), C_TEXT, ""); lv_obj_set_pos(s_info, 170, 18); lv_obj_set_width(s_info, UI_W - 2 * EDGE - 194); lv_obj_set_style_text_line_space(s_info, 11, 0); lv_label_set_long_mode(s_info, LV_LABEL_LONG_CLIP);
}
static void build_wifi(void)
{
	s_wifi_scr = screen(); button(s_wifi_scr, EDGE, 24, 64, 64, C_FIELD, LV_SYMBOL_LEFT, A_BACK); lv_obj_set_pos(label(s_wifi_scr, F(28), C_TEXT, "Wi-Fi"), EDGE + 88, 26);
	s_wifi_note = label(s_wifi_scr, F(20), C_DIM, ""); lv_obj_set_pos(s_wifi_note, EDGE + 88, 62); lv_obj_set_width(s_wifi_note, 900); lv_label_set_long_mode(s_wifi_note, LV_LABEL_LONG_DOT);
	s_wifi_warn = label(s_wifi_scr, F(20), C_WARN, RADIO_TEXT); lv_obj_set_pos(s_wifi_warn, EDGE + 88, 94); hide(s_wifi_warn, true);
	s_wifi_sw = lv_switch_create(s_wifi_scr); lv_obj_set_size(s_wifi_sw, 72, 38); lv_obj_set_pos(s_wifi_sw, UI_W - EDGE - 94, 37); goal(s_wifi_sw, 19); lv_obj_add_event_cb(s_wifi_sw, on_wifi_sw, LV_EVENT_VALUE_CHANGED, NULL);
	s_wifi_list = box(s_wifi_scr, EDGE - 8, 104, UI_W - 2 * EDGE + 16, UI_H - 112); lv_obj_add_flag(s_wifi_list, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(s_wifi_list, LV_DIR_VER);
	lv_obj_set_flex_flow(s_wifi_list, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_all(s_wifi_list, 8, 0); lv_obj_set_style_pad_row(s_wifi_list, 10, 0);
}
static void build_bt(void)
{
	s_bt_scr = screen(); button(s_bt_scr, EDGE, 24, 64, 64, C_FIELD, LV_SYMBOL_LEFT, A_BACK); lv_obj_set_pos(label(s_bt_scr, F(28), C_TEXT, "Bluetooth"), EDGE + 88, 26);
	s_bt_note = label(s_bt_scr, F(20), C_DIM, ""); lv_obj_set_pos(s_bt_note, EDGE + 88, 62); lv_obj_set_width(s_bt_note, 1040); lv_label_set_long_mode(s_bt_note, LV_LABEL_LONG_DOT);
	s_bt_list = box(s_bt_scr, EDGE - 8, 104, UI_W - 2 * EDGE + 16, UI_H - 112); lv_obj_add_flag(s_bt_list, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(s_bt_list, LV_DIR_VER);
	lv_obj_set_flex_flow(s_bt_list, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_all(s_bt_list, 8, 0); lv_obj_set_style_pad_row(s_bt_list, 10, 0);
	s_bt_wait = label(s_bt_scr, F(24), C_DIM, "Hold the pairing button of the controller, keyboard or mouse\nuntil its light blinks quickly. It then appears here."); lv_obj_set_style_text_align(s_bt_wait, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(s_bt_wait, LV_ALIGN_CENTER, 0, 40);
	s_bt_key = label(s_bt_scr, F(48), C_ACCENT, ""); lv_obj_align(s_bt_key, LV_ALIGN_BOTTOM_MID, 0, -40);
}
static void build_store(void)
{
	s_st_scr = screen(); button(s_st_scr, EDGE, 24, 64, 64, C_FIELD, LV_SYMBOL_LEFT, A_BACK); lv_obj_set_pos(label(s_st_scr, F(28), C_TEXT, "Store"), EDGE + 88, 26);
	s_st_note = label(s_st_scr, F(20), C_DIM, ""); lv_obj_set_pos(s_st_note, EDGE + 88, 62); lv_obj_set_width(s_st_note, 1080); lv_label_set_long_mode(s_st_note, LV_LABEL_LONG_DOT);
	s_st_tabs = box(s_st_scr, EDGE, 104, UI_W - 2 * EDGE, 44); lv_obj_add_flag(s_st_tabs, LV_OBJ_FLAG_OVERFLOW_VISIBLE); lv_obj_set_flex_flow(s_st_tabs, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(s_st_tabs, 8, 0);
	s_st_list = box(s_st_scr, EDGE - 8, 154, UI_W - 2 * EDGE + 16, UI_H - 162); lv_obj_add_flag(s_st_list, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(s_st_list, LV_DIR_VER);
	lv_obj_set_flex_flow(s_st_list, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_all(s_st_list, 8, 0); lv_obj_set_style_pad_row(s_st_list, 8, 0);
}
static void build_map(void)
{
	lv_obj_t *o; s_map_scr = screen();
	s_map_title = label(s_map_scr, F(24), C_DIM, ""); lv_obj_align(s_map_title, LV_ALIGN_TOP_MID, 0, 26);
	o = s_map_pic = box(s_map_scr, 240, 70, 800, 440);
	static const int16_t body[][5] = { { 60, 60, 280, 122, 50 }, { 54, 84, 82, 128, 41 }, { 264, 84, 82, 128, 41 } };
	for (int i = 0; i < 3; i++) fill(box(o, 2 * body[i][0], 2 * body[i][1], 2 * body[i][2], 2 * body[i][3]), C(0x24344F), 2 * body[i][4], 0);
	for (int i = 0; i < STEPS; i++) {
		lv_obj_t *k = s_map_key[i] = box(o, 0, 0, 10, 10); fill(k, C_FIELD, i < 4 ? 8 : LV_RADIUS_CIRCLE, 2);
		lv_obj_t *l = lv_label_create(k); lv_obj_set_style_text_font(l, F(16), 0); lv_label_set_text(l, k_step[i].text); lv_obj_center(l);
	}
	s_map_text = label(s_map_scr, F(48), C_TEXT, ""); s_map_note = label(s_map_scr, F(20), C_DIM, "");
	s_map_bar = lv_bar_create(s_map_scr); lv_obj_set_size(s_map_bar, 520, 8); lv_bar_set_range(s_map_bar, 0, STEPS); lv_obj_set_style_bg_color(s_map_bar, C_FIELD, 0); lv_obj_set_style_bg_color(s_map_bar, C_ACCENT, LV_PART_INDICATOR);
	lv_obj_align(label(s_map_scr, F(20), C_DIM, "To stop, hold any button for 2 seconds"), LV_ALIGN_BOTTOM_MID, 0, -32);
	button(s_map_scr, UI_W - EDGE - 140, 24, 140, 50, C_FIELD, "Cancel", A_MAP_STOP);
}
static void build_typing(void)
{
	s_auto_scr = screen(); s_auto_text = label(s_auto_scr, F(48), C_TEXT, ""); lv_obj_align(s_auto_text, LV_ALIGN_CENTER, 0, -50);
	s_auto_bar = lv_bar_create(s_auto_scr); lv_obj_set_size(s_auto_bar, 520, 8); lv_obj_align(s_auto_bar, LV_ALIGN_CENTER, 0, 20); lv_obj_set_style_bg_color(s_auto_bar, C_FIELD, 0); lv_obj_set_style_bg_color(s_auto_bar, C_ACCENT, LV_PART_INDICATOR);
	lv_obj_align(label(s_auto_scr, F(20), C_DIM, "Press any button to stay in the launcher"), LV_ALIGN_CENTER, 0, 64);
	s_find = screen(); button(s_find, EDGE, 20, 60, 56, C_FIELD, LV_SYMBOL_LEFT, A_BACK);
	s_find_text = field(s_find, 20, "Search apps", 31, &s_find_kb, 260); s_find_note = label(s_find, F(20), C_DIM, ""); lv_obj_set_pos(s_find_note, 920, 36);
	s_find_grid = grid(s_find, 86, 340); lv_obj_add_event_cb(s_find_text, on_text, LV_EVENT_VALUE_CHANGED, NULL);
	s_name = screen(); s_name_title = label(s_name, F(28), C_TEXT, ""); lv_obj_set_pos(s_name_title, EDGE + 80, 60);
	s_name_text = field(s_name, 120, "", MAX_NAME, &s_name_kb, 380); lv_obj_t *b = button(s_name, EDGE, 120, 60, 56, C_FIELD, LV_SYMBOL_LEFT, A_BACK); lv_obj_remove_flag(b, GOAL);
}
static void build_menu(void)
{
	s_menu_scr = lv_obj_create(NULL); lv_obj_remove_style_all(s_menu_scr); lv_obj_remove_flag(s_menu_scr, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_bg_color(s_menu_scr, C(0), 0); lv_obj_set_style_bg_opa(s_menu_scr, LV_OPA_50, 0);
	lv_obj_t *b = s_menu_box = box(s_menu_scr, (UI_W - 560) / 2, 150, 560, 420); fill(b, C_PANEL, 20, 2);
	s_menu_title = label(b, F(28), C_TEXT, ""); lv_obj_set_pos(s_menu_title, 30, 26); lv_obj_set_width(s_menu_title, 500); lv_label_set_long_mode(s_menu_title, LV_LABEL_LONG_DOT);
	s_menu_part[0] = button(b, 30, 82, 500, 58, C_BLUE, LV_SYMBOL_PLAY "  Resume", A_RESUME); s_menu_part[1] = button(b, 30, 152, 500, 58, C_FIELD, LV_SYMBOL_LIST "  Game menu", A_GAME_MENU);
	lv_obj_t *r = s_menu_part[2] = box(b, 30, 152, 500, 58); fill(r, C_FIELD, 12, 0); lv_obj_align(label(r, F(24), C_ACCENT, LV_SYMBOL_VOLUME_MAX), LV_ALIGN_LEFT_MID, 20, 0);
	s_menu_vol = slider(r, 80, 22, 310); lv_obj_add_event_cb(s_menu_vol, on_volume, LV_EVENT_VALUE_CHANGED, NULL); s_menu_vol_val = label(r, F(20), C_TEXT, ""); lv_obj_align(s_menu_vol_val, LV_ALIGN_RIGHT_MID, -18, 0);
	s_menu_part[3] = button(b, 30, 222, 500, 58, C_FIELD, LV_SYMBOL_IMAGE "  Screenshot", A_SHOT); s_menu_part[4] = button(b, 30, 292, 500, 58, C_RED, LV_SYMBOL_HOME "  Quit to home", A_QUIT);
	s_menu_part[5] = s_menu_note = label(b, F(16), C_DIM, ""); lv_obj_set_pos(s_menu_note, 30, 372); lv_obj_set_width(s_menu_note, 500); lv_label_set_long_mode(s_menu_note, LV_LABEL_LONG_WRAP);
}

static void build_ask(void)
{
	lv_obj_t *b; static const char *const tab[] = { "All", "Favorites", "Recent" };
	s_clear = lv_obj_create(NULL); lv_obj_remove_style_all(s_clear); lv_obj_remove_flag(s_clear, LV_OBJ_FLAG_SCROLLABLE);
	s_load = screen(); lv_obj_center(label(s_load, F(28), C_DIM, "Loading..."));
	s_volscr = lv_obj_create(NULL); lv_obj_remove_style_all(s_volscr); lv_obj_remove_flag(s_volscr, LV_OBJ_FLAG_SCROLLABLE);
	b = box(s_volscr, (UI_W - 560) / 2, 540, 560, 96); fill(b, C_PANEL, 20, 2); lv_obj_align(label(b, F(28), C_ACCENT, LV_SYMBOL_VOLUME_MAX), LV_ALIGN_LEFT_MID, 24, 0);
	s_ask_vol = slider(b, 84, 38, 350); lv_obj_add_event_cb(s_ask_vol, on_volume, LV_EVENT_VALUE_CHANGED, NULL); s_ask_vol_val = label(b, F(24), C_TEXT, ""); lv_obj_align(s_ask_vol_val, LV_ALIGN_RIGHT_MID, -20, 0);
	s_pk = screen(); s_pk_title = label(s_pk, F(28), C_TEXT, ""); lv_obj_set_pos(s_pk_title, EDGE, 24); lv_label_set_long_mode(s_pk_title, LV_LABEL_LONG_DOT); lv_obj_set_size(s_pk_title, 640, 36);
	for (int i = 0; i < 3; i++) { s_pk_tab[i] = b = button(s_pk, 784 + i * 152, 18, 144, 46, C_FIELD, tab[i], A_TAB + i); lv_obj_remove_flag(b, GOAL); }
	lv_obj_set_pos(label(s_pk, F(16), C_DIM, "L1"), 754, 32); lv_obj_set_pos(label(s_pk, F(16), C_DIM, "R1"), 1238, 32);
	s_pk_text = field(s_pk, 80, "Search", 31, &s_pk_kb, 268); lv_obj_set_x(s_pk_text, EDGE); lv_obj_add_event_cb(s_pk_text, on_pick_text, LV_EVENT_VALUE_CHANGED, NULL); lv_obj_add_state(s_pk_text, LV_STATE_FOCUSED);
	s_pk_note = label(s_pk, F(20), C_DIM, ""); lv_obj_set_pos(s_pk_note, 840, 96);
	s_pk_none = label(s_pk, F(24), C_DIM, ""); lv_obj_set_pos(s_pk_none, EDGE + 40, 120); lv_obj_set_width(s_pk_none, 1100);
	for (int i = 0; i < ROWS; i++) {
		b = s_pk_row[i] = box(s_pk, EDGE - 12, 0, UI_W - 2 * EDGE + 24, ROW - 2); fill(b, C_FOCUS, 10, 0); lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(b, on_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		lv_obj_set_pos(s_pk_fav[i] = label(b, F(28), C(0xFAD23C), "*"), 12, 8); lv_obj_set_pos(s_pk_save[i] = label(b, F(20), C_GREEN, LV_SYMBOL_SAVE), 32, 10);
		s_pk_name[i] = label(b, F(24), C_TEXT, ""); lv_obj_set_pos(s_pk_name[i], 64, 7); lv_label_set_long_mode(s_pk_name[i], LV_LABEL_LONG_DOT); lv_obj_set_size(s_pk_name[i], UI_W - 2 * EDGE - 60, 30);
	}
	s_cv = lv_image_create(s_pk); lv_obj_add_flag(s_cv, LV_OBJ_FLAG_HIDDEN);
	s_pk_foot = box(s_pk, 0, 664, UI_W, 52); s_pk_pos = label(s_pk_foot, F(20), C_DIM, ""); lv_obj_set_pos(s_pk_pos, EDGE, 16);
	static const struct { const char *t; int a, w; } f[] = { { "A  Open", A_PK_OK, 120 }, { "START  Run", A_PK_RUN, 150 }, { "X  Favorite", A_PK_FAV, 150 }, { "Y  Search", A_PK_FIND, 140 }, { "B  Back", A_PK_BACK, 120 } };
	for (int i = 0, x = UI_W - EDGE - 712; i < 5; x += f[i].w + 8, i++) { b = button(s_pk_foot, x, 6, f[i].w, 40, C_FIELD, f[i].t, f[i].a); lv_obj_remove_flag(b, GOAL); }
	lv_obj_move_foreground(s_pk_kb);
}

int ui_init(const ui_paths_t *p)
{
	s_path = *p; s_start = now_us(); lv_init(); lv_tick_set_cb(tick_ms);
	for (int k = 1; k >= 0; k--) {
		s_px[k] = calloc(UI_W * UI_H, 4); s_disp[k] = lv_display_create(UI_W, UI_H);
		if (!s_px[k] || !s_disp[k]) return -1;
		lv_display_set_default(s_disp[k]);
		lv_display_set_color_format(s_disp[k], k ? LV_COLOR_FORMAT_ARGB8888 : LV_COLOR_FORMAT_XRGB8888);
		lv_display_set_buffers(s_disp[k], s_px[k], NULL, UI_W * UI_H * 4, LV_DISPLAY_RENDER_MODE_DIRECT); lv_display_set_flush_cb(s_disp[k], flush);
		lv_display_delete_refr_timer(s_disp[k]);       /* we say when: display_ui_ready() */
		s_refr[k] = lv_timer_create(lv_display_refr_timer, 1000000, s_disp[k]); lv_timer_pause(s_refr[k]);
		lv_display_add_event_cb(s_disp[k], on_dirty, LV_EVENT_INVALIDATE_AREA, (void *)(intptr_t)k);
		lv_theme_default_init(s_disp[k], C_BLUE, C_ACCENT, true, F(20));
		if (k) { build_menu(); build_ask(); build_meter(); s_under = s_clear; lv_screen_load(s_menu_scr); }
		s_cursor[k] = label(lv_display_get_layer_sys(s_disp[k]), F(28), C_TEXT, LV_SYMBOL_GPS); lv_obj_add_flag(s_cursor[k], LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_cursor[k], LV_OBJ_FLAG_CLICKABLE);
	}
	s_mouse = lv_indev_create(); lv_indev_set_type(s_mouse, LV_INDEV_TYPE_POINTER); lv_indev_set_mode(s_mouse, LV_INDEV_MODE_EVENT); lv_indev_set_read_cb(s_mouse, mouse_read); lv_indev_set_display(s_mouse, s_disp[0]);
	build_home(); build_settings(); build_wifi(); build_bt(); build_store(); build_map(); build_typing(); s_su = screen();
	conf_load(); grid_fill(NULL); lv_screen_load(s_home); grid_fill(NULL); scan();
	return 0;
}
