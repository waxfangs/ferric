/* FERRIC - reading sound files (see decode.h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "decode.h"

enum { FMT_INT, FMT_FLOAT };

struct Dec {
    FILE *f;
    int rate, ch, bytes, fmt, big, u8;   /* bytes per sample, big-endian or little, 8-bit that is unsigned (WAV) */
    long frames, left;
    unsigned char buf[1 << 16];
};

static unsigned le16(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static unsigned le32(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned be16(const unsigned char *p) { return (unsigned)p[1] | (unsigned)p[0] << 8; }
static unsigned be32(const unsigned char *p) { return (unsigned)p[3] | (unsigned)p[2] << 8 | (unsigned)p[1] << 16 | (unsigned)p[0] << 24; }

int dec_kind(const unsigned char *h, int n)
{
    if (n >= 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) return KIND_WAV;
    if (n >= 12 && !memcmp(h, "FORM", 4) && (!memcmp(h + 8, "AIFF", 4) || !memcmp(h + 8, "AIFC", 4))) return KIND_AIFF;
    if (n >= 8 && !memcmp(h + 4, "ftyp", 4)) return KIND_M4A;
    if (n >= 3 && !memcmp(h, "ID3", 3)) return KIND_MP3;
    if (n >= 2 && h[0] == 0xFF && (h[1] & 0xE0) == 0xE0) return KIND_MP3;   /* an MP3 frame header */
    return KIND_UNKNOWN;
}

/* the 80-bit number AIFF keeps its sample rate in */
static double extended(const unsigned char *p)
{
    int e = (int)(((unsigned)(p[0] & 0x7f) << 8) | p[1]);
    uint64_t m = 0;
    for (int i = 0; i < 8; i++) m = m << 8 | p[2 + i];
    if (e == 0 && m == 0) return 0.0;
    return ldexp((double)m, e - 16383 - 63);
}

static Dec *fail(Dec *d, int *err, int code) { if (d) { if (d->f) fclose(d->f); free(d); } *err = code; return NULL; }

static long file_left(FILE *f)
{
    long here = ftell(f);
    if (here < 0 || fseek(f, 0, SEEK_END) != 0) return -1;
    long end = ftell(f);
    fseek(f, here, SEEK_SET);
    return end - here;
}

Dec *dec_open(const char *path, int *err)
{
    *err = DEC_OK;
    Dec *d = calloc(1, sizeof(*d));
    if (!d) { *err = DEC_NOFILE; return NULL; }
    d->f = fopen(path, "rb");
    if (!d->f) return fail(d, err, DEC_NOFILE);
    unsigned char h[12];
    if (fread(h, 1, 12, d->f) != 12) return fail(d, err, DEC_BAD);
    int kind = dec_kind(h, 12);
    if (kind == KIND_MP3 || kind == KIND_M4A) return fail(d, err, DEC_UNSUPPORTED);
    if (kind == KIND_UNKNOWN) return fail(d, err, DEC_BAD);
    int have_fmt = 0, tag = 0, bits = 0;
    long data = -1;
    for (;;) {
        unsigned char c[8];
        if (fread(c, 1, 8, d->f) != 8) break;
        unsigned long sz = kind == KIND_WAV ? le32(c + 4) : be32(c + 4);
        if (kind == KIND_WAV && !memcmp(c, "fmt ", 4)) {
            unsigned char fm[40];
            size_t want = sz < sizeof(fm) ? sz : sizeof(fm);
            if (want < 16 || fread(fm, 1, want, d->f) != want) break;
            tag = (int)le16(fm);
            d->ch = (int)le16(fm + 2);
            d->rate = (int)le32(fm + 4);
            bits = (int)le16(fm + 14);
            if (tag == 0xFFFE && want >= 26) tag = (int)le16(fm + 24);   /* WAVE_FORMAT_EXTENSIBLE: the real tag is in the sub-format */
            have_fmt = 1;
            fseek(d->f, (long)(sz - want) + (long)(sz & 1), SEEK_CUR);
        } else if (kind == KIND_AIFF && !memcmp(c, "COMM", 4)) {
            unsigned char cm[30];
            size_t want = sz < sizeof(cm) ? sz : sizeof(cm);
            if (want < 18 || fread(cm, 1, want, d->f) != want) break;
            d->ch = (int)be16(cm);
            d->frames = (long)be32(cm + 2);
            bits = (int)be16(cm + 6);
            double r = extended(cm + 8);
            d->rate = r > 0.0 && r < 3e6 ? (int)(r + 0.5) : 0;
            tag = 1; d->big = 1;
            if (!memcmp(h + 8, "AIFC", 4)) {
                if (want < 22) break;
                const unsigned char *ct = cm + 18;
                if (!memcmp(ct, "NONE", 4) || !memcmp(ct, "twos", 4)) tag = 1;
                else if (!memcmp(ct, "sowt", 4)) { tag = 1; d->big = 0; }
                else if (!memcmp(ct, "fl32", 4) || !memcmp(ct, "FL32", 4)) { tag = 3; bits = 32; }
                else if (!memcmp(ct, "fl64", 4) || !memcmp(ct, "FL64", 4)) { tag = 3; bits = 64; }
                else tag = -1;   /* ulaw, alaw, ima4, and so on */
            }
            have_fmt = 1;
            fseek(d->f, (long)(sz - want) + (long)(sz & 1), SEEK_CUR);
        } else if (kind == KIND_WAV && !memcmp(c, "data", 4)) {
            data = (long)sz;
            long left = file_left(d->f);
            if (left >= 0 && (sz == 0 || sz == 0xFFFFFFFFul || (long)sz > left)) data = left;   /* a file that was cut short, or whose size was never filled in */
            break;
        } else if (kind == KIND_AIFF && !memcmp(c, "SSND", 4)) {
            unsigned char so[8];
            if (sz < 8 || fread(so, 1, 8, d->f) != 8) break;
            unsigned long off = be32(so);
            if (off && fseek(d->f, (long)off, SEEK_CUR) != 0) break;
            data = (long)sz - 8 - (long)off;
            long left = file_left(d->f);
            if (left >= 0 && data > left) data = left;
            if (data < 0) data = 0;
            break;
        } else if (fseek(d->f, (long)sz + (long)(sz & 1), SEEK_CUR) != 0) break;
    }
    if (!have_fmt || data < 0 || d->ch < 1 || d->ch > 16 || d->rate < 1000 || d->rate > 400000) return fail(d, err, DEC_BAD);
    if (tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) { d->fmt = FMT_INT; d->bytes = bits / 8; }
    else if (tag == 3 && (bits == 32 || bits == 64)) { d->fmt = FMT_FLOAT; d->bytes = bits / 8; }
    else return fail(d, err, DEC_UNSUPPORTED);
    if (kind == KIND_WAV) { d->big = 0; d->u8 = bits == 8; }
    long frames = data / ((long)d->bytes * d->ch);
    if (kind == KIND_AIFF && d->frames > 0 && d->frames < frames) frames = d->frames;
    d->frames = frames;
    d->left = frames;
    return d;
}

int  dec_rate(const Dec *d) { return d->rate; }
long dec_frames(const Dec *d) { return d->frames; }
int  dec_channels(const Dec *d) { return d->ch; }

static float sample(const Dec *d, const unsigned char *p)
{
    switch (d->fmt == FMT_FLOAT ? 100 + d->bytes : d->bytes) {
    case 1: return d->u8 ? (float)((int)p[0] - 128) * 256.f : (float)(int8_t)p[0] * 256.f;
    case 2: return (float)(int16_t)(uint16_t)(d->big ? be16(p) : le16(p));
    case 3: {
        int32_t v = d->big ? (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8)
                           : (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24);
        return (float)v / 65536.f;
    }
    case 4: return (float)((double)(int32_t)(d->big ? be32(p) : le32(p)) / 65536.0);
    case 104: { uint32_t u = d->big ? be32(p) : le32(p); float f; memcpy(&f, &u, 4); return isfinite(f) ? f * 32768.f : 0.f; }
    case 108: {
        uint64_t u = 0;
        for (int i = 0; i < 8; i++) u = d->big ? (u << 8 | p[i]) : (u | (uint64_t)p[i] << (8 * i));
        double f; memcpy(&f, &u, 8);
        return isfinite(f) ? (float)(f * 32768.0) : 0.f;
    }
    }
    return 0.f;
}

long dec_read(Dec *d, float *mono, long max)
{
    long fs = (long)d->bytes * d->ch;
    long per = (long)sizeof(d->buf) / fs;
    long got = 0;
    while (got < max && d->left > 0) {
        long want = max - got < per ? max - got : per;
        if (want > d->left) want = d->left;
        size_t r = fread(d->buf, (size_t)fs, (size_t)want, d->f);
        if (r == 0) { d->left = 0; break; }
        for (size_t i = 0; i < r; i++) {
            const unsigned char *p = d->buf + i * (size_t)fs;
            float a = 0.f;
            for (int c = 0; c < d->ch; c++) a += sample(d, p + c * d->bytes);
            mono[got + (long)i] = a / (float)d->ch;
        }
        got += (long)r;
        d->left -= (long)r;
    }
    return got;
}

void dec_close(Dec *d) { if (d) { if (d->f) fclose(d->f); free(d); } }
