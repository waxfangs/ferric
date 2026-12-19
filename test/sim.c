/* FERRIC on the PC: a whole session through the real code, no SDL.
 * A pretend adapter sends the output back to the input after a delay (as a patch
 * cable would), and a pretend synth plays along. Checks that takes land in time,
 * loops, undo, bounce, saving and loading, then draws every screen.
 *   ./sim shots_dir */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#include "../engine.h"
#include "../store.h"
#include "../view.h"
#include "../draw.h"
#include "../log.h"
#include <time.h>

#define SR 48000
#define BLK 256
#define DELAY 1531          /* the pretend round trip */

static float delay_line[SR];
static long dl_w;
static int loopback;        /* output comes back in */
static int synth_on;        /* the pretend synth plays */
static long burst_at = -1;  /* the synth starts at exactly this sample (its first note there) */
static float right_gain = 1.f;   /* the right input: the left times this */
static long t_all;
static int fails;

static float synth(long t)
{
    /* a plucked note every half second, the pitch wandering */
    long ph = t % (SR / 2);
    int k = (int)(t / (SR / 2));
    float hz = 110.f * powf(2.f, (float)((k * 7) % 12) / 12.f);
    float env = expf(-(float)ph / (0.12f * SR));
    return 0.5f * env * sinf(6.2831853f * hz * (float)ph / SR);
}

static void run(double seconds)
{
    long n = (long)(seconds * SR);
    static float l[BLK], r[BLK];
    for (long done = 0; done < n; done += BLK) {
        for (int i = 0; i < BLK; i++) {
            float in = 0.f;
            if (loopback) in += delay_line[(dl_w + i + SR - DELAY) % SR];
            if (synth_on) in += synth(t_all + i);
            if (burst_at >= 0 && t_all + i >= burst_at) in += synth(t_all + i - burst_at);
            l[i] = in; r[i] = in * right_gain;
        }
        engine_process(l, r, BLK);
        for (int i = 0; i < BLK; i++) delay_line[(dl_w + i) % SR] = l[i];
        dl_w = (dl_w + BLK) % SR;
        t_all += BLK;
    }
}

static void check(int ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static double rms(int t, long a, long b)
{
    const int16_t *s = engine_track(t);
    double e = 0;
    for (long i = a; i < b; i++) e += (double)s[i] * s[i];
    return sqrt(e / (double)(b - a)) / 32768.0;
}

static void shot(const char *dir, const char *name, UiState *u, uint32_t *fb)
{
    engine_view(&u->ev);
    view_draw(fb, u);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { uint32_t p = fb[i]; fputc((p >> 16) & 255, f); fputc((p >> 8) & 255, f); fputc(p & 255, f); }
    fclose(f);
}


/* ---------- the bench and the rack ---------- */
static float capbuf[12 * SR];
static void run_cap(long n, float *dst)
{
    static float l[BLK], r[BLK];
    for (long done = 0; done < n; done += BLK) {
        memset(l, 0, sizeof(l)); memset(r, 0, sizeof(r));
        engine_process(l, r, BLK);
        for (int i = 0; i < BLK && done + i < n; i++) if (dst) dst[done + i] = l[i];
    }
}
static double zc_hz(const float *x, long n)
{
    long c = 0;
    for (long i = 1; i < n; i++) if (x[i - 1] < 0 && x[i] >= 0) c++;
    return (double)c * SR / (double)n;
}

static long first_sound(int t, long from, long to)
{
    const int16_t *s = engine_track(t);
    for (long i = from; i < to; i++) if (abs(s[i]) > 160) return i;
    return -1;
}

/* A arms a track: the tape waits, the first note starts the take, and after it the tape goes back */
static void armed_takes(void)
{
    EngineView v;
    printf("armed takes: the first sound starts them\n");
    TapeInfo at; store_new(&at);
    engine_new_tape();
    engine_set_monitor(MON_OFF); engine_set_rec_mode(MODE_REPLACE);
    engine_set_trigger(-40.f); engine_set_silence_stop(0.f);
    engine_arm(0);
    run(1.0);
    engine_view(&v);
    check(v.armed == 0 && !v.playing && v.rec_track < 0 && v.len == 0, "armed: in silence the tape just waits");
    burst_at = t_all + 1000;
    run(0.5);
    engine_view(&v);
    check(v.armed < 0 && v.rec_track == 0 && v.playing, "the first note starts the tape and the take");
    run(2.5);
    engine_finish_take();
    run(0.3);
    burst_at = -1;
    engine_view(&v);
    long on = first_sound(0, 0, 2 * SR);
    printf("  the note landed at %ld, the take began at %ld\n", on, v.take_from);
    check(on >= SR / 50 - 8 && on <= SR / 50 + 2, "it lands where the tape stood, with its attack (a moment of pre-roll before it)");
    check(rms(0, SR / 50, SR / 50 + 200) > 0.05, "the start of the note isn't cut");
    check(!v.playing && v.rec_track < 0 && (long)v.pos == v.take_from && v.take_from == 0, "after the take: stopped, back at its start, so B plays it");
    engine_undo();
    check(rms(0, 0, 4 * SR) == 0.0, "X undoes it, pre-roll and all");
    engine_undo();

    engine_set_silence_stop(1.f);
    engine_locate(4.0 * SR);
    engine_arm(1);
    run(0.3);
    burst_at = t_all + 300;
    run(2.0);
    burst_at = -1;
    engine_view(&v);
    int ends = v.silence_ends;
    check(v.rec_track == 1, "STOP AFTER SILENCE: still recording while it plays");
    run(1.6);
    engine_view(&v);
    check(!v.playing && v.rec_track < 0 && v.silence_ends == ends + 1 && (long)v.pos == v.take_from, "a second of nothing ends it, and the tape goes back");
    engine_set_silence_stop(0.f);

    /* armed while the tape rolls: the take starts at the first note, in time with the tape */
    engine_locate(0);
    engine_play();
    engine_arm(2);
    run(0.5);
    engine_view(&v);
    long p0 = (long)v.pos;
    burst_at = t_all + 500;
    run(1.5);
    engine_view(&v);
    check(v.rec_track == 2, "armed while playing: the first note punches in");
    engine_stop();
    run(0.3);
    burst_at = -1;
    engine_view(&v);
    long want = p0 + 500 - v.latency;
    on = first_sound(2, 0, 3 * SR);
    printf("  played along at %ld, landed at %ld\n", want, on);
    check(labs(on - want) <= 2, "and lands in time (moved back by the latency, like any overdub)");
    check(!v.playing && (long)v.pos == v.take_from && v.take_from < on, "B ends it: back at the take's start");
    engine_arm(1);
    engine_arm(-1);
    engine_view(&v);
    check(v.armed < 0, "A again disarms");
}

static long last_sound(int t, long to)
{
    const int16_t *s = engine_track(t);
    for (long i = to - 1; i >= 0; i--) if (abs(s[i]) > 160) return i;
    return -1;
}

/* two tracks at once, the click, copy/cut/paste, and trimming the quiet after a take */
static void new_tools(void)
{
    EngineView v;
    printf("two tracks at once, the click, copy and paste, trimming\n");
    TapeInfo nt; store_new(&nt);
    engine_new_tape();
    engine_set_monitor(MON_OFF); engine_set_rec_mode(MODE_REPLACE);
    engine_set_trigger(-40.f); engine_set_silence_stop(0.f);

    engine_set_pair(1); right_gain = -0.5f;
    engine_arm(0);
    run(0.2);
    burst_at = t_all + 100;
    run(2.5);
    engine_finish_take();
    run(0.3);
    burst_at = -1; right_gain = 1.f;
    engine_view(&v);
    double a = rms(0, 0, 2 * SR), b = rms(1, 0, 2 * SR);
    printf("  left %.3f, right %.3f\n", a, b);
    check(v.used[0] && v.used[1] && a > 0.05 && fabs(b / a - 0.5) < 0.03, "INPUTS TWO: left onto track 1, right onto track 2, at once");
    check(engine_track(1)[SR / 2] == -engine_track(0)[SR / 2] / 2 || abs(engine_track(1)[SR / 2] + engine_track(0)[SR / 2] / 2) <= 1, "sample for sample");
    engine_undo();
    check(rms(0, 0, 3 * SR) == 0.0 && rms(1, 0, 3 * SR) == 0.0, "X undoes both tracks of the take");
    engine_undo();
    check(fabs(rms(0, 0, 2 * SR) - a) < 1e-6 && fabs(rms(1, 0, 2 * SR) - b) < 1e-6, "and X again brings both back");
    engine_set_pair(0);

    for (int k = 0; k < NTRK; k++) engine_set_mute(k, 0);

    /* copy, paste, cut */
    long n = engine_copy(0, SR / 2, SR);
    long at = 3 * SR;
    long got = engine_paste(3, at);
    int same = got == n && n == SR / 2;
    for (long i = 0; same && i < n; i++) same = engine_track(3)[at + i] == engine_track(0)[SR / 2 + i];
    check(same, "TAPE TOOLS: copy half a second of track 1, paste it onto track 4 exactly");
    engine_undo();
    check(rms(3, at, at + n) == 0.0, "X undoes the paste");
    double before = rms(0, SR / 2, SR);
    engine_cut(0, SR / 2, SR);
    check(rms(0, SR / 2, SR) == 0.0 && before > 0.05, "cut leaves a gap");
    engine_undo();
    check(fabs(rms(0, SR / 2, SR) - before) < 1e-9, "and X puts it back");

    /* the click: a beat while armed, never on the tape */
    engine_set_click(1, 120.f);
    engine_arm(2);
    run_cap(SR, capbuf);
    int clicks = 0;
    long last_hit = -SR;
    for (long i = 0; i < SR; i++) if (fabsf(capbuf[i]) > 0.1f && i - last_hit > SR / 10) { clicks++; last_hit = i; }
    float mx = 0; for (long i = 0; i < SR; i++) mx = fmaxf(mx, fabsf(capbuf[i]));
    printf("  %d clicks in a second at 120 BPM (loudest %.2f)\n", clicks, mx);
    check(clicks == 2, "CLICK: armed, it ticks at the tempo");
    engine_arm(-1);
    run_cap(SR / 2, capbuf);
    mx = 0; for (long i = SR / 10; i < SR / 2; i++) mx = fmaxf(mx, fabsf(capbuf[i]));
    check(mx < 0.01f, "and stops when nothing is armed");
    engine_set_click(0, 120.f);

    /* a take that silence ends: its quiet tail is trimmed off */
    engine_set_silence_stop(1.f);
    engine_locate(6.0 * SR);
    engine_arm(3);
    run(0.2);
    burst_at = t_all + 100;
    run(1.0);
    burst_at = -1;
    run(2.5);
    engine_tidy();
    engine_view(&v);
    long ls = last_sound(3, v.cap - 2);
    printf("  last sound %.2f s, tape now ends at %.2f s\n", (double)ls / SR, (double)v.len / SR);
    check(!v.playing && v.len > ls && v.len - ls < SR * 45 / 100 && v.len - ls > SR / 5, "STOP AFTER SILENCE: the quiet tail is trimmed, the note's fade kept");
    engine_set_silence_stop(0.f);
}

static void bench_and_rack(void)
{
    EngineView v;
    printf("the bench\n");
    TapeInfo bt; store_new(&bt);
    engine_new_tape();
    engine_set_monitor(MON_OFF); engine_set_rec_mode(MODE_REPLACE);
    int16_t *t0 = engine_track(0), *t1 = engine_track(1);
    for (long i = 0; i < 10L * SR; i++) {
        t0[i] = (int16_t)(12000 * sinf(6.2831853f * 440.f * (float)i / SR));
        float ph = (float)i / SR; t1[i] = (int16_t)(12000 * sinf(6.2831853f * (200.f + 150.f * ph) * ph));   /* a rising sweep */
    }
    engine_loaded(10L * SR);
    engine_set_mute(1, 1);
    BenchSet b = { 1, 0, 1L * SR, 3L * SR, 0, -12.f };
    engine_locate(0);
    engine_bench_set(0, &b);
    engine_play();
    run_cap(SR, capbuf);
    double hz = zc_hz(capbuf + SR / 10, SR * 8 / 10);
    printf("  440 Hz at half speed plays at %.1f Hz\n", hz);
    check(fabs(hz - 220) < 3, "half speed is an octave down");
    b.semi = 12.f; engine_bench_set(0, &b);
    run_cap(SR / 2, NULL);   /* changed while rolling, it glides there like a tape motor */
    run_cap(SR / 2, capbuf);
    hz = zc_hz(capbuf + SR / 10, SR * 3 / 10);
    check(fabs(hz - 880) < 6, "double speed is an octave up");
    engine_punch(0);
    engine_view(&v);
    check(v.rec_track != 0, "a track on the bench can't be recorded over by accident");

    /* reverse: what plays is the source read backwards from the loop's end */
    engine_stop(); engine_set_mute(1, 0); engine_set_mute(0, 1);
    BenchSet r = { 1, 1, 2L * SR, 4L * SR, 0, 0.f };
    engine_bench_set(1, &r);
    engine_locate(0); engine_play();
    run_cap(SR, capbuf);
    double err = 0;
    for (long i = 10; i < SR - SR / 50; i++) { double d = capbuf[i] / 0.8 - t1[r.out - i] / 32768.0; if (fabs(d) > err) err = fabs(d); }
    printf("  reversed vs the sweep read backwards: worst difference %.5f\n", err);
    check(err < 0.002, "reverse plays the loop backwards");

    /* flipping while it runs turns the tape round where it is */
    {
        engine_view(&v); double before = v.bench_src[1];
        r.rev = 0; engine_bench_set(1, &r);
        engine_view(&v);
        check(fabs(v.bench_src[1] - before) < 2.0, "reverse turns round where the tape is, no jump");
    }

    /* shift: the loop starts further in, the splice stays put */
    r.rev = 0; r.shift = SR / 2; engine_bench_set(1, &r);
    engine_locate(0);
    run_cap(BLK * 4, capbuf);
    err = 0;
    for (long i = 1; i < BLK * 4; i++) { double d = capbuf[i] / 0.8 - t1[r.in + r.shift + i] / 32768.0; if (fabs(d) > err) err = fabs(d); }
    check(err < 0.002, "SPLICE moves where the loop starts");

    /* drift: two loops of different lengths */
    engine_set_mute(0, 0);
    b.semi = 0; b.in = 1L * SR; b.out = 3L * SR; engine_bench_set(0, &b);   /* 2.0 s */
    r.shift = 0; r.in = 2L * SR; r.out = 4L * SR + SR / 2; engine_bench_set(1, &r);   /* 2.5 s */
    engine_locate(0);
    run_cap(7L * SR + BLK * 10, NULL);
    engine_view(&v);
    double e0 = fmod(7.0 * SR + BLK * 10, 2.0 * SR) / (2.0 * SR), e1 = fmod(7.0 * SR + BLK * 10, 2.5 * SR) / (2.5 * SR);
    printf("  after 7 s: loop 1 is %.3f round (expected %.3f), loop 2 %.3f (expected %.3f)\n", v.bench_phase[0], e0, v.bench_phase[1], e1);
    check(fabs(v.bench_phase[0] - e0) < 0.01 && fabs(v.bench_phase[1] - e1) < 0.01, "loops of different lengths drift against each other");
    engine_locate(0);
    engine_view(&v);
    check(v.bench_phase[0] == 0 && v.bench_phase[1] == 0, "back to the start: they line up again");

    /* print: what's laid down is what was heard */
    engine_set_mute(1, 1);
    b.semi = -5.f; b.shift = SR / 3; engine_bench_set(0, &b);
    engine_locate(0);
    run_cap(10L * SR, capbuf);
    engine_stop();
    static int16_t before[10 * SR];
    memcpy(before, t0, sizeof(before));
    check(engine_bench_print(0), "printed");
    err = 0;
    for (long i = 0; i < 10L * SR; i++) { double d = capbuf[i] / 0.8 - t0[i] / 32768.0; if (fabs(d) > err) err = fabs(d); }
    engine_view(&v);
    printf("  printed vs heard: worst difference %.5f\n", err);
    check(err < 0.0005 && !v.bench_on[0], "the print matches what was heard, and the track is plain tape again");
    engine_undo();
    engine_view(&v);
    check(memcmp(before, t0, sizeof(before)) == 0 && v.bench_on[0], "X undoes the print: the tape and the bench loop come back");
    engine_undo(); engine_undo();

    /* saved with the tape */
    store_capture(&bt); store_save(&bt, engine_take_dirty()); store_wait();
    TapeInfo bb; store_load(bt.id, &bb);
    BenchSet g; engine_bench_get(1, &g);
    check(g.on && g.out - g.in == 5L * SR / 2 && bb.bench[0].semi == -5.f, "bench loops are saved with the tape");
    for (int k = 0; k < NTRK; k++) { BenchSet z = { 0 }; engine_bench_set(k, &z); engine_set_mute(k, 0); }
    engine_stop();
   

}

/* ---------- the left stick ---------- */
static void bend_tests(void)
{
    printf("the left stick\n");
    engine_new_tape();
    engine_set_monitor(MON_OFF);
    int16_t *t0 = engine_track(0);
    for (long i = 0; i < 10L * SR; i++) t0[i] = (int16_t)(12000 * sinf(6.2831853f * 1000.f * (float)i / SR));
    engine_loaded(10L * SR);
    for (int k = 1; k < NTRK; k++) engine_set_mute(k, 1);
    /* punching in and out over what's there (silence in): both ends crossfade, no jump */
    {
        engine_locate(2L * SR);
        engine_punch(0);
        run_cap(BLK * 40, NULL);
        engine_punch(0);
        run_cap(BLK * 40, NULL);
        engine_stop(); run_cap(BLK * 8, NULL);
        float worst = 0.f, sine = 0.f;
        for (long i = SR + 1; i < SR + 200; i++) sine = fmaxf(sine, fabsf((t0[i] - t0[i - 1]) / 32767.f));
        for (long i = 2L * SR - SR / 10; i < 2L * SR + SR / 2; i++) worst = fmaxf(worst, fabsf((t0[i] - t0[i - 1]) / 32767.f));
        long quiet = 0; for (long i = 2L * SR + SR / 20; i < 2L * SR + SR / 10; i++) quiet += abs(t0[i]) < 400;
        printf("  punch over a tone: biggest step %.3f (the tone's own %.3f)\n", worst, sine);
        check(quiet > SR / 25, "a punch replaces what was there");
        check(worst < sine * 1.3f, "punching in and out don't click");
        engine_undo();
    }
    /* pressing play: full pitch straight away (no motor glide), and no jump (no click) */
    engine_locate(SR + 7.3);
    engine_play();
    run_cap(BLK * 18, capbuf);   /* whole blocks, so the two captures join up exactly */
    engine_stop(); run_cap(BLK * 18, capbuf + BLK * 18);
    float jump = 0.f;
    long at = 0;
    for (long i = 1; i < BLK * 36; i++) if (fabsf(capbuf[i] - capbuf[i - 1]) > jump) { jump = fabsf(capbuf[i] - capbuf[i - 1]); at = i; }
    (void)at;
    double early = zc_hz(capbuf + SR / 200, SR / 50);   /* 5 to 25 ms in */
    printf("  from stop: %.0f Hz 5-25 ms in, biggest step %.3f\n", early, jump);
    check(fabs(early - 1000.0) < 60.0, "play starts at full pitch (no glide)");
    float smooth = 0.f;
    for (long i = SR / 20; i < SR / 20 + 200; i++) smooth = fmaxf(smooth, fabsf(capbuf[i] - capbuf[i - 1]));
    check(jump < smooth * 1.3f, "play and stop don't click");
    BenchSet b = { .on = 1, .in = SR, .out = 3L * SR };
    engine_bench_set(0, &b);
    engine_play();
    run_cap(SR, capbuf);
    double flat = zc_hz(capbuf + SR / 2, SR / 2);
    engine_bend(0, 3.f);
    run_cap(SR, capbuf);
    double up = zc_hz(capbuf + SR / 2, SR / 2);
    engine_bend(0, 0.f);
    run_cap(SR, capbuf);
    double back = zc_hz(capbuf + SR / 2, SR / 2);
    printf("  %.1f Hz, bent %.1f Hz (expected %.1f), let go %.1f Hz\n", flat, up, flat * pow(2.0, 3.0 / 12.0), back);
    check(fabs(up / flat - pow(2.0, 3.0 / 12.0)) < 0.01, "the stick bends a bench loop up three semitones");
    check(fabs(back / flat - 1.0) < 0.005, "let go, it springs back");
    BenchSet g; engine_bench_get(0, &g);
    check(g.semi == 0.f, "the bend never changes the loop's own speed");
    b.rev = 2; engine_bench_set(0, &b); engine_bench_get(0, &g);
    check(g.rev == 0, "an old tape's grains loop comes back as a plain forwards loop");
    engine_stop();
    BenchSet z = { 0 }; engine_bench_set(0, &z);
    for (int k = 1; k < NTRK; k++) engine_set_mute(k, 0);
   
}

/* ---------- erasing and deleting tapes ---------- */
static void delete_tests(void)
{
    printf("deleting tapes\n");
    TapeInfo keep, gone, gone2;
    store_new(&keep); store_save(&keep, 0); store_wait();
    store_new(&gone); store_save(&gone, 0); store_wait();
    store_new(&gone2); store_save(&gone2, 0); store_wait();
    check(store_erase(gone.id) && store_erase(gone2.id), "two tapes deleted");
    TapeInfo t;
    check(!store_load(gone.id, &t) && !store_load(gone2.id, &t), "they're gone for good");
    check(store_load(keep.id, &t), "a tape still on the shelf is untouched");
    store_erase(keep.id);
}

int main(int argc, char **argv)
{
    char shots[512];
    if (!getcwd(shots, sizeof(shots))) return 1;
    strcat(shots, "/");
    strcat(shots, argc > 1 ? argv[1] : "shots");
    mkdir(shots, 0755);
    if (system("rm -rf /tmp/ferric-sim && mkdir -p /tmp/ferric-sim") != 0) return 1;
    if (chdir("/tmp/ferric-sim") != 0) return 1;
    nlog_open("/dev/null");
    check(engine_init(SR, 5), "room for a 5 minute tape");
    store_init();
    TapeInfo tape;
    store_new(&tape);
    EngineView v;

    printf("measuring the round trip (patched out to in, %d samples)\n", DELAY);
    loopback = 1;
    engine_calibrate();
    for (int k = 0; k < 40; k++) { run(0.1); engine_view(&v); if (v.cal_state != CAL_RUNNING) break; }
    printf("  measured %ld samples (%.2f ms)\n", v.latency, v.cal_ms);
    check(v.cal_state == CAL_DONE && labs(v.latency - DELAY) <= 2, "the round trip is measured right");
    loopback = 0;

    printf("track 1: the synth, 8 seconds\n");
    engine_set_monitor(MON_OFF);
    synth_on = 1;
    engine_punch(0);
    run(8.0);
    engine_stop();
    run(0.5);
    synth_on = 0;
    engine_view(&v);
    check(v.used[0] && rms(0, SR, 7 * SR) > 0.05, "track 1 has the synth on it");
    check(!v.playing && v.rec_track < 0, "stopped");

    printf("track 2: playing along to track 1 (what comes back is what was heard, %d samples late)\n", DELAY);
    engine_locate(0);
    loopback = 1;
    engine_punch(1);
    run(8.0);
    engine_stop();
    run(0.5);
    loopback = 0;
    /* where does track 2 line up with track 1? */
    const int16_t *a = engine_track(0), *b = engine_track(1);
    long best_lag = 9999; double best = -1;
    for (long lag = -300; lag <= 300; lag++) {
        double s = 0;
        for (long i = 2 * SR; i < 6 * SR; i += 3) s += (double)a[i] * b[i + lag];
        if (s > best) { best = s; best_lag = lag; }
    }
    printf("  track 2 lines up with track 1 at %+ld samples\n", best_lag);
    check(labs(best_lag) <= 1, "takes land in time with the tape");

    printf("a loop from 2.0 to 4.0 s, adding on, three times round\n");
    engine_locate(2.0 * SR);
    engine_play();
    run(0.3);
    engine_loop_mark();      /* IN */
    run(1.7);
    engine_loop_mark();      /* OUT: round we go */
    engine_view(&v);
    check(v.loop_on && labs(v.loop_in - (long)(2.3 * SR)) < SR / 10 && v.pos < 2.5 * SR, "the loop is set and the tape went round");
    engine_set_rec_mode(MODE_ADD);
    engine_set_add_keep(0.7f);
    synth_on = 1;
    engine_punch(2);
    run(1.7 * 3 + 0.2);
    engine_punch(2);
    run(0.2);
    synth_on = 0;
    engine_view(&v);
    check(v.used[2] && rms(2, (long)(2.4 * SR), (long)(3.9 * SR)) > 0.05, "track 3 has the loop on it");
    check(rms(2, (long)(4.2 * SR), 6 * SR) < 0.001, "and nothing past the loop");
    check(v.pos >= v.loop_in && v.pos <= v.loop_out, "still going round");
    engine_stop();
    run(0.3);

    printf("undo, redo\n");
    engine_undo();
    check(rms(2, 0, 8 * SR) == 0.0, "undo takes track 3 away");
    engine_undo();
    check(rms(2, (long)(2.4 * SR), (long)(3.9 * SR)) > 0.05, "redo puts it back");

    printf("bounce 1-3 onto 4\n");
    check(engine_bounce(3), "bounced");
    engine_view(&v);
    check(v.used[3] && v.mute[0] && v.mute[1] && v.mute[2] && !v.mute[3], "track 4 has the mix, 1-3 are muted");
    engine_undo();
    engine_view(&v);
    check(!v.used[3] && !v.mute[0], "undo puts things back");
    engine_undo();

    printf("saving and loading\n");
    store_capture(&tape);
    unsigned d = engine_take_dirty();
    check(d == 0xF, "all four tracks need saving");
    store_save(&tape, d);
    store_wait();
    static int16_t keep[NTRK][8 * SR];
    for (int t = 0; t < NTRK; t++) memcpy(keep[t], engine_track(t), sizeof(keep[t]));
    long keep_len = v.len;
    TapeInfo t2;
    store_new(&t2);
    engine_new_tape();
    engine_view(&v);
    check(v.len == 0 && !v.used[0], "a blank tape");
    TapeInfo back;
    check(store_load(tape.id, &back), "loaded");
    engine_view(&v);
    int same = v.len == keep_len;
    for (int t = 0; t < NTRK && same; t++) same = memcmp(keep[t], engine_track(t), sizeof(keep[t])) == 0;
    check(same, "every sample came back");
    check(v.mute[0] && v.loop_on, "faders and loop came back");
    store_export(&back);
    store_wait();
    printf("  %s\n", store_last_result());
    TapeInfo list[8];
    int n = store_list(list, 8);
    check(n == 2, "two tapes on the shelf");

    armed_takes();
    new_tools();
    bench_and_rack();
    bend_tests();
    delete_tests();
    store_load(back.id, &back);

    /* the screens */
    printf("drawing the screens\n");
    static uint32_t fb[SCR_W * SCR_H];
    UiState u;
    memset(&u, 0, sizeof(u));
    u.rec_wait = 1; u.trig_db = -40.f; u.zero_pos = -1; u.bpm = 100.f;
    u.t = 1.0; u.tape = &back; u.sel = 2; u.battery = 82; u.out_label = "ADAPTER"; u.in_ok = 1;
    engine_set_mute(0, 0); engine_set_mute(1, 0); engine_set_mute(2, 0); engine_set_mute(3, 1);
    engine_set_vol(1, 0.55f); engine_set_pan(1, -0.6f); engine_set_pan(2, 0.4f); engine_set_solo(2, 0);
    engine_locate(3.1 * SR);
    engine_play();
    synth_on = 1;
    engine_punch(2);
    run(0.6);
    u.tab = TAB_DECK; shot(shots, "1-deck", &u, fb);
    u.snap = 1; u.bpm = 120.f; shot(shots, "1e-deck-snap", &u, fb); u.snap = 0;
    u.zoom = 6.f; shot(shots, "1c-deck-zoomed", &u, fb);
    u.zoom = 60.f; shot(shots, "1d-deck-zoomed-close", &u, fb);
    u.zoom = 1.f;
    engine_punch(2); run(0.1); synth_on = 0;
    {   /* the click's lamp, the zero, two tracks armed */
        engine_stop(); run(0.3);
        engine_set_click(1, 96.f); u.bpm = 96.f; u.zero_pos = 1.5 * SR;
        engine_set_pair(1); u.pair_in = 1; engine_arm(2);
        run_cap(SR / 50, NULL);
        u.tab = TAB_DECK; shot(shots, "1b-deck-pair-armed", &u, fb);
        engine_arm(-1); engine_set_pair(0); u.pair_in = 0; engine_set_click(0, 96.f); u.zero_pos = -1;
        engine_locate(3.1 * SR); engine_play(); run(0.3);
    }
    {
        BenchSet b1 = { 1, 0, (long)(2.4 * SR), (long)(3.9 * SR), SR / 4, -12.f }, b2 = { 1, 1, 1L * SR, 3L * SR, 0, 3.f };
        engine_bench_set(2, &b1); engine_bench_set(0, &b2);
        run(1.3);
        for (int k = 0; k < NTRK; k++) engine_bench_get(k, &u.bench[k]);
        u.tab = TAB_BENCH; shot(shots, "6-bench", &u, fb);
    }
    /* a fuller shelf */
    for (int k = 0; k < 4; k++) { TapeInfo x; store_new(&x); for (int i = 0; i < STRIP_N; i++) x.strip[i] = (uint8_t)(k * 50 + 60 * (1 + sinf(i * 0.3f * (k + 1)))); x.len = (k + 2) * 40L * SR; x.used = (1 << (k + 1)) - 1; x.plays = k * 14; x.worn = k * 25.f; x.created += k + 1; store_save(&x, 0); store_wait(); }
    TapeInfo sh[16];
    n = store_list(sh, 16);
    u.shelf = sh; u.shelf_n = n; u.shelf_sel = 1;
    u.shelf_sel = 4;
    u.tab = TAB_SHELF; shot(shots, "3-shelf", &u, fb);
    static const char *names[] = { "INPUT GAIN", "HEAR THE INPUT", "LATENCY", "MEASURE LATENCY", "ADD-ON TAKES KEEP", "OUTPUT", "LEVEL", "LONGEST TAPE", "LOOK" };
    static const char *vals[] = { "+6 DB", "ALWAYS", "31.9 MS (MEASURED)", "PRESS A", "70%", "ADAPTER", "0 DB", "12 MIN", "PORTA ONE" };
    u.setup_n = 9;
    for (int i = 0; i < 9; i++) { u.setup_name[i] = names[i]; snprintf(u.setup_val[i], sizeof(u.setup_val[i]), "%s", vals[i]); }
    u.setup_row = 3;
    u.setup_help = "PATCH A CABLE FROM THE ADAPTER'S OUTPUT TO ITS INPUT, TURN THE VOLUME UP, THEN PRESS A. FERRIC CLICKS SIX TIMES AND LISTENS FOR THEM COMING BACK, SO TAKES LAND EXACTLY IN TIME.";
    u.tab = TAB_SETUP; shot(shots, "4-setup", &u, fb);
    /* the Wi-Fi page: waiting, a download going, and no Wi-Fi */
    u.send_open = 1; u.send_url = "http://192.168.100.24:8080/k7m2x"; u.send_msg = ""; u.send_files = 7;
    shot(shots, "4b-send-waiting", &u, fb);
    u.send_seen = 1; u.send_going = 1; snprintf(u.send_name, sizeof(u.send_name), "%s", "STATIC GARDEN track 2.wav"); u.send_part = .4f;
    shot(shots, "4c-send-sending", &u, fb);
    u.send_going = 0; u.send_sent = 3; snprintf(u.send_last, sizeof(u.send_last), "%s", "0001-STATIC-GARDEN.wav");
    shot(shots, "4d-send-sent", &u, fb);
    u.send_url = ""; u.send_sent = 0; u.send_seen = 0;
    shot(shots, "4e-send-no-wifi", &u, fb);
    u.send_open = 0;
    u.tab = TAB_DECK; u.confirm = "BOUNCE THE OTHER TRACKS ONTO TRACK 3? START AGAIN TO DO IT";
    shot(shots, "5-confirm", &u, fb);
    {   /* a few moments of the intro, and the icon */
        static const float T[] = { 0.15f, 0.5f, 0.9f };
        for (int k = 0; k < 3; k++) {
            view_splash(fb, T[k]);
            char p[600]; snprintf(p, sizeof(p), "%s/0-splash-%d.ppm", shots, k);
            FILE *f = fopen(p, "wb"); fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
            for (int i = 0; i < SCR_W * SCR_H; i++) { uint32_t q = fb[i]; fputc((q >> 16) & 255, f); fputc((q >> 8) & 255, f); fputc(q & 255, f); }
            fclose(f);
        }
        view_icon(fb);
        char p[600]; snprintf(p, sizeof(p), "%s/icon.ppm", shots);
        FILE *f = fopen(p, "wb"); fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
        for (int i = 0; i < SCR_W * SCR_H; i++) { uint32_t q = fb[i]; fputc((q >> 16) & 255, f); fputc((q >> 8) & 255, f); fputc(q & 255, f); }
        fclose(f);
    }
    view_splash(fb, SPLASH_S - 0.25f);
    { char p[600]; snprintf(p, sizeof(p), "%s/0-splash.ppm", shots); FILE *f = fopen(p, "wb"); fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H); for (int i = 0; i < SCR_W * SCR_H; i++) { uint32_t q = fb[i]; fputc((q >> 16) & 255, f); fputc((q >> 8) & 255, f); fputc(q & 255, f); } fclose(f); }

    printf(fails ? "\n%d CHECKS FAILED\n" : "\nall checks passed\n", fails);
    return fails ? 1 : 0;
}
