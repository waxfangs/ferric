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
#include "fx.h"
#include "weather.h"

#define STRIP_N 48
#define MAX_TAPES 1024

typedef struct {
    int id;
    char name[32];
    long created;           /* unix time */
    long len;               /* samples */
    int rate;
    int loop_on;
    long loop_in, loop_out;
    float vol[NTRK], pan[NTRK];
    float eq_lo[NTRK], eq_hi[NTRK];   /* each track's EQ, dB */
    int mute[NTRK], solo[NTRK];
    unsigned seed;          /* the label's colours and pattern */
    int plays;
    float worn;             /* minutes it has been played, all told */
    int used;               /* bit per track with something on it */
    uint8_t strip[STRIP_N]; /* the sound's shape, drawn on the label */
    BenchSet bench[NTRK];   /* loops on the bench */
    long touched;           /* unix time it was last played */
    /* its sound: the rack, where it sits, the weather, which tracks go through the rack */
    int has_sound;
    FxParams fx;
    int fx_pre, fx_send;    /* fx_send: bit per track that goes through the rack */
    int wx_on;
    float wx_amt[NWX];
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

/* the shelf */
int  store_copy(const TapeInfo *src, TapeInfo *made);   /* a new tape with the same sound (copies in the background) */
int  store_unerase(void);                    /* the last tape taken off the shelf, back on it: its id, 0 if none */
long store_preview(const TapeInfo *t, float *lr, long max);   /* a stereo mix from its loop (or start), for a quick listen */

/* bringing a sound in: a WAV or AIFF (8 to 32-bit or float, any rate, mono or stereo), onto a track from 'at'.
 * Frames laid down, 0 if it couldn't be read, -1 if it's a kind of sound it can't read, -2 if the track is on the bench. */
long store_import(const char *path, int trk, long at);
int  store_list_wavs(char names[][64], int max);   /* bring-in/ and mixdowns/, as "folder/file.wav" (or .aif, .aiff) */

#endif
