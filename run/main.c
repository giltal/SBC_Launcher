/* lx-run <app.papp> [args]: started by lx-core with a socket on descriptor 3. Loads the app, binds its
 * interfaces before any of its C++ constructors run, calls main() and reports how it ended. */
#include "run.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <ucontext.h>

atomic_bool g_exit;
struct run_cfg g_cfg = { .drm = -1 };
static papp_module_t *s_mod;
static const papp_iface_hdr_t *const s_ifaces[] = { &g_if_sys.hdr, &g_if_mem.hdr, &g_if_fs.hdr, &g_if_thrd.hdr, &g_if_disp.hdr, &g_if_audi.hdr, &g_if_inpt.hdr, &g_if_ui.hdr, &g_if_gpu.hdr, &g_if_espn.hdr, &g_if_net.hdr };

int core_send(const lx_msg_t *m, int fd) { return lx_send(LX_FD_SOCKET, m, fd, 0); }

static void fail(int status, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
static void fail(int status, const char *fmt, ...)
{
	lx_msg_t m = { .type = LX_FAIL };
	va_list ap; va_start(ap, fmt); vsnprintf(m.fail.text, sizeof m.fail.text, fmt, ap); va_end(ap);
	fprintf(stderr, "lx-run: %s\n", m.fail.text);
	core_send(&m, -1);
	_exit(status);
}

/* Called by the SDK's first constructor, inside dlopen() */
__attribute__((visibility("default"))) void papp_host_bind(papp_module_t *m)
{
	if (m->magic != PAPP_MODULE_MAGIC || m->fmt_version != PAPP_MODULE_FMT) fail(LX_START_NOT_MODULE, "not an app of this launcher's format");
	for (int i = 0; i < m->import_count; i++) {
		papp_import_t *p = &m->imports[i];
		p->iface = NULL;
		for (size_t k = 0; k < sizeof s_ifaces / sizeof *s_ifaces; k++)
			if (s_ifaces[k]->id == p->id && s_ifaces[k]->version >= p->min_version) p->iface = s_ifaces[k];
		if (!p->iface && p->flags == PAPP_IMPORT_REQUIRED) fail(LX_START_MISSING_IFACE, "this app needs the interface %.4s v%d", (const char *)&p->id, p->min_version);
	}
	s_mod = m;
}

static void *socket_thread(void *arg)
{
	(void)arg;
	lx_msg_t m; int fd, r;
	while ((r = lx_recv(LX_FD_SOCKET, &m, &fd, 0)) != 0) {
		if (r < 0) { if (errno == EINTR) continue; break; }
		if (m.type == LX_RADIO) { espn_radio(fd); continue; }
		if (fd >= 0) close(fd);
		if (m.type == LX_RELEASED) { disp_released(m.released.id); gpu_released(m.released.id, m.released.shown_us); }
		else if (m.type == LX_EXIT_REQUEST) { atomic_store(&g_exit, true); disp_wake(); gpu_wake(); espn_wake(); net_wake(); ui_answer(NULL); }
		else if (m.type == LX_ANSWER) ui_answer(&m);
	}
	_exit(127);                                                /* no launcher, no app */
}

/* -- a crash: say where, then die of the same signal -- */
static void put(const char *s) { ssize_t r = write(2, s, strlen(s)); (void)r; }
static void put_hex(uintptr_t v)
{
	char b[19] = "0x"; int n = 2;
	for (int i = 60; i >= 0; i -= 4) { int d = v >> i & 15; if (d || n > 2 || !i) b[n++] = "0123456789abcdef"[d]; }
	b[n] = 0; put(b);
}
static void on_crash(int sig, siginfo_t *si, void *uc_)
{
	ucontext_t *uc = uc_; Dl_info d; uintptr_t pc = 0, lr = 0;
#if defined __aarch64__
	pc = uc->uc_mcontext.pc; lr = uc->uc_mcontext.regs[30];
#elif defined __x86_64__
	pc = uc->uc_mcontext.gregs[REG_RIP];
#endif
	put("CRASH signal "); put(sig == SIGSEGV ? "SEGV" : sig == SIGBUS ? "BUS" : sig == SIGILL ? "ILL" : sig == SIGFPE ? "FPE" : "ABRT");
	if (sig != SIGABRT) { put(" address "); put_hex((uintptr_t)si->si_addr); }
	for (int i = 0; i < 2; i++) {
		uintptr_t a = i ? lr : pc;
		if (!a) continue;
		put(i ? "\n  called from " : "\n  at "); put_hex(a);
		if (dladdr((void *)a, &d) && d.dli_fname) { put(" = "); put(d.dli_fname); put(" + "); put_hex(a - (uintptr_t)d.dli_fbase); }
	}
	put("\n");
	signal(sig, SIG_DFL); raise(sig);
}

static void at_exit(int code, void *arg)
{
	(void)arg;
	lx_msg_t m = { .type = LX_EXIT, .exit = { code } };         /* the kernel would keep only 8 bits of it */
	fflush(NULL);
	core_send(&m, -1);
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "lx-run: started by lx-core, not by hand\n"); return 2; }
	lx_msg_t w; int fd;
	if (lx_recv(LX_FD_SOCKET, &w, &fd, 0) != 1 || w.type != LX_WELCOME || w.welcome.version != LX_PROTO_VERSION) { fprintf(stderr, "lx-run: no lx-core of this version\n"); return 2; }
	if (fd < 0 || inpt_init(fd)) { fprintf(stderr, "lx-run: no input state\n"); return 2; }
	close(fd);
	g_cfg = (struct run_cfg){ w.welcome.width, w.welcome.height, w.welcome.refresh_hz, w.welcome.max_upscale, w.welcome.mem_limit, "", -1, w.welcome.audio_rate, "", w.welcome.safe_w, w.welcome.safe_h, w.welcome.tier };
	memcpy(g_cfg.board, w.welcome.board, sizeof g_cfg.board - 1); memcpy(g_cfg.sd, w.welcome.sd, sizeof g_cfg.sd - 1);
	if (fcntl(LX_FD_DRM, F_GETFD) >= 0) g_cfg.drm = LX_FD_DRM;
	fcntl(LX_FD_SOCKET, F_SETFD, FD_CLOEXEC);
	if (g_cfg.drm >= 0) fcntl(LX_FD_DRM, F_SETFD, FD_CLOEXEC);
	setvbuf(stdout, NULL, _IOLBF, 0);                          /* a crash must not take finished log lines with it */

	static char alt[65536];                                    /* a stack overflow needs another stack to report on */
	stack_t st = { .ss_sp = alt, .ss_size = sizeof alt }; sigaltstack(&st, NULL);
	struct sigaction sa = { .sa_sigaction = on_crash, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND };
	static const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
	for (int i = 0; i < 5; i++) sigaction(sigs[i], &sa, NULL);

	thrd_init(); espn_init(); net_init();
	pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 131072);
	if (pthread_create(&t, &a, socket_thread, NULL)) fail(LX_START_CANNOT_LOAD, "no thread");
	on_exit(at_exit, NULL);                                    /* before dlopen: runs after the app's own destructors */

	char path[4200]; snprintf(path, sizeof path, "%s%s", strchr(argv[1], '/') ? "" : "./", argv[1]);
	void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!h) fail(LX_START_CANNOT_LOAD, "%.180s", dlerror());
	if (!s_mod || dlsym(h, "papp_module") != s_mod || !s_mod->main || !s_mod->manifest || s_mod->manifest->magic != PAPP_MANIFEST_MAGIC)
		fail(LX_START_NOT_MODULE, "%.150s is not an app", argv[1]);
	lx_msg_t m = { .type = LX_HELLO, .hello = { .version = LX_PROTO_VERSION, .flags = s_mod->manifest->flags, .clock = s_mod->clock, .menu = s_mod->menu } };
	memcpy(m.hello.id, s_mod->manifest->id, 32); memcpy(m.hello.name, s_mod->manifest->name, 32); memcpy(m.hello.app_version, s_mod->manifest->version, 16);
	core_send(&m, -1);
	exit(s_mod->main(argc - 1, argv + 1));
}
