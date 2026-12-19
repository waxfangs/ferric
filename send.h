/* FERRIC - sends mixdowns and tracks to an iPad, phone or computer on the same Wi-Fi: a small
 * web page that's only there while SETUP > SEND is open (same idea as STITCH's). It can only read the
 * files it was given, and nothing goes out to the internet.
 *
 * It never writes anything unless the person turns receiving on (send_receive_set) at the device itself.
 * Off is the default, and it goes back to off every time the page is stopped. While it is on, the page
 * gets a Send button: one file at a time is kept in uploads/, and handed to the app to turn into a tape. */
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
    /* receiving (off unless asked for) */
    int recv_on;
    int recv_going;                       /* a file is coming in right now */
    char recv_name[96]; float recv_part;
    int recv_n;                           /* files taken in since the page was opened */
    char recv_last[96];
} SendState;
void send_state(SendState *s);

/* ---- receiving ---- */
/* Does this look like something the app can use? head: the file's first bytes. If not, why holds a sentence for the page. */
typedef int (*SendAccept)(const unsigned char *head, int n, char *why, int whyn);
typedef struct { char path[320]; char name[96]; } SendUpload;   /* name: what it was called, made safe */

void send_receive_set(int on, SendAccept accept);   /* on: the page takes files (accept may be NULL: anything). Off cancels what's coming in. */
int  send_receive_on(void);
/* A finished upload waiting for the app: 1 and the details, once per file. The page waits (a while) for send_receive_done. */
int  send_receive_take(SendUpload *u);
/* The answer to show on the page for the file just taken. msg is plain text. The app deletes the file itself. */
void send_receive_done(int ok, const char *msg);

#endif
