/* FERRIC - the FX rack: six pedals in a fixed chain.
 * SATURATE > WOW & FLUTTER > TAPE ECHO > GRAIN SMEAR > DECAY > HISS & DROPOUTS
 * Each has an on switch and two knobs (0..1). Pedals that are off cost nothing,
 * and a rack with everything off leaves the sound untouched, bit for bit. */
#ifndef FERRIC_FX_H
#define FERRIC_FX_H
#include <stdint.h>

#define NPEDAL 6
enum { PD_SAT, PD_WOW, PD_ECHO, PD_SMEAR, PD_DECAY, PD_HISS };
extern const char *PEDAL_NAMES[NPEDAL];
extern const char *KNOB_NAMES[NPEDAL][2];

typedef struct FxParams {
    int on[NPEDAL];
    float k1[NPEDAL], k2[NPEDAL];
    int freeze;             /* GRAIN SMEAR holds what it has */
} FxParams;

typedef struct Fx Fx;
Fx  *fx_new(int rate);
void fx_defaults(FxParams *p);
void fx_set(Fx *f, const FxParams *p);
void fx_reset(Fx *f);                   /* empty the echoes and grains */
void fx_tick(Fx *f, float *l, float *r);/* one stereo sample, in place */

#endif
