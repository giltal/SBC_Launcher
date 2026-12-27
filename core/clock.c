/* How fast the processor is at least while an app runs, as the app asks for it in its record (papp_module_t.clock), and
 * the clocks for the speed display. Only the least is raised: the kernel still goes up by itself, and still slows down
 * when it is too hot. The GPU's clock is only read. */
#include "core.h"
#include <fcntl.h>
#include <glob.h>
#include <stdlib.h>

enum { MAX_POLICIES = 8 };
static struct { char dir[120]; long lo, hi; } s_p[MAX_POLICIES]; static int s_n;
static char s_gpu[160]; static int s_app, s_now;

static long rd(const char *dir, const char *file)
{
	char p[200], b[32]; snprintf(p, sizeof p, "%.139s/%.50s", dir, file);
	int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;
	ssize_t n = read(fd, b, sizeof b - 1); close(fd);
	b[n > 0 ? n : 0] = 0; return atol(b);
}
static void apply(int level)
{
	long top = 0, want = level == CLOCK_FULL ? 0x7FFFFFFF : level == CLOCK_STEADY ? g_profile.steady_mhz * 1000L : 0;
	for (int i = 0; i < s_n; i++) if (s_p[i].hi > top) top = s_p[i].hi;
	for (int i = 0; i < s_n; i++) {                        /* small cores stay as they are */
		long k = s_p[i].hi < top || want < s_p[i].lo ? s_p[i].lo : want > s_p[i].hi ? s_p[i].hi : want; char p[200], b[24];
		snprintf(p, sizeof p, "%.119s/scaling_min_freq", s_p[i].dir); int n = snprintf(b, sizeof b, "%ld\n", k), fd = open(p, O_WRONLY | O_CLOEXEC);
		if (fd < 0 || write(fd, b, n) != n) logf_("%s: %s", p, strerror(errno));
		if (fd >= 0) close(fd);
	}
	s_now = level;
}
void clock_init(const char *sys)
{
	char t[160]; glob_t g; snprintf(t, sizeof t, "%.90s/devices/system/cpu/cpufreq/policy*", sys);
	if (!glob(t, 0, NULL, &g)) for (size_t i = 0; i < g.gl_pathc && s_n < MAX_POLICIES; i++) {
		snprintf(s_p[s_n].dir, sizeof s_p->dir, "%.119s", g.gl_pathv[i]); s_p[s_n].lo = rd(s_p[s_n].dir, "cpuinfo_min_freq"); s_p[s_n].hi = rd(s_p[s_n].dir, "cpuinfo_max_freq");
		if (s_p[s_n].hi > 0) s_n++;
	}
	globfree(&g);
	if (*g_profile.gpu_clock) snprintf(s_gpu, sizeof s_gpu, "%.90s/class/devfreq/%.40s", sys, g_profile.gpu_clock);
	apply(CLOCK_AUTO);                                     /* what an lx-core that was killed left behind */
}
void clock_app(int level) { s_app = level == CLOCK_STEADY || level == CLOCK_FULL ? level : CLOCK_AUTO; clock_on(true); }
void clock_on(bool on) { int l = on ? s_app : CLOCK_AUTO; if (l != s_now) apply(l); }
const char *clock_name(void) { return s_now == CLOCK_FULL ? "full" : s_now == CLOCK_STEADY ? "steady" : "auto"; }
int clock_cpu_mhz(void) { long m = 0; for (int i = 0; i < s_n; i++) { long k = rd(s_p[i].dir, "scaling_cur_freq"); if (k > m) m = k; } return m / 1000; }
int clock_gpu_mhz(void) { return *s_gpu ? rd(s_gpu, "cur_freq") / 1000000 : 0; }
