/* SKIFF - sound in and out */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#endif
#include "audio.h"
#include "platform.h"
#include "engine.h"
#include "log.h"

#define RING_FRAMES 16384            /* power of two */
#define MAX_FRAMES 4096

static AudioConfig cfg;
static SDL_AudioDeviceID in_dev, out_dev;
static char in_name[64];
static OutChoice out_open;           /* the output that is open now */
static int out_fallback;
static int in_frames, out_frames, rate;
static double next_try;

/* single-producer single-consumer ring of interleaved stereo frames */
static float ring[RING_FRAMES * 2];
static volatile unsigned ring_w, ring_r;
static volatile int priming = 1;
static volatile unsigned dropouts;   /* the output ran out of input: a gap */
static volatile unsigned skips;      /* the input piled up too far: jumped ahead */
static volatile float load;
static volatile Uint64 last_in_t;    /* when the input last delivered a block */

/* Drift matching. The input and the output can run on different clocks (the FM-1
 * over USB in, the Brick's own chip out), which slowly drift apart. Instead of
 * waiting or jumping when they do, the input is read very slightly faster or
 * slower (well under 1%, far too little to hear as a pitch change) so the buffer
 * between them stays at the same fill. Reads between samples are interpolated. */
static double rd_frac;               /* fractional read position past ring_r */
static double fill_avg;              /* smoothed buffer fill error, in frames */
static double drift_i;               /* the learned clock difference */
static volatile float drift_ppm;     /* for the log */
#define DRIFT_MAX 0.005              /* never more than 0.5% */

static float buf_l[MAX_FRAMES], buf_r[MAX_FRAMES];

/* The cushion. On some devices the input and output take turns unevenly, so the
 * output can find the buffer a little short and run dry for a moment (a gap). Each
 * gap adds a small step of extra buffer, so a device settles on just the delay it
 * needs. It starts at nothing each time the app opens. */
#define CUSHION_STEP 128
#define CUSHION_MAX 2048             /* about 43 ms at most */
static volatile int cushion;

/* The cushion is remembered between sessions in cushion.txt, for the same input,
 * output and buffer size only, so SKIFF starts already settled. */
#define CUSHION_FILE "cushion.txt"
static char cushion_key[200];

static void make_cushion_key(char *k, size_t n)
{
    snprintf(k, n, "%d|%s|%s", cfg.frames, out_open.key, in_name);
    for (char *p = k; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
}

static void cushion_recall(void)
{
    make_cushion_key(cushion_key, sizeof(cushion_key));
    FILE *f = fopen(CUSHION_FILE, "r");
    if (!f) return;
    char line[300];
    int saved = -1;
    if (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, cushion_key) && fgets(line, sizeof(line), f)) saved = atoi(line);
    }
    fclose(f);
    if (saved > 0) {
        if (saved > CUSHION_MAX) saved = CUSHION_MAX;
        cushion = saved;
        nlog("cushion remembered: %.1f ms", saved * 1000.0 / (rate > 0 ? rate : 48000));
    }
}

static void cushion_save(void)
{
    if (!cushion_key[0]) return;
    make_cushion_key(cushion_key, sizeof(cushion_key));   /* the devices in use now */
    FILE *f = fopen(CUSHION_FILE ".tmp", "w");
    if (!f) return;
    fprintf(f, "%s\n%d\n", cushion_key, cushion);
    if (fclose(f) == 0) rename(CUSHION_FILE ".tmp", CUSHION_FILE);
}

/* Soft edges: when a gap does happen, the input fades out over its last couple of
 * milliseconds and back in when it returns, so it's a tiny dip rather than a pop.
 * Effects keep ringing through it. */
#define EDGE 96                      /* 2 ms at 48 kHz */
static int fade_in_left;

/* Priority: each sound thread asks once to run ahead of the screen and the rest of
 * the system, so it isn't kept waiting when they're busy. */
enum { PRIO_UNTRIED, PRIO_REALTIME, PRIO_RAISED, PRIO_NORMAL };
static volatile int prio_got[2];     /* [0] input, [1] output: what each thread got */
static __thread int prio_tried;

static void raise_priority(int out)
{
    if (prio_tried) return;
    prio_tried = 1;
    int got = PRIO_NORMAL;
#ifdef __linux__
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = out ? 70 : 72;   /* the input is light and must never wait on the output */
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0) got = PRIO_REALTIME;
    else if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -15) == 0) got = PRIO_RAISED;
#endif
    prio_got[out] = got;
}

static int contains_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

static const char *driver(void)
{
    const char *d = SDL_GetCurrentAudioDriver();
    return d ? d : "?";
}

/* ---------- callbacks (audio threads) ---------- */

static void capture_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    raise_priority(0);
    const float *in = (const float *)stream;
    int frames = len / (int)(2 * sizeof(float));
    unsigned w = __atomic_load_n(&ring_w, __ATOMIC_RELAXED);
    unsigned r = __atomic_load_n(&ring_r, __ATOMIC_ACQUIRE);
    int space = RING_FRAMES - (int)(w - r);
    if (frames > space) frames = space;   /* playback has stalled: drop the newest */
    for (int i = 0; i < frames; i++) {
        unsigned k = ((w + (unsigned)i) & (RING_FRAMES - 1)) * 2;
        ring[k] = in[2 * i];
        ring[k + 1] = in[2 * i + 1];
    }
    __atomic_store_n(&ring_w, w + (unsigned)frames, __ATOMIC_RELEASE);
    __atomic_store_n(&last_in_t, SDL_GetPerformanceCounter(), __ATOMIC_RELEASE);
}

static void playback_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    raise_priority(1);
    Uint64 t0 = SDL_GetPerformanceCounter();
    float *out = (float *)stream;
    int frames = len / (int)(2 * sizeof(float));
    if (frames > MAX_FRAMES) frames = MAX_FRAMES;

    int got = 0;
    if (in_dev) {
        unsigned r = __atomic_load_n(&ring_r, __ATOMIC_RELAXED);
        unsigned w = __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE);
        int avail = (int)(w - r);
        int chunk = in_frames > frames ? in_frames : frames;
        int inb = in_frames > 0 ? in_frames : frames;
        /* The fill counts what has built up inside the input since its last block,
         * so it moves smoothly instead of in block-sized steps as the two clocks slide
         * past each other. Enough is kept for an input block arriving just too late. */
        double since = (double)(Sint64)(t0 - __atomic_load_n(&last_in_t, __ATOMIC_ACQUIRE)) / (double)SDL_GetPerformanceFrequency();
        double part = since * rate;
        if (part < 0) part = 0;
        if (part > inb) part = inb;
        double fill = avail + part;
        int target = inb + frames + 256 + cushion;
        if (avail > target + 4 * chunk) {   /* far behind (a stall, not drift): jump */
            r += (unsigned)(avail - target);
            avail = target; fill = target;
            rd_frac = 0; fill_avg = 0;
            fade_in_left = EDGE;   /* the jump comes in with a short fade, not a click */
            skips++;
        }
        if (priming && fill >= target) {   /* start again exactly on target */
            int ex = (int)(fill - target);
            if (ex > avail - frames - 1) ex = avail - frames - 1;
            if (ex > 0) { r += (unsigned)ex; avail -= ex; fill -= ex; }
            priming = 0; rd_frac = 0; fill_avg = fill - target;
            fade_in_left = EDGE;
        }
        if (!priming) {
            /* steer the read speed so the fill settles on target */
            fill_avg += ((fill - target) - fill_avg) * 0.02;
            drift_i += fill_avg * 3e-7 * frames / (double)rate;
            if (drift_i > DRIFT_MAX) drift_i = DRIFT_MAX;
            if (drift_i < -DRIFT_MAX) drift_i = -DRIFT_MAX;
            double ratio = 1.0 + drift_i + fill_avg * 4e-6;
            if (ratio > 1.0 + DRIFT_MAX) ratio = 1.0 + DRIFT_MAX;
            if (ratio < 1.0 - DRIFT_MAX) ratio = 1.0 - DRIFT_MAX;
            drift_ppm = (float)(drift_i * 1e6);
            double pos = rd_frac;
            for (; got < frames; got++) {
                int idx = (int)pos;
                if (idx + 1 >= avail) break;           /* ran out */
                float f = (float)(pos - idx);
                unsigned k0 = ((r + (unsigned)idx) & (RING_FRAMES - 1)) * 2;
                unsigned k1 = ((r + (unsigned)idx + 1) & (RING_FRAMES - 1)) * 2;
                buf_l[got] = ring[k0] + (ring[k1] - ring[k0]) * f;
                buf_r[got] = ring[k0 + 1] + (ring[k1 + 1] - ring[k0 + 1]) * f;
                if (fade_in_left > 0) {   /* coming back after a gap, or at the start */
                    float g = 1.f - (float)fade_in_left / (float)(EDGE + 1);
                    buf_l[got] *= g; buf_r[got] *= g;
                    fade_in_left--;
                }
                pos += ratio;
            }
            int used = (int)pos;
            if (used > avail) used = avail;
            rd_frac = pos - (double)used;
            r += (unsigned)used;
            if (got < frames) {
                /* ran short: fade out over what we did get, then wait for a bigger cushion */
                int k = got < EDGE ? got : EDGE;
                for (int i = 0; i < k; i++) {
                    float g = (float)(k - i) / (float)(k + 1);
                    buf_l[got - k + i] *= g; buf_r[got - k + i] *= g;
                }
                priming = 1; dropouts++; rd_frac = 0; fade_in_left = 0;
                if (cushion < CUSHION_MAX) cushion += CUSHION_STEP;
            }
        }
        __atomic_store_n(&ring_r, r, __ATOMIC_RELEASE);
    }
    for (int i = got; i < frames; i++) buf_l[i] = buf_r[i] = 0.f;

    engine_process(buf_l, buf_r, frames);

    for (int i = 0; i < frames; i++) { out[2 * i] = buf_l[i]; out[2 * i + 1] = buf_r[i]; }
    for (int i = frames * 2; i < len / (int)sizeof(float); i++) out[i] = 0.f;

    double spent = (double)(SDL_GetPerformanceCounter() - t0) / (double)SDL_GetPerformanceFrequency();
    float l = (float)(spent * rate / (frames > 0 ? frames : 1));
    load = load * 0.9f + l * 0.1f;
}

/* ---------- the list of outputs ---------- */

/* ALSA: read the cards straight from the kernel.
 * " 1 [Device         ]: USB-Audio - USB Audio Device" */
static int alsa_outputs(OutChoice *o, int max)
{
    FILE *f = fopen("/proc/asound/cards", "r");
    if (!f) return 0;
    int n = 0;
    char line[256];
    while (n < max && fgets(line, sizeof(line), f)) {
        int num;
        char id[32], drv[32], longname[64];
        if (sscanf(line, " %d [%31[^] ] %*[^:]: %31s - %63[^\n]", &num, id, drv, longname) != 4) continue;
        char pcm[64];
        snprintf(pcm, sizeof(pcm), "/proc/asound/card%d/pcm0p", num);
        if (access(pcm, F_OK) != 0) continue;   /* no playback on this card */
        int usb = contains_ci(drv, "usb");
        snprintf(o[n].key, sizeof(o[n].key), "alsa:%s", id);
        char both[100];
        snprintf(both, sizeof(both), "%s %s", id, longname);
        snprintf(o[n].label, sizeof(o[n].label), "%s", usb ? "ADAPTER" : platform_builtin_label(both));
        snprintf(o[n].name, sizeof(o[n].name), "%s", longname);
        n++;
    }
    fclose(f);
    return n;
}

static int sdl_outputs(OutChoice *o, int max)
{
    int n = 0, count = SDL_GetNumAudioDevices(0);
    for (int i = 0; i < count && n < max; i++) {
        const char *nm = SDL_GetAudioDeviceName(i, 0);
        if (!nm) continue;
        snprintf(o[n].key, sizeof(o[n].key), "sdl:%s", nm);
        snprintf(o[n].label, sizeof(o[n].label), "%s", contains_ci(nm, "usb") ? "ADAPTER" : platform_builtin_label(nm));
        snprintf(o[n].name, sizeof(o[n].name), "%s", nm);
        n++;
    }
    if (n == 0 && max > 0) {
        snprintf(o[0].key, sizeof(o[0].key), "default");
        snprintf(o[0].label, sizeof(o[0].label), "SYSTEM");
        snprintf(o[0].name, sizeof(o[0].name), "system default");
        n = 1;
    }
    return n;
}

int audio_outputs(OutChoice *o, int max)
{
    int n = 0;
    if (!strcmp(driver(), "alsa")) n = alsa_outputs(o, max);
    if (n == 0) n = sdl_outputs(o, max);
    return n;
}

int audio_output_current(const OutChoice *list, int n)
{
    if (!out_dev) return -1;
    for (int i = 0; i < n; i++) if (!strcmp(list[i].key, out_open.key)) return i;
    return -1;
}

const char *audio_output_pref(void) { return cfg.out_dev; }

/* the output to use: the chosen one if present, else the adapter, else the first */
static int resolve(const OutChoice *o, int n, int *fallback)
{
    *fallback = 0;
    if (strcmp(cfg.out_dev, "auto") != 0) {
        for (int i = 0; i < n; i++) if (!strcmp(o[i].key, cfg.out_dev)) return i;
        /* older settings may hold part of a device name */
        for (int i = 0; i < n; i++) if (contains_ci(o[i].name, cfg.out_dev)) return i;
        *fallback = 1;
    }
    for (int i = 0; i < n; i++) if (!strcmp(o[i].label, "ADAPTER")) return i;
    return n > 0 ? 0 : -1;
}

/* ---------- devices ---------- */

static void list_devices(void)
{
    static int last_in = -1, last_out = -1;
    int ni = SDL_GetNumAudioDevices(1), no = SDL_GetNumAudioDevices(0);
    if (ni == last_in && no == last_out) return;
    last_in = ni; last_out = no;
    nlog("audio driver: %s", driver());
    nlog("SDL inputs (%d):", ni);
    for (int i = 0; i < ni; i++) nlog("  %s", SDL_GetAudioDeviceName(i, 1));
    nlog("SDL outputs (%d):", no);
    for (int i = 0; i < no; i++) nlog("  %s", SDL_GetAudioDeviceName(i, 0));
    OutChoice o[MAX_OUTS];
    int n = audio_outputs(o, MAX_OUTS);
    nlog("output choices (%d):", n);
    for (int i = 0; i < n; i++) nlog("  %-8s %s  [%s]", o[i].label, o[i].name, o[i].key);
}

static SDL_AudioDeviceID open_dev(int capture, const char *name, const char *alsa_dev, int *frames_out)
{
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = rate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = (Uint16)cfg.frames;
    want.callback = capture ? capture_cb : playback_cb;
    if (alsa_dev) setenv("AUDIODEV", alsa_dev, 1);   /* SDL's ALSA driver opens this for the default device */
    SDL_AudioDeviceID id = SDL_OpenAudioDevice(name, capture, &want, &have, 0);
    if (alsa_dev) unsetenv("AUDIODEV");
    const char *what = alsa_dev ? alsa_dev : name ? name : "(default)";
    if (!id) {
        static char last[2][200];   /* log each failure once, not every retry */
        char msg[200];
        snprintf(msg, sizeof(msg), "'%s': %s", what, SDL_GetError());
        if (strcmp(msg, last[capture])) { nlog("%s failed %s", capture ? "input" : "output", msg); snprintf(last[capture], sizeof(last[capture]), "%s", msg); }
        return 0;
    }
    *frames_out = have.samples;
    nlog("%s open: '%s' %d Hz, %d frames", capture ? "input" : "output", what, have.freq, have.samples);
    return id;
}

static int open_output(const OutChoice *c)
{
    char alsa[64];
    const char *name = NULL, *dev = NULL;
    if (!strncmp(c->key, "alsa:", 5)) { snprintf(alsa, sizeof(alsa), "plughw:CARD=%s,DEV=0", c->key + 5); dev = alsa; }
    else if (!strncmp(c->key, "sdl:", 4)) name = c->key + 4;
    SDL_AudioDeviceID id = open_dev(0, name, dev, &out_frames);
    if (!id) return 0;
    /* start clean: whatever piled up in the input while there was no output is dropped */
    __atomic_store_n(&ring_r, __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
    priming = 1;
    out_open = *c;
    out_dev = id;
    SDL_PauseAudioDevice(out_dev, 0);
    return 1;
}

static void open_best_output(void)
{
    OutChoice o[MAX_OUTS];
    int n = audio_outputs(o, MAX_OUTS), fb;
    int i = resolve(o, n, &fb);
    if (i >= 0 && open_output(&o[i])) { out_fallback = fb; return; }
    /* the chosen card wouldn't open: try the others, then the system default */
    for (int k = 0; k < n; k++) if (k != i && open_output(&o[k])) { out_fallback = 1; return; }
    OutChoice def = { "default", "SYSTEM", "system default" };
    if (open_output(&def)) out_fallback = 1;
}

static void close_output(void)
{
    if (!out_dev) return;
    SDL_CloseAudioDevice(out_dev);
    out_dev = 0;
}

static void try_open(void)
{
    list_devices();
    if (!out_dev) open_best_output();
    if (!in_dev && strcmp(cfg.in_dev, "none") != 0) {
        const char *nm = NULL;
        int n = SDL_GetNumAudioDevices(1);
        if (strcmp(cfg.in_dev, "auto") != 0) {
            for (int i = 0; i < n && !nm; i++) { const char *d = SDL_GetAudioDeviceName(i, 1); if (d && contains_ci(d, cfg.in_dev)) nm = d; }
        } else {
            for (int i = 0; i < n && !nm; i++) { const char *d = SDL_GetAudioDeviceName(i, 1); if (d && contains_ci(d, "usb")) nm = d; }
        }
        snprintf(in_name, sizeof(in_name), "%s", nm ? nm : "default");
        int f = 0;
        SDL_AudioDeviceID id = open_dev(1, nm, NULL, &f);
        if (id) {
            if (out_dev) SDL_LockAudioDevice(out_dev);
            __atomic_store_n(&ring_r, __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
            priming = 1;
            in_frames = f;
            in_dev = id;
            if (!cushion_key[0] && out_dev) cushion_recall();
            if (out_dev) SDL_UnlockAudioDevice(out_dev);
            SDL_PauseAudioDevice(in_dev, 0);
        }
    }
}

void audio_start(const AudioConfig *c)
{
    cfg = *c;
    if (cfg.frames < 64) cfg.frames = 64;
    if (cfg.frames > 2048) cfg.frames = 2048;
    if (!cfg.out_dev[0]) snprintf(cfg.out_dev, sizeof(cfg.out_dev), "auto");
    rate = cfg.rate > 0 ? cfg.rate : 48000;
    try_open();
}

void audio_choose_output(const char *key)
{
    snprintf(cfg.out_dev, sizeof(cfg.out_dev), "%s", key);
    engine_duck(1);
    SDL_Delay(25);
    close_output();
    open_best_output();
    engine_duck(0);
}

static void log_sound(const char *when)
{
    nlog("sound %s: gaps %u, jumps %u, clock difference %+.0f ppm, cushion %.1f ms", when, dropouts, skips,
         (double)drift_ppm, cushion * 1000.0 / (rate > 0 ? rate : 48000));
}

static const char *prio_name(int p)
{
    return p == PRIO_REALTIME ? "realtime" : p == PRIO_RAISED ? "raised" : "normal";
}

void audio_poll(double now)
{
    static double next_log = 30.0;
    static unsigned last_d, last_s;
    static int logged_prio[2];
    for (int k = 0; k < 2; k++) {   /* note once what each sound thread was given */
        int p = prio_got[k];
        if (p != PRIO_UNTRIED && p != logged_prio[k]) {
            nlog("%s priority: %s", k ? "output" : "input", prio_name(p));
            logged_prio[k] = p;
        }
    }
    if (now >= next_log) {
        next_log = now + 30.0;
        if (in_dev && (dropouts != last_d || skips != last_s || last_d + last_s == 0)) {
            log_sound("so far");
            last_d = dropouts; last_s = skips;
            if (last_d + last_s == 0) last_d = (unsigned)-1;   /* logged the clean state once */
        }
    }
    if (now < next_try) return;
    if (in_dev && out_dev && !out_fallback) return;
    next_try = now + 2.0;
    if (out_dev && out_fallback) {   /* the chosen output came back? */
        OutChoice o[MAX_OUTS];
        int n = audio_outputs(o, MAX_OUTS), fb;
        int i = resolve(o, n, &fb);
        if (!fb && i >= 0 && strcmp(o[i].key, out_open.key) != 0) {
            nlog("chosen output is back: %s", o[i].name);
            audio_choose_output(cfg.out_dev);
        }
    }
    try_open();
}

void audio_device_event(int added, int iscapture, unsigned id)
{
    if (!added && iscapture && id == in_dev) {
        if (out_dev) SDL_LockAudioDevice(out_dev);
        SDL_AudioDeviceID d = in_dev;
        in_dev = 0;
        if (out_dev) SDL_UnlockAudioDevice(out_dev);
        SDL_CloseAudioDevice(d);
        nlog("input unplugged");
    } else if (!added && !iscapture && id == out_dev) {
        close_output();
        nlog("output unplugged");
    }
    next_try = 0;
}

void audio_stop(void)
{
    if (in_dev) log_sound("at the end");
    if (in_dev && out_dev) cushion_save();
    if (in_dev) { SDL_CloseAudioDevice(in_dev); in_dev = 0; }
    close_output();
}

void audio_status(AudioStatus *s)
{
    s->in_ok = in_dev != 0;
    s->out_ok = out_dev != 0;
    snprintf(s->in_name, sizeof(s->in_name), "%s", in_dev ? in_name : "-");
    snprintf(s->out_name, sizeof(s->out_name), "%s", out_dev ? out_open.name : "-");
    snprintf(s->out_label, sizeof(s->out_label), "%s", out_dev ? out_open.label : "-");
    snprintf(s->out_key, sizeof(s->out_key), "%s", out_dev ? out_open.key : "");
    snprintf(s->driver, sizeof(s->driver), "%s", driver());
    s->out_fallback = out_fallback;
    s->rate = rate;
    s->frames = out_frames;
    s->load = load;
    s->dropouts = dropouts;
    int chunk = in_frames > out_frames ? in_frames : out_frames;
    (void)chunk;
    s->latency_ms = (float)(2 * in_frames + 2 * out_frames + 256 + cushion) * 1000.f / (float)rate;
    s->cushion = cushion;
    s->latency_frames = 2 * in_frames + 2 * out_frames + 256 + cushion;
}

void audio_lock(void) { if (out_dev) SDL_LockAudioDevice(out_dev); }
void audio_unlock(void) { if (out_dev) SDL_UnlockAudioDevice(out_dev); }
