/* core/pad.c without a device: what each kind of pad reports, and what an app must see. */
#include "../../core/pad.h"
#include <stdio.h>
#include <string.h>
static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static void set(uint8_t *b, int i) { b[i >> 3] |= 1 << (i & 7); }
static void axis(pad_t *p, int c, int lo, int hi) { set(p->abs, c); p->info[c].minimum = lo; p->info[c].maximum = hi; }
static papp_gamepad_t g; static papp_joystick_t j;
static uint32_t view(pad_t *p) { pad_view(p, &g, &j); return pad_mapped(p, g.buttons); }
static uint32_t press(pad_t *p, int c) { pad_event(p, EV_KEY, c, 1); uint32_t b = view(p); pad_event(p, EV_KEY, c, 0); return b; }

int main(void)
{
	static const int btn[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
	pad_t p = { .name = "Generic X-Box pad", .driver = "xpad" };        /* what the ROCK 2F shows for the 8BitDo Ultimate 2C */
	for (int i = 0; i < 11; i++) set(p.key, btn[i]);
	for (int c = 0; c < 6; c++) if (c == ABS_Z || c == ABS_RZ) axis(&p, c, 0, 255); else axis(&p, c, -32768, 32767);
	axis(&p, ABS_HAT0X, -1, 1); axis(&p, ABS_HAT0Y, -1, 1);
	CHECK(pad_is_pad(&p)); pad_setup(&p); pad_t raw = p;
	static const uint32_t want[] = { PAPP_BTN_A, PAPP_BTN_B, PAPP_BTN_X, PAPP_BTN_Y, PAPP_BTN_L1, PAPP_BTN_R1, PAPP_BTN_SELECT, PAPP_BTN_START, PAPP_BTN_HOME, PAPP_BTN_L3, PAPP_BTN_R3 };
	for (int i = 0; i < 11; i++) CHECK(press(&p, btn[i]) == want[i]);
	pad_event(&p, EV_ABS, ABS_X, -32768); pad_event(&p, EV_ABS, ABS_RY, 32767); pad_event(&p, EV_ABS, ABS_Z, 255); pad_event(&p, EV_ABS, ABS_RZ, 128);
	CHECK(view(&p) == PAPP_BTN_L2 && g.lx == -32768 && g.ry == 32767 && g.lt == 65535 && g.rt > 32000 && g.rt < 33500 && g.ly == 0);
	CHECK(j.naxes == 6 && j.nbuttons == 20 && j.flags & PAPP_JOY_STD_BUTTONS && j.axis[4] == 32767 && j.role[4] == PAPP_AXIS_LT);
	pad_event(&p, EV_ABS, ABS_Z, 0); pad_event(&p, EV_ABS, ABS_RZ, 0); pad_event(&p, EV_ABS, ABS_HAT0X, 1); pad_event(&p, EV_ABS, ABS_HAT0Y, -1);
	CHECK(view(&p) == (PAPP_BTN_UP | PAPP_BTN_RIGHT) && g.lt == 0);
	CHECK(padmap_line("2DC8:310A  SELECT=START START=SELECT  # 8BitDo", 0x2dc8, 0x310a, &raw.map));
	CHECK(press(&raw, BTN_START) == PAPP_BTN_SELECT && press(&raw, BTN_SELECT) == PAPP_BTN_START && press(&raw, BTN_SOUTH) == PAPP_BTN_A);
	CHECK(!padmap_line("2DC8:310A A=B", 0x2dc8, 0x310b, &raw.map) && !padmap_line("# 2DC8:310A A=B", 0x2dc8, 0x310a, &raw.map));

	pad_t s = { .name = "Sony DualShock 4", .driver = "playstation" };   /* the top button is Y whatever its driver */
	for (int i = 0; i < 11; i++) set(s.key, btn[i]);
	set(s.key, BTN_TL2); set(s.key, BTN_TR2); for (int c = 0; c < 6; c++) axis(&s, c, 0, 255);
	pad_setup(&s); CHECK(press(&s, BTN_NORTH) == PAPP_BTN_Y && press(&s, BTN_WEST) == PAPP_BTN_X && s.kind == PAPP_PAD_GAMEPAD);
	pad_event(&s, EV_ABS, ABS_X, 128); view(&s); CHECK(g.lx == 0); pad_event(&s, EV_ABS, ABS_X, 255); view(&s); CHECK(g.lx == 32767); pad_event(&s, EV_ABS, ABS_X, 0); view(&s); CHECK(g.lx == -32768);

	pad_t n = { .name = "USB gamepad", .driver = "hid-generic" };        /* 0079:0011: counted buttons, a d-pad that is two axes */
	for (int c = 0; c < 10; c++) set(n.key, BTN_JOYSTICK + c);
	axis(&n, ABS_X, 0, 255); axis(&n, ABS_Y, 0, 255); pad_setup(&n);
	pad_event(&n, EV_ABS, ABS_X, 127); pad_event(&n, EV_ABS, ABS_Y, 0);
	CHECK(n.kind == PAPP_PAD_GAMEPAD && n.nbuttons == 10 && view(&n) == PAPP_BTN_UP);
	pad_event(&n, EV_ABS, ABS_Y, 127); CHECK(press(&n, BTN_JOYSTICK) == PAPP_BTN_X && press(&n, BTN_JOYSTICK + 1) == PAPP_BTN_A && press(&n, BTN_JOYSTICK + 9) == PAPP_BTN_START);

	pad_t a = { .name = "8BitDo Ultimate 2C Wireless", .driver = "hid-generic" };      /* over Bluetooth: 16 buttons in Android's order, gas and brake for the triggers */
	for (int c = 0; c < 16; c++) set(a.key, BTN_GAMEPAD + c);
	axis(&a, ABS_X, 0, 255); axis(&a, ABS_Y, 0, 255); axis(&a, ABS_Z, 0, 255); axis(&a, ABS_RZ, 0, 255); axis(&a, ABS_GAS, 0, 255); axis(&a, ABS_BRAKE, 0, 255); axis(&a, ABS_HAT0X, 0, 7); pad_setup(&a);
	char l[300]; bool line = false; FILE *gp = fopen("core/gamepads.txt", "r"); while (gp && !line && fgets(l, sizeof l, gp)) line = padmap_line(l, 0x2dc8, 0x301b, &a.map);
	if (gp) fclose(gp);
	static const int an[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_C, BTN_Z };
	static const uint32_t is[] = { PAPP_BTN_A, PAPP_BTN_B, PAPP_BTN_X, PAPP_BTN_Y, PAPP_BTN_L1, PAPP_BTN_R1, PAPP_BTN_L2, PAPP_BTN_R2, PAPP_BTN_SELECT, PAPP_BTN_START, PAPP_BTN_HOME, PAPP_BTN_L3, 0, 0 };
	CHECK(line && a.kind == PAPP_PAD_GAMEPAD); for (int i = 0; i < 14; i++) CHECK(press(&a, an[i]) == is[i]);
	CHECK(press(&a, BTN_THUMBR) == PAPP_BTN_R3 && press(&a, BTN_GAMEPAD + 15) == 0);         /* the right stick is its 15th button */
	padmap_t of = a.map; CHECK(padmap_line("2DC8:301B  A=B B=- X=A Y=X L1=Y R1=- L2=L1 R2=R1 SELECT=L2 START=R2 L3=SELECT R3=START MISC=L3", 0x2dc8, 0x301b, &a.map));
	CHECK(press(&a, BTN_THUMBR) == 0); padmap_late(&a.map, &of); CHECK(press(&a, BTN_THUMBR) == PAPP_BTN_R3 && press(&a, BTN_SOUTH) == PAPP_BTN_A);      /* the user's line from before */
	padmap_line("2DC8:301B  MISC=R3", 0x2dc8, 0x301b, &a.map); a.map.btn[11] = 0xFF; padmap_late(&a.map, &of); CHECK(press(&a, BTN_THUMBR) == 0);         /* another button is R3 there */
	padmap_line("2DC8:301B  R3=- BIT14=-", 0x2dc8, 0x301b, &a.map); padmap_late(&a.map, &of); CHECK(press(&a, BTN_THUMBR) == 0);                         /* switched off by hand */

	pad_t f = { .name = "T.16000M", .driver = "hid-generic" };           /* a flight stick with a slider and a twist */
	for (int c = 0; c < 16; c++) set(f.key, BTN_JOYSTICK + c);
	axis(&f, ABS_X, 0, 16383); axis(&f, ABS_Y, 0, 16383); axis(&f, ABS_RZ, 0, 255); axis(&f, ABS_THROTTLE, 0, 255); axis(&f, ABS_HAT0X, -1, 1); axis(&f, ABS_HAT0Y, -1, 1);
	pad_setup(&f); CHECK(f.kind == PAPP_PAD_FLIGHTSTICK && press(&f, BTN_TRIGGER) == PAPP_BTN_A);
	pad_event(&f, EV_ABS, ABS_THROTTLE, 0); pad_event(&f, EV_ABS, ABS_HAT0Y, 1); view(&f);
	CHECK(g.rt == 65535 && g.ry == -32768 && j.naxes == 4 && j.nhats == 1 && j.hat[0] == 4 && j.role[3] == PAPP_AXIS_SLIDER && j.nbuttons == 16);

	pad_t w = { .name = "G25", .driver = "logitech" };                   /* the database's wheel line */
	for (int c = 0; c < 16; c++) set(w.key, BTN_JOYSTICK + c);
	axis(&w, ABS_X, 0, 16383); axis(&w, ABS_Y, 0, 255); axis(&w, ABS_Z, 0, 255); axis(&w, ABS_RZ, 0, 255); pad_setup(&w);
	CHECK(padmap_line("046D:C299  HOME=- MISC=-  kind=wheel Z=-RT RZ=-LT pic=wheel  # G25", 0x046d, 0xc299, &w.map) && w.map.kind == PAPP_PAD_WHEEL && w.map.naxis == 2 && w.map.btn[12] == 0xFF);
	w.kind = w.map.kind; pad_event(&w, EV_ABS, ABS_Z, 0); pad_event(&w, EV_ABS, ABS_RZ, 255); view(&w); CHECK(g.rt == 65535 && g.lt == 0);

	pad_t u = w; *u.driver = 0; pad_setup(&u); u.map = w.map; u.kind = PAPP_PAD_WHEEL; pad_event(&u, EV_KEY, BTN_JOYSTICK + 4, 1); view(&u); CHECK(g.buttons == PAPP_BTN_L1 && j.naxes == 4 && j.nbuttons == 16);      /* also when no driver is named, as with uinput */

	/* a wheel's motor: the user's strength is the spring outside apps and scales what apps ask for */
	CHECK(padmap_line("046D:C299 kind=wheel range=2000 spring=50", 0x046d, 0xc299, &w.map) && w.map.range == 900 && w.map.spring == 50);
	wheel_t o = pad_wheel(&w.map, (wheel_t){ 0, -1, 0 }, 0); CHECK(o.range == 900 && o.spring == 32767 && !o.force);
	o = pad_wheel(&w.map, (wheel_t){ 540, 10000, -20000 }, 0); CHECK(o.range == 540 && o.spring == 15000 && o.force == -30000);
	o = pad_wheel(&w.map, (wheel_t){ 0, 60000, 30000 }, 9000); CHECK(o.spring == 65535 && o.force == 32767);
	padmap_clear(&w.map); o = pad_wheel(&w.map, (wheel_t){ 0, 10000, 5000 }, 0); CHECK(o.range == 900 && o.spring == 10000 && o.force == 5000);
	w.map.spring = 0; o = pad_wheel(&w.map, (wheel_t){ 0, 60000, 30000 }, 9000); CHECK(!o.spring && !o.force);

	/* the file of the user's own mappings */
	static char out[2000]; uint8_t b[PAD_MAP_BITS]; for (int i = 0; i < PAD_MAP_BITS; i++) b[i] = i;
	b[0] = 1; b[1] = 0; b[13] = 0xFF;
	const char *db = "# all\n046D:C299  HOME=- X=RX kind=wheel Z=-RT  # Logitech G25\n2DC8:310A A=B\n";
	CHECK(padmap_save("", db, 0x046d, 0xc299, "G25\nracing", b, out, sizeof out) && strstr(out, "\n046D:C299  A=B B=A MISC=- X=RX kind=wheel Z=-RT  # G25 racing\n"));
	CHECK(padmap_line(strstr(out, "046D"), 0x046d, 0xc299, &w.map) && w.map.btn[0] == 1 && w.map.btn[13] == 0xFF && w.map.btn[12] == 12 && w.map.naxis == 2 && w.map.kind == PAPP_PAD_WHEEL);
	CHECK(padmap_save("# mine\n1111:2222 A=B  # other\n046D:C299 A=X range=500  # old\n3333:4444 X=Y", db, 0x046d, 0xc299, "G25", b, out, sizeof out) && !strcmp(out, "# mine\n1111:2222 A=B  # other\n3333:4444 X=Y\n046D:C299  A=B B=A MISC=- range=500  # G25\n"));
	CHECK(padmap_save("# mine\n2DC8:310A X=Y  # 8BitDo\n1111:2222 A=B\n", db, 0x2dc8, 0x310a, "8BitDo", NULL, out, sizeof out) && !strcmp(out, "# mine\n1111:2222 A=B\n"));
	CHECK(padmap_save("# mine\n2DC8:310A X=Y kind=arcade\n", db, 0x2dc8, 0x310a, "8BitDo", NULL, out, sizeof out) && !strcmp(out, "# mine\n2DC8:310A  kind=arcade  # 8BitDo\n"));
	CHECK(padmap_wheel("", db, 0x046d, 0xc299, "G25", 500, 75, out, sizeof out) && strstr(out, "\n046D:C299  HOME=- X=RX kind=wheel Z=-RT range=500 spring=75  # G25\n"));
	CHECK(padmap_wheel("1111:2222 A=B\n046D:C299  A=B range=500 spring=75  # G25\n", db, 0x046d, 0xc299, "G25", 200, 0, out, sizeof out) && !strcmp(out, "1111:2222 A=B\n046D:C299  A=B range=200 spring=0  # G25\n"));
	CHECK(padmap_line(strstr(out, "046D"), 0x046d, 0xc299, &w.map) && w.map.range == 200 && w.map.spring == 0 && w.map.btn[0] == 1);
	CHECK(!padmap_save("# mine\n1111:2222 A=B\n", db, 0x2dc8, 0x310a, "8BitDo", b, out, 30));

	/* the first player's pad is unplugged: who is left becomes player 1; a second player in the middle of a game only when it does not come back */
	const bool O[4] = { 0 }, B[4] = { 0, 1 }, D[4] = { 0, 0, 0, 1 }, BD[4] = { 0, 1, 0, 1 }, AB[4] = { 1, 1 }; int ms;
	CHECK(pad_first(B, O, 4, false, 0, &ms) == 1 && !ms && pad_first(D, O, 4, true, 0, &ms) == 3 && !ms && pad_first(B, B, 4, false, 0, &ms) == 1 && !ms);
	CHECK(pad_first(O, O, 4, false, 0, &ms) == -1 && pad_first(BD, O, 4, false, 9999, &ms) == -1 && pad_first(AB, O, 4, false, 9999, &ms) == -1);
	CHECK(pad_first(B, B, 4, true, 1000, &ms) == 1 && ms == PAD_BACK_MS - 1000 && pad_first(B, B, 4, true, PAD_BACK_MS, &ms) == 1 && !ms && pad_first(B, D, 4, true, 0, &ms) == 1 && !ms);

	pad_t t = { .name = "Touchpad" }; set(t.key, BTN_TOUCH); set(t.key, BTN_SOUTH); set(t.abs, ABS_X); CHECK(!pad_is_pad(&t));
	pad_t m = { .name = "Mouse" }; set(m.key, BTN_LEFT); CHECK(!pad_is_pad(&m));
	CHECK(key_usage(KEY_A) == 4 && key_usage(KEY_Z) == 29 && key_usage(KEY_1) == 0x1E && key_usage(KEY_ENTER) == 0x28 && key_usage(KEY_F12) == 0x45 && key_usage(KEY_UP) == 0x52 && key_usage(KEY_LEFTSHIFT) == 0xE1 && key_usage(KEY_RIGHTMETA) == 0xE7 && key_usage(KEY_KPENTER) == 0x58 && key_usage(KEY_102ND) == 0x64 && !key_usage(KEY_PLAYPAUSE));
	CHECK(key_text(4, 0) == 'a' && key_text(4, PAPP_MOD_RSHIFT) == 'A' && key_text(0x1E, PAPP_MOD_LSHIFT) == '!' && key_text(0x38, 0) == '/' && !key_text(0x3A, 0));
	printf("%d failed\n", bad);
	return bad != 0;
}
