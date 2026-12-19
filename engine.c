/* FERRIC - the tape machine (see engine.h) */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "engine.h"

#define SQRT2 1.41421356f

static int RATE = 48000;
static long CAP;
static int16_t *T[NTRK];
static int16_t *UB;                 /* the undo copy */
static int16_t *UB2;                /* ...and of the second track, when two record at once */
static uint8_t *OV[NTRK];
static int OVB, NOV;                /* overview block size (samples) and count */

static void (*lk)(void), (*ulk)(void);
static void lock(void) { if (lk) lk(); }
static void unlock(void) { if (ulk) ulk(); }

/* transport */
static double pos;
static float speed;
static int playing, shuttle_dir;
static float shuttle_spd;   /* the stick's scrub: how fast (0: the buttons' full wind) */
static long stop_pending;           /* keep running this long to catch the end of a take */
static long len;
static int loop_on, loop_stage;
static long loop_in, loop_out;
static int full;

/* recording */
static int rec_trk = -1;
static long rec_tail;               /* after punching out, still catching what was played */
/* arming: a track waits for the first sound, then the take starts by itself */
static int arm_trk = -1;
static float arm_th = 0.01f;        /* how loud the first sound has to be (on the IN meter) */
static int trig_take;               /* the take now was started by a sound */
static long take_from = -1;         /* where that take began on the tape (its pre-roll included) */
static long return_to = -1;         /* when the stop lands, go back here */
static long sil_max, sil_n;         /* stop after this much silence (0: never) */
static int sil_ends;                /* how many takes have ended that way */
#define PRE_N 4096                  /* the moments just before the sound, so its attack isn't cut */
static float pre[PRE_N], preR[PRE_N];
/* two tracks at once: the left input onto the chosen track, the right onto its partner (1+2, 3+4) */
static int pair_on, rec_trk2 = -1;
/* tidying after a take that silence ended: its quiet tail goes back to what was there */
static int trim_want, trim_ready, trim_t1 = -1, trim_t2 = -1;
static long trim_a, trim_b, last_w;
static long take_n;   /* samples written this take: the first few fade the new sound in */
/* the click: a beat to play to, heard and never recorded */
static int click_mode;              /* 0 off, 1 while armed or recording, 2 whenever the tape plays */
static float click_bpm = 100.f, click_env, click_ph, click_hz;
static long click_anchor, click_free, beat_n;
static int beat_acc;
static int grid_on;
static long grid_origin;
/* the clipboard: a stretch of one track, for pasting anywhere (on any tape) */
static int16_t *clip;
static long clip_n;
static unsigned pre_w;
static int rec_mode = MODE_REPLACE;
static float add_keep = 1.f;
static long latency = 1200;
static volatile unsigned dirty;
static int meta_dirty;

/* undo: where the last take (or bounce, or clear) changed one track */
static int u_valid, u_trk = -1, u_redo, u_broken;
static long u_alo, u_ahi, u_blo, u_bhi, u_len;
static int u_mute[NTRK], u_has_mute;
static int u_trk2 = -1;
static const char *u_what = "TAKE";

/* tracks */
static float vol[NTRK] = { .8f, .8f, .8f, .8f }, pan[NTRK];
static int mute[NTRK], solo[NTRK];
static float gl[NTRK], gr[NTRK];
static float peak[NTRK], in_peak, out_peak;

/* settings */
static int monitor = MON_ALWAYS;
static float in_gain = 1.f, level = 1.f;
static float duck = 1.f, duck_target = 1.f;

/* the input: a mono adapter can arrive on one side only */
static float env_l, env_r, in_w = 0.5f;   /* in_w: how much of the left a mono input takes (glides) */

/* the round-trip measurement */
static int cal_state = CAL_IDLE;
static long cal_t, cal_click_t;
static int cal_clicks, cal_waiting, cal_found;
static long cal_lags[8];
static float cal_noise, cal_ms;
#define CAL_N 6

/* the bench */
static BenchSet bench[NTRK];
static double bph[NTRK];            /* each benched track's place round its own loop */
static double bratio[NTRK];         /* the speed each bench loop is really running at: it glides to the set speed like a tape motor */
static BenchSet r_bench[NTRK];      /* copies for rendering a mixdown */
static double r_bph[NTRK];
static int u_has_bench;
static BenchSet u_bench;

/* taping what you hear */
#define OR_N (1 << 18)              /* frames, about five seconds */
static int16_t *orbuf;
static unsigned or_w, or_r;
static int or_on;

/* a quick listen */
static const float *pv_buf;
static long pv_n, pv_p;
static float pv_g, pv_tgt;

/* the left stick's bend on each bench loop, semitones (never saved, never printed) */
static float bend[NTRK];

/* shuttle and output smoothing */
static float lp_l, lp_r;

static void gains(void)
{
    int anysolo = 0;
    for (int t = 0; t < NTRK; t++) anysolo |= solo[t];
    for (int t = 0; t < NTRK; t++) {
        float a = (mute[t] || (anysolo && !solo[t])) ? 0.f : vol[t];
        float th = (pan[t] + 1.f) * 0.78539816f;
        /* equal power, with the centre at the fader's level on both sides */
        gl[t] = a * SQRT2 * cosf(th);
        gr[t] = a * SQRT2 * sinf(th);
    }
}

int engine_init(int rate, int max_minutes)
{
    RATE = rate > 0 ? rate : 48000;
    if (max_minutes < 1) max_minutes = 1;
    if (max_minutes > 60) max_minutes = 60;
    CAP = (long)max_minutes * 60L * RATE;
    OVB = RATE / 20;
    NOV = (int)(CAP / OVB) + 2;
    for (int t = 0; t < NTRK; t++) {
        T[t] = calloc((size_t)CAP + 2, sizeof(int16_t));   /* untouched pages cost nothing */
        OV[t] = calloc((size_t)NOV, 1);
        if (!T[t] || !OV[t]) return 0;
    }
    UB = calloc((size_t)CAP + 2, sizeof(int16_t));
    UB2 = calloc((size_t)CAP + 2, sizeof(int16_t));
    orbuf = calloc((size_t)OR_N * 2, sizeof(int16_t));
    if (!UB || !UB2 || !orbuf) return 0;
    gains();
    return 1;
}

void engine_set_lock(void (*l)(void), void (*u)(void)) { lk = l; ulk = u; }

/* ---------- reading and writing the tape ---------- */

static inline float smp(int t, long i)
{
    return (i >= 0 && i < CAP) ? (float)T[t][i] * (1.f / 32768.f) : 0.f;
}
static inline float rd_at(int t, double p)
{
    long i = (long)floor(p);
    float f = (float)(p - (double)i);
    float a = smp(t, i), b = smp(t, i + 1);
    return a + (b - a) * f;
}
/* the loop's seam: the last few ms fade into what comes just before IN, so going round doesn't click */
static inline float rd(int t, double p, long xf)
{
    float v = rd_at(t, p);
    if (loop_on && speed > 0.f && p < (double)loop_out && p > (double)(loop_out - xf)) {
        float g = (float)(((double)loop_out - p) / (double)xf);
        v = v * g + rd_at(t, (double)loop_in - ((double)loop_out - p)) * (1.f - g);
    }
    return v;
}

/* a benched track: where it reads at loop-time u (0..L), with the in/out splice crossfaded */
static inline float bsmp(const int16_t *b, long lim, long i) { return (i >= 0 && i < lim) ? (float)b[i] * (1.f / 32768.f) : 0.f; }
static inline float brd_at(const int16_t *b, long lim, double p)
{
    long i = (long)floor(p);
    float f = (float)(p - (double)i);
    float a = bsmp(b, lim, i), c = bsmp(b, lim, i + 1);
    return a + (c - a) * f;
}
static float bench_read(const int16_t *b, long lim, const BenchSet *s, double ph, long xf, double *src)
{
    double L = (double)(s->out - s->in);
    double u = fmod(ph + (double)s->shift, L);
    if (u < 0) u += L;
    double p = s->rev ? (double)s->out - u : (double)s->in + u;
    if (src) *src = p;
    float v = brd_at(b, lim, p);
    if (u > L - (double)xf) {
        float g = (float)((L - u) / (double)xf);
        double q = s->rev ? (double)s->out + (L - u) : (double)s->in - (L - u);
        v = v * g + brd_at(b, lim, q) * (1.f - g);
    }
    return v;
}
static inline double bench_ratio(const BenchSet *s) { return pow(2.0, (double)s->semi / 12.0); }
static inline double bench_ratio_bent(const BenchSet *s, float off) { return off == 0.f ? bench_ratio(s) : pow(2.0, (double)(s->semi + off) / 12.0); }
static inline double bench_step(double ph, double d, const BenchSet *s)
{
    double L = (double)(s->out - s->in);
    ph += d;
    if (ph >= L) ph = fmod(ph, L);
    return ph;
}

static inline int in_seg(long p, long lo, long hi) { return p >= lo && p < hi; }

static void undo_keep(int t, long p)
{
    if (in_seg(p, u_alo, u_ahi) || in_seg(p, u_blo, u_bhi)) return;
    UB[p] = T[t][p];
    if (u_trk2 >= 0) UB2[p] = T[u_trk2][p];
    if (u_alo == u_ahi) { u_alo = p; u_ahi = p + 1; }
    else if (p == u_ahi) {
        u_ahi++;
        if (u_blo < u_bhi && u_ahi == u_blo) { u_ahi = u_bhi; u_blo = u_bhi = 0; }
    }
    else if (u_blo == u_bhi) { u_blo = p; u_bhi = p + 1; if (u_bhi == u_alo) { u_alo = u_blo; u_blo = u_bhi = 0; } }
    else if (p == u_bhi) { u_bhi++; if (u_bhi == u_alo) { u_alo = u_blo; u_blo = u_bhi = 0; } }
    else u_broken = 1;   /* a third stretch: can't happen in normal use (moving the tape punches out) */
}

static inline void ov_put(int t, long w, float v)
{
    int b = (int)(w / OVB);
    float a = fabsf(v) * 255.f;
    uint8_t q = a > 255.f ? 255 : (uint8_t)a;
    if (w % OVB == 0) OV[t][b] = q;
    else if (q > OV[t][b]) OV[t][b] = q;
}

/* a soft knee above 0.9, like the output, instead of a hard edge that crackles */
static inline float soft(float v)
{
    if (v > 0.9f) v = 0.9f + 0.1f * tanhf((v - 0.9f) * 10.f);
    else if (v < -0.9f) v = -0.9f + 0.1f * tanhf((v + 0.9f) * 10.f);
    return v;
}

#define PUNCH_XF (RATE / 200)   /* 5 ms: a punch in or out crossfades with what was there */

static void put(int t, long w, float in)
{
    float g = take_n < PUNCH_XF ? (float)(take_n + 1) / (float)(PUNCH_XF + 1) : 1.f;
    float old = smp(t, w);
    float keep = rec_mode == MODE_ADD ? add_keep : 0.f;
    float v = soft(in * g + old * (keep + (1.f - keep) * (1.f - g)));
    T[t][w] = (int16_t)lrintf(v * 32767.f);
    ov_put(t, w, v);
    dirty |= 1u << t;
}

static void write_take(long w, float a, float b)
{
    if (w < 0 || w >= CAP) return;
    undo_keep(rec_trk, w);
    put(rec_trk, w, a);
    if (rec_trk2 >= 0) put(rec_trk2, w, b);
    if (w + 1 > len) len = w + 1;
    last_w = w;
    take_n++;
}

/* punching out: the last 5 ms glide back to what was on the tape before the take */
static void punch_out_fade(void)
{
    if (take_n <= PUNCH_XF) return;
    for (long k = 0; k < PUNCH_XF; k++) {
        long p = last_w - k;
        if (p < 0) break;
        if (!(in_seg(p, u_alo, u_ahi) || in_seg(p, u_blo, u_bhi))) continue;
        float g = (float)k / (float)PUNCH_XF;   /* 0 at the very end: all the old */
        int16_t *tr[2] = { T[rec_trk], rec_trk2 >= 0 ? T[rec_trk2] : NULL };
        const int16_t *ub[2] = { UB, UB2 };
        for (int j = 0; j < 2; j++) {
            if (!tr[j]) continue;
            float nw = tr[j][p] / 32767.f, od = ub[j][p] / 32767.f;
            float v = od + (nw - od) * g;
            tr[j][p] = (int16_t)lrintf(v * 32767.f);
            ov_put(j ? rec_trk2 : rec_trk, p, v);
        }
    }
}

static void end_take(void)
{
    if (rec_trk >= 0) punch_out_fade();
    if (trim_want && rec_trk >= 0 && last_w + 1 > trim_a) { trim_t1 = rec_trk; trim_t2 = rec_trk2; trim_b = last_w + 1; trim_ready = 1; }
    trim_want = 0;
    rec_trk = -1; rec_trk2 = -1; rec_tail = 0; trig_take = 0; sil_n = 0;
}

static void begin_take(int t);
static void ov_rebuild(int t, long a, long b);
static inline long pre_len(void) { long p = RATE / 50; return p > PRE_N ? PRE_N : p; }

/* the first sound on an armed track: the take starts here, with the moments just before it */
static void trigger(void)
{
    int t = arm_trk;
    long P = pre_len(), lo = loop_on ? loop_in : 0;
    arm_trk = -1;
    begin_take(t);
    trig_take = 1;
    long w0;
    if (!playing && speed == 0.f) {
        /* from a standstill: nobody was playing along, so the sound lands where the tape stands */
        long a = (long)pos;
        w0 = a - P < lo ? lo + P : a;
        if (loop_on && w0 >= loop_out) w0 = a;
        pos = (double)(w0 + latency);
        speed = 1.f; playing = 1;           /* no wind-up: the take is already under way */
        if (click_mode && !grid_on) {       /* the click carries on into the take without a hiccup */
            long bl = (long)((float)RATE * 60.f / click_bpm);
            click_anchor = (long)pos - (click_free % bl);
        }
    } else {
        long p = (long)pos;
        w0 = p - latency;
        if (loop_on && w0 < loop_in && p >= loop_in) w0 += loop_out - loop_in;
    }
    stop_pending = 0; full = 0;
    take_from = w0;
    for (long k = 0; k < P; k++) {
        long w = w0 - P + k;
        if (w < lo || w < 0) continue;
        if (w < take_from) take_from = w;
        unsigned q = (pre_w - (unsigned)P + (unsigned)k) & (PRE_N - 1);
        write_take(w, pre[q], preR[q]);
    }
}

/* the take is done: catch the last moment, then stop and go back to where it began
 * (in a loop the tape keeps going round instead, for the next layer) */
static void finish(void)
{
    if (rec_trk < 0) return;
    if (!trig_take || loop_on) { if (rec_tail == 0) rec_tail = latency > 0 ? latency : 1; return; }
    if (rec_tail == 0) rec_tail = latency > 0 ? latency : 1;
    stop_pending = rec_tail + 1;
    return_to = take_from;
    shuttle_dir = 0;
}

/* ---------- the audio thread ---------- */

void engine_process(float *l, float *r, int n)
{
    const float play_step = 1.f / (0.004f * (float)RATE);   /* up to speed (and stopped) in 4 ms: no glide, no click */
    const float wind_step = 24.f / (float)RATE;    /* up to winding speed in about half a second */
    const float env_k = 1.f - 1.f / (0.4f * (float)RATE);
    const long xf = RATE / 100;
    float bpk[NTRK] = { 0 }, bin = 0.f, bout = 0.f;

    for (int i = 0; i < n; i++) {
        /* the input: mono, or a pair (left and right onto two tracks) */
        float il = l[i], ir = r[i];
        env_l = fmaxf(fabsf(il), env_l * env_k);
        env_r = fmaxf(fabsf(ir), env_r * env_k);
        float in, inR = 0.f;
        if (pair_on) { in = il * in_gain; inR = ir * in_gain; }
        else {   /* one side, or both: glides between them over ~10 ms, never a jump */
            float tw = env_r < 0.05f * env_l ? 1.f : env_l < 0.05f * env_r ? 0.f : 0.5f;
            in_w += (tw - in_w) * (1.f / (0.01f * (float)RATE));
            in = (il * in_w + ir * (1.f - in_w)) * in_gain;
        }
        float lvl = pair_on ? fmaxf(fabsf(in), fabsf(inR)) : fabsf(in);
        if (lvl > bin) bin = lvl;

        if (cal_state == CAL_RUNNING) {
            /* clicks out, listening for them coming back */
            float o = 0.f;
            long lead = RATE * 3 / 10, gap = RATE * 4 / 10;
            if (cal_t < lead) { if (fabsf(in) > cal_noise) cal_noise = fabsf(in); }
            else {
                long k = (cal_t - lead) / gap, ph = (cal_t - lead) % gap;
                if (k < CAL_N) {
                    if (ph == 0) { cal_click_t = cal_t; cal_waiting = 1; cal_clicks++; }
                    if (ph < RATE / 1000) o = 0.6f;
                    float th = fmaxf(0.03f, cal_noise * 4.f);
                    long lag = cal_t - cal_click_t;
                    if (cal_waiting && lag > 32 && fabsf(in) > th) { cal_lags[cal_found++] = lag; cal_waiting = 0; }
                    if (cal_waiting && lag > gap - RATE / 50) cal_waiting = 0;
                } else {
                    if (cal_found >= 3) {
                        /* the middle of what was heard */
                        for (int a = 0; a < cal_found; a++)
                            for (int b = a + 1; b < cal_found; b++)
                                if (cal_lags[b] < cal_lags[a]) { long s = cal_lags[a]; cal_lags[a] = cal_lags[b]; cal_lags[b] = s; }
                        long med = cal_lags[cal_found / 2];
                        long spread = cal_lags[cal_found - 1] - cal_lags[0];
                        if (spread < RATE / 200) {
                            latency = med;
                            cal_ms = (float)med * 1000.f / (float)RATE;
                            cal_state = CAL_DONE;
                        } else cal_state = CAL_FAILED;
                    } else cal_state = CAL_FAILED;
                }
            }
            cal_t++;
            l[i] = r[i] = o * duck;
            continue;
        }

        /* the motor */
        float target = shuttle_dir ? (float)shuttle_dir * (shuttle_spd > 0.f ? shuttle_spd : 12.f) : playing ? 1.f : 0.f;
        float step = (fabsf(target) > 1.f || fabsf(speed) > 1.f) ? wind_step : play_step;
        if (speed < target) {
            speed = fminf(target, speed + step);
            if (speed == 1.f) pos = floor(pos + 0.5);   /* up to speed: on a whole sample, so takes line up exactly */
        } else if (speed > target) {
            speed = fmaxf(target, speed - step);
            if (speed == 1.f) pos = floor(pos + 0.5);
        }

        /* what the tape plays */
        float ol = 0.f, orr = 0.f;
        if (speed != 0.f) {
            float ts = speed > 1.f ? 1.f : speed < 0.f ? 0.f : speed;   /* loops on the bench just play while the tape winds */
            for (int t = 0; t < NTRK; t++) {
                float v;
                if (bench[t].on) {
                    bratio[t] += (bench_ratio_bent(&bench[t], bend[t]) - bratio[t]) * (1.0 / (0.08 * RATE));
                    double st = bratio[t] * ts;
                    v = bench_read(T[t], CAP, &bench[t], bph[t], xf, NULL);
                    bph[t] = bench_step(bph[t], st, &bench[t]);
                } else v = rd(t, pos, xf);
                if (fabsf(v) > bpk[t]) bpk[t] = fabsf(v);
                ol += v * gl[t]; orr += v * gr[t];
            }
            float as = fabsf(speed);
            if (as < 1.f) { ol *= as; orr *= as; }   /* the 4 ms start and stop fade in and out with it */
            if (as > 1.2f) {   /* winding: the squeal, softer and duller */
                float g = 1.f / (1.f + 0.35f * (as - 1.f));
                float k = 0.25f;
                lp_l += (ol * g - lp_l) * k;
                lp_r += (orr * g - lp_r) * k;
                ol = lp_l; orr = lp_r;
            } else { lp_l = ol; lp_r = orr; }
        }

        /* an armed track waits for the first sound */
        if (arm_trk >= 0 && rec_trk < 0 && shuttle_dir == 0 && !bench[arm_trk].on && lvl > arm_th &&
            ((!playing && speed == 0.f) || (playing && speed == 1.f))) trigger();

        /* recording, only at full speed */
        int writing = rec_trk >= 0 && speed == 1.f && shuttle_dir == 0;
        if (writing) {
            long p = (long)pos;
            long w = p - latency;
            if (loop_on && w < loop_in && p >= loop_in) w += loop_out - loop_in;
            write_take(w, in, inR);
            if (trig_take && sil_max > 0 && rec_tail == 0) {   /* stop after a stretch of silence */
                sil_n = lvl < arm_th * 0.5f ? sil_n + 1 : 0;
                if (sil_n >= sil_max) {
                    finish(); sil_ends++;
                    if (!loop_on) {   /* and the quiet tail goes, keeping a moment for the last note to fade */
                        trim_want = 1;
                        trim_a = w - sil_max + RATE * 3 / 10;
                        if (trim_a < take_from) trim_a = take_from;
                    }
                }
            }
            if (rec_tail > 0 && --rec_tail == 0) end_take();
        }
        preR[pre_w & (PRE_N - 1)] = inR;
        pre[pre_w++ & (PRE_N - 1)] = in;

        /* the input heard through */
        int mon = monitor == MON_ALWAYS || (monitor == MON_RECORDING && rec_trk >= 0 && rec_tail == 0);
        if (mon) { ol += in; orr += pair_on ? inR : in; }

        /* a quick listen from the shelf takes over the output, fading in and out */
        if (pv_g > 0.f || pv_tgt > 0.f) {
            pv_g += (pv_tgt - pv_g) * 0.002f;
            if (pv_tgt == 0.f && pv_g < 1e-4f) pv_g = 0.f;
            float a = 0.f, b = 0.f;
            if (pv_buf && pv_p < pv_n) { a = pv_buf[2 * pv_p]; b = pv_buf[2 * pv_p + 1]; pv_p++; }
            ol = ol * (1.f - pv_g) + a * pv_g;
            orr = orr * (1.f - pv_g) + b * pv_g;
        }

        /* on along the tape */
        double prev = pos;
        pos += speed;
        if (loop_on && speed > 0.f && shuttle_dir == 0 && prev < (double)loop_out && pos >= (double)loop_out)
            pos -= (double)(loop_out - loop_in);
        if (pos < 0.0) { pos = 0.0; if (shuttle_dir < 0) speed = 0.f; }
        if (shuttle_dir > 0 && prev < (double)len && pos >= (double)len && len > 0) { pos = (double)len; speed = 0.f; }
        if (pos >= (double)(CAP - 2)) {
            pos = (double)(CAP - 2);
            if (rec_trk >= 0) { end_take(); full = 1; }
            playing = 0; speed = 0.f; shuttle_dir = 0;
        }
        if (stop_pending > 0 && --stop_pending == 0) {
            playing = 0; end_take();
            if (return_to >= 0) { pos = (double)return_to; speed = 0.f; return_to = -1; }   /* back to the take's start */
        }

        /* out */
        duck += (duck_target - duck) * 0.003f;
        ol *= level * duck;
        orr *= level * duck;
        if (ol > 0.9f) ol = 0.9f + 0.1f * tanhf((ol - 0.9f) * 10.f);
        if (ol < -0.9f) ol = -0.9f + 0.1f * tanhf((ol + 0.9f) * 10.f);
        if (orr > 0.9f) orr = 0.9f + 0.1f * tanhf((orr - 0.9f) * 10.f);
        if (orr < -0.9f) orr = -0.9f + 0.1f * tanhf((orr + 0.9f) * 10.f);
        float pk = fmaxf(fabsf(ol), fabsf(orr));
        if (pk > bout) bout = pk;
        /* the click: added after everything, so taping what you hear leaves it out */
        float ck = 0.f;
        if (click_mode) {
            int active = arm_trk >= 0 || rec_trk >= 0 || (click_mode == 2 && playing && speed == 1.f);
            long bl = (long)((float)RATE * 60.f / click_bpm);
            if (active && bl > 0) {
                long ph = -1;
                if (playing && speed == 1.f && shuttle_dir == 0) {
                    ph = (long)pos - (grid_on ? grid_origin : click_anchor);
                    if (grid_on && ph < 0) ph = ((ph % (4 * bl)) + 4 * bl) % (4 * bl);   /* before the zero: the same beats */
                }
                else if (!playing && speed == 0.f) ph = click_free++;
                if (ph >= 0 && ph % bl == 0) {
                    beat_acc = (ph / bl) % 4 == 0;
                    click_env = 1.f; click_ph = 0.f; click_hz = beat_acc ? 1760.f : 1175.f; beat_n++;
                }
            }
            if (!active) click_free = 0;
            if (click_env > 0.001f) {
                ck = 0.22f * click_env * sinf(click_ph);
                click_ph += 6.2831853f * click_hz / (float)RATE;
                click_env *= 1.f - 1.f / (0.012f * (float)RATE);
            }
        }
        l[i] = fmaxf(-1.f, fminf(1.f, ol + ck)); r[i] = fmaxf(-1.f, fminf(1.f, orr + ck));   /* the click rides on top: keep it all in range */
        if (or_on) {   /* taping what you hear */
            if (or_w - __atomic_load_n(&or_r, __ATOMIC_ACQUIRE) < OR_N) {
                unsigned k = (or_w & (OR_N - 1)) * 2;
                orbuf[k] = (int16_t)lrintf(fmaxf(-1.f, fminf(1.f, ol)) * 32767.f);
                orbuf[k + 1] = (int16_t)lrintf(fmaxf(-1.f, fminf(1.f, orr)) * 32767.f);
                __atomic_store_n(&or_w, or_w + 1, __ATOMIC_RELEASE);
            }
        }
    }

    float k = expf(-(float)n / (0.3f * (float)RATE));
    for (int t = 0; t < NTRK; t++) peak[t] = fmaxf(bpk[t], peak[t] * k);
    in_peak = fmaxf(bin, in_peak * k);
    out_peak = fmaxf(bout, out_peak * k);
}

void engine_duck(int down) { duck_target = down ? 0.f : 1.f; if (down) duck = 0.f; }

/* ---------- the transport ---------- */

void engine_play(void)
{
    lock();
    playing = 1; stop_pending = 0; full = 0;
    unlock();
}

void engine_stop(void)
{
    lock();
    if (rec_trk >= 0 && trig_take && !loop_on) { finish(); unlock(); return; }
    if (rec_trk >= 0 && rec_tail == 0) { rec_tail = latency > 0 ? latency : 1; stop_pending = rec_tail + 1; }
    else if (rec_trk >= 0) stop_pending = rec_tail + 1;
    else playing = 0;
    shuttle_dir = 0;
    unlock();
}

static void begin_take(int t)
{
    rec_trk2 = pair_on && !bench[t ^ 1].on ? (t ^ 1) : -1;
    u_valid = 1; u_trk = t; u_trk2 = rec_trk2; u_redo = 0; u_broken = 0; u_what = "TAKE";
    u_alo = u_ahi = u_blo = u_bhi = 0;
    u_len = len; u_has_mute = 0; u_has_bench = 0;
    rec_trk = t; rec_tail = 0; trig_take = 0; sil_n = 0; return_to = -1; trim_want = 0;
    take_n = 0;
}

void engine_punch(int t)
{
    if (t < 0 || t >= NTRK || cal_state == CAL_RUNNING || bench[t].on) return;
    lock();
    if (rec_trk == t && rec_tail == 0) rec_tail = latency > 0 ? latency : 1;   /* punch out, catching the last moment */
    else {
        if (rec_trk >= 0) end_take();
        arm_trk = -1;
        begin_take(t);
        stop_pending = 0;
        shuttle_dir = 0;
        playing = 1;
        full = 0;
        if (pos < (double)latency && !loop_on) pos = (double)latency;   /* nothing gets lost off the start */
    }
    unlock();
}

void engine_shuttle(int dir)
{
    lock();
    if (dir && rec_trk >= 0) { end_take(); stop_pending = 0; }
    if (dir) return_to = -1;
    shuttle_dir = dir; shuttle_spd = 0.f;
    unlock();
}

void engine_scrub(float v)
{
    lock();
    if (v != 0.f && rec_trk >= 0) { end_take(); stop_pending = 0; }
    if (v != 0.f) return_to = -1;
    shuttle_dir = v > 0.f ? 1 : v < 0.f ? -1 : 0;
    shuttle_spd = fminf(12.f, fabsf(v));
    unlock();
}

void engine_locate(double p)
{
    lock();
    if (rec_trk >= 0) { end_take(); stop_pending = 0; }
    return_to = -1;
    if (p < 0) p = 0;
    if (p > (double)(CAP - 2)) p = (double)(CAP - 2);
    pos = p;
    if (p == 0) for (int t = 0; t < NTRK; t++) bph[t] = 0;   /* back to the start: every loop lines up again */
    for (int t = 0; t < NTRK; t++) bratio[t] = bench_ratio(&bench[t]);   /* a jump: no glide */
    unlock();
}

void engine_arm(int t)
{
    lock();
    arm_trk = (t >= 0 && t < NTRK && !bench[t].on && !(pair_on && bench[t ^ 1].on) && cal_state != CAL_RUNNING) ? t : -1;
    unlock();
}
void engine_set_trigger(float db) { lock(); arm_th = powf(10.f, db / 20.f); unlock(); }
void engine_set_silence_stop(float secs) { lock(); sil_max = secs > 0.f ? (long)(secs * (float)RATE) : 0; unlock(); }
void engine_finish_take(void) { lock(); finish(); unlock(); }

void engine_set_pair(int on) { lock(); if (rec_trk < 0) pair_on = on ? 1 : 0; unlock(); }
void engine_set_grid(int on, long origin)
{
    lock(); grid_on = on; grid_origin = origin < 0 ? 0 : origin; unlock();
}

void engine_set_click(int mode, float bpm)
{
    lock();
    click_mode = mode; click_bpm = bpm < 30.f ? 30.f : bpm > 300.f ? 300.f : bpm;
    unlock();
}

/* after a take that silence ended: its quiet tail goes back to what was on the tape (the main loop calls this) */
void engine_tidy(void)
{
    lock();
    int go = trim_ready, t1 = trim_t1, t2 = trim_t2;
    long a = trim_a, b = trim_b, ul = u_len;
    trim_ready = 0;
    int ok = go && u_valid && u_trk == t1 && !u_redo && a < b && rec_trk < 0;
    unlock();
    if (!ok) return;
    for (long p = a; p < b; p++) {
        if (!(in_seg(p, u_alo, u_ahi) || in_seg(p, u_blo, u_bhi))) continue;
        T[t1][p] = UB[p];
        if (t2 >= 0) T[t2][p] = UB2[p];
    }
    ov_rebuild(t1, a, b);
    if (t2 >= 0) ov_rebuild(t2, a, b);
    lock();
    if (len > ul && len <= b + RATE) len = a > ul ? a : ul;
    dirty |= 1u << t1;
    if (t2 >= 0) dirty |= 1u << t2;
    unlock();
}

/* ---------- copy, cut and paste: a stretch of one track ---------- */

long engine_copy(int t, long a, long b)
{
    if (t < 0 || t >= NTRK) return 0;
    if (a < 0) a = 0;
    if (b > len) b = len;
    if (b <= a) return 0;
    int16_t *c = realloc(clip, (size_t)(b - a) * sizeof(int16_t));
    if (!c) return 0;
    memcpy(c, T[t] + a, (size_t)(b - a) * sizeof(int16_t));
    lock(); clip = c; clip_n = b - a; unlock();
    return b - a;
}

static int edit_begin(int t, long a, long b, const char *what)
{
    lock();
    int ok = !bench[t].on && cal_state != CAL_RUNNING;
    if (ok && rec_trk >= 0) { end_take(); stop_pending = 0; }
    if (ok) {
        u_valid = 1; u_trk = t; u_trk2 = -1; u_what = what; u_redo = 0; u_broken = 0;
        u_alo = a; u_ahi = b; u_blo = u_bhi = 0;
        u_len = len; u_has_mute = 0; u_has_bench = 0;
    }
    unlock();
    if (ok) memcpy(UB + a, T[t] + a, (size_t)(b - a) * sizeof(int16_t));
    return ok;
}
static void edit_end(int t, long a, long b)
{
    ov_rebuild(t, a, b);
    lock();
    if (b > len) len = b;
    dirty |= 1u << t;
    unlock();
}

long engine_cut(int t, long a, long b)
{
    long n = engine_copy(t, a, b);
    if (n <= 0) return n;
    if (a < 0) a = 0;
    if (!edit_begin(t, a, a + n, "CUT")) return -2;
    memset(T[t] + a, 0, (size_t)n * sizeof(int16_t));
    edit_end(t, a, a + n);
    return n;
}

/* lays the clipboard from here: replacing, or on top when takes add */
long engine_paste(int t, long at)
{
    if (t < 0 || t >= NTRK || !clip || clip_n <= 0) return 0;
    if (at < 0) at = 0;
    long n = clip_n;
    if (at + n > CAP) n = CAP - at;
    if (n <= 0) return 0;
    if (!edit_begin(t, at, at + n, "PASTE")) return -2;
    for (long i = 0; i < n; i++) {
        float v = (float)clip[i] / 32767.f;
        if (rec_mode == MODE_ADD) v += (float)T[t][at + i] / 32767.f * add_keep;
        v = v > 1.f ? 1.f : v < -1.f ? -1.f : v;
        T[t][at + i] = (int16_t)lrintf(v * 32767.f);
    }
    edit_end(t, at, at + n);
    return n;
}

void engine_loop_mark(void)
{
    lock();
    long here = (long)pos, minlen = RATE / 4;
    if (loop_stage == 0) { loop_in = here; loop_stage = 1; }
    else if (loop_stage == 1) {
        long a = loop_in < here ? loop_in : here, b = loop_in < here ? here : loop_in;
        if (b - a >= minlen) {
            loop_in = a; loop_out = b; loop_on = 1; loop_stage = 2;
            if (here >= loop_out) pos = (double)loop_in + (pos - (double)loop_out);   /* round we go, right now */
        }
    } else { loop_on = 0; loop_stage = 0; }
    meta_dirty = 1;
    unlock();
}

void engine_loop_restore(int stage, int on, long in, long out)
{
    lock();
    loop_stage = stage < 0 || stage > 2 ? 0 : stage; loop_on = on && loop_stage == 2; loop_in = in; loop_out = out;
    meta_dirty = 1;
    unlock();
}

void engine_loop_set(int on, long in, long out)
{
    lock();
    if (on && out - in >= RATE / 4 && in >= 0) { loop_in = in; loop_out = out; loop_on = 1; loop_stage = 2; }
    else { loop_on = 0; loop_stage = 0; }
    unlock();
}

/* ---------- the tracks ---------- */

void engine_set_vol(int t, float v) { if (t < 0 || t >= NTRK) return; lock(); vol[t] = v < 0 ? 0 : v > 1.25f ? 1.25f : v; gains(); meta_dirty = 1; unlock(); }
void engine_set_pan(int t, float p) { if (t < 0 || t >= NTRK) return; lock(); pan[t] = p < -1 ? -1 : p > 1 ? 1 : p; gains(); meta_dirty = 1; unlock(); }
void engine_set_mute(int t, int on) { if (t < 0 || t >= NTRK) return; lock(); mute[t] = on; gains(); meta_dirty = 1; unlock(); }
void engine_set_solo(int t, int on) { if (t < 0 || t >= NTRK) return; lock(); solo[t] = on; gains(); meta_dirty = 1; unlock(); }

static void ov_rebuild(int t, long a, long b)
{
    if (a < 0) a = 0;
    if (b > CAP) b = CAP;
    if (b <= a) return;
    long b0 = a / OVB, b1 = (b - 1) / OVB;
    for (long k = b0; k <= b1 && k < NOV; k++) {
        long s = k * OVB, e = s + OVB;
        if (e > CAP) e = CAP;
        int m = 0;
        for (long i = s; i < e; i++) { int v = T[t][i] < 0 ? -T[t][i] : T[t][i]; if (v > m) m = v; }
        int q = m * 255 / 32767;
        OV[t][k] = (uint8_t)(q > 255 ? 255 : q);
    }
}

static void swap_range_b(int t, int16_t *B, long a, long b)
{
    const long CH = 8192;
    for (long s = a; s < b; s += CH) {
        long e = s + CH < b ? s + CH : b;
        for (long i = s; i < e; i++) { int16_t x = T[t][i]; T[t][i] = B[i]; B[i] = x; }
    }
    ov_rebuild(t, a, b);
}
static void swap_range(int t, long a, long b)
{
    const long CH = 8192;   /* in pieces: the audio thread only reads while this happens */
    for (long s = a; s < b; s += CH) {
        long e = s + CH < b ? s + CH : b;
        for (long i = s; i < e; i++) { int16_t x = T[t][i]; T[t][i] = UB[i]; UB[i] = x; }
    }
    ov_rebuild(t, a, b);
}

void engine_undo(void)
{
    lock();
    if (rec_trk >= 0) { end_take(); stop_pending = 0; }
    int ok = u_valid && u_trk >= 0;
    unlock();
    if (!ok) return;
    int t = u_trk;
    swap_range(t, u_alo, u_ahi);
    swap_range(t, u_blo, u_bhi);
    if (u_trk2 >= 0) { swap_range_b(u_trk2, UB2, u_alo, u_ahi); swap_range_b(u_trk2, UB2, u_blo, u_bhi); }
    lock();
    long l2 = len; len = u_len; u_len = l2;
    if (u_has_mute) {
        for (int k = 0; k < NTRK; k++) { int m = mute[k]; mute[k] = u_mute[k]; u_mute[k] = m; }
        gains();
        meta_dirty = 1;
    }
    if (u_has_bench) { BenchSet b = bench[t]; bench[t] = u_bench; u_bench = b; bph[t] = 0; }
    u_redo = !u_redo;
    dirty |= 1u << t;
    if (u_trk2 >= 0) dirty |= 1u << u_trk2;
    unlock();
}

static void whole_track_undo(int t)
{
    u_trk2 = -1; u_what = "CHANGE";
    u_valid = 1; u_trk = t; u_redo = 0; u_broken = 0;
    u_alo = 0; u_ahi = len; u_blo = u_bhi = 0;
    u_len = len; u_has_mute = 0; u_has_bench = 0;
    memcpy(UB, T[t], (size_t)len * sizeof(int16_t));
}

int engine_clear(int t)
{
    if (t < 0 || t >= NTRK) return 0;
    lock();
    if (rec_trk >= 0) { end_take(); stop_pending = 0; }
    unlock();
    whole_track_undo(t);
    u_what = "CLEAR";
    memset(T[t], 0, (size_t)len * sizeof(int16_t));
    memset(OV[t], 0, (size_t)NOV);
    lock(); dirty |= 1u << t; unlock();
    return 1;
}

int engine_bounce(int target)
{
    if (target < 0 || target >= NTRK) return 0;
    lock();
    if (rec_trk >= 0) { end_take(); stop_pending = 0; }
    int anysolo = 0, src[NTRK], ns = 0;
    float g[NTRK];
    for (int t = 0; t < NTRK; t++) anysolo |= solo[t];
    for (int t = 0; t < NTRK; t++) {
        src[t] = !mute[t] && (!anysolo || solo[t]) && vol[t] > 0.f;
        g[t] = vol[t];
        if (src[t] && t != target) ns++;
    }
    unlock();
    if (!ns || len <= 0) return 0;
    whole_track_undo(target);
    u_what = "BOUNCE";
    u_has_mute = 1;
    for (int t = 0; t < NTRK; t++) { u_mute[t] = mute[t]; }
    for (long i = 0; i < len; i++) {
        float s = 0.f;
        for (int t = 0; t < NTRK; t++) if (src[t]) s += (float)(t == target ? UB[i] : T[t][i]) * g[t];
        s /= 32767.f;
        if (s > 1.f) s = 1.f;
        if (s < -1.f) s = -1.f;
        T[target][i] = (int16_t)lrintf(s * 32767.f);
    }
    ov_rebuild(target, 0, len);
    lock();
    for (int t = 0; t < NTRK; t++) if (src[t] && t != target) mute[t] = 1;
    vol[target] = 1.f;
    gains();
    dirty |= 1u << target;
    meta_dirty = 1;
    unlock();
    return 1;
}

/* ---------- settings ---------- */

void engine_set_rec_mode(int m) { lock(); rec_mode = m; unlock(); }
void engine_set_add_keep(float k) { lock(); add_keep = k < 0 ? 0 : k > 1 ? 1 : k; unlock(); }
void engine_set_monitor(int m) { lock(); monitor = m; unlock(); }
void engine_set_in_gain(float db) { lock(); in_gain = powf(10.f, db / 20.f); unlock(); }
void engine_set_level(float db) { lock(); level = powf(10.f, db / 20.f); unlock(); }
void engine_set_latency(long s) { lock(); if (cal_state != CAL_RUNNING && rec_trk < 0) latency = s < 0 ? 0 : s; unlock(); }

void engine_calibrate(void)
{
    lock();
    if (rec_trk >= 0) end_take();
    arm_trk = -1; return_to = -1;
    playing = 0; speed = 0.f; shuttle_dir = 0; stop_pending = 0;
    cal_state = CAL_RUNNING;
    cal_t = 0; cal_clicks = 0; cal_found = 0; cal_waiting = 0; cal_noise = 0.f;
    unlock();
}

void engine_view(EngineView *v)
{
    lock();
    v->playing = playing || speed != 0.f;
    v->rec_track = rec_tail ? -1 : rec_trk;
    v->armed = arm_trk;
    v->rec_track2 = rec_tail ? -1 : rec_trk2;
    v->armed2 = pair_on && arm_trk >= 0 ? (arm_trk ^ 1) : -1;
    v->pair = pair_on;
    v->clip_len = clip_n;
    v->click = click_mode; v->beat_n = beat_n; v->beat_acc = beat_acc;
    v->undo_track2 = u_trk2; v->undo_what = u_what;
    v->silence_ends = sil_ends;
    v->take_from = take_from;
    v->shuttle = shuttle_dir;
    v->pos = pos; v->speed = speed;
    v->len = len; v->cap = CAP; v->rate = RATE;
    v->loop_on = loop_on; v->loop_stage = loop_stage;
    v->loop_in = loop_in; v->loop_out = loop_out;
    for (int t = 0; t < NTRK; t++) {
        v->vol[t] = vol[t]; v->pan[t] = pan[t]; v->mute[t] = mute[t]; v->solo[t] = solo[t];
        v->peak[t] = peak[t];
    }
    v->in_peak = in_peak; v->out_peak = out_peak;
    v->rec_mode = rec_mode; v->add_keep = add_keep; v->monitor = monitor;
    v->can_undo = u_valid && rec_trk < 0 && !u_broken; v->undo_track = u_trk; v->undo_is_redo = u_redo;
    v->cal_state = cal_state; v->cal_ms = cal_ms;
    v->latency = latency;
    v->full = full;
    long nb = OVB > 0 ? len / OVB + 1 : 0;
    for (int t = 0; t < NTRK; t++) {
        v->bench_on[t] = bench[t].on;
        v->bench_src[t] = 0; v->bench_phase[t] = 0;
        if (bench[t].on) {
            double L = (double)(bench[t].out - bench[t].in);
            double u = fmod(bph[t] + (double)bench[t].shift, L);
            v->bench_src[t] = bench[t].rev ? (double)bench[t].out - u : (double)bench[t].in + u;
            v->bench_phase[t] = (float)(bph[t] / L);
        }
    }
    v->outrec = or_on;
    v->previewing = pv_tgt > 0.f;
    for (int t = 0; t < NTRK; t++) v->bend[t] = bend[t];
    unlock();
    for (int t = 0; t < NTRK; t++) {
        int u = 0;
        for (long k = 0; k < nb && k < NOV && !u; k++) if (OV[t][k] > 1) u = 1;
        v->used[t] = u;
    }
}

const uint8_t *engine_overview(int t, int *nblocks, int *block)
{
    if (nblocks) *nblocks = NOV;
    if (block) *block = OVB;
    return (t >= 0 && t < NTRK) ? OV[t] : NULL;
}

/* ---------- tapes ---------- */

int16_t *engine_track(int t) { return (t >= 0 && t < NTRK) ? T[t] : NULL; }

void engine_new_tape(void)
{
    lock();
    end_take();
    arm_trk = -1; return_to = -1; take_from = -1;
    playing = 0; speed = 0.f; shuttle_dir = 0; stop_pending = 0; pos = 0.0;
    long old = len;
    len = 0; loop_on = 0; loop_stage = 0; loop_in = loop_out = 0; full = 0;
    for (int t = 0; t < NTRK; t++) { vol[t] = .8f; pan[t] = 0.f; mute[t] = solo[t] = 0; peak[t] = 0.f; }
    gains();
    u_valid = 0; u_trk = -1; u_trk2 = -1; click_anchor = 0; trim_ready = 0;
    memset(bench, 0, sizeof(bench));
    memset(bend, 0, sizeof(bend));
    dirty = 0; meta_dirty = 0;
    unlock();
    for (int t = 0; t < NTRK; t++) {
        memset(T[t], 0, (size_t)(old + 2 < CAP ? old + 2 : CAP) * sizeof(int16_t));
        memset(OV[t], 0, (size_t)NOV);
    }
}

void engine_loaded(long l)
{
    if (l < 0) l = 0;
    if (l > CAP) l = CAP;
    for (int t = 0; t < NTRK; t++) ov_rebuild(t, 0, l);
    lock();
    arm_trk = -1; return_to = -1; take_from = -1;
    len = l;
    dirty = 0; meta_dirty = 0;
    unlock();
}

unsigned engine_take_dirty(void)
{
    lock();
    unsigned d = dirty;
    dirty = 0;
    unlock();
    return d;
}

int engine_meta_dirty(void)
{
    lock();
    int d = meta_dirty;
    meta_dirty = 0;
    unlock();
    return d;
}

void engine_render_begin(void)
{
    lock();
    for (int t = 0; t < NTRK; t++) { r_bench[t] = bench[t]; r_bph[t] = 0; }
    unlock();
}

void engine_render_mix(float *lr, long from, int n)
{
    float a[NTRK], b[NTRK];
    const long xf = RATE / 100;
    lock();
    for (int t = 0; t < NTRK; t++) { a[t] = gl[t]; b[t] = gr[t]; }
    unlock();
    for (int i = 0; i < n; i++) {
        long p = from + i;
        float ol = 0.f, orr = 0.f;
        for (int t = 0; t < NTRK; t++) {
            float v;
            if (r_bench[t].on) {
                v = bench_read(T[t], CAP, &r_bench[t], r_bph[t], xf, NULL);
                r_bph[t] = bench_step(r_bph[t], bench_ratio(&r_bench[t]), &r_bench[t]);
            } else v = smp(t, p);
            ol += v * a[t]; orr += v * b[t];
        }
        if (ol > 0.9f) ol = 0.9f + 0.1f * tanhf((ol - 0.9f) * 10.f);
        if (ol < -0.9f) ol = -0.9f + 0.1f * tanhf((ol + 0.9f) * 10.f);
        if (orr > 0.9f) orr = 0.9f + 0.1f * tanhf((orr - 0.9f) * 10.f);
        if (orr < -0.9f) orr = -0.9f + 0.1f * tanhf((orr + 0.9f) * 10.f);
        lr[2 * i] = ol; lr[2 * i + 1] = orr;
    }
}

/* ---------- the bench ---------- */

void engine_bench_get(int t, BenchSet *b)
{
    if (t < 0 || t >= NTRK) { memset(b, 0, sizeof(*b)); return; }
    lock(); *b = bench[t]; unlock();
}

void engine_bench_set(int t, const BenchSet *b)
{
    if (t < 0 || t >= NTRK) return;
    BenchSet s = *b;
    long minlen = RATE / 20;
    if (!s.on && s.out <= s.in) memset(&s, 0, sizeof(s));   /* a cleared bench stays cleared */
    lock();
    if (!s.on && s.out == 0) { bench[t] = s; meta_dirty = 1; unlock(); return; }
    long top = len > minlen ? len : minlen;
    if (s.in < 0) s.in = 0;
    if (s.in > top - minlen) s.in = top - minlen;
    if (s.out > top) s.out = top;
    if (s.out < s.in + minlen) s.out = s.in + minlen;
    long L = s.out - s.in;
    s.shift %= L; if (s.shift < 0) s.shift += L;
    if (s.semi < -24.f) s.semi = -24.f;
    if (s.semi > 24.f) s.semi = 24.f;
    if (s.rev != 1) s.rev = 0;   /* forwards or backwards (old tapes may say 2: grains, now gone, so forwards) */
    if (s.on && !bench[t].on) {
        if (rec_trk == t) end_take();
        double ph = pos - (double)s.in;
        bph[t] = ph >= 0 && ph < (double)L ? ph : 0;
        bratio[t] = 1.0;   /* it was playing at normal speed: glide from there */
    } else if (s.on && bench[t].on && s.rev != bench[t].rev && s.in == bench[t].in && s.out == bench[t].out) {
        /* turn the tape round where it is, not at the other end of the loop */
        double u = fmod(bph[t] + (double)bench[t].shift, (double)L);
        if (u < 0) u += (double)L;
        double nb = fmod((double)L - u - (double)s.shift, (double)L);
        bph[t] = nb < 0 ? nb + (double)L : nb;
    }
    if (bph[t] >= (double)L) bph[t] = fmod(bph[t], (double)L);
    bench[t] = s;
    if (!playing) bratio[t] = bench_ratio(&s);   /* stopped: it starts at its speed, clean */
    meta_dirty = 1;
    unlock();
}

int engine_bench_print(int t)
{
    if (t < 0 || t >= NTRK) return 0;
    lock();
    if (rec_trk >= 0) { end_take(); stop_pending = 0; }
    BenchSet s = bench[t];
    long a = loop_on ? loop_in : 0, b = loop_on ? loop_out : len;
    int ok = s.on && b > a;
    if (ok) bench[t].on = 0;
    unlock();
    if (!ok) return 0;
    whole_track_undo(t);
    u_what = "PRINT";
    u_has_bench = 1; u_bench = s;
    const long xf = RATE / 100;
    const double step = bench_ratio(&s);
    double ph = 0;
    for (long i = a; i < b; i++) {
        float v = bench_read(UB, len, &s, ph, xf, NULL);
        ph = bench_step(ph, step, &s);
        if (v > 1.f) v = 1.f;
        if (v < -1.f) v = -1.f;
        T[t][i] = (int16_t)lrintf(v * 32767.f);
    }
    ov_rebuild(t, 0, len);
    lock(); dirty |= 1u << t; meta_dirty = 1; unlock();
    return 1;
}

/* ---------- the left stick ---------- */

void engine_bend(int t, float semi)
{
    lock();
    memset(bend, 0, sizeof(bend));
    if (t >= 0 && t < NTRK) bend[t] = fminf(3.f, fmaxf(-3.f, semi));
    unlock();
}

void engine_outrec(int on)
{
    lock();
    if (on && !or_on) __atomic_store_n(&or_r, __atomic_load_n(&or_w, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
    or_on = on;
    unlock();
}
int engine_outrec_take(int16_t *lr, int max)
{
    unsigned r = __atomic_load_n(&or_r, __ATOMIC_RELAXED), w = __atomic_load_n(&or_w, __ATOMIC_ACQUIRE);
    int n = 0;
    while (r != w && n < max) { unsigned k = (r & (OR_N - 1)) * 2; lr[2 * n] = orbuf[k]; lr[2 * n + 1] = orbuf[k + 1]; r++; n++; }
    __atomic_store_n(&or_r, r, __ATOMIC_RELEASE);
    return n;
}

void engine_preview(const float *lr, long frames)
{
    lock();
    if (lr) { pv_buf = lr; pv_n = frames; pv_p = 0; pv_tgt = 1.f; }
    else pv_tgt = 0.f;
    unlock();
}

int engine_import_begin(int t, long end)
{
    if (t < 0 || t >= NTRK) return 0;
    lock();
    int ok = !bench[t].on;
    if (ok && rec_trk >= 0) { end_take(); stop_pending = 0; }
    pv_g = 0.f; pv_tgt = 0.f;
    unlock();
    if (!ok) return 0;
    if (end > CAP) end = CAP;
    long hi = end > len ? end : len;
    u_valid = 1; u_trk = t; u_trk2 = -1; u_what = "WAV"; u_redo = 0; u_broken = 0;
    u_alo = 0; u_ahi = hi; u_blo = u_bhi = 0;
    u_len = len; u_has_mute = 0; u_has_bench = 0;
    memcpy(UB, T[t], (size_t)hi * sizeof(int16_t));
    return 1;
}
void engine_import_end(int t, long end)
{
    if (t < 0 || t >= NTRK) return;
    if (end > CAP) end = CAP;
    ov_rebuild(t, 0, end > len ? end : len);
    lock();
    if (end > len) len = end;
    dirty |= 1u << t;
    unlock();
}
