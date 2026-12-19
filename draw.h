/* SKIFF - software drawing into a 512x384 ARGB framebuffer (shown 2x on the Brick) */
#ifndef SKIFF_DRAW_H
#define SKIFF_DRAW_H
#include <stdint.h>

#define SCR_W 512
#define SCR_H 384

/* special glyphs */
#define G_LEFT  "\x01"
#define G_RIGHT "\x02"
#define G_UP    "\x03"
#define G_DOWN  "\x04"
#define G_DOT   "\x05"

typedef struct { float r, g, b; } Col;

static inline Col col(float r, float g, float b) { Col c = { r, g, b }; return c; }
static inline Col col_mix(Col a, Col b, float t) { return col(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t); }
static inline Col col_scale(Col a, float k) { return col(a.r * k, a.g * k, a.b * k); }

void dr_target(uint32_t *fb);
uint32_t *dr_pixels(void);
void dr_blend(int x, int y, int w, int h, Col c, float a);
void dr_add(int x, int y, int w, int h, Col c, float a);
void dr_round(int x, int y, int w, int h, int r, Col c, float a);          /* filled, blended */
void dr_round_line(int x, int y, int w, int h, int r, Col c, float a);     /* 1px outline */
void dr_dashed_round(int x, int y, int w, int h, int r, Col c, float a);
void dr_disc(float cx, float cy, float r, Col c, float a);                 /* soft edged */
void dr_ring(float cx, float cy, float r, Col c, float a);
void dr_glow(float cx, float cy, float r, Col c, float a);                 /* additive halo */
void dr_hline(int x0, int x1, int y, Col c, float a);
void dr_vline(int x, int y0, int y1, Col c, float a);
#define TXT_M 15   /* the small text a size up (7x10 letters, 8 apart); 1 is the smallest */
int  dr_text(int x, int y, const char *s, int scale, Col c, float a);      /* returns width */
int  dr_text_w(const char *s, int scale);
void dr_text_c(int cx, int y, const char *s, int scale, Col c, float a);
void dr_text_r(int rx, int y, const char *s, int scale, Col c, float a);
void dr_brightness(float k);   /* final pass over the whole frame */
void dr_line(float x0, float y0, float x1, float y1, Col c, float a, float w);
void dr_tri(float x0, float y0, float x1, float y1, float x2, float y2, Col c, float a);
void dr_ellipse(float cx, float cy, float rx, float ry, Col c, float a);
void dr_ellipse_line(float cx, float cy, float rx, float ry, Col c, float a);
void dr_px(int x, int y, Col c, float a);
void dr_bloom(int x, int y, int w, int h, int r, Col c, float a);   /* phosphor glow over a box */
void dr_scanlines(float k);    /* every other row times k */

#endif
