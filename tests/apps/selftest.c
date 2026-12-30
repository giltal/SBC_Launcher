/* What the P4's own test apps do not cover. Exit code = number of failed checks.
 *   selftest            checks
 *   selftest code       returns 0x12345678 (32 bits must arrive)
 *   selftest relaunch   asks to be started again; the second run has no arguments
 *   selftest overflow   runs out of stack in a thread
 *   selftest eat        takes memory until it is stopped
 *   selftest sound      stream rules: pause, clear, limits
 *   selftest pads [ms]  after a while, what every player looks like; then waits for the exit request
 *   selftest pin        12 busy threads of each kind: where do they run? */
#define _GNU_SOURCE
#include "papp/papp.h"
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
PAPP_MANIFEST(.id = "test.self", .name = "Self test", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);
static int bad;
#define CHECK(c) do { if (!(c)) { papp_log("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static int eat_stack(int n) { volatile char b[4096]; b[0] = n; return n > 1 << 30 ? b[0] : eat_stack(n + 1) + b[0]; }
static int overflow(void *a) { (void)a; return eat_stack(0); }
static volatile bool stop; static int want;
static int busy(void *a) { cpu_set_t *seen = a; while (!stop) { int c = sched_getcpu(); CPU_SET(c, seen); } return 0; }

static void draw(void)
{
	const papp_if_disp_t *D = papp_if_disp();
	papp_surface_cfg_t c = { .width = 64, .height = 48, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_INTEGER, .buffers = 1 };
	papp_surface_t *s = D->surface_create(&c); int st; uint16_t *p = s ? D->lock(s, &st) : NULL;
	CHECK(s && p && st == 64); if (!p) return;
	#define AT(x, y) p[(y) * st + (x)]
	CHECK(D->fill(s, -5, -5, 10, 10, 0x1234) == 0 && AT(4, 4) == 0x1234 && AT(5, 4) == 0 && AT(4, 5) == 0);
	D->fill(s, 0, 0, 64, 48, 0);
	static const uint16_t pic[6] = { 1, 2, 3, 4, 5, 6 };                     /* 3 x 2: 1 2 3 / 4 5 6 */
	papp_blit_t b = { .pixels = pic, .w = 3, .h = 2, .x = 10, .y = 10 };
	CHECK(D->blit(s, &b) == 0 && AT(10, 10) == 1 && AT(12, 11) == 6);
	b.rotate = 1; b.y = 20; CHECK(D->blit(s, &b) == 0 && AT(10, 20) == 3 && AT(11, 20) == 6 && AT(10, 22) == 1 && AT(11, 22) == 4);
	b.rotate = 2; b.x = 20; CHECK(D->blit(s, &b) == 0 && AT(20, 20) == 6 && AT(22, 21) == 1);
	b.rotate = 3; b.x = 30; CHECK(D->blit(s, &b) == 0 && AT(30, 20) == 4 && AT(31, 20) == 1 && AT(30, 22) == 6);
	b.rotate = 0; b.x = 40; b.flags = PAPP_BLIT_MIRROR_X; CHECK(D->blit(s, &b) == 0 && AT(40, 20) == 3 && AT(42, 21) == 4);
	b.x = 50; b.flags = PAPP_BLIT_COLORKEY; b.key = 5; CHECK(D->blit(s, &b) == 0 && AT(50, 20) == 1 && AT(51, 21) == 0);
	b.flags = 0; b.x = -1; b.y = 47; CHECK(D->blit(s, &b) == 0 && AT(0, 47) == 2 && AT(1, 47) == 3 && AT(2, 47) == 0);
	b.x = 200; CHECK(D->blit(s, &b) == 0);
	static const uint16_t red[4] = { 0xF800, 0xF800, 0xF800, 0xF800 };
	papp_blit_t z = { .pixels = red, .w = 2, .h = 2, .x = 0, .y = 0, .scale_x = 1024, .scale_y = 512 };
	D->fill(s, 0, 0, 64, 48, 0); CHECK(D->blit(s, &z) == 0 && AT(7, 3) == 0xF800 && AT(8, 0) == 0 && AT(0, 4) == 0);
	z.scale_x = 8; CHECK(D->blit(s, &z) == PAPP_E_ARG);
	static const uint32_t half = 0x80FFFFFF; papp_blit_t h = { .pixels = &half, .w = 1, .h = 1, .format = PAPP_BLIT_ARGB8888, .x = 30 };
	CHECK(D->blit(s, &h) == 0 && (AT(30, 0) >> 11) == 16);
	static const uint8_t Y[4] = { 235, 235, 16, 16 }, U = 128, V = 128; papp_yuv_t f = { .y = Y, .u = &U, .v = &V, .w = 2, .h = 2, .dx = 60 };
	CHECK(D->blit_yuv(s, &f) == 0 && AT(60, 0) == 0xFFFF && AT(61, 1) == 0); f.dx = 63; CHECK(D->blit_yuv(s, &f) == PAPP_E_ARG);
	for (int i = 0; i < 5; i++) CHECK(papp_disp_present(s) == 0);
	CHECK(D->lock(s, &st) == p);                                             /* one buffer: its content stays */
	static uint16_t own[64 * 48]; CHECK(D->present_ext(s, own, 0) == 0);
	papp_surface_t *more[8]; int n = 0; while (n < 8 && (more[n] = D->surface_create(&c))) n++;
	CHECK(n == 3); while (n) D->surface_destroy(more[--n]);
	D->surface_destroy(s);
	for (int i = 0; i < 40; i++) { s = D->surface_create(&c); CHECK(s && papp_disp_present(s) == 0); D->surface_destroy(s); }
	c.width = 0; CHECK(!D->surface_create(&c)); c.width = 5000; CHECK(!D->surface_create(&c));
}
static void files(void)
{
	const papp_if_fs_t *F = papp_fs(); papp_stat_t st; papp_dirent_t e; int n = 0; uint64_t t, fr; char b[8] = "";
	F->remove("/tmp/lxt/a"); F->remove("/tmp/lxt/b"); F->rmdir("/tmp/lxt");
	CHECK(F->mkdir("/tmp/lxt") == 0 && F->stat("/tmp/lxt", &st) == 0 && st.is_dir);
	papp_file_t *f = F->open("/tmp/lxt/a", "wb"); CHECK(f && F->write(f, "hello", 5) == 5 && F->close(f) == 0 && F->size("/tmp/lxt/a") == 5);
	CHECK(F->rename("/tmp/lxt/a", "/tmp/lxt/b") == 0 && F->size("/tmp/lxt/a") == -1);
	f = F->open("/tmp/lxt/b", "rb"); CHECK(f && F->seek(f, 1, SEEK_SET) == 0 && F->read(f, b, 8) == 4 && !memcmp(b, "ello", 4) && F->tell(f) == 5); if (f) F->close(f);
	papp_dir_t *d = F->opendir("/tmp/lxt"); while (d && F->readdir(d, &e)) { n++; CHECK(!strcmp(e.name, "b") && !e.is_dir); } F->closedir(d); CHECK(n == 1);
	papp_dir_t *ds[9]; for (n = 0; n < 9 && (ds[n] = F->opendir("/tmp")); n++) {} CHECK(n == 8); while (n) F->closedir(ds[--n]);
	CHECK(F->remove("/tmp/lxt/b") == 0 && F->rmdir("/tmp/lxt") == 0 && F->space("/tmp", &t, &fr) == 0 && t >= fr && !F->opendir("/nowhere"));
}
static void memory(void)
{
	void *p = papp_alloc(1000, PAPP_MEM_DMA, 0); CHECK(p && !((uintptr_t)p & 127)); papp_free(p);
	p = papp_alloc(100, PAPP_MEM_ANY, 4096); CHECK(p && !((uintptr_t)p & 4095)); papp_free(p);
	CHECK(!papp_alloc(16, PAPP_MEM_LPRAM, 0) && !papp_mem_free_size(PAPP_MEM_LPRAM));
	size_t a = papp_mem_free_size(0); p = papp_alloc(50 << 20, PAPP_MEM_LARGE, 0); CHECK(p && a - papp_mem_free_size(0) >= 50 << 20); papp_free(p);
	uint32_t *c = papp_code_alloc(100); CHECK(c);
#if defined __aarch64__
	c[0] = 0x52800540; c[1] = 0xd65f03c0;                                    /* mov w0, #42; ret */
#else
	memcpy(c, "\xb8\x2a\0\0\0\xc3", 6);
#endif
	CHECK(papp_code_sync(c, 8) == 0 && ((int (*)(void))c)() == 42 && papp_code_sync(c, 1 << 20) == PAPP_E_ARG); papp_code_free(c);
	uint8_t r[16] = {0}; int nz = 0; CHECK(papp_random(r, 16)); for (int i = 0; i < 16; i++) nz += r[i] != 0; CHECK(nz > 4);
	papp_datetime_t dt; CHECK(papp_chip_rev() == -1 && papp_launcher_abi() == 0x30000 && (!papp_local_time(&dt) || dt.year >= 2026));
}
static void cores(bool pin)
{
	const papp_if_thrd_t *T = papp_if_thrd(); papp_cpu_info_t ci;
	CHECK(T->hdr.version == 2 && T->cpu_info(&ci) == 0 && ci.count > 0 && ci.cpu[0].capacity == 1024 && ci.performance_mask & 1);
	for (int i = 1; i < ci.count; i++) CHECK(ci.cpu[i].capacity <= ci.cpu[i - 1].capacity);
	CHECK(T->set_affinity(NULL, 0) == PAPP_E_ARG && T->set_affinity(NULL, 1) == 0 && T->set_affinity(NULL, ~0u) == 0);
	if (pin) for (int i = 0; i < ci.count; i++) papp_log("core %d: %s part %x %u MHz capacity %u cluster %u\n", i, ci.cpu[i].kind ? "efficiency" : "performance", ci.cpu[i].part, ci.cpu[i].max_mhz, ci.cpu[i].capacity, ci.cpu[i].cluster);
	static const int kinds[] = { 0, 1, PAPP_CORE_ANY, PAPP_CORE_PERFORMANCE, PAPP_CORE_EFFICIENCY };
	for (int k = 0; k < 5; k++) {
		cpu_set_t seen[12]; papp_thread_t *t[12]; memset(seen, 0, sizeof seen); stop = false;
		if (kinds[k] >= ci.count) continue;
		papp_thread_cfg_t c = { .name = "busy", .prio = PAPP_PRIO_NORMAL, .core = kinds[k] };
		for (int i = 0; i < 12; i++) t[i] = T->thread_create(&c, busy, &seen[i]);
		papp_delay_ms(pin ? 1000 : 120); stop = true;
		cpu_set_t all, common; CPU_ZERO(&all);
		for (int i = 0; i < 12; i++) { CHECK(papp_thread_join(t[i], 2000, NULL)); CPU_OR(&all, &all, &seen[i]); if (i) CPU_AND(&common, &common, &seen[i]); else common = seen[0]; if (kinds[k] >= 0) CHECK(CPU_COUNT(&seen[i]) <= 2); }     /* each may touch one other before the pin holds */
		if (kinds[k] >= 0) CHECK(CPU_COUNT(&common) >= 1);                   /* and all of them were on the one asked for */
		if (pin) { char l[80]; int n = 0; for (int i = 0; i < 16; i++) if (CPU_ISSET(i, &all)) n += snprintf(l + n, 80 - n, " %d", i); papp_log("kind %d ran on kernel cpus%s\n", kinds[k], l); }
	}
}
static void sound(void)
{
	const papp_if_audi_t *A = papp_if_audi(); static int16_t z[48000]; papp_audio_stats_t t; papp_audio_stream_t *s, *m[10]; int n = 0;
	papp_audio_cfg_t c = { .rate = 48000, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 200 };
	CHECK(A->output_rate() == 48000 && (s = A->open(&c))); if (!s) return;
	A->pause(s, true); papp_delay_ms(30);
	CHECK(A->write(s, z, 48000, 0) == 9600 && A->write(s, z, 10, 30) == 0);          /* full: 200 ms */
	A->stats(s, &t); uint64_t p0 = t.played_frames; CHECK(t.queued_frames == 9600 && t.capacity_frames == 9600 && !t.underruns); papp_delay_ms(50);
	A->stats(s, &t); CHECK(t.played_frames == p0);                                    /* paused */
	A->clear(s); A->stats(s, &t); CHECK(t.queued_frames == 0); papp_delay_ms(30); CHECK(A->write(s, z, 4800, 0) == 4800);
	A->pause(s, false); papp_delay_ms(250); A->stats(s, &t); CHECK(t.played_frames == p0 + 4800 && t.queued_frames == 0 && t.underruns == 1);
	int64_t t0 = papp_time_us(); CHECK(A->write(s, z, 24000, 2000) == 24000); int ms = (papp_time_us() - t0) / 1000; CHECK(ms > 240 && ms < 360);
	A->close(s); while (n < 10 && (m[n] = A->open(&c))) n++;
	CHECK(n == 8); while (n) A->close(m[--n]);
	c.rate = 3999; CHECK(!A->open(&c)); c.rate = 48000; c.channels = 3; CHECK(!A->open(&c)); c.channels = 1; c.format = 7; CHECK(!A->open(&c)); CHECK(!A->open(NULL));
}
static void pads(int ms)
{
	const papp_if_inpt_t *I = papp_if_inpt();
	papp_delay_ms(ms);
	for (int i = 0; i < PAPP_MAX_PLAYERS; i++) {
		papp_gamepad_t g; papp_joystick_t j; papp_motion_t m;
		if (!I->gamepad(i, &g)) { CHECK(!I->joystick(i, &j) && !I->force(i, 1)); continue; }
		CHECK(I->joystick(i, &j));
		papp_log("P%d %s %04x:%04x buttons %05x L %d %d R %d %d T %u %u | kind %d axes %d of %d flags %x", i + 1, g.name, g.vid, g.pid, (unsigned)g.buttons, g.lx, g.ly, g.rx, g.ry, g.lt, g.rt, j.kind, j.naxes, j.nbuttons, j.flags);
		if (I->motion(i, &m)) papp_log(" | accel %d %d %d gyro %d %d %d", m.accel[0], m.accel[1], m.accel[2], m.gyro[0], m.gyro[1], m.gyro[2]);
		bool ff = j.flags & PAPP_JOY_FORCE;
		CHECK(I->wheel_range(i, 540) == ff && I->force(i, -12000) == ff && I->spring(i, 20000) == ff);
		papp_log(" | rumble %d\n", I->rumble(i, 0x8000, 0x8000, 200));
	}
	papp_log("keyboard %d key A %d mods %x\n", I->keyboard(), I->key_down(4), I->modifiers());
	papp_gamepad_t g; CHECK(!I->gamepad(-1, &g) && !I->gamepad(4, &g) && I->analog(0) == -1 && !I->spring(-1, 1));
	while (!papp_exit_requested()) {
		papp_input_event_t e; while (I->poll_event(&e)) papp_log("event %d device %d code %d mods %x\n", e.type, e.device, e.code, e.mods);
		papp_delay_ms(5);
	}
}
int main(int argc, char **argv)
{
	const char *m = argc > 1 ? argv[1] : ""; (void)want;
	if (!strcmp(m, "code")) return 0x12345678;
	if (!strcmp(m, "relaunch")) { papp_log("first run\n"); return PAPP_EXIT_RELAUNCH; }
	if (!strcmp(m, "overflow")) { papp_thread_join(papp_thread_create(overflow, NULL, NULL), PAPP_WAIT_FOREVER, NULL); return 0; }
	if (!strcmp(m, "eat")) for (int i = 1;; i++) {
		volatile char *p = malloc(16 << 20);                                 /* volatile: or the compiler leaves it all out */
		for (int k = 0; k < 16 << 20; k += 4096) p[k] = i;
		papp_log("%d MB\n", i * 16);
	}
	if (!strcmp(m, "pin")) { cores(true); return bad; }
	if (!strcmp(m, "sound")) { sound(); papp_log("sound: %d failed\n", bad); return bad; }
	if (!strcmp(m, "pads")) { pads(argc > 2 ? atoi(argv[2]) : 300); return bad; }
	draw(); files(); memory(); cores(false);
	papp_log("selftest: %d failed\n", bad);
	return bad;
}
