/* FERRIC - the screens, 512 x 384 (shown 2x on the Brick) */
#ifndef FERRIC_VIEW_H
#define FERRIC_VIEW_H
#include <stdint.h>
#include "engine.h"
#include "store.h"
#include "fx.h"
#include "weather.h"

enum { TAB_DECK, TAB_BENCH, TAB_FX, TAB_WEATHER, TAB_MIXER, TAB_SHELF, TAB_SETUP, TAB_COUNT };
extern const char *TAB_NAMES[TAB_COUNT];

#define SETUP_MAX 24
#define GUIDE_PAGES 7

typedef struct {
    double t;
    int tab;
    EngineView ev;
    int sel;                    /* the selected track */
    const TapeInfo *tape;       /* the tape in the machine */
    /* the shelf */
    const TapeInfo *shelf;
    int shelf_n, shelf_sel;
    /* the mixer */
    int pan_mode;               /* Y held: left/right pans */
    /* setup */
    int setup_n, setup_row;
    const char *setup_name[SETUP_MAX];
    char setup_val[SETUP_MAX][40];
    unsigned char setup_sub[SETUP_MAX];   /* tucked under ADVANCED: drawn indented */
    unsigned char setup_gap[SETUP_MAX];   /* a new group starts above this row */
    const char *setup_help;
    /* the bench */
    BenchSet bench[NTRK];
    int bench_handle;           /* 0 START edge, 1 END edge, 2 SPLICE (where it starts) */
    /* the rack */
    FxParams fx;
    int fx_sel, knob2;
    /* the weather */
    const Weather *wx;
    int wx_row;
    const char *wx_last;        /* what the last accident did */
    int wx_undo_n;              /* how many can be undone */
    /* asking before something big */
    const char *confirm;
    const char *toast; float toast_a;
    int battery, charging;
    const char *out_label;
    int in_ok;
    int saving;
    int guide_open, first_time;
    int latency_guessed;
    int outrec; double outrec_secs;     /* taping what you hear */
    int pocket;                         /* pocket mode: the screen dark, the buttons locked */
    /* the shelf's menu (SELECT) */
    int menu_open, menu_row, menu_n;
    const char *menu_items[8];
    int shelf_sort;                     /* 0 newest first, 1 last played first */
    int previewing;                     /* a quick listen is playing */
    int rec_wait;                       /* A arms (waits for sound) rather than recording now */
    float trig_db;                      /* how loud the sound that starts an armed take is */
    int guide_page;                     /* 0 DECK, 1 BENCH, 2 FX, 3 WEATHER, 4 MIXER, 5 SHELF, 6 QUICK */
    int pair_in;                        /* INPUTS: TWO */
    float bpm;
    int mix_knob;                       /* the MIXER knob Y turns: 0 PAN, 1 HIGH, 2 LOW */
    double zero_pos;                    /* the counter's zero, -1: none */
    int dmenu_open, dmenu_row, dmenu_n; /* the deck's TAPE TOOLS */
    const char *dmenu_items[16];
    /* SETUP > SEND: the Wi-Fi page */
    int send_open;
    const char *send_url;               /* "" while there's no Wi-Fi */
    const char *send_msg;               /* why it isn't on, if it isn't */
    int send_files, send_seen, send_going, send_sent;
    char send_name[96]; float send_part;    /* a download in progress */
    char send_last[96];
    /* ...and receiving (X there; off unless turned on) */
    int send_recv_on, send_recv_going, send_recv_n;
    char send_recv_name[96]; float send_recv_part;
    const char *send_recv_msg;          /* what happened with the last file (the Brick's words) */
    int send_recv_bad;
    /* QUICK mode */
    int quick;                          /* the stripped-down screen */
    int quick_next;                     /* the track A records on next, -1 when all four are used */
} UiState;

#define NLOOKS 4
extern const char *LOOK_NAMES[NLOOKS];     /* 0 OXIDE, 1 PORTASTUDIO, 2 CYANOTYPE, 3 PORTA ONE */
int view_default_look(void);               /* the one a fresh install opens with */
void view_set_look(int n);

void view_draw(uint32_t *fb, const UiState *u);
#define SPLASH_S 1.4   /* how long the intro runs, in seconds (any button skips it) */
void view_splash(uint32_t *fb, float t);   /* t: seconds into the intro */
void view_icon(uint32_t *fb);              /* the app icon, drawn in the middle 256 x 256 */
void view_pocket(uint32_t *fb, const UiState *u);   /* pocket mode: nearly black */

#endif
