/* Doom from the P4 source, unchanged: two things are put right from outside, by renaming functions at build time.
 *
 * Music: papp_i_sound.c keeps the player's pointer in an int, which holds only half of a 64-bit one. Built with
 * -Dopl_synth_player=v1_doom_player it talks to the table below: small numbers outside, pointers inside.
 *
 * Time: d_client.c waits for the next tick by asking for the time without a pause, a whole core for nothing.
 * Built with -DI_GetTime=v1_doom_time it sleeps when it asks again within the same tick. */
#include <stddef.h>
#include <stdint.h>
#include <oplplayer.h>

int I_GetTime(void);
void I_uSleep(unsigned long us);
int v1_doom_time(void)
{
	static int last, again; int t = I_GetTime();
	if (t != last) again = 0;
	else if (++again > 3) { I_uSleep(1000); t = I_GetTime(); }
	return last = t;
}

enum { SONGS = 16 };
static const void *s_song[SONGS];                              /* handle 1 = s_song[0]; 0 = no song */
static const void *of(const void *h) { uintptr_t i = (uintptr_t)h; return i && i <= SONGS ? s_song[i - 1] : NULL; }

static const char *name(void) { return opl_synth_player.name(); }
static int  init(int rate) { return opl_synth_player.init(rate); }
static void shutdown_(void) { opl_synth_player.shutdown(); }
static void setvolume(int v) { opl_synth_player.setvolume(v); }
static void pause_(void) { opl_synth_player.pause(); }
static void resume(void) { opl_synth_player.resume(); }
static void stop(void) { opl_synth_player.stop(); }
static const void *registersong(const void *data, unsigned len)
{
	for (uintptr_t i = 0; i < SONGS; i++)
		if (!s_song[i]) return (s_song[i] = opl_synth_player.registersong(data, len)) ? (const void *)(i + 1) : NULL;
	return NULL;
}
static void unregistersong(const void *h)
{
	const void *s = of(h);
	if (s) { opl_synth_player.unregistersong(s); s_song[(uintptr_t)h - 1] = NULL; }
}
static void play(const void *h, int looping) { const void *s = of(h); if (s) opl_synth_player.play(s, looping); }
static void render(void *dest, unsigned n) { opl_synth_player.render(dest, n); }

const music_player_t v1_doom_player = { .name = name, .init = init, .shutdown = shutdown_, .setvolume = setvolume, .pause = pause_, .resume = resume,
	.registersong = registersong, .unregistersong = unregistersong, .play = play, .stop = stop, .render = render };
