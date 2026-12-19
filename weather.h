/* FERRIC - WEATHER: chance, on purpose.
 *
 * Five kinds of weather, each with one amount (0 = calm):
 *   SPEED     loops on the bench wander in speed (and pitch)
 *   KNOBS     the knobs of pedals that are on turn themselves
 *   LEVELS    tracks swell and fade
 *   DROPOUTS  the tape loses its grip for a moment
 *   WEAR      the tape sounds its age (old tapes more than new ones)
 * The drift is slow and smooth, and it never changes anything saved: it rides
 * on top of your settings. KEEP makes the drift as it is now your settings.
 *
 * An ACCIDENT changes a few things at random (bench loops, pedals, pans, mutes)
 * and never touches what is recorded. Every accident and KEEP can be undone,
 * one after another. */
#ifndef FERRIC_WEATHER_H
#define FERRIC_WEATHER_H
#include <stdint.h>
#include "engine.h"
#include "fx.h"

enum { WX_SPEED, WX_KNOBS, WX_LEVELS, WX_DROPOUTS, WX_WEAR, NWX };
extern const char *WX_NAMES[NWX];
extern const char *WX_ABOUT[NWX];

#define WX_HIST 120         /* the traces on the screen: 30 s, four points a second */
#define WX_UNDO 16

typedef struct {
    int on;
    float amt[NWX];                 /* 0..1 */
    float speed[NTRK], level[NTRK]; /* the drift now, -1..1 */
    float knob[NPEDAL][2];
    float hs[NTRK][WX_HIST], hl[NTRK][WX_HIST], hk[WX_HIST], hd[WX_HIST];   /* what it did lately */
    int hw;
    double ht;
    float drop_seen;
    uint32_t rng;
} Weather;

void wx_init(Weather *w, uint32_t seed);
void wx_step(Weather *w, double dt);        /* the drift moves on (only when on) */
void wx_note_drop(Weather *w, float depth); /* for the trace: how deep the tape is dropping out now */
void wx_calm(Weather *w);                   /* the drift back to nothing (amounts kept) */

/* what the engine is given (engine_weather) */
void wx_now(const Weather *w, float tape_age, WeatherNow *n);

/* everything an accident can change, kept for undoing */
typedef struct {
    FxParams fx;
    BenchSet bench[NTRK];
    float vol[NTRK], pan[NTRK];
    int mute[NTRK];
} Scene;

void wx_capture(Scene *s, const FxParams *fx);
void wx_apply(const Scene *s);              /* onto the engine (the caller keeps its own copy of fx) */
int  wx_accident(uint32_t *rng, Scene *s, const int used[NTRK], long len, int rate, char *what, int n);   /* 0: nothing it could do */
void wx_keep(const Weather *w, const WeatherNow *n, Scene *s);   /* the drift as it is now, made the settings */

#endif
