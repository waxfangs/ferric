/* FERRIC - tapes on the card.
 *
 * tapes/tape-0001/   one folder per tape:
 *     t1.wav .. t4.wav   the four tracks (mono, 16-bit)
 *     tape.txt           its name, faders, loop points, label colours, plays, wear
 * mixdowns/          stereo mixes exported from the shelf
 * erased/            tapes taken off the shelf (nothing is ever deleted outright)
 *
 * Saving runs in the background so the music never waits for the card. */
#ifndef FERRIC_STORE_H
#define FERRIC_STORE_H
#include <stdint.h>
#include "engine.h"

#define STRIP_N 48
#define MAX_TAPES 256

typedef struct {
    int id;
    char name[32];
    long created;           /* unix time */
    long len;               /* samples */
    int rate;
    int loop_on;
    long loop_in, loop_out;
    float vol[NTRK], pan[NTRK];
    int mute[NTRK], solo[NTRK];
    unsigned seed;          /* the label's colours and pattern */
    int plays;
    float worn;             /* minutes it has been played, all told */
    int used;               /* bit per track with something on it */
    uint8_t strip[STRIP_N]; /* the sound's shape, drawn on the label */
    BenchSet bench[NTRK];   /* loops on the bench */
} TapeInfo;

int  store_init(void);
int  store_list(TapeInfo *out, int max);        /* newest first */
int  store_new(TapeInfo *t);                    /* a blank tape with a made-up name */
int  store_load(int id, TapeInfo *t);           /* into the machine */
void store_capture(TapeInfo *t);                /* the machine's current state into t (faders, loop, label shape) */
void store_save(const TapeInfo *t, unsigned tracks);   /* in the background */
void store_export(const TapeInfo *t);           /* a stereo mix into mixdowns/, in the background */
int  store_busy(void);
void store_wait(void);
const char *store_last_result(void);            /* what the last background job did, for the screen */
int  store_erase(int id);
void store_name(unsigned seed, char *out, int n);
float store_age(const TapeInfo *t);            /* how worn it is, 0 (new) .. 1 (played to bits) */

#endif
