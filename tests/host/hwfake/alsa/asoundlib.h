/* As much of alsa-lib's header as core/alsa.c uses, for tests/host/sound_test.c */
#pragma once
#include <stdint.h>
typedef struct pcm snd_pcm_t; typedef struct { int x; } snd_pcm_hw_params_t, snd_pcm_sw_params_t; typedef unsigned long snd_pcm_uframes_t; typedef long snd_pcm_sframes_t;
enum { SND_PCM_STREAM_PLAYBACK, SND_PCM_ACCESS_RW_INTERLEAVED = 3, SND_PCM_FORMAT_S16_LE = 2 };
#define snd_pcm_hw_params_alloca(p) (*(p) = &(snd_pcm_hw_params_t){ 0 })
#define snd_pcm_sw_params_alloca(p) (*(p) = &(snd_pcm_sw_params_t){ 0 })
int snd_lib_error_set_handler(void (*)(const char *, int, const char *, int, const char *, ...)); const char *snd_strerror(int);
int snd_pcm_open(snd_pcm_t **, const char *, int, int), snd_pcm_close(snd_pcm_t *), snd_pcm_drop(snd_pcm_t *), snd_pcm_recover(snd_pcm_t *, int, int); snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *, const void *, snd_pcm_uframes_t);
int snd_pcm_hw_params_any(snd_pcm_t *, snd_pcm_hw_params_t *), snd_pcm_hw_params_set_access(snd_pcm_t *, snd_pcm_hw_params_t *, int), snd_pcm_hw_params_set_format(snd_pcm_t *, snd_pcm_hw_params_t *, int), snd_pcm_hw_params_set_channels(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned),
	snd_pcm_hw_params_set_rate(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned, int), snd_pcm_hw_params_set_period_size_near(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *, int *), snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *), snd_pcm_hw_params(snd_pcm_t *, snd_pcm_hw_params_t *),
	snd_pcm_sw_params_current(snd_pcm_t *, snd_pcm_sw_params_t *), snd_pcm_sw_params_set_start_threshold(snd_pcm_t *, snd_pcm_sw_params_t *, snd_pcm_uframes_t), snd_pcm_sw_params_set_avail_min(snd_pcm_t *, snd_pcm_sw_params_t *, snd_pcm_uframes_t), snd_pcm_sw_params(snd_pcm_t *, snd_pcm_sw_params_t *);
