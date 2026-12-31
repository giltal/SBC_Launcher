/* core/alsa.c on sound cards that are only made up: the sound goes to the HDMI socket with the TV.
 * cc -Itests/host/hwfake -Icore -Iabi tests/host/sound_test.c -o sound_out && ./sound_out */
#include "../../core/alsa.c"
#include <errno.h>
#include <stdarg.h>
profile_t g_profile; static int bad, lines, open_now; static const char *tv; static char now[64]; static bool rate_ok = true;
#define CHECK(what, ok) do { bool o_ = ok; printf("%s %s\n", o_ ? "PASS" : "FAIL", what); bad += !o_; } while (0)
void logf_(const char *f, ...) { va_list a; va_start(a, f); printf("  "); vprintf(f, a); va_end(a); putchar('\n'); lines++; }
struct pcm { int x; } s_card;
int snd_lib_error_set_handler(void (*f)(const char *, int, const char *, int, const char *, ...)) { (void)f; return 0; } const char *snd_strerror(int e) { return e == -524 ? "Unknown error 524" : strerror(-e); }
int snd_pcm_open(snd_pcm_t **p, const char *n, int a, int b) { (void)a; (void)b; if (strcmp(n, tv)) return -524; snprintf(now, sizeof now, "%s", n); *p = &s_card; open_now++; return 0; }      /* 524: what a Raspberry Pi's empty socket says */
int snd_pcm_close(snd_pcm_t *p) { (void)p; open_now--; return 0; } int snd_pcm_drop(snd_pcm_t *p) { (void)p; return 0; } int snd_pcm_recover(snd_pcm_t *p, int e, int s) { (void)p; (void)s; return e; }
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *p, const void *d, snd_pcm_uframes_t n) { (void)p; (void)d; return strcmp(now, tv) ? -ENODEV : (long)n; }
int snd_pcm_hw_params_any(snd_pcm_t *p, snd_pcm_hw_params_t *h) { (void)p; (void)h; return 0; } int snd_pcm_hw_params_set_access(snd_pcm_t *p, snd_pcm_hw_params_t *h, int a) { (void)p; (void)h; (void)a; return 0; }
int snd_pcm_hw_params_set_format(snd_pcm_t *p, snd_pcm_hw_params_t *h, int a) { (void)p; (void)h; (void)a; return 0; } int snd_pcm_hw_params_set_channels(snd_pcm_t *p, snd_pcm_hw_params_t *h, unsigned a) { (void)p; (void)h; (void)a; return 0; }
int snd_pcm_hw_params_set_rate(snd_pcm_t *p, snd_pcm_hw_params_t *h, unsigned a, int b) { (void)p; (void)h; (void)a; (void)b; return rate_ok ? 0 : -EINVAL; } int snd_pcm_hw_params_set_period_size_near(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_uframes_t *a, int *b) { (void)p; (void)h; (void)a; (void)b; return 0; }
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_uframes_t *a) { (void)p; (void)h; (void)a; return 0; } int snd_pcm_hw_params(snd_pcm_t *p, snd_pcm_hw_params_t *h) { (void)p; (void)h; return 0; }
int snd_pcm_sw_params_current(snd_pcm_t *p, snd_pcm_sw_params_t *h) { (void)p; (void)h; return 0; } int snd_pcm_sw_params_set_start_threshold(snd_pcm_t *p, snd_pcm_sw_params_t *h, snd_pcm_uframes_t a) { (void)p; (void)h; (void)a; return 0; }
int snd_pcm_sw_params_set_avail_min(snd_pcm_t *p, snd_pcm_sw_params_t *h, snd_pcm_uframes_t a) { (void)p; (void)h; (void)a; return 0; } int snd_pcm_sw_params(snd_pcm_t *p, snd_pcm_sw_params_t *h) { (void)p; (void)h; return 0; }
int main(void)
{
	const audio_out_t *a = &audio_alsa; static int16_t f[AUDIO_BLOCK * 2]; const char *one = "hdmi:CARD=vc4hdmi0,DEV=0", *two = "hdmi:CARD=vc4hdmi1,DEV=0";
	snprintf(g_profile.sound, sizeof g_profile.sound, "%s %s", one, two);
	tv = one; CHECK("the TV is in the first socket", !a->open() && !strcmp(now, one) && !a->write(f)); a->close();
	tv = two; CHECK("the TV is in the second socket", !a->open() && !strcmp(now, two) && !a->write(f));
	tv = one; CHECK("it is moved while there is sound", a->write(f) < 0 && (a->close(), !a->open()) && !strcmp(now, one)); a->close();
	tv = "none"; lines = 0; CHECK("no TV: said once", a->open() < 0 && a->open() < 0 && lines == 1);
	tv = two; rate_ok = false; CHECK("a card that cannot do it is closed again", a->open() < 0 && !open_now); rate_ok = true;
	snprintf(g_profile.sound, sizeof g_profile.sound, "%s", two); CHECK("a profile with one name", !a->open() && open_now == 1); a->close();
	printf(bad ? "%d failed\n" : "all passed\n", bad); return bad != 0;
}
