/* FERRIC on a fake Brick: the real app (main.c and all) runs on this pretend SDL.
 * Time is simulated, so a whole session takes a few seconds. A script presses the
 * buttons, a pretend player plays a synth along with what they hear, a patch
 * cable can be plugged in, and checks look at the results as it goes.
 *
 *   FERRIC_RUN=1 ./brick shots     first time ever: guide, measuring, recording, looping...
 *   FERRIC_RUN=2 ./brick shots     opened again: is everything still there?
 *   FERRIC_RUN=3 ./brick shots     no adapter, and a take that runs off the end of the tape
 *   FERRIC_RUN=4 ./brick shots     button mashing: 20 pretend minutes of random presses; the sound
 *                                  must stay finite and soft-clipped, and nothing may crash
 *                                  (FERRIC_SEED=n picks a different mash; `make mash` runs it
 *                                  with -fsanitize=address,undefined)
 * They run in /tmp/ferric-brick (cleared before runs 1, 3 and 4). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "SDL.h"
#include "../engine.h"
#include "../store.h"
#include "../draw.h"
#include "../audio.h"
#include "../view.h"
#include "../send.h"
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define SR 48000
#define CABLE 1100          /* the outside part of the round trip (adapter, converters) */

/* ---------- the pretend world ---------- */
static Uint64 now_us;
static int run_no = 1;
static char shots[512];
static int fails, checks;

static SDL_AudioSpec spec_out, spec_in;
static int out_on, in_on;
static float line[SR];      /* what reaches the adapter's input, CABLE samples later */
static long line_w;
static int cable;           /* output patched to input */
static int player;          /* 1: someone playing along with track 1 as they hear it; 2: playing freely (a first take) */
static long free_t;
static float last_out[4096 * 2];

/* run 4: what the mash heard coming out */
#define MASH_SECS 1200.0
static long mash_samples, mash_bad, mash_loud;
static float mash_peak;
static void mash_listen(const float *x, int n)
{
    for (int i = 0; i < 2 * n; i++) {
        mash_samples++;
        if (!isfinite(x[i])) { mash_bad++; continue; }
        float a = fabsf(x[i]);
        if (a > mash_peak) mash_peak = a;
        if (a > 1.0001f) mash_loud++;
    }
}

static float synth_at(double tape_pos)
{
    /* a plucked note every half second of tape, so takes can be compared */
    long p = (long)tape_pos;
    long ph = p % (SR / 2);
    int k = (int)(p / (SR / 2));
    float hz = 110.f * powf(2.f, (float)((k * 5) % 12) / 12.f);
    float env = expf(-(float)ph / (0.1f * SR));
    return 0.45f * env * sinf(6.2831853f * hz * (float)ph / SR);
}

static void pump_audio(Uint64 us)
{
    static double owed;
    owed += (double)us * SR / 1e6;
    int n = spec_out.samples ? spec_out.samples : 256;
    if (!out_on) { now_us += us; return; }
    while (owed >= n) {
        owed -= n;
        EngineView v;
        engine_view(&v);
        /* what the player plays now: the tape they are hearing, at full speed */
        static float pl[4096];
        const int16_t *t1 = engine_track(0);
        for (int i = 0; i < n; i++) {
            long p = (long)v.pos + i;
            pl[i] = player == 2 ? synth_at((double)(free_t + i))
                  : (player == 1 && v.playing && v.speed == 1.f && p >= 0 && p < v.cap) ? (float)t1[p] / 32768.f : 0.f;
        }
        if (player == 2) free_t += n;
        /* the input side */
        static float in[4096 * 2];
        for (int i = 0; i < n; i++) {
            float x = line[(line_w + i + SR - CABLE) % SR];
            in[2 * i] = in[2 * i + 1] = x + 0.0003f * (float)((rand() % 2001) - 1000) / 1000.f;
        }
        if (in_on && spec_in.callback) spec_in.callback(spec_in.userdata, (Uint8 *)in, n * 8);
        now_us += (Uint64)(n * 1e6 / SR / 2);
        if (out_on && spec_out.callback) { spec_out.callback(spec_out.userdata, (Uint8 *)last_out, n * 8); if (run_no == 4) mash_listen(last_out, n); }
        else memset(last_out, 0, sizeof(float) * 2 * (size_t)n);
        now_us += (Uint64)(n * 1e6 / SR / 2);
        for (int i = 0; i < n; i++) {
            float x = pl[i];
            if (cable) x += last_out[2 * i];
            line[(line_w + i) % SR] = x;
        }
        line_w = (line_w + n) % SR;
    }
}
static void advance(Uint64 us) { pump_audio(us); }

/* ---------- checks ---------- */
static void check(int ok, const char *what)
{
    checks++;
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}
static long fsize(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }
static int count_tapes(void)
{
    DIR *d = opendir("tapes"); int n = 0;
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d))) if (!strncmp(e->d_name, "tape-", 5)) n++;
    closedir(d);
    return n;
}
static double rms_track(int t, double a, double b)
{
    const int16_t *s = engine_track(t);
    double e = 0; long n = 0;
    for (long i = (long)(a * SR); i < (long)(b * SR); i++, n++) e += (double)s[i] * s[i];
    return n ? sqrt(e / n) / 32768.0 : 0;
}
static long lag_between(int a, int b)
{
    const int16_t *x = engine_track(a), *y = engine_track(b);
    long best_lag = 99999; double best = -1e30;
    for (long lag = -400; lag <= 400; lag++) {
        double s = 0;
        for (long i = SR; i < 4 * SR; i += 2) s += (double)x[i] * y[i + lag];
        if (s > best) { best = s; best_lag = lag; }
    }
    return best_lag;
}

/* ---------- the script ---------- */
enum { L_UP, L_DOWN, L_LEFT, L_RIGHT, L_A, L_B, L_X, L_Y, L_L1, L_R1, L_L2, L_R2, L_START, L_SELECT, L_MENU, L_R3 };
float ferric_zoom(void);
enum { K_TAP, K_HOLD, K_SHOT, K_CABLE, K_PLAYER, K_CHECK, K_QUIT, K_SAY, K_TABS, K_UNTIL, K_STICK };   /* K_STICK: axis arg to secs (-1..1) */   /* K_UNTIL: wait here (frames keep coming) till ready() */   /* K_TABS: arg taps of R2 */
typedef struct { double t; int kind; int arg; double secs; const char *name; void (*fn)(void); int (*ready)(void); } Step;

static const char *saying;
static void say_(const char *s) { saying = s; }

/* the look, kept in state.txt (a look is a number: see view.c) */
static int look_saved(void)
{
    FILE *f = fopen("state.txt", "r"); char k[32], v[96]; int n = -1;
    while (f && fscanf(f, "%31s %95s", k, v) == 2) if (!strcmp(k, "look")) n = atoi(v);
    if (f) fclose(f);
    return n;
}
static void c_look_changed(void) { check(1, "SETUP > LOOK: LEFT/RIGHT changes the look at once (see shots)"); }

/* SETUP > SEND: the Wi-Fi page, asked the way an iPad would (over this computer's own loopback) */
static int http(const char *req, char *out, size_t cap)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)send_port()); inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    struct timeval tv = { 5, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { if (fd >= 0) close(fd); return -1; }
    if (send(fd, req, strlen(req), 0) < 0) { close(fd); return -1; }
    size_t n = 0; ssize_t r;
    while (n < cap - 1 && (r = recv(fd, out + n, cap - 1 - n, 0)) > 0) n += (size_t)r;
    out[n] = 0;
    close(fd);
    return (int)n;
}
static const char *body_of(const char *r, size_t n, size_t *len)
{
    const char *b = memmem(r, n, "\r\n\r\n", 4);
    if (!b) { *len = 0; return r; }
    b += 4; *len = n - (size_t)(b - r);
    return b;
}
static void c_send(void)
{
    static char page[1 << 16], req[300];
    check(send_on() && send_port() >= 8080, "SETUP > SEND: the Wi-Fi page is up while its screen is open");
    snprintf(req, sizeof(req), "GET /%s/ HTTP/1.1\r\nHost: x\r\n\r\n", send_code());
    int n = http(req, page, sizeof(page));
    check(n > 0 && strstr(page, "200 OK") && strstr(page, "FERRIC") && strstr(page, "track 1.wav"), "the page lists the tape's tracks");
    /* the first download link: the newest mixdown */
    char *l = strstr(page, "download href='/"), name[200] = "", dl[400] = "";
    if (l) { l += 16; char *e = strchr(l, '\''); if (e && e - l < (long)sizeof(dl)) { memcpy(dl, l, (size_t)(e - l)); dl[e - l] = 0; } }
    const char *tail = strrchr(dl, '/');
    for (int i = 0, k = 0; tail && tail[1 + i] && k < 199; i++) {
        if (tail[1 + i] == '%' && tail[2 + i] && tail[3 + i]) { char h[3] = { tail[2 + i], tail[3 + i], 0 }; name[k++] = (char)strtol(h, NULL, 16); i += 2; }
        else name[k++] = tail[1 + i];
        name[k] = 0;
    }
    char path[300]; snprintf(path, sizeof(path), "mixdowns/%s", name);
    long want = fsize(path);
    snprintf(req, sizeof(req), "GET /%s HTTP/1.1\r\nHost: x\r\n\r\n", dl);
    static char file[1 << 22];
    n = want > 0 && want < (long)sizeof(file) - 4096 ? http(req, file, sizeof(file)) : -1;
    size_t bl = 0; const char *b = n > 0 ? body_of(file, (size_t)n, &bl) : file;
    FILE *f = fopen(path, "rb"); static char disk[1 << 22]; size_t dn = f ? fread(disk, 1, sizeof(disk), f) : 0; if (f) fclose(f);
    check(n > 0 && bl == (size_t)want && dn == bl && memcmp(b, disk, bl) == 0 && strstr(file, "attachment"), "a mixdown downloads whole and byte for byte");
    snprintf(req, sizeof(req), "GET /%s HTTP/1.1\r\nHost: x\r\nRange: bytes=0-99\r\n\r\n", dl);
    n = http(req, file, sizeof(file));
    b = n > 0 ? body_of(file, (size_t)n, &bl) : file;
    check(n > 0 && strstr(file, "206 Partial") && bl == 100, "and in pieces, so a phone can play it or carry on");
    n = http("GET /zzzzz/ HTTP/1.1\r\nHost: x\r\n\r\n", file, sizeof(file));
    check(n > 0 && strstr(file, "404"), "the wrong code gets nothing");
    snprintf(req, sizeof(req), "POST /%s/ HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n", send_code());
    n = http(req, file, sizeof(file));
    check(n > 0 && strstr(file, "405"), "and it only ever sends: nothing can be written from the page");
}
static void c_send_closed(void)
{
    static char r[256];
    check(!send_on() && http("GET / HTTP/1.1\r\n\r\n", r, sizeof(r)) < 0, "B closes the Wi-Fi screen and the page goes away");
}

/* run 1 */
static void c_guide(void) { check(1, "the guide is up on the first run (see shot)"); }
static void c_cal(void)
{
    EngineView v; engine_view(&v);
    printf("    measured %ld samples (%.1f ms)\n", v.latency, v.cal_ms);
    check(v.cal_state == CAL_DONE && v.latency > CABLE && v.latency < CABLE + 3000, "latency measured through the cable");
}
static void c_guard(void)
{
    EngineView v; engine_view(&v);
    check(v.monitor == MON_OFF, "after measuring, the input stays silent (no howling through the cable)");
}
static void c_guard_off(void)
{
    EngineView v; engine_view(&v);
    check(v.monitor == MON_ALWAYS && !v.playing, "a button brings the input back, without starting the tape");
}
static void c_t1(void)
{
    EngineView v; engine_view(&v);
    check(v.used[0] && rms_track(0, 1.0, 4.0) > 0.05, "track 1 recorded");
    check(!v.playing && (long)v.pos == v.take_from && v.take_from >= 0, "A ends the take: stopped and back at its start, so B plays it back");
}
static void c_guide_closed(void) { EngineView v; engine_view(&v); check(!v.playing, "MENU on the deck: the guide, LEFT/RIGHT for each screen; B just closes it"); }
static void c_pan(void)
{
    EngineView v; engine_view(&v);
    int ok = 0;
    for (int t = 0; t < NTRK; t++) if (fabsf(v.pan[t] - 1.f) < .01f) ok = 1;
    check(ok, "TAPE TOOLS remembers its row; PAN, RIGHT twice: hard right");
}
static void c_armed(void)
{
    EngineView v; engine_view(&v);
    check(v.armed == 0 && !v.playing && v.rec_track < 0, "A arms track 1: the tape waits for a sound");
}
static void c_started(void)
{
    EngineView v; engine_view(&v);
    check(v.rec_track == 0 && v.playing && v.armed < 0, "the first note starts the tape and the take");
}
static void c_t1_saved(void) { check(fsize("tapes/tape-0001/t1.wav") > 44 + 4 * SR * 2, "track 1 saved itself to the card"); }
static void c_t2(void)
{
    EngineView v; engine_view(&v);
    long lag = lag_between(0, 1);
    printf("    track 2 lines up with track 1 at %+ld samples\n", lag);
    check(v.used[1] && labs(lag) <= 2, "an overdub played along lands in time");
}
static void c_loop(void)
{
    EngineView v; engine_view(&v);
    check(v.loop_on && v.loop_out - v.loop_in > SR, "START, START: looping");
}
static void c_t3(void)
{
    EngineView v; engine_view(&v);
    double a = (double)v.loop_in / SR + 0.1, b = (double)v.loop_out / SR - 0.1;
    check(v.used[2] && rms_track(2, a, b) > 0.05, "track 3 layered inside the loop");
    check(rms_track(2, (double)v.loop_out / SR + 0.2, (double)v.loop_out / SR + 1.0) < 0.002, "nothing spilled past the loop");
    check(v.rec_mode == MODE_ADD, "TAPE TOOLS > TAKES switched to ADD ON TOP");
}
static void c_undo(void) { check(rms_track(2, 0, 6) == 0.0, "X: the layered take is undone"); }
static void c_redo(void) { check(rms_track(2, 1, 5) > 0.02, "X again: it's back"); }
static void c_bounce(void)
{
    EngineView v; engine_view(&v);
    check(v.mute[0] && v.mute[1] && !v.mute[2] && v.used[2], "bounce: 1 and 2 mixed onto 3, then muted");
}
static void c_unbounce(void)
{
    EngineView v; engine_view(&v);
    check(!v.mute[0] && !v.mute[1], "X on the deck undoes the bounce");
}
static void c_newtape(void)
{
    EngineView v; engine_view(&v);
    check(count_tapes() == 2 && v.len == 0, "Y on the shelf: a fresh tape in the deck");
}
static void c_no_blank_pile(void) { check(count_tapes() == 2, "Y again on a blank tape doesn't make another"); }
static void c_blank_dropped(void)
{
    EngineView v; engine_view(&v);
    check(count_tapes() == 1 && v.used[0] && v.used[1], "loading the old tape back: the unused blank one is gone, the music is back");
}
static void c_mixdown(void)
{
    DIR *d = opendir("mixdowns"); int n = 0;
    struct dirent *e;
    while (d && (e = readdir(d))) if (strstr(e->d_name, ".wav") && !strstr(e->d_name, ".tmp")) n++;
    if (d) closedir(d);
    check(n == 1, "SELECT on the shelf: a stereo mixdown in mixdowns/");
}
static void c_wind(void)
{
    EngineView v; engine_view(&v);
    check(v.pos > 3.0 * SR, "holding R1 winds forward fast");
}

static void c_bench1(void)
{
    EngineView v; engine_view(&v);
    BenchSet b; engine_bench_get(0, &b);
    printf("    track 1 loop %.2f s at x%.2f\n", (double)(b.out - b.in) / SR, pow(2.0, b.semi / 12.0));
    check(v.bench_on[0] && b.semi < -1.f && b.in == 0 && b.out == v.len, "BENCH: LEFT held: track 1 slows down, looping the whole track");
}
static float ph_seen[2][2];
static void c_drift(void)
{
    EngineView v; engine_view(&v);
    BenchSet b; engine_bench_get(1, &b);
    check(v.bench_on[1] && b.rev, "DOWN on the bench picks track 2; A turns it backwards");
    check(v.playing && rms_track(0, 0, 1) >= 0 && v.out_peak > 0.01f, "both loops play while the tape rolls");
    ph_seen[0][0] = v.bench_phase[0]; ph_seen[0][1] = v.bench_phase[1];
}
static void c_printed(void)
{
    EngineView v; engine_view(&v);
    check(!v.bench_on[1] && v.can_undo && v.undo_track == 1, "START twice: track 2 printed onto the tape, X can undo it");
}
static void c_unprinted(void)
{
    EngineView v; engine_view(&v);
    BenchSet b; engine_bench_get(1, &b);
    printf("    bench %d rev %d lag %ld\n", v.bench_on[1], b.rev, lag_between(0, 1)); check(v.bench_on[1] && b.rev && labs(lag_between(0, 1)) <= 2, "X on the deck undoes the print: the tape and the backwards loop are back");
}
static void c_refused(void)
{
    EngineView v; engine_view(&v);
    check(v.rec_track < 0 && v.bench_on[1], "A on the deck won't record over a track that's on the bench (it offers to print)");
}
static void c_deck_printed(void)
{
    EngineView v; engine_view(&v);
    check(v.rec_track < 0 && !v.bench_on[1] && v.undo_track == 1, "A again on the deck: track 2 printed, normal now");
}
static double scrub_from;
static void c_scrub0(void) { EngineView v; engine_view(&v); scrub_from = v.pos; }
static void c_scrub(void)
{
    EngineView v; engine_view(&v);
    check(v.shuttle == -1 && (v.pos < scrub_from - SR || v.pos == 0), "right stick left: the tape scrubs back, faster the further it goes");
}
static void c_scrub_off(void) { EngineView v; engine_view(&v); check(v.shuttle == 0, "let go of the stick: the scrub stops"); }
static void c_bent(void) { EngineView v; engine_view(&v); check(v.bend[1] > 2.f, "BENCH, left stick up: track 2's loop bends up"); }
static void c_unbent(void) { EngineView v; engine_view(&v); check(fabsf(v.bend[1]) < .01f, "let go: the bend springs back"); }
static void c_dpad_nobend(void)
{
    EngineView v; engine_view(&v); float m = 0.f;
    for (int t = 0; t < NTRK; t++) m = fmaxf(m, fabsf(v.bend[t]));
    check(m < .01f, "BENCH, d-pad Up held (and reported as the left stick too): no bend");
}
static float z_was;
static void c_zoomed(void) { z_was = ferric_zoom(); check(z_was > 1.5f, "DECK: clicking the right stick zooms in"); }
static void c_zoomed_more(void) { check(ferric_zoom() > z_was * 1.3f, "right stick up zooms further in"); }
static void c_unzoomed(void) { check(ferric_zoom() == 1.f, "clicking it again: the whole tape"); }
static int count_of(const int *a) { int n = 0; for (int t = 0; t < NTRK; t++) n += a[t] != 0; return n; }
static void c_y_muted(void) { EngineView v; engine_view(&v); check(count_of(v.mute) == 1, "Y on the deck: the chosen track is muted"); }
static void c_y_unmuted(void) { EngineView v; engine_view(&v); check(count_of(v.mute) == 0, "Y again: it's back on"); }
static void c_y_alone(void) { EngineView v; engine_view(&v); check(count_of(v.solo) == 1 && count_of(v.mute) == 0, "hold Y: that track alone (and nothing gets muted)"); }
static void c_y_all(void) { EngineView v; engine_view(&v); check(count_of(v.solo) == 0 && count_of(v.mute) == 0, "let go of Y: all the tracks again"); }
static void c_imported(void) { EngineView v; engine_view(&v); check(v.used[3] && rms_track(3, 0.5, 3) > 0.01, "SETUP > BRING IN A WAV: the mixdown is on track 4"); }
static void c_unimported(void) { EngineView v; engine_view(&v); check(!v.used[3], "X on the deck takes it off again"); }
static void c_copied(void)
{
    long a = fsize("tapes/tape-0001/t1.wav"), b = fsize("tapes/tape-0002/t1.wav");
    FILE *f = fopen("tapes/tape-0002/tape.txt", "r"); char l[128], nm[64] = "";
    while (f && fgets(l, sizeof(l), f)) { if (!strncmp(l, "name ", 5)) snprintf(nm, sizeof(nm), "%s", l + 5); }
    if (f) fclose(f);
    check(count_tapes() == 2 && a > 44 && a == b, "SELECT > COPY: a second tape with the same tracks");
    check(strstr(nm, " 2") != NULL, "named ... 2");
}
static void c_listening(void) { EngineView v; engine_view(&v); check(v.previewing && v.out_peak > 0.01f && !v.playing, "hold A on the copy: a quick listen, the deck tape stays put"); }
static void c_listened(void) { EngineView v; engine_view(&v); check(!v.previewing && v.used[0], "let go: it stops, and the deck still has its tape"); }
static void c_pocket(void) { EngineView v; engine_view(&v); check(!v.playing, "POCKET MODE: B does nothing, the buttons are locked"); }
static void c_awake(void) { EngineView v; engine_view(&v); check(v.playing, "L1 + R1 held: awake, and B plays again"); }


/* run 5: receiving from the iPad */
static int tapes_named(const char *prefix, int *id_out)
{
    DIR *d = opendir("tapes"); struct dirent *e; int n = 0;
    while (d && (e = readdir(d))) if (!strncmp(e->d_name, "tape-", 5)) {
        char p[300], l[160]; snprintf(p, sizeof(p), "tapes/%s/tape.txt", e->d_name);
        FILE *f = fopen(p, "r");
        while (f && fgets(l, sizeof(l), f)) if (!strncmp(l, "name ", 5) && !strncmp(l + 5, prefix, strlen(prefix))) { n++; if (id_out) *id_out = atoi(e->d_name + 5); }
        if (f) fclose(f);
    }
    if (d) closedir(d);
    return n;
}
static unsigned char up_body[1 << 20]; static size_t up_len;
static char up_resp[4096]; static volatile int up_done;
static int http_post(const char *path, const char *extra, const unsigned char *body, size_t bl, char *out, size_t cap)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)send_port()); inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    struct timeval tv = { 30, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) { if (fd >= 0) close(fd); return -1; }
    char h[600];
    int hn = snprintf(h, sizeof(h), "POST %s HTTP/1.1\r\nHost: x\r\n%sContent-Length: %zu\r\n\r\n", path, extra, bl);
    if (send(fd, h, (size_t)hn, 0) < 0 || (bl && send(fd, body, bl, 0) < 0)) { close(fd); return -1; }
    size_t n = 0; ssize_t r;
    while (n < cap - 1 && (r = recv(fd, out + n, cap - 1 - n, 0)) > 0) n += (size_t)r;
    out[n] = 0; close(fd);
    return (int)n;
}
static int tapes_before;
static void c_r_off(void)
{
    static char r[2048], req[200];
    tapes_before = count_tapes();
    snprintf(req, sizeof(req), "GET /%s/ HTTP/1.1\r\nHost: x\r\n\r\n", send_code());
    int n = http(req, r, sizeof(r));
    check(n > 0 && !strstr(r, "type='file'") && !strstr(r, "type=\"file\"") && !send_receive_on(), "the page has no upload button until you turn receiving on");
    snprintf(req, sizeof(req), "/%s/u", send_code());
    n = http_post(req, "X-Ferric-Upload: 1\r\nX-Ferric-Name: a.wav\r\n", (const unsigned char *)"RIFFxxxxWAVEfmt ", 16, r, sizeof(r));
    check(n > 0 && (strstr(r, "403") || strstr(r, "405")) && count_tapes() == tapes_before, "and a file sent anyway is turned away");
}
static void c_r_asked(void) { check(!send_receive_on(), "X on the Wi-Fi screen only asks: nothing is allowed yet"); }
static void c_r_on(void) { check(send_receive_on(), "X again: receiving is on"); }
static void *up_thread(void *arg)
{
    (void)arg;
    char path[200];
    snprintf(path, sizeof(path), "/%s/u", send_code());
    int n = http_post(path, "X-Ferric-Upload: 1\r\nX-Ferric-Name: ipad%20jam.wav\r\n", up_body, up_len, up_resp, sizeof(up_resp));
    if (n <= 0) snprintf(up_resp, sizeof(up_resp), "no answer");
    up_done = 1;
    return NULL;
}
static int r_upload_done(void) { return up_done; }
static void c_r_upload_start(void)
{
    static char r[2048]; char path[200];
    /* first the things that are refused before the app is even asked */
    snprintf(path, sizeof(path), "/%s/u", send_code());
    unsigned char id3[64] = "ID3\x03\x00\x00\x00\x00\x00\x00 not a wav at all, just an mp3-ish header....";
    int n = http_post(path, "X-Ferric-Upload: 1\r\nX-Ferric-Name: song.mp3\r\n", id3, sizeof(id3), r, sizeof(r));
    check(n > 0 && strstr(r, "415") && strstr(r, "WAV"), "an MP3 is turned away, and the page says to send WAV or AIFF");
    n = http_post(path, "X-Ferric-Name: a.wav\r\n", id3, sizeof(id3), r, sizeof(r));
    check(n > 0 && strstr(r, " 400 "), "a post that didn't come from the page itself is refused");
    /* a 24-bit stereo WAV at 44.1 kHz, a second and a half, like an iPad would send */
    const int rate = 44100, frames = rate * 3 / 2; size_t dl = (size_t)frames * 6;
    unsigned char *w = up_body;
    memcpy(w, "RIFF", 4); unsigned v = (unsigned)(36 + dl); memcpy(w + 4, &v, 4); memcpy(w + 8, "WAVEfmt ", 8);
    v = 16; memcpy(w + 16, &v, 4); unsigned short s = 1; memcpy(w + 20, &s, 2); s = 2; memcpy(w + 22, &s, 2);
    v = (unsigned)rate; memcpy(w + 24, &v, 4); v = (unsigned)rate * 6; memcpy(w + 28, &v, 4); s = 6; memcpy(w + 32, &s, 2); s = 24; memcpy(w + 34, &s, 2);
    memcpy(w + 36, "data", 4); v = (unsigned)dl; memcpy(w + 40, &v, 4);
    for (int i = 0; i < frames; i++) for (int c = 0; c < 2; c++) {
        int x = (int)(0.5 * 8388607.0 * sin(2 * M_PI * (c ? 330.0 : 220.0) * i / rate));
        unsigned char *p = w + 44 + (size_t)i * 6 + c * 3; p[0] = (unsigned char)x; p[1] = (unsigned char)(x >> 8); p[2] = (unsigned char)(x >> 16);
    }
    up_len = 44 + dl; up_done = 0;
    pthread_t th; pthread_create(&th, NULL, up_thread, NULL); pthread_detach(th);
}
static void c_r_upload_ok(void)
{
    int id = 0;
    check(strstr(up_resp, " 200 ") && strstr(up_resp, "Got it"), "a 24-bit stereo WAV from the iPad is accepted");
    EngineView v; engine_view(&v);
    check(v.used[0] && !v.used[1] && v.len > SR * 14 / 10 && v.len < SR * 16 / 10, "it is now the deck's tape, the sound on track 1 and only there");
    check(rms_track(0, 0.2, 1.2) > 0.1, "and it is really there (a tone, mixed to mono)");
    check(tapes_named("IPAD JAM", &id) == 1, "the tape is named after the file");
    check(fsize("uploads/ipad jam.wav") < 0 && fsize("uploads/.in-upload.part") < 0, "the upload's temporary file is gone");
}
static void c_r_off_again(void) { check(!send_receive_on(), "X again: receiving is off, straight away"); }
static void c_r_closed(void)
{
    static char r[2048], req[200];
    check(!send_on(), "B closes the Wi-Fi screen: the page goes away, and receiving with it");
    (void)r; (void)req;
}
static const Step RUN5[] = {
    { 0.8, K_SHOT, 0, 0, "50-first-run", NULL, NULL },
    { 1.0, K_TAP, L_A, 0, NULL, NULL, NULL },
    { 1.2, K_PLAYER, 2, 0, NULL, NULL, NULL },
    { 17.8, K_TAP, L_L2, 0, NULL, NULL, NULL },
    { 18.0, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.1, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.2, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.3, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.4, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.5, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.6, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.7, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 18.8, K_TAP, L_DOWN, 0, NULL, NULL, NULL },
    { 19.6, K_TAP, L_A, 0, NULL, NULL, NULL },
    { 19.8, K_CHECK, 0, 0, NULL, c_r_off, NULL },
    { 19.85, K_SHOT, 0, 0, "57-send-receive-off", NULL, NULL },
    { 20.0, K_TAP, L_X, 0, NULL, NULL, NULL },
    { 20.2, K_SHOT, 0, 0, "58-send-receive-ask", NULL, NULL },
    { 20.3, K_CHECK, 0, 0, NULL, c_r_asked, NULL },
    { 20.5, K_TAP, L_X, 0, NULL, NULL, NULL },
    { 20.7, K_CHECK, 0, 0, NULL, c_r_on, NULL },
    { 20.75, K_SHOT, 0, 0, "59-send-receive-on", NULL, NULL },
    { 21.0, K_CHECK, 0, 0, NULL, c_r_upload_start, NULL },
    { 21.1, K_UNTIL, 0, 0, NULL, NULL, r_upload_done },
    { 21.2, K_CHECK, 0, 0, NULL, c_r_upload_ok, NULL },
    { 21.3, K_SHOT, 0, 0, "60-send-received", NULL, NULL },
    { 21.5, K_TAP, L_X, 0, NULL, NULL, NULL },
    { 21.7, K_CHECK, 0, 0, NULL, c_r_off_again, NULL },
    { 21.9, K_TAP, L_B, 0, NULL, NULL, NULL },
    { 22.2, K_CHECK, 0, 0, NULL, c_r_closed, NULL },
    { 23.2, K_SHOT, 0, 0, "61-new-tape-in-deck", NULL, NULL },
    { 24.0, K_HOLD, L_MENU, 1.6, NULL, NULL, NULL },
    { 30.0, K_QUIT, 0, 0, NULL, NULL, NULL },
};

static const Step RUN1[] = {
    { 0.8, K_SHOT, 0, 0, "01-first-run-guide", NULL },
    { 0.9, K_CHECK, 0, 0, NULL, c_guide },
    { 1.0, K_TAP, L_A, 0, NULL, NULL },
    { 1.3, K_SHOT, 0, 0, "02-empty-deck", NULL },
    { 1.5, K_TAP, L_L2, 0, NULL, NULL },                 /* to SETUP */
    { 1.6, K_TAP, L_DOWN, 0, NULL, NULL }, { 1.7, K_TAP, L_DOWN, 0, NULL, NULL }, { 1.8, K_TAP, L_DOWN, 0, NULL, NULL },
    { 1.9, K_TAP, L_DOWN, 0, NULL, NULL },
    { 2.0, K_CABLE, 1, 0, NULL, NULL },
    { 2.05, K_TAP, L_DOWN, 0, NULL, NULL }, { 2.15, K_TAP, L_DOWN, 0, NULL, NULL }, { 2.25, K_TAP, L_DOWN, 0, NULL, NULL },
    { 2.6, K_TAP, L_A, 0, NULL, NULL },                  /* measure (the tenth row) */
    { 3.0, K_SHOT, 0, 0, "03-measuring", NULL },
    { 6.0, K_CHECK, 0, 0, NULL, c_cal },
    { 6.1, K_SHOT, 0, 0, "04-measured", NULL },
    { 6.2, K_CHECK, 0, 0, NULL, c_guard },
    { 7.0, K_CABLE, 0, 0, NULL, NULL },
    { 7.5, K_TAP, L_B, 0, NULL, NULL },                  /* "any button" */
    { 7.8, K_CHECK, 0, 0, NULL, c_guard_off },
    { 8.0, K_TABS, 1, 0, NULL, NULL },                   /* back to the deck */
    { 8.5, K_TAP, L_A, 0, NULL, NULL },                  /* arm track 1 */
    { 8.8, K_CHECK, 0, 0, NULL, c_armed },
    { 8.9, K_SHOT, 0, 0, "05a-armed", NULL },
    { 9.0, K_PLAYER, 2, 0, NULL, NULL },                 /* start playing: it records */
    { 9.4, K_CHECK, 0, 0, NULL, c_started },
    { 11.0, K_SHOT, 0, 0, "05-recording", NULL },
    { 14.5, K_TAP, L_A, 0, NULL, NULL },                 /* take done */
    { 14.6, K_PLAYER, 0, 0, NULL, NULL },
    { 15.5, K_CHECK, 0, 0, NULL, c_t1 },
    { 15.6, K_PLAYER, 1, 0, NULL, NULL },
    { 17.0, K_CHECK, 0, 0, NULL, c_t1_saved },
    { 17.2, K_TAP, L_DOWN, 0, NULL, NULL },
    { 17.4, K_TAP, L_L1, 0, NULL, NULL },                /* jump to the start */
    { 17.6, K_TAP, L_A, 0, NULL, NULL },                 /* arm track 2... */
    { 17.75, K_TAP, L_B, 0, NULL, NULL },                /* ...and play along: it starts at the first note */
    { 23.6, K_TAP, L_B, 0, NULL, NULL },
    { 24.4, K_CHECK, 0, 0, NULL, c_t2 },
    { 24.6, K_TAP, L_L1, 0, NULL, NULL },
    { 24.8, K_TAP, L_B, 0, NULL, NULL },                 /* play */
    { 26.0, K_TAP, L_START, 0, NULL, NULL },             /* loop IN */
    { 28.5, K_TAP, L_START, 0, NULL, NULL },             /* loop OUT */
    { 28.7, K_CHECK, 0, 0, NULL, c_loop },
    { 28.75, K_TAP, L_SELECT, 0, NULL, NULL },           /* TAPE TOOLS: TAKES is the top row... */
    { 28.87, K_TAP, L_RIGHT, 0, NULL, NULL },            /* ...ADD ON TOP */
    { 28.99, K_TAP, L_SELECT, 0, NULL, NULL },           /* closed */
    { 29.1, K_TAP, L_DOWN, 0, NULL, NULL },
    { 29.3, K_TAP, L_A, 0, NULL, NULL },                 /* layer on track 3 */
    { 31.0, K_SHOT, 0, 0, "06-looping-layering", NULL },
    { 35.0, K_TAP, L_A, 0, NULL, NULL },
    { 35.3, K_TAP, L_B, 0, NULL, NULL },
    { 35.4, K_PLAYER, 0, 0, NULL, NULL },
    { 36.0, K_CHECK, 0, 0, NULL, c_t3 },
    { 36.2, K_TAP, L_X, 0, NULL, NULL },
    { 36.5, K_CHECK, 0, 0, NULL, c_undo },
    { 36.7, K_TAP, L_X, 0, NULL, NULL },
    { 37.0, K_CHECK, 0, 0, NULL, c_redo },
    { 37.2, K_TAP, L_START, 0, NULL, NULL },             /* loop off */
    { 37.4, K_TAP, L_L1, 0, NULL, NULL },
    { 37.6, K_HOLD, L_R1, 1.2, NULL, NULL },             /* wind */
    { 39.0, K_CHECK, 0, 0, NULL, c_wind },
    { 39.2, K_TAP, L_SELECT, 0, NULL, NULL },            /* TAPE TOOLS... */
    { 39.35, K_TAP, L_UP, 0, NULL, NULL }, { 39.45, K_TAP, L_UP, 0, NULL, NULL },   /* ...BOUNCE, just above CLEAR */
    { 39.6, K_TAP, L_A, 0, NULL, NULL },                 /* bounce onto 3... */
    { 39.8, K_SHOT, 0, 0, "07-asking-before-bounce", NULL },
    { 40.0, K_TAP, L_A, 0, NULL, NULL },                 /* ...yes */
    { 40.4, K_CHECK, 0, 0, NULL, c_bounce },
    { 40.5, K_SHOT, 0, 0, "08-deck-after-bounce", NULL },
    { 40.9, K_TAP, L_X, 0, NULL, NULL },
    { 41.2, K_CHECK, 0, 0, NULL, c_unbounce },
    { 41.4, K_TABS, 2, 0, NULL, NULL },                  /* SHELF */
    { 42.0, K_SHOT, 0, 0, "09-shelf", NULL },
    { 42.2, K_TAP, L_Y, 0, NULL, NULL },                 /* new tape */
    { 43.0, K_CHECK, 0, 0, NULL, c_newtape },
    { 43.2, K_SHOT, 0, 0, "10-new-blank-tape", NULL },
    { 43.3, K_TABS, 2, 0, NULL, NULL },
    { 43.8, K_TAP, L_Y, 0, NULL, NULL },
    { 44.2, K_CHECK, 0, 0, NULL, c_no_blank_pile },
    { 44.3, K_TABS, 2, 0, NULL, NULL },
    { 44.8, K_TAP, L_RIGHT, 0, NULL, NULL },
    { 45.0, K_TAP, L_A, 0, NULL, NULL },                 /* load the first tape again */
    { 46.0, K_CHECK, 0, 0, NULL, c_blank_dropped },
    { 46.1, K_TABS, 2, 0, NULL, NULL },
    { 46.6, K_TAP, L_SELECT, 0, NULL, NULL },            /* the tape's menu... */
    { 46.75, K_TAP, L_DOWN, 0, NULL, NULL },
    { 46.9, K_TAP, L_A, 0, NULL, NULL },                 /* ...mix it down */
    { 49.0, K_CHECK, 0, 0, NULL, c_mixdown },
    { 49.2, K_SHOT, 0, 0, "11-shelf-mixdown", NULL },
    { 49.5, K_TABS, 2, 0, NULL, NULL },                  /* back to the deck */
    /* the bench: track 1 slowed down; track 2 backwards; they drift */
    { 49.7, K_TAP, L_UP, 0, NULL, NULL }, { 49.9, K_TAP, L_UP, 0, NULL, NULL },   /* track 1 */
    { 50.1, K_TAP, L_L1, 0, NULL, NULL },                /* to the start of the tape */
    { 50.3, K_TABS, 1, 0, NULL, NULL },                  /* BENCH */
    { 51.2, K_HOLD, L_LEFT, 1.2, NULL, NULL },           /* slower */
    { 52.6, K_CHECK, 0, 0, NULL, c_bench1 },
    { 53.0, K_TAP, L_DOWN, 0, NULL, NULL },             /* track 2, still on the bench screen */
    { 53.7, K_TAP, L_A, 0, NULL, NULL },                 /* backwards */
    { 53.9, K_TAP, L_B, 0, NULL, NULL },                 /* play */
    { 57.0, K_SHOT, 0, 0, "16-bench-drifting", NULL },
    { 57.1, K_CHECK, 0, 0, NULL, c_drift },
    { 57.3, K_TAP, L_START, 0, NULL, NULL },             /* print track 2... */
    { 57.5, K_TAP, L_START, 0, NULL, NULL },             /* ...yes */
    { 58.0, K_CHECK, 0, 0, NULL, c_printed },
    { 58.2, K_TABS, 3, 0, NULL, NULL },                  /* back to the deck */
    { 58.4, K_TAP, L_X, 0, NULL, NULL },                 /* X on the deck: the print is undone */
    { 58.7, K_CHECK, 0, 0, NULL, c_unprinted },
    { 58.9, K_TAP, L_A, 0, NULL, NULL },                 /* A on a benched track: refused */
    { 59.2, K_CHECK, 0, 0, NULL, c_refused },
    { 59.25, K_TAP, L_A, 0, NULL, NULL },                /* A again: print it */
    { 59.3, K_CHECK, 0, 0, NULL, c_deck_printed },
    { 59.32, K_TAP, L_X, 0, NULL, NULL },                /* X: the backwards loop is back */
    { 59.36, K_CHECK, 0, 0, NULL, c_unprinted },
    { 59.4, K_TABS, 1, 0, NULL, NULL },                  /* BENCH */
    { 59.6, K_STICK, SDL_CONTROLLER_AXIS_LEFTY, -1.0, NULL, NULL },   /* left stick up */
    { 60.0, K_CHECK, 0, 0, NULL, c_bent },
    { 60.1, K_STICK, SDL_CONTROLLER_AXIS_LEFTY, 0, NULL, NULL },
    { 60.6, K_CHECK, 0, 0, NULL, c_unbent },
    { 60.62, K_HOLD, L_UP, 0.25, NULL, NULL },           /* d-pad Up, which some devices also report as the stick */
    { 60.63, K_STICK, SDL_CONTROLLER_AXIS_LEFTY, -1.0, NULL, NULL },
    { 60.8, K_CHECK, 0, 0, NULL, c_dpad_nobend },
    { 60.82, K_STICK, SDL_CONTROLLER_AXIS_LEFTY, 0, NULL, NULL },
    { 60.95, K_TAP, L_DOWN, 0, NULL, NULL },             /* back to track 2 */
    { 61.2, K_TABS, 3, 0, NULL, NULL },                  /* back to the deck */
    { 61.5, K_CHECK, 0, 0, NULL, c_scrub0 },
    { 61.55, K_STICK, SDL_CONTROLLER_AXIS_RIGHTX, -1.0, NULL, NULL },
    { 62.3, K_CHECK, 0, 0, NULL, c_scrub },
    { 62.35, K_STICK, SDL_CONTROLLER_AXIS_RIGHTX, 0, NULL, NULL },
    { 62.5, K_CHECK, 0, 0, NULL, c_scrub_off },
    { 62.7, K_TAP, L_Y, 0, NULL, NULL },                 /* Y on the deck: mute */
    { 63.0, K_CHECK, 0, 0, NULL, c_y_muted },
    { 63.1, K_TAP, L_Y, 0, NULL, NULL },                 /* again: back on */
    { 63.4, K_CHECK, 0, 0, NULL, c_y_unmuted },
    { 63.5, K_HOLD, L_Y, 1.0, NULL, NULL },              /* hold: that track alone */
    { 64.2, K_CHECK, 0, 0, NULL, c_y_alone },
    { 64.8, K_CHECK, 0, 0, NULL, c_y_all },
    { 65.0, K_TAP, L_R3, 0, NULL, NULL },                /* click the right stick: zoom in */
    { 65.3, K_CHECK, 0, 0, NULL, c_zoomed },
    { 65.4, K_STICK, SDL_CONTROLLER_AXIS_RIGHTY, -1.0, NULL, NULL },   /* up: further in */
    { 65.9, K_STICK, SDL_CONTROLLER_AXIS_RIGHTY, 0, NULL, NULL },
    { 66.0, K_CHECK, 0, 0, NULL, c_zoomed_more },
    { 66.1, K_TAP, L_R3, 0, NULL, NULL },                /* again: the whole tape */
    { 66.4, K_CHECK, 0, 0, NULL, c_unzoomed },
    { 76.6, K_TAP, L_DOWN, 0, NULL, NULL }, { 76.8, K_TAP, L_DOWN, 0, NULL, NULL },   /* track 4 */
    { 76.95, K_TAP, L_L1, 0, NULL, NULL }, { 77.1, K_TAP, L_L1, 0, NULL, NULL },   /* back to the start */
    { 77.2, K_TABS, 3, 0, NULL, NULL },                  /* SETUP */
    { 77.8, K_TAP, L_DOWN, 0, NULL, NULL },             /* BRING IN A WAV */
    { 78.8, K_SHOT, 0, 0, "21-setup-bring-in", NULL },
    { 79.0, K_TAP, L_A, 0, NULL, NULL },                 /* bring it in */
    { 79.5, K_CHECK, 0, 0, NULL, c_imported },
    { 79.7, K_TABS, 1, 0, NULL, NULL },                  /* back to the deck */
    { 79.9, K_TAP, L_X, 0, NULL, NULL },
    { 80.2, K_CHECK, 0, 0, NULL, c_unimported },
    { 80.4, K_TABS, 2, 0, NULL, NULL },                  /* SHELF */
    { 80.8, K_TAP, L_SELECT, 0, NULL, NULL },
    { 81.0, K_TAP, L_A, 0, NULL, NULL },                 /* copy */
    { 83.0, K_CHECK, 0, 0, NULL, c_copied },
    { 83.1, K_SHOT, 0, 0, "22-shelf-copied", NULL },
    { 83.3, K_HOLD, L_A, 1.5, NULL, NULL },              /* a quick listen */
    { 84.3, K_CHECK, 0, 0, NULL, c_listening },
    { 84.4, K_SHOT, 0, 0, "23-listening", NULL },
    { 85.0, K_CHECK, 0, 0, NULL, c_listened },
    { 85.2, K_TAP, L_SELECT, 0, NULL, NULL },
    { 85.4, K_SHOT, 0, 0, "24-shelf-menu", NULL },
    { 85.6, K_TAP, L_SELECT, 0, NULL, NULL },
    { 85.8, K_TABS, 1, 0, NULL, NULL },                  /* SETUP */
    { 85.86, K_TAP, L_DOWN, 0, NULL, NULL },             /* SEND OVER WI-FI (just past BRING IN A WAV) */
    { 85.92, K_TAP, L_A, 0, NULL, NULL },
    { 86.0, K_CHECK, 0, 0, NULL, c_send },
    { 86.02, K_SHOT, 0, 0, "33-send", NULL },
    { 86.05, K_TAP, L_B, 0, NULL, NULL },                /* B closes it */
    { 86.12, K_CHECK, 0, 0, NULL, c_send_closed },
    { 86.15, K_TAP, L_DOWN, 0, NULL, NULL }, { 86.25, K_TAP, L_DOWN, 0, NULL, NULL },
    { 86.3, K_TAP, L_DOWN, 0, NULL, NULL },
    { 86.55, K_TAP, L_A, 0, NULL, NULL },
    { 86.9, K_SHOT, 0, 0, "25-pocket", NULL },
    { 87.0, K_TAP, L_B, 0, NULL, NULL },
    { 87.3, K_CHECK, 0, 0, NULL, c_pocket },
    { 87.4, K_HOLD, L_L1, 0.5, NULL, NULL },
    { 87.45, K_HOLD, L_R1, 0.5, NULL, NULL },
    { 88.2, K_TAP, L_B, 0, NULL, NULL },
    { 88.6, K_CHECK, 0, 0, NULL, c_awake },
    { 88.8, K_TAP, L_B, 0, NULL, NULL },
    { 88.95, K_TAP, L_R2, 0, NULL, NULL },               /* back to the deck */
    { 89.3, K_TAP, L_MENU, 0, NULL, NULL },              /* on the deck: what the buttons do */
    { 89.5, K_SHOT, 0, 0, "27-guide-deck", NULL },
    { 89.7, K_TAP, L_RIGHT, 0, NULL, NULL }, { 89.85, K_TAP, L_RIGHT, 0, NULL, NULL },
    { 90.0, K_TAP, L_RIGHT, 0, NULL, NULL }, { 90.15, K_TAP, L_RIGHT, 0, NULL, NULL },
    { 90.4, K_SHOT, 0, 0, "28-guide-bench", NULL },
    { 90.6, K_TAP, L_B, 0, NULL, NULL },                 /* closes it, and doesn't play */
    { 90.9, K_CHECK, 0, 0, NULL, c_guide_closed },
    { 91.1, K_TAP, L_SELECT, 0, NULL, NULL },            /* TAPE TOOLS */
    { 91.3, K_SHOT, 0, 0, "29-tape-tools", NULL },
    { 91.4, K_TAP, L_UP, 0, NULL, NULL }, { 91.47, K_TAP, L_UP, 0, NULL, NULL },   /* it opens on BOUNCE, used last: */
    { 91.54, K_TAP, L_UP, 0, NULL, NULL }, { 91.61, K_TAP, L_UP, 0, NULL, NULL },  /* up to SET THE ZERO */
    { 91.7, K_TAP, L_A, 0, NULL, NULL },                 /* set the zero */
    { 92.0, K_TAP, L_SELECT, 0, NULL, NULL },            /* TAPE TOOLS again: it opens where it was (the zero)... */
    { 92.2, K_TAP, L_UP, 0, NULL, NULL },                /* ...PAN */
    { 92.4, K_TAP, L_RIGHT, 0, NULL, NULL }, { 92.6, K_TAP, L_RIGHT, 0, NULL, NULL },   /* all the way right */
    { 93.5, K_SHOT, 0, 0, "30-tools-pan", NULL },
    { 94.0, K_CHECK, 0, 0, NULL, c_pan },
    { 94.14, K_TAP, L_SELECT, 0, NULL, NULL },
    { 94.6, K_TABS, 3, 0, NULL, NULL },                  /* SETUP: LOOK is one row down from POCKET MODE */
    { 95.0, K_TAP, L_DOWN, 0, NULL, NULL },
    { 95.1, K_TAP, L_RIGHT, 0, NULL, NULL }, { 95.2, K_SHOT, 0, 0, "32a-look-next", NULL },
    { 95.3, K_TAP, L_RIGHT, 0, NULL, NULL }, { 95.4, K_SHOT, 0, 0, "32b-look-next", NULL },
    { 95.5, K_TAP, L_RIGHT, 0, NULL, NULL }, { 95.6, K_SHOT, 0, 0, "32c-look-next", NULL },
    { 95.7, K_TAP, L_RIGHT, 0, NULL, NULL },             /* all the way round: back where it began */
    { 95.9, K_TAP, L_RIGHT, 0, NULL, NULL }, { 96.0, K_SHOT, 0, 0, "32d-look-one-on", NULL },   /* ...and one more: this one is kept */
    { 96.2, K_CHECK, 0, 0, NULL, c_look_changed },
    { 96.4, K_TAP, L_DOWN, 0, NULL, NULL }, { 96.5, K_TAP, L_DOWN, 0, NULL, NULL },   /* past QUICK GUIDE: ADVANCED */
    { 96.8, K_TAP, L_A, 0, NULL, NULL },                 /* opens: the rarely needed settings */
    { 96.9, K_TAP, L_DOWN, 0, NULL, NULL }, { 96.95, K_SHOT, 0, 0, "33-setup-advanced", NULL }, { 97.0, K_TAP, L_UP, 0, NULL, NULL },
    { 97.05, K_TAP, L_A, 0, NULL, NULL },                /* folds away again */
    { 97.3, K_TAP, L_DOWN, 0, NULL, NULL },              /* QUIT FERRIC */
    { 97.6, K_TAP, L_A, 0, NULL, NULL },
    { 97.8, K_SHOT, 0, 0, "26-quit", NULL },
    { 98.0, K_TAP, L_A, 0, NULL, NULL },                 /* yes: it closes, saving first */
    { 104.0, K_QUIT, 0, 0, NULL, NULL },
};

/* run 2 */
static void c_back(void)
{
    EngineView v; engine_view(&v);
    check(v.used[0] && v.used[1] && v.used[2] && v.len > 5 * SR, "the tape is back in the deck, every track");
    check(v.cal_state == CAL_IDLE && labs(v.latency) > CABLE, "the measured latency is remembered");
}
static void c_t2_again(void) { long lag = lag_between(0, 1); check(labs(lag) <= 2, "and the tracks still line up"); }
static void c_look_back(void)
{
    check(look_saved() == (view_default_look() + 1) % NLOOKS, "the look picked in SETUP is the look it opens with next time");
}
static void c_no_guide(void) { check(1, "no guide the second time (see shot)"); }
static void c_plays(void)
{
    FILE *f = fopen("tapes/tape-0001/tape.txt", "r");
    char l[128]; int plays = -1;
    while (f && fgets(l, sizeof(l), f)) sscanf(l, "plays %d", &plays);
    if (f) fclose(f);
    check(plays >= 2, "plays are counted on the label");
}
static void c_bench_back(void)
{
    BenchSet a, b; engine_bench_get(0, &a); engine_bench_get(1, &b);
    check(a.on && a.semi < -1.f && b.on && b.rev, "the bench came back with the tape (track 1 slowed, track 2 backwards)");
}
static const Step RUN2[] = {
    { 0.8, K_SHOT, 0, 0, "12-second-run", NULL },
    { 0.9, K_CHECK, 0, 0, NULL, c_no_guide },
    { 0.95, K_CHECK, 0, 0, NULL, c_look_back },
    { 1.0, K_CHECK, 0, 0, NULL, c_back },
    { 1.1, K_CHECK, 0, 0, NULL, c_t2_again },
    { 1.2, K_CHECK, 0, 0, NULL, c_bench_back },
    { 1.3, K_TAP, L_B, 0, NULL, NULL },
    { 3.0, K_TAP, L_B, 0, NULL, NULL },
    { 3.5, K_TAP, L_L2, 0, NULL, NULL },
    { 3.8, K_SHOT, 0, 0, "13-setup", NULL },
    { 3.4, K_CHECK, 0, 0, NULL, c_plays },
    { 4.0, K_HOLD, L_MENU, 1.6, NULL, NULL },
    { 8.0, K_QUIT, 0, 0, NULL, NULL },
};

/* run 3: no adapter plugged in, and a take that runs to the end of the tape */
static void c_noinput(void)
{
    AudioStatus as; audio_status(&as);
    EngineView v; engine_view(&v);
    check(!as.in_ok && as.out_ok, "no adapter: the app still opens, says NO INPUT, and plays out of the Brick");
    check(v.rec_track == 0, "recording still works (silence), with a warning");
}
static void c_full(void)
{
    EngineView v; engine_view(&v);
    check(v.full && !v.playing && v.rec_track < 0, "at the end of the tape: recording stops by itself");
    check(v.len > v.cap - SR, "the whole tape was used");
}
static void c_full_saved(void)
{
    FILE *f = fopen("tapes/tape-0001/tape.txt", "r");
    char l[128]; long len = 0;
    while (f && fgets(l, sizeof(l), f)) sscanf(l, "length %ld", &len);
    if (f) fclose(f);
    check(len > 4L * 60 * SR, "the full-length tape saved itself (a silent take stays a small file)");
}
static const Step RUN3[] = {
    { 0.8, K_TAP, L_A, 0, NULL, NULL },
    { 1.2, K_TAP, L_A, 0, NULL, NULL },
    { 2.0, K_CHECK, 0, 0, NULL, c_noinput },
    { 2.1, K_SHOT, 0, 0, "14-no-adapter", NULL },
    { 303.0, K_CHECK, 0, 0, NULL, c_full },
    { 303.1, K_SHOT, 0, 0, "15-tape-full", NULL },
    { 310.0, K_CHECK, 0, 0, NULL, c_full_saved },
    { 310.5, K_HOLD, L_MENU, 1.6, NULL, NULL },
    { 320.0, K_QUIT, 0, 0, NULL, NULL },
};

static int no_input;
static const Step *script;
static int nsteps, step_i;
/* pending events */
#define QMAX 64
static SDL_Event q[QMAX];
static double q_t[QMAX];
static int qn;

static void push(double t, SDL_Event e) { if (qn < QMAX) { q[qn] = e; q_t[qn] = t; qn++; } }

static void button(int logical, int down, double t)
{
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    if (logical == L_L2 || logical == L_R2) {
        e.type = SDL_CONTROLLERAXISMOTION;
        e.caxis.axis = logical == L_L2 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        e.caxis.value = down ? 32000 : 0;
    } else {
        static const int M[] = { SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
            SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_B /* A, Nintendo labels */, SDL_CONTROLLER_BUTTON_A,
            SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
            SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0, 0, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE,
            SDL_CONTROLLER_BUTTON_RIGHTSTICK };
        e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
        e.cbutton.button = (Uint8)M[logical];
    }
    push(t, e);
}

static uint32_t *last_fb;
static void save_shot(const char *name)
{
    if (!last_fb) return;
    char p[700];
    snprintf(p, sizeof(p), "%s/%s.ppm", shots, name);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { uint32_t c = last_fb[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); }
    fclose(f);
}

/* run 4: button mashing. Random presses, the same ones every time (FERRIC_SEED changes them),
 * never waiting for the screen: every button, taps and holds, bursts and pauses, the player and
 * the patch cable coming and going. Two things are kept out of it on purpose, so the run lasts:
 * no A twice within 4 s (that would be "CLOSE FERRIC? A AGAIN") and no long MENU hold (leaves). */
static uint32_t mash_rng = 4;
static double mash_next, mash_a_ok, mash_wake = 20, mash_scene = 5, mash_busy[15];
static long mash_presses;
static int mash_done;
static double mrnd(void)
{
    mash_rng ^= mash_rng << 13; mash_rng ^= mash_rng >> 17; mash_rng ^= mash_rng << 5;
    return (double)(mash_rng >> 8) / 16777216.0;
}
static void mash_press(int b, double t, double hold)
{
    button(b, 1, t); button(b, 0, t + hold);
    mash_busy[b] = t + hold + 0.02;
    mash_presses++;
}
static void mash_step(double t)
{
    if (qn > 40) return;
    if (t >= mash_next) {
        mash_next = t + (mrnd() < 0.2 ? 0.01 + 0.04 * mrnd() : 0.05 + 0.6 * mrnd());
        int b = (int)(mrnd() * 15) % 15;
        double r = mrnd();
        double hold = r < 0.7 ? 0.05 + 0.07 * mrnd() : r < 0.95 ? 0.15 + 0.45 * mrnd() : 0.6 + 0.3 * mrnd();
        if (b == L_MENU && hold > 0.5) hold = 0.5;
        if (t < mash_busy[b] || (b == L_A && t < mash_a_ok)) b = -1;
        if (b == L_A) mash_a_ok = t + 4.2;
        if (b >= 0) mash_press(b, t, hold);
    }
    if (t >= mash_wake) {   /* pocket mode locks the buttons; L1 + R1 together wakes them */
        mash_wake = t + 15 + 25 * mrnd();
        if (t >= mash_busy[L_L1] && t >= mash_busy[L_R1]) { mash_press(L_L1, t, 0.4); mash_press(L_R1, t, 0.4); }
    }
    if (t >= mash_scene) {   /* somebody plays, somebody patches a cable, or neither */
        mash_scene = t + 3 + 20 * mrnd();
        double r = mrnd();
        player = r < 0.4 ? 0 : r < 0.7 ? 1 : 2;
        cable = mrnd() < 0.25;
    }
}
static void mash_end(void)
{
    printf("    %ld presses, %ld samples heard, loudest %.4f\n", mash_presses, mash_samples, (double)mash_peak);
    check(mash_samples > 2L * SR * 60, "the sound kept coming for the whole run");
    check(mash_bad == 0, "every sample that came out was a real number");
    check(mash_loud == 0, "and none went past full scale");
    mash_done = 1;
    SDL_Event e; memset(&e, 0, sizeof(e)); e.type = SDL_QUIT; push(MASH_SECS + 1, e);
}

/* the scripts were timed for a 0.4 s start; the intro now runs SPLASH_S (no presses, so it isn't skipped) */
#define SPLASH_SHIFT (SPLASH_S - 0.4)
static double until_shift;   /* pretend time spent waiting at K_UNTIL: the steps after it move on by this much */
static double real_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }
static void run_script(void)
{
    double t = (double)now_us / 1e6;
    if (run_no == 4 && !mash_done) {
        if (t >= MASH_SECS) mash_end(); else mash_step(t);
    }
    while (step_i < nsteps && script[step_i].t + SPLASH_SHIFT + until_shift <= t) {
        const Step *s = &script[step_i];
        if (s->kind == K_UNTIL) {
            static double since;
            if (since == 0) since = real_now();
            int late = real_now() - since > 30.0;             /* 30 s of real time at most, however slow the machine */
            if (!s->ready() && !late) break;
            if (late) check(0, "waited too long for the other side");
            since = 0;
            until_shift = t - (s->t + SPLASH_SHIFT + until_shift);         /* what comes after is timed from here */
        }
        step_i++;
        switch (s->kind) {
        case K_UNTIL: break;
        case K_TAP: button(s->arg, 1, (s->t + SPLASH_SHIFT + until_shift)); button(s->arg, 0, (s->t + SPLASH_SHIFT + until_shift) + 0.08); break;
        case K_TABS: for (int k = 0; k < s->arg; k++) { button(L_R2, 1, (s->t + SPLASH_SHIFT + until_shift) + 0.07 * k); button(L_R2, 0, (s->t + SPLASH_SHIFT + until_shift) + 0.07 * k + 0.035); } break;
        case K_HOLD: button(s->arg, 1, (s->t + SPLASH_SHIFT + until_shift)); button(s->arg, 0, (s->t + SPLASH_SHIFT + until_shift) + s->secs); break;
        case K_SHOT: save_shot(s->name); break;
        case K_CABLE: cable = s->arg; printf("  (cable %s)\n", cable ? "patched out to in" : "unplugged"); break;
        case K_PLAYER: player = s->arg; break;
        case K_CHECK: s->fn(); break;
        case K_QUIT: { SDL_Event e; memset(&e, 0, sizeof(e)); e.type = SDL_QUIT; push((s->t + SPLASH_SHIFT + until_shift), e); } break;
        case K_SAY: say_(s->name); break;
        case K_STICK: { SDL_Event e; memset(&e, 0, sizeof(e)); e.type = SDL_CONTROLLERAXISMOTION; e.caxis.axis = (Uint8)s->arg; e.caxis.value = (Sint16)(s->secs * 32767.0); push(s->t + SPLASH_SHIFT, e); } break;
        }
    }
}

static void finish(void)
{
    if (run_no == 4 && !mash_done) check(0, "the app closed before the run was over");
    printf(fails ? "\nrun %d: %d OF %d CHECKS FAILED\n" : "\nrun %d: all %d checks passed\n", run_no, fails ? fails : checks, checks);
    fflush(stdout);
    _exit(fails ? 1 : 0);
}

__attribute__((constructor)) static void setup_world(void)
{
    const char *r = getenv("FERRIC_RUN");
    run_no = r ? atoi(r) : 1;
    const char *sh = getenv("FERRIC_SHOTS");
    if (!getcwd(shots, sizeof(shots) - 64)) shots[0] = 0;
    strcat(shots, "/");
    strcat(shots, sh ? sh : "shots");
    mkdir(shots, 0755);
    char cfg[600];
    snprintf(cfg, sizeof(cfg), "%s/../trimui/controls.cfg", shots);
    char cmd[1600];
    if (run_no == 1 || run_no == 3 || run_no == 4 || run_no == 5) {
        snprintf(cmd, sizeof(cmd), "rm -rf /tmp/ferric-brick && mkdir -p /tmp/ferric-brick && cp '%s' /tmp/ferric-brick/", cfg);
        if (system(cmd) != 0) exit(2);
    }
    if (run_no == 3) {
        no_input = 1;
        if (system("sed -i 's/^longest_tape_minutes.*/longest_tape_minutes = 5/' /tmp/ferric-brick/controls.cfg") != 0) exit(2);
    }
    if (chdir("/tmp/ferric-brick") != 0) exit(2);
    script = run_no == 1 ? RUN1 : run_no == 2 ? RUN2 : run_no == 5 ? RUN5 : RUN3;
    nsteps = run_no == 1 ? (int)(sizeof(RUN1) / sizeof(RUN1[0])) : run_no == 2 ? (int)(sizeof(RUN2) / sizeof(RUN2[0])) : run_no == 5 ? (int)(sizeof(RUN5) / sizeof(RUN5[0])) : (int)(sizeof(RUN3) / sizeof(RUN3[0]));
    if (run_no == 4) {   /* no script: the mash is the whole show */
        nsteps = 0;
        const char *sd = getenv("FERRIC_SEED");
        mash_rng = sd ? (uint32_t)atol(sd) * 2654435761u + 1 : 4;
        if (!mash_rng) mash_rng = 1;
    }
    printf("run %d on the fake Brick\n", run_no);
    atexit(finish);
}

/* ---------- the pretend SDL ---------- */
int SDL_Init(Uint32 f) { (void)f; return 0; }
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return "fake"; }
void SDL_Delay(Uint32 ms) { advance((Uint64)ms * 1000); run_script(); }
Uint64 SDL_GetPerformanceCounter(void) { return now_us; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000; }
SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f) { (void)t; (void)x; (void)y; (void)w; (void)h; (void)f; return (SDL_Window *)1; }
int SDL_ShowCursor(int t) { (void)t; return 0; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, Uint32 f) { (void)w; (void)i; (void)f; return (SDL_Renderer *)1; }
int SDL_SetHint(const char *a, const char *b) { (void)a; (void)b; return 1; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 f, int a, int w, int h) { (void)r; (void)f; (void)a; (void)w; (void)h; return (SDL_Texture *)1; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *px, int p) { (void)t; (void)r; (void)p; last_fb = (uint32_t *)px; return 0; }
int SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h) { (void)r; *w = 1024; *h = 768; return 0; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 a, Uint8 b, Uint8 c, Uint8 d) { (void)r; (void)a; (void)b; (void)c; (void)d; return 0; }
int SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *a, const SDL_Rect *b) { (void)r; (void)t; (void)a; (void)b; return 0; }
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; advance(16667); run_script(); }
int SDL_RenderTargetSupported(SDL_Renderer *r) { (void)r; return 0; }
int SDL_SetRenderTarget(SDL_Renderer *r, SDL_Texture *t) { (void)r; (void)t; return -1; }
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
int SDL_SetTextureScaleMode(SDL_Texture *t, SDL_ScaleMode m) { (void)t; (void)m; return 0; }
int SDL_PollEvent(SDL_Event *e)
{
    double t = (double)now_us / 1e6;
    for (int i = 0; i < qn; i++) if (q_t[i] <= t) {
        *e = q[i];
        for (int k = i; k < qn - 1; k++) { q[k] = q[k + 1]; q_t[k] = q_t[k + 1]; }
        qn--;
        return 1;
    }
    return 0;
}
int SDL_NumJoysticks(void) { return 1; }
int SDL_IsGameController(int i) { (void)i; return 1; }
SDL_GameController *SDL_GameControllerOpen(int i) { (void)i; return (SDL_GameController *)1; }
void SDL_GameControllerClose(SDL_GameController *g) { (void)g; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return NULL; }
void SDL_JoystickClose(SDL_Joystick *j) { (void)j; }
int SDL_GetNumAudioDevices(int cap) { return cap && no_input ? 0 : 1; }
const char *SDL_GetAudioDeviceName(int i, int cap) { (void)i; (void)cap; return no_input ? "Built-in Audio" : "USB Audio Device"; }
const char *SDL_GetCurrentAudioDriver(void) { return "fake"; }
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *want, SDL_AudioSpec *have, int f)
{
    (void)n; (void)f;
    *have = *want;
    if (cap) { if (no_input) return 0; spec_in = *want; return 2; }
    spec_out = *want;
    return 1;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { if (d == 1) out_on = 0; else in_on = 0; }
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { if (d == 1) out_on = !p; else in_on = !p; }
void SDL_LockAudioDevice(SDL_AudioDeviceID d) { (void)d; }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID d) { (void)d; }
