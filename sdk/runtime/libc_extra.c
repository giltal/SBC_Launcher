/* Functions of the P4's C library that glibc 2.36 has not. Weak: an app's own version wins. */
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#define EXTRA __attribute__((weak, visibility("hidden")))

/* P4 apps say mkdir(path, 0): their cards know no permissions. Here the app could not enter its own folder. */
EXTRA int mkdir(const char *path, mode_t mode) { return mkdirat(AT_FDCWD, path, mode | 0700); }

EXTRA size_t strlcpy(char *d, const char *s, size_t n)
{
	size_t l = strlen(s);
	if (n) { size_t k = l < n ? l : n - 1; memcpy(d, s, k); d[k] = 0; }
	return l;
}
EXTRA size_t strlcat(char *d, const char *s, size_t n)
{
	size_t l = strnlen(d, n);
	return l == n ? n + strlen(s) : l + strlcpy(d + l, s, n - l);
}
EXTRA char *utoa(unsigned v, char *s, int base)
{
	char b[33]; int n = 0, k = 0;
	if (base < 2 || base > 36) { *s = 0; return NULL; }
	do b[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % base]; while (v /= base);
	while (n) s[k++] = b[--n];
	s[k] = 0;
	return s;
}
EXTRA char *itoa(int v, char *s, int base)
{
	if (base != 10 || v >= 0) return utoa((unsigned)v, s, base);
	*s = '-'; utoa(0u - (unsigned)v, s + 1, 10);
	return s;
}
