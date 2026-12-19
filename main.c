/* FERRIC - a four track tape recorder for the TrimUI Brick Pro.
 * Plug a synth into the USB adapter, record four tracks, loop any part of the
 * tape, and keep every tape on a shelf. */
#include <SDL.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "send.h"
#include "decode.h"
#include "audio.h"
#include "engine.h"
#include "store.h"
#include "view.h"
#include "draw.h"
#include "battery.h"
#include "log.h"
#include "fx.h"
#include "weather.h"

#define VERSION "0.4.0"

enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y,
       B_L1, B_R1, B_L2, B_R2, B_START, B_SELECT, B_MENU, B_COUNT };

static volatile int running = 1;
static void on_signal(int s) { (void)s; running = 0; }

/* ---------- settings (controls.cfg) ---------- */
static AudioConfig acfg = { 48000, 256, "auto", "auto" };
static char audio_driver[32] = "auto";
static int nintendo_labels = 1;
static int raw_btn[B_COUNT] = { -1, -1, -1, -1, 1, 0, 3, 2, 4, 5, -1, -1, 7, 6, 8 };
static int raw_l2_axis = 2, raw_r2_axis = 5;
static int max_minutes = 12;

/* kept between runs (state.txt) */
static int tab = TAB_DECK, sel = 0, tape_id = 0;
static float in_gain_db = 0.f, level_db = 0.f, add_keep = 1.f;
static int monitor = MON_ALWAYS, motor = 1, rec_mode = MODE_REPLACE;
static int rec_wait = 1;                    /* A arms the track and the first sound starts the take (0: A records straight away) */
static float trig_db = -40.f, silence_s;
static int pair_in;                         /* INPUTS: left and right onto two tracks */
static int click_mode;                       /* 0 off, 1 while armed or recording, 2 whenever it plays */
static float bpm = 100.f;
static int guide_page;                       /* the guide: one page for each screen */
static int dmenu_open, dmenu_row;            /* the deck's TAPE TOOLS menu */
static double zero_pos = -1;                 /* the counter's zero point, -1: none */
static int mix_knob, y_used;                 /* the MIXER's knob that Y + LEFT/RIGHT turns: PAN, HIGH, LOW */    /* how loud that first sound is; stop after this much silence (0: never) */
static long cal_frames = 0, cal_cushion = 0, trim = 0;   /* the measured round trip, and a nudge */
static char out_key[96] = "";
static int seen_guide;
static FxParams fxp;
static int fx_pre, fx_sel, bench_handle;
static int guide_open;
static int cal_guard;          /* after measuring: the input stays silent until the cable is out */
static int dirty;
static double dirty_t;
static Weather wx;
static int wx_row;
static int pocket;             /* the screen dark, the buttons locked (L1 + R1 wakes it) */
static int shelf_sort;         /* 0 newest first, 1 last played first */
static int look;               /* SETUP > LOOK: which of the four looks (see view.c) */

static void trim_ws(char *s)
{
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
}

static void load_config(void)
{
    FILE *f = fopen("controls.cfg", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim_ws(k); while (*v == ' ') v++; trim_ws(v);
        if (!strcmp(k, "buffer")) acfg.frames = atoi(v);
        else if (!strcmp(k, "sample_rate")) acfg.rate = atoi(v);
        else if (!strcmp(k, "input_device")) snprintf(acfg.in_dev, sizeof(acfg.in_dev), "%s", v);
        else if (!strcmp(k, "output_device")) snprintf(acfg.out_dev, sizeof(acfg.out_dev), "%s", v);
        else if (!strcmp(k, "audio_driver")) snprintf(audio_driver, sizeof(audio_driver), "%s", v);
        else if (!strcmp(k, "labels")) nintendo_labels = strcmp(v, "xbox") != 0;
        else if (!strcmp(k, "longest_tape_minutes")) max_minutes = atoi(v);
        else if (!strcmp(k, "raw_l2_axis")) raw_l2_axis = atoi(v);
        else if (!strcmp(k, "raw_r2_axis")) raw_r2_axis = atoi(v);
        else {
            static const char *RN[B_COUNT] = { "raw_up", "raw_down", "raw_left", "raw_right", "raw_a", "raw_b", "raw_x", "raw_y",
                                               "raw_l1", "raw_r1", "raw_l2", "raw_r2", "raw_start", "raw_select", "raw_menu" };
            for (int b = 0; b < B_COUNT; b++) if (!strcmp(k, RN[b])) raw_btn[b] = atoi(v);
        }
    }
    fclose(f);
}

static void load_state(void)
{
    look = view_default_look();
    view_set_look(look);
    FILE *f = fopen("state.txt", "r");
    if (!f) return;
    char k[32], v[96];
    while (fscanf(f, "%31s %95s", k, v) == 2) {
        if (!strcmp(k, "tab")) tab = atoi(v);
        else if (!strcmp(k, "track")) sel = atoi(v);
        else if (!strcmp(k, "tape")) tape_id = atoi(v);
        else if (!strcmp(k, "in_gain")) in_gain_db = (float)atof(v);
        else if (!strcmp(k, "level")) level_db = (float)atof(v);
        else if (!strcmp(k, "add_keep")) add_keep = (float)atof(v);
        else if (!strcmp(k, "monitor")) monitor = atoi(v);
        else if (!strcmp(k, "motor")) motor = atoi(v);
        else if (!strcmp(k, "rec_mode")) rec_mode = atoi(v);
        else if (!strcmp(k, "rec_wait")) rec_wait = atoi(v) ? 1 : 0;
        else if (!strcmp(k, "trigger")) trig_db = fminf(-12.f, fmaxf(-60.f, (float)atof(v)));
        else if (!strcmp(k, "pair")) pair_in = atoi(v) ? 1 : 0;
        else if (!strcmp(k, "click")) click_mode = atoi(v) % 3;
        else if (!strcmp(k, "bpm")) bpm = fminf(240.f, fmaxf(40.f, (float)atof(v)));
        else if (!strcmp(k, "silence")) silence_s = fminf(30.f, fmaxf(0.f, (float)atof(v)));
        else if (!strcmp(k, "cal_frames")) cal_frames = atol(v);
        else if (!strcmp(k, "cal_cushion")) cal_cushion = atol(v);
        else if (!strcmp(k, "trim")) trim = atol(v);
        else if (!strcmp(k, "output")) snprintf(out_key, sizeof(out_key), "%s", v);
        else if (!strcmp(k, "longest")) max_minutes = atoi(v);
        else if (!strcmp(k, "seen_guide")) seen_guide = atoi(v);
        else if (!strcmp(k, "fx_pre")) fx_pre = atoi(v);
        else if (!strcmp(k, "shelf_sort")) shelf_sort = atoi(v) ? 1 : 0;
        else if (!strcmp(k, "look")) look = atoi(v);
        else if (!strcmp(k, "weather")) wx.on = atoi(v);
        else if (!strncmp(k, "wx", 2) && k[2] >= '1' && k[2] <= '0' + NWX) wx.amt[k[2] - '1'] = fminf(1.f, fmaxf(0.f, (float)atof(v)));
        else if (!strncmp(k, "fx", 2) && k[2] >= '1' && k[2] <= '0' + NPEDAL) {
            int i = k[2] - '1';
            sscanf(v, "%d:%f:%f", &fxp.on[i], &fxp.k1[i], &fxp.k2[i]);
        }
    }
    fclose(f);
    tab = TAB_DECK;   /* always open on the deck */
    if (sel < 0 || sel >= NTRK) sel = 0;
    if (monitor < 0 || monitor > MON_OFF) monitor = MON_ALWAYS;
    if (look < 0 || look >= NLOOKS) look = view_default_look();
    view_set_look(look);
}

static void save_state(void)
{
    FILE *f = fopen("state.txt.tmp", "w");
    if (!f) return;
    fprintf(f, "tab %d\ntrack %d\ntape %d\nin_gain %.1f\nlevel %.1f\nadd_keep %.2f\nmonitor %d\nmotor %d\nrec_mode %d\n"
               "cal_frames %ld\ncal_cushion %ld\ntrim %ld\nlongest %d\nseen_guide %d\n",
            tab, sel, tape_id, in_gain_db, level_db, add_keep, monitor, motor, rec_mode, cal_frames, cal_cushion, trim, max_minutes, seen_guide);
    if (out_key[0]) fprintf(f, "output %s\n", out_key);
    fprintf(f, "fx_pre %d\nshelf_sort %d\nlook %d\n", fx_pre, shelf_sort, look);
    fprintf(f, "rec_wait %d\ntrigger %.0f\nsilence %.0f\n", rec_wait, trig_db, silence_s);
    fprintf(f, "pair %d\nclick %d\nbpm %.0f\n", pair_in, click_mode, bpm);
    for (int i = 0; i < NPEDAL; i++) fprintf(f, "fx%d %d:%.3f:%.3f\n", i + 1, fxp.on[i], fxp.k1[i], fxp.k2[i]);
    fprintf(f, "weather %d\n", wx.on);
    for (int i = 0; i < NWX; i++) fprintf(f, "wx%d %.2f\n", i + 1, wx.amt[i]);
    if (fclose(f) == 0) rename("state.txt.tmp", "state.txt");
    dirty = 0;
}

static double clock_now(void)
{
    static Uint64 p0;
    if (!p0) p0 = SDL_GetPerformanceCounter();
    return (double)(SDL_GetPerformanceCounter() - p0) / (double)SDL_GetPerformanceFrequency();
}
static void mark(void) { dirty = 1; dirty_t = clock_now(); }

static const char *toast; static char toast_buf[80]; static double toast_t = -10;
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    vsnprintf(toast_buf, sizeof(toast_buf), fmt, ap);
    va_end(ap);
    toast = toast_buf; toast_t = clock_now();
}

/* ---------- the tape in the machine ---------- */
static TapeInfo cur;
static unsigned pending_tracks;
static int pending_meta, was_playing, played_this_load;
static double last_save;
static TapeInfo shelf_list[MAX_TAPES];
static int shelf_n, shelf_sel;
static int export_after_save;

/* the tape keeps its own sound: the rack, where it sits, the weather, the sends */
static void capture_sound(TapeInfo *t)
{
    EngineView v; engine_view(&v);
    t->has_sound = 1;
    t->fx = fxp; t->fx.freeze = 0;
    t->fx_pre = fx_pre;
    t->fx_send = 0;
    for (int k = 0; k < NTRK; k++) if (v.fx_send[k]) t->fx_send |= 1 << k;
    t->wx_on = wx.on;
    for (int i = 0; i < NWX; i++) t->wx_amt[i] = wx.amt[i];
}

static void save_now(void)
{
    pending_tracks |= engine_take_dirty();
    store_capture(&cur);
    capture_sound(&cur);
    store_save(&cur, pending_tracks);
    pending_tracks = 0; pending_meta = 0;
    last_save = clock_now();
}

static void refresh_shelf(void)
{
    store_wait();
    shelf_n = store_list(shelf_list, MAX_TAPES);
    for (int i = 0; i < shelf_n; i++) if (shelf_list[i].id == cur.id) { store_capture(&cur); capture_sound(&cur); shelf_list[i] = cur; }
    if (shelf_sort) {   /* last played first; never-played tapes by when they were made */
        for (int i = 1; i < shelf_n; i++) {
            TapeInfo x = shelf_list[i];
            long kx = x.touched > x.created ? x.touched : x.created;
            int j = i - 1;
            while (j >= 0) {
                long kj = shelf_list[j].touched > shelf_list[j].created ? shelf_list[j].touched : shelf_list[j].created;
                if (kj >= kx) break;
                shelf_list[j + 1] = shelf_list[j]; j--;
            }
            shelf_list[j + 1] = x;
        }
    }
    if (shelf_sel >= shelf_n) shelf_sel = shelf_n > 0 ? shelf_n - 1 : 0;
}

static int tape_empty(void)
{
    EngineView v; engine_view(&v);
    for (int k = 0; k < NTRK; k++) if (v.used[k]) return 0;
    return 1;
}

/* a blank tape that was never recorded on leaves no folder behind */
static void drop_if_blank(void)
{
    if (!cur.id || !tape_empty()) return;
    store_wait();
    char p[96];
    const char *files[] = { "tape.txt", "t1.wav", "t2.wav", "t3.wav", "t4.wav" };
    for (int i = 0; i < 5; i++) { snprintf(p, sizeof(p), "tapes/tape-%04d/%s", cur.id, files[i]); remove(p); }
    snprintf(p, sizeof(p), "tapes/tape-%04d", cur.id);
    remove(p);
    cur.id = 0;
}

/* ---------- accidents, kept for undoing ---------- */
static Scene wx_hist[WX_UNDO];
static int wx_hn;
static char wx_last[96];
static void wx_forget(void) { wx_hn = 0; wx_last[0] = 0; }
static void wx_push(void)
{
    if (wx_hn == WX_UNDO) { memmove(wx_hist, wx_hist + 1, sizeof(Scene) * (WX_UNDO - 1)); wx_hn--; }
    wx_capture(&wx_hist[wx_hn++], &fxp);
}
static void wx_set_scene(const Scene *s)
{
    fxp = s->fx;
    wx_apply(s);
    mark();
}

static void new_tape(void)
{
    zero_pos = -1;
    drop_if_blank();
    if (cur.id) save_now();
    store_wait();
    engine_new_tape();
    if (!store_new(&cur)) { say("CAN'T WRITE TO THE CARD"); return; }
    tape_id = cur.id; played_this_load = 0;
    pending_tracks = 0; pending_meta = 0;
    wx_forget();
    nlog("new tape %d '%s'", cur.id, cur.name);
    mark();
}

static int load_tape(int id)
{
    zero_pos = -1;
    drop_if_blank();
    if (cur.id) save_now();
    store_wait();
    TapeInfo t;
    if (!store_load(id, &t)) return 0;
    cur = t;
    tape_id = id; played_this_load = 0;
    wx_forget();
    if (t.has_sound) {   /* the tape's own sound comes back with it */
        fxp = t.fx; fxp.freeze = 0;
        fx_pre = t.fx_pre;
        engine_fx_set(&fxp); engine_set_fx_pre(fx_pre);
        wx.on = t.wx_on;
        for (int i = 0; i < NWX; i++) wx.amt[i] = t.wx_amt[i];
        if (!wx.on) wx_calm(&wx);
        for (int k = 0; k < NTRK; k++) engine_set_fx_send(k, (t.fx_send >> k) & 1);
    }
    pending_tracks = 0; pending_meta = 0;
    mark();
    return 1;
}

/* ---------- the pad: SDL's mapping, a learned pad.cfg, or raw buttons ---------- */
enum { SRC_NONE, SRC_BTN, SRC_HAT, SRC_AXIS };
typedef struct { int type, idx, val, base; } Src;
enum { P_LX = B_COUNT, P_LY, P_RX, P_RY, P_R3, P_L3, P_COUNT };
static const char *PNAME[P_COUNT] = { "up","down","left","right","a","b","x","y","l1","r1","l2","r2",
                                      "start","select","menu","lx","ly","rx","ry","r3","l3" };
static Src pmap[P_COUNT];
static int pad_learned;
static int held[B_COUNT];
static double held_t[B_COUNT], rep_next[B_COUNT];
static int splash_on;   /* the intro is up: the first press only skips it */
static int swallow[B_COUNT];   /* the release of a press that only closed something */

static void load_pad(void)
{
    FILE *f = fopen("pad.cfg", "r");
    if (!f) return;
    char line[128];
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        char name[16], type[8];
        int idx, val, base = 0;
        if (line[0] == '#' || sscanf(line, "%15s %7s %d %d %d", name, type, &idx, &val, &base) < 4) continue;
        for (int p = 0; p < P_COUNT; p++) {
            if (strcmp(name, PNAME[p])) continue;
            pmap[p].type = !strcmp(type, "btn") ? SRC_BTN : !strcmp(type, "hat") ? SRC_HAT : !strcmp(type, "axis") ? SRC_AXIS : SRC_NONE;
            pmap[p].idx = idx; pmap[p].val = val; pmap[p].base = base;
            n++;
        }
    }
    fclose(f);
    pad_learned = n > 0;
    nlog("pad.cfg: %d controls", n);
}

/* ---------- sending over Wi-Fi ---------- */
static int send_open;
static char recv_msg[160];       /* what the Wi-Fi screen says about the last file received */
static int recv_bad;
static char send_err[100];
static int send_files;
typedef struct { char name[96]; long long size; time_t when; } MixFile;

static int mix_newest(const void *a, const void *b) { const MixFile *x = a, *y = b; return x->when < y->when ? 1 : x->when > y->when ? -1 : 0; }

/* what's on offer: the mixdowns (and taped output), then each tape's tracks */
static void send_offer(void)
{
    send_list_begin();
    send_files = 0;
    static MixFile mix[256];
    int n = 0;
    DIR *d = opendir("mixdowns");
    struct dirent *e;
    while (d && n < 256 && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        char p[300]; struct stat st;
        if (l < 5 || strcasecmp(e->d_name + l - 4, ".wav") || l >= sizeof(mix[0].name) || strstr(e->d_name, ".tmp")) continue;
        snprintf(p, sizeof(p), "mixdowns/%s", e->d_name);
        if (stat(p, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 44) continue;
        snprintf(mix[n].name, sizeof(mix[n].name), "%s", e->d_name);
        mix[n].size = st.st_size; mix[n].when = st.st_mtime; n++;
    }
    if (d) closedir(d);
    qsort(mix, (size_t)n, sizeof(mix[0]), mix_newest);
    for (int i = 0; i < n; i++) {
        char p[300]; snprintf(p, sizeof(p), "mixdowns/%s", mix[i].name);
        send_list_add(SEND_MIX, p, mix[i].name, "", mix[i].size, mix[i].when);
        send_files++;
    }
    refresh_shelf();
    for (int i = 0; i < shelf_n; i++)
        for (int t = 0; t < NTRK; t++) {
            if (!(shelf_list[i].used & (1 << t))) continue;
            char p[300], nm[96], note[40]; struct stat st;
            snprintf(p, sizeof(p), "tapes/tape-%04d/t%d.wav", shelf_list[i].id, t + 1);
            if (stat(p, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 44) continue;
            snprintf(nm, sizeof(nm), "%s track %d.wav", shelf_list[i].name, t + 1);
            for (char *c = nm; *c; c++) if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == ' ' || *c == '.' || *c == '-')) *c = '-';
            long secs = shelf_list[i].rate > 0 ? shelf_list[i].len / shelf_list[i].rate : 0;
            snprintf(note, sizeof(note), "%ld:%02ld LONG", secs / 60, secs % 60);
            send_list_add(SEND_TRACK, p, nm, note, st.st_size, st.st_mtime);
            send_files++;
        }
    send_list_end();
}

static void send_begin(void)
{
    save_now();
    store_wait();   /* everything on the card first, so what's offered is what's on the tape */
    send_open = 1; send_err[0] = 0; recv_msg[0] = 0; recv_bad = 0;
    send_offer();
    if (!send_start(send_err, sizeof(send_err))) nlog("send: %s", send_err);
}

static void send_end(void)
{
    if (send_on()) send_stop();     /* receiving goes back to off with it */
    send_open = 0;
}

/* ---------- receiving from the iPad (only while SEND's X has turned it on) ---------- */
static int upload_ok(const unsigned char *head, int n, char *why, int whyn)
{
    int k = dec_kind(head, n);
    if (k == KIND_WAV || k == KIND_AIFF) return 1;
    if (k == KIND_MP3 || k == KIND_M4A)
        snprintf(why, (size_t)whyn, "That is an %s. FERRIC reads WAV and AIFF: export it from your app as one of those, then send that.", k == KIND_MP3 ? "MP3" : "M4A");
    else snprintf(why, (size_t)whyn, "FERRIC reads WAV and AIFF files, and that doesn't look like one.");
    return 0;
}

/* a file's name as a tape's name: capitals, no extension, short */
static void tape_name_from(const char *file, char *out, int n)
{
    int o = 0;
    for (const char *p = file; *p && o < n - 1; p++) {
        if (*p == '.' && (!strcasecmp(p, ".wav") || !strcasecmp(p, ".aif") || !strcasecmp(p, ".aiff"))) break;
        char c = *p;
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '.')) c = '-';
        if (c == ' ' && (o == 0 || out[o - 1] == ' ')) continue;
        out[o++] = c;
    }
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '-' || out[o - 1] == '.')) o--;
    out[o] = 0;
}

/* a finished upload becomes a new tape with the sound on track 1, ready to edit */
static void take_upload(const SendUpload *up)
{
    recv_msg[0] = 0;
    char nm[32];
    tape_name_from(up->name, nm, sizeof(nm));
    int err;
    Dec *d = dec_open(up->path, &err);
    if (!d) {
        snprintf(recv_msg, sizeof(recv_msg), "COULDN'T USE %.36s: %s", nm[0] ? nm : "THAT FILE", err == DEC_UNSUPPORTED ? "A KIND OF SOUND IT CAN'T READ" : "NOT A WHOLE WAV OR AIFF");
        recv_bad = 1;
        send_receive_done(0, err == DEC_UNSUPPORTED ? "FERRIC can't read that kind of sound. Use a WAV (8, 16, 24 or 32-bit, or float) or an AIFF."
                                                    : "FERRIC couldn't read that file. Is it a whole WAV or AIFF?");
        remove(up->path);
        nlog("received %s: can't read it (%d)", up->name, err);
        return;
    }
    long frames = dec_frames(d);
    int rate = dec_rate(d);
    dec_close(d);
    EngineView v; engine_view(&v);
    if (frames <= 0) {
        snprintf(recv_msg, sizeof(recv_msg), "COULDN'T USE %.36s: NO SOUND IN IT", nm[0] ? nm : "THAT FILE");
        recv_bad = 1;
        send_receive_done(0, "There's no sound in that file.");
        remove(up->path);
        return;
    }
    double secs = (double)frames / rate, room = (double)v.cap / v.rate;
    if (v.rec_track >= 0) engine_finish_take();
    new_tape();                                      /* what's in the deck is saved first */
    long got = store_import(up->path, 0, 0);
    remove(up->path);
    if (got <= 0) {
        snprintf(recv_msg, sizeof(recv_msg), "COULDN'T USE %.36s", nm[0] ? nm : "THAT FILE");
        recv_bad = 1;
        send_receive_done(0, "The Brick couldn't read that file.");
        nlog("received %s: import gave %ld", up->name, got);
        return;
    }
    if (nm[0]) snprintf(cur.name, sizeof(cur.name), "%s", nm);
    sel = 0; tab = TAB_DECK;
    save_now();
    store_wait();
    send_offer();                                    /* the new tape's track is on offer too */
    char reply[200];
    int whole = secs <= room;
    snprintf(reply, sizeof(reply), "Got it. It's a new tape on the Brick, \"%s\", with the sound on track 1 (%d:%02d)%s", cur.name, (int)(got / v.rate) / 60, (int)(got / v.rate) % 60,
             whole ? "." : ". Only the first part fit: SETUP > LONGEST TAPE on the Brick gives tapes more room.");
    snprintf(recv_msg, sizeof(recv_msg), "GOT %.30s: A NEW TAPE, SOUND ON TRACK 1 (%d:%02d)%s", cur.name, (int)(got / v.rate) / 60, (int)(got / v.rate) % 60, whole ? "" : ", THE FIRST PART ONLY");
    recv_bad = 0;
    send_receive_done(1, reply);
    nlog("received %s: tape %d '%s', %.1f s%s", up->name, cur.id, cur.name, (double)got / v.rate, whole ? "" : " (cut to fit)");
    say("%s IS A NEW TAPE: TRACK 1", cur.name);
}

/* ---------- setup ---------- */
enum { S_GAIN, S_MONITOR, S_INPUTS, S_RECORD, S_TRIGGER, S_SILENCE, S_CLICK, S_TEMPO, S_LATENCY, S_MEASURE, S_KEEP, S_MOTOR, S_OUTPUT, S_LEVEL, S_LONGEST, S_IMPORT, S_SEND, S_POCKET, S_LOOK, S_GUIDE, S_QUIT, S_ADVANCED, S_COUNT };
static const char *SETUP_NAMES[S_COUNT] = { "INPUT GAIN", "HEAR THE INPUT", "INPUTS", "A ON THE DECK", "SOUND STARTS A TAKE AT", "STOP AFTER SILENCE", "CLICK", "TEMPO", "LATENCY", "MEASURE LATENCY", "ADD-ON TAKES KEEP",
                                            "TAPE MOTOR", "OUTPUT", "LEVEL", "LONGEST TAPE", "BRING IN A WAV", "SEND OVER WI-FI", "POCKET MODE", "LOOK", "QUICK GUIDE", "QUIT FERRIC", "ADVANCED" };
static const char *SETUP_HELP[S_COUNT] = {
    "HOW LOUD YOUR SYNTH COMES IN. WATCH THE IN METER ON THE DECK: LOUD, BUT NOT RED.",
    "ALWAYS: YOUR SYNTH IS HEARD THROUGH THE BRICK ALL THE TIME. WHILE RECORDING: ONLY DURING A TAKE. OFF: IF YOU HEAR IT ANOTHER WAY (A MIXER).",
    "ONE: YOUR SYNTH GOES ONTO THE TRACK YOU CHOOSE. TWO: LEFT ONTO IT AND RIGHT ONTO ITS PARTNER (1+2 OR 3+4), FOR A STEREO SYNTH OR TWO SOURCES AT ONCE, LIKE THE PORTA ONE.",
    "ARMS: A GETS THE TRACK READY AND THE TAPE WAITS. PLAY AND IT RECORDS FROM YOUR FIRST NOTE. A OR B ENDS THE TAKE AND THE TAPE GOES BACK TO ITS START, SO B PLAYS IT. RECORDS NOW: A STARTS RECORDING STRAIGHT AWAY.",
    "HOW LOUD THE FIRST SOUND HAS TO BE TO START AN ARMED TAKE. PLAY QUIETLY AND WATCH THE IN METER BELOW: SET THIS JUST ABOVE THE HISS WHEN NOTHING PLAYS.",
    "A TAKE STARTED BY A SOUND ENDS BY ITSELF AFTER THIS LONG WITH NOTHING PLAYED, AND THE QUIET TAIL IS TRIMMED OFF. NEVER: ONLY A OR B ENDS IT (BEST FOR SLOW DRONES AND LONG GAPS).",
    "A CLICK IN YOUR HEADPHONES TO PLAY TO, NEVER RECORDED. WHILE ARMED: IT COUNTS YOU IN AND KEEPS TIME THROUGH THE TAKE. ALWAYS: WHENEVER THE TAPE PLAYS TOO. THE DECK SHOWS THE TEMPO WHILE IT IS ON.",
    "HOW FAST THE CLICK GOES, IN BEATS A MINUTE. HOLD LEFT/RIGHT TO MOVE QUICKLY.",
    "HOW LONG SOUND TAKES TO GO OUT AND COME BACK IN. TAKES ARE MOVED BACK BY THIS MUCH SO THEY LINE UP. LEFT/RIGHT NUDGES IT IF TAKES FEEL EARLY OR LATE.",
    "PATCH A CABLE FROM THE ADAPTER'S OUTPUT TO ITS INPUT, TURN THE VOLUME UP, THEN PRESS A. FERRIC CLICKS SIX TIMES AND LISTENS FOR THEM, SO TAKES LAND EXACTLY IN TIME. ONCE IS ENOUGH.",
    "IN ADD-ON MODE (Y ON THE DECK), EACH PASS OF A LOOP KEEPS THIS MUCH OF WHAT WAS THERE. BELOW 100% THE OLD LAYERS SLOWLY FADE AWAY, LIKE A TAPE DELAY.",
    "REAL: THE TAPE TAKES A MOMENT TO GET UP TO SPEED AND TO STOP. INSTANT: NO WIND-UP.",
    "WHERE THE SOUND GOES: THE USB ADAPTER OR THE BRICK'S OWN JACK.",
    "THE OVERALL VOLUME.",
    "HOW MUCH ROOM EACH TAPE HAS. LONGER TAPES USE MORE MEMORY. TAKES EFFECT THE NEXT TIME FERRIC OPENS.",
    "PUT WAV OR AIFF FILES IN THE BRING-IN FOLDER (YOUR TAPED OUTPUT AND MIXDOWNS ARE LISTED TOO). LEFT/RIGHT CHOOSES ONE, A LAYS IT ON THE TRACK CHOSEN ON THE DECK, FROM WHERE THE TAPE IS. X ON THE DECK UNDOES IT.",
    "PRESS A: A SCAN-ME CODE FOR YOUR IPAD OR PHONE ON THE SAME WI-FI. DOWNLOAD YOUR MIXDOWNS, TAPED OUTPUT AND EACH TAPE'S TRACKS (WAV). ONLY OPEN WHILE THAT SCREEN IS UP. X THEN X AGAIN: THE PAGE CAN SEND A WAV OR AIFF TO THE BRICK AS A NEW TAPE.",
    "PRESS A: THE SCREEN GOES DARK AND THE BUTTONS LOCK, SO A LONG TAKE IN A BAG OR POCKET IS SAFE. EVERYTHING KEEPS RUNNING. HOLD L1 + R1 TOGETHER TO WAKE IT.",
    "HOW FERRIC LOOKS: PORTA ONE (CHARCOAL), PORTASTUDIO (CREAM), CYANOTYPE (BLUEPRINT BLUE) OR OXIDE (AMBER GLOW). LEFT/RIGHT CHANGES IT AT ONCE AND FERRIC REMEMBERS.",
    "PRESS A FOR THE ONE-PAGE GUIDE TO THE BUTTONS.",
    "PRESS A TWICE TO CLOSE FERRIC. YOUR TAPE IS SAVED FIRST. (HOLDING MENU FOR A SECOND DOES THE SAME.)",
    "PRESS A (OR LEFT/RIGHT) TO SHOW OR HIDE THE RARELY NEEDED SETTINGS: LATENCY, TAPE MOTOR AND LONGEST TAPE.",
};
static int setup_row = S_INPUTS, setup_pos;   /* setup_row: which setting; setup_pos: where it sits on the screen */
/* grouped: recording, timing, the tape, the sound out, FERRIC itself */
static const int SETUP_ORDER[S_COUNT] = { S_INPUTS, S_GAIN, S_MONITOR, S_RECORD, S_TRIGGER, S_SILENCE,
                                          S_CLICK, S_TEMPO, S_MEASURE,
                                          S_KEEP, S_IMPORT, S_SEND, S_ADVANCED, S_LATENCY, S_MOTOR, S_LONGEST,
                                          S_OUTPUT, S_LEVEL,
                                          S_POCKET, S_LOOK, S_GUIDE, S_QUIT };
/* the rarely used settings stay folded away behind ADVANCED until you open it */
static int adv_open;
static int setup_is_adv(int r) { return r == S_LATENCY || r == S_MOTOR || r == S_LONGEST; }
static int setup_vis[S_COUNT], setup_nvis;   /* the rows on show, in order (indexes into SETUP_ORDER) */
static void setup_rebuild(void)
{
    setup_nvis = 0;
    for (int i = 0; i < S_COUNT; i++) if (adv_open || !setup_is_adv(SETUP_ORDER[i])) setup_vis[setup_nvis++] = i;
}
static int setup_gap_before(int pos) { int r = SETUP_ORDER[setup_vis[pos]]; return pos > 0 && (r == S_CLICK || r == S_KEEP || r == S_OUTPUT || r == S_POCKET); }
static long cur_latency;
static char wavs[64][64];
static int nwavs, wav_sel;
static void scan_wavs(void) { nwavs = store_list_wavs(wavs, 64); if (wav_sel >= nwavs) wav_sel = nwavs > 0 ? nwavs - 1 : 0; }
static int latency_guessed;

static void setup_value(int i, char *o, int n)
{
    switch (i) {
    case S_GAIN: snprintf(o, (size_t)n, "%+.0f DB", in_gain_db); break;
    case S_MONITOR: snprintf(o, (size_t)n, "%s", monitor == MON_ALWAYS ? "ALWAYS" : monitor == MON_RECORDING ? "WHILE RECORDING" : "OFF"); break;
    case S_INPUTS: snprintf(o, (size_t)n, "%s", pair_in ? "TWO (LEFT + RIGHT)" : "ONE"); break;
    case S_CLICK: snprintf(o, (size_t)n, "%s", click_mode == 1 ? "WHILE ARMED" : click_mode == 2 ? "ALWAYS" : "OFF"); break;
    case S_TEMPO: snprintf(o, (size_t)n, "%.0f BPM", bpm); break;
    case S_RECORD: snprintf(o, (size_t)n, "%s", rec_wait ? "ARMS (WAITS FOR SOUND)" : "RECORDS NOW"); break;
    case S_TRIGGER: snprintf(o, (size_t)n, "%+.0f DB", trig_db); break;
    case S_SILENCE: if (silence_s > 0.f) snprintf(o, (size_t)n, "%.0f S", silence_s); else snprintf(o, (size_t)n, "NEVER"); break;
    case S_LATENCY: snprintf(o, (size_t)n, "%.1f MS (%s)", cur_latency * 1000.0 / acfg.rate, latency_guessed ? "GUESSED" : "MEASURED"); break;
    case S_MEASURE: {
        EngineView v; engine_view(&v);
        snprintf(o, (size_t)n, "%s", v.cal_state == CAL_RUNNING ? "LISTENING..." : v.cal_state == CAL_FAILED ? "NOT HEARD: PRESS A" : "PRESS A");
    } break;
    case S_KEEP: snprintf(o, (size_t)n, "%.0f%%", add_keep * 100.f); break;
    case S_MOTOR: snprintf(o, (size_t)n, "%s", motor ? "REAL" : "INSTANT"); break;
    case S_OUTPUT: { AudioStatus as; audio_status(&as); snprintf(o, (size_t)n, "%s", as.out_ok ? as.out_label : "NONE"); } break;
    case S_LEVEL: snprintf(o, (size_t)n, "%+.0f DB", level_db); break;
    case S_LONGEST: snprintf(o, (size_t)n, "%d MIN", max_minutes); break;
    case S_IMPORT: snprintf(o, (size_t)n, "%.38s", nwavs ? strchr(wavs[wav_sel], '/') + 1 : "NONE FOUND"); break;
    case S_SEND: snprintf(o, (size_t)n, "PRESS A"); break;
    case S_POCKET: snprintf(o, (size_t)n, "PRESS A"); break;
    case S_LOOK: snprintf(o, (size_t)n, "%s", LOOK_NAMES[look]); break;
    case S_ADVANCED: snprintf(o, (size_t)n, "%s", adv_open ? "SHOWN" : "HIDDEN"); break;
    case S_GUIDE: snprintf(o, (size_t)n, "PRESS A"); break;
    case S_QUIT: snprintf(o, (size_t)n, "PRESS A"); break;
    }
}

static void setup_change(int dir)
{
    switch (setup_row) {
    case S_GAIN: in_gain_db = fminf(24.f, fmaxf(-12.f, in_gain_db + dir)); engine_set_in_gain(in_gain_db); break;
    case S_MONITOR: monitor = (monitor + (dir > 0 ? 1 : 2)) % 3; engine_set_monitor(monitor); break;
    case S_INPUTS: {
        EngineView v; engine_view(&v);
        if (v.rec_track >= 0) { say("NOT WHILE RECORDING"); break; }
        pair_in = !pair_in; engine_set_pair(pair_in); engine_arm(-1);
    } break;
    case S_CLICK: click_mode = (click_mode + (dir > 0 ? 1 : 2)) % 3; engine_set_click(click_mode, bpm); break;
    case S_TEMPO: bpm = fminf(240.f, fmaxf(40.f, bpm + dir)); engine_set_click(click_mode, bpm); break;
    case S_RECORD: rec_wait = !rec_wait; if (!rec_wait) engine_arm(-1); break;
    case S_TRIGGER: trig_db = fminf(-12.f, fmaxf(-60.f, trig_db + dir * 2.f)); engine_set_trigger(trig_db); break;
    case S_SILENCE: {
        static const float S[] = { 0, 2, 3, 5, 8, 12, 20, 30 };
        int i = 0, n = (int)(sizeof(S) / sizeof(S[0]));
        while (i < n - 1 && S[i] < silence_s) i++;
        i = (i + (dir > 0 ? 1 : n - 1)) % n;
        silence_s = S[i]; engine_set_silence_stop(silence_s);
    } break;
    case S_LATENCY: trim += dir * (acfg.rate / 2000); break;   /* half a millisecond */
    case S_KEEP: add_keep = fminf(1.f, fmaxf(0.5f, add_keep + dir * 0.05f)); engine_set_add_keep(add_keep); break;
    case S_MOTOR: motor = !motor; engine_set_motor(motor); break;
    case S_OUTPUT: {
        OutChoice o[MAX_OUTS];
        int n = audio_outputs(o, MAX_OUTS);
        if (n > 0) {
            int i = audio_output_current(o, n);
            i = ((i < 0 ? 0 : i) + (dir > 0 ? 1 : n - 1)) % n;
            audio_choose_output(o[i].key);
            snprintf(out_key, sizeof(out_key), "%s", o[i].key);
        }
    } break;
    case S_LEVEL: level_db = fminf(6.f, fmaxf(-30.f, level_db + dir)); engine_set_level(level_db); break;
    case S_LOOK: look = (look + NLOOKS + dir) % NLOOKS; view_set_look(look); break;
    case S_ADVANCED: adv_open = !adv_open; setup_rebuild(); break;
    case S_LONGEST: max_minutes = max_minutes + dir * 5; if (max_minutes < 5) max_minutes = 5; if (max_minutes > 30) max_minutes = 30; say("THE NEXT TIME FERRIC OPENS"); break;
    case S_IMPORT: scan_wavs(); if (nwavs) wav_sel = (wav_sel + (dir > 0 ? 1 : nwavs - 1)) % nwavs; break;
    }
    mark();
}

/* ---------- asking before something big ---------- */
enum { C_NONE, C_BOUNCE, C_CLEAR, C_ERASE, C_PRINT, C_MIX, C_QUIT, C_RECEIVE };
static int confirm_what, confirm_btn;
static double confirm_t;
static char confirm_text[96];

static void ask(int what, int btn, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void ask(int what, int btn, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    vsnprintf(confirm_text, sizeof(confirm_text), fmt, ap);
    va_end(ap);
    confirm_what = what; confirm_btn = btn; confirm_t = clock_now();
}

static void do_confirmed(void)
{
    int w = confirm_what;
    confirm_what = C_NONE;
    if (w == C_BOUNCE) {
        if (engine_bounce(sel)) say("BOUNCED ONTO TRACK %d (X TO UNDO)", sel + 1);
        else say("NOTHING ELSE IS PLAYING TO BOUNCE");
    } else if (w == C_PRINT) {
        if (engine_bench_print(sel)) say("PRINTED ONTO TRACK %d (X ON THE DECK TO UNDO)", sel + 1);
        else say("NOTHING TO PRINT");
    } else if (w == C_CLEAR) {
        engine_clear(sel);
        say("TRACK %d CLEARED (X ON THE DECK TO UNDO)", sel + 1);
    } else if (w == C_QUIT) {
        running = 0;
    } else if (w == C_RECEIVE) {
        if (send_open && send_on()) { send_receive_set(1, upload_ok); recv_msg[0] = 0; say("RECEIVING IS ON: THE PAGE CAN SEND FILES (X TURNS IT OFF)"); }
    } else if (w == C_MIX && shelf_sel < shelf_n) {
        if (!load_tape(shelf_list[shelf_sel].id)) { say("CAN'T READ THAT TAPE"); return; }
        save_now();
        export_after_save = 1;
        say("%s IS IN THE DECK, MIXING IT DOWN...", cur.name);
    } else if (w == C_ERASE && shelf_sel < shelf_n) {
        int id = shelf_list[shelf_sel].id;
        char nm[32]; snprintf(nm, sizeof(nm), "%s", shelf_list[shelf_sel].name);
        if (id == cur.id) {
            store_wait();
            store_erase(id);
            cur.id = 0;
            new_tape();
        } else store_erase(id);
        refresh_shelf();
        say("%s IS IN THE ERASED FOLDER", nm);
    }
}

/* ---------- taping what you hear ---------- */
static FILE *orf;
static long or_frames;
static double or_hdr_t;
static void or_header(void)
{
    unsigned bytes = (unsigned)(or_frames * 4);
    unsigned char h[44] = { 'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0, 0,0,0,0, 0,0,0,0, 4,0, 16,0, 'd','a','t','a', 0,0,0,0 };
    unsigned v[4] = { 36 + bytes, (unsigned)acfg.rate, (unsigned)acfg.rate * 4, bytes };
    int at[4] = { 4, 24, 28, 40 };
    for (int k = 0; k < 4; k++) for (int b = 0; b < 4; b++) h[at[k] + b] = (unsigned char)(v[k] >> (8 * b));
    long here = ftell(orf);
    fseek(orf, 0, SEEK_SET);
    fwrite(h, 1, 44, orf);
    fseek(orf, here > 44 ? here : 44, SEEK_SET);
}
static void or_drain(void)
{
    static int16_t buf[2 * 4096];
    int n;
    while (orf && (n = engine_outrec_take(buf, 4096)) > 0) { fwrite(buf, 4, (size_t)n, orf); or_frames += n; }
}
static void outrec_toggle(void)
{
    if (orf) {
        engine_outrec(0);
        or_drain();
        or_header();
        fclose(orf); orf = NULL;
        say("TAPED %.0f S TO MIXDOWNS/ (BRING IT IN FROM SETUP)", (double)or_frames / acfg.rate);
        nlog("taped the output: %ld frames", or_frames);
        return;
    }
    char nm[32], path[128];
    snprintf(nm, sizeof(nm), "%s", cur.name);
    for (char *p = nm; *p; p++) if (*p == ' ') *p = '-';
    for (int i = 1; i < 1000; i++) {
        snprintf(path, sizeof(path), "mixdowns/live-%04d-%s-%d.wav", cur.id, nm, i);
        FILE *t = fopen(path, "rb");
        if (!t) break;
        fclose(t);
    }
    orf = fopen(path, "wb");
    if (!orf) { say("CAN'T WRITE TO THE CARD"); return; }
    or_frames = 0;
    or_header();
    or_hdr_t = 0;
    engine_outrec(1);
    say("TAPING WHAT YOU HEAR (START AGAIN TO STOP)");
}

/* ---------- the shelf's extras ---------- */
enum { M_COPY, M_MIX, M_OLDNAME, M_UNERASE, M_SORT, M_COUNT };
static const char *MENU_ITEMS[M_COUNT] = { "COPY THIS TAPE", "MIX IT DOWN TO A WAV", "THE OLD NAME BACK", "BRING BACK THE LAST ERASED", "SORT: NEWEST / LAST PLAYED" };
static int menu_open, menu_row;
static int name_undo_id;
static unsigned name_undo_seed;
static int copy_pending, select_id;
static float *pvbuf;
#define PV_SECS 20
static int previewing;
static double a_down_t;
static int a_on_shelf;

static void shelf_select_id(int id) { for (int i = 0; i < shelf_n; i++) if (shelf_list[i].id == id) shelf_sel = i; }

static void rename_tape(TapeInfo *t, unsigned seed)
{
    t->seed = seed;
    store_name(t->seed, t->name, sizeof(t->name));
    if (t->id == cur.id) { cur.seed = t->seed; snprintf(cur.name, sizeof(cur.name), "%s", t->name); save_now(); }
    else store_save(t, 0);
}

static void menu_do(int m)
{
    menu_open = 0;
    if (shelf_sel >= shelf_n && m != M_UNERASE && m != M_SORT) return;
    TapeInfo *t = &shelf_list[shelf_sel];
    switch (m) {
    case M_COPY:
        if (t->id == cur.id) save_now();
        { TapeInfo made; if (store_copy(t, &made)) { copy_pending = 1; select_id = made.id; say("COPYING %s...", t->name); } else say("CAN'T WRITE TO THE CARD"); }
        break;
    case M_MIX:
        if (!t->used) { say("NOTHING ON THIS TAPE YET"); break; }
        if (t->id != cur.id) { ask(C_MIX, B_A, "THIS PUTS %s IN THE DECK. A AGAIN TO MIX IT", t->name); break; }
        save_now();
        export_after_save = 1;
        say("MIXING DOWN %s...", cur.name);
        break;
    case M_OLDNAME:
        for (int i = 0; i < shelf_n; i++) if (shelf_list[i].id == name_undo_id) {
            unsigned s = shelf_list[i].seed;
            rename_tape(&shelf_list[i], name_undo_seed);
            name_undo_seed = s;   /* again swaps back */
            shelf_sel = i;
            say("NAMED %s AGAIN", shelf_list[i].name);
            return;
        }
        say("NO NAME TO GO BACK TO");
        break;
    case M_UNERASE: {
        int id = store_unerase();
        if (!id) { say("NOTHING IN THE ERASED FOLDER"); break; }
        refresh_shelf(); shelf_select_id(id);
        say("%s IS BACK ON THE SHELF", shelf_list[shelf_sel].name);
    } break;
    case M_SORT: {
        int id = shelf_sel < shelf_n ? shelf_list[shelf_sel].id : 0;
        shelf_sort = !shelf_sort; mark();
        refresh_shelf(); shelf_select_id(id);
        say(shelf_sort ? "LAST PLAYED FIRST" : "NEWEST FIRST");
    } break;
    }
}

static void preview_stop(void) { if (previewing) { engine_preview(NULL, 0); previewing = 0; } }
static void preview_start(void)
{
    if (shelf_sel >= shelf_n) return;
    const TapeInfo *t = &shelf_list[shelf_sel];
    EngineView v; engine_view(&v);
    if (t->id == cur.id) { say("IT'S IN THE DECK: B PLAYS IT"); return; }
    if (!t->used) { say("NOTHING ON THIS TAPE YET"); return; }
    if (v.rec_track >= 0) { say("RECORDING: NO QUICK LISTEN NOW"); return; }
    if (!pvbuf) pvbuf = malloc(sizeof(float) * 2 * (size_t)acfg.rate * PV_SECS);
    if (!pvbuf) return;
    engine_preview(NULL, 0);
    long n = store_preview(t, pvbuf, (long)acfg.rate * PV_SECS);
    if (n <= 0) { say("CAN'T READ THAT TAPE"); return; }
    if (v.playing) engine_stop();
    engine_preview(pvbuf, n);
    previewing = 1;
}

/* ---------- what the buttons do ---------- */
static int shuttling;
static double menu_t;

static double rate_d(void) { return (double)acfg.rate; }

static void jump(int dir)
{
    EngineView v; engine_view(&v);
    double marks[5]; int n = 0;
    marks[n++] = 0;
    if (zero_pos > 0) marks[n++] = zero_pos;
    if (v.loop_stage >= 1) marks[n++] = (double)v.loop_in;
    if (v.loop_stage == 2) marks[n++] = (double)v.loop_out;
    marks[n++] = (double)v.len;
    double best = dir < 0 ? 0 : v.pos;
    if (dir < 0) { for (int i = 0; i < n; i++) if (marks[i] < v.pos - 0.4 * rate_d() && marks[i] > best) best = marks[i]; }
    else { best = -1; for (int i = 0; i < n; i++) if (marks[i] > v.pos + 0.05 * rate_d() && (best < 0 || marks[i] < best)) best = marks[i]; if (best < 0) return; }
    engine_locate(best);
}

static const char *HANDLES[3] = { "START", "END", "SPLICE" };

/* a track, or the pair it records with when INPUTS is TWO */
static const char *trk_name(int t)
{
    static char b[2][32]; static int k;
    k ^= 1;
    if (pair_in) { int a = t < (t ^ 1) ? t : t ^ 1; snprintf(b[k], sizeof(b[k]), "TRACKS %d+%d", a + 1, a + 2); }
    else snprintf(b[k], sizeof(b[k]), "TRACK %d", t + 1);
    return b[k];
}

/* the deck's TAPE TOOLS (SELECT) */
enum { D_MUTE, D_ZERO, D_RTZ, D_COPY, D_CUT, D_PASTE, D_CLEAR, D_WREV, D_WSPD, D_DICE, D_WNORM, D_GUIDE, D_COUNT };
static char dmenu_items[D_COUNT][48];
/* the whole tape at once: every track with something on it goes on the bench for the whole length,
 * so speed and direction change together and it all stays in step. Nothing on the tape is touched. */
static const float WT_SPEEDS[4] = { 0.f, -12.f, -24.f, 12.f };
static const char *const WT_SPEED_NAMES[4] = { "1", "1/2", "1/4", "2" };
static uint32_t dice_rng;
static unsigned dice_pick(unsigned n)
{
    if (!dice_rng) dice_rng = (uint32_t)time(NULL) * 2654435761u | 1u;
    dice_rng ^= dice_rng << 13; dice_rng ^= dice_rng >> 17; dice_rng ^= dice_rng << 5;
    return (dice_rng >> 8) % n;
}
static int wt_first(const EngineView *v) { for (int t = 0; t < NTRK; t++) if (v->used[t]) return t; return -1; }
static void wt_state(const EngineView *v, int *rev, int *spd)
{
    *rev = 0; *spd = 0;
    int t = wt_first(v);
    if (t < 0) return;
    BenchSet b; engine_bench_get(t, &b);
    if (!b.on) return;
    *rev = b.rev == 1;
    for (int k = 0; k < 4; k++) if (b.semi == WT_SPEEDS[k]) *spd = k;
}
static void wt_apply(const EngineView *v, int rev, int spd)
{
    for (int t = 0; t < NTRK; t++) {
        if (!v->used[t]) continue;
        BenchSet b; memset(&b, 0, sizeof(b));
        if (rev || spd) { b.on = 1; b.rev = rev; b.in = 0; b.out = v->len; b.semi = WT_SPEEDS[spd]; }
        engine_bench_set(t, &b);
    }
}
static void dice_roll(const EngineView *v)
{
    static const float semis[] = { -24.f, -12.f, -7.f, -5.f, 0.f, 0.f, 5.f, 7.f, 12.f };
    int any = 0;
    for (int t = 0; t < NTRK; t++) {
        if (!v->used[t]) continue;
        unsigned r = dice_pick(100);
        BenchSet b; memset(&b, 0, sizeof(b));
        b.on = 1; b.in = 0; b.out = v->len;
        b.rev = r < 50 ? 0 : r < 85 ? 1 : 2;
        b.semi = semis[dice_pick(sizeof(semis) / sizeof(semis[0]))];
        if (b.rev == 0 && b.semi == 0.f) b.rev = 1;   /* the dice always change something */
        engine_bench_set(t, &b);
        any = 1;
    }
    if (!any) say("RECORD SOMETHING FIRST: THE DICE NEED A TAPE TO ROLL ON");
    else say("DICE ROLLED: EVERY TRACK GOT A NEW SPEED AND DIRECTION (ROLL AGAIN, OR BACK TO NORMAL)");
}

static void dmenu_labels(void)
{
    EngineView v; engine_view(&v);
    snprintf(dmenu_items[D_MUTE], 48, "%s TRACK %d", v.mute[sel] ? "UNMUTE" : "MUTE", sel + 1);
    snprintf(dmenu_items[D_ZERO], 48, "SET THE ZERO HERE");
    snprintf(dmenu_items[D_RTZ], 48, "BACK TO THE ZERO");
    snprintf(dmenu_items[D_COPY], 48, "COPY THE LOOP ON TRACK %d", sel + 1);
    snprintf(dmenu_items[D_CUT], 48, "CUT THE LOOP FROM TRACK %d", sel + 1);
    snprintf(dmenu_items[D_PASTE], 48, "PASTE ONTO TRACK %d HERE", sel + 1);
    snprintf(dmenu_items[D_CLEAR], 48, "CLEAR TRACK %d...", sel + 1);
    int wr, ws; wt_state(&v, &wr, &ws);
    snprintf(dmenu_items[D_WREV], 48, "WHOLE TAPE: PLAY %s", wr ? "FORWARDS" : "BACKWARDS");
    snprintf(dmenu_items[D_WSPD], 48, "WHOLE TAPE SPEED: X%s (NEXT)", WT_SPEED_NAMES[ws]);
    snprintf(dmenu_items[D_DICE], 48, "ROLL THE DICE");
    snprintf(dmenu_items[D_WNORM], 48, "WHOLE TAPE BACK TO NORMAL");
    snprintf(dmenu_items[D_GUIDE], 48, "WHAT THE BUTTONS DO");
}
static void dmenu_do(int m)
{
    EngineView v; engine_view(&v);
    double r = rate_d();
    switch (m) {
    case D_MUTE: engine_set_mute(sel, !v.mute[sel]); say("TRACK %d %s", sel + 1, v.mute[sel] ? "ON" : "MUTED"); break;
    case D_ZERO: zero_pos = v.pos; say("ZERO AT %d:%04.1f. L1 JUMPS BACK TO IT", (int)(v.pos / r) / 60, fmod(v.pos / r, 60.0)); break;
    case D_RTZ:
        if (zero_pos < 0) { say("NO ZERO YET: SET THE ZERO HERE FIRST"); break; }
        engine_locate(zero_pos); say("BACK TO THE ZERO");
        break;
    case D_COPY: case D_CUT: {
        if (v.loop_stage != 2) { say("SET A LOOP FIRST (START, THEN START AGAIN): IT MARKS WHAT TO %s", m == D_COPY ? "COPY" : "CUT"); break; }
        if (!v.used[sel]) { say("TRACK %d IS EMPTY", sel + 1); break; }
        long n = m == D_COPY ? engine_copy(sel, v.loop_in, v.loop_out) : engine_cut(sel, v.loop_in, v.loop_out);
        if (n == -2) say("TRACK %d IS ON THE BENCH: TAKE IT OFF FIRST", sel + 1);
        else if (n <= 0) say("NOTHING THERE TO %s", m == D_COPY ? "COPY" : "CUT");
        else if (m == D_COPY) say("COPIED %.1f S OF TRACK %d: PASTE IT ANYWHERE, ON ANY TAPE", n / r, sel + 1);
        else say("CUT %.1f S FROM TRACK %d (X UNDOES)", n / r, sel + 1);
        nlog("%s %ld on track %d", m == D_COPY ? "copy" : "cut", n, sel + 1);
    } break;
    case D_PASTE: {
        if (!v.clip_len) { say("NOTHING COPIED YET: COPY OR CUT A LOOP FIRST"); break; }
        long n = engine_paste(sel, (long)v.pos);
        if (n == -2) say("TRACK %d IS ON THE BENCH: TAKE IT OFF FIRST", sel + 1);
        else if (n > 0) say("PASTED %.1f S %sTRACK %d (X UNDOES)", n / r, rec_mode == MODE_ADD ? "ON TOP OF " : "ONTO ", sel + 1);
        nlog("paste %ld on track %d", n, sel + 1);
    } break;
    case D_CLEAR:
        if (!v.used[sel]) { say("TRACK %d IS ALREADY EMPTY", sel + 1); break; }
        ask(C_CLEAR, B_A, "CLEAR TRACK %d? A AGAIN (X ON THE DECK UNDOES)", sel + 1);
        break;
    case D_WREV: case D_WSPD: case D_DICE: case D_WNORM: {
        if (wt_first(&v) < 0) { say("RECORD SOMETHING FIRST"); break; }
        if (v.len < acfg.rate / 20) { say("THE TAPE IS TOO SHORT FOR THAT"); break; }
        int wr, ws; wt_state(&v, &wr, &ws);
        if (m == D_WREV) { wr = !wr; wt_apply(&v, wr, ws); say(wr ? "THE WHOLE TAPE PLAYS BACKWARDS (NOTHING ON IT IS CHANGED)" : "THE WHOLE TAPE PLAYS FORWARDS"); }
        else if (m == D_WSPD) { ws = (ws + 1) % 4; wt_apply(&v, wr, ws); say("THE WHOLE TAPE AT SPEED X%s", WT_SPEED_NAMES[ws]); }
        else if (m == D_DICE) dice_roll(&v);
        else { wt_apply(&v, 0, 0); say("THE WHOLE TAPE IS BACK TO NORMAL"); }
        nlog("whole tape: menu %d", m);
    } break;
    case D_GUIDE: guide_open = 1; guide_page = 0; break;
    }
}

static void fx_changed(void) { engine_fx_set(&fxp); mark(); }

/* a track onto the bench: the deck loop if there is one, otherwise 2 s around the tape */
static void bench_toggle(const EngineView *v)
{
    BenchSet b; engine_bench_get(sel, &b);
    if (b.on) { b.on = 0; engine_bench_set(sel, &b); say("TRACK %d PLAYS THE TAPE AGAIN (A: BACK ON THE BENCH)", sel + 1); return; }
    if (!v->used[sel]) { say("RECORD SOMETHING ON TRACK %d FIRST", sel + 1); return; }
    if (b.out - b.in <= acfg.rate / 20) {
        if (v->loop_stage == 2) { b.in = v->loop_in; b.out = v->loop_out; }
        else { b.in = (long)v->pos - acfg.rate; if (b.in < 0) b.in = 0; b.out = b.in + 2L * acfg.rate; }
        b.shift = 0; b.semi = 0; b.rev = 0;
    }
    b.on = 1;
    engine_bench_set(sel, &b);
    say("TRACK %d IS ON THE BENCH", sel + 1);
}

static void bench_move(int dir, double held_for)
{
    BenchSet b; engine_bench_get(sel, &b);
    if (!b.on) { say("A FIRST: PUT TRACK %d ON THE BENCH", sel + 1); return; }
    long step = (long)(acfg.rate * (held_for < 1.0 ? 0.01 : held_for < 2.0 ? 0.05 : 0.2)) * dir;
    if (bench_handle == 0) b.in += step;
    else if (bench_handle == 1) b.out += step;
    else b.shift += step;
    engine_bench_set(sel, &b);
}

/* ---------- QUICK mode (SELECT + START): four tracks, three buttons ----------
 * A records on the next empty track, B plays or stops, X undoes, and it all saves itself on a tape
 * named QUICK. The same two buttons together go back to full FERRIC, on the tape and screen you left. */
static int quick;                        /* the stripped-down screen is up */
static int quick_taken;                  /* tracks recorded here (a very quiet take still counts as taken) */
static int quick_back_id, quick_back_tab;
static long quick_take_from;             /* where the take began: the tape goes back there when it ends */
static long quick_rewind = -1;
static int switch_want;                  /* SELECT + START came: change over as soon as no take is running */
static double switch_t;
static int loop_snap_ok, loop_snap_stage, loop_snap_on;   /* the deck loop as it was just before START (so a chord can take START back) */
static long loop_snap_in, loop_snap_out;
static double loop_snap_t;
static int deferred[B_COUNT];            /* SELECT, and START on FX and WEATHER, act when they come back up */

static int quick_next(const EngineView *v)
{
    for (int t = 0; t < NTRK; t++) if (!v->used[t] && !((quick_taken >> t) & 1) && !v->bench_on[t]) return t;
    return -1;
}

/* the QUICK tape to carry on with (fresh: a new one), or a new one if there isn't room left on any */
static void quick_tape(int fresh)
{
    refresh_shelf();
    int best = -1, n = 0;
    long bt = -1;
    for (int i = 0; i < shelf_n; i++) {
        if (strncmp(shelf_list[i].name, "QUICK", 5) != 0) continue;
        n++;
        if (!fresh && shelf_list[i].used != (1 << NTRK) - 1 && shelf_list[i].created >= bt) { bt = shelf_list[i].created; best = shelf_list[i].id; }
    }
    if (best > 0 && load_tape(best)) return;
    new_tape();
    if (n) snprintf(cur.name, sizeof(cur.name), "QUICK %d", n + 1);
    else snprintf(cur.name, sizeof(cur.name), "QUICK");
    pending_meta = 1;
}

static void quick_enter(void)
{
    preview_stop();
    menu_open = dmenu_open = guide_open = 0; confirm_what = C_NONE;
    quick_back_id = cur.id; quick_back_tab = tab;
    EngineView v; engine_view(&v);
    if (v.armed >= 0) engine_arm(-1);
    engine_stop();
    tab = TAB_DECK;
    quick_tape(0);
    quick = 1; quick_taken = 0; quick_rewind = -1;
    say("QUICK: A RECORDS, B PLAYS, X UNDOES (MENU: HELP)");
    nlog("quick mode on: tape %d '%s'", cur.id, cur.name);
}

static void quick_leave(void)
{
    guide_open = 0;
    quick = 0; quick_rewind = -1;
    if (!(quick_back_id > 0 && load_tape(quick_back_id))) new_tape();
    tab = quick_back_tab;
    if (tab == TAB_SHELF) refresh_shelf();
    if (tab == TAB_SETUP) scan_wavs();
    say("FULL FERRIC: %s", cur.name);
    nlog("quick mode off: back to tape %d '%s'", cur.id, cur.name);
    mark();
}

/* SELECT and START are both down. Whatever the first of them did alone is taken back, then the modes swap
 * (waiting for a take to finish first, so nothing recorded is lost). */
static void chord(double now)
{
    if (loop_snap_ok && now - loop_snap_t < 0.6) engine_loop_restore(loop_snap_stage, loop_snap_on, loop_snap_in, loop_snap_out);
    loop_snap_ok = 0;
    menu_open = dmenu_open = 0;
    confirm_what = C_NONE;
    deferred[B_SELECT] = deferred[B_START] = 0;
    swallow[B_SELECT] = swallow[B_START] = 1;
    if (switch_want) return;
    switch_want = 1; switch_t = now;
    EngineView v; engine_view(&v);
    if (v.rec_track >= 0) engine_finish_take();
}

static void quick_press(int b)
{
    EngineView v; engine_view(&v);
    switch (b) {
    case B_A:
        if (v.rec_track >= 0) {   /* ends the take: the tape stops and goes back to where it began */
            engine_stop(); quick_rewind = quick_take_from;
            say("TRACK %d KEPT: B PLAYS IT BACK", v.rec_track + 1);
            break;
        }
        {
            int t = quick_next(&v);
            if (t < 0) { say("ALL FOUR TRACKS ARE USED: Y FOR A NEW QUICK TAPE"); break; }
            AudioStatus as; audio_status(&as);
            quick_take_from = (long)v.pos; quick_rewind = -1;
            engine_punch(t);
            EngineView w; engine_view(&w);
            if (w.rec_track != t) { say("CAN'T RECORD RIGHT NOW"); break; }
            quick_taken |= 1 << t;
            say(as.in_ok ? "RECORDING TRACK %d (A ENDS THE TAKE)" : "NO INPUT, SO IT'S SILENCE: IS THE ADAPTER IN? (TRACK %d)", t + 1);
            nlog("quick: recording on track %d at %.2f s", t + 1, v.pos / acfg.rate);
        }
        break;
    case B_B:
        if (v.rec_track >= 0) { engine_stop(); quick_rewind = quick_take_from; say("TRACK %d KEPT: B PLAYS IT BACK", v.rec_track + 1); }
        else if (v.playing) engine_stop();
        else { quick_rewind = -1; engine_play(); }
        break;
    case B_X:
        if (v.rec_track >= 0) { say("A ENDS THE TAKE FIRST"); break; }
        if (!v.can_undo) { say("NOTHING TO UNDO YET"); break; }
        engine_undo();
        {
            EngineView w; engine_view(&w);
            if (w.undo_track >= 0) { if (w.undo_is_redo) quick_taken &= ~(1 << w.undo_track); else quick_taken |= 1 << w.undo_track; }
            say("%s %s ON TRACK %d", w.undo_is_redo ? "UNDONE:" : "REDONE:", w.undo_what, w.undo_track + 1);
        }
        break;
    case B_Y:
        if (v.rec_track >= 0) { say("A ENDS THE TAKE FIRST"); break; }
        if (tape_empty()) { say("THIS QUICK TAPE IS STILL BLANK"); break; }
        quick_tape(1); quick_taken = 0;
        say("A NEW QUICK TAPE: %s", cur.name);
        break;
    default: break;
    }
}


static void repeatable(int b)
{
    if (quick) return;
    EngineView v; engine_view(&v);
    if (tab == TAB_BENCH) {
        if (b == B_LEFT || b == B_RIGHT) bench_move(b == B_RIGHT ? 1 : -1, clock_now() - held_t[b]);
        if (b == B_UP || b == B_DOWN) {
            BenchSet s; engine_bench_get(sel, &s);
            if (!s.on) { say("A FIRST: PUT TRACK %d ON THE BENCH", sel + 1); return; }
            s.semi += b == B_UP ? 0.25f : -0.25f;
            engine_bench_set(sel, &s);
            engine_bench_get(sel, &s);
            say("SPEED X%.2f (%+.2f SEMITONES)", powf(2.f, s.semi / 12.f), s.semi);
        }
        return;
    }
    if (tab == TAB_WEATHER && (b == B_LEFT || b == B_RIGHT)) {
        wx.amt[wx_row] = fminf(1.f, fmaxf(0.f, wx.amt[wx_row] + (b == B_RIGHT ? 0.02f : -0.02f)));
        if (!wx.on && b == B_RIGHT) { wx.on = 1; say("THE WEATHER IS ON (A: CALM)"); }
        mark();
        return;
    }
    if (tab == TAB_FX && (b == B_UP || b == B_DOWN)) {
        float *k = held[B_Y] ? &fxp.k2[fx_sel] : &fxp.k1[fx_sel];
        *k = fminf(1.f, fmaxf(0.f, *k + (b == B_UP ? 0.02f : -0.02f)));
        fx_changed();
        return;
    }
    if (tab == TAB_DECK || tab == TAB_MIXER) {
        if (b == B_UP || b == B_DOWN) {
            float nv = v.vol[sel] + (b == B_UP ? 0.025f : -0.025f);
            nv = nv < 0.f ? 0.f : nv > 1.25f ? 1.25f : nv;
            engine_set_vol(sel, nv);
            if (tab == TAB_DECK) {
                if (nv < 0.001f) say("TRACK %d LEVEL OFF", sel + 1);
                else say("TRACK %d LEVEL %+.1f DB", sel + 1, 20.f * log10f(nv));
            }
        }
        if (tab == TAB_MIXER && held[B_Y] && (b == B_LEFT || b == B_RIGHT)) {
            y_used = 1;
            if (mix_knob == 0) {
                float p = v.pan[sel] + (b == B_RIGHT ? 0.05f : -0.05f);
                if (fabsf(p) < 0.026f) p = 0.f;
                engine_set_pan(sel, p);
            } else {
                float lo = v.eq_lo[sel], hi = v.eq_hi[sel], d = b == B_RIGHT ? 1.f : -1.f;
                if (mix_knob == 1) hi = fminf(12.f, fmaxf(-12.f, hi + d)); else lo = fminf(12.f, fmaxf(-12.f, lo + d));
                engine_set_eq(sel, lo, hi);
                say("TRACK %d %s %+.0f DB", sel + 1, mix_knob == 1 ? "HIGH" : "LOW", mix_knob == 1 ? hi : lo);
                mark();
            }
        }
    } else if (tab == TAB_SETUP && (b == B_LEFT || b == B_RIGHT) &&
               (setup_row == S_GAIN || setup_row == S_TRIGGER || setup_row == S_TEMPO || setup_row == S_LATENCY || setup_row == S_KEEP || setup_row == S_LEVEL)) setup_change(b == B_RIGHT ? 1 : -1);
}

static void tab_press(int b, double now)
{
    EngineView v; engine_view(&v);
    switch (tab) {
    case TAB_DECK:
        switch (b) {
        case B_LEFT: case B_RIGHT:
            sel = (sel + (b == B_RIGHT ? 1 : NTRK - 1)) % NTRK; mark();
            if (v.armed >= 0) {   /* the arm goes with the chosen track */
                if (v.bench_on[sel] || (pair_in && v.bench_on[sel ^ 1])) { engine_arm(-1); say("TRACK %d IS ON THE BENCH: NOT ARMED", sel + 1); }
                else { engine_arm(sel); say("%s ARMED", trk_name(sel)); }
            }
            break;
        case B_UP: case B_DOWN: repeatable(b); break;
        case B_A: {
            AudioStatus as; audio_status(&as);
            if (v.rec_track >= 0 && (v.rec_track == sel || v.rec_track2 == sel)) {
                engine_finish_take();
                say(v.loop_on || !rec_wait ? "%s: TAKE KEPT" : "%s: TAKE KEPT. B PLAYS IT BACK", trk_name(v.rec_track));
                nlog("take done on track %d at %.2f s", sel + 1, v.pos / acfg.rate);
                break;
            }
            if (v.bench_on[sel] || (pair_in && v.bench_on[sel ^ 1])) { say("TRACK %d IS ON THE BENCH: PRINT IT OR TAKE IT OFF THERE", (v.bench_on[sel] ? sel : sel ^ 1) + 1); break; }
            if (rec_wait && as.in_ok && v.rec_track < 0) {
                if (v.armed == sel) { engine_arm(-1); say("%s NOT ARMED", trk_name(sel)); }
                else { engine_arm(sel); say("%s ARMED: YOUR FIRST NOTE STARTS THE TAKE", trk_name(sel)); }
                nlog("%s track %d", v.armed == sel ? "disarm" : "arm", sel + 1);
                break;
            }
            if (!as.in_ok) say("NO INPUT: IS THE USB ADAPTER PLUGGED IN?");
            else if (v.rec_track < 0) say("RECORDING %s", trk_name(sel));
            engine_punch(sel);
            nlog("%s track %d at %.2f s (latency %ld)", v.rec_track == sel ? "punch out" : "punch in", sel + 1, v.pos / acfg.rate, cur_latency);
        } break;
        case B_X:
            if (!v.can_undo) { say("NOTHING TO UNDO YET"); break; }
            engine_undo();
            if (v.undo_track2 >= 0) say("%s %s ON TRACKS %d+%d", v.undo_is_redo ? "REDONE:" : "UNDONE:", v.undo_what, (v.undo_track < v.undo_track2 ? v.undo_track : v.undo_track2) + 1, (v.undo_track > v.undo_track2 ? v.undo_track : v.undo_track2) + 1);
            else say("%s %s ON TRACK %d", v.undo_is_redo ? "REDONE:" : "UNDONE:", v.undo_what, v.undo_track + 1);
            break;
        case B_Y:
            rec_mode = rec_mode == MODE_REPLACE ? MODE_ADD : MODE_REPLACE;
            engine_set_rec_mode(rec_mode);
            if (rec_mode == MODE_ADD) say("TAKES ADD ON TOP (OLD KEEPS %.0f%%)", add_keep * 100.f);
            else say("TAKES REPLACE WHAT WAS THERE");
            mark();
            break;
        case B_START:
            loop_snap_ok = 1; loop_snap_stage = v.loop_stage; loop_snap_on = v.loop_on; loop_snap_in = v.loop_in; loop_snap_out = v.loop_out; loop_snap_t = now;
            engine_loop_mark();
            engine_view(&v);
            say(v.loop_stage == 1 ? "LOOP IN: START AGAIN AT THE END" : v.loop_stage == 2 ? "LOOPING" : "LOOP OFF");
            break;
        case B_SELECT: dmenu_open = 1; dmenu_row = 0; dmenu_labels(); break;
        default: break;
        }
        break;
    case TAB_BENCH: {
        BenchSet s; engine_bench_get(sel, &s);
        switch (b) {
        case B_A: bench_toggle(&v); break;
        case B_L1: case B_R1: bench_handle = (bench_handle + (b == B_R1 ? 1 : 2)) % 3; say("LEFT/RIGHT MOVES THE %s", HANDLES[bench_handle]); break;
        case B_LEFT: case B_RIGHT: case B_UP: case B_DOWN: repeatable(b); break;
        case B_Y:
            if (!s.on) { say("A FIRST: PUT TRACK %d ON THE BENCH", sel + 1); break; }
            s.semi = s.semi == 0.f ? -12.f : s.semi == -12.f ? 12.f : 0.f;
            engine_bench_set(sel, &s);
            say("SPEED X%s", s.semi == -12.f ? "1/2" : s.semi == 12.f ? "2" : "1");
            break;
        case B_X:
            if (!s.on) { say("A FIRST: PUT TRACK %d ON THE BENCH", sel + 1); break; }
            s.rev = (s.rev + 1) % 3; engine_bench_set(sel, &s);
            say(s.rev == 2 ? "GRAINS: SCATTERED ROUND THE LOOP" : s.rev ? "BACKWARDS" : "FORWARDS");
            break;
        case B_START:
            if (!s.on) { say("NOTHING ON THE BENCH TO PRINT"); break; }
            ask(C_PRINT, B_START, v.loop_stage == 2 ? "PRINT TRACK %d INTO THE DECK LOOP? START AGAIN" : "PRINT TRACK %d ALONG THE TAPE? START AGAIN", sel + 1);
            break;
        case B_SELECT:
            memset(&s, 0, sizeof(s)); engine_bench_set(sel, &s);
            say("TRACK %d: BENCH CLEARED, PLAIN TAPE", sel + 1);
            break;
        default: break;
        }
    } break;
    case TAB_FX:
        switch (b) {
        case B_LEFT: fx_sel = (fx_sel + NPEDAL - 1) % NPEDAL; mark(); break;
        case B_RIGHT: fx_sel = (fx_sel + 1) % NPEDAL; mark(); break;
        case B_UP: case B_DOWN: repeatable(b); break;
        case B_A: fxp.on[fx_sel] = !fxp.on[fx_sel]; fx_changed(); say("%s %s", PEDAL_NAMES[fx_sel], fxp.on[fx_sel] ? "ON" : "OFF"); break;
        case B_X:
            fxp.freeze = !fxp.freeze;
            if (fxp.freeze) fxp.on[PD_SMEAR] = 1;
            fx_changed();
            say(fxp.freeze ? "FROZEN (X TO LET GO)" : "LET GO");
            break;
        case B_SELECT:
            fx_pre = !fx_pre; engine_set_fx_pre(fx_pre); mark();
            say(fx_pre ? "RACK BEFORE THE RECORD HEAD: TAKES GO ONTO TAPE WITH IT" : "RACK ON WHAT YOU HEAR: THE TAPE STAYS CLEAN");
            break;
        case B_START: outrec_toggle(); break;
        default: break;
        }
        break;
    case TAB_WEATHER:
        switch (b) {
        case B_UP: wx_row = (wx_row + NWX - 1) % NWX; break;
        case B_DOWN: wx_row = (wx_row + 1) % NWX; break;
        case B_LEFT: case B_RIGHT: repeatable(b); break;
        case B_A:
            wx.on = !wx.on;
            if (!wx.on) wx_calm(&wx);
            say(wx.on ? "THE WEATHER IS ON" : "CALM: EVERYTHING AS YOU SET IT");
            mark();
            break;
        case B_Y: {
            Scene s;
            wx_capture(&s, &fxp);
            int used[NTRK];
            for (int k = 0; k < NTRK; k++) used[k] = v.used[k];
            if (!wx_accident(&wx.rng, &s, used, v.len, acfg.rate, wx_last, sizeof(wx_last))) { say("NOTHING FOR AN ACCIDENT TO HAPPEN TO YET"); break; }
            wx_push();
            wx_set_scene(&s);
            say("ACCIDENT: %s", wx_last);
            nlog("accident: %s", wx_last);
        } break;
        case B_X:
            if (!wx_hn) { say("NO ACCIDENTS TO UNDO"); break; }
            wx_set_scene(&wx_hist[--wx_hn]);
            snprintf(wx_last, sizeof(wx_last), "UNDONE");
            say(wx_hn ? "UNDONE (X AGAIN FOR THE ONE BEFORE)" : "UNDONE: BACK TO BEFORE THE ACCIDENTS");
            break;
        case B_SELECT: {
            if (!wx.on) { say("THE WEATHER IS CALM: NOTHING HAS DRIFTED"); break; }
            WeatherNow now; wx_now(&wx, store_age(&cur), &now);
            Scene s; wx_capture(&s, &fxp);
            wx_keep(&wx, &now, &s);
            wx_push();
            wx_calm(&wx);
            WeatherNow calm; wx_now(&wx, store_age(&cur), &calm);
            engine_weather(&calm);
            wx_set_scene(&s);
            snprintf(wx_last, sizeof(wx_last), "KEPT THE DRIFT");
            say("KEPT: THE DRIFT IS NOW YOUR SETTINGS (X UNDOES)");
        } break;
        case B_START: outrec_toggle(); break;
        default: break;
        }
        break;
    case TAB_MIXER:
        switch (b) {
        case B_LEFT: case B_RIGHT:
            if (held[B_Y]) repeatable(b);
            else { sel = (sel + (b == B_RIGHT ? 1 : NTRK - 1)) % NTRK; mark(); }
            break;
        case B_UP: case B_DOWN: repeatable(b); break;
        case B_A:
            if (held[B_Y]) {
                y_used = 1;
                engine_set_fx_send(sel, !v.fx_send[sel]);
                say(v.fx_send[sel] ? "TRACK %d STAYS DRY (THE RACK DOESN'T HEAR IT)" : "TRACK %d GOES THROUGH THE RACK", sel + 1);
            } else engine_set_mute(sel, !v.mute[sel]);
            break;
        case B_X: engine_set_solo(sel, !v.solo[sel]); break;
        case B_Y: y_used = 0; break;
        case B_START: ask(C_BOUNCE, B_START, "BOUNCE THE OTHER TRACKS ONTO TRACK %d? START AGAIN", sel + 1); break;
        case B_SELECT: dmenu_open = 1; dmenu_row = 0; dmenu_labels(); break;
        default: break;
        }
        break;
    case TAB_SHELF: {
        const int cols = 3;
        switch (b) {
        case B_LEFT: if (shelf_sel > 0) shelf_sel--; break;
        case B_RIGHT: if (shelf_sel < shelf_n - 1) shelf_sel++; break;
        case B_UP: if (shelf_sel >= cols) shelf_sel -= cols; break;
        case B_DOWN: if (shelf_sel + cols < shelf_n) shelf_sel += cols; else if (shelf_n) shelf_sel = shelf_n - 1; break;
        case B_A: a_on_shelf = 1; a_down_t = now; break;   /* tap: load, hold: listen (see release) */
        case B_L1: shelf_sel = shelf_sel >= 6 ? shelf_sel - 6 : 0; break;
        case B_R1: if (shelf_n) shelf_sel = shelf_sel + 6 < shelf_n ? shelf_sel + 6 : shelf_n - 1; break;
        case B_Y:
            if (tape_empty()) { tab = TAB_DECK; say("THE TAPE IN THE DECK IS STILL BLANK: %s", cur.name); break; }
            new_tape(); refresh_shelf(); tab = TAB_DECK; say("NEW TAPE: %s", cur.name);
            break;
        case B_X:
            if (shelf_sel >= shelf_n) break;
            {
                TapeInfo *t = &shelf_list[shelf_sel];
                if (name_undo_id != t->id) { name_undo_id = t->id; name_undo_seed = t->seed; }
                rename_tape(t, t->seed * 1664525u + 1013904223u);
            }
            break;
        case B_SELECT: preview_stop(); menu_open = 1; menu_row = 0; break;
        case B_START:
            if (shelf_sel < shelf_n) ask(C_ERASE, B_START, "TAKE %s OFF THE SHELF? START AGAIN", shelf_list[shelf_sel].name);
            break;
        default: break;
        }
    } break;
    case TAB_SETUP:
        switch (b) {
        case B_UP: setup_pos = (setup_pos + setup_nvis - 1) % setup_nvis; setup_row = SETUP_ORDER[setup_vis[setup_pos]]; break;
        case B_DOWN: setup_pos = (setup_pos + 1) % setup_nvis; setup_row = SETUP_ORDER[setup_vis[setup_pos]]; break;
        case B_LEFT: case B_RIGHT: if (setup_row != S_MEASURE && setup_row != S_GUIDE && setup_row != S_QUIT && setup_row != S_SEND) setup_change(b == B_RIGHT ? 1 : -1); break;
        case B_A:
            if (setup_row == S_MEASURE) { engine_set_monitor(MON_OFF); engine_calibrate(); say("LISTENING FOR THE CLICKS..."); }
            if (setup_row == S_ADVANCED) setup_change(1);
            if (setup_row == S_GUIDE) { guide_open = 1; guide_page = 0; }
            if (setup_row == S_SEND) send_begin();
            if (setup_row == S_QUIT) ask(C_QUIT, B_A, "CLOSE FERRIC? A AGAIN (YOUR TAPE IS SAVED)");
            if (setup_row == S_POCKET) { pocket = 1; swallow[b] = 1; }
            if (setup_row == S_IMPORT) {
                scan_wavs();
                if (!nwavs) { say("NO WAVS: PUT SOME IN THE BRING-IN FOLDER"); break; }
                EngineView v2; engine_view(&v2);
                long got = store_import(wavs[wav_sel], sel, (long)v2.pos);
                if (got > 0) say("ON TRACK %d: %.1f S (X ON THE DECK UNDOES)", sel + 1, (double)got / acfg.rate);
                else if (got == -1) say("ONLY 16-BIT WAVS, SORRY");
                else if (got == -2) say("TRACK %d IS ON THE BENCH: TAKE IT OFF FIRST", sel + 1);
                else say("CAN'T READ THAT WAV");
                nlog("brought in %s onto track %d: %ld", wavs[wav_sel], sel + 1, got);
            }
            break;
        default: break;
        }
        break;
    }
}

static void press(int b)
{
    double now = clock_now();
    held[b] = 1; held_t[b] = now; rep_next[b] = now + 0.35;
    if (splash_on) { splash_on = 0; swallow[b] = 1; return; }
    if (pocket) {   /* locked: only L1 + R1 together wakes it */
        swallow[b] = 1;
        if (held[B_L1] && held[B_R1]) { pocket = 0; say("AWAKE"); }
        return;
    }
    if (send_open) {   /* the Wi-Fi screen: B closes it, Y looks through the card again, X lets the page send files here */
        swallow[b] = 1;
        if (confirm_what == C_RECEIVE) {
            if (b == confirm_btn && now - confirm_t < 4.0) { do_confirmed(); return; }
            confirm_what = C_NONE;
            if (b != B_B && b != B_MENU) return;   /* any other button: never mind */
        }
        if (b == B_B || b == B_MENU) send_end();
        else if (b == B_Y) { send_offer(); }
        else if (b == B_X) {
            if (send_receive_on()) { send_receive_set(0, NULL); say("RECEIVING IS OFF: THE PAGE ONLY SENDS AGAIN"); }
            else if (send_on()) ask(C_RECEIVE, B_X, "LET THE PAGE SEND FILES TO THE BRICK? X AGAIN TO TURN IT ON");
            else say("NO WI-FI YET");
        }
        return;
    }
    if ((b == B_START || b == B_SELECT) && held[B_START] && held[B_SELECT] && !guide_open && !cal_guard) {   /* SELECT + START: QUICK mode, and back */
        chord(now);
        return;
    }
    if (menu_open) {
        swallow[b] = 1;
        if (b == B_UP) menu_row = (menu_row + M_COUNT - 1) % M_COUNT;
        else if (b == B_DOWN) menu_row = (menu_row + 1) % M_COUNT;
        else if (b == B_A) menu_do(menu_row);
        else menu_open = 0;
        return;
    }
    if (dmenu_open) {
        swallow[b] = 1;
        if (b == B_UP) dmenu_row = (dmenu_row + D_COUNT - 1) % D_COUNT;
        else if (b == B_DOWN) dmenu_row = (dmenu_row + 1) % D_COUNT;
        else if (b == B_A) { dmenu_open = 0; dmenu_do(dmenu_row); }
        else dmenu_open = 0;
        return;
    }
    if (guide_open && !quick && (b == B_LEFT || b == B_RIGHT)) {   /* the other screens' pages */
        guide_page = (guide_page + (b == B_RIGHT ? 1 : GUIDE_PAGES - 1)) % GUIDE_PAGES;
        swallow[b] = 1;
        return;
    }
    if (guide_open) {   /* any other button closes it */
        guide_open = 0;
        if (!seen_guide) { seen_guide = 1; mark(); }
        swallow[b] = 1;
        return;
    }
    if (cal_guard) {
        cal_guard = 0;
        engine_set_monitor(monitor);
        say("READY");
        swallow[b] = 1;
        return;
    }
    if (confirm_what) {
        if (b == confirm_btn && now - confirm_t < 4.0) { do_confirmed(); return; }
        confirm_what = C_NONE;
        if (b != B_B) return;   /* any other button: never mind */
    }
    EngineView v; engine_view(&v);

    if (quick) {   /* the stripped-down screen: A, B, X, Y (and MENU's help, L1/R1 to wind) */
        if (b == B_MENU) menu_t = now;
        else quick_press(b);
        return;
    }

    /* everywhere */
    if (b == B_B) { if (v.playing) engine_stop(); else engine_play(); return; }
    if (b == B_L2 || b == B_R2) {
        tab = (tab + (b == B_R2 ? 1 : TAB_COUNT - 1)) % TAB_COUNT;
        toast_t = -10;
        preview_stop(); a_on_shelf = 0;
        if (tab == TAB_SHELF) refresh_shelf();
        if (tab == TAB_SETUP) scan_wavs();
        mark();
        return;
    }
    if (b == B_MENU) { menu_t = now; return; }

    /* SELECT, and START on FX and WEATHER, act when the button comes up, so SELECT + START can be told from either alone */
    if ((b == B_SELECT && tab != TAB_SETUP) || (b == B_START && (tab == TAB_FX || tab == TAB_WEATHER))) { deferred[b] = 1; return; }
    tab_press(b, now);
}

static void release(int b)
{
    held[b] = 0;
    if (swallow[b]) { swallow[b] = 0; deferred[b] = 0; if (b == B_MENU) menu_t = 0; return; }
    if (deferred[b]) {   /* SELECT (and START on FX, WEATHER) did nothing on the way down, in case the other one joined it */
        deferred[b] = 0;
        if (!pocket && !send_open && !menu_open && !dmenu_open && !guide_open && !cal_guard && !quick && !switch_want) tab_press(b, clock_now());
        return;
    }
    if (b == B_A && a_on_shelf) {
        a_on_shelf = 0;
        if (previewing) { preview_stop(); return; }
        if (tab != TAB_SHELF || shelf_sel >= shelf_n) return;
        if (shelf_list[shelf_sel].id == cur.id) { tab = TAB_DECK; return; }
        if (load_tape(shelf_list[shelf_sel].id)) { say("%s IS IN THE DECK", cur.name); tab = TAB_DECK; }
        else say("CAN'T READ THAT TAPE");
        return;
    }
    if (b == B_L1 || b == B_R1) {
        if (shuttling) { engine_shuttle(0); shuttling = 0; }
        else if (tab == TAB_DECK || tab == TAB_MIXER) jump(b == B_L1 ? -1 : 1);
    }
    if (b == B_Y && tab == TAB_MIXER && !y_used) {   /* a tap of Y: the next knob */
        static const char *K[3] = { "PAN", "HIGH EQ", "LOW EQ" };
        mix_knob = (mix_knob + 1) % 3;
        say("HOLD Y, LEFT/RIGHT TURNS %s", K[mix_knob]);
    }
    if (b == B_Y) y_used = 1;
    if (b == B_MENU && menu_t > 0 && clock_now() - menu_t < 1.0) {
        if (quick) { guide_open = 1; guide_page = GUIDE_PAGES - 1; menu_t = 0; return; }   /* QUICK's own page */
        if (tab == TAB_DECK) { guide_open = 1; guide_page = 0; }   /* on the deck: what the buttons do */
        tab = TAB_DECK; mark();
    }
    if (b == B_MENU) menu_t = 0;
}

static void held_buttons(double now)
{
    if (pocket) return;
    if (a_on_shelf && held[B_A] && !previewing && tab == TAB_SHELF && now - a_down_t > 0.45) { preview_start(); if (!previewing) a_on_shelf = 0; }
    /* wind while L1/R1 are held */
    if (!shuttling && (tab == TAB_DECK || tab == TAB_MIXER)) {
        if (held[B_L1] && !swallow[B_L1] && now - held_t[B_L1] > 0.25) { engine_shuttle(-1); shuttling = -1; }
        else if (held[B_R1] && !swallow[B_R1] && now - held_t[B_R1] > 0.25) { engine_shuttle(1); shuttling = 1; }
    }
    static const int REP[4] = { B_UP, B_DOWN, B_LEFT, B_RIGHT };
    for (int k = 0; k < 4; k++) {
        int b = REP[k];
        if (held[b] && !swallow[b] && now >= rep_next[b]) { repeatable(b); rep_next[b] = now + 0.05; }
    }
    if (menu_t > 0 && !swallow[B_MENU] && now - menu_t > 1.2) running = 0;   /* hold MENU to leave */
}

static int swap_label(int b)
{
    if (!nintendo_labels) return b;
    switch (b) { case B_A: return B_B; case B_B: return B_A; case B_X: return B_Y; case B_Y: return B_X; }
    return b;
}
static int pad_btn(int sdl_b)
{
    switch (sdl_b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return B_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return B_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return B_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return B_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return swap_label(B_A);
    case SDL_CONTROLLER_BUTTON_B: return swap_label(B_B);
    case SDL_CONTROLLER_BUTTON_X: return swap_label(B_X);
    case SDL_CONTROLLER_BUTTON_Y: return swap_label(B_Y);
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return B_L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return B_R1;
    case SDL_CONTROLLER_BUTTON_START: return B_START;
    case SDL_CONTROLLER_BUTTON_BACK: return B_SELECT;
    case SDL_CONTROLLER_BUTTON_GUIDE: return B_MENU;
    }
    return -1;
}
static void trigger(int b, int value)
{
    if (value > 16000 && !held[b]) press(b);
    else if (value < 8000 && held[b]) release(b);
}
static void pad_raw_event(const SDL_Event *e)
{
    for (int p = 0; p < B_COUNT; p++) {
        const Src *m = &pmap[p];
        if (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP) {
            if (m->type != SRC_BTN || m->idx != e->jbutton.button) continue;
            if (e->type == SDL_JOYBUTTONDOWN) press(p); else release(p);
        } else if (e->type == SDL_JOYHATMOTION) {
            if (m->type != SRC_HAT || m->idx != e->jhat.hat) continue;
            int on = (e->jhat.value & m->val) != 0;
            if (on && !held[p]) press(p);
            else if (!on && held[p]) release(p);
        } else if (e->type == SDL_JOYAXISMOTION) {
            if (m->type != SRC_AXIS || m->idx != e->jaxis.axis) continue;
            float v = (float)(e->jaxis.value - m->base) * (float)m->val / 32767.f;
            if (v > 0.5f && !held[p]) press(p);
            else if (v < 0.25f && held[p]) release(p);
        }
    }
}
static void raw_fallback_event(const SDL_Event *e)
{
    if (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP) {
        for (int b = 0; b < B_COUNT; b++) if (raw_btn[b] == e->jbutton.button) {
            if (e->type == SDL_JOYBUTTONDOWN) press(b); else release(b);
        }
    } else if (e->type == SDL_JOYHATMOTION) {
        static const int HB[4] = { B_UP, B_RIGHT, B_DOWN, B_LEFT };
        static const int HM[4] = { SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN, SDL_HAT_LEFT };
        for (int k = 0; k < 4; k++) {
            int on = (e->jhat.value & HM[k]) != 0;
            if (on && !held[HB[k]]) press(HB[k]);
            else if (!on && held[HB[k]]) release(HB[k]);
        }
    } else if (e->type == SDL_JOYAXISMOTION) {
        if (e->jaxis.axis == raw_l2_axis) trigger(B_L2, e->jaxis.value);
        if (e->jaxis.axis == raw_r2_axis) trigger(B_R2, e->jaxis.value);
    }
}

/* ---------- the screen ---------- */
static SDL_Renderer *g_ren;
static SDL_Texture *g_tex;
static uint32_t *g_fb;

static void present(void)
{
    SDL_UpdateTexture(g_tex, NULL, g_fb, SCR_W * 4);
    int w, h; SDL_GetRendererOutputSize(g_ren, &w, &h);
    SDL_Rect dst;
    if (w * 3 > h * 4) { dst.h = h; dst.w = h * 4 / 3; } else { dst.w = w; dst.h = w * 3 / 4; }
    dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
    SDL_RenderCopy(g_ren, g_tex, NULL, &dst);
    SDL_RenderPresent(g_ren);
}

int app_quick(void) { return quick; }   /* for the tests */

static SDL_GameController *pad;
static SDL_Joystick *joy;

static void poll_events(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: running = 0; break;
        case SDL_CONTROLLERBUTTONDOWN: { int b = pad_btn(e.cbutton.button); if (b >= 0) press(b); } break;
        case SDL_CONTROLLERBUTTONUP: { int b = pad_btn(e.cbutton.button); if (b >= 0) release(b); } break;
        case SDL_CONTROLLERAXISMOTION:
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) trigger(B_L2, e.caxis.value);
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) trigger(B_R2, e.caxis.value);
            break;
        case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: case SDL_JOYHATMOTION: case SDL_JOYAXISMOTION:
            if (pad) break;
            if (pad_learned) pad_raw_event(&e); else raw_fallback_event(&e);
            break;
        case SDL_JOYDEVICEADDED: if (!pad && !joy) joy = SDL_JoystickOpen(e.jdevice.which); break;
        case SDL_AUDIODEVICEADDED: audio_device_event(1, e.adevice.iscapture, e.adevice.which); break;
        case SDL_AUDIODEVICEREMOVED: audio_device_event(0, e.adevice.iscapture, e.adevice.which); break;
        }
    }
}

int main(int argc, char **argv)
{
    setup_rebuild();
    (void)argc; (void)argv;
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    setvbuf(stdout, NULL, _IOLBF, 0);
    nlog_open("ferric-log.txt");
    nlog("FERRIC %s", VERSION);
    fx_defaults(&fxp);
    wx_init(&wx, 1u);
    load_config();
    load_state();
    fxp.freeze = 0;
    if (strcmp(audio_driver, "auto") != 0) setenv("SDL_AUDIODRIVER", audio_driver, 1);
    if (out_key[0] && !strcmp(acfg.out_dev, "auto")) snprintf(acfg.out_dev, sizeof(acfg.out_dev), "%s", out_key);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        nlog("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    clock_now();
    SDL_Window *win = SDL_CreateWindow("FERRIC", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) win = SDL_CreateWindow("FERRIC", 0, 0, 1024, 768, 0);
    if (!win) { nlog("window failed: %s", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    g_ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) { nlog("renderer failed: %s", SDL_GetError()); return 1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H);
    g_fb = malloc(SCR_W * SCR_H * 4);
    if (!g_tex || !g_fb) { nlog("screen buffer failed"); return 1; }
    view_splash(g_fb, 0.f);
    present();

    load_pad();
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!pad_learned && SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); if (pad) break; }
        if (!joy) joy = SDL_JoystickOpen(i);
    }
    nlog("pad: %s", pad ? "SDL mapping" : pad_learned ? "pad.cfg" : joy ? "raw buttons from controls.cfg" : "none found");

    if (max_minutes < 5) max_minutes = 5;
    if (max_minutes > 30) max_minutes = 30;
    if (!engine_init(acfg.rate, max_minutes)) { nlog("not enough memory for %d minute tapes", max_minutes); return 1; }
    engine_set_lock(audio_lock, audio_unlock);
    engine_set_in_gain(in_gain_db); engine_set_level(level_db); engine_set_add_keep(add_keep);
    engine_set_monitor(monitor); engine_set_motor(motor); engine_set_rec_mode(rec_mode);
    engine_set_trigger(trig_db); engine_set_silence_stop(silence_s);
    engine_set_pair(pair_in); engine_set_click(click_mode, bpm);
    engine_fx_set(&fxp); engine_set_fx_pre(fx_pre);
    store_init();
    if (!(tape_id > 0 && load_tape(tape_id))) new_tape();
    audio_start(&acfg);
    /* the intro: the reels wind up and the name goes on the label. Any button skips it. */
    splash_on = 1;
    while (running && splash_on && clock_now() < SPLASH_S) {
        poll_events();
        view_splash(g_fb, (float)clock_now());
        present();
    }
    splash_on = 0;
    if (!seen_guide) guide_open = 1;

    wx.rng = (uint32_t)time(NULL) | 1u;
    double last = clock_now();
    int last_cal = CAL_IDLE;
    last_save = last;
    while (running) {
        engine_tidy();
        double now = clock_now();
        double dt = now - last;
        last = now;
        poll_events();
        held_buttons(now);
        audio_poll(now);

        AudioStatus as;
        audio_status(&as);
        EngineView v;
        engine_view(&v);

        /* a file sent from the iPad becomes a tape; QUICK mode: swap over, rewind after a take */
        if (send_open && send_on()) { SendUpload up; if (send_receive_take(&up)) { take_upload(&up); engine_view(&v); } }
        if (switch_want && now - switch_t > 0.25 && v.rec_track < 0) {
            switch_want = 0;
            if (quick) quick_leave(); else quick_enter();
            engine_view(&v);
        }
        if (quick_rewind >= 0 && v.rec_track < 0 && !v.playing) { engine_locate((double)quick_rewind); quick_rewind = -1; engine_view(&v); }
        {   /* QUICK records one input onto the next track, whatever INPUTS says */
            static int pair_applied = -1;
            int want = quick ? 0 : pair_in;
            if (want != pair_applied && v.rec_track < 0) { engine_set_pair(want); pair_applied = want; }
        }

        /* the round trip: measured once, then followed as the adapter's buffer settles */
        if (v.cal_state != last_cal) {
            if (v.cal_state == CAL_DONE) {
                cal_frames = v.latency; cal_cushion = as.cushion; trim = 0; mark();
                say("LATENCY %.1f MS: TAKES WILL LINE UP", v.cal_ms);
                nlog("latency measured: %ld samples (%.1f ms), adapter cushion %d", v.latency, v.cal_ms, as.cushion);
            } else if (v.cal_state == CAL_FAILED) { say("NO CLICKS CAME BACK: CHECK THE CABLE AND VOLUME"); nlog("latency: no clicks heard back"); }
            if (v.cal_state == CAL_RUNNING) engine_set_monitor(MON_OFF);
            else if (last_cal == CAL_RUNNING) cal_guard = 1;   /* the cable is probably still in: no howling */
            last_cal = v.cal_state;
        }
        latency_guessed = cal_frames <= 0;
        cur_latency = (cal_frames > 0 ? cal_frames + (as.cushion - cal_cushion) : as.latency_frames) + trim;
        if (cur_latency < 0) cur_latency = 0;
        engine_set_latency(cur_latency);

        /* the weather, and the tape wearing as it plays */
        wx_step(&wx, dt);
        { float d = 0.f; for (int k = 0; k < NTRK; k++) if (v.drop[k] > d) d = v.drop[k]; wx_note_drop(&wx, d); }
        { WeatherNow wn; wx_now(&wx, store_age(&cur), &wn); engine_weather(&wn); }
        if (v.playing && v.speed > 0.f && dt < 0.5) {
            static float worn_unsaved;
            cur.worn += (float)(dt / 60.0) * fminf(v.speed, 1.f);
            worn_unsaved += (float)dt;
            if (worn_unsaved > 30.f) { worn_unsaved = 0.f; pending_meta = 1; }
        }

        /* keeping the tape safe */
        pending_tracks |= engine_take_dirty();
        if (engine_meta_dirty()) pending_meta = 1;
        if (v.playing && !was_playing && !played_this_load) { played_this_load = 1; cur.plays++; cur.touched = (long)time(NULL); pending_meta = 1; }
        if (orf) { or_drain(); if (now - or_hdr_t > 10.0) { or_header(); fflush(orf); or_hdr_t = now; } }
        if (previewing && !v.previewing) previewing = 0;
        was_playing = v.playing;
        if (!store_busy()) {
            /* QUICK saves as soon as a take is done; the full deck waits for the tape to stop (or 45 s) */
            if ((pending_tracks || pending_meta) && v.rec_track < 0 && (quick ? now - last_save > 1.5 : (!v.playing || now - last_save > 45.0))) save_now();
            else if (export_after_save) { export_after_save = 0; store_capture(&cur); store_export(&cur); }
        }
        {
            static int prev_busy;
            int b = store_busy();
            if (prev_busy && !b) {
                const char *r = store_last_result();
                if (strncmp(r, "SAVED", 5) != 0) say("%s", r);
                if (copy_pending) { copy_pending = 0; refresh_shelf(); shelf_select_id(select_id); }
            }
            prev_busy = b;
        }
        {   /* a take starting at the first sound, or ending after silence */
            static int was_armed = -1, sil_seen = -1;
            if (was_armed >= 0 && v.armed < 0 && v.rec_track == was_armed) { say("RECORDING TRACK %d", v.rec_track + 1); nlog("sound started a take on track %d", v.rec_track + 1); }
            if (sil_seen >= 0 && v.silence_ends != sil_seen) { say("SILENCE: TAKE KEPT. B PLAYS IT BACK"); nlog("silence ended a take"); }
            sil_seen = v.silence_ends;
            was_armed = v.armed;
        }
        { static int was_full; if (v.full && !was_full) nlog("the tape is full"); if (v.full && !was_full) say("THE TAPE IS FULL: SETUP > LONGEST TAPE GIVES MORE ROOM"); was_full = v.full; }
        if (dirty && now - dirty_t > 2.0) save_state();
        if (confirm_what && now - confirm_t > 4.0) confirm_what = C_NONE;

        UiState u;
        memset(&u, 0, sizeof(u));
        u.t = now;
        u.tab = tab;
        u.ev = v;
        u.sel = sel;
        u.tape = &cur;
        u.shelf = shelf_list; u.shelf_n = shelf_n; u.shelf_sel = shelf_sel;
        u.pan_mode = held[B_Y];
        u.setup_n = setup_nvis; u.setup_row = setup_pos;
        for (int i = 0; i < setup_nvis; i++) {
            int r = SETUP_ORDER[setup_vis[i]];
            u.setup_name[i] = SETUP_NAMES[r];
            setup_value(r, u.setup_val[i], sizeof(u.setup_val[i]));
            u.setup_sub[i] = (unsigned char)setup_is_adv(r);
            u.setup_gap[i] = (unsigned char)setup_gap_before(i);
        }
        u.setup_help = SETUP_HELP[setup_row];
        u.confirm = confirm_what ? confirm_text : NULL;
        for (int k = 0; k < NTRK; k++) engine_bench_get(k, &u.bench[k]);
        u.bench_handle = bench_handle;
        u.fx = fxp; u.fx_sel = fx_sel; u.knob2 = held[B_Y];
        u.wx = &wx; u.wx_row = wx_row; u.wx_last = wx_last; u.wx_undo_n = wx_hn;
        float ta = (float)(3.0 - (now - toast_t));
        u.toast = toast; u.toast_a = ta > 1.f ? 1.f : ta < 0.f ? 0.f : ta;
        static double next_bat; static int bat = -1, chg;
        if (now >= next_bat) { battery_read(&bat, &chg); next_bat = now + 30.0; }
        u.battery = bat; u.charging = chg;
        u.out_label = as.out_ok ? as.out_label : "NO OUTPUT";
        u.in_ok = as.in_ok;
        u.saving = store_busy();
        u.guide_open = guide_open;
        if (send_open) {
            SendState ss; send_state(&ss);
            u.send_open = 1; u.send_url = send_on() ? send_url(now) : ""; u.send_msg = send_err; u.send_files = send_files;
            u.send_seen = ss.seen; u.send_going = ss.going; u.send_sent = ss.sent;
            snprintf(u.send_name, sizeof(u.send_name), "%s", ss.now[0].name); u.send_part = ss.now[0].part;
            snprintf(u.send_last, sizeof(u.send_last), "%s", ss.last);
        }
        if (send_open) {
            SendState ss; send_state(&ss);
            u.send_recv_on = ss.recv_on; u.send_recv_going = ss.recv_going; u.send_recv_n = ss.recv_n; u.send_recv_part = ss.recv_part;
            snprintf(u.send_recv_name, sizeof(u.send_recv_name), "%s", ss.recv_name);
            u.send_recv_msg = ss.recv_going ? "" : recv_msg; u.send_recv_bad = recv_bad;
        }
        u.quick = quick; u.quick_next = quick ? quick_next(&v) : -1;
        u.first_time = !seen_guide;
        u.latency_guessed = latency_guessed;
        u.outrec = orf != NULL; u.outrec_secs = (double)or_frames / acfg.rate;
        u.pocket = pocket;
        u.menu_open = menu_open; u.menu_row = menu_row; u.menu_n = M_COUNT;
        for (int i = 0; i < M_COUNT; i++) u.menu_items[i] = MENU_ITEMS[i];
        u.shelf_sort = shelf_sort; u.previewing = previewing;
        u.rec_wait = rec_wait; u.trig_db = trig_db;
        u.guide_page = guide_page; u.pair_in = pair_in; u.bpm = bpm;
        u.mix_knob = mix_knob; u.zero_pos = zero_pos;
        u.dmenu_open = dmenu_open; u.dmenu_row = dmenu_row; u.dmenu_n = D_COUNT;
        if (dmenu_open) dmenu_labels();
        for (int i = 0; i < D_COUNT; i++) u.dmenu_items[i] = dmenu_items[i];
        if (cal_guard) { u.confirm = v.cal_state == CAL_DONE ? "MEASURED. UNPLUG THE CABLE, THEN PRESS ANY BUTTON" : "UNPLUG THE CABLE IF IT'S IN, THEN PRESS ANY BUTTON"; }
        if (pocket) {   /* dark and slow: a frame twice a second */
            static double next_pocket;
            if (now >= next_pocket) { view_pocket(g_fb, &u); present(); next_pocket = now + 0.5; }
            else SDL_Delay(16);
            continue;
        }
        view_draw(g_fb, &u);
        present();
    }

    nlog("leaving");
    if (orf) outrec_toggle();
    engine_stop();
    SDL_Delay(120);
    save_now();
    store_wait();
    save_state();
    engine_duck(1);
    SDL_Delay(40);
    send_end();
    audio_stop();
    if (pad) SDL_GameControllerClose(pad);
    if (joy) SDL_JoystickClose(joy);
    SDL_Quit();
    nlog_close();
    return 0;
}
