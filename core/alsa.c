/* Sound output through ALSA: 48 kHz stereo, 30 ms of buffer. */
#include "core.h"
#include <alsa/asoundlib.h>

static snd_pcm_t *s_pcm;
static void quiet(const char *f, int l, const char *fn, int e, const char *fmt, ...) { (void)f; (void)l; (void)fn; (void)e; (void)fmt; }

static int open_one(const char *name)
{
	int e;
	snd_pcm_hw_params_t *h; snd_pcm_sw_params_t *s; snd_pcm_uframes_t per = AUDIO_BLOCK, buf = AUDIO_BLOCK * 6;
	snd_lib_error_set_handler(quiet);
	snd_pcm_hw_params_alloca(&h); snd_pcm_sw_params_alloca(&s);
	if ((e = snd_pcm_open(&s_pcm, name, SND_PCM_STREAM_PLAYBACK, 0)) < 0) { s_pcm = NULL; goto bad; }
	if ((e = snd_pcm_hw_params_any(s_pcm, h)) < 0 || (e = snd_pcm_hw_params_set_access(s_pcm, h, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 ||
	    (e = snd_pcm_hw_params_set_format(s_pcm, h, SND_PCM_FORMAT_S16_LE)) < 0 || (e = snd_pcm_hw_params_set_channels(s_pcm, h, 2)) < 0 ||
	    (e = snd_pcm_hw_params_set_rate(s_pcm, h, AUDIO_RATE, 0)) < 0 || (e = snd_pcm_hw_params_set_period_size_near(s_pcm, h, &per, NULL)) < 0 ||
	    (e = snd_pcm_hw_params_set_buffer_size_near(s_pcm, h, &buf)) < 0 || (e = snd_pcm_hw_params(s_pcm, h)) < 0) goto bad;
	if ((e = snd_pcm_sw_params_current(s_pcm, s)) < 0 || (e = snd_pcm_sw_params_set_start_threshold(s_pcm, s, buf - per)) < 0 ||
	    (e = snd_pcm_sw_params_set_avail_min(s_pcm, s, per)) < 0 || (e = snd_pcm_sw_params(s_pcm, s)) < 0) goto bad;
	logf_("sound: %s, period %lu, buffer %lu frames", name, per, buf);
	return 0;
bad:	if (s_pcm) snd_pcm_close(s_pcm);
	s_pcm = NULL;
	return e;
}
/* The profile may name several, with spaces between: the first that opens. A Raspberry Pi has two HDMI sockets, and only the one with the TV takes sound */
static int open_(void)
{
	static int said; char all[sizeof g_profile.sound], *rest = all; int e = -ENODEV;
	snprintf(all, sizeof all, "%s", g_profile.sound);
	for (char *n; (n = strsep(&rest, " "));) if (*n && (e = open_one(n)) == 0) { said = 0; return 0; }
	if (!said++) logf_("sound: %s: %s", g_profile.sound, snd_strerror(e));
	return -1;
}
/* How often the sound broke off because we came late; -1 = the device is no use any more */
static int write_(const int16_t *f)
{
	int late = 0;
	for (int n = AUDIO_BLOCK, tries = 0; n > 0;) {
		snd_pcm_sframes_t r = snd_pcm_writei(s_pcm, f, n);
		if (r > 0) { f += r * 2; n -= r; continue; }
		if (r == -EPIPE) late++;
		if (++tries > 3 || (r < 0 && snd_pcm_recover(s_pcm, r, 1) < 0)) return -1;
	}
	return late;
}
static void close_(void) { if (s_pcm) { snd_pcm_drop(s_pcm); snd_pcm_close(s_pcm); s_pcm = NULL; } }
const audio_out_t audio_alsa = { "alsa", open_, write_, close_ };
