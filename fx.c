/* FERRIC - the FX rack (see fx.h) */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fx.h"

#define TAU 6.2831853f
#define NGRAIN 8

const char *PEDAL_NAMES[NPEDAL] = { "SATURATE", "WOW", "ECHO", "SMEAR", "DECAY", "HISS" };
const char *KNOB_NAMES[NPEDAL][2] = {
    { "DRIVE", "TONE" }, { "WOW", "FLUTTER" }, { "TIME", "REPEATS" },
    { "SIZE", "MIX" }, { "WEAR", "CRUMBLE" }, { "HISS", "DROPOUTS" },
};

typedef struct { int on; float pos, step, age, len, pl, pr; } Grain;

struct Fx {
    int rate;
    FxParams p;
    float fade[NPEDAL];             /* each pedal fades in and out, so stomping never clicks */
    float k1[NPEDAL], k2[NPEDAL];   /* the knobs, smoothed */
    uint32_t rng;
    float sat_l, sat_r;
    float *wow; int wow_n, wow_w; float wow_ph, flut_ph, wow_drift, wow_tgt; int wow_cnt;
    float *echo; int echo_n, echo_w; float echo_d, echo_ll, echo_lr;
    float *gbuf; int g_n, g_w; Grain gr[NGRAIN]; float g_next;
    float dc1l, dc2l, dc1r, dc2r, dc_env, dc_tgt; int dc_cnt, dc_hold; float dc_hl, dc_hr;
    float hs_l, hs_r, drop, drop_tgt; long drop_left;
};

static inline float rnd(Fx *f) { uint32_t x = f->rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; f->rng = x; return (float)(x >> 8) * (2.f / 16777216.f) - 1.f; }
static inline float rnd01(Fx *f) { return 0.5f * (rnd(f) + 1.f); }
static inline float lp_k(float hz, int rate) { return 1.f - expf(-TAU * hz / (float)rate); }
static inline float flush(float x) { return fabsf(x) < 1e-12f ? 0.f : x; }

void fx_defaults(FxParams *p)
{
    memset(p, 0, sizeof(*p));
    static const float K1[NPEDAL] = { .4f, .3f, .35f, .4f, .4f, .3f };
    static const float K2[NPEDAL] = { .6f, .3f, .45f, .5f, .2f, .15f };
    for (int i = 0; i < NPEDAL; i++) { p->k1[i] = K1[i]; p->k2[i] = K2[i]; }
}

Fx *fx_new(int rate)
{
    Fx *f = calloc(1, sizeof(Fx));
    if (!f) return NULL;
    f->rate = rate;
    f->wow_n = rate / 10;
    f->echo_n = rate * 13 / 10 + 4;
    f->g_n = rate * 2;
    f->wow = calloc((size_t)f->wow_n * 2, sizeof(float));
    f->echo = calloc((size_t)f->echo_n * 2, sizeof(float));
    f->gbuf = calloc((size_t)f->g_n, sizeof(float));
    if (!f->wow || !f->echo || !f->gbuf) return NULL;
    fx_defaults(&f->p);
    fx_reset(f);
    return f;
}

void fx_reset(Fx *f)
{
    memset(f->wow, 0, sizeof(float) * (size_t)f->wow_n * 2);
    memset(f->echo, 0, sizeof(float) * (size_t)f->echo_n * 2);
    memset(f->gbuf, 0, sizeof(float) * (size_t)f->g_n);
    memset(f->gr, 0, sizeof(f->gr));
    f->rng = 0x9e3779b9u;
    for (int i = 0; i < NPEDAL; i++) { f->fade[i] = f->p.on[i] ? 1.f : 0.f; f->k1[i] = f->p.k1[i]; f->k2[i] = f->p.k2[i]; }
    f->sat_l = f->sat_r = 0; f->wow_w = 0; f->wow_ph = f->flut_ph = f->wow_drift = f->wow_tgt = 0; f->wow_cnt = 0;
    f->echo_w = 0; f->echo_d = -1; f->echo_ll = f->echo_lr = 0;
    f->g_w = 0; f->g_next = 0;
    f->dc1l = f->dc2l = f->dc1r = f->dc2r = 0; f->dc_env = f->dc_tgt = 1; f->dc_cnt = f->dc_hold = 0; f->dc_hl = f->dc_hr = 0;
    f->hs_l = f->hs_r = 0; f->drop = f->drop_tgt = 1; f->drop_left = 0;
}

void fx_set(Fx *f, const FxParams *p) { f->p = *p; }

/* ---------- the pedals: each takes dry l/r and gives wet l/r ---------- */

static void sat(Fx *f, float *l, float *r)
{
    float g = 1.f + f->k1[PD_SAT] * 14.f, norm = 1.f / sqrtf(g);
    float k = lp_k(700.f * powf(2.f, f->k2[PD_SAT] * 5.f), f->rate);
    float a = tanhf(*l * g) * norm, b = tanhf(*r * g) * norm;
    f->sat_l += (a - f->sat_l) * k; f->sat_r += (b - f->sat_r) * k;
    *l = f->sat_l; *r = f->sat_r;
}

static void wow(Fx *f, float *l, float *r)
{
    const float sr = (float)f->rate;
    f->wow_ph += 0.55f / sr; if (f->wow_ph >= 1.f) f->wow_ph -= 1.f;
    f->flut_ph += 7.3f / sr; if (f->flut_ph >= 1.f) f->flut_ph -= 1.f;
    if (--f->wow_cnt <= 0) { f->wow_tgt = rnd(f); f->wow_cnt = f->rate / 3; }   /* a capstan that isn't quite round */
    f->wow_drift += (f->wow_tgt - f->wow_drift) * (2.f / sr);
    float ms = 8.f + f->k1[PD_WOW] * 5.f * (sinf(TAU * f->wow_ph) + 0.6f * f->wow_drift)
                   + f->k2[PD_WOW] * 0.35f * sinf(TAU * f->flut_ph);
    float back = ms * sr / 1000.f;
    f->wow[f->wow_w * 2] = *l; f->wow[f->wow_w * 2 + 1] = *r;
    float p = (float)f->wow_w - back;
    while (p < 0) p += (float)f->wow_n;
    int i = (int)p; if (i >= f->wow_n) i -= f->wow_n; if (i < 0) i = 0;   /* a hair below zero can round up to wow_n */
    int j = i + 1 >= f->wow_n ? 0 : i + 1; float fr = p - (float)(int)p;
    if (fr < 0.f || fr >= 1.f) fr = 0.f;
    *l = f->wow[i * 2] + (f->wow[j * 2] - f->wow[i * 2]) * fr;
    *r = f->wow[i * 2 + 1] + (f->wow[j * 2 + 1] - f->wow[i * 2 + 1]) * fr;
    if (++f->wow_w >= f->wow_n) f->wow_w = 0;
}

static void echo(Fx *f, float *l, float *r)
{
    const float sr = (float)f->rate;
    float target = (0.06f + f->k1[PD_ECHO] * 1.14f) * sr;
    if (f->echo_d < 0) f->echo_d = target;
    f->echo_d += (target - f->echo_d) * (1.5f / sr);   /* turning TIME glides the pitch, like moving a tape head */
    float fb = f->k2[PD_ECHO] * 1.02f;
    float k = lp_k(2800.f, f->rate);
    /* the two sides read slightly apart, for width */
    float el = 0, er = 0;
    {
        float p = (float)f->echo_w - f->echo_d, q = (float)f->echo_w - f->echo_d * 1.031f;
        while (p < 0) p += (float)f->echo_n;
        while (q < 0) q += (float)f->echo_n;
        if (p >= (float)f->echo_n) p = 0.f;   /* a tiny negative p can round up to exactly echo_n */
        if (q >= (float)f->echo_n) q = 0.f;
        int i = (int)p, j = i + 1 >= f->echo_n ? 0 : i + 1; float fr = p - (float)i;
        el = f->echo[i * 2] + (f->echo[j * 2] - f->echo[i * 2]) * fr;
        i = (int)q; j = i + 1 >= f->echo_n ? 0 : i + 1; fr = q - (float)i;
        er = f->echo[i * 2 + 1] + (f->echo[j * 2 + 1] - f->echo[i * 2 + 1]) * fr;
    }
    f->echo_ll = flush(f->echo_ll + (el - f->echo_ll) * k);
    f->echo_lr = flush(f->echo_lr + (er - f->echo_lr) * k);
    f->echo[f->echo_w * 2] = flush(*l + tanhf(f->echo_ll * fb));
    f->echo[f->echo_w * 2 + 1] = flush(*r + tanhf(f->echo_lr * fb));
    if (++f->echo_w >= f->echo_n) f->echo_w = 0;
    *l += f->echo_ll * 0.7f;
    *r += f->echo_lr * 0.7f;
}

static void smear(Fx *f, float *l, float *r)
{
    const float sr = (float)f->rate;
    if (!f->p.freeze) { f->gbuf[f->g_w] = 0.5f * (*l + *r); if (++f->g_w >= f->g_n) f->g_w = 0; }
    float size = f->k1[PD_SMEAR];
    float glen = (0.05f + size * 0.30f) * sr;
    if (--f->g_next <= 0) {
        for (int g = 0; g < NGRAIN; g++) if (!f->gr[g].on) {
            Grain *G = &f->gr[g];
            float spread = size * 1.4f * sr;
            G->on = 1; G->age = 0; G->len = glen * (0.7f + 0.6f * rnd01(f));
            G->pos = (float)f->g_w - G->len * 1.1f - rnd01(f) * spread;
            G->step = 1.f + rnd(f) * 0.012f * size;
            float pan = 0.5f + 0.45f * rnd(f);
            G->pl = sqrtf(1.f - pan); G->pr = sqrtf(pan);
            break;
        }
        f->g_next = glen / 3.f * (0.8f + 0.4f * rnd01(f));
    }
    float wl = 0, wr = 0;
    for (int g = 0; g < NGRAIN; g++) {
        Grain *G = &f->gr[g];
        if (!G->on) continue;
        float x = G->age / G->len, w = 4.f * x * (1.f - x);
        float p = G->pos;
        while (p < 0) p += (float)f->g_n;
        while (p >= (float)f->g_n) p -= (float)f->g_n;
        int i = (int)p, j = i + 1 >= f->g_n ? 0 : i + 1; float fr = p - (float)i;
        float v = (f->gbuf[i] + (f->gbuf[j] - f->gbuf[i]) * fr) * w;
        wl += v * G->pl; wr += v * G->pr;
        G->pos += G->step; G->age += 1.f;
        if (G->age >= G->len) G->on = 0;
    }
    float mix = f->p.freeze ? fmaxf(f->k2[PD_SMEAR], 0.8f) : f->k2[PD_SMEAR];
    *l = *l * (1.f - 0.5f * mix) + wl * 0.8f * mix;
    *r = *r * (1.f - 0.5f * mix) + wr * 0.8f * mix;
}

static void decay(Fx *f, float *l, float *r)
{
    float wear = f->k1[PD_DECAY], crum = f->k2[PD_DECAY];
    float k = lp_k(12000.f * powf(2.f, -wear * 4.f), f->rate);
    if (--f->dc_cnt <= 0) { f->dc_tgt = 1.f - wear * 0.35f * rnd01(f); f->dc_cnt = f->rate / 12; }   /* oxide shedding */
    f->dc_env += (f->dc_tgt - f->dc_env) * 0.0008f;
    float g = (1.f - 0.4f * wear) * f->dc_env;
    float a = *l, b = *r;
    if (crum > 0.01f) {
        int hold = 1 + (int)(crum * 7.f);
        if (++f->dc_hold >= hold) { f->dc_hold = 0; f->dc_hl = a; f->dc_hr = b; }
        float q = powf(2.f, 15.f - crum * 10.f);
        a = floorf(f->dc_hl * q + 0.5f) / q + rnd(f) * fabsf(a) * crum * 0.25f;
        b = floorf(f->dc_hr * q + 0.5f) / q + rnd(f) * fabsf(b) * crum * 0.25f;
    }
    f->dc1l = flush(f->dc1l + (a - f->dc1l) * k); f->dc2l = flush(f->dc2l + (f->dc1l - f->dc2l) * k);
    f->dc1r = flush(f->dc1r + (b - f->dc1r) * k); f->dc2r = flush(f->dc2r + (f->dc1r - f->dc2r) * k);
    *l = f->dc2l * g; *r = f->dc2r * g;
}

static void hiss(Fx *f, float *l, float *r)
{
    float amp = 0.001f + 0.045f * f->k1[PD_HISS] * f->k1[PD_HISS];
    float nl = rnd(f), nr = rnd(f);
    f->hs_l += (nl - f->hs_l) * 0.5f; f->hs_r += (nr - f->hs_r) * 0.5f;   /* a bit of the top taken off */
    if (f->drop_left > 0) { if (--f->drop_left == 0) f->drop_tgt = 1.f; }
    else if (rnd01(f) < f->k2[PD_HISS] * 2.f / (float)f->rate) {
        f->drop_left = (long)((0.03f + 0.22f * rnd01(f)) * (float)f->rate);
        f->drop_tgt = 0.1f + 0.5f * rnd01(f);
    }
    f->drop += (f->drop_tgt - f->drop) * 0.004f;
    *l = *l * f->drop + f->hs_l * amp;
    *r = *r * f->drop + f->hs_r * amp;
}

typedef void (*Pedal)(Fx *, float *, float *);
static const Pedal CHAIN[NPEDAL] = { sat, wow, echo, smear, decay, hiss };

void fx_tick(Fx *f, float *l, float *r)
{
    const float fk = 1.f / (0.01f * (float)f->rate), kk = 1.f / (0.05f * (float)f->rate);
    for (int i = 0; i < NPEDAL; i++) {
        float tgt = f->p.on[i] ? 1.f : 0.f;
        if (f->fade[i] != tgt) f->fade[i] = tgt > f->fade[i] ? fminf(tgt, f->fade[i] + fk) : fmaxf(tgt, f->fade[i] - fk);
        if (f->fade[i] == 0.f) continue;
        f->k1[i] += (f->p.k1[i] - f->k1[i]) * kk;
        f->k2[i] += (f->p.k2[i] - f->k2[i]) * kk;
        float a = *l, b = *r;
        CHAIN[i](f, &a, &b);
        *l += (a - *l) * f->fade[i];
        *r += (b - *r) * f->fade[i];
    }
}
