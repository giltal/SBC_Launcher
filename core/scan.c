/* lx-scan [--icons folder] <apps folder> ...: writes a scan_app_t for each app and folder to standard output (a file).
 * Apps: <apps>/<dir>/<file>.papp; a directory without one is a folder of apps, one level deep. icon.png beside them.
 * lx-scan --cover <path without .jpg or .png> <width> <height>: a game's cover, made to fit (cover.c).
 * --icons: pictures for those without one: <app id>.png, folder_<name>.png, and store.png for the Store's tile.
 * A program of its own, run without rights: it opens files that anybody may have put on the card. */
#include "scan.h"
#include "appfile.h"
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static scan_app_t s; static int s_count; static const char *s_icons;

static void put(void)
{
	if (s_count >= SCAN_MAX) return;
	s.done = 1; s_count++;
	if (fwrite(&s, sizeof s, 1, stdout) != 1) exit(1);
}

static bool picture(const char *p)
{
	enum { MAX = 4 << 20 };
	FILE *f = fopen(p, "rb"); char *b = f ? malloc(MAX) : NULL; size_t n = b ? fread(b, 1, MAX, f) : 0;
	if (f) fclose(f);
	bool ok = n && n < MAX && icon_read(b, n, s.icon);
	free(b);
	return ok;
}
static bool built_in(const char *pre, const char *name)       /* ours, by a name in small letters: "Emulators" -> folder_emulators.png */
{
	char p[300], *t; if (!s_icons || !*name || *name == '.' || strchr(name, '/')) return false;
	int n = snprintf(p, sizeof p, "%s/%s", s_icons, pre); if (n + strlen(name) + 5 > sizeof p) return false;
	for (t = p + n; *name; name++) *t++ = *name == ' ' ? '_' : *name >= 'A' && *name <= 'Z' ? *name + 32 : *name;
	strcpy(t, ".png");
	return picture(p);
}
static bool icon(const char *dir) { char p[530]; snprintf(p, sizeof p, "%s/icon.png", dir); return picture(p); }

static void text(char *to, size_t n, const char *from, size_t max)
{
	size_t k = 0;
	while (k + 1 < n && k < max && from[k]) { to[k] = (unsigned char)from[k] < 32 ? ' ' : from[k]; k++; }
	while (k && k == n - 1 && (to[k - 1] & 0x80)) k--;        /* cut: no half letter at the end */
	to[k] = 0;
}

static bool app(const char *dir, const char *parent)
{
	DIR *d = opendir(dir); struct dirent *e; char best[256] = "";
	if (!d) return true;
	while ((e = readdir(d))) {                               /* one app per directory: the first by name */
		size_t n = strlen(e->d_name);
		if (*e->d_name != '.' && n > 5 && !strcasecmp(e->d_name + n - 5, ".papp") && (!*best || strcmp(e->d_name, best) < 0)) snprintf(best, sizeof best, "%s", e->d_name);
	}
	closedir(d);
	if (!*best) return false;
	memset(&s, 0, sizeof s);
	if (snprintf(s.path, sizeof s.path, "%s/%s", dir, best) >= (int)sizeof s.path) { fprintf(stderr, "lx-scan: path too long: %s\n", dir); return true; }
	snprintf(s.parent, sizeof s.parent, "%.39s", parent);
	papp_manifest_t m;
	if (app_manifest(s.path, &m)) {
		text(s.name, sizeof s.name, m.name, sizeof m.name); text(s.id, sizeof s.id, m.id, sizeof m.id); text(s.version, sizeof s.version, m.version, sizeof m.version);
		s.hidden = !!(m.flags & PAPP_MF_HIDDEN);
	}
	if (!*s.name) text(s.name, sizeof s.name, best, strlen(best) - 5);
	s.has_icon = icon(dir) || built_in("", s.id);
	put();
	return true;
}

static void folder(const char *base, const char *parent)
{
	DIR *d = opendir(base); struct dirent *e; struct stat st; char dir[512];
	if (!d) return;
	while ((e = readdir(d))) {
		if (*e->d_name == '.') continue;
		if (snprintf(dir, sizeof dir, "%s/%s", base, e->d_name) >= (int)sizeof s.path || lstat(dir, &st) || !S_ISDIR(st.st_mode)) continue;
		if (app(dir, parent) || *parent || strlen(e->d_name) >= sizeof s.parent) continue;
		memset(&s, 0, sizeof s);
		s.folder = 1; strcpy(s.path, dir); text(s.name, sizeof s.name, e->d_name, 255);
		s.has_icon = icon(dir) || built_in("folder_", s.name);
		put();
		folder(dir, e->d_name);
	}
	closedir(d);
}

int main(int argc, char **argv)
{
	if (argc == 5 && !strcmp(argv[1], "--cover")) { alarm(10); return cover(argv[2], atoi(argv[3]), atoi(argv[4])); }
	alarm(60);
	int i = 1; if (argc > 2 && !strcmp(argv[1], "--icons")) { s_icons = argv[2]; i = 3; }
	s.store = 1; s.has_icon = built_in("", "store"); put();
	for (; i < argc; i++) folder(argv[i], "");
	return fflush(stdout) ? 1 : 0;
}
