/* FERRIC - WEATHER (see weather.h) */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "weather.h"

const char *WX_NAMES[NWX] = { "SPEED", "KNOBS", "LEVELS", "DROPOUTS", "WEAR" };
const char *WX_ABOUT[NWX] = {
    "BENCH LOOPS WANDER IN SPEED",
    "PEDAL KNOBS TURN THEMSELVES",
    "TRACKS SWELL AND FADE",
    "THE TAPE LOSES ITS GRIP",
    "OLD TAPES SOUND OLD",
};

static inline uint32_t xs(uint32_t *r) { uint32_t x = *r ? *r : 0x9e3779b9u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *r = x; }
static inline float u01(uint32_t *r) { return (float)(xs(r) >> 8) * (1.f / 16777216.f); }
static inline int pick(uint32_t *r, int n) { return n > 0 ? (int)(xs(r) % (uint32_t)n) : 0; }
static float gauss(uint32_t *r)
{
    float a = u01(r) + 1e-7f, b = u01(r);
    return sqrtf(-2.f * logf(a)) * cosf(6.2831853f * b);
}
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

void wx_init(Weather *w, uint32_t seed)
{
    memset(w, 0, sizeof(*w));
    w->rng = seed ? seed : 1u;
    w->amt[WX_SPEED] = .3f; w->amt[WX_KNOBS] = .3f; w->amt[WX_LEVELS] = .2f;
}

void wx_calm(Weather *w)
{
    memset(w->speed, 0, sizeof(w->speed));
    memset(w->level, 0, sizeof(w->level));
    memset(w->knob, 0, sizeof(w->knob));
}

/* a slow wander: pulled back towards the middle, nudged at random, never past the edges */
static void wander(float *x, double dt, float secs, uint32_t *r)
{
    float k = (float)dt / secs;
    float v = *x - *x * k + sqrtf(2.f * k) * 0.42f * gauss(r);
    *x = clampf(v, -1.f, 1.f);
}

void wx_step(Weather *w, double dt)
{
    if (dt <= 0) return;
    if (dt > 0.25) dt = 0.25;
    if (w->on) {
        for (int t = 0; t < NTRK; t++) { wander(&w->speed[t], dt, 20.f, &w->rng); wander(&w->level[t], dt, 12.f, &w->rng); }
        for (int p = 0; p < NPEDAL; p++) for (int k = 0; k < 2; k++) wander(&w->knob[p][k], dt, 10.f, &w->rng);
    }
    w->ht += dt;
    while (w->ht >= 0.25) {
        w->ht -= 0.25;
        int i = w->hw;
        float ks = 0.f;
        for (int p = 0; p < NPEDAL; p++) ks += w->knob[p][0];
        for (int t = 0; t < NTRK; t++) { w->hs[t][i] = w->on && w->amt[WX_SPEED] > 0.f ? w->speed[t] : 0.f; w->hl[t][i] = w->on && w->amt[WX_LEVELS] > 0.f ? w->level[t] : 0.f; }
        w->hk[i] = w->on && w->amt[WX_KNOBS] > 0.f ? w->knob[0][0] : 0.f;
        w->hd[i] = w->drop_seen;
        w->drop_seen = 0.f;
        w->hw = (i + 1) % WX_HIST;
    }
}

void wx_note_drop(Weather *w, float d) { if (d > w->drop_seen) w->drop_seen = d; }

void wx_now(const Weather *w, float age, WeatherNow *n)
{
    memset(n, 0, sizeof(*n));
    for (int t = 0; t < NTRK; t++) n->vol[t] = 1.f;
    if (!w->on) return;
    for (int t = 0; t < NTRK; t++) {
        n->semi[t] = w->speed[t] * w->amt[WX_SPEED] * 3.f;                  /* up to three semitones either way */
        n->vol[t] = 1.f - w->amt[WX_LEVELS] * 0.85f * (0.5f + 0.5f * w->level[t]);
    }
    for (int p = 0; p < NPEDAL; p++) {
        n->k1[p] = w->knob[p][0] * w->amt[WX_KNOBS] * 0.35f;
        n->k2[p] = w->knob[p][1] * w->amt[WX_KNOBS] * 0.35f;
    }
    n->drop = w->amt[WX_DROPOUTS];
    n->wear = w->amt[WX_WEAR] * (0.25f + 0.75f * clampf(age, 0.f, 1.f));
}

/* ---------- scenes and accidents ---------- */

void wx_capture(Scene *s, const FxParams *fx)
{
    memset(s, 0, sizeof(*s));
    s->fx = *fx;
    EngineView v;
    engine_view(&v);
    for (int t = 0; t < NTRK; t++) {
        engine_bench_get(t, &s->bench[t]);
        s->vol[t] = v.vol[t]; s->pan[t] = v.pan[t]; s->mute[t] = v.mute[t];
    }
}

void wx_apply(const Scene *s)
{
    engine_fx_set(&s->fx);
    for (int t = 0; t < NTRK; t++) {
        BenchSet now;
        engine_bench_get(t, &now);
        if (memcmp(&now, &s->bench[t], sizeof(now)) != 0) engine_bench_set(t, &s->bench[t]);
        engine_set_vol(t, s->vol[t]);
        engine_set_pan(t, s->pan[t]);
        engine_set_mute(t, s->mute[t]);
    }
}

static const float INTERVALS[] = { -12.f, -7.f, -5.f, 5.f, 7.f, 12.f };

static int add(char *what, int n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int add(char *what, int n, const char *fmt, ...)
{
    size_t l = strlen(what);
    if (l) { snprintf(what + l, (size_t)n - l, ", "); l = strlen(what); }
    va_list ap; va_start(ap, fmt);
    vsnprintf(what + l, (size_t)n - l, fmt, ap);
    va_end(ap);
    return 1;
}

/* one thing goes differently. 0 if it couldn't find anything to do */
static int one_accident(uint32_t *r, Scene *s, const int used[NTRK], long len, int rate, char *what, int n)
{
    int ben[NTRK], nb = 0, plain[NTRK], np = 0, aud[NTRK], na = 0, mut[NTRK], nm = 0, off[NPEDAL], no = 0, on[NPEDAL], nn = 0;
    for (int t = 0; t < NTRK; t++) {
        if (!used[t]) continue;
        if (s->bench[t].on) ben[nb++] = t; else plain[np++] = t;
        if (s->mute[t]) mut[nm++] = t; else aud[na++] = t;
    }
    for (int p = 0; p < NPEDAL; p++) { if (s->fx.on[p]) on[nn++] = p; else off[no++] = p; }

    for (int tries = 0; tries < 24; tries++) {
        switch (pick(r, 9)) {
        case 0:   /* a track goes onto the bench, somewhere along the tape */
            if (!np || len < rate) break;
            {
                int t = plain[pick(r, np)];
                BenchSet *b = &s->bench[t];
                long L = (long)((0.3f + 2.7f * u01(r)) * (float)rate);
                if (L > len) L = len;
                b->in = (long)(u01(r) * (float)(len - L));
                b->out = b->in + L;
                b->shift = 0;
                b->rev = u01(r) < 0.3f;
                b->semi = u01(r) < 0.5f ? 0.f : INTERVALS[pick(r, 6)];
                b->on = 1;
                return add(what, n, "TRACK %d ON THE BENCH%s", t + 1, b->rev ? " BACKWARDS" : "");
            }
        case 1:   /* backwards */
            if (!nb) break;
            { int t = ben[pick(r, nb)]; s->bench[t].rev = !s->bench[t].rev; return add(what, n, "TRACK %d %s", t + 1, s->bench[t].rev ? "BACKWARDS" : "FORWARDS"); }
        case 2:   /* a jump in speed, by a musical step */
            if (!nb) break;
            {
                int t = ben[pick(r, nb)];
                float to = s->bench[t].semi + INTERVALS[pick(r, 6)];
                if (to > 24.f || to < -24.f) to = s->bench[t].semi - (to - s->bench[t].semi);
                s->bench[t].semi = to;
                return add(what, n, "TRACK %d %s", t + 1, to > 0 ? "FASTER" : to < 0 ? "SLOWER" : "AT SPEED");
            }
        case 3:   /* the splice moves */
            if (!nb) break;
            {
                int t = ben[pick(r, nb)];
                long L = s->bench[t].out - s->bench[t].in;
                if (L <= 1) break;
                s->bench[t].shift = (long)(u01(r) * (float)L);
                return add(what, n, "TRACK %d SPLICED", t + 1);
            }
        case 4:   /* a pedal gets stepped on */
            if (!no) break;
            {
                int p = off[pick(r, no)];
                if (p == PD_SMEAR && s->fx.freeze) break;
                s->fx.on[p] = 1;
                s->fx.k1[p] = 0.15f + 0.7f * u01(r);
                s->fx.k2[p] = 0.15f + 0.7f * u01(r);
                return add(what, n, "%s ON", PEDAL_NAMES[p]);
            }
        case 5:   /* a pedal's knobs get knocked */
            if (!nn) break;
            {
                int p = on[pick(r, nn)];
                s->fx.k1[p] = clampf(s->fx.k1[p] + (u01(r) - 0.5f) * 0.8f, 0.f, 1.f);
                s->fx.k2[p] = clampf(s->fx.k2[p] + (u01(r) - 0.5f) * 0.8f, 0.f, 1.f);
                return add(what, n, "%s KNOCKED", PEDAL_NAMES[p]);
            }
        case 6:   /* a pedal comes off */
            if (nn < 2) break;
            { int p = on[pick(r, nn)]; if (p == PD_SMEAR && s->fx.freeze) break; s->fx.on[p] = 0; return add(what, n, "%s OFF", PEDAL_NAMES[p]); }
        case 7:   /* a track swings somewhere else */
            if (!na) break;
            { int t = aud[pick(r, na)]; s->pan[t] = clampf((u01(r) * 2.f - 1.f) * 0.9f, -1.f, 1.f); return add(what, n, "TRACK %d MOVES %s", t + 1, s->pan[t] < 0 ? "LEFT" : "RIGHT"); }
        case 8:   /* a track drops out, or comes back */
            if (nm && (na < 2 || u01(r) < 0.5f)) { int t = mut[pick(r, nm)]; s->mute[t] = 0; return add(what, n, "TRACK %d COMES BACK", t + 1); }
            if (na >= 2) { int t = aud[pick(r, na)]; s->mute[t] = 1; return add(what, n, "TRACK %d GOES QUIET", t + 1); }
            break;
        case 9: default: break;
        }
    }
    return 0;
}

int wx_accident(uint32_t *rng, Scene *s, const int used[NTRK], long len, int rate, char *what, int n)
{
    what[0] = 0;
    int k = one_accident(rng, s, used, len, rate, what, n);
    if (k && u01(rng) < 0.5f) one_accident(rng, s, used, len, rate, what, n);   /* sometimes two things at once */
    return k;
}

void wx_keep(const Weather *w, const WeatherNow *nw, Scene *s)
{
    (void)w;
    for (int p = 0; p < NPEDAL; p++) {
        s->fx.k1[p] = clampf(s->fx.k1[p] + nw->k1[p], 0.f, 1.f);
        s->fx.k2[p] = clampf(s->fx.k2[p] + nw->k2[p], 0.f, 1.f);
    }
    for (int t = 0; t < NTRK; t++) {
        if (s->bench[t].on) s->bench[t].semi = clampf(s->bench[t].semi + nw->semi[t], -24.f, 24.f);
        s->vol[t] = clampf(s->vol[t] * nw->vol[t], 0.f, 1.25f);
    }
}
