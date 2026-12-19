/* FERRIC - the screens (see view.h) */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "view.h"
#include "qr.h"
#include "draw.h"

#define TAU_F 6.2831853f

const char *TAB_NAMES[TAB_COUNT] = { "DECK", "BENCH", "FX", "WEATHER", "MIXER", "SHELF", "SETUP" };

static inline Col cc(float r, float g, float b) { return col(r * 255.f, g * 255.f, b * 255.f); }
static Col BG, PANEL, DEEP, INK, DIM, FAINT, ACC, RED, TRK[NTRK], WOOD, WOOD2, GLOWC;
/* the hardware: VU faces and their printing, rubber knobs and fader caps (body, top, marker),
 * the counter's drums, the transport keys */
static Col VUF, VUI, KNB, KNT, MARK, DRUM, DRUMI, KEY;

/* the looks: 0 OXIDE (amber phosphor), 1 PORTASTUDIO (printed faceplate), 2 CYANOTYPE (blueprint),
 * 3 PORTA ONE (charcoal moulding, white print, lit VU meters; the default).
 * SETUP > LOOK changes it (and is remembered); -DFERRIC_THEME=n sets the one a fresh install opens with. */
#ifndef FERRIC_THEME
#define FERRIC_THEME 3
#endif
static int THEME = FERRIC_THEME;
const char *LOOK_NAMES[NLOOKS] = { "OXIDE", "PORTASTUDIO", "CYANOTYPE", "PORTA ONE" };
int view_default_look(void) { return FERRIC_THEME; }
void view_set_look(int n) { THEME = n < 0 || n >= NLOOKS ? FERRIC_THEME : n; }
static float SCAN = 1.f;     /* scanline darkness (1 = none) */
static int GLOW = 0;         /* phosphor glow on the big numbers */

/* OXIDE: near-black rust, and one amber phosphor for everything drawn on it.
 * The tracks are four shades of the same amber. The only other colours are
 * RED (recording, clipping, warnings) and the cassettes. */
static void hardware(void)
{
    VUF = col_mix(PANEL, INK, .10f); VUI = INK;
    KNB = DEEP; KNT = col_mix(DEEP, PANEL, .7f); MARK = INK;
    DRUM = DEEP; DRUMI = INK;
    KEY = col_mix(PANEL, INK, .06f);
}

static void colours_(void);
static void colours(void)
{
    colours_();
    hardware();
    if (THEME == 3) {
        VUF = cc(.95f, .87f, .64f); VUI = cc(.13f, .11f, .09f);   /* lit from behind */
        KNB = cc(.075f, .072f, .07f); KNT = cc(.155f, .15f, .145f); MARK = cc(.97f, .96f, .92f);
        DRUM = cc(.05f, .05f, .05f); DRUMI = cc(.95f, .94f, .90f);
        KEY = cc(.25f, .245f, .24f);
    } else if (THEME == 1) {
        VUF = cc(.97f, .94f, .85f); VUI = INK;
        KNB = cc(.13f, .12f, .11f); KNT = cc(.22f, .21f, .19f); MARK = cc(.96f, .94f, .89f);
        DRUM = cc(.13f, .12f, .11f); DRUMI = cc(.96f, .94f, .89f);
        KEY = cc(.80f, .76f, .68f);
    } else if (THEME == 0) {
        VUF = cc(.16f, .085f, .045f);
    }
}

static void colours_(void)
{
    if (THEME == 3) {   /* PORTA ONE: a charcoal moulding printed in white, VU lamps, red for record */
        BG = cc(.135f, .130f, .125f);
        PANEL = cc(.190f, .184f, .178f);
        DEEP = cc(.072f, .070f, .068f);
        INK = cc(.94f, .92f, .86f);
        DIM = cc(.64f, .62f, .58f);
        FAINT = cc(.30f, .29f, .28f);
        ACC = cc(1.f, .76f, .34f);         /* the meter lamps */
        RED = cc(.96f, .22f, .16f);
        TRK[0] = cc(.94f, .92f, .86f);     /* white marker */
        TRK[1] = cc(1.f, .76f, .34f);      /* lamp amber */
        TRK[2] = cc(.96f, .50f, .32f);     /* coral */
        TRK[3] = cc(.56f, .76f, .90f);     /* pale blue */
        WOOD = cc(.30f, .29f, .28f); WOOD2 = cc(.06f, .06f, .06f);   /* a grey shelf */
        GLOWC = cc(1.f, .70f, .30f);
        SCAN = 1.f; GLOW = 0;
        return;
    }
    if (THEME == 1) {   /* PORTASTUDIO: a cream faceplate printed in black, red for record */
        BG = cc(.90f, .87f, .80f);
        PANEL = cc(.84f, .80f, .72f);
        DEEP = cc(.76f, .72f, .64f);
        INK = cc(.10f, .09f, .08f);
        DIM = cc(.42f, .39f, .35f);
        FAINT = cc(.70f, .66f, .59f);
        ACC = cc(.80f, .22f, .12f);
        RED = cc(.86f, .14f, .10f);
        TRK[0] = cc(.80f, .22f, .12f);     /* print red */
        TRK[1] = cc(.12f, .36f, .62f);     /* print blue */
        TRK[2] = cc(.80f, .58f, .08f);     /* mustard */
        TRK[3] = cc(.20f, .48f, .32f);     /* bottle green */
        WOOD = cc(.55f, .40f, .26f); WOOD2 = cc(.38f, .27f, .17f);
        SCAN = 1.f; GLOW = 0;
        return;
    }
    if (THEME == 2) {   /* CYANOTYPE: Prussian blue paper, chalk-white lines */
        BG = cc(.05f, .16f, .32f);
        PANEL = cc(.08f, .22f, .41f);
        DEEP = cc(.03f, .11f, .23f);
        INK = cc(.93f, .96f, 1.f);
        DIM = cc(.52f, .68f, .84f);
        FAINT = cc(.16f, .32f, .52f);
        ACC = cc(1.f, .86f, .36f);         /* one pencil of yellow */
        RED = cc(1.f, .45f, .36f);
        TRK[0] = cc(.93f, .96f, 1.f);      /* chalk */
        TRK[1] = cc(.50f, .86f, .96f);     /* cyan */
        TRK[2] = cc(.98f, .82f, .40f);     /* yellow pencil */
        TRK[3] = cc(.66f, .74f, .98f);     /* periwinkle */
        WOOD = cc(.12f, .27f, .47f); WOOD2 = cc(.03f, .11f, .23f);
        GLOWC = cc(.30f, .55f, .90f);
        SCAN = 1.f; GLOW = 1;
        return;
    }
    GLOWC = cc(1.f, .52f, .14f);
    SCAN = .82f; GLOW = 1;
    BG = cc(.055f, .030f, .022f);
    PANEL = cc(.102f, .054f, .036f);
    DEEP = cc(.030f, .016f, .012f);    /* wells: knobs, fader slots, traces */
    INK = cc(1.f, .70f, .24f);
    DIM = cc(.72f, .48f, .18f);        /* readable on the small screen */
    FAINT = cc(.22f, .11f, .05f);
    ACC = cc(1.f, .80f, .42f);
    RED = cc(1.f, .25f, .14f);         /* record, clip, warnings: the one red, like a record lamp */
    TRK[0] = cc(1.f, .76f, .30f);      /* gold */
    TRK[1] = cc(.93f, .50f, .12f);     /* deep orange */
    TRK[2] = cc(1.f, .90f, .64f);      /* pale */
    TRK[3] = cc(.78f, .56f, .26f);     /* brass */
    WOOD = cc(.20f, .10f, .05f);
    WOOD2 = cc(.11f, .055f, .03f);
}

static float rnd_u(unsigned *r) { *r = *r * 1664525u + 1013904223u; return (float)((*r >> 8) & 0xffff) / 65535.f; }
static unsigned mixh(unsigned h) { h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return h; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static void fmt_time(double s, char *o, int n, int tenths)
{
    if (s < 0) s = 0;
    int m = (int)(s / 60.0), sec = (int)s % 60, d = (int)(s * 10.0) % 10;
    if (tenths) snprintf(o, (size_t)n, "%d:%02d.%d", m, sec, d);
    else snprintf(o, (size_t)n, "%d:%02d", m, sec);
}

/* ---------- a cassette ---------- */

static const float SHELLS[][3] = {
    { .10f, .10f, .11f }, { .80f, .76f, .66f }, { .62f, .16f, .14f }, { .20f, .32f, .50f },
    { .52f, .70f, .62f }, { .78f, .62f, .26f }, { .90f, .89f, .86f }, { .34f, .30f, .40f },
};
static const float STRIPES[][3] = {
    { .90f, .40f, .20f }, { .25f, .55f, .70f }, { .85f, .70f, .25f }, { .60f, .30f, .55f },
    { .30f, .62f, .40f }, { .88f, .45f, .55f }, { .20f, .22f, .30f }, { .70f, .25f, .22f },
};
#define NSHELL (int)(sizeof(SHELLS) / sizeof(SHELLS[0]))

static void reel(float x, float y, float s, float pack, float ang, Col tape, Col hub)
{
    dr_disc(x, y, (6.f + 15.f * pack) * s, tape, 1.f);
    dr_ring(x, y, (6.f + 15.f * pack) * s, col_scale(tape, 1.4f), 0.5f);
    dr_disc(x, y, 6.5f * s, hub, 1.f);
    for (int k = 0; k < 6; k++) {
        float a = ang + (float)k * TAU_F / 6.f;
        dr_line(x + cosf(a) * 2.5f * s, y + sinf(a) * 2.5f * s, x + cosf(a) * 6.f * s, y + sinf(a) * 6.f * s, col_scale(hub, 0.45f), 1.f, 1.2f * s);
    }
    dr_disc(x, y, 2.2f * s, col_scale(hub, 0.3f), 1.f);
}

/* centre cx,cy; s = 1 is 200 x 128. The more a tape has been played, the more it shows:
 * the label yellows and stains, the colours fade, the shell scuffs, a corner peels,
 * the window clouds, and in the end a loop of tape hangs out. */
static void cassette(float cx, float cy, float s, const TapeInfo *ti, float ang, float left, float alpha, int recording)
{
    unsigned h = mixh(ti ? ti->seed : 7u);
    float wear = store_age(ti);
    const float *sh = SHELLS[h % NSHELL], *st = STRIPES[(h >> 5) % NSHELL];
    Col shell = cc(sh[0], sh[1], sh[2]), stripe = cc(st[0], st[1], st[2]);
    float lum = sh[0] * .3f + sh[1] * .59f + sh[2] * .11f;
    Col edge = lum > .5f ? col_scale(shell, .7f) : col_mix(shell, cc(.94f, .90f, .81f), .25f);
    Col label = col_mix(cc(.93f, .90f, .82f), cc(.80f, .69f, .48f), .65f * wear);
    stripe = col_mix(stripe, label, .55f * wear);
    shell = col_mix(shell, cc(.45f, .42f, .38f), .18f * wear);
    int W = (int)(200 * s), H = (int)(128 * s);
    int x0 = (int)(cx - W / 2), y0 = (int)(cy - H / 2);
    dr_round(x0 + (int)(3 * s), y0 + (int)(4 * s), W, H, (int)(8 * s), cc(0, 0, 0), 0.45f * alpha);
    dr_round(x0, y0, W, H, (int)(8 * s), shell, alpha);
    dr_round_line(x0, y0, W, H, (int)(8 * s), edge, 0.8f * alpha);
    /* scuffs on the shell */
    unsigned r = h * 2654435761u + 1u;
    #define RND() rnd_u(&r)
    int nscuff = (int)(wear * 18.f);
    Col scuff = lum > .5f ? col_scale(shell, .62f) : col_mix(shell, cc(1, 1, 1), .35f);
    for (int k = 0; k < nscuff; k++) {
        float px = cx + (RND() - .5f) * 190 * s, py = cy + (RND() - .5f) * 118 * s, a = RND() * 3.1416f, l = (2.f + 7.f * RND()) * s;
        dr_line(px, py, px + cosf(a) * l, py + sinf(a) * l, scuff, (.35f + .4f * RND()) * alpha, 1.f);
    }
    /* the bottom, where the heads go */
    float by = cy + 36 * s;
    dr_tri(cx - 70 * s, cy + 64 * s, cx - 56 * s, by, cx + 56 * s, by, edge, 0.5f * alpha);
    dr_tri(cx - 70 * s, cy + 64 * s, cx + 56 * s, by, cx + 70 * s, cy + 64 * s, edge, 0.5f * alpha);
    for (int k = -1; k <= 1; k += 2) dr_disc(cx + k * 38 * s, cy + 52 * s, 4 * s, cc(.05f, .05f, .05f), alpha);
    dr_round((int)(cx - 9 * s), (int)(cy + 48 * s), (int)(18 * s), (int)(8 * s), (int)(2 * s), cc(.05f, .05f, .05f), alpha);
    /* screws */
    float sx[5] = { -92, 92, -92, 92, 0 }, sy[5] = { -56, -56, 56, 56, 56 };
    for (int k = 0; k < 5; k++) { dr_disc(cx + sx[k] * s, cy + sy[k] * s, 3.f * s, col_scale(edge, .8f), alpha); dr_line(cx + sx[k] * s - 2 * s, cy + sy[k] * s, cx + sx[k] * s + 2 * s, cy + sy[k] * s, cc(.1f, .1f, .1f), alpha, 1); }
    /* the label */
    int lx = (int)(cx - 84 * s), ly = (int)(cy - 54 * s), lw = (int)(168 * s), lh = (int)(84 * s);
    dr_round(lx, ly, lw, lh, (int)(3 * s), label, alpha);
    dr_blend(lx, (int)(cy - 34 * s), lw, (int)(10 * s), stripe, alpha);
    dr_blend(lx, (int)(cy + 14 * s), lw, (int)(4 * s), stripe, 0.8f * alpha);
    if (wear > .15f) {   /* stains and creases */
        int nst = (int)(wear * 4.f);
        for (int k = 0; k < nst; k++) dr_ellipse(lx + RND() * lw, ly + RND() * lh, (4.f + 9.f * RND()) * s, (3.f + 6.f * RND()) * s, cc(.55f, .42f, .25f), (.10f + .12f * wear) * alpha);
        int ncr = (int)(wear * 3.f);
        for (int k = 0; k < ncr; k++) { float ya = ly + RND() * lh, yb = ly + RND() * lh; dr_line((float)lx, ya, (float)(lx + lw), yb, col_scale(label, .8f), .35f * alpha, 1.f); }
    }
    if (ti) {
        int ts = s >= 1.6f ? 2 : 1;
        char nm[32];
        snprintf(nm, sizeof(nm), "%s", ti->name);
        int maxc = (int)(lw - 8 * s) / (6 * ts);
        if ((int)strlen(nm) > maxc && maxc > 0) nm[maxc] = 0;
        dr_text(lx + (int)(5 * s), ly + (int)(5 * s), nm, ts, cc(.16f, .14f, .13f), alpha);
        char no[12];
        snprintf(no, sizeof(no), "%d", ti->id);
        if (s >= 0.9f && ti->id > 0) dr_text_r(lx + lw - (int)(5 * s), ly + (int)(5 * s), no, 1, cc(.45f, .40f, .36f), alpha);
        /* the sound's shape along the label */
        float sx0 = cx - 80 * s, sw = 160 * s, smid = cy + 22 * s;
        for (int i = 0; i < STRIP_N; i++) {
            float a = sqrtf(ti->strip[i] / 255.f) * 5.f * s;
            float x = sx0 + sw * (i + .5f) / STRIP_N;
            if (a > 0.4f) dr_line(x, smid - a, x, smid + a, stripe, 0.9f * alpha, fmaxf(1.f, 1.6f * s));
        }
    }
    /* the window and the reels */
    int wx = (int)(cx - 52 * s), wy = (int)(cy - 22 * s), ww = (int)(104 * s), wh = (int)(30 * s);
    dr_round(wx, wy, ww, wh, (int)(12 * s), cc(.12f, .10f, .09f), alpha);
    Col tape = cc(.30f, .19f, .12f);
    reel(cx - 30 * s, cy - 7 * s, s * 0.82f, clampf(left, 0, 1), ang, tape, cc(.92f, .90f, .86f));
    reel(cx + 30 * s, cy - 7 * s, s * 0.82f, clampf(1.f - left, 0, 1), ang + 0.6f, tape, cc(.92f, .90f, .86f));
    dr_round_line(wx, wy, ww, wh, (int)(12 * s), cc(.5f, .5f, .5f), 0.4f * alpha);
    if (wear > .3f) dr_round(wx, wy, ww, wh, (int)(12 * s), cc(.75f, .70f, .62f), (wear - .3f) * .22f * alpha);   /* the window clouds */
    if (wear > .4f) {   /* a corner of the label lifts */
        float c = (wear - .4f) * 22.f * s, ax = (float)(lx + lw), ay = (float)ly;
        dr_tri(ax - c, ay, ax, ay, ax, ay + c, shell, alpha);
        dr_tri(ax - c, ay, ax, ay + c, ax - c * .9f, ay + c * .9f, col_scale(label, .75f), alpha);
    }
    if (wear > .85f) {   /* played to bits: a loop of tape hangs out */
        Col tp = cc(.30f, .19f, .12f);
        float bx = cx + 12 * s, by2 = cy + 64 * s;
        dr_line(bx, by2, bx + 4 * s, by2 + 9 * s, tp, alpha, 1.5f * s);
        dr_line(bx + 4 * s, by2 + 9 * s, bx + 14 * s, by2 + 7 * s, tp, alpha, 1.5f * s);
        dr_line(bx + 14 * s, by2 + 7 * s, bx + 18 * s, by2, tp, alpha, 1.5f * s);
    }
    #undef RND
    if (recording) dr_disc(cx + 74 * s, cy - 40 * s, 4 * s, RED, alpha * (0.6f + 0.4f * sinf((float)ang * 3.f)));
}

/* ---------- common parts ---------- */

/* small text that has to be read: the bigger letters when they fit in maxw, the smallest when not */
static int txt(int x, int y, const char *s, int maxw, Col c, float a)
{
    if (dr_text_w(s, TXT_M) <= maxw) return dr_text(x, y - 1, s, TXT_M, c, a);
    return dr_text(x, y, s, 1, c, a);
}
static void txt_r(int rx, int y, const char *s, int maxw, Col c, float a)
{
    if (dr_text_w(s, TXT_M) <= maxw) dr_text_r(rx, y - 1, s, TXT_M, c, a);
    else dr_text_r(rx, y, s, 1, c, a);
}

static void top_bar(const UiState *u)
{
    dr_blend(0, 0, SCR_W, 20, PANEL, 1.f);
    dr_hline(0, SCR_W - 1, 20, DEEP, 1.f);
    /* what sits on the right: the battery, the input, the output, and taping or saving */
    char bat[16] = "", tb[24] = "";
    if (u->battery >= 0) snprintf(bat, sizeof(bat), "%s%d%%", u->charging ? "+" : "", u->battery);
    const char *io = u->in_ok ? "IN OK" : "NO INPUT";
    const char *ol = u->out_label ? u->out_label : "";
    if (u->outrec) { char tt[12]; fmt_time(u->outrec_secs, tt, sizeof(tt), 0); snprintf(tb, sizeof(tb), "TAPING %s", tt); }
    else if (u->saving) snprintf(tb, sizeof(tb), "SAVING");
    /* the bigger letters if it all fits, the smaller ones if not */
    int sz = TXT_M, tabs_w = 0;
    for (int k = 0; k < TAB_COUNT; k++) tabs_w += dr_text_w(TAB_NAMES[k], sz) + 10 + (k == TAB_WEATHER ? 7 : 0);
    int right_w = dr_text_w(io, sz) + 12 + (bat[0] ? dr_text_w(bat, sz) + 12 : 0) + (ol[0] ? dr_text_w(ol, sz) + 12 : 0) + (tb[0] ? dr_text_w(tb, sz) + 22 : 0);
    if (10 + tabs_w + right_w + 8 > SCR_W) sz = 1;
    int ty = sz == TXT_M ? 5 : 7;
    int gap = sz == TXT_M ? 10 : 12;
    int x = 10;
    for (int k = 0; k < TAB_COUNT; k++) {
        int on = k == u->tab;
        int w = dr_text(x, ty, TAB_NAMES[k], sz, on ? INK : DIM, on ? 1.f : .8f);
        dr_blend(x, 16, w, 2, on ? ACC : DEEP, 1.f);   /* a lamp window under each name */
        if (on && THEME != 1) dr_glow(x + w * .5f, 17.f, (float)w * .5f, ACC, .10f);
        if (k == TAB_WEATHER) {   /* room for the dot either way, so the tabs don't shift */
            if (u->wx && u->wx->on) dr_disc(x + w + 4.f, 9.5f, 1.8f, ACC, .6f + .4f * sinf((float)u->t * 1.3f));
            w += 7;
        }
        x += w + gap;
    }
    int rx = SCR_W - 8;
    if (bat[0]) {
        rx -= dr_text_w(bat, sz);
        dr_text(rx, ty, bat, sz, u->battery < 15 ? RED : DIM, 1.f);
        rx -= 12;
    }
    rx -= dr_text_w(io, sz);
    dr_text(rx, ty, io, sz, u->in_ok ? DIM : RED, 1.f);
    rx -= 12;
    if (ol[0]) { rx -= dr_text_w(ol, sz); dr_text(rx, ty, ol, sz, DIM, 1.f); rx -= 12; }
    if (u->outrec) {
        rx -= dr_text_w(tb, sz);
        dr_text(rx, ty, tb, sz, RED, 1.f);
        dr_disc(rx - 6.f, 10.f, 2.5f, RED, .6f + .4f * sinf((float)u->t * 5.f));
    } else if (u->saving) { rx -= dr_text_w(tb, sz); dr_text(rx, ty, tb, sz, ACC, 1.f); }
}

/* the bottom edge: the transport keys. Each part of the hint ("A REC") is a key,
 * the button printed bright and what it does in grey. */
static void hints(const char *s)
{
    dr_blend(0, SCR_H - 18, SCR_W, 18, DEEP, 1.f);
    dr_hline(0, SCR_W - 1, SCR_H - 18, col_mix(DEEP, INK, .12f), 1.f);
    const char *seg[16]; int len[16], n = 0;
    for (const char *p = s; *p && n < 16;) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *q = p;
        while (*q && !(q[0] == ' ' && q[1] == ' ')) q++;
        seg[n] = p; len[n] = (int)(q - p); n++;
        p = q;
    }
    int pad = 4, gap = 3, tw = 0, sz = TXT_M, cw = 8;
    for (int i = 0; i < n; i++) tw += len[i] * cw;
    if (tw + n * 2 * pad + (n - 1) * gap > SCR_W - 6) { pad = 3; gap = 2; }
    if (tw + n * 2 * pad + (n - 1) * gap > SCR_W - 6) {   /* too much for the bigger letters: the smaller ones */
        sz = 1; cw = 6; pad = 4; gap = 3; tw = 0;
        for (int i = 0; i < n; i++) tw += len[i] * cw;
        if (tw + n * 2 * pad + (n - 1) * gap > SCR_W - 6) { pad = 2; gap = 2; }
        if (tw + n * 2 * pad + (n - 1) * gap > SCR_W - 6) { dr_text_c(SCR_W / 2, SCR_H - 12, s, 1, DIM, 1.f); return; }
    }
    int kh = sz == TXT_M ? 15 : 13, ty = sz == TXT_M ? 2 : 4;
    int x = (SCR_W - (tw + n * 2 * pad + (n - 1) * gap)) / 2, y = SCR_H - (sz == TXT_M ? 17 : 16);
    for (int i = 0; i < n; i++) {
        int w = len[i] * cw + 2 * pad;
        dr_round(x, y + 1, w, kh + 1, 2, cc(0, 0, 0), .5f);
        dr_round(x, y, w, kh, 2, KEY, 1.f);
        dr_hline(x + 2, x + w - 3, y, col_mix(KEY, INK, .25f), 1.f);
        char b[96];
        int k = 0;
        while (k < len[i] && seg[i][k] != ' ') k++;
        snprintf(b, sizeof(b), "%.*s", k, seg[i]);
        int bw = dr_text(x + pad, y + ty, b, sz, THEME == 1 ? INK : MARK, 1.f);
        if (k < len[i]) { snprintf(b, sizeof(b), "%.*s", len[i] - k, seg[i] + k); dr_text(x + pad + bw, y + ty, b, sz, DIM, 1.f); }
        x += w + gap;
    }
}

/* a VU meter: lit face, printed scale with its red end, a needle. 0 VU is -3 dB on the tape. */
static float vu_pos(float vu) { return clampf((powf(10.f, vu / 20.f) - .1f) / (1.4125f - .1f), 0.f, 1.f); }
static double vu_now;
static float vu_ball(int x, int y, float v)
{
    static struct { int x, y; float n; double t, pk; } M[12];
    int k = 0;
    while (k < 12 && M[k].t > 0 && !(M[k].x == x && M[k].y == y)) k++;
    if (k == 12) return v;
    if (M[k].t <= 0) { M[k].x = x; M[k].y = y; M[k].n = v; M[k].t = vu_now; }
    double dt = vu_now - M[k].t;
    if (dt <= 0) { M[k].n = v; return v; }   /* a still picture (the screenshots): where it would settle */
    if (dt > 0.5) dt = 0.5;
    M[k].t = vu_now;
    M[k].n += (v - M[k].n) * (1.f - expf(-(float)dt / 0.065f));
    return M[k].n;
}
static int vu_peak(int x, int y, int over)
{
    static struct { int x, y; double until; } P[12];
    int k = 0;
    while (k < 12 && P[k].until != 0 && !(P[k].x == x && P[k].y == y)) k++;
    if (k == 12) return over;
    P[k].x = x; P[k].y = y;
    if (over) P[k].until = vu_now + 0.4;
    else if (P[k].until == 0) P[k].until = -1;
    return vu_now < P[k].until;
}
static void vu(int x, int y, int w, int h, float v, const char *label)
{
    float raw = v;
    v = vu_ball(x, y, v);
    dr_round(x - 3, y - 3, w + 6, h + 6, 4, DEEP, 1.f);
    dr_blend(x, y, w, h, VUF, 1.f);
    dr_blend(x, y, w, 2, col_scale(VUF, .78f), 1.f);
    float cx = x + w * .5f, py = y + h * 1.35f, R = h * 1.18f, sw = .80f;   /* sweep, radians each side */
    static const float T[] = { -20, -10, -7, -5, -3, -1, 0, 1, 2, 3 };
    for (int k = 0; k < (int)(sizeof(T) / sizeof(T[0])); k++) {
        float a = -sw + 2.f * sw * vu_pos(T[k]), big = T[k] == 0 || T[k] == -20 || T[k] == -10 || T[k] == 3;
        Col c = T[k] > 0 ? RED : VUI;
        dr_line(cx + sinf(a) * (R - (big ? 5.f : 3.f)), py - cosf(a) * (R - (big ? 5.f : 3.f)), cx + sinf(a) * R, py - cosf(a) * R, c, 1.f, 1.f);
    }
    for (float f = 0.f; f <= 1.f; f += .02f) {   /* the arc: black, then red past 0 */
        float a = -sw + 2.f * sw * f;
        dr_px((int)(cx + sinf(a) * R), (int)(py - cosf(a) * R), f >= vu_pos(0) ? RED : VUI, 1.f);
        if (f >= vu_pos(0)) dr_px((int)(cx + sinf(a) * (R - 1)), (int)(py - cosf(a) * (R - 1)), RED, 1.f);
    }
    dr_text(x + 4, y + h - 10, label, 1, VUI, .85f);
    dr_text_r(x + w - 4, y + h - 10, "VU", 1, VUI, .55f);
    float d = v > 0.f ? 20.f * log10f(v) : -90.f;
    float a = -sw + 2.f * sw * vu_pos(d + 3.f);
    float r0 = (py - (y + h - 2)) / cosf(a);
    dr_line(cx + sinf(a) * r0, py - cosf(a) * r0, cx + sinf(a) * (R + 2), py - cosf(a) * (R + 2), VUI, 1.f, 1.2f);
    dr_blend(x, y + h - 2, w, 2, col_scale(VUF, .85f), 1.f);
    if (vu_peak(x, y, raw > 0.708f)) dr_disc(x + w - 6.f, y + 6.f, 2.5f, RED, 1.f);   /* the peak lamp, held a moment */
}

/* a rubber knob with a bright marker, its scale printed round it */
static void knob_r(float cx, float cy, float r, float ang, int on, int hot)
{
    for (int k = 0; k <= 10; k++) {
        float a = TAU_F * (0.375f + 0.075f * k);
        dr_disc(cx + cosf(a) * (r + 4.f), cy + sinf(a) * (r + 4.f), k % 5 == 0 ? 1.1f : .7f, col_mix(BG, INK, .6f), 1.f);
    }
    if (hot) dr_ring(cx, cy, r + 2.f, ACC, 1.f);
    dr_disc(cx + 1.f, cy + 2.f, r, cc(0, 0, 0), .45f);
    dr_disc(cx, cy, r, KNB, 1.f);
    for (int k = 0; k < 18; k++) {   /* the knurling round its side */
        float a = k * TAU_F / 18.f;
        dr_line(cx + cosf(a) * (r - 2.f), cy + sinf(a) * (r - 2.f), cx + cosf(a) * (r - .5f), cy + sinf(a) * (r - .5f), KNT, .8f, 1.f);
    }
    dr_disc(cx, cy, r - 3.f, KNT, 1.f);
    Col m = on ? MARK : col_mix(MARK, KNT, .55f);
    dr_line(cx + cosf(ang) * 2.f, cy + sinf(ang) * 2.f, cx + cosf(ang) * (r - 1.f), cy + sinf(ang) * (r - 1.f), m, 1.f, 2.f);
}

/* a dipped fader cap */
static void fader_cap(int cx, int cy, int w, int h, int hot)
{
    dr_round(cx - w / 2 + 1, cy - h / 2 + 2, w, h, 2, cc(0, 0, 0), .5f);
    dr_round(cx - w / 2, cy - h / 2, w, h, 2, KNB, 1.f);
    for (int k = cy - h / 2 + 2; k < cy + h / 2 - 1; k += 2) if (k != cy) dr_hline(cx - w / 2 + 2, cx + w / 2 - 3, k, KNT, 1.f);
    dr_hline(cx - w / 2 + 1, cx + w / 2 - 2, cy, hot ? ACC : MARK, 1.f);
}

/* the counter: each digit on its own drum */
static int counter(int x, int y, const char *s)
{
    int x0 = x;
    for (const char *p = s; *p; p++) {
        char c[2] = { *p, 0 };
        if (*p >= '0' && *p <= '9') {
            dr_round(x, y - 5, 24, 38, 2, DRUM, 1.f);
            dr_text(x + 2, y + 2, c, 4, DRUMI, 1.f);
            dr_blend(x, y - 5, 24, 5, cc(0, 0, 0), .35f);       /* the drum turning away */
            dr_blend(x, y + 28, 24, 5, cc(0, 0, 0), .35f);
            x += 26;
        } else { dr_text(x - 2, y + 2, c, 4, INK, 1.f); x += 14; }
    }
    return x - x0;
}

static void toast(const UiState *u)
{
    if (u->confirm) {
        int w = dr_text_w(u->confirm, TXT_M) + 24;
        dr_round(SCR_W / 2 - w / 2, 150, w, 34, 5, PANEL, .97f);
        dr_round_line(SCR_W / 2 - w / 2, 150, w, 34, 5, RED, 1.f);
        dr_text_c(SCR_W / 2, 163, u->confirm, TXT_M, INK, 1.f);
        return;
    }
    if (!u->toast || u->toast_a <= 0.f) return;
    int w = dr_text_w(u->toast, TXT_M) + 24;
    if (u->tab == TAB_DECK) {   /* the gap between track 4 and the hints */
        dr_blend(0, SCR_H - 33, SCR_W, 15, BG, .96f * u->toast_a);
        dr_round(SCR_W / 2 - w / 2, SCR_H - 33, w, 14, 3, PANEL, u->toast_a);
        dr_text_c(SCR_W / 2, SCR_H - 29, u->toast, TXT_M, INK, u->toast_a);
        return;
    }
    dr_round(SCR_W / 2 - w / 2, SCR_H - 43, w, 22, 5, PANEL, .94f * u->toast_a);
    dr_round_line(SCR_W / 2 - w / 2, SCR_H - 43, w, 22, 5, FAINT, u->toast_a);
    dr_text_c(SCR_W / 2, SCR_H - 36, u->toast, TXT_M, INK, u->toast_a);
}

static void meter_h(int x, int y, int w, int h, float v, Col c)
{
    dr_blend(x, y, w, h, FAINT, 1.f);
    float d = v > 0.f ? 20.f * log10f(v) : -90.f;
    float f = clampf((d + 48.f) / 48.f, 0.f, 1.f);
    int fw = (int)(f * w);
    if (fw > 0) dr_blend(x, y, fw, h, d > -3.f ? RED : c, 1.f);
}

static void meter_v(int x, int y, int w, int h, float v, Col c)
{
    dr_blend(x, y, w, h, FAINT, 1.f);
    float d = v > 0.f ? 20.f * log10f(v) : -90.f;
    float f = clampf((d + 48.f) / 48.f, 0.f, 1.f);
    int fh = (int)(f * h);
    if (fh > 0) dr_blend(x, y + h - fh, w, fh, d > -3.f ? RED : c, 1.f);
}

/* ---------- DECK ---------- */

static void lane_wave_at(int t, int x, int y, int w, int h, double v0, double view_len, Col c, float a)
{
    int nb, blk;
    const uint8_t *ov = engine_overview(t, &nb, &blk);
    float mid = y + h * 0.5f;
    double bpp = view_len / w / blk;   /* overview points per pixel */
    for (int px = 0; px < w; px++) {
        float m = 0.f;
        if (bpp < 1.0) {   /* zoomed in: a smooth line between the points, not steps */
            double fb = (v0 + (px + .5) / w * view_len) / blk - .5;
            long q = (long)floor(fb);
            float f = (float)(fb - q);
            float a = q >= 0 && q < nb ? ov[q] : 0.f, b = q + 1 >= 0 && q + 1 < nb ? ov[q + 1] : 0.f;
            if (q + 1 >= nb) b = a;
            m = a + (b - a) * f;
        } else {
            long b0 = (long)(v0 + (double)px / w * view_len) / blk, b1 = (long)(v0 + (double)(px + 1) / w * view_len) / blk;
            if (b1 <= b0) b1 = b0 + 1;
            for (long q = b0; q < b1 && q < nb; q++) if (ov[q] > m) m = ov[q];
        }
        if (m < 2.f) continue;
        float amp = sqrtf(m / 255.f) * (h * 0.46f);
        dr_vline(x + px, (int)(mid - amp), (int)(mid + amp), c, a);
    }
}
static void lane_wave(int t, int x, int y, int w, int h, double view_len, Col c, float a) { lane_wave_at(t, x, y, w, h, 0, view_len, c, a); }

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

/* a small menu over the screen */
static void menu_box(const char *title, const char *const *items, int n, int row)
{
    int mw = 240, mh = 32 + n * 18, mx = SCR_W / 2 - mw / 2, my = 70;
    dr_round(mx + 3, my + 4, mw, mh, 6, cc(0, 0, 0), .5f);
    dr_round(mx, my, mw, mh, 6, PANEL, 1.f);
    dr_round_line(mx, my, mw, mh, 6, ACC, 1.f);
    if (title) dr_text(mx + 16, my + 9, title, TXT_M, ACC, 1.f);
    for (int i = 0; i < n; i++) {
        int y = my + 26 + i * 18, on = i == row;
        if (on) dr_round(mx + 6, y - 5, mw - 12, 16, 3, DEEP, 1.f);
        dr_text(mx + 16, y, items[i], TXT_M, on ? INK : DIM, 1.f);
    }
}

static void deck(const UiState *u)
{
    const EngineView *e = &u->ev;
    double rate = e->rate;
    /* the cassette, its reels turning with the tape */
    double secs = e->pos / rate;
    float ang = (float)(secs * 2.2);
    double whole = e->len > rate * 60 ? (double)e->len : rate * 60;
    float left = 1.f - (float)(e->pos / (whole * 1.15));
    dr_round(8, 24, 244, 156, 7, DEEP, 1.f);                       /* the well */
    dr_round_line(8, 24, 244, 156, 7, col_mix(DEEP, INK, .14f), 1.f);
    dr_blend(12, 28, 236, 3, cc(0, 0, 0), .35f);
    cassette(130, 102, 1.12f, u->tape, -ang, left, 1.f, e->rec_track >= 0);
    dr_round(12, 28, 236, 148, 5, cc(.04f, .04f, .05f), .16f);    /* the smoked lid */
    dr_line(30, 32, 70, 32, cc(1, 1, 1), .10f, 2.f);
    dr_line(24, 38, 44, 38, cc(1, 1, 1), .07f, 1.f);

    /* the counter and the state */
    int rx = 262;
    char b[64];
    fmt_time(secs, b, sizeof(b), 1);
    int cw = counter(rx, 34, b);
    if (GLOW) dr_bloom(rx - 12, 22, cw + 24, 52, 4, GLOWC, THEME == 2 ? .7f : 1.1f);
    const char *st; Col sc = DIM;
    int armed = e->armed >= 0 && e->rec_track < 0;
    if (e->rec_track >= 0 && e->rec_track2 >= 0) { snprintf(b, sizeof(b), "RECORDING %d+%d", imin(e->rec_track, e->rec_track2) + 1, imax(e->rec_track, e->rec_track2) + 1); st = b; sc = RED; }
    else if (e->rec_track >= 0) { snprintf(b, sizeof(b), "RECORDING TRACK %d", e->rec_track + 1); st = b; sc = RED; }
    else if (armed && e->armed2 >= 0) { snprintf(b, sizeof(b), "ARMED %d+%d: PLAY", imin(e->armed, e->armed2) + 1, imax(e->armed, e->armed2) + 1); st = b; sc = RED; }
    else if (armed) { snprintf(b, sizeof(b), "ARMED %d: WAITING FOR A NOTE", e->armed + 1); st = b; sc = RED; }
    else if (e->shuttle < 0) st = "<< REWIND";
    else if (e->shuttle > 0) st = "WIND >>";
    else if (e->playing) { st = "PLAYING"; sc = INK; }
    else st = "STOPPED";
    if (e->rec_track >= 0) dr_disc(rx + 4, 77, 4, RED, 0.6f + 0.4f * sinf((float)u->t * 6.f));
    else if (armed) dr_ring(rx + 4, 77, 4, RED, 0.55f + 0.45f * sinf((float)u->t * 2.5f));
    int sx = rx + (e->rec_track >= 0 || armed ? 14 : 0);
    txt(sx, 74, st, SCR_W - 12 - sx - (armed ? 0 : 84), sc, 1.f);
    char tl[24];
    fmt_time((double)e->len / rate, tl, sizeof(tl), 0);
    snprintf(b, sizeof(b), "TAPE %s", tl);
    if (!armed) txt_r(SCR_W - 12, 74, b, 80, DIM, 1.f);

    /* loop */
    char li[16], lo[16];
    fmt_time((double)e->loop_in / rate, li, sizeof(li), 1);
    fmt_time((double)e->loop_out / rate, lo, sizeof(lo), 1);
    if (e->loop_stage == 2) snprintf(b, sizeof(b), "LOOP %s - %s", li, lo);
    else if (e->loop_stage == 1) snprintf(b, sizeof(b), "LOOP IN %s  (START AGAIN FOR OUT)", li);
    else snprintf(b, sizeof(b), "NO LOOP");
    txt(rx, 88, b, SCR_W - 12 - rx, e->loop_stage ? ACC : DIM, 1.f);

    snprintf(b, sizeof(b), "TAKES %s", e->rec_mode == MODE_ADD ? "ADD ON" : "REPLACE");
    txt(rx, 101, b, 112, e->rec_mode == MODE_ADD ? ACC : DIM, 1.f);
    if (e->can_undo) {
        if (e->undo_track2 >= 0) snprintf(b, sizeof(b), "X %s %d+%d", e->undo_is_redo ? "REDO" : "UNDO", imin(e->undo_track, e->undo_track2) + 1, imax(e->undo_track, e->undo_track2) + 1);
        else snprintf(b, sizeof(b), "X %s TRACK %d", e->undo_is_redo ? "REDO" : "UNDO", e->undo_track + 1);
        txt_r(SCR_W - 12, 101, b, SCR_W - 12 - rx - 118, DIM, 1.f);
    }

    {   /* two VU meters, IN and OUT */
        int mw = (SCR_W - 12 - rx - 10) / 2;
        vu(rx + 2, 117, mw - 2, 31, e->in_peak, "IN");
        vu(rx + mw + 10, 117, mw - 2, 31, e->out_peak, "OUT");
    }

    {   /* the rack, the weather and the click, folded into one quiet line */
        char q[64] = ""; size_t n = 0;
        int fxn = 0;
        for (int i = 0; i < NPEDAL; i++) fxn += u->fx.on[i] ? 1 : 0;
        if (fxn) n += (size_t)snprintf(q + n, sizeof(q) - n, "FX %d%s", fxn, e->fx_pre ? ">REC" : "");
        if (u->wx && u->wx->on) n += (size_t)snprintf(q + n, sizeof(q) - n, "%sWEATHER", n ? "  " : "");
        if (e->click) n += (size_t)snprintf(q + n, sizeof(q) - n, "%s%.0f BPM", n ? "  " : "", u->bpm);
        if (n) txt(rx, 157, q, SCR_W - 12 - rx - 60, DIM, 1.f);
        if (u->fx.freeze) dr_text_r(SCR_W - 12, 156, "FREEZE", TXT_M, RED, .7f + .3f * sinf((float)u->t * 4.f));
    }

    if (e->full) txt(rx, 171, "THE TAPE IS FULL", SCR_W - 12 - rx, RED, 1.f);
    else if (u->latency_guessed) txt(rx, 171, "TIP: SETUP > MEASURE LATENCY", SCR_W - 12 - rx, DIM, 1.f);

    /* the four tracks along the tape */
    int ly = 190, lh = 40, lx = 92, lw = SCR_W - lx - 10;
    double view_len = (double)e->len * 1.08;
    if (view_len < e->pos * 1.05) view_len = e->pos * 1.05;
    if (view_len < rate * 12) view_len = rate * 12;
    if (e->loop_stage == 2) {
        int a = lx + (int)(e->loop_in / view_len * lw), z = lx + (int)(e->loop_out / view_len * lw);
        dr_blend(a, ly - 4, z - a, 4 * lh + 8, ACC, 0.09f);
        dr_vline(a, ly - 4, ly + 4 * lh + 3, ACC, 0.7f);
        dr_vline(z, ly - 4, ly + 4 * lh + 3, ACC, 0.7f);
    } else if (e->loop_stage == 1) {
        int a = lx + (int)(e->loop_in / view_len * lw);
        dr_vline(a, ly - 4, ly + 4 * lh + 3, ACC, 0.7f);
    }
    for (int t = 0; t < NTRK; t++) {
        int y = ly + t * lh;
        int sel = t == u->sel;
        int audible = !e->mute[t];
        { int any = 0; for (int k = 0; k < NTRK; k++) any |= e->solo[k]; if (any && !e->solo[t]) audible = 0; }
        if (sel) dr_round(4, y + 1, SCR_W - 8, lh - 2, 4, PANEL, 1.f);
        if (sel) dr_round_line(4, y + 1, SCR_W - 8, lh - 2, 4, col_scale(TRK[t], .6f), 1.f);
        char n[4];
        snprintf(n, sizeof(n), "%d", t + 1);
        dr_text(12, y + 8, n, 3, audible ? TRK[t] : FAINT, 1.f);
        if (e->rec_track == t || (e->rec_track >= 0 && e->rec_track2 == t)) dr_disc(40, y + 12, 4, RED, 0.6f + 0.4f * sinf((float)u->t * 6.f));
        else if (armed && (e->armed == t || e->armed2 == t)) dr_ring(40, y + 12, 4, RED, 0.55f + 0.45f * sinf((float)u->t * 2.5f));
        if (armed && e->armed2 >= 0 && (e->armed == t || e->armed2 == t))
            dr_text(46, y + 9, e->armed == t ? "L" : "R", TXT_M, RED, .8f);
        if (e->mute[t]) dr_text(34, y + 24, "M", TXT_M, RED, 1.f);
        if (e->solo[t]) dr_text(44, y + 24, "S", TXT_M, ACC, 1.f);
        if (e->bench_on[t]) dr_text_r(lx + lw - 4, y + 4, "ON THE BENCH", TXT_M, TRK[t], .9f);
        /* fader and meter */
        dr_blend(57, y + 6, 2, lh - 12, DEEP, 1.f);
        int fh = (int)(clampf(e->vol[t] / 1.25f, 0, 1) * (lh - 12));
        fader_cap(58, y + 6 + (lh - 12) - fh, 9, 6, sel);
        meter_v(64, y + 6, 4, lh - 12, e->peak[t], TRK[t]);
        dr_blend(lx, y + lh / 2, lw, 1, FAINT, 1.f);
        lane_wave(t, lx, y + 3, lw, lh - 6, view_len, audible ? TRK[t] : DIM, audible ? 0.85f : 0.3f);
    }
    if (e->len == 0 && e->rec_track < 0) {
        char h[64];
        if (armed) snprintf(h, sizeof(h), "TRACK %d IS ARMED: PLAY YOUR SYNTH TO START", e->armed + 1);
        else snprintf(h, sizeof(h), u->rec_wait ? "A TO ARM TRACK %d, THEN PLAY YOUR SYNTH" : "A TO RECORD ON TRACK %d", u->sel + 1);
        dr_text_c(lx + lw / 2 + 10, ly + 2 * lh - 10, "A BLANK TAPE", 2, DIM, 0.9f);
        dr_text_c(lx + lw / 2 + 10, ly + 2 * lh + 12, h, TXT_M, DIM, 0.9f);
    }
    if (u->zero_pos >= 0) {   /* the counter's zero */
        int zx = lx + (int)(u->zero_pos / view_len * lw);
        dr_vline(zx, ly - 4, ly + 4 * lh + 3, DIM, .5f);
        dr_text(zx + 3, ly + 4 * lh - 6, "0", TXT_M, DIM, .9f);
    }
    int px = lx + (int)(e->pos / view_len * lw);
    dr_vline(px, ly - 6, ly + 4 * lh + 5, e->rec_track >= 0 ? RED : INK, 1.f);
    dr_tri((float)px - 4, (float)ly - 9, (float)px + 4, (float)ly - 9, (float)px, (float)ly - 3, e->rec_track >= 0 ? RED : INK, 1.f);

    if (u->dmenu_open) {   /* SELECT: the tape tools */
        menu_box("TAPE TOOLS", u->dmenu_items, u->dmenu_n, u->dmenu_row);
        hints(G_UP G_DOWN " CHOOSE   A DO IT   SELECT CLOSE");
        return;
    }
    /* the bar keeps only what you need now; MENU's guide has every button */
    if (e->rec_track >= 0) hints("A END TAKE   B STOP   X UNDO");
    else if (armed) hints("A DISARM   B PLAY ALONG   X UNDO   MENU HELP");
    else if (!u->rec_wait) hints("A REC   B PLAY   X UNDO   SELECT TOOLS   MENU HELP");
    else hints("A ARM   B PLAY   X UNDO   SELECT TOOLS   MENU HELP");
}

/* ---------- BENCH ---------- */

static void bench(const UiState *u)
{
    const EngineView *e = &u->ev;
    const BenchSet *b = &u->bench[u->sel];
    double rate = e->rate;
    int t = u->sel;
    char s[96];
    snprintf(s, sizeof(s), "TRACK %d", t + 1);
    dr_text(12, 28, s, 2, TRK[t], 1.f);
    int set = b->out - b->in > e->rate / 20;
    dr_text(110, 33, b->on ? "LOOPING ON THE BENCH" : set ? "OFF THE BENCH: A PUTS IT BACK" : "PLAIN TAPE: A PUTS IT ON THE BENCH", TXT_M, b->on ? INK : DIM, 1.f);

    /* the waveform, zoomed round its loop */
    int wx = 12, wy = 52, ww = SCR_W - 24, wh = 150;
    dr_round(wx - 4, wy - 4, ww + 8, wh + 8, 5, PANEL, 1.f);
    double v0 = 0, vl = e->len > rate * 4 ? (double)e->len : rate * 4;
    if (set) {
        double L = (double)(b->out - b->in), pad = L * 0.5 > rate ? L * 0.5 : rate;
        v0 = (double)b->in - pad; vl = L + 2 * pad;
        if (v0 < 0) v0 = 0;
    }
    #define BX(p) (wx + (int)(((double)(p) - v0) / vl * ww))
    dr_blend(wx, wy + wh / 2, ww, 1, FAINT, 1.f);
    if (set) dr_blend(BX(b->in), wy, BX(b->out) - BX(b->in), wh, TRK[t], b->on ? 0.10f : 0.05f);
    lane_wave_at(t, wx, wy, ww, wh, v0, vl, b->on ? TRK[t] : DIM, 0.85f);
    if (set) {
        long sp = b->in + b->shift;
        int hx[3] = { BX(b->in), BX(b->out), BX(sp) };
        const char *hn[3] = { "START", "END", "SPLICE" };
        for (int k = 0; k < 3; k++) {
            int on = k == u->bench_handle;
            Col c = on ? ACC : DIM;
            if (k < 2) dr_vline(hx[k], wy - 2, wy + wh + 1, c, 1.f);
            else for (int y = wy; y < wy + wh; y += 6) dr_vline(hx[k], y, y + 3, c, 1.f);
            dr_tri((float)hx[k] - 4, (float)(wy + wh + 9), (float)hx[k] + 4, (float)(wy + wh + 9), (float)hx[k], (float)(wy + wh + 3), c, 1.f);
            if (on) dr_text_c(hx[k], wy + wh + 12, hn[k], TXT_M, ACC, 1.f);
        }
        if (b->on) { int px = BX(e->bench_src[t]); dr_vline(px, wy - 2, wy + wh + 1, INK, 1.f); }
    }
    #undef BX

    /* what it's doing */
    int iy = 238;
    float ratio = powf(2.f, b->semi / 12.f);
    double L = (double)(b->out - b->in) / rate;
    snprintf(s, sizeof(s), "SPEED X%.2f", ratio); dr_text(14, iy, s, 2, INK, b->on ? 1.f : .4f);
    snprintf(s, sizeof(s), "%+.2f SEMITONES", b->semi); dr_text(14, iy + 20, s, TXT_M, DIM, 1.f);
    dr_text(190, iy, b->rev == 2 ? "GRAINS" : b->rev ? "BACKWARDS" : "FORWARDS", 2, b->rev ? ACC : INK, b->on ? 1.f : .4f);
    snprintf(s, sizeof(s), "LOOP %.2f S, PLAYS IN %.2f S", L, L / ratio); dr_text(190, iy + 20, s, TXT_M, DIM, 1.f);

    /* the four loops going round, drifting against each other */
    int ry = 312;
    dr_text(14, ry - 14, "ALL FOUR LOOPS", TXT_M, DIM, 1.f);
    for (int k = 0; k < NTRK; k++) {
        float cx = 40.f + k * 70.f, cy = (float)ry + 22.f;
        int on = e->bench_on[k];
        dr_ring(cx, cy, 18, on ? TRK[k] : FAINT, 1.f);
        if (on) {
            float a = -TAU_F / 4.f + e->bench_phase[k] * TAU_F;
            dr_line(cx, cy, cx + cosf(a) * 15.f, cy + sinf(a) * 15.f, TRK[k], 1.f, 2.f);
            dr_disc(cx + cosf(a) * 15.f, cy + sinf(a) * 15.f, 3, INK, 1.f);
        }
        char n[4]; snprintf(n, sizeof(n), "%d", k + 1);
        dr_text_c((int)cx, (int)cy - 3, n, TXT_M, on ? INK : FAINT, 1.f);
    }
    dr_text(300, ry + 4, "B PLAY/STOP", TXT_M, DIM, 1.f);
    dr_text(300, ry + 18, "L1 ON THE DECK: ALL LOOPS", TXT_M, DIM, 1.f);
    dr_text(300, ry + 30, "LINE UP AGAIN AT THE START", TXT_M, DIM, 1.f);
    hints("A BENCH   L1/R1 EDGE   " G_LEFT G_RIGHT " MOVE   " G_UP G_DOWN " SPEED   START PRINT");
}

/* ---------- FX ---------- */

static void knob(float cx, float cy, float v, int on, int hot)
{
    knob_r(cx, cy, 11.f, TAU_F * (0.375f + 0.75f * v), on, hot);
}

static void fxrack(const UiState *u)
{
    dr_text(12, 28, u->ev.fx_pre ? "BEFORE THE RECORD HEAD: TAKES GO ONTO TAPE THROUGH THE RACK" : "ON WHAT YOU HEAR: THE TAPE STAYS CLEAN, MIXDOWNS INCLUDE IT", TXT_M, u->ev.fx_pre ? ACC : DIM, 1.f);
    int pw = 78, gap = 6, x0 = (SCR_W - NPEDAL * pw - (NPEDAL - 1) * gap) / 2, y = 50, ph = 230;
    for (int i = 0; i < NPEDAL; i++) {
        int x = x0 + i * (pw + gap), sel = i == u->fx_sel, on = u->fx.on[i];
        Col body = on ? PANEL : col_mix(PANEL, DEEP, .5f);
        if (i > 0) dr_hline(x - gap, x, y + 40, FAINT, 1.f);   /* the patch cables */
        dr_round(x + 2, y + 3, pw, ph, 6, cc(0, 0, 0), .4f);
        dr_round(x, y, pw, ph, 6, body, 1.f);
        dr_round_line(x, y, pw, ph, 6, on ? DIM : FAINT, 1.f);
        if (sel) dr_round_line(x - 2, y - 2, pw + 4, ph + 4, 7, INK, 1.f);
        dr_disc(x + pw / 2.f, y + 14.f, 4, on ? RED : FAINT, 1.f);
        if (on) dr_glow(x + pw / 2.f, y + 14.f, 10, INK, .35f);
        knob(x + pw / 2.f, y + 52.f, u->fx.k1[i], on, sel && !u->knob2);
        dr_text_c(x + pw / 2, y + 68, KNOB_NAMES[i][0], TXT_M, on ? INK : DIM, 1.f);
        knob(x + pw / 2.f, y + 100.f, u->fx.k2[i], on, sel && u->knob2);
        dr_text_c(x + pw / 2, y + 116, KNOB_NAMES[i][1], TXT_M, on ? INK : DIM, 1.f);
        if (on) dr_blend(x + 6, y + 136, pw - 12, 22, INK, 1.f);
        else { dr_blend(x + 6, y + 136, pw - 12, 22, DEEP, 1.f); dr_round_line(x + 6, y + 136, pw - 12, 22, 2, FAINT, 1.f); }
        dr_text_c(x + pw / 2, y + 143, PEDAL_NAMES[i], TXT_M, on ? BG : DIM, 1.f);
        if (i == PD_SMEAR && u->fx.freeze) dr_text_c(x + pw / 2, y + 166, "FROZEN", TXT_M, RED, .7f + .3f * sinf((float)u->t * 4.f));
        dr_disc(x + pw / 2.f, y + 200.f, 14, on ? DIM : FAINT, 1.f);
        dr_disc(x + pw / 2.f, y + 200.f, 11, DEEP, 1.f);
    }
    int sy = y + ph + 16;
    char s[96];
    snprintf(s, sizeof(s), "%s   %s %d%%   %s %d%%", PEDAL_NAMES[u->fx_sel], KNOB_NAMES[u->fx_sel][0], (int)(u->fx.k1[u->fx_sel] * 100 + .5f),
             KNOB_NAMES[u->fx_sel][1], (int)(u->fx.k2[u->fx_sel] * 100 + .5f));
    dr_text_c(SCR_W / 2, sy, s, TXT_M, INK, 1.f);
    dr_text(12, sy + 18, "OUT", TXT_M, DIM, 1.f);
    meter_h(36, sy + 18, SCR_W - 48, 7, u->ev.out_peak, DIM);
    hints(G_LEFT G_RIGHT " PEDAL   A ON   " G_UP G_DOWN " KNOB   Y+" G_UP G_DOWN " KNOB 2   X FREEZE");
}

/* ---------- WEATHER ---------- */

static void trace(int x, int y, int w, int h, const float *hist, int hw, float scale, Col c, float a)
{
    float mid = y + h * .5f, px = 0, py = 0;
    for (int i = 0; i < WX_HIST; i++) {
        float v = clampf(hist[(hw + i) % WX_HIST] * scale, -1.f, 1.f);
        float qx = x + (float)i * (w - 1) / (WX_HIST - 1), qy = mid - v * (h * .45f);
        if (i) dr_line(px, py, qx, qy, c, a, 1.2f);
        px = qx; py = qy;
    }
}

static void weather(const UiState *u)
{
    const Weather *w = u->wx;
    const EngineView *e = &u->ev;
    if (!w) return;
    char b[128];
    float age = store_age(u->tape);
    dr_text(14, 26, w->on ? "THE WEATHER IS ON" : "CALM: A LETS THE WEATHER IN", TXT_M, w->on ? ACC : DIM, 1.f);
    snprintf(b, sizeof(b), "THIS TAPE IS %d%% WORN", (int)(age * 100.f + .5f));
    dr_text_r(SCR_W - 14, 26, b, TXT_M, DIM, 1.f);
    int y0 = 44, rh = 46, tx = 286, tw = SCR_W - tx - 14;
    for (int r = 0; r < NWX; r++) {
        int y = y0 + r * rh, sel = r == u->wx_row;
        float amt = w->amt[r];
        if (sel) { dr_round(6, y, SCR_W - 12, rh - 4, 5, PANEL, 1.f); dr_round_line(6, y, SCR_W - 12, rh - 4, 5, col_scale(ACC, .7f), 1.f); }
        dr_text(16, y + 7, WX_NAMES[r], 2, sel ? INK : DIM, 1.f);
        dr_text(16, y + 28, WX_ABOUT[r], TXT_M, DIM, 1.f);
        /* the amount */
        int bx = 194, bw = 80, by = y + 10;
        dr_blend(bx, by, bw, 6, FAINT, 1.f);
        dr_blend(bx, by, (int)(amt * bw + .5f), 6, w->on ? ACC : DIM, 1.f);
        snprintf(b, sizeof(b), amt <= 0.f ? "CALM" : "%d%%", (int)(amt * 100.f + .5f));
        dr_text(bx, by + 12, b, TXT_M, sel ? INK : DIM, 1.f);
        if (sel) dr_text_r(bx + bw, by + 12, G_LEFT " " G_RIGHT, TXT_M, DIM, 1.f);
        /* what it has been doing */
        int ty = y + 4, th = rh - 12;
        dr_round(tx, ty, tw, th, 3, DEEP, 1.f);
        dr_hline(tx + 2, tx + tw - 3, ty + th / 2, FAINT, 1.f);
        float on = w->on && amt > 0.f;
        switch (r) {
        case WX_SPEED:
            for (int t = 0; t < NTRK; t++) trace(tx + 2, ty, tw - 4, th, w->hs[t], w->hw, 1.f, TRK[t], e->bench_on[t] && on ? .9f : .25f);
            if (on) { int any = 0; for (int t = 0; t < NTRK; t++) any |= e->bench_on[t]; if (!any) dr_text_c(tx + tw / 2, ty + th / 2 - 5, "NOTHING ON THE BENCH", TXT_M, DIM, .9f); }
            break;
        case WX_KNOBS: trace(tx + 2, ty, tw - 4, th, w->hk, w->hw, 1.f, ACC, on ? .9f : .25f); break;
        case WX_LEVELS: for (int t = 0; t < NTRK; t++) trace(tx + 2, ty, tw - 4, th, w->hl[t], w->hw, 1.f, TRK[t], on && e->used[t] ? .9f : .25f); break;
        case WX_DROPOUTS:
            for (int i = 0; i < WX_HIST; i++) {
                float d = w->hd[(w->hw + i) % WX_HIST];
                if (d < .02f) continue;
                int x = tx + 2 + i * (tw - 5) / (WX_HIST - 1);
                dr_vline(x, ty + th / 2, ty + th / 2 + (int)(d * (th / 2 - 2)), ACC, .9f);
            }
            break;
        case WX_WEAR: {
            /* oxide coming off: specks along a strip of tape, more as it wears */
            float wn = e->wx_wear;
            dr_blend(tx + 6, ty + th / 2 - 3, tw - 12, 6, FAINT, 1.f);
            unsigned q = 99u;
            int n = (int)(wn * 140.f);
            for (int k = 0; k < n; k++) { q = q * 1664525u + 1013904223u; int x = tx + 6 + (int)((q >> 8) % (unsigned)(tw - 12)); int yy = ty + th / 2 - 3 + (int)((q >> 4) % 6u); dr_px(x, yy, INK, .8f); }
        } break;
        }
    }
    /* the accident */
    int ay = y0 + NWX * rh + 2;
    dr_round(6, ay, SCR_W - 12, SCR_H - 22 - ay, 5, PANEL, 1.f);
    dr_round_line(6, ay, SCR_W - 12, SCR_H - 22 - ay, 5, FAINT, 1.f);
    dr_round(14, ay + 7, 18, 18, 9, RED, 1.f);
    dr_glow(23.f, ay + 16.f, 16, INK, .25f);
    dr_text_c(23, ay + 13, "Y", TXT_M, BG, 1.f);
    dr_text(40, ay + 9, "ACCIDENT", 2, INK, 1.f);
    if (u->wx_last && u->wx_last[0]) {
        snprintf(b, sizeof(b), "%s", u->wx_last);
        int maxc = (SCR_W - 160) / 8;
        if ((int)strlen(b) > maxc) b[maxc] = 0;
        dr_text(146, ay + 13, b, TXT_M, ACC, 1.f);
    } else dr_text(146, ay + 13, "NOTHING RECORDED IS TOUCHED", TXT_M, DIM, 1.f);
    if (u->wx_undo_n) snprintf(b, sizeof(b), "X UNDO (%d)", u->wx_undo_n); else snprintf(b, sizeof(b), "X UNDO");
    dr_text(40, ay + 30, b, TXT_M, u->wx_undo_n ? INK : DIM, 1.f);
    dr_text(146, ay + 30, "SELECT KEEP THE DRIFT AS YOUR SETTINGS", TXT_M, w->on ? INK : DIM, 1.f);
    hints(G_UP G_DOWN " CHOOSE   " G_LEFT G_RIGHT " AMOUNT   A ON/OFF   Y ACCIDENT   SELECT KEEP");
}

/* ---------- MIXER ---------- */

static void mixer(const UiState *u)
{
    const EngineView *e = &u->ev;
    int sw = 118, x0 = (SCR_W - 4 * sw - 3 * 6) / 2;
    int anysolo = 0;
    for (int k = 0; k < NTRK; k++) anysolo |= e->solo[k];
    for (int t = 0; t < NTRK; t++) {
        int x = x0 + t * (sw + 6), y = 28;
        int sel = t == u->sel;
        int audible = !e->mute[t] && (!anysolo || e->solo[t]);
        if (sel) { dr_round(x, y, sw, 320, 6, PANEL, 1.f); dr_round_line(x, y, sw, 320, 6, TRK[t], 1.f); }
        else dr_round_line(x, y, sw, 320, 6, col_mix(BG, INK, .25f), 1.f);
        /* its VU meter along the top, like the four on the machine */
        char n[16];
        snprintf(n, sizeof(n), "%d", t + 1);
        vu(x + 9, y + 9, sw - 18, 34, e->peak[t], n);
        dr_text(x + 10, y + 54, n, 2, audible ? TRK[t] : FAINT, 1.f);
        dr_text(x + 26, y + 58, e->used[t] ? "RECORDED" : "EMPTY", 1, e->used[t] ? DIM : FAINT, 1.f);
        {   /* through the rack, or dry */
            const char *fs = e->fx_send[t] ? "FX" : "DRY";
            int fw = dr_text_w(fs, TXT_M) + 8;
            dr_round(x + sw - fw - 8, y + 55, fw, 12, 3, e->fx_send[t] ? DEEP : PANEL, 1.f);
            dr_round_line(x + sw - fw - 8, y + 55, fw, 12, 3, e->fx_send[t] ? ACC : FAINT, 1.f);
            dr_text(x + sw - fw - 4, y + 58, fs, TXT_M, e->fx_send[t] ? ACC : DIM, 1.f);
        }
        /* fader: a slot, a printed scale, a dipped cap */
        int fy = y + 80, fh = 112, fx = x + sw / 2;
        dr_round(fx - 2, fy - 2, 5, fh + 4, 2, DEEP, 1.f);
        for (int k = 0; k <= 10; k++) {
            int ty = fy + k * fh / 10;
            dr_hline(fx - 16, fx - 9, ty, col_mix(BG, INK, .45f), 1.f);
            if (k % 2 == 0) { char nb[4]; snprintf(nb, sizeof(nb), "%d", 10 - k); dr_text(fx + 12, ty - 3, nb, TXT_M, DIM, .8f); }
        }
        int unity = fy + fh - (int)(1.f / 1.25f * fh);
        dr_hline(fx - 18, fx - 7, unity, INK, 1.f);
        int cy = fy + fh - (int)(clampf(e->vol[t] / 1.25f, 0, 1) * fh);
        fader_cap(fx, cy, 22, 13, sel);
        char db[16];
        float d = e->vol[t] > 0.001f ? 20.f * log10f(e->vol[t]) : -99.f;
        if (d <= -60.f) snprintf(db, sizeof(db), "OFF"); else snprintf(db, sizeof(db), "%+.1f DB", d);
        dr_text_c(x + sw / 2, fy + fh + 8, db, TXT_M, DIM, 1.f);
        /* EQ: HIGH and LOW, like the Porta One's, then pan; Y + LEFT/RIGHT turns the one lit */
        for (int k = 0; k < 2; k++) {
            float ex = x + sw * (k == 0 ? .3f : .7f), ey = y + 226.f, db = k == 0 ? e->eq_hi[t] : e->eq_lo[t];
            int focus = sel && u->mix_knob == k + 1;
            dr_disc(ex, ey, 11, DEEP, 1.f);
            knob_r(ex, ey, 8.f, -TAU_F / 4.f + db / 12.f * TAU_F * 0.375f, 1, focus && u->pan_mode);
            char eb[16];
            if (fabsf(db) < 0.5f) snprintf(eb, sizeof(eb), "%s", k == 0 ? "HIGH" : "LOW");
            else snprintf(eb, sizeof(eb), "%+.0f", db);
            dr_text_c((int)ex, (int)ey + 14, eb, TXT_M, focus ? ACC : fabsf(db) >= .5f ? INK : DIM, 1.f);
        }
        float pcx = x + sw / 2.f, pcy = y + 268.f;
        dr_disc(pcx, pcy, 14, DEEP, 1.f);
        knob_r(pcx, pcy, 11.f, -TAU_F / 4.f + e->pan[t] * TAU_F * 0.375f, 1, sel && u->pan_mode && u->mix_knob == 0);
        char pn[16];
        if (fabsf(e->pan[t]) < 0.02f) snprintf(pn, sizeof(pn), "CENTRE");
        else snprintf(pn, sizeof(pn), "%s %d", e->pan[t] < 0 ? "L" : "R", (int)(fabsf(e->pan[t]) * 100.f + .5f));
        dr_text_c((int)pcx, (int)pcy + 18, pn, TXT_M, sel && u->mix_knob == 0 ? ACC : DIM, 1.f);
        /* mute and solo */
        dr_round(x + 14, y + 299, 40, 14, 3, cc(0, 0, 0), .5f);
        dr_round(x + sw - 54, y + 299, 40, 14, 3, cc(0, 0, 0), .5f);
        dr_round(x + 14, y + 298, 40, 14, 3, e->mute[t] ? RED : KEY, 1.f);
        dr_text_c(x + 34, y + 302, "MUTE", TXT_M, e->mute[t] ? BG : DIM, 1.f);
        dr_round(x + sw - 54, y + 298, 40, 14, 3, e->solo[t] ? ACC : KEY, 1.f);
        dr_text_c(x + sw - 34, y + 302, "SOLO", TXT_M, e->solo[t] ? BG : DIM, 1.f);
    }
    if (u->dmenu_open) {   /* SELECT: the same tape tools as the deck */
        menu_box("TAPE TOOLS", u->dmenu_items, u->dmenu_n, u->dmenu_row);
        hints(G_UP G_DOWN " CHOOSE   A DO IT   SELECT CLOSE");
        return;
    }
    {
        static const char *K[3] = { "PAN", "HIGH", "LOW" };
        char h[160];
        snprintf(h, sizeof(h), G_UP G_DOWN " LEVEL   Y+" G_LEFT G_RIGHT " %s   Y NEXT KNOB   A MUTE   SELECT TOOLS", K[u->mix_knob % 3]);
        hints(h);
    }
}

/* ---------- SHELF ---------- */

static void shelf(const UiState *u)
{
    const int cols = 3, rows = 2;
    float s = 0.62f;
    int cw = 160, rh = 118, x0 = (SCR_W - cols * cw) / 2, y0 = 26;
    int first_row = u->shelf_sel / cols - (u->shelf_sel / cols >= rows ? rows - 1 : 0);
    if (first_row < 0) first_row = 0;
    for (int r = 0; r < rows; r++) {
        int py = y0 + r * rh + 90;
        dr_blend(10, py, SCR_W - 20, 7, WOOD, 1.f);
        dr_hline(10, SCR_W - 11, py, FAINT, 1.f);
        dr_blend(10, py + 7, SCR_W - 20, 3, WOOD2, 1.f);
    }
    if (u->shelf_n == 0) {
        dr_text_c(SCR_W / 2, 120, "NO TAPES YET", 2, DIM, 1.f);
        dr_text_c(SCR_W / 2, 150, "PRESS Y FOR A NEW ONE", TXT_M, DIM, 1.f);
    }
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            int i = (first_row + r) * cols + c;
            if (i >= u->shelf_n) continue;
            const TapeInfo *ti = &u->shelf[i];
            int sel = i == u->shelf_sel;
            float cx = x0 + c * cw + cw / 2.f, cy = y0 + r * rh + rh / 2.f - 12 - (sel ? 6 : 0);
            int inside = u->tape && u->tape->id == ti->id;
            if (sel) { dr_glow(cx, cy, 70, ACC, 0.18f); dr_round_line((int)(cx - 68), (int)(cy - 45), 136, 90, 9, ACC, 1.f); }
            cassette(cx, cy, s, ti, (float)ti->id * 0.7f, 0.6f, 1.f, 0);
            if (inside) {
                int w = dr_text_w("IN THE DECK", TXT_M) + 10;
                dr_round((int)cx - w / 2, (int)cy + 42, w, 12, 3, ACC, 1.f);
                dr_text_c((int)cx, (int)cy + 45, "IN THE DECK", TXT_M, BG, 1.f);
            }
        }
    /* the chosen tape */
    int iy = y0 + rows * rh + 4;
    dr_round(10, iy, SCR_W - 20, SCR_H - 22 - iy, 5, PANEL, 1.f);
    if (u->shelf_n > 0 && u->shelf_sel < u->shelf_n) {
        const TapeInfo *ti = &u->shelf[u->shelf_sel];
        dr_text(22, iy + 10, ti->name, 2, INK, 1.f);
        char b[96], tl[16];
        fmt_time((double)ti->len / (ti->rate > 0 ? ti->rate : 48000), tl, sizeof(tl), 0);
        int nt = 0;
        for (int k = 0; k < NTRK; k++) if (ti->used & (1 << k)) nt++;
        int wp = (int)(store_age(ti) * 100.f + .5f);
        const char *wtxt = wp >= 85 ? "   WORN THIN" : wp >= 50 ? "   WELL WORN" : wp >= 20 ? "   A LITTLE WORN" : "";
        if (nt == 0) snprintf(b, sizeof(b), "TAPE %d   BLANK   PLAYED %d TIME%s%s", ti->id, ti->plays, ti->plays == 1 ? "" : "S", wtxt);
        else snprintf(b, sizeof(b), "TAPE %d   %s LONG   %d OF 4 TRACKS   PLAYED %d TIME%s%s", ti->id, tl, nt, ti->plays, ti->plays == 1 ? "" : "S", wtxt);
        dr_text(22, iy + 34, b, TXT_M, DIM, 1.f);
        if (ti->loop_on) {
            char li[16], lo[16];
            fmt_time((double)ti->loop_in / ti->rate, li, sizeof(li), 1);
            fmt_time((double)ti->loop_out / ti->rate, lo, sizeof(lo), 1);
            snprintf(b, sizeof(b), "LOOP %s - %s", li, lo);
            dr_text(22, iy + 48, b, TXT_M, ACC, 1.f);
        }
        snprintf(b, sizeof(b), "%d / %d", u->shelf_sel + 1, u->shelf_n);
        dr_text_r(SCR_W - 22, iy + 7, b, TXT_M, DIM, 1.f);
        dr_text_r(SCR_W - 22, iy + 19, u->shelf_sort ? "LAST PLAYED FIRST" : "NEWEST FIRST", TXT_M, DIM, 1.f);
        if (u->previewing) dr_text_r(SCR_W - 22, iy + 48, "LISTENING...", TXT_M, ACC, .6f + .4f * sinf((float)u->t * 4.f));
        /* which tracks have something on them, and the sound's shape along the tape */
        int ty = SCR_H - 22 - 26;
        for (int k = 0; k < NTRK; k++) {
            char n[4]; snprintf(n, sizeof(n), "%d", k + 1);
            int on = (ti->used >> k) & 1, bx = 22 + k * 16;
            dr_round(bx, ty, 12, 12, 2, on ? TRK[k] : DEEP, 1.f);
            if (!on) dr_round_line(bx, ty, 12, 12, 2, FAINT, 1.f);
            dr_text_c(bx + 6, ty + 3, n, TXT_M, on ? BG : DIM, 1.f);
        }
        int sx0 = 22 + NTRK * 16 + 10, sw = SCR_W - 22 - sx0, smid = ty + 6;
        dr_hline(sx0, sx0 + sw - 1, smid, FAINT, 1.f);
        for (int i = 0; i < STRIP_N; i++) {
            float a = sqrtf(ti->strip[i] / 255.f) * 7.f;
            if (a < .6f) continue;
            int x = sx0 + (int)((i + .5f) * sw / STRIP_N);
            dr_vline(x, (int)(smid - a), (int)(smid + a), DIM, 1.f);
            dr_vline(x + 1, (int)(smid - a), (int)(smid + a), DIM, 1.f);
        }
    }
    if (u->menu_open) {   /* SELECT: what else can be done with this tape */
        menu_box("THIS TAPE", u->menu_items, u->menu_n, u->menu_row);
        hints(G_UP G_DOWN " CHOOSE   A DO IT   SELECT CLOSE");
        return;
    }
    hints("A LOAD (HOLD: LISTEN)   Y NEW   X NAME   SELECT MORE");
}

/* ---------- SEND (the Wi-Fi page) ---------- */

static void backdrop(void);

static void send_screen(const UiState *u)
{
    backdrop();
    dr_text_c(SCR_W / 2, 18, "SEND OVER WI-FI", 2, ACC, 1.f);
    const int qx = 22, qy = 46, ms = 5;
    static uint8_t qr[QR_N][QR_N];
    static char qr_of[64];
    int have = u->send_url && u->send_url[0];
    if (have && strcmp(u->send_url, qr_of)) {
        if (!qr_make(u->send_url, qr)) memset(qr, 0, sizeof(qr));
        snprintf(qr_of, sizeof(qr_of), "%s", u->send_url);
    }
    int tx = qx + (QR_N + 8) * ms + 22;
    if (have) {
        dr_blend(qx, qy, (QR_N + 8) * ms, (QR_N + 8) * ms, cc(.96f, .95f, .91f), 1.f);   /* pale, so a camera can read it */
        for (int y = 0; y < QR_N; y++)
            for (int x = 0; x < QR_N; x++)
                if (qr[y][x]) dr_blend(qx + (x + 4) * ms, qy + (y + 4) * ms, ms, ms, cc(.04f, .04f, .04f), 1.f);
        dr_text(tx, qy + 2, "1 JOIN THE SAME WI-FI AS", TXT_M, INK, 1.f);
        dr_text(tx, qy + 14, "  YOUR IPAD OR PHONE", TXT_M, INK, 1.f);
        dr_text(tx, qy + 34, "2 POINT ITS CAMERA AT THE", TXT_M, INK, 1.f);
        dr_text(tx, qy + 46, "  SQUARE CODE", TXT_M, INK, 1.f);
        dr_text(tx, qy + 66, "3 TAP DOWNLOAD ON WHAT", TXT_M, INK, 1.f);
        dr_text(tx, qy + 78, "  YOU WANT", TXT_M, INK, 1.f);
        dr_text(tx, qy + 106, "OR TYPE THIS ADDRESS:", TXT_M, DIM, 1.f);
        dr_text(tx, qy + 120, u->send_url, TXT_M, ACC, 1.f);
    } else {
        dr_text(qx, qy + 20, u->send_msg && u->send_msg[0] ? u->send_msg : "NO WI-FI RIGHT NOW", TXT_M, INK, 1.f);
        dr_text(qx, qy + 44, "TURN WI-FI ON IN THE BRICK'S OWN SETTINGS,", TXT_M, DIM, 1.f);
        dr_text(qx, qy + 56, "THEN COME BACK HERE. THE CODE APPEARS AS SOON AS", TXT_M, DIM, 1.f);
        dr_text(qx, qy + 68, "THERE IS A CONNECTION.", TXT_M, DIM, 1.f);
    }
    int y = 238;
    char b[160];
    snprintf(b, sizeof(b), "%d FILE%s ON OFFER: MIXDOWNS, TAPED OUTPUT AND EACH TAPE'S TRACKS", u->send_files, u->send_files == 1 ? "" : "S");
    dr_text(22, y, b, TXT_M, DIM, 1.f);
    if (u->send_going > 0) {
        snprintf(b, sizeof(b), "SENDING %.40s", u->send_name);
        dr_text(22, y + 16, b, TXT_M, INK, 1.f);
        dr_round(22, y + 32, SCR_W - 44, 8, 3, DEEP, 1.f);
        dr_round(22, y + 32, (int)((SCR_W - 44) * (u->send_part < 0.f ? 0.f : u->send_part > 1.f ? 1.f : u->send_part)) + 3, 8, 3, ACC, 1.f);
    } else if (u->send_sent > 0) {
        snprintf(b, sizeof(b), "SENT %d: %.40s", u->send_sent, u->send_last);
        dr_text(22, y + 16, b, TXT_M, INK, 1.f);
    } else if (u->send_seen) dr_text(22, y + 16, "SOMEONE HAS OPENED THE PAGE", TXT_M, INK, 1.f);
    else if (have) dr_text(22, y + 16, "WAITING FOR YOUR IPAD OR PHONE...", TXT_M, DIM, 0.6f + 0.4f * sinf((float)u->t * 3.f));
    int py = y + 44;
    if (have && u->send_recv_on) {   /* receiving: a red-edged panel so it is never on by accident */
        dr_round(14, py, SCR_W - 28, 62, 4, PANEL, 1.f);
        dr_round_line(14, py, SCR_W - 28, 62, 4, RED, .8f);
        dr_disc(26, py + 11, 3.f, RED, .6f + .4f * sinf((float)u->t * 4.f));
        dr_text(36, py + 8, "RECEIVING IS ON: THE PAGE HAS AN UPLOAD BUTTON", TXT_M, RED, 1.f);
        if (u->send_recv_going) {
            snprintf(b, sizeof(b), "RECEIVING %.40s", u->send_recv_name);
            dr_text(24, py + 24, b, TXT_M, INK, 1.f);
            dr_round(24, py + 38, SCR_W - 48, 8, 3, DEEP, 1.f);
            dr_round(24, py + 38, (int)((SCR_W - 48) * (u->send_recv_part < 0.f ? 0.f : u->send_recv_part > 1.f ? 1.f : u->send_recv_part)) + 3, 8, 3, ACC, 1.f);
        } else if (u->send_recv_msg && u->send_recv_msg[0]) {
            dr_text(24, py + 24, u->send_recv_msg, TXT_M, u->send_recv_bad ? RED : INK, 1.f);
            dr_text(24, py + 38, "B CLOSES THIS: A NEW TAPE IS ON THE SHELF AND IN THE DECK", TXT_M, DIM, 1.f);
        } else dr_text(24, py + 24, "SEND A WAV OR AIFF: IT BECOMES A NEW TAPE, SOUND ON TRACK 1", TXT_M, INK, 1.f);
        dr_text(24, py + 50, "ANYONE ON THIS WI-FI WITH THE CODE CAN SEND. X TURNS IT OFF.", TXT_M, DIM, 1.f);
    } else {
        dr_text(22, py, "ONLY ON YOUR OWN WI-FI, ONLY WHILE THIS SCREEN IS OPEN.", TXT_M, FAINT, 1.f);
        dr_text(22, py + 14, "NOTHING GOES OUT TO THE INTERNET. THE PAGE ONLY SENDS FILES,", TXT_M, FAINT, 1.f);
        dr_text(22, py + 28, "UNLESS YOU PRESS X TO LET IT SEND A WAV OR AIFF TO THE BRICK.", TXT_M, FAINT, 1.f);
    }
    if (have) hints(u->send_recv_on ? "B CLOSE   X STOP RECEIVING   Y LOOK AGAIN" : "B CLOSE   X RECEIVE   Y LOOK AGAIN");
    else hints("B CLOSE   Y LOOK AGAIN");
}

/* ---------- SETUP ---------- */

static void setup(const UiState *u)
{
    const int show = 13, rh = 16;
    int top = u->setup_row - show / 2;
    if (top > u->setup_n - show) top = u->setup_n - show;
    if (top < 0) top = 0;
    int y = 30;
    if (top > 0) dr_tri(SCR_W / 2 - 4.f, 25.f, SCR_W / 2 + 4.f, 25.f, SCR_W / 2.f, 21.f, DIM, 1.f);
    for (int i = top; i < u->setup_n && i < top + show; i++) {
        int sel = i == u->setup_row;
        if (u->setup_gap[i] && i > top) { dr_hline(26, SCR_W - 27, y - 1, FAINT, .8f); y += 7; }
        if (sel) dr_round(14, y - 4, SCR_W - 28, rh - 1, 4, PANEL, 1.f);
        if (sel) dr_round_line(14, y - 4, SCR_W - 28, rh - 1, 4, col_scale(ACC, .7f), 1.f);
        dr_text(u->setup_sub[i] ? 38 : 26, y - 1, u->setup_name[i], TXT_M, sel ? INK : DIM, 1.f);
        char v[48];
        snprintf(v, sizeof(v), sel ? G_LEFT " %s " G_RIGHT : "%s", u->setup_val[i]);
        dr_text_r(SCR_W - 26, y - 1, v, TXT_M, sel ? INK : DIM, 1.f);
        y += rh;
    }
    if (top + show < u->setup_n) dr_tri(SCR_W / 2 - 4.f, y - 5.f, SCR_W / 2 + 4.f, y - 5.f, SCR_W / 2.f, y - 1.f, DIM, 1.f);
    dr_text(26, y + 2, "IN", TXT_M, DIM, 1.f);
    meter_h(46, y + 4, SCR_W - 72, 7, u->ev.in_peak, ACC);
    if (u->rec_wait) {   /* where a sound starts an armed take, on the same scale as the meter */
        int mx = 46 + (int)(clampf((u->trig_db + 48.f) / 48.f, 0.f, 1.f) * (SCR_W - 72));
        dr_vline(mx, y + 1, y + 13, RED, 1.f);
    }
    y += 18;
    if (u->setup_help) {
        /* the help, wrapped */
        int hy = y + 8, maxc = (SCR_W - 56) / 8;
        const char *s = u->setup_help;
        while (*s && hy < SCR_H - 30) {
            int n = (int)strlen(s);
            if (n > maxc) { n = maxc; while (n > 0 && s[n] != ' ') n--; if (n == 0) n = maxc; }
            char line[100];
            snprintf(line, sizeof(line), "%.*s", n, s);
            dr_text(28, hy, line, TXT_M, DIM, 1.f);
            s += n;
            while (*s == ' ') s++;
            hy += 14;
        }
    }
    hints(G_UP G_DOWN " CHOOSE   " G_LEFT G_RIGHT " CHANGE   A PRESS");
}

static void backdrop(void);

typedef struct { const char *k, *v; } GLine;
static const GLine G_BENCH[] = {
    { "A", "PUT THE TRACK ON THE BENCH: IT LOOPS ON ITS OWN" },
    { "L1/R1", "CHOOSE THE START, THE END OR THE SPLICE" },
    { "LEFT/RIGHT", "MOVE IT" }, { "UP/DOWN", "SPEED AND PITCH" },
    { "Y", "HALF SPEED, DOUBLE SPEED, NORMAL" },
    { "X", "FORWARDS, BACKWARDS, GRAINS" },
    { "START", "PRINT IT BACK ONTO THE TAPE (X UNDOES)" },
    { "SELECT", "CLEAR THE BENCH" }, { NULL, NULL } };
static const GLine G_FX[] = {
    { "LEFT/RIGHT", "CHOOSE A PEDAL" }, { "A", "PEDAL ON / OFF" },
    { "UP/DOWN", "ITS FIRST KNOB.  HOLD Y: THE SECOND" },
    { "X", "FREEZE (THE SMEAR HOLDS WHAT IT HEARS)" },
    { "SELECT", "RACK ON WHAT YOU HEAR, OR ONTO THE TAPE" },
    { "START", "TAPE WHAT YOU HEAR TO A WAV" }, { NULL, NULL } };
static const GLine G_WX[] = {
    { "A", "THE WEATHER ON: THINGS DRIFT BY THEMSELVES" },
    { "UP/DOWN", "CHOOSE WHAT DRIFTS" }, { "LEFT/RIGHT", "HOW MUCH" },
    { "Y", "AN ACCIDENT: SOMETHING UNEXPECTED" }, { "X", "UNDO THE ACCIDENT" },
    { "SELECT", "KEEP THE DRIFT AS YOUR SETTINGS" },
    { "START", "TAPE WHAT YOU HEAR TO A WAV" }, { NULL, NULL } };
static const GLine G_MIX[] = {
    { "LEFT/RIGHT", "CHOOSE A TRACK" }, { "UP/DOWN", "ITS LEVEL" },
    { "Y TAP", "CHOOSE A KNOB: PAN, HIGH EQ, LOW EQ" },
    { "Y+LEFT/RIGHT", "TURN THAT KNOB" }, { "Y+A", "THROUGH THE RACK, OR DRY" },
    { "A / X", "MUTE / SOLO" },
    { "START", "BOUNCE THE OTHERS ONTO THIS TRACK (EQ INCLUDED)" },
    { "SELECT", "TAPE TOOLS, AS ON THE DECK (CLEAR IS THERE)" }, { NULL, NULL } };
static const GLine G_SHELF[] = {
    { "A", "PUT THE TAPE IN THE DECK.  HOLD: LISTEN" },
    { "Y", "A NEW TAPE" }, { "X", "A NEW NAME (KEEP PRESSING)" },
    { "SELECT", "COPY, MIX DOWN TO A WAV, OLD NAME, UNERASE, SORT" },
    { "START", "TAKE IT OFF THE SHELF (TO THE ERASED FOLDER)" },
    { "L1/R1", "A PAGE AT A TIME" }, { NULL, NULL } };

static const GLine G_QUICK[] = {
    { "A", "RECORD ON THE NEXT EMPTY TRACK. A AGAIN: END THE TAKE" },
    { "B", "PLAY / STOP" }, { "X", "UNDO THE LAST TAKE (AGAIN TO REDO)" },
    { "Y", "A NEW QUICK TAPE (WHEN THIS ONE HAS SOMETHING ON IT)" },
    { "L1/R1", "TAP TO JUMP, HOLD TO WIND" },
    { "SELECT+START", "BACK TO FULL FERRIC, ON THE TAPE YOU LEFT" },
    { "", "EVERYTHING SAVES ITSELF ON A TAPE CALLED QUICK" }, { NULL, NULL } };

static void guide(const UiState *u)
{
    static const char *TITLE[GUIDE_PAGES] = { "THE DECK", "THE BENCH", "THE FX RACK", "THE WEATHER", "THE MIXER", "THE SHELF", "QUICK MODE" };
    backdrop();
    int pg = u->quick ? GUIDE_PAGES - 1 : u->guide_page % GUIDE_PAGES;
    dr_text_c(SCR_W / 2, 22, u->first_time && pg == 0 ? "WELCOME TO FERRIC" : TITLE[pg], 2, ACC, 1.f);
    for (int i = 0; i < GUIDE_PAGES && !u->quick; i++)   /* which page: little lamps */
        dr_disc(SCR_W / 2 - (GUIDE_PAGES - 1) * 6 + i * 12.f, 44.f, 2.5f, i == pg ? ACC : FAINT, 1.f);
    int y = 60;
    if (pg == 0) {
        static const char *L[][2] = {
            { "PLUG IN", "SYNTH TO THE ADAPTER'S INPUT, HEADPHONES TO ITS OUTPUT" },
            { "ONCE", "SETUP > MEASURE LATENCY, SO YOUR OVERDUBS LINE UP" },
            { "", "" },
            { "LEFT/RIGHT", "CHOOSE A TRACK (1-4)" },
            { "A", "" },
            { "B", "PLAY / STOP. ARMED: PLAY ALONG. TAKES REWIND WHEN DONE" },
            { "X", "UNDO THE LAST THING (AGAIN TO REDO)" },
            { "START", "AT THE START, THEN AT THE END: IT LOOPS" },
            { "Y", "TAKES REPLACE, OR ADD ON TOP (FOR LAYERING)" },
            { "L1/R1", "TAP TO JUMP (START, ZERO, LOOP, END), HOLD TO WIND" },
            { "UP/DOWN", "TRACK LEVEL" },
            { "SELECT", "TAPE TOOLS: MUTE, ZERO, COPY, CUT, PASTE, CLEAR" },
            { "L2/R2", "BENCH, FX, WEATHER, MIXER, SHELF, SETUP (+ADVANCED)" },
            { "MENU", "BACK TO THE DECK. ON THE DECK: THIS GUIDE" },
            { "SEL+START", "QUICK MODE: A RECORDS, B PLAYS, X UNDOES" },
        };
        for (size_t i = 0; i < sizeof(L) / sizeof(L[0]); i++) {
            const char *txt = L[i][1];
            if (!strcmp(L[i][0], "A")) txt = u->rec_wait ? "ARM IT: YOUR FIRST NOTE STARTS THE TAKE. A OR B: TAKE DONE" : "RECORD ON IT. A AGAIN: STOP RECORDING";
            if (L[i][0][0]) { dr_text_r(132, y, L[i][0], TXT_M, INK, 1.f); dr_text(146, y, txt, TXT_M, DIM, 1.f); }
            y += i < 2 ? 15 : 16;
        }
    } else if (pg == 6) {
        y = 74;
        for (int i = 0; G_QUICK[i].k; i++) { dr_text_r(132, y, G_QUICK[i].k, TXT_M, INK, 1.f); dr_text(146, y, G_QUICK[i].v, TXT_M, DIM, 1.f); y += 20; }
        dr_text_c(SCR_W / 2, y + 14, "IT'S THE SAME TAPE FORMAT: THE QUICK TAPES ARE ON THE SHELF IN FULL FERRIC.", TXT_M, DIM, 1.f);
    } else {
        const GLine *G = pg == 1 ? G_BENCH : pg == 2 ? G_FX : pg == 3 ? G_WX : pg == 4 ? G_MIX : G_SHELF;
        y = 74;
        for (int i = 0; G[i].k; i++) { dr_text_r(132, y, G[i].k, TXT_M, INK, 1.f); dr_text(146, y, G[i].v, TXT_M, DIM, 1.f); y += 20; }
        dr_text_c(SCR_W / 2, y + 14, "EVERY SCREEN ALSO HAS:  B PLAY/STOP   L2/R2 SCREENS   MENU THE DECK", TXT_M, DIM, 1.f);
    }
    dr_text_c(SCR_W / 2, SCR_H - 42, "TAPES SAVE THEMSELVES. ERASED TAPES GO TO THE ERASED FOLDER.", TXT_M, DIM, .8f);
    dr_text_c(SCR_W / 2, SCR_H - 26, u->quick ? "ANY BUTTON: CLOSE" : "LEFT/RIGHT: THE OTHER SCREENS    ANY OTHER BUTTON: CLOSE", TXT_M, ACC, 0.6f + 0.4f * sinf((float)u->t * 3.f));
}

static void backdrop(void)
{
    dr_blend(0, 0, SCR_W, SCR_H, BG, 1.f);
    if (THEME == 2) {   /* the blueprint's grid */
        for (int x = 8; x < SCR_W; x += 16) dr_vline(x, 0, SCR_H - 1, FAINT, x % 64 == 8 ? .55f : .25f);
        for (int y = 8; y < SCR_H; y += 16) dr_hline(0, SCR_W - 1, y, FAINT, y % 64 == 8 ? .55f : .25f);
    }
}

static void backdrop_end(void)
{
    if (SCAN < 1.f) dr_scanlines(SCAN);
    if (THEME == 1 || THEME == 3) {   /* the faceplate's fine grain (fixed, so it doesn't crawl) */
        uint32_t *p = dr_pixels();
        unsigned q = 12345u;
        int k = THEME == 1 ? 10 : 7;
        for (int i = 0; i < SCR_W * SCR_H; i++) {
            q = q * 1664525u + 1013904223u;
            if ((q >> 24) > 18) continue;
            int dk = THEME == 3 && (q & 0x100) ? -k : k;   /* the moulding: specks both ways */
            uint32_t v = p[i];
            int r = (int)((v >> 16) & 255) - dk, g = (int)((v >> 8) & 255) - dk, b = (int)(v & 255) - dk;
            r = r > 255 ? 255 : r; g = g > 255 ? 255 : g; b = b > 255 ? 255 : b;
            p[i] = 0xFF000000u | (uint32_t)(r < 0 ? 0 : r) << 16 | (uint32_t)(g < 0 ? 0 : g) << 8 | (uint32_t)(b < 0 ? 0 : b);
        }
    }
}


/* ---------- QUICK: four lanes, one counter, three buttons ---------- */

static void quick(const UiState *u)
{
    const EngineView *e = &u->ev;
    double rate = e->rate;
    int rec = e->rec_track >= 0;
    dr_blend(0, 0, SCR_W, 22, PANEL, 1.f);
    dr_hline(0, SCR_W - 1, 22, DEEP, 1.f);
    int bw = dr_text_w("QUICK", TXT_M) + 12;
    dr_round(8, 4, bw, 14, 3, ACC, 1.f);
    dr_text(14, 8, "QUICK", TXT_M, BG, 1.f);
    char b[64];
    snprintf(b, sizeof(b), "%.28s", u->tape ? u->tape->name : "");
    dr_text(8 + bw + 8, 8, b, TXT_M, INK, 1.f);
    int rx = SCR_W - 8;
    if (u->battery >= 0) {
        snprintf(b, sizeof(b), "%s%d%%", u->charging ? "+" : "", u->battery);
        rx -= dr_text_w(b, TXT_M); dr_text(rx, 8, b, TXT_M, u->battery < 15 ? RED : DIM, 1.f); rx -= 12;
    }
    const char *io = u->in_ok ? "IN OK" : "NO INPUT";
    rx -= dr_text_w(io, TXT_M); dr_text(rx, 8, io, TXT_M, u->in_ok ? DIM : RED, 1.f); rx -= 12;
    if (u->out_label) { rx -= dr_text_w(u->out_label, TXT_M); dr_text(rx, 8, u->out_label, TXT_M, DIM, 1.f); }

    /* the counter, big, and what the tape is doing */
    fmt_time(e->pos / rate, b, sizeof(b), 1);
    int cw = counter(16, 40, b);
    if (GLOW) dr_bloom(4, 28, cw + 24, 52, 4, GLOWC, THEME == 2 ? .7f : 1.1f);
    const char *st = "STOPPED"; Col sc = DIM;
    char sb[40];
    if (rec) { snprintf(sb, sizeof(sb), "RECORDING TRACK %d", e->rec_track + 1); st = sb; sc = RED; }
    else if (e->shuttle < 0) st = "<< REWIND";
    else if (e->shuttle > 0) st = "WIND >>";
    else if (e->playing) { st = "PLAYING"; sc = INK; }
    if (rec) dr_disc(cw + 40, 61, 5, RED, .6f + .4f * sinf((float)u->t * 6.f));
    {   /* the big letters if they stay clear of the meter, else the smaller ones */
        int sx = cw + (rec ? 52 : 34);
        if (sx + dr_text_w(st, 2) > SCR_W - 180) dr_text(sx, 60, st, TXT_M, sc, 1.f);
        else dr_text(sx, 58, st, 2, sc, 1.f);
    }
    {   /* the input meter */
        int mx = SCR_W - 170;
        vu(mx, 34, 158, 34, e->in_peak, "IN");
    }
    fmt_time((double)e->len / rate, b, sizeof(b), 0);
    char tl[72]; snprintf(tl, sizeof(tl), "TAPE %s", b);
    dr_text_r(SCR_W - 12, 80, tl, TXT_M, DIM, 1.f);

    /* the four lanes */
    int ly = 104, lh = 58, lx = 64, lw = SCR_W - lx - 10;
    double view_len = (double)e->len * 1.08;
    if (view_len < e->pos * 1.05) view_len = e->pos * 1.05;
    if (view_len < rate * 12) view_len = rate * 12;
    for (int t = 0; t < NTRK; t++) {
        int y = ly + t * lh;
        int next = t == u->quick_next && !rec;
        int mine = e->rec_track == t;
        if (next || mine) {
            dr_round(4, y + 1, SCR_W - 8, lh - 2, 4, PANEL, 1.f);
            dr_round_line(4, y + 1, SCR_W - 8, lh - 2, 4, mine ? RED : col_scale(TRK[t], .7f), 1.f);
        }
        char n[4]; snprintf(n, sizeof(n), "%d", t + 1);
        dr_text(14, y + 10, n, 4, TRK[t], 1.f);
        if (mine) dr_disc(48, y + 14, 5, RED, .6f + .4f * sinf((float)u->t * 6.f));
        dr_blend(lx, y + lh / 2, lw, 1, FAINT, 1.f);
        lane_wave(t, lx, y + 4, lw, lh - 8, view_len, TRK[t], .9f);
        if (next) dr_text_r(lx + lw - 6, y + 6, "A RECORDS HERE", TXT_M, TRK[t], .8f + .2f * sinf((float)u->t * 3.f));
    }
    int px = lx + (int)(e->pos / view_len * lw);
    dr_vline(px, ly - 4, ly + 4 * lh + 1, rec ? RED : INK, 1.f);
    dr_tri((float)px - 4, (float)ly - 8, (float)px + 4, (float)ly - 8, (float)px, (float)ly - 2, rec ? RED : INK, 1.f);
    if (u->quick_next < 0 && !rec) dr_text_c(SCR_W / 2, 92, "ALL FOUR TRACKS ARE USED: Y FOR A NEW QUICK TAPE", TXT_M, ACC, 1.f);

    if (u->guide_open) { guide(u); return; }
    toast(u);
    if (rec) hints("A END TAKE   B STOP   X UNDO");
    else hints("A REC   B PLAY   X UNDO   Y NEW TAPE   SELECT+START FULL FERRIC");
}

void view_draw(uint32_t *fb, const UiState *u)
{
    vu_now = u->t;
    colours();
    dr_target(fb);
    backdrop();
    if (u->quick && !u->send_open) { quick(u); backdrop_end(); return; }
    switch (u->tab) {
    case TAB_DECK: deck(u); break;
    case TAB_BENCH: bench(u); break;
    case TAB_FX: fxrack(u); break;
    case TAB_WEATHER: weather(u); break;
    case TAB_MIXER: mixer(u); break;
    case TAB_SHELF: shelf(u); break;
    case TAB_SETUP: setup(u); break;
    }
    top_bar(u);
    if (u->send_open) { send_screen(u); toast(u); }
    else if (u->guide_open) guide(u);
    else toast(u);
    backdrop_end();
}

void view_pocket(uint32_t *fb, const UiState *u)
{
    colours();
    dr_target(fb);
    dr_blend(0, 0, SCR_W, SCR_H, cc(0, 0, 0), 1.f);
    const EngineView *e = &u->ev;
    char b[72], tm[16];
    fmt_time(e->pos / (e->rate > 0 ? e->rate : 48000), tm, sizeof(tm), 0);
    if (e->rec_track >= 0) snprintf(b, sizeof(b), "RECORDING TRACK %d  %s", e->rec_track + 1, tm);
    else if (e->armed >= 0) snprintf(b, sizeof(b), "ARMED: TRACK %d WAITS FOR SOUND  %s", e->armed + 1, tm);
    if (e->armed >= 0 || e->rec_track >= 0)   /* a lamp you can see from across the room */
        dr_disc(SCR_W / 2, SCR_H / 2 - 34, 6, RED, e->rec_track >= 0 ? .9f : .35f + .3f * sinf((float)u->t * 2.5f));
    else snprintf(b, sizeof(b), "%s  %s", e->playing ? "PLAYING" : "STOPPED", tm);
    dr_text_c(SCR_W / 2, SCR_H / 2 - 10, b, TXT_M, e->rec_track >= 0 || e->armed >= 0 ? RED : DIM, .7f);
    if (u->outrec) dr_text_c(SCR_W / 2, SCR_H / 2 + 4, "TAPING WHAT YOU HEAR", TXT_M, RED, .6f);
    dr_text_c(SCR_W / 2, SCR_H - 24, "POCKET MODE: HOLD L1 + R1 TO WAKE", TXT_M, FAINT, 1.f);
}

static float ease(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }

void view_splash(uint32_t *fb, float t)
{
    colours();
    dr_target(fb);
    backdrop();
    /* the reels wind up like a tape motor: the speed ramps over WIND seconds, then holds */
    const float WIND = 0.7f, W = 7.f;
    float ang = t < WIND ? W * t * t / (2.f * WIND) : W * (t - WIND / 2.f);
    float a = ease(t / 0.25f) * (1.f - ease((t - (SPLASH_S - 0.2f)) / 0.2f));   /* fade in, and out at the end */
    TapeInfo ti;
    memset(&ti, 0, sizeof(ti));
    ti.seed = 3;
    int typed = (int)((t - 0.35f) / 0.07f);   /* the name goes on the label a letter at a time */
    if (typed < 0) typed = 0;
    if (typed > 6) typed = 6;
    snprintf(ti.name, sizeof(ti.name), "%.*s", typed, "FERRIC");
    float shape = ease((t - 0.2f) / 0.6f);    /* and the sound's shape grows along it */
    for (int i = 0; i < STRIP_N; i++) ti.strip[i] = (uint8_t)((120 + 100 * sinf(i * 0.4f)) * shape);
    cassette(SCR_W / 2, 160, 1.3f, &ti, ang, 0.7f - 0.04f * t, a, 0);
    float b = ease((t - 0.75f) / 0.3f) * a;
    dr_text_c(SCR_W / 2, 270, "FERRIC", 4, ACC, b);
    if (GLOW) dr_bloom(SCR_W / 2 - 80, 258, 160, 52, 4, GLOWC, (THEME == 2 ? .7f : 1.1f) * b);
    dr_text_c(SCR_W / 2, 310, "A FOUR TRACK FOR YOUR POCKET", TXT_M, DIM, ease((t - 0.9f) / 0.3f) * a);
    backdrop_end();
}

void view_icon(uint32_t *fb)
{
    int keep = THEME;
    THEME = 3; colours();   /* always the charcoal Porta One, whatever look is set */
    dr_target(fb);
    dr_blend(0, 0, SCR_W, SCR_H, cc(.11f, .11f, .12f), 1.f);
    float cx = SCR_W / 2.f, cy = SCR_H / 2.f;
    Col tape = cc(.36f, .22f, .13f), hub = cc(.93f, .91f, .86f);
    dr_disc(cx, cy, 94.f, tape, 1.f);   /* the wound tape */
    for (int k = 0; k < 7; k++) dr_ring(cx, cy, 46.f + 7.f * k, col_scale(tape, k % 2 ? 1.35f : .8f), .45f);
    dr_disc(cx, cy, 40.f, hub, 1.f);    /* the hub, and its teeth */
    for (int k = 0; k < 6; k++) {
        float an = -0.3f + (float)k * TAU_F / 6.f;
        dr_line(cx + cosf(an) * 14.f, cy + sinf(an) * 14.f, cx + cosf(an) * 34.f, cy + sinf(an) * 34.f, cc(.25f, .22f, .20f), 1.f, 6.f);
    }
    dr_disc(cx, cy, 13.f, cc(.12f, .11f, .11f), 1.f);
    for (int k = 0; k < 2; k++) {   /* it's spinning: two amber streaks around the edge */
        float a0 = 0.5f + k * 3.1416f;
        for (int i = 0; i < 40; i++) {
            float t0 = a0 + i * 0.03f, t1 = t0 + 0.03f, f = (float)i / 40.f;
            dr_line(cx + cosf(t0) * 106.f, cy + sinf(t0) * 106.f, cx + cosf(t1) * 106.f, cy + sinf(t1) * 106.f, ACC, f, 5.f);
        }
    }
    if (GLOW) dr_glow(cx, cy, 110.f, ACC, .10f);
    THEME = keep; colours();
}
