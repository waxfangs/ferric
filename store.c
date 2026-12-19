/* FERRIC - tapes on the card (see store.h) */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include "store.h"
#include "log.h"

static const char *ADJ[] = {
    "AMBER", "RUST", "QUIET", "SALT", "LOW", "PALE", "SLOW", "WORN", "HOLLOW", "NIGHT",
    "COPPER", "STATIC", "SOFT", "FAR", "WINTER", "GLASS", "DUSK", "SUNKEN", "WARM", "BLUE",
    "IRON", "FOG", "PAPER", "VELVET", "LATE", "DIM", "MOSS", "TIN", "OCHRE", "DRIFT",
};
static const char *NOUN[] = {
    "TIDE", "ROOM", "HUM", "FIELD", "SIGNAL", "LOOP", "HARBOR", "ORCHARD", "PYLON", "RIVER",
    "LANTERN", "ATTIC", "MILL", "SHORE", "WIRE", "BELL", "GARDEN", "CHAPEL", "SWARM", "WEATHER",
    "STATION", "HALO", "CANAL", "STAIRS", "DUNES", "ENGINE", "WINDOW", "MOTH", "FURNACE", "CLOUD",
};
#define NA (int)(sizeof(ADJ) / sizeof(ADJ[0]))
#define NN (int)(sizeof(NOUN) / sizeof(NOUN[0]))

static unsigned hash(unsigned h) { h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return h; }

void store_name(unsigned seed, char *out, int n)
{
    unsigned h = hash(seed);
    snprintf(out, (size_t)n, "%s %s", ADJ[h % NA], NOUN[(h >> 8) % NN]);
}

static void folder(int id, char *out, size_t n) { snprintf(out, n, "tapes/tape-%04d", id); }

int store_init(void)
{
    mkdir("tapes", 0755);
    mkdir("mixdowns", 0755);
    mkdir("erased", 0755);
    struct stat st;
    return stat("tapes", &st) == 0;
}

/* ---------- tape.txt ---------- */

static int write_info(const TapeInfo *t)
{
    char dir[64], path[96], tmp[100];
    folder(t->id, dir, sizeof(dir));
    mkdir(dir, 0755);
    snprintf(path, sizeof(path), "%s/tape.txt", dir);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "name %s\ncreated %ld\nlength %ld\nrate %d\nloop %d %ld %ld\nseed %u\nplays %d\nused %d\n",
            t->name, t->created, t->len, t->rate, t->loop_on, t->loop_in, t->loop_out, t->seed, t->plays, t->used);
    fprintf(f, "worn %.2f\n", t->worn);
    for (int k = 0; k < NTRK; k++)
        fprintf(f, "track%d %.3f %.3f %d %d\n", k + 1, t->vol[k], t->pan[k], t->mute[k], t->solo[k]);
    for (int k = 0; k < NTRK; k++) {
        const BenchSet *b = &t->bench[k];
        if (b->on || b->out > b->in) fprintf(f, "bench%d %d %d %ld %ld %ld %.2f\n", k + 1, b->on, b->rev, b->in, b->out, b->shift, b->semi);
    }
    fprintf(f, "strip ");
    for (int i = 0; i < STRIP_N; i++) fprintf(f, "%02x", t->strip[i]);
    fprintf(f, "\n");
    if (fclose(f) != 0) return 0;
    return rename(tmp, path) == 0;
}

static int read_info(int id, TapeInfo *t)
{
    char dir[64], path[96];
    folder(id, dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/tape.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    memset(t, 0, sizeof(*t));
    t->id = id; t->rate = 48000;
    for (int k = 0; k < NTRK; k++) t->vol[k] = .8f;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = 0;
        const char *k = line, *v = sp + 1;
        if (!strcmp(k, "name")) snprintf(t->name, sizeof(t->name), "%s", v);
        else if (!strcmp(k, "created")) t->created = atol(v);
        else if (!strcmp(k, "length")) t->len = atol(v);
        else if (!strcmp(k, "rate")) t->rate = atoi(v);
        else if (!strcmp(k, "loop")) sscanf(v, "%d %ld %ld", &t->loop_on, &t->loop_in, &t->loop_out);
        else if (!strcmp(k, "seed")) t->seed = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(k, "plays")) t->plays = atoi(v);
        else if (!strcmp(k, "worn")) t->worn = (float)atof(v);
        else if (!strcmp(k, "used")) t->used = atoi(v);
        else if (!strncmp(k, "track", 5)) {
            int n = atoi(k + 5) - 1;
            if (n >= 0 && n < NTRK) sscanf(v, "%f %f %d %d", &t->vol[n], &t->pan[n], &t->mute[n], &t->solo[n]);
        } else if (!strncmp(k, "bench", 5)) {
            int n = atoi(k + 5) - 1;
            BenchSet *b = n >= 0 && n < NTRK ? &t->bench[n] : NULL;
            if (b) sscanf(v, "%d %d %ld %ld %ld %f", &b->on, &b->rev, &b->in, &b->out, &b->shift, &b->semi);
        } else if (!strcmp(k, "strip")) {
            for (int i = 0; i < STRIP_N && v[2 * i] && v[2 * i + 1]; i++) {
                char hx[3] = { v[2 * i], v[2 * i + 1], 0 };
                t->strip[i] = (uint8_t)strtoul(hx, NULL, 16);
            }
        }
    }
    fclose(f);
    if (!t->name[0]) store_name(t->seed, t->name, sizeof(t->name));
    return 1;
}

static int by_newest(const void *a, const void *b)
{
    const TapeInfo *x = a, *y = b;
    if (x->created != y->created) return x->created < y->created ? 1 : -1;
    return y->id - x->id;
}

int store_list(TapeInfo *out, int max)
{
    DIR *d = opendir("tapes");
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        int id;
        if (sscanf(e->d_name, "tape-%d", &id) != 1) continue;
        if (read_info(id, &out[n])) n++;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof(TapeInfo), by_newest);
    return n;
}

static int next_id(void)
{
    int best = 0;
    const char *dirs[2] = { "tapes", "erased" };
    for (int k = 0; k < 2; k++) {
        DIR *d = opendir(dirs[k]);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d))) { int id; if (sscanf(e->d_name, "tape-%d", &id) == 1 && id > best) best = id; }
        closedir(d);
    }
    return best + 1;
}

int store_new(TapeInfo *t)
{
    memset(t, 0, sizeof(*t));
    t->id = next_id();
    t->created = (long)time(NULL);
    t->seed = hash((unsigned)t->created ^ (unsigned)(t->id * 2654435761u) ^ (unsigned)clock());
    store_name(t->seed, t->name, sizeof(t->name));
    t->rate = 48000;
    for (int k = 0; k < NTRK; k++) t->vol[k] = .8f;
    return write_info(t);
}

/* ---------- WAV ---------- */

static void put16(FILE *f, int v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void put32(FILE *f, unsigned v) { put16(f, (int)(v & 0xffff)); put16(f, (int)(v >> 16)); }
static void wav_header(FILE *f, int ch, int rate, long frames)
{
    unsigned bytes = (unsigned)(frames * ch * 2);
    fwrite("RIFF", 1, 4, f); put32(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, ch); put32(f, (unsigned)rate); put32(f, (unsigned)(rate * ch * 2));
    put16(f, ch * 2); put16(f, 16); fwrite("data", 1, 4, f); put32(f, bytes);
}

static int write_track(const char *dir, int k, long len, int rate)
{
    const int16_t *s = engine_track(k);
    long n = len;
    int any = 0;
    for (long i = 0; i < len && !any; i++) any = s[i] != 0;
    if (!any) n = 0;   /* an empty track stays small */
    char path[96], tmp[100];
    snprintf(path, sizeof(path), "%s/t%d.wav", dir, k + 1);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    wav_header(f, 1, rate, n);
    const long CH = 1 << 16;
    static int16_t buf[1 << 16];
    for (long p = 0; p < n; p += CH) {
        long m = n - p < CH ? n - p : CH;
        for (long i = 0; i < m; i++) { int16_t v = s[p + i]; buf[i] = (int16_t)((uint16_t)v); }   /* little-endian on the Brick */
        if (fwrite(buf, 2, (size_t)m, f) != (size_t)m) { fclose(f); return 0; }
    }
    if (fclose(f) != 0) return 0;
    return rename(tmp, path) == 0;
}

static long read_track(const char *dir, int k, long cap)
{
    char path[96];
    snprintf(path, sizeof(path), "%s/t%d.wav", dir, k + 1);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char h[12];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return 0; }
    int ch = 1, bits = 16;
    long data = -1;
    for (;;) {
        unsigned char c[8];
        if (fread(c, 1, 8, f) != 8) break;
        unsigned sz = (unsigned)c[4] | (unsigned)c[5] << 8 | (unsigned)c[6] << 16 | (unsigned)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            unsigned char fm[16];
            if (sz < 16 || fread(fm, 1, 16, f) != 16) break;
            ch = fm[2] | fm[3] << 8;
            bits = fm[14] | fm[15] << 8;
            fseek(f, (long)sz - 16 + (sz & 1), SEEK_CUR);
        } else if (!memcmp(c, "data", 4)) { data = (long)sz; break; }
        else fseek(f, (long)sz + (sz & 1), SEEK_CUR);
    }
    if (data < 0 || bits != 16 || ch < 1) { fclose(f); return 0; }
    long frames = data / (2 * ch);
    if (frames > cap) frames = cap;
    int16_t *dst = engine_track(k);
    static int16_t buf[1 << 16];
    long got = 0;
    while (got < frames) {
        long want = frames - got;
        if (want * ch > (1 << 16)) want = (1 << 16) / ch;
        size_t r = fread(buf, 2 * (size_t)ch, (size_t)want, f);
        if (r == 0) break;
        for (size_t i = 0; i < r; i++) dst[got + (long)i] = buf[i * (size_t)ch];   /* the first channel */
        got += (long)r;
    }
    fclose(f);
    return got;
}

/* ---------- the machine ---------- */

int store_load(int id, TapeInfo *t)
{
    store_wait();
    if (!read_info(id, t)) return 0;
    engine_new_tape();
    char dir[64];
    folder(id, dir, sizeof(dir));
    EngineView v;
    engine_view(&v);
    long len = 0;
    for (int k = 0; k < NTRK; k++) { long g = read_track(dir, k, v.cap); if (g > len) len = g; }
    if (t->len > len) len = t->len < v.cap ? t->len : v.cap;   /* silence at the end counts too */
    engine_loaded(len);
    for (int k = 0; k < NTRK; k++) {
        engine_set_vol(k, t->vol[k]); engine_set_pan(k, t->pan[k]);
        engine_set_mute(k, t->mute[k]); engine_set_solo(k, t->solo[k]);
    }
    engine_loop_set(t->loop_on, t->loop_in, t->loop_out);
    for (int k = 0; k < NTRK; k++) if (t->bench[k].out > t->bench[k].in) engine_bench_set(k, &t->bench[k]);
    engine_locate(0);
    engine_meta_dirty();
    t->len = len;
    nlog("loaded tape %d '%s': %.1f s", id, t->name, (double)len / v.rate);
    return 1;
}

void store_capture(TapeInfo *t)
{
    EngineView v;
    engine_view(&v);
    t->len = v.len; t->rate = v.rate;
    t->loop_on = v.loop_on; t->loop_in = v.loop_in; t->loop_out = v.loop_out;
    t->used = 0;
    for (int k = 0; k < NTRK; k++) {
        t->vol[k] = v.vol[k]; t->pan[k] = v.pan[k]; t->mute[k] = v.mute[k]; t->solo[k] = v.solo[k];
        if (v.used[k]) t->used |= 1 << k;
        engine_bench_get(k, &t->bench[k]);
    }
    /* the label's shape: the loudest track at each point along the tape */
    int nb, blk;
    long nused = v.len > 0 ? v.len : 1;
    for (int i = 0; i < STRIP_N; i++) {
        int m = 0;
        for (int k = 0; k < NTRK; k++) {
            const uint8_t *ov = engine_overview(k, &nb, &blk);
            long a = (long)((double)i / STRIP_N * nused) / blk, b = (long)((double)(i + 1) / STRIP_N * nused) / blk;
            if (b <= a) b = a + 1;
            for (long q = a; q < b && q < nb; q++) if (ov[q] > m) m = ov[q];
        }
        t->strip[i] = (uint8_t)m;
    }
}

/* ---------- background jobs ---------- */

enum { JOB_SAVE, JOB_EXPORT };
static pthread_t th;
static volatile int busy;
static int started;
static struct { int kind; TapeInfo t; unsigned tracks; } job;
static char result[64];

static void *worker(void *arg)
{
    (void)arg;
    char dir[64];
    folder(job.t.id, dir, sizeof(dir));
    mkdir(dir, 0755);
    if (job.kind == JOB_SAVE) {
        int ok = 1;
        for (int k = 0; k < NTRK; k++) if (job.tracks & (1u << k)) ok &= write_track(dir, k, job.t.len, job.t.rate);
        ok &= write_info(&job.t);
        sync();
        snprintf(result, sizeof(result), ok ? "SAVED" : "COULDN'T SAVE TO THE CARD");
        if (!ok) nlog("save of tape %d failed", job.t.id);
    } else {
        char path[128], tmp[136];
        char nm[32];
        snprintf(nm, sizeof(nm), "%s", job.t.name);
        for (char *p = nm; *p; p++) if (*p == ' ') *p = '-';
        snprintf(path, sizeof(path), "mixdowns/%04d-%s.wav", job.t.id, nm);
        snprintf(tmp, sizeof(tmp), "%s.tmp", path);
        FILE *f = fopen(tmp, "wb");
        int ok = f != NULL;
        if (f) {
            wav_header(f, 2, job.t.rate, job.t.len);
            static float lr[2 * 4096];
            static int16_t out[2 * 4096];
            engine_render_begin();
            for (long p = 0; p < job.t.len && ok; p += 4096) {
                int m = (int)(job.t.len - p < 4096 ? job.t.len - p : 4096);
                engine_render_mix(lr, p, m);
                for (int i = 0; i < 2 * m; i++) { float v = lr[i] * 32767.f; out[i] = (int16_t)(v > 32767.f ? 32767 : v < -32767.f ? -32767 : v); }
                ok = fwrite(out, 4, (size_t)m, f) == (size_t)m;
            }
            ok &= fclose(f) == 0;
            if (ok) ok = rename(tmp, path) == 0;
        }
        sync();
        snprintf(result, sizeof(result), ok ? "MIXDOWN IN MIXDOWNS/" : "COULDN'T WRITE THE MIXDOWN");
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return NULL;
}

static void run(int kind, const TapeInfo *t, unsigned tracks)
{
    store_wait();
    job.kind = kind; job.t = *t; job.tracks = tracks;
    busy = 1;
    if (pthread_create(&th, NULL, worker, NULL) != 0) { worker(NULL); return; }
    started = 1;
}

void store_save(const TapeInfo *t, unsigned tracks) { run(JOB_SAVE, t, tracks); }
void store_export(const TapeInfo *t) { run(JOB_EXPORT, t, 0); }
int store_busy(void) { return __atomic_load_n(&busy, __ATOMIC_ACQUIRE); }
void store_wait(void) { if (started) { pthread_join(th, NULL); started = 0; } }
const char *store_last_result(void) { return result; }

int store_erase(int id)
{
    store_wait();
    char from[64], to[96];
    folder(id, from, sizeof(from));
    snprintf(to, sizeof(to), "erased/tape-%04d", id);
    struct stat st;
    if (stat(to, &st) == 0) snprintf(to, sizeof(to), "erased/tape-%04d-%ld", id, (long)time(NULL));
    return rename(from, to) == 0;
}

/* plays and minutes on the heads both wear a tape: a few plays show, fifty is worn to bits */
float store_age(const TapeInfo *t)
{
    if (!t) return 0.f;
    float x = 0.04f * (float)t->plays + 0.03f * t->worn;
    return x <= 0.f ? 0.f : 1.f - expf(-x);
}
