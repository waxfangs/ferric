/* SKIFF - sound in and out through SDL.
 * The capture device fills a small ring buffer; the playback callback takes from
 * it, runs the effect chain and plays the result. Devices are re-tried if they
 * are missing or unplugged, so the adapter can be connected after launch.
 *
 * Outputs: with SDL's ALSA driver, SKIFF reads the sound cards itself
 * (/proc/asound/cards) so it can pick the USB adapter or the Brick's own
 * speaker by card, whatever SDL calls them. Other drivers use SDL's list. */
#ifndef FERRIC_AUDIO_H
#define FERRIC_AUDIO_H

typedef struct {
    int rate;               /* 48000 */
    int frames;             /* buffer size, 128..2048 */
    char in_dev[96];        /* "auto", "none" or part of a device name */
    char out_dev[96];       /* "auto" or an output key (see OutChoice) */
} AudioConfig;

#define MAX_OUTS 8
typedef struct {
    char key[96];           /* stable id, saved in state.txt */
    char label[12];         /* ADAPTER or BRICK */
    char name[64];          /* what the system calls it */
} OutChoice;

typedef struct {
    int in_ok, out_ok;
    char in_name[64], out_name[64];
    char out_label[12];
    char out_key[96];       /* the open output's key (alsa:<card id>) */
    char driver[16];
    int out_fallback;       /* the chosen output is missing, using another */
    int rate, frames;
    float load;             /* 0..1 of the time available per buffer */
    unsigned dropouts;
    float latency_ms;       /* rough estimate, in to out */
    int cushion;            /* extra buffer added after gaps, frames (part of the latency) */
    int latency_frames;     /* the rough estimate, in frames */
} AudioStatus;

void audio_start(const AudioConfig *cfg);   /* after SDL_Init(SDL_INIT_AUDIO) */
void audio_poll(double now);                /* main loop: re-open missing devices */
void audio_device_event(int added, int iscapture, unsigned id);
void audio_stop(void);
void audio_status(AudioStatus *s);
void audio_lock(void);
void audio_unlock(void);

int  audio_outputs(OutChoice *out, int max);   /* what can be chosen right now */
int  audio_output_current(const OutChoice *list, int n);   /* index of the open one, or -1 */
void audio_choose_output(const char *key);     /* switch now, with a fade */
const char *audio_output_pref(void);           /* the chosen key, to save */

#endif
