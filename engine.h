/* FERRIC - the tape machine. Four mono tracks on one tape, played and recorded
 * like a cassette 4-track: punch in and out on any track, overdub, loop any
 * stretch of the tape, bounce, undo.
 *
 * Tracks are kept as 16-bit samples (like a good tape). Space for the longest
 * tape is reserved up front but only takes memory as it is recorded on.
 *
 * Timing: what you play is heard by the app a little after the moment of the tape
 * you were listening to (the round trip through the adapter). Recording writes
 * that far back on the tape, so takes land in time with the other tracks.
 *
 * Threads: engine_process runs on the audio thread. Everything else is called
 * from the main thread and takes the audio lock itself. */
#ifndef FERRIC_ENGINE_H
#define FERRIC_ENGINE_H
#include <stdint.h>

#define NTRK 4

enum { MODE_REPLACE, MODE_ADD };                 /* a take wipes what was there, or adds to it */
enum { MON_ALWAYS, MON_RECORDING, MON_OFF };     /* hearing the input through the Brick */
enum { CAL_IDLE, CAL_RUNNING, CAL_DONE, CAL_FAILED };

typedef struct {
    int playing;            /* the transport is running (or winding) */
    int rec_track;          /* the track recording now, -1 for none */
    int armed;              /* the track waiting for the first sound, -1 for none */
    long take_from;         /* where the last take started by a sound began */
    int silence_ends;       /* counts takes ended by silence */
    int rec_track2, armed2; /* the partner track when two record at once (-1: none) */
    int pair;               /* two tracks at once: left and right inputs */
    long clip_len;          /* what's on the clipboard */
    int click;              /* the click: 0 off, 1 armed/recording, 2 whenever it plays */
    long beat_n;            /* counts clicks; beat_acc: the last was the first of a bar */
    int beat_acc;
    int undo_track2;        /* the second track an undo covers (-1: none) */
    const char *undo_what;  /* what the undo takes back: TAKE, CUT, PASTE, BOUNCE... */
    float eq_lo[NTRK], eq_hi[NTRK];
    int shuttle;            /* -1 rewinding, 1 winding forward, 0 no */
    double pos;             /* where the tape is, in samples */
    float speed;
    long len;               /* how much of the tape has anything on it */
    long cap;               /* the longest tape there's room for */
    int rate;
    int loop_on, loop_stage;    /* stage 0: no points, 1: IN set, 2: looping */
    long loop_in, loop_out;
    float vol[NTRK], pan[NTRK];
    int mute[NTRK], solo[NTRK];
    int used[NTRK];         /* anything recorded on it */
    float peak[NTRK];       /* what each track plays now, 0..1 */
    float in_peak;          /* the input, 0..1 */
    float out_peak;
    int rec_mode;
    float add_keep;
    int monitor;
    int can_undo, undo_track, undo_is_redo;
    int cal_state;
    float cal_ms;           /* the measured round trip */
    long latency;           /* samples */
    int full;               /* recording stopped because the tape ran out */
    int bench_on[NTRK];
    double bench_src[NTRK]; /* where on the tape each benched track is reading */
    float bench_phase[NTRK];/* 0..1 round its own loop */
    int fx_pre;             /* the rack is before the record head */
    int fx_send[NTRK];      /* each track goes through the rack (1) or stays dry (0) */
    int outrec;             /* what you hear is being taped to a file */
    int previewing;         /* a quick listen from the shelf is playing */
    float drop[NTRK];       /* how deep each track is dropping out now (weather), 0 none */
    float wx_semi[NTRK], wx_vol[NTRK], wx_drop, wx_wear;   /* the weather the engine was last given */
} EngineView;

/* the BENCH: a track can loop on its own, at its own speed, forwards or back,
 * while the tape rolls. Live until printed. */
typedef struct {
    int on, rev;            /* rev: 0 forwards, 1 backwards, 2 grains (scattered round the loop) */
    long in, out;           /* the stretch of tape it loops */
    long shift;             /* where in that stretch it starts (the splice stays at in/out) */
    float semi;             /* varispeed in semitones, -24..24 (pitch moves with speed) */
} BenchSet;

int  engine_init(int rate, int max_minutes);    /* 0 if the memory couldn't be reserved */
void engine_set_lock(void (*lock)(void), void (*unlock)(void));

/* audio thread: l/r hold the input on the way in and the output on the way out */
void engine_process(float *l, float *r, int n);
void engine_duck(int down);

/* the transport */
void engine_play(void);
void engine_stop(void);
void engine_punch(int trk);         /* start or stop recording on a track (starts the tape if stopped) */
void engine_arm(int trk);           /* this track waits for the first sound, then records (-1: none) */
void engine_set_trigger(float db);  /* how loud that first sound has to be */
void engine_set_silence_stop(float secs);   /* a take started by a sound stops after this much silence (0: never) */
void engine_finish_take(void);
void engine_set_pair(int on);       /* left input onto the chosen track, right onto its partner (1+2, 3+4) */
void engine_set_click(int mode, float bpm);
void engine_set_eq(int trk, float lo_db, float hi_db);
void engine_tidy(void);             /* call every frame: trims the quiet tail of a take silence ended */
long engine_copy(int trk, long a, long b);
long engine_cut(int trk, long a, long b);
long engine_paste(int trk, long at);      /* stop recording; a take started by a sound also stops the tape and goes back to its start */
void engine_shuttle(int dir);       /* hold to wind: -1 back, 1 forward, 0 let go */
void engine_scrub(float v);         /* the stick: wind at v times speed (minus: back), 0 let go */
void engine_locate(double pos);
void engine_loop_mark(void);        /* IN here, then OUT here (loops), then off */
void engine_loop_set(int on, long in, long out);
void engine_loop_restore(int stage, int on, long in, long out);   /* the loop exactly as it was (a stage: 0 none, 1 IN set, 2 looping) */

/* the tracks */
void engine_set_vol(int trk, float v);      /* 0..1.25 */
void engine_set_pan(int trk, float p);      /* -1..1 */
void engine_set_mute(int trk, int on);
void engine_set_solo(int trk, int on);
void engine_undo(void);             /* the last take, bounce or clear; again to redo */
int  engine_clear(int trk);
int  engine_bounce(int target);     /* the other playing tracks, mixed onto this one; 0 if nothing to bounce */

/* settings */
void engine_set_rec_mode(int m);
void engine_set_add_keep(float k);  /* in ADD mode, how much of the old sound stays each pass */
void engine_set_monitor(int m);
void engine_set_in_gain(float db);
void engine_set_level(float db);
void engine_set_motor(int real);    /* the tape takes a moment to get up to speed */
void engine_set_latency(long samples);
void engine_calibrate(void);        /* clicks out, listens for them back in (patch out to in) */

void engine_view(EngineView *v);
const uint8_t *engine_overview(int trk, int *nblocks, int *block);   /* peaks, one per block */

/* the bench */
void engine_bench_get(int trk, BenchSet *b);
void engine_bench_set(int trk, const BenchSet *b);  /* tidied to fit the tape; turning on picks up where the tape is */
int  engine_bench_print(int trk);   /* lay it onto the track (the whole tape, or the deck loop); X undoes; 0 if nothing */

/* the weather (weather.h): rides on top of the settings, never saved, never printed.
 * All zeros (vol 1) is calm, and calm leaves the sound untouched, bit for bit. */
typedef struct {
    float semi[NTRK];       /* added to each bench loop's varispeed */
    float vol[NTRK];        /* each track's level, times this (0..1) */
    float k1[6], k2[6];     /* added to each pedal's knobs (NPEDAL of them) */
    float drop;             /* dropouts on the tape, 0..1 */
    float wear;             /* the tape sounds worn, 0..1 */
} WeatherNow;
void engine_weather(const WeatherNow *w);

/* the FX rack (fx.h) */
struct FxParams;
void engine_fx_set(const struct FxParams *p);
void engine_fx_get(struct FxParams *p);
void engine_set_fx_pre(int pre);    /* 1: before the record head (goes onto tape), 0: on what you hear */
void engine_set_fx_send(int trk, int on);   /* this track through the rack, or dry */

/* taping what you hear: the output, as heard, into a ring the main thread empties */
void engine_outrec(int on);
int  engine_outrec_take(int16_t *lr, int max);  /* stereo frames waiting, up to max */

/* a quick listen from the shelf: plays lr (stereo) in place of the tape; NULL stops (with a fade) */
void engine_preview(const float *lr, long frames);

/* bringing a sound in: begin keeps the track for undo up to 'end', end lays it down */
int  engine_import_begin(int trk, long end);   /* 0 if the track is on the bench */
void engine_import_end(int trk, long end);
void engine_render_begin(void);     /* before engine_render_mix from the start of the tape */

/* tapes on the card (main thread, see store.c) */
int16_t *engine_track(int trk);
void engine_new_tape(void);                 /* stopped, empty */
void engine_loaded(long len);               /* after store.c has filled the tracks */
unsigned engine_take_dirty(void);           /* tracks changed since last asked (bit per track) */
int  engine_meta_dirty(void);               /* faders, loop points... changed */
void engine_render_mix(float *lr, long from, int n);   /* the stereo mix, for exporting */

#endif
