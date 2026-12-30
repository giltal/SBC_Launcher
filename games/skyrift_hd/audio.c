/* Skyrift HD: sound, all made here, 48 kHz stereo: the ship, one-shot effects, an echo, and music. */
#include "sr.h"

#define SR 48000
#define NV 20
typedef struct { int left, delay, total, wave; float ph, f, fmul, vol, lp, pan; } voice_t;
static voice_t s_v[NV]; static papp_mutex_t *s_lock; static papp_audio_stream_t *s_out; static papp_thread_t *s_th; static volatile bool s_quit;
static volatile float s_f = 70, s_vol, s_boost, s_wind, s_scr, s_echo; static volatile int s_scene; bool g_sound_on = true, g_music_on = true;

void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms)
{
    if (!s_out) return;
    papp_mutex_lock(s_lock); int b = 0; for (int i = 0; i < NV; i++) { if (!s_v[i].left) { b = i; break; } if (s_v[i].left < s_v[b].left) b = i; }
    voice_t *v = &s_v[b]; int n = SR / 1000 * ms; *v = (voice_t){ .total = n > 0 ? n : 1, .delay = SR / 1000 * delay_ms, .wave = wave, .f = f0, .vol = vol, .pan = 0.35f * (frnd() - 0.5f) }; v->left = v->total; v->fmul = powf(f1 / f0, 1.f / (float)v->total); papp_mutex_unlock(s_lock);
}
void sfx(float f0, float f1, int ms, int wave, float vol) { sfx_at(f0, f1, ms, wave, vol, 0); }

/* ── music: 16 steps a bar, 8 bars of chords; 138 beats a minute in a race, 104 on the title screen. A bass that pumps under the drum, a broken chord, a wide pad, a tune every second round ── */
static const int8_t k_root[2][8] = { { 41, 41, 37, 37, 44, 44, 39, 39 }, { 38, 38, 45, 45, 41, 41, 43, 36 } }, k_maj[2][8] = { { 0, 0, 1, 1, 1, 1, 1, 1 }, { 0, 0, 0, 0, 1, 1, 0, 1 } }, k_arp[16] = { 0, 7, 12, 15, 7, 12, 19, 12, 0, 7, 12, 15, 19, 15, 12, 7 }, k_bass[16] = { 0, -1, 0, 12, -1, 0, -1, 0, 0, -1, 12, 0, -1, 0, 7, 10 };
static const int8_t k_lead[4][16] = { { 24, -1, -1, 27, -1, -1, 31, -1, -1, -1, 29, -1, 27, -1, 26, -1 }, { 24, -1, -1, 22, -1, -1, 19, -1, -1, -1, -1, -1, 19, 22, 24, -1 }, { 31, -1, -1, 34, -1, -1, 36, -1, -1, -1, 34, -1, 31, -1, 29, -1 }, { 27, -1, -1, 29, -1, -1, 24, -1, -1, -1, -1, -1, -1, -1, -1, -1 } };
static float hz(int n) { return 440.f * powf(2.f, (float)(n - 69) / 12.f); }
typedef struct { int pos, step; float bass, bas2, barp, lead, lea2, benv, aenv, lenv, blp, blp2, alp, kick, kph, clap, hat, ohat, hlp, p[6], pf[6], plp, plr, bf, af, lf, lfo; } mus_t;
static float saw(float *ph, float f) { *ph += f / SR; if (*ph >= 1) *ph -= 1; return 2 * *ph - 1; }
static void music(mus_t *m, float nz, float *l, float *r, bool race)
{
    int len = (int)(SR * 60.f / (race ? 138.f : 104.f) / 4.f); const int song = g_track_i & 1;
    if (m->pos <= 0) {
        int s = m->step & 15, bar = m->step >> 4 & 7, root = k_root[song][bar], part = m->step >> 7 & 3, th = k_maj[song][bar] ? 4 : 3; m->pos = len + ((m->step & 1) ? -1 : 1) * (race ? 0 : len / 12); m->step++;
        if (k_bass[s] >= 0 && (race || (s & 3) == 0)) { m->bf = hz(root - 12 + k_bass[s]); m->benv = 1; } int a = k_arp[(s + bar * 2) & 15]; if (a == 15) a = 12 + th; m->af = hz(root + 12 + a); m->aenv = race || (s & 1) == 0 ? 1.f : 0.3f; if (part & 1 || !race) { int n = k_lead[(bar & 1) + (part & 2)][s]; if (n >= 0 && (race || (s & 3) == 0)) { if (n % 12 == 3) n += th - 3; m->lf = hz(root + n); m->lenv = 1; } }
        if (race && (s & 3) == 0 && !(part == 3 && bar == 7 && s > 7)) { m->kick = 1; m->kph = 0; } if (!race && (s == 0 || s == 10)) { m->kick = 0.8f; m->kph = 0; } if ((s & 7) == 4) m->clap = race ? 1 : 0.5f; m->hat = (s & 1) ? 0.45f : 0.7f; if ((s & 3) == 2) m->ohat = race ? 1 : 0.4f; if (s == 0) { const int c[3] = { 0, th, 7 }; for (int i = 0; i < 6; i++) m->pf[i] = hz(root + 12 + c[i % 3] + (i == 4 ? 12 : 0)) * (i < 3 ? 0.9965f : 1.0035f); }
    }
    m->pos--; float duck = 1 - 0.72f * m->kick; float b = saw(&m->bass, m->bf) + saw(&m->bas2, m->bf * 1.006f); m->blp += (b - m->blp) * (0.015f + 0.14f * m->benv * m->benv); m->blp2 += (m->blp - m->blp2) * 0.25f; float a = saw(&m->barp, m->af) > 0.3f ? 1.f : -1.f; m->lfo += 0.11f / SR; if (m->lfo >= 1) m->lfo -= 1; float sw = 0.5f + 0.5f * sinf(PI2 * m->lfo); m->alp += (a - m->alp) * (0.03f + 0.10f * sw + 0.20f * m->aenv); float ld = m->lenv > 0.001f ? 0.5f * (saw(&m->lead, m->lf) + saw(&m->lea2, m->lf * 1.0055f)) : 0, pl = 0, pr = 0; for (int i = 0; i < 6; i++) { float q = saw(&m->p[i], m->pf[i]); if (i < 3) pl += q; else pr += q; } float cut = 0.02f + 0.05f * sw; m->plp += (pl - m->plp) * cut; m->plr += (pr - m->plr) * cut;
    m->kph += (46 + 170 * m->kick * m->kick * m->kick * m->kick) / SR; float k = sinf(PI2 * m->kph) * fminf(1, m->kick * 1.6f), sn = m->clap * nz * 0.8f, h = nz - m->hlp; m->hlp += h * 0.7f;
    m->benv *= 0.99982f; m->aenv *= 0.99968f; m->lenv *= 0.99992f; m->kick *= 0.99980f; m->clap *= 0.99950f; m->hat *= 0.9984f; m->ohat *= 0.99965f;
    float c = 0.44f * m->blp2 * duck * (0.35f + 0.65f * m->benv) + 0.85f * k + 0.20f * sn, ar = 0.15f * m->alp * m->aenv * duck, side = (float)(m->step & 3) / 3.f * 0.7f + 0.15f, hh = 0.075f * h * (m->hat + m->ohat), L = 0.13f * ld * m->lenv; *l = c + ar * side + 0.075f * m->plp * duck + hh * 0.8f + L; *r = c + ar * (1 - side) + 0.075f * m->plr * duck + hh + L * 0.75f;
}
static int run(void *arg)
{
    (void)arg; static int16_t out[512]; static float echo[2][SR]; int ep = 0; float ph[4] = { 0 }, f = 70, vol = 0, bo = 0, wi = 0, sc = 0, l1 = 0, l2 = 0, l3 = 0, l4 = 0, e1 = 0, e2 = 0, mv = 0, ek = 0, damp[2] = { 0 }; uint32_t s = 77777; static mus_t m; m.step = 0; int scene = -1;
    while (!s_quit && !papp_exit_requested()) {
        papp_mutex_lock(s_lock); float tf = s_f, tv = s_scene == 2 ? 0 : s_vol, tb = s_scene == 2 ? 0 : s_boost, tw = s_scene == 2 ? 0 : s_wind, ts = s_scene == 2 ? 0 : s_scr, te = s_echo, tm = g_music_on ? (s_scene == 1 ? 0.42f : s_scene == 2 ? 0.16f : 0.50f) : 0; bool race = s_scene != 0; if ((s_scene != 0) != (scene != 0) || scene < 0) { m.step = 0; m.pos = 0; } scene = s_scene;
        for (int i = 0; i < 256; i++) {
            f += (tf - f) * 0.0006f; vol += (tv - vol) * 0.001f; bo += (tb - bo) * 0.0012f; wi += (tw - wi) * 0.0008f; sc += (ts - sc) * 0.003f; mv += (tm - mv) * 0.0003f; ek += (te - ek) * 0.0002f; s = s * 1664525u + 1013904223u; float nz = (float)(int32_t)s * (1.f / 2147483648.f);
            /* the ship: the original's saw with its fifth, a second one beside it, through a filter that opens with speed; a thin whine above; boost, air and the wall are noise */
            float e = saw(&ph[0], f) + saw(&ph[1], f * 1.006f) * 0.8f + 0.6f * saw(&ph[2], f * 1.5f); e1 += (e - e1) * clampf(f * 0.0006f, 0.03f, 0.35f); e2 += (e1 - e2) * 0.4f; ph[3] += f * 6.02f / SR; if (ph[3] >= 1) ph[3] -= 1; l1 += (nz - l1) * 0.045f; l2 += (l1 - l2) * 0.045f; l3 += (nz - l3) * 0.22f; l4 += (l3 - l4) * 0.22f;
            float c = e2 * vol * 0.62f + sinf(PI2 * ph[3]) * vol * 0.10f + l2 * bo * 14 + (l3 - l4) * bo * 1.6f + (l3 - l4) * wi * 0.55f + (nz - l3) * sc * 0.55f * (0.7f + 0.3f * sinf(PI2 * ph[0])), L = c, R = c;
            for (int k = 0; k < NV; k++) {
                voice_t *v = &s_v[k]; if (!v->left) continue; if (v->delay) { v->delay--; continue; } float en = (float)v->left / (float)v->total, at = clampf((float)(v->total - v->left) / 90.f, 0, 1), x; en = en * en * at;
                switch (v->wave) { case WAVE_SQUARE: x = v->ph < 0.5f ? 1 : -1; v->lp += (x - v->lp) * 0.35f; x = v->lp; break; case WAVE_TRI: x = v->ph < 0.5f ? 4 * v->ph - 1 : 3 - 4 * v->ph; x += 0.35f * sinf(PI2 * 2 * v->ph); break; case WAVE_SAW: x = 2 * v->ph - 1; v->lp += (x - v->lp) * 0.30f; x = v->lp; break; case WAVE_NOISE: default: v->lp += (nz - v->lp) * clampf(v->f * (PI2 / SR) * 3, 0.01f, 1); x = v->lp * 2; break; }
                x *= v->vol * en * 1.25f; L += x * (1 - v->pan); R += x * (1 + v->pan); v->ph += v->f / SR; if (v->ph >= 1) v->ph -= 1; v->f *= v->fmul; v->left--;
            }
            int a = (ep + SR - 6211) % SR, b = (ep + SR - 8677) % SR; float el = echo[1][a], er = echo[0][b]; damp[0] += (el - damp[0]) * 0.4f; damp[1] += (er - damp[1]) * 0.4f; echo[0][ep] = L + damp[0] * 0.55f; echo[1][ep] = R + damp[1] * 0.55f; if (++ep == SR) ep = 0; L += damp[0] * ek; R += damp[1] * ek;
            if (mv > 0.002f) { float ml, mr; music(&m, nz, &ml, &mr, race); L += ml * mv; R += mr * mv; }
            L = L / (1 + 0.45f * fabsf(L)); R = R / (1 + 0.45f * fabsf(R)); bool on = g_sound_on; out[2 * i] = on ? (int16_t)(clampf(L, -1, 1) * 28000) : 0; out[2 * i + 1] = on ? (int16_t)(clampf(R, -1, 1) * 28000) : 0;
        }
        papp_mutex_unlock(s_lock); papp_audio_write(s_out, out, 256, 100);
    }
    return 0;
}
bool audio_start(void)
{
    s_lock = papp_mutex_create(false); papp_audio_cfg_t c = { .rate = SR, .channels = 2, .format = PAPP_AUDIO_S16, .latency_ms = 50 }; s_out = s_lock ? papp_audio_open(&c) : NULL; papp_thread_cfg_t t = { .name = "sky_audio", .stack_size = 32768, .prio = PAPP_PRIO_HIGH, .core = 1 };
    s_quit = false; s_th = s_out ? papp_thread_create(run, NULL, &t) : NULL; if (!s_th && s_out) { papp_audio_close(s_out); s_out = NULL; } return s_th != NULL;
}
void audio_stop(void) { if (s_th) { s_quit = true; papp_thread_join(s_th, 1000, NULL); papp_audio_close(s_out); s_out = NULL; s_th = NULL; } if (s_lock) { papp_mutex_destroy(s_lock); s_lock = NULL; } }
void audio_ship(float f, float vol, float boost, float wind, float scrape) { s_f = f; s_vol = vol; s_boost = boost; s_wind = wind; s_scr = scrape; }
void audio_scene(int what) { s_echo = 0.16f + (what == 1 ? 0.24f * tunnel_k(g_ship[g_watch].u) : 0); s_scene = what; }
