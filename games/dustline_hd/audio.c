/* Dustline HD: sound, all made here, 48 kHz stereo: the engine, tyres, wind, one-shot effects, an echo, and music. */
#include "dl.h"

#define SR 48000
#define NV 20
float g_pop;                                           /* 1 when the exhaust popped, for its flame */
typedef struct { int left, delay, total, wave; float ph, f, fmul, vol, lp, pan; } voice_t;
static voice_t s_v[NV]; static papp_mutex_t *s_lock; static papp_audio_stream_t *s_out; static papp_thread_t *s_th; static volatile bool s_quit;
static volatile float s_rpm = 900, s_gas, s_skid, s_grit, s_wind, s_lvl; static volatile int s_scene; bool g_sound_on = true, g_music_on = true;

void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms)
{
    if (!s_out) return;
    papp_mutex_lock(s_lock); int b = 0; for (int i = 0; i < NV; i++) { if (!s_v[i].left) { b = i; break; } if (s_v[i].left < s_v[b].left) b = i; }
    voice_t *v = &s_v[b]; int n = SR / 1000 * ms; *v = (voice_t){ .total = n > 0 ? n : 1, .delay = SR / 1000 * delay_ms, .wave = wave, .f = f0, .vol = vol, .pan = 0.35f * (frnd() - 0.5f) }; v->left = v->total; v->fmul = powf(f1 / f0, 1.f / (float)v->total); papp_mutex_unlock(s_lock);
}
void sfx(float f0, float f1, int ms, int wave, float vol) { sfx_at(f0, f1, ms, wave, vol, 0); }

/* ── music: 16 steps a bar, 8 bars; bass, a broken chord, a pad, drums ── */
static const int8_t k_root[8] = { 40, 40, 43, 38, 40, 45, 36, 38 }, k_arp[8] = { 0, 12, 7, 15, 12, 19, 15, 10 }, k_lead[2][16] = { { 24, -1, -1, 27, -1, -1, 31, -1, 29, -1, 27, -1, 24, -1, -1, -1 }, { 31, -1, -1, 29, -1, -1, 27, -1, 26, -1, -1, -1, 24, -1, 22, -1 } };
static float hz(int n) { return 440.f * powf(2.f, (float)(n - 69) / 12.f); }
typedef struct { int pos, step; float bass, barp, lead, benv, aenv, lenv, blp, blp2, alp, kick, kph, snare, hat, hlp, p[4], pf[4], plp, bf, af, lf; } mus_t;
static float saw(float *ph, float f) { *ph += f / SR; if (*ph >= 1) *ph -= 1; return 2 * *ph - 1; }
static void music(mus_t *m, float nz, float *l, float *r, float race)
{
    int len = (int)(SR * 60.f / (race > 0.5f ? 126.f : 100.f) / 4.f);
    if (m->pos <= 0) {
        int s = m->step & 15, bar = m->step >> 4 & 7, root = k_root[bar], part = m->step >> 7 & 3; m->pos = len; m->step++;
        if ((s & 1) == 0 || s == 7 || s == 15) { m->bf = hz(root - 12 + (s == 14 ? 12 : s == 6 ? 7 : 0)); m->benv = 1; } m->af = hz(root + 12 + k_arp[(s + (bar & 1) * 3) & 7]); m->aenv = 1; if (part & 1) { int n = k_lead[bar & 1][s]; if (n >= 0) { m->lf = hz(root + n); m->lenv = 1; } }
        if ((s & 3) == 0) { m->kick = 1; m->kph = 0; } if ((s & 7) == 4) m->snare = 1; m->hat = (s & 3) == 2 ? 1 : 0.45f; if (s == 0) { const int c[4] = { 0, 3, 7, 10 }; bool maj = root == 43 || root == 38 || root == 36; for (int i = 0; i < 4; i++) m->pf[i] = hz(root + 12 + c[i] + (maj && i == 1 ? 1 : 0)); }
    }
    m->pos--; float duck = 1 - 0.65f * m->kick; float b = saw(&m->bass, m->bf); m->blp += (b - m->blp) * (0.02f + 0.16f * m->benv * m->benv); m->blp2 += (m->blp - m->blp2) * 0.22f; float a = saw(&m->barp, m->af) > 0 ? 1.f : -1.f; m->alp += (a - m->alp) * (0.05f + 0.22f * m->aenv); float ld = m->lenv > 0.001f ? saw(&m->lead, m->lf) : 0, pd = 0; for (int i = 0; i < 4; i++) pd += saw(&m->p[i], m->pf[i] * (1.f + 0.0016f * (float)(i - 1))); m->plp += (pd - m->plp) * 0.035f;
    m->kph += (44 + 130 * m->kick * m->kick * m->kick) / SR; float k = sinf(PI2 * m->kph) * m->kick, sn = m->snare * (nz * 0.7f + 0.3f * sinf((float)m->pos * 0.026f)), h = nz - m->hlp; m->hlp += h * 0.6f;
    m->benv *= 0.99985f; m->aenv *= 0.99972f; m->lenv *= 0.99990f; m->kick *= 0.99976f; m->snare *= 0.99955f; m->hat *= 0.9988f;
    float c = 0.62f * m->blp2 * duck * (0.4f + 0.6f * m->benv) + 0.75f * k + 0.24f * sn, ar = 0.16f * m->alp * m->aenv * duck, side = (float)(m->step & 1) * 0.6f + 0.2f, p = 0.055f * m->plp * duck, hh = 0.10f * h * m->hat, L = 0.10f * ld * m->lenv; *l = c + ar * side + p + hh * 0.7f + L; *r = c + ar * (1 - side) + p * 0.9f + hh + L * 0.8f;
}
static int run(void *arg)
{
    (void)arg; static int16_t out[512]; static float echo[2][SR]; int ep = 0; float ph[5] = { 0 }, rpm = 900, gas = 0, lvl = 0, skid = 0, grit = 0, wind = 0, e1 = 0, e2 = 0, tb = 0, l1 = 0, l2 = 0, l3 = 0, g1 = 0, g2 = 0, b1 = 0, b2 = 0, thud = 0, jit = 0, mv = 0, race = 0, damp[2] = { 0 }; const float ek = 0.13f; uint32_t s = 77777; static mus_t m; m.step = 0;
    while (!s_quit && !papp_exit_requested()) {
        papp_mutex_lock(s_lock); int sc = s_scene; float tm = g_music_on ? (sc == 1 ? 0.16f : 0.34f) : 0, tl = sc == 2 ? 0 : s_lvl; race = sc == 1;
        for (int i = 0; i < 256; i++) {
            rpm += (s_rpm - rpm) * 0.0010f; gas += (s_gas - gas) * 0.0012f; lvl += (tl - lvl) * 0.001f; skid += (s_skid - skid) * 0.0015f; grit += (s_grit - grit) * 0.001f; wind += (s_wind - wind) * 0.0008f; mv += (tm - mv) * 0.0003f; s = s * 1664525u + 1013904223u; float nz = (float)(int32_t)s * (1.f / 2147483648.f);
            /* four cylinders: a burst for each, not all alike, through an exhaust that opens with the gas; intake, turbo, gears */
            jit += (nz - jit) * 0.002f; float f = rpm / 60.f * 2.f * (1 + 0.10f * jit); ph[0] += f / SR; if (ph[0] >= 1) ph[0] -= 1; ph[1] += f * 0.5f / SR; if (ph[1] >= 1) ph[1] -= 1; ph[2] += f * 0.25f / SR; if (ph[2] >= 1) ph[2] -= 1;
            float p = ph[0], burst = expf(-p * (7.f - 3.f * gas)) * sinf(PI2 * p * 1.5f), u = burst * (1 + 0.30f * sinf(PI2 * ph[1]) + 0.22f * sinf(PI2 * ph[2])) * 1.7f + 0.25f * (2 * ph[1] - 1); u += nz * burst * (0.10f + 0.35f * gas); float op = clampf(0.045f + 0.10f * gas + rpm * 0.000012f, 0.03f, 0.35f); e1 += (u - e1) * op; e2 += (e1 - e2) * (op * 1.6f); float eng = e2 / (1 + 0.5f * fabsf(e2)) * (0.42f + 0.58f * gas);
            tb += (gas * clampf((rpm - 2600) / 4000.f, 0, 1) - tb) * 0.00008f; ph[3] += (900 + 5200 * tb) / SR; if (ph[3] >= 1) ph[3] -= 1; ph[4] += rpm * 0.14f / SR; if (ph[4] >= 1) ph[4] -= 1; eng += 0.035f * tb * sinf(PI2 * ph[3]) + 0.020f * sinf(PI2 * ph[4]) * clampf(rpm / 6000.f, 0, 1);
            /* tyres: a howl on tarmac, a rumble with stones in it on what is loose */
            b1 += 0.125f * b2; b2 += 0.125f * (nz - b1 - 0.10f * b2); g1 += (nz - g1) * 0.045f; g2 += (g1 - g2) * 0.06f; if ((s >> 13 & 2047) == 0) thud = 1; thud *= 0.990f; l1 += (nz - l1) * 0.030f; l2 += (l1 - l2) * 0.030f; l3 += (nz - l3) * 0.35f;
            float c = eng * 0.62f * lvl + (b2 * 0.65f * skid + (g2 * 7.5f + (nz - l3) * 0.35f * thud + 0.05f * (nz - l3)) * grit) * lvl + (l2 * 5.f + 0.03f * (nz - l3)) * wind * lvl, L = c, R = c;
            for (int k = 0; k < NV; k++) {
                voice_t *v = &s_v[k]; if (!v->left) continue; if (v->delay) { v->delay--; continue; } float en = (float)v->left / (float)v->total, at = clampf((float)(v->total - v->left) / 90.f, 0, 1), x; en = en * en * at;
                switch (v->wave) { case WAVE_SQUARE: x = v->ph < 0.5f ? 1 : -1; v->lp += (x - v->lp) * 0.35f; x = v->lp; break; case WAVE_TRI: x = v->ph < 0.5f ? 4 * v->ph - 1 : 3 - 4 * v->ph; x += 0.35f * sinf(PI2 * 2 * v->ph); break; case WAVE_NOISE: v->lp += (nz - v->lp) * clampf(v->f * (PI2 / SR) * 3, 0.01f, 1); x = v->lp * 2; break; default: v->lp += (nz - v->lp) * clampf(v->f * (PI2 / SR) * 2, 0.002f, 1); x = v->lp * 4.5f + 0.7f * sinf(PI2 * v->ph) * en; }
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
    s_lock = papp_mutex_create(false); papp_audio_cfg_t c = { .rate = SR, .channels = 2, .format = PAPP_AUDIO_S16, .latency_ms = 50 }; s_out = s_lock ? papp_audio_open(&c) : NULL; papp_thread_cfg_t t = { .name = "dl_audio", .stack_size = 32768, .prio = PAPP_PRIO_HIGH, .core = 1 };
    s_quit = false; s_th = s_out ? papp_thread_create(run, NULL, &t) : NULL; if (!s_th && s_out) { papp_audio_close(s_out); s_out = NULL; } return s_th != NULL;
}
void audio_stop(void) { if (s_th) { s_quit = true; papp_thread_join(s_th, 1000, NULL); papp_audio_close(s_out); s_out = NULL; s_th = NULL; } if (s_lock) { papp_mutex_destroy(s_lock); s_lock = NULL; } }
void audio_car(float rpm, float gas, float skid, float grit, float wind, bool loud) { s_rpm = rpm; s_gas = clampf(gas, 0, 1); s_skid = skid * 1.6f; s_grit = grit * 2.6f; s_wind = clampf(wind / 55.f, 0, 1) * 0.16f; s_lvl = loud ? 0.55f : 0.20f; }
void audio_scene(int what) { s_scene = what; }
void audio_pop(void) { for (int i = 0; i < 2 + (int)(frnd() * 3); i++) { int d = 40 + (int)(frnd() * 60) + 110 * i; sfx_at(260 + 120 * frnd(), 60, 90, WAVE_BOOM, 0.28f + 0.15f * frnd(), d); sfx_at(3200, 700, 50, WAVE_NOISE, 0.10f, d); } g_pop = 1; }
