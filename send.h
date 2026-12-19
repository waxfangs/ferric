/* FERRIC - sends mixdowns and tracks to an iPad, phone or computer on the same Wi-Fi: a small
 * web page that's only there while SETUP > SEND is open (same idea as STITCH's). It can only read the
 * files it was given; it never writes, and nothing goes out to the internet. */
#ifndef FERRIC_SEND_H
#define FERRIC_SEND_H
#include <time.h>

enum { SEND_MIX, SEND_TRACK, SEND_KINDS };   /* mixdowns and taped output, a tape's tracks */

/* the files to offer (copied). Call send_list_begin, send_list_add for each, send_list_end. */
void send_list_begin(void);
/* name: what the file is called when it's downloaded; note: a little grey text beside it (the tape's name, say) */
void send_list_add(int kind, const char *path, const char *name, const char *note, long long size, time_t when);
void send_list_end(void);

int  send_start(char *err, int errn);     /* 1 if the page is there */
void send_stop(void);                     /* cuts off anything still going */
int  send_on(void);
int  send_port(void);
const char *send_code(void);              /* the letters at the end of the address (for tests) */

/* the address to open, "" while there's no Wi-Fi. Looks again every 2 seconds. */
const char *send_url(double now);

#define SEND_SHOW 3
typedef struct {
    int seen;                             /* someone has opened the page */
    int going;                            /* downloads right now */
    struct { char name[96]; float part; } now[SEND_SHOW];
    int sent;                             /* finished downloads since the page was opened */
    char last[96];
} SendState;
void send_state(SendState *s);

#endif
