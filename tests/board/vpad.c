/* vpad <seconds>: an Xbox pad with motors, a DualShock with its motion sensors, a keyboard and a mouse that exist only in
 * the kernel (uinput). Holds something down on each, lets go a second before the end, then unplugs them all.
 * Prints the rumble it is asked for.
 * vpad wheel <seconds>: a Logitech G25 as the kernel shows it, with its motor; prints every order to the motor.
 * vpad leave [plays]: the Xbox pad, then the DualShock beside it; the Xbox pad is unplugged, then A is pressed on the other. plays: B is pressed on that one already before.
 * vpad press <what>...: the Xbox pad alone, pressing one thing after another: an event code, u d l r (d-pad), 2 or 5 (left or right trigger), . (half a second) */
#include <fcntl.h>
#include <linux/uinput.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
static int make(const char *name, int vid, int pid, const int *keys, const int (*abs)[4], const int *rel, int ff, int motion)
{
	int fd = open("/dev/uinput", O_RDWR | O_NONBLOCK); if (fd < 0) { perror("/dev/uinput"); exit(1); }
	if (keys) { ioctl(fd, UI_SET_EVBIT, EV_KEY); for (; *keys; keys++) ioctl(fd, UI_SET_KEYBIT, *keys); }
	if (rel) { ioctl(fd, UI_SET_EVBIT, EV_REL); for (; *rel >= 0; rel++) ioctl(fd, UI_SET_RELBIT, *rel); }
	if (abs) for (ioctl(fd, UI_SET_EVBIT, EV_ABS); (*abs)[0] >= 0; abs++) {
		struct uinput_abs_setup a = { .code = (*abs)[0], .absinfo = { .minimum = (*abs)[1], .maximum = (*abs)[2], .resolution = (*abs)[3] } };
		ioctl(fd, UI_ABS_SETUP, &a);
	}
	if (ff) { ioctl(fd, UI_SET_EVBIT, EV_FF); ioctl(fd, UI_SET_FFBIT, ff == 2 ? FF_CONSTANT : FF_RUMBLE); if (ff == 2) ioctl(fd, UI_SET_FFBIT, FF_AUTOCENTER); }
	if (motion) ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_ACCELEROMETER);
	struct uinput_setup s = { .id = { BUS_USB, vid, pid, 1 }, .ff_effects_max = ff ? 4 : 0 }; strcpy(s.name, name);
	if (ioctl(fd, UI_DEV_SETUP, &s) || ioctl(fd, UI_DEV_CREATE)) { perror(name); exit(1); }
	return fd;
}
static void put(int fd, int t, int c, int v) { struct input_event e = { .type = t, .code = c, .value = v }; if (write(fd, &e, sizeof e) < 0) perror("write"); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(int c, char **v)
{
	static const int btn[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR, 0 }, mb[] = { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, 0 }, rel[] = { REL_X, REL_Y, REL_WHEEL, -1 };
	static const int xa[][4] = { { ABS_X, -32768, 32767, 0 }, { ABS_Y, -32768, 32767, 0 }, { ABS_RX, -32768, 32767, 0 }, { ABS_RY, -32768, 32767, 0 }, { ABS_Z, 0, 255, 0 }, { ABS_RZ, 0, 255, 0 }, { ABS_HAT0X, -1, 1, 0 }, { ABS_HAT0Y, -1, 1, 0 }, { -1 } },
		ma[][4] = { { ABS_X, -32768, 32767, 8192 }, { ABS_Y, -32768, 32767, 8192 }, { ABS_Z, -32768, 32767, 8192 }, { ABS_RX, -2097152, 2097152, 1024 }, { ABS_RY, -2097152, 2097152, 1024 }, { ABS_RZ, -2097152, 2097152, 1024 }, { -1 } };
	int kb[128]; for (int i = 1; i < 120; i++) kb[i - 1] = i; kb[119] = 0;
	if (c > 2 && !strcmp(v[1], "press")) {
		int x = make("Microsoft X-Box 360 pad", 0x045e, 0x028e, btn, xa, NULL, 0, 0); usleep(800000);
		for (int i = 2; i < c; i++) {
			static const struct { char c; int code, v; } a[] = { { 'u', ABS_HAT0Y, -1 }, { 'd', ABS_HAT0Y, 1 }, { 'l', ABS_HAT0X, -1 }, { 'r', ABS_HAT0X, 1 }, { '2', ABS_Z, 255 }, { '5', ABS_RZ, 255 } };
			int t = EV_KEY, code = atoi(v[i]), val = 1;
			if (*v[i] == '.') { usleep(500000); continue; }
			for (int k = 0; k < 6 && !v[i][1]; k++) if (a[k].c == *v[i]) { t = EV_ABS; code = a[k].code; val = a[k].v; }
			put(x, t, code, val); put(x, EV_SYN, SYN_REPORT, 0); usleep(70000); put(x, t, code, 0); put(x, EV_SYN, SYN_REPORT, 0); usleep(70000);
		}
		return 0;
	}
	if (c > 1 && !strcmp(v[1], "leave")) {
		int x = make("Microsoft X-Box 360 pad", 0x045e, 0x028e, btn, xa, NULL, 0, 0); usleep(600000);
		int p = make("Virtual DualShock", 0x054c, 0x9999, btn, xa, NULL, 0, 0); usleep(600000);
		for (int i = c > 2 ? 0 : 1; i < 2; i++) {
			if (i) { ioctl(x, UI_DEV_DESTROY); close(x); usleep(600000); }
			for (int k = 0; k < (i && c > 2 ? 2 : 1); k++, usleep(k < 2 && i && c > 2 ? 5000000 : 0))      /* plays: at once and after 5 s */
			for (int on = 1; on >= 0; on--) { put(p, EV_KEY, i ? BTN_SOUTH : BTN_EAST, on); put(p, EV_SYN, SYN_REPORT, 0); usleep(150000); }
		}
		usleep(2500000); return 0;
	}
	double T = c > 1 ? atof(v[1]) : 5, t0 = now(); int step = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (c > 2 && !strcmp(v[1], "wheel")) {
		static const int wa[][4] = { { ABS_X, 0, 16383, 0 }, { ABS_Y, 0, 255, 0 }, { ABS_Z, 0, 255, 0 }, { ABS_RZ, 0, 255, 0 }, { ABS_HAT0X, -1, 1, 0 }, { ABS_HAT0Y, -1, 1, 0 }, { -1 } };
		int wb[20]; for (int i = 0; i < 16; i++) wb[i] = BTN_JOYSTICK + i; for (int i = 16; i < 19; i++) wb[i] = BTN_TRIGGER_HAPPY + i - 16; wb[19] = 0;
		int w = make("G25 Racing Wheel", 0x046d, 0xc299, wb, wa, NULL, 2, 0), level = 0; T = atof(v[2]);
		put(w, EV_ABS, ABS_X, 8192); put(w, EV_ABS, ABS_Y, 255); put(w, EV_ABS, ABS_Z, 255); put(w, EV_ABS, ABS_RZ, 255); put(w, EV_SYN, SYN_REPORT, 0);
		while (now() - t0 < T) {
			struct pollfd pf = { w, POLLIN, 0 }; struct input_event i; poll(&pf, 1, 10);
			while (read(w, &i, sizeof i) == sizeof i) {
				if (i.type == EV_UINPUT && i.code == UI_FF_UPLOAD) { struct uinput_ff_upload u = { .request_id = i.value }; ioctl(w, UI_BEGIN_FF_UPLOAD, &u); level = u.effect.u.constant.level; printf("force %d type %x direction %x\n", level, u.effect.type, u.effect.direction); u.retval = 0; ioctl(w, UI_END_FF_UPLOAD, &u); }
				if (i.type == EV_UINPUT && i.code == UI_FF_ERASE) { struct uinput_ff_erase u = { .request_id = i.value }; ioctl(w, UI_BEGIN_FF_ERASE, &u); ioctl(w, UI_END_FF_ERASE, &u); }
				if (i.type == EV_FF && i.code == FF_AUTOCENTER) printf("spring %d\n", i.value); else if (i.type == EV_FF) printf("force %s\n", i.value ? "on" : "off");
			}
			if (!step && now() - t0 > 1) { step = 1; put(w, EV_ABS, ABS_X, 16383); put(w, EV_ABS, ABS_Z, 0); put(w, EV_ABS, ABS_RZ, 128); put(w, EV_KEY, BTN_JOYSTICK + 4, 1); put(w, EV_KEY, BTN_JOYSTICK + 12, 1); put(w, EV_SYN, SYN_REPORT, 0); }
		}
		return 0;
	}
	int k = make("Virtual keyboard", 0x1209, 1, kb, NULL, NULL, 0, 0), m = make("Virtual mouse", 0x1209, 2, mb, NULL, rel, 0, 0);
	int p = make("Virtual DualShock", 0x054c, 0x9999, btn, xa, NULL, 0, 0), q = make("Virtual DualShock Motion Sensors", 0x054c, 0x9999, NULL, ma, NULL, 0, 1);
	int x = make("Microsoft X-Box 360 pad", 0x045e, 0x028e, btn, xa, NULL, 1, 0);
	struct ff_effect e[4]; memset(e, 0, sizeof e);
	while (now() - t0 < T) {
		struct pollfd pf = { x, POLLIN, 0 }; struct input_event i;
		poll(&pf, 1, 10);
		while (read(x, &i, sizeof i) == sizeof i) {
			if (i.type == EV_UINPUT && i.code == UI_FF_UPLOAD) { struct uinput_ff_upload u = { .request_id = i.value }; ioctl(x, UI_BEGIN_FF_UPLOAD, &u); e[u.effect.id & 3] = u.effect; u.retval = 0; ioctl(x, UI_END_FF_UPLOAD, &u); }
			if (i.type == EV_UINPUT && i.code == UI_FF_ERASE) { struct uinput_ff_erase u = { .request_id = i.value }; ioctl(x, UI_BEGIN_FF_ERASE, &u); ioctl(x, UI_END_FF_ERASE, &u); }
			if (i.type == EV_FF) printf("rumble %s strong %04x weak %04x for %d ms\n", i.value ? "on" : "off", e[i.code & 3].u.rumble.strong_magnitude, e[i.code & 3].u.rumble.weak_magnitude, e[i.code & 3].replay.length);
		}
		int on = step == 0 && now() - t0 > 0.5, off = step == 1 && now() - t0 > T - 1;
		if (!on && !off) continue;
		step++;
		put(x, EV_KEY, BTN_NORTH, on); put(x, EV_ABS, ABS_X, on ? -32768 : 0); put(x, EV_ABS, ABS_RZ, on ? 255 : 0); put(x, EV_ABS, ABS_HAT0Y, on ? 1 : 0); put(x, EV_SYN, SYN_REPORT, 0);
		put(p, EV_KEY, BTN_NORTH, on); put(p, EV_ABS, ABS_RY, on ? 32767 : 0); put(p, EV_SYN, SYN_REPORT, 0);
		put(q, EV_ABS, ABS_Y, on ? 8192 : 0); put(q, EV_ABS, ABS_RZ, on ? 92160 : 0); put(q, EV_SYN, SYN_REPORT, 0);        /* 1 g; 90 degrees a second */
		put(k, EV_KEY, KEY_LEFTSHIFT, on); put(k, EV_KEY, KEY_A, on); put(k, EV_SYN, SYN_REPORT, 0);
		put(m, EV_REL, REL_X, 9); put(m, EV_KEY, BTN_RIGHT, on); put(m, EV_SYN, SYN_REPORT, 0);
	}
	return 0;
}
