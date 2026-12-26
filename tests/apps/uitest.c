/* uitest: the UI interface apart from the file picker (that is browse_test's).
 *   uitest menu | message | volume | open <target> [arg] | back <target> <arg> | wifi | store <id> | read <file> | hold */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "papp/papp.h"
PAPP_MANIFEST(.id = "test.ui", .name = "UI test", .version = PAPP_APP_VERSION, .flags = PAPP_MF_HIDDEN);

int main(int argc, char **argv)
{
	const char *m = argc > 1 ? argv[1] : "", *a = argc > 2 ? argv[2] : "", *b = argc > 3 ? argv[3] : NULL;
	const papp_if_ui_t *ui = papp_if_ui();
	papp_surface_cfg_t c = { .width = 320, .height = 240, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 2 };
	papp_log("args %d %s\n", argc - 1, m);
	if (!strcmp(m, "read")) {
		struct stat st; int r = stat(a, &st); FILE *f = fopen(a, "rb"); unsigned sum = 0, n = 0; int ch;
		for (int k = 0; f && k < 2; k++) { if (k) { fclose(f); f = fopen(a, "rb"); } sum = n = 0; while (f && (ch = fgetc(f)) != EOF) { sum = sum * 31 + ch; n++; } }
		papp_log("read %u sum %u stat %d size %ld\n", n, sum, r, r ? -1L : (long)st.st_size); return !f;
	}
	if (!strcmp(m, "open") || !strcmp(m, "back")) {
		int r = *m == 'o' ? ui->open_app(a, b) : ui->open_app_return(a, b, "returned"), r2 = r ? 1 : ui->open_app(a, b);
		papp_log("open %d again %d\n", r, r2); return r ? 3 : PAPP_EXIT_OPEN_APP;
	}
	if (!strcmp(m, "wifi")) { papp_log("wifi %d store %d %d\n", ui->wifi(), ui->open_store(""), ui->open_store("../x")); return 0; }
	if (!strcmp(m, "store")) { int r = ui->open_store(a); papp_log("store %d\n", r); return r ? 3 : PAPP_EXIT_OPEN_APP; }
	papp_surface_t *s = papp_disp_surface_create(&c); int stride; uint16_t *p = papp_disp_lock(s, &stride);
	for (int i = 0; i < 240 * stride; i++) p[i] = 0xF800;
	papp_disp_present(s);
	static const char *const it[] = { "Continue", "Save state", "Load state", "Video", "Sound", "Keys", "Quit", "eighth" };
	if (!strcmp(m, "menu")) { papp_log("menu %d\n", ui->menu("Paused", it, 8, 2)); papp_log("menu %d\n", ui->menu("Second", it, 2, 9)); }
	if (!strcmp(m, "message")) { static char t[3000]; for (int i = 0; i < 160; i++) sprintf(t + strlen(t), "line %d\n", i); ui->message("Long", t); ui->message("Short", "One \xff\xc3 line"); papp_log("message done\n"); }
	if (!strcmp(m, "volume")) papp_log("volume %d\n", ui->volume());
	papp_gamepad_t g; papp_input_event_t e; int ev = 0; papp_input_gamepad(0, &g); while (papp_input_poll_event(&e)) ev++;
	papp_log("held %x events %d\n", (unsigned)g.buttons, ev);
	if (!strcmp(m, "hold")) while (!papp_exit_requested()) papp_delay_ms(10);
	return 0;
}
