/* UI: the file picker, menus, messages and volume. lx-core draws them; what is in the list is decided here, because here the
 * card is read with the app's own rights. Rules as on the P4: Favorites and Recent in <card>/launcher, shared by all apps. */
#include "run.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#pragma GCC diagnostic ignored "-Wformat-truncation"     /* a path too long for the interface is cut, not overflowed */

enum { PATH = 256, MAX_RECENT = 50 };
enum { TAB_ALL, TAB_FAV, TAB_RECENT, TABS };

/* -- one question and its answer -- */
static pthread_mutex_t s_one = PTHREAD_MUTEX_INITIALIZER, s_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static bool s_got; static int s_what, s_index;

void ui_answer(const lx_msg_t *m)
{
	pthread_mutex_lock(&s_mx);
	if (m) { s_got = true; s_what = m->answer.what; s_index = m->answer.index; }
	pthread_cond_broadcast(&s_cv); pthread_mutex_unlock(&s_mx);
}
static int ask_fd(const lx_ask_t *q, const lx_ask_item_t *it)     /* the question, in memory the launcher can read */
{
	size_t a = sizeof *q, b = q->n * sizeof *it; int fd = memfd_create("ask", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (fd >= 0 && (write(fd, q, a) != (ssize_t)a || (b && write(fd, it, b) != (ssize_t)b))) { close(fd); fd = -1; }
	return fd;
}
static bool ask(int fd)                                /* false: the app is to end, or it did not work */
{
	lx_msg_t m = { .type = LX_ASK };
	pthread_mutex_lock(&s_mx); s_got = false; pthread_mutex_unlock(&s_mx);
	if (fd < 0 || atomic_load(&g_exit) || core_send(&m, fd)) return false;
	pthread_mutex_lock(&s_mx);
	while (!s_got && !atomic_load(&g_exit)) pthread_cond_wait(&s_cv, &s_mx);
	bool ok = s_got && !atomic_load(&g_exit);
	pthread_mutex_unlock(&s_mx);
	return ok;
}
static bool ask_once(const lx_ask_t *q, const lx_ask_item_t *it) { int fd = ask_fd(q, it); bool ok = ask(fd); if (fd >= 0) close(fd); return ok; }
static void ask_done(bool loading) { lx_msg_t m = { .type = LX_ASK_DONE, .done = { loading } }; core_send(&m, -1); g_if_inpt.flush(); }

static int menu_(const char *title, const char *const *items, int n, int initial)
{
	static lx_ask_t q; lx_ask_item_t it[7];
	q = (lx_ask_t){ .kind = LX_ASK_MENU, .n = n, .sel = initial };
	snprintf(q.title, sizeof q.title, "%s", title ? title : ""); memset(it, 0, sizeof it);
	for (int i = 0; i < n; i++) snprintf(it[i].name, sizeof it[i].name, "%s", items[i] ? items[i] : "");
	return ask_once(&q, it) && s_index >= 0 && s_index < n ? s_index : -1;
}
static void message_(const char *title, const char *text)
{
	static lx_ask_t q; q = (lx_ask_t){ .kind = LX_ASK_MESSAGE };
	snprintf(q.title, sizeof q.title, "%s", title ? title : ""); snprintf(q.text, sizeof q.text, "%s", text ? text : "");
	ask_once(&q, NULL);
}

/* -- small text files: a list of paths, or of names -- */
typedef struct { char *buf, **line; int n; } lines_t;
static void lines_free(lines_t *l) { free(l->buf); free(l->line); *l = (lines_t){0}; }
static void lines_load(lines_t *l, const char *path)
{
	struct stat st; int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK), cap = 1; ssize_t n = 0;
	lines_free(l);
	if (fd < 0) return;
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size && st.st_size <= 1 << 20 && (l->buf = malloc(st.st_size + 1))) n = read(fd, l->buf, st.st_size);
	close(fd);
	if (n <= 0) { lines_free(l); return; }
	l->buf[n] = 0;
	for (ssize_t i = 0; i < n; i++) cap += l->buf[i] == '\n';
	if (!(l->line = malloc(cap * sizeof *l->line))) { lines_free(l); return; }
	for (char *p = l->buf, *e; *p; p = e + 1) {
		if ((e = strchr(p, '\n'))) *e = 0;
		size_t k = strlen(p); while (k && (p[k - 1] == '\r' || p[k - 1] == ' ')) p[--k] = 0;
		if (k) l->line[l->n++] = p;
		if (!e) break;
	}
}
static int lines_find(const lines_t *l, const char *s) { for (int i = 0; i < l->n; i++) if (!strcmp(l->line[i], s)) return i; return -1; }
static const char *list_path(const char *file, char p[PATH]) { snprintf(p, PATH, "%s/launcher/%s", g_cfg.sd, file); return p; }
/* first, then every line of l but drop; a new file takes the old one's place, so a power cut costs at most the change */
static void lines_write(const lines_t *l, const char *file, const char *first, const char *drop, int max)
{
	char p[PATH], t[PATH + 8]; int n = 0; snprintf(p, sizeof p, "%s/launcher", g_cfg.sd); mkdir(p, 0777);
	list_path(file, p); snprintf(t, sizeof t, "%s.new", p);
	FILE *f = fopen(t, "we"); if (!f) { fprintf(stderr, "lx-run: %s: %s\n", t, strerror(errno)); return; }
	if (first) { fprintf(f, "%s\n", first); n++; }
	for (int i = 0; i < l->n && n < max; i++) if (!drop || strcmp(l->line[i], drop)) { fprintf(f, "%s\n", l->line[i]); n++; }
	bool bad = fflush(f) || fsync(fileno(f)); bad |= fclose(f) != 0;
	if (bad || rename(t, p)) { fprintf(stderr, "lx-run: %s: %s\n", p, strerror(errno)); unlink(t); }
}

/* -- the picker -- */
typedef struct { char *name, *shown; uint8_t dir, hide; } ent_t;       /* name: in TAB_ALL the file's, else the whole path */
static struct {
	const papp_pick_cfg_t *cfg; bool files, zips; char root[PATH], dir[PATH]; int tab;
	ent_t *e; int n, cap; lines_t favs, recents, names, saves;
} S;
static char s_last_root[PATH], s_last[PATH];           /* the file manager opens on the file picked last */

static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static const char *dot(const char *n) { n = base(n); const char *d = strrchr(n, '.'); return d && d != n ? d : NULL; }
static int cmp_line(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static bool under_root(const char *p) { size_t k = strlen(S.root); return !strncmp(p, S.root, k) && p[k] == '/'; }

/* <root>/gamenames.txt: "mslug=Metal Slug" */
static void names_load(void)
{
	char p[PATH + 16]; int n = 0; snprintf(p, sizeof p, "%s/gamenames.txt", S.root); lines_load(&S.names, p);
	for (int i = 0; i < S.names.n; i++) { char *q = strchr(S.names.line[i], '='); if (q && q != S.names.line[i] && q[1]) { *q = 0; S.names.line[n++] = S.names.line[i]; } }
	if ((S.names.n = n)) qsort(S.names.line, n, sizeof(char *), cmp_line);
}
/* "Super_Mario Bros (U).nes" -> "Super Mario Bros (U)" */
static void pretty(const char *name, bool dir, char out[PATH])
{
	snprintf(out, PATH, "%s", base(name));
	if (S.files) return;
	char *d = dir ? NULL : (char *)dot(out);
	if (d) *d = 0;
	if (!dir && S.names.n) { char *k = out, **hit = bsearch(&k, S.names.line, S.names.n, sizeof(char *), cmp_line); if (hit) { snprintf(out, PATH, "%s", *hit + strlen(*hit) + 1); return; } }
	for (char *p = out; *p; p++) if (*p == '_') *p = ' ';
}
static bool is_zip(const char *n) { const char *d = dot(n); return d && !strcasecmp(d, ".zip"); }
static bool ext_ok(const char *name)
{
	const char *d = dot(name), *x = S.cfg->extensions; name = base(name);
	if (S.cfg->flags & PAPP_PICK_EXCLUDE_F && S.cfg->exclude && *S.cfg->exclude && ext_in(S.cfg->exclude, name)) return false;
	return !x || !*x || (d && ((S.zips && is_zip(name)) || ext_in(x, d)));
}
static void full(const ent_t *e, char out[PATH]) { if (S.tab == TAB_ALL) snprintf(out, PATH, "%s/%s", S.dir, e->name); else snprintf(out, PATH, "%s", e->name); }

/* The name the app opens: of a zip, its own with the extension of the game inside */
static bool rom_name(const char *rom, char out[PATH])
{
	char x[16];
	snprintf(out, PATH, "%s", rom);
	if (!S.zips || !is_zip(rom)) return true;
	if (!zip_ext(rom, S.cfg->extensions, x)) return false;
	snprintf(out + strlen(out) - 4, PATH - (strlen(out) - 4), "%s", x);
	return true;
}
static void save_name(const char *rom, char out[PATH])
{
	char n[PATH]; snprintf(n, sizeof n, "%s", base(rom)); char *d = (char *)dot(n);
	if (d && S.cfg->flags & PAPP_PICK_SAVE_NOEXT_F) *d = 0;
	snprintf(out, PATH, "%s%s", n, S.cfg->save_ext ? S.cfg->save_ext : ".sav");
}
static void save_path(const char *rom, char out[PATH])
{
	char n[PATH]; *out = 0;
	if (S.cfg->save_dir && *S.cfg->save_dir) { save_name(rom, n); snprintf(out, PATH, "%s/%s", S.cfg->save_dir, n); }
}
/* The save folder is read once: asking the card about each of thousands of games would take seconds */
static void saves_load(void)
{
	int cap = 0; const char *x = S.cfg->save_ext ? S.cfg->save_ext : ".sav"; size_t k = strlen(x); struct dirent *e;
	for (int i = 0; i < S.saves.n; i++) free(S.saves.line[i]);
	lines_free(&S.saves);
	DIR *d = S.cfg->save_dir && *S.cfg->save_dir ? opendir(S.cfg->save_dir) : NULL;
	while (d && (e = readdir(d))) {
		size_t n = strlen(e->d_name); if (n <= k || strcasecmp(e->d_name + n - k, x)) continue;
		if (S.saves.n == cap) { char **l = realloc(S.saves.line, (cap += 256) * sizeof *l); if (!l) break; S.saves.line = l; }
		if (!(S.saves.line[S.saves.n] = strdup(e->d_name))) break;
		S.saves.n++;
	}
	if (d) closedir(d);
	if (S.saves.n) qsort(S.saves.line, S.saves.n, sizeof(char *), cmp_line);
}
static bool saved_as(const char *rom)
{
	char n[PATH], *k = n, p[2 * PATH]; struct stat st; save_name(rom, n);
	char **hit = S.saves.n ? bsearch(&k, S.saves.line, S.saves.n, sizeof(char *), cmp_line) : NULL;
	if (!hit) return false;
	snprintf(p, sizeof p, "%s/%s", S.cfg->save_dir, *hit);
	return !stat(p, &st) && st.st_size > 0;
}
static bool has_save(const char *rom)
{
	char n[PATH];
	if (!S.saves.n) return false;
	if (!S.zips || !is_zip(rom) || S.cfg->flags & PAPP_PICK_SAVE_NOEXT_F) return saved_as(rom);
	for (const char *x = S.cfg->extensions; *x;) {      /* without opening the zip: each name it might have */
		int k = strcspn(x, ","); snprintf(n, sizeof n, "%s", base(rom)); size_t s = strlen(n) - 4;
		snprintf(n + s, sizeof n - s, "%.*s", k, x);
		if (saved_as(n)) return true;
		x += k; if (*x) x++;
	}
	return false;
}

static void add(const char *name, bool dir)
{
	char t[PATH]; pretty(name, dir, t);
	if (S.n == LX_ASK_MAX) return;
	if (S.n == S.cap) { ent_t *e = realloc(S.e, (S.cap + 256) * sizeof *e); if (!e) return; S.e = e; S.cap += 256; }
	ent_t e = { strdup(name), strdup(t), dir, 0 };
	if (e.name && e.shown) S.e[S.n++] = e; else { free(e.name); free(e.shown); }
}
static int cmp_ent(const void *a, const void *b)
{
	const ent_t *x = a, *y = b; int r;
	if (x->dir != y->dir) return y->dir - x->dir;
	return (r = strcasecmp(x->shown, y->shown)) ? r : strcmp(x->name, y->name);
}
/* One game, one line: the tracks a .cue names and the discs of an .m3u are left out */
static void hide_named(const char *n, size_t len)
{
	for (size_t i = len; i > 0; i--) if (n[i - 1] == '/' || n[i - 1] == '\\') { len -= i; n += i; break; }
	for (int i = 0; len && i < S.n; i++) if (!S.e[i].dir && strlen(S.e[i].name) == len && !strncasecmp(S.e[i].name, n, len)) S.e[i].hide = 1;
}
static void hide_parts(void)
{
	char l[2 * PATH]; int k = 0;
	for (int i = 0; i < S.n; i++) {
		const char *n = S.e[i].name, *d = dot(n); bool cue = d && !strcasecmp(d, ".cue");
		if (S.e[i].dir || !d || (!cue && strcasecmp(d, ".m3u"))) continue;
		for (int j = 0; cue && j < 2; j++) hide_named(l, snprintf(l, sizeof l, "%.*s%s", (int)(d - n), n, j ? ".img" : ".bin"));
		snprintf(l, sizeof l, "%s/%s", S.dir, n);
		FILE *f = fopen(l, "re");
		for (int c = 0; f && c < 200 && fgets(l, sizeof l, f); c++) {
			char *p = l, *e; if (!strncmp(p, "\xef\xbb\xbf", 3)) p += 3;
			p += strspn(p, " \t");
			if (cue) {
				if (strncasecmp(p, "FILE", 4) || (p[4] != ' ' && p[4] != '\t')) continue;
				p += 5; p += strspn(p, " \t");
				if (*p == '"') { p++; e = strchr(p, '"'); } else e = strpbrk(p, " \t\r\n");
			} else { if (*p == '#') continue; e = p + strcspn(p, "\r\n"); while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--; }
			if (e) hide_named(p, e - p);
		}
		if (f) fclose(f);
	}
	for (int i = 0; i < S.n; i++) if (S.e[i].hide) { free(S.e[i].name); free(S.e[i].shown); } else S.e[k++] = S.e[i];
	S.n = k;
}
static void clear(void) { for (int i = 0; i < S.n; i++) { free(S.e[i].name); free(S.e[i].shown); } S.n = 0; }
static void load_tab(void)
{
	struct dirent *e; struct stat st; clear();
	if (S.tab == TAB_ALL) {
		DIR *d = opendir(S.dir);
		while (d && (e = readdir(d))) {
			if (*e->d_name == '.') continue;
			bool dir = e->d_type == DT_DIR || ((e->d_type == DT_LNK || e->d_type == DT_UNKNOWN) && !fstatat(dirfd(d), e->d_name, &st, 0) && S_ISDIR(st.st_mode));
			if (dir ? !(S.cfg->flags & PAPP_PICK_NO_DIRS_F) : ext_ok(e->d_name)) add(e->d_name, dir);
		}
		if (d) closedir(d);
		if (!S.files) hide_parts();
	} else {
		const lines_t *l = S.tab == TAB_FAV ? &S.favs : &S.recents;
		for (int i = 0; i < l->n; i++) if (under_root(l->line[i]) && ext_ok(l->line[i])) add(l->line[i], false);
	}
	if (S.tab != TAB_RECENT && S.n) qsort(S.e, S.n, sizeof *S.e, cmp_ent);
}
static int index_of(const char *name) { for (int i = 0; i < S.n; i++) if (!strcmp(base(S.e[i].name), base(name))) return i; return 0; }
static void toggle_fav(const char *rom)
{
	char p[PATH]; bool is = lines_find(&S.favs, rom) >= 0;
	lines_write(&S.favs, "favorites.txt", is ? NULL : rom, is ? rom : NULL, 1 << 30); lines_load(&S.favs, list_path("favorites.txt", p));
	if (S.tab == TAB_FAV) load_tab();
}

/* The menu of one game: PAPP_PICK_*, or 0 = back to the list */
static int rom_menu(int i)
{
	char rom[PATH], sv[PATH], name[PATH], title[PATH]; full(&S.e[i], rom); snprintf(title, sizeof title, "%s", S.e[i].shown);
	if (S.files) return PAPP_PICK_RUN;                 /* the file manager has a menu of its own */
	for (;;) {
		bool saved = has_save(rom), fav = lines_find(&S.favs, rom) >= 0; const char *it[5]; int n = 0;
		if (saved) { it[n++] = "Resume"; it[n++] = "Restart"; it[n++] = "Delete save"; } else it[n++] = "Run";
		it[n++] = fav ? "Remove from favorites" : "Add to favorites"; it[n++] = "Back";
		int r = menu_(title, it, n, 0);
		if (r < 0 || r == n - 1) return 0;
		if (r == n - 2) { toggle_fav(rom); continue; }
		if (r < 2) return saved ? r ? PAPP_PICK_RESTART : PAPP_PICK_RESUME : PAPP_PICK_RUN;
		static const char *const yes_no[] = { "No", "Yes" };
		if (menu_("Delete the save?", yes_no, 2, 0) == 1) { if (!rom_name(rom, name)) return 0; save_path(name, sv); if (unlink(sv)) fprintf(stderr, "lx-run: %s: %s\n", sv, strerror(errno)); saves_load(); }
	}
}
/* The covers of <card>/roms/nes and all below it are in <card>/covers/nes, by the names of the games' files */
static void covers(char out[40])
{
	char p[2 * PATH]; struct stat st; size_t k = strlen(g_cfg.sd); const char *r = S.root + k + 6; *out = 0;
	if (S.files || strncmp(S.root, g_cfg.sd, k) || strncmp(S.root + k, "/roms/", 6)) return;
	int n = (int)strcspn(r, "/"); if (n < 1 || n > 39 || *r == '.') return;
	snprintf(p, sizeof p, "%s/covers/%.*s", g_cfg.sd, n, r); if (!stat(p, &st) && S_ISDIR(st.st_mode)) snprintf(out, 40, "%.*s", n, r);
}
static int list_fd(int sel, bool keep)
{
	static lx_ask_t q; char p[PATH]; q = (lx_ask_t){ .kind = LX_ASK_LIST, .n = S.n, .flags = keep ? LX_ASK_KEEP : 0, .tab = S.tab, .sel = sel };
	const char *t = S.cfg->title ? S.cfg->title : "Browse", *none = S.tab == TAB_FAV ? "No favorites yet: X adds one." : S.tab == TAB_RECENT ? "Nothing played yet." : "No files here.";
	snprintf(q.title, sizeof q.title, "%s%s", t, S.tab == TAB_ALL ? S.dir + strlen(S.root) : "");
	if (S.tab == TAB_ALL && !strcmp(S.dir, S.root)) snprintf(q.text, sizeof q.text, "%s\nPut them on the card in %s", none, S.root); else snprintf(q.text, sizeof q.text, "%s", none);
	covers(q.covers); lx_ask_item_t *it = calloc(S.n + 1, sizeof *it); if (!it) return -1;
	for (int i = 0; i < S.n; i++) {
		snprintf(it[i].name, sizeof it[i].name, "%s", S.e[i].shown); full(&S.e[i], p);
		if (*q.covers && !S.e[i].dir) {
			const char *n = base(p), *d = dot(p); size_t k = d ? (size_t)(d - n) : strlen(n);
			if (k < sizeof it[i].cover) memcpy(it[i].cover, n, k);
		}
		it[i].flags = S.e[i].dir ? LX_IT_DIR : (lines_find(&S.favs, p) >= 0 ? LX_IT_FAV : 0) | (has_save(p) ? LX_IT_SAVE : 0);
	}
	int fd = ask_fd(&q, it); free(it);
	return fd;
}
static int pick(const papp_pick_cfg_t *cfg, papp_pick_result_t *out)
{
	char p[PATH], rom[PATH] = "", name[PATH] = "", last[PATH] = ""; struct stat st; int sel = 0, result = 0; bool keep = false;
	const char *x = cfg->extensions;
	S.cfg = cfg; S.tab = TAB_ALL; S.files = cfg->flags & PAPP_PICK_FILES_F; S.zips = !S.files && x && *x && !ext_in(x, ".zip");
	snprintf(S.root, sizeof S.root, "%s", cfg->root); size_t k = strlen(S.root); while (k > 1 && S.root[k - 1] == '/') S.root[--k] = 0;
	lines_load(&S.favs, list_path("favorites.txt", p)); lines_load(&S.recents, list_path("recent.txt", p)); saves_load(); lines_free(&S.names);
	if (S.files) { if (!strcmp(s_last_root, S.root)) strcpy(last, s_last); }
	else { names_load(); for (int i = 0; i < S.recents.n && !*last; i++) if (under_root(S.recents.line[i]) && ext_ok(S.recents.line[i])) snprintf(last, sizeof last, "%s", S.recents.line[i]); }
	strcpy(S.dir, S.root);                             /* start where the user was last */
	if (*last) { snprintf(S.dir, sizeof S.dir, "%s", last); *strrchr(S.dir, '/') = 0; if (stat(S.dir, &st)) strcpy(S.dir, S.root); }
	load_tab(); if (*last) sel = index_of(last);
	while (!result) {
		int fd = list_fd(sel, keep); bool ok = ask(fd); if (fd >= 0) close(fd);
		if (!ok) break;
		int i = s_index; bool on = i >= 0 && i < S.n; keep = true; if (on) sel = i;
		if (s_what == LX_LIST_TAB) { S.tab = (unsigned)i < TABS ? i : 0; load_tab(); sel = 0; keep = false; }
		else if (s_what == LX_LIST_BACK) {
			if (S.tab != TAB_ALL || strlen(S.dir) <= strlen(S.root)) break;
			char *s = strrchr(S.dir, '/'), from[PATH]; strcpy(from, s + 1); *s = 0; load_tab(); sel = index_of(from); keep = false;
		}
		else if (!on) continue;
		else if (S.e[i].dir) { if (s_what == LX_LIST_FAV) continue; size_t n = strlen(S.dir); snprintf(S.dir + n, sizeof S.dir - n, "/%s", S.e[i].name); load_tab(); sel = 0; keep = false; }
		else if (s_what == LX_LIST_FAV) { full(&S.e[i], p); toggle_fav(p); }
		else {
			full(&S.e[i], rom);
			result = s_what == LX_LIST_RUN ? has_save(rom) ? PAPP_PICK_RESUME : PAPP_PICK_RUN : rom_menu(i);
			if (result && !rom_name(rom, name)) { result = 0; message_("No game inside", "This zip holds no file this emulator can run."); }
		}
		if (sel >= S.n) sel = S.n ? S.n - 1 : 0;
	}
	if (result && !atomic_load(&g_exit)) {
		snprintf(p, sizeof p, "%s", cfg->save_dir ? cfg->save_dir : "");      /* some emulators end themselves if it is not there */
		for (char *c = p; *c; c++) if (*c == '/' && c != p) { *c = 0; mkdir(p, 0777); *c = '/'; }
		if (*p) mkdir(p, 0777);
		out->action = result; snprintf(out->path, sizeof out->path, "%s", name); save_path(name, p); snprintf(out->save_path, sizeof out->save_path, "%s", p);
		if (S.files) { strcpy(s_last_root, S.root); strcpy(s_last, rom); } else lines_write(&S.recents, "recent.txt", rom, rom, MAX_RECENT);
	}
	clear();
	return out->action;
}

/* -- the interface -- */
static int pick_file(const papp_pick_cfg_t *cfg, papp_pick_result_t *out)
{
	papp_pick_result_t none; if (!out) out = &none;
	memset(out, 0, sizeof *out);
	if (!cfg || !cfg->root || *cfg->root != '/') return PAPP_PICK_CANCEL;
	pthread_mutex_lock(&s_one); int r = pick(cfg, out); ask_done(r && !S.files); pthread_mutex_unlock(&s_one);
	return r;
}
static void message(const char *title, const char *text) { pthread_mutex_lock(&s_one); message_(title, text); ask_done(false); pthread_mutex_unlock(&s_one); }
static int menu(const char *title, const char *const *items, int n, int initial)
{
	if (!items || n <= 0) return -1;
	if (n > 7) n = 7;
	pthread_mutex_lock(&s_one); int r = menu_(title, items, n, initial >= 0 && initial < n ? initial : 0); ask_done(false); pthread_mutex_unlock(&s_one);
	return r;
}
static int volume(void)
{
	static lx_ask_t q; pthread_mutex_lock(&s_one); q = (lx_ask_t){ .kind = LX_ASK_VOLUME };
	static int v = 100; if (ask_once(&q, NULL)) v = s_index;
	ask_done(false); pthread_mutex_unlock(&s_one);
	return v;
}
static int wifi(void) { return PAPP_E_UNSUPPORTED; }         /* until the launcher has Wi-Fi */

static int open_(const char *target, const char *arg, const char *back)
{
	static lx_ask_t q; char apps[PATH]; int r = PAPP_E_EXIT;
	if (!target || !*target || strlen(target) >= sizeof q.title || (arg && strlen(arg) > 255) || (back && strlen(back) > 255)) return PAPP_E_ARG;
	if (*target == '/') {
		const char *d = dot(target); snprintf(apps, sizeof apps, "%s/apps/", g_cfg.sd);
		if (strncmp(target, apps, strlen(apps)) || strstr(target, "..") || !d || strcasecmp(d, ".papp")) return PAPP_E_ARG;
		if (access(target, R_OK)) return PAPP_E_NOT_FOUND;
	} else {
		if (strlen(target) >= sizeof ((papp_manifest_t *)0)->id) return PAPP_E_ARG;
		for (const char *p = target; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("._-", *p)) return PAPP_E_ARG;
	}
	pthread_mutex_lock(&s_one);
	q = (lx_ask_t){ .kind = LX_ASK_OPEN, .flags = back ? LX_ASK_KEEP : 0 };
	strcpy(q.title, target); strcpy(q.text, arg ? arg : ""); strcpy(q.arg, back ? back : "");
	if (ask_once(&q, NULL)) r = s_index;
	pthread_mutex_unlock(&s_one);
	return r;
}
static int open_app(const char *t, const char *a) { return open_(t, a, NULL); }
static int open_app_return(const char *t, const char *a, const char *back) { return open_(t, a, back ? back : ""); }
static int open_store(const char *id)
{
	static lx_ask_t q; int r = PAPP_E_EXIT;
	if (!id || !*id || strlen(id) >= sizeof ((papp_manifest_t *)0)->id) return PAPP_E_ARG;
	for (const char *p = id; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("._-", *p)) return PAPP_E_ARG;
	pthread_mutex_lock(&s_one);
	q = (lx_ask_t){ .kind = LX_ASK_OPEN, .flags = LX_ASK_STORE }; strcpy(q.title, id);
	if (ask_once(&q, NULL)) r = s_index;
	pthread_mutex_unlock(&s_one);
	return r;
}

const papp_if_ui_t g_if_ui = { { PAPP_IF_UI, PAPP_IF_UI_VER, sizeof(papp_if_ui_t) }, pick_file, message, menu, volume, wifi, open_app, open_store, open_app_return };
