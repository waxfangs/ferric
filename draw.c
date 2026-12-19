/* SKIFF - software drawing */
#include <math.h>
#include <string.h>
#include "draw.h"

static uint32_t *px;

void dr_target(uint32_t *fb) { px = fb; }
uint32_t *dr_pixels(void) { return px; }

static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static inline void put(int x, int y, Col c, float a)
{
    if ((unsigned)x >= SCR_W || (unsigned)y >= SCR_H || a <= 0.f) return;
    if (a >= 1.f) {   /* solid: no blending needed */
        px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)clampi((int)c.r, 0, 255) << 16) | ((uint32_t)clampi((int)c.g, 0, 255) << 8) | (uint32_t)clampi((int)c.b, 0, 255);
        return;
    }
    uint32_t p = px[y * SCR_W + x];
    float r = (float)((p >> 16) & 255), g = (float)((p >> 8) & 255), b = (float)(p & 255);
    r += (c.r - r) * a; g += (c.g - g) * a; b += (c.b - b) * a;
    px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)clampi((int)r, 0, 255) << 16) | ((uint32_t)clampi((int)g, 0, 255) << 8) | (uint32_t)clampi((int)b, 0, 255);
}

static inline void add(int x, int y, Col c, float a)
{
    if ((unsigned)x >= SCR_W || (unsigned)y >= SCR_H || a <= 0.f) return;
    uint32_t p = px[y * SCR_W + x];
    int r = (int)((p >> 16) & 255) + (int)(c.r * a);
    int g = (int)((p >> 8) & 255) + (int)(c.g * a);
    int b = (int)(p & 255) + (int)(c.b * a);
    px[y * SCR_W + x] = 0xFF000000u | ((uint32_t)clampi(r, 0, 255) << 16) | ((uint32_t)clampi(g, 0, 255) << 8) | (uint32_t)clampi(b, 0, 255);
}

void dr_blend(int x, int y, int w, int h, Col c, float a)
{
    int x0 = clampi(x, 0, SCR_W), x1 = clampi(x + w, 0, SCR_W);
    int y0 = clampi(y, 0, SCR_H), y1 = clampi(y + h, 0, SCR_H);
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) put(i, j, c, a);
}

void dr_add(int x, int y, int w, int h, Col c, float a)
{
    int x0 = clampi(x, 0, SCR_W), x1 = clampi(x + w, 0, SCR_W);
    int y0 = clampi(y, 0, SCR_H), y1 = clampi(y + h, 0, SCR_H);
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) add(i, j, c, a);
}

/* coverage of a pixel inside a rounded rectangle, with a one-pixel soft edge */
static float round_cov(int i, int j, int x, int y, int w, int h, int r)
{
    float fx = (float)i + 0.5f, fy = (float)j + 0.5f;
    float cx = fx < x + r ? x + r : fx > x + w - r ? x + w - r : fx;
    float cy = fy < y + r ? y + r : fy > y + h - r ? y + h - r : fy;
    float dx = fx - cx, dy = fy - cy;
    float d = sqrtf(dx * dx + dy * dy) - (float)r;
    return d <= -0.5f ? 1.f : d >= 0.5f ? 0.f : 0.5f - d;
}

void dr_round(int x, int y, int w, int h, int r, Col c, float a)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) {
            int corner = (i < x + r || i >= x + w - r) && (j < y + r || j >= y + h - r);
            put(i, j, c, corner ? a * round_cov(i, j, x, y, w, h, r) : a);
        }
}

void dr_round_line(int x, int y, int w, int h, int r, Col c, float a)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) {
            if (j > y + r && j < y + h - r - 1 && i > x && i < x + w - 1) { i = x + w - 2; continue; }
            float o = round_cov(i, j, x, y, w, h, r), in = round_cov(i, j, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 1);
            float cov = o - in;
            if (cov > 0.f) put(i, j, c, a * cov);
        }
}

void dr_dashed_round(int x, int y, int w, int h, int r, Col c, float a)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) {
            if (j > y + r && j < y + h - r - 1 && i > x && i < x + w - 1) continue;
            if (((i + j) / 4) & 1) continue;
            float cov = round_cov(i, j, x, y, w, h, r) - round_cov(i, j, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 1);
            if (cov > 0.f) put(i, j, c, a * cov);
        }
}

void dr_disc(float cx, float cy, float r, Col c, float a)
{
    int x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 2), y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 2);
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy) - r;
            float cov = d <= -0.5f ? 1.f : d >= 0.5f ? 0.f : 0.5f - d;
            if (cov > 0.f) put(i, j, c, a * cov);
        }
}

void dr_ring(float cx, float cy, float r, Col c, float a)
{
    int x0 = (int)(cx - r - 2), x1 = (int)(cx + r + 3), y0 = (int)(cy - r - 2), y1 = (int)(cy + r + 3);
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float d = fabsf(sqrtf(dx * dx + dy * dy) - r);
            if (d < 1.f) put(i, j, c, a * (1.f - d));
        }
}

void dr_glow(float cx, float cy, float r, Col c, float a)
{
    int x0 = (int)(cx - r), x1 = (int)(cx + r + 1), y0 = (int)(cy - r), y1 = (int)(cy + r + 1);
    float inv = 1.f / (r * r);
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float t = 1.f - (dx * dx + dy * dy) * inv;
            if (t > 0.f) add(i, j, c, a * t * t);
        }
}

void dr_hline(int x0, int x1, int y, Col c, float a) { for (int i = x0; i <= x1; i++) put(i, y, c, a); }
void dr_vline(int x, int y0, int y1, Col c, float a) { for (int j = y0; j <= y1; j++) put(x, j, c, a); }

/* ---------- font: 5x7, upper case (lower case is drawn as upper) ---------- */

typedef struct { char ch; const char *row[7]; } Glyph;
static const Glyph GLYPHS[] = {
    { 'A', { ".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#" } },
    { 'B', { "####.", "#...#", "#...#", "####.", "#...#", "#...#", "####." } },
    { 'C', { ".###.", "#...#", "#....", "#....", "#....", "#...#", ".###." } },
    { 'D', { "###..", "#..#.", "#...#", "#...#", "#...#", "#..#.", "###.." } },
    { 'E', { "#####", "#....", "#....", "####.", "#....", "#....", "#####" } },
    { 'F', { "#####", "#....", "#....", "####.", "#....", "#....", "#...." } },
    { 'G', { ".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####" } },
    { 'H', { "#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#" } },
    { 'I', { ".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###." } },
    { 'J', { "..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.." } },
    { 'K', { "#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#" } },
    { 'L', { "#....", "#....", "#....", "#....", "#....", "#....", "#####" } },
    { 'M', { "#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#" } },
    { 'N', { "#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#" } },
    { 'O', { ".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###." } },
    { 'P', { "####.", "#...#", "#...#", "####.", "#....", "#....", "#...." } },
    { 'Q', { ".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#" } },
    { 'R', { "####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#" } },
    { 'S', { ".####", "#....", "#....", ".###.", "....#", "....#", "####." } },
    { 'T', { "#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.." } },
    { 'U', { "#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###." } },
    { 'V', { "#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.." } },
    { 'W', { "#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#." } },
    { 'X', { "#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#" } },
    { 'Y', { "#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.." } },
    { 'Z', { "#####", "....#", "...#.", "..#..", ".#...", "#....", "#####" } },
    { '0', { ".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###." } },
    { '1', { "..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###." } },
    { '2', { ".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####" } },
    { '3', { "#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###." } },
    { '4', { "...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#." } },
    { '5', { "#####", "#....", "####.", "....#", "....#", "#...#", ".###." } },
    { '6', { "..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###." } },
    { '7', { "#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..." } },
    { '8', { ".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###." } },
    { '9', { ".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.." } },
    { '.', { ".....", ".....", ".....", ".....", ".....", ".##..", ".##.." } },
    { ',', { ".....", ".....", ".....", ".....", ".##..", "..#..", ".#..." } },
    { ':', { ".....", ".##..", ".##..", ".....", ".##..", ".##..", "....." } },
    { '%', { "##...", "##..#", "...#.", "..#..", ".#...", "#..##", "...##" } },
    { '+', { ".....", "..#..", "..#..", "#####", "..#..", "..#..", "....." } },
    { '-', { ".....", ".....", ".....", "#####", ".....", ".....", "....." } },
    { '/', { ".....", "....#", "...#.", "..#..", ".#...", "#....", "....." } },
    { '>', { ".#...", "..#..", "...#.", "....#", "...#.", "..#..", ".#..." } },
    { '<', { "...#.", "..#..", ".#...", "#....", ".#...", "..#..", "...#." } },
    { '!', { "..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.." } },
    { '?', { ".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.." } },
    { '\'',{ "..#..", "..#..", ".#...", ".....", ".....", ".....", "....." } },
    { ';', { ".....", ".##..", ".##..", ".....", ".##..", "..#..", ".#..." } },
    { '(', { "...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#." } },
    { ')', { ".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..." } },
    { '#', { ".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#." } },
    { '*', { ".....", "..#..", "#.#.#", ".###.", "#.#.#", "..#..", "....." } },
    { '=', { ".....", ".....", "#####", ".....", "#####", ".....", "....." } },
    { '_', { ".....", ".....", ".....", ".....", ".....", ".....", "#####" } },
    { '&', { ".##..", "#..#.", "#.#..", ".#...", "#.#.#", "#..#.", ".##.#" } },
    { '[', { ".###.", ".#...", ".#...", ".#...", ".#...", ".#...", ".###." } },
    { ']', { ".###.", "...#.", "...#.", "...#.", "...#.", "...#.", ".###." } },
    { '\x01', { "...#.", "..##.", ".###.", "####.", ".###.", "..##.", "...#." } },
    { '\x02', { ".#...", ".##..", ".###.", ".####", ".###.", ".##..", ".#..." } },
    { '\x03', { ".....", ".....", "..#..", ".###.", "#####", ".....", "....." } },
    { '\x04', { ".....", ".....", "#####", ".###.", "..#..", ".....", "....." } },
    { '\x05', { ".....", ".....", ".###.", ".###.", ".###.", ".....", "....." } },
};

static uint8_t font[128][7];
static int font_ready;

static void font_init(void)
{
    for (size_t g = 0; g < sizeof(GLYPHS) / sizeof(GLYPHS[0]); g++) {
        unsigned char ch = (unsigned char)GLYPHS[g].ch;
        for (int r = 0; r < 7; r++) {
            uint8_t bits = 0;
            for (int c = 0; c < 5; c++) if (GLYPHS[g].row[r][c] == '#') bits |= (uint8_t)(1 << (4 - c));
            font[ch][r] = bits;
        }
    }
    font_ready = 1;
}

/* TXT_M: the small text a size up, for what has to be read on the Brick's small screen.
 * The 5x7 letters are drawn 7 wide and 10 tall, 8 apart, so the strokes stay even. */
static const uint8_t M_COLS[5] = { 2, 1, 1, 1, 2 };
static const uint8_t M_ROWS[7] = { 2, 1, 2, 1, 1, 2, 1 };

int dr_text_w(const char *s, int scale)
{
    int n = (int)strlen(s);
    if (scale == TXT_M) return n ? n * 8 - 1 : 0;
    return n ? (n * 6 - 1) * scale : 0;
}

int dr_text(int x, int y, const char *s, int scale, Col c, float a)
{
    if (!font_ready) font_init();
    int x0 = x;
    if (scale == TXT_M && x + (int)strlen(s) * 8 - 1 > SCR_W - 4 && x < SCR_W)
        return dr_text(x, y + 1, s, 1, c, a);        /* would run off the screen: the smallest letters */
    if (scale == TXT_M) {
        for (; *s; s++) {
            unsigned char ch = (unsigned char)*s;
            if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32);
            if (ch < 128) {
                int yy = y;
                for (int r = 0; r < 7; r++) {
                    uint8_t bits = font[ch][r];
                    int xx = x;
                    for (int cc = 0; cc < 5; cc++) {
                        if (bits & (1 << (4 - cc)))
                            for (int sy = 0; sy < M_ROWS[r]; sy++)
                                for (int sx = 0; sx < M_COLS[cc]; sx++) put(xx + sx, yy + sy, c, a);
                        xx += M_COLS[cc];
                    }
                    yy += M_ROWS[r];
                }
            }
            x += 8;
        }
        return x - x0 - 1;
    }
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32);
        if (ch < 128)
            for (int r = 0; r < 7; r++) {
                uint8_t bits = font[ch][r];
                if (!bits) continue;
                for (int cc = 0; cc < 5; cc++)
                    if (bits & (1 << (4 - cc)))
                        for (int sy = 0; sy < scale; sy++)
                            for (int sx = 0; sx < scale; sx++)
                                put(x + cc * scale + sx, y + r * scale + sy, c, a);
            }
        x += 6 * scale;
    }
    return x - x0 - scale;
}

void dr_text_c(int cx, int y, const char *s, int scale, Col c, float a)
{
    if (scale == TXT_M && dr_text_w(s, TXT_M) > SCR_W - 8) { scale = 1; y++; }   /* too wide for the screen */
    dr_text(cx - dr_text_w(s, scale) / 2, y, s, scale, c, a);
}
void dr_text_r(int rx, int y, const char *s, int scale, Col c, float a) { dr_text(rx - dr_text_w(s, scale), y, s, scale, c, a); }

void dr_brightness(float k)
{
    if (k > 0.99f && k < 1.01f) return;
    uint8_t lut[256];
    for (int i = 0; i < 256; i++) { int v = (int)(i * k); lut[i] = (uint8_t)(v > 255 ? 255 : v); }
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint32_t p = px[i];
        px[i] = 0xFF000000u | ((uint32_t)lut[(p >> 16) & 255] << 16) | ((uint32_t)lut[(p >> 8) & 255] << 8) | lut[p & 255];
    }
}

/* ---------- shapes ---------- */

void dr_px(int x, int y, Col c, float a) { put(x, y, c, a); }

void dr_line(float x0, float y0, float x1, float y1, Col c, float a, float w)
{
    /* one pass over the bounding box, coverage from the distance to the segment */
    float r = w * 0.5f, dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    int minx = (int)floorf(fminf(x0, x1) - r - 1), maxx = (int)ceilf(fmaxf(x0, x1) + r + 1);
    int miny = (int)floorf(fminf(y0, y1) - r - 1), maxy = (int)ceilf(fmaxf(y0, y1) + r + 1);
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > SCR_W - 1) maxx = SCR_W - 1;
    if (maxy > SCR_H - 1) maxy = SCR_H - 1;
    float rr = r < 0.5f ? 0.5f : r;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++) {
            float px = (float)x + .5f - x0, py = (float)y + .5f - y0;
            float t = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float ex = px - dx * t, ey = py - dy * t, d = sqrtf(ex * ex + ey * ey);
            float cov = rr + 0.5f - d;
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            if (r < 0.5f) cov *= r * 2.f;
            put(x, y, c, a * cov);
        }
}

void dr_tri(float x0, float y0, float x1, float y1, float x2, float y2, Col c, float a)
{
    int minx = (int)fminf(x0, fminf(x1, x2)), maxx = (int)fmaxf(x0, fmaxf(x1, x2)) + 1;
    int miny = (int)fminf(y0, fminf(y1, y2)), maxy = (int)fmaxf(y0, fmaxf(y1, y2)) + 1;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++) {
            float X = (float)x + .5f, Y = (float)y + .5f;
            float d1 = (X - x1) * (y0 - y1) - (x0 - x1) * (Y - y1);
            float d2 = (X - x2) * (y1 - y2) - (x1 - x2) * (Y - y2);
            float d3 = (X - x0) * (y2 - y0) - (x2 - x0) * (Y - y0);
            if (!((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0))) put(x, y, c, a);
        }
}

void dr_ellipse(float cx, float cy, float rx, float ry, Col c, float a)
{
    for (int y = (int)(cy - ry - 1); y <= (int)(cy + ry + 1); y++)
        for (int x = (int)(cx - rx - 1); x <= (int)(cx + rx + 1); x++) {
            float dx = ((float)x + .5f - cx) / rx, dy = ((float)y + .5f - cy) / ry, d = sqrtf(dx * dx + dy * dy);
            float e = (1.f - d) * fminf(rx, ry);
            if (e > 0) put(x, y, c, a * fminf(1.f, e + 0.5f));
        }
}

void dr_ellipse_line(float cx, float cy, float rx, float ry, Col c, float a)
{
    int n = (int)(rx * 6) + 24;
    for (int i = 0; i < n; i++) { float t = (float)i * 6.2832f / (float)n; put((int)(cx + rx * cosf(t)), (int)(cy + ry * sinf(t)), c, a); }
}

/* ---------- Oxide passes ---------- */

/* a soft phosphor glow: blur the brightness of a box and add it round
 * what is lit (the lit pixels themselves stay as drawn, so they keep their colour) */
void dr_bloom(int x, int y, int w, int h, int r, Col c, float a)
{
    enum { MAXW = 320, MAXH = 96 };
    static float s[MAXH][MAXW], t[MAXH][MAXW];
    static uint8_t lit[MAXH][MAXW];
    if (w > MAXW) w = MAXW;
    if (h > MAXH) h = MAXH;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int X = x + i, Y = y + j;
            float v = 0.f;
            if ((unsigned)X < SCR_W && (unsigned)Y < SCR_H) {
                uint32_t p = px[Y * SCR_W + X];
                v = (float)((p >> 16) & 255) * (1.f / 255.f);
            }
            s[j][i] = v > .45f ? v : 0.f;   /* only what is lit glows */
            lit[j][i] = v > .45f;
        }
    for (int pass = 0; pass < 2; pass++) {   /* two box blurs: near enough a gaussian */
        float k = 1.f / (2 * r + 1);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                float acc = 0.f;
                for (int d = -r; d <= r; d++) { int q = i + d; if (q >= 0 && q < w) acc += s[j][q]; }
                t[j][i] = acc * k;
            }
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                float acc = 0.f;
                for (int d = -r; d <= r; d++) { int q = j + d; if (q >= 0 && q < h) acc += t[q][i]; }
                s[j][i] = acc * k;
            }
    }
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) if (!lit[j][i] && s[j][i] > .004f) add(x + i, y + j, c, a * s[j][i]);
}

/* faint scanlines: every other row a little darker */
void dr_scanlines(float k)
{
    uint8_t lut[256];
    for (int i = 0; i < 256; i++) lut[i] = (uint8_t)(i * k);
    for (int y = 1; y < SCR_H; y += 2) {
        uint32_t *row = px + y * SCR_W;
        for (int i = 0; i < SCR_W; i++) {
            uint32_t p = row[i];
            row[i] = 0xFF000000u | ((uint32_t)lut[(p >> 16) & 255] << 16) | ((uint32_t)lut[(p >> 8) & 255] << 8) | lut[p & 255];
        }
    }
}
