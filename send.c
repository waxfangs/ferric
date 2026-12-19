/* FERRIC - the small web page behind SETUP > SEND (see send.h; shared with STITCH) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <stdint.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <ifaddrs.h>
#include "send.h"
#include "log.h"

#define CODE_LEN 5
#define MAX_CONN 16
#define MAX_UPLOAD (400LL * 1024 * 1024)   /* the biggest file the page will take */

/* ---------- the files on offer ---------- */

typedef struct { char *path, *name, *note; int kind; long long size; time_t when; uint64_t id; } File;
typedef struct { File *f; int n, cap; } List;
static List files, next;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static void list_free(List *l)
{
    for (int i = 0; i < l->n; i++) { free(l->f[i].path); free(l->f[i].name); free(l->f[i].note); }
    free(l->f);
    memset(l, 0, sizeof(*l));
}

void send_list_begin(void) { list_free(&next); }

void send_list_add(int kind, const char *path, const char *name, const char *note, long long size, time_t when)
{
    if (next.n == next.cap) {
        int cap = next.cap ? next.cap * 2 : 64;
        File *f = realloc(next.f, (size_t)cap * sizeof(File));
        if (!f) return;
        next.f = f; next.cap = cap;
    }
    File f = { strdup(path), strdup(name), strdup(note), kind, size, when, 14695981039346656037ull };
    if (!f.path || !f.name || !f.note) { free(f.path); free(f.name); free(f.note); return; }
    for (const char *p = path; *p; p++) f.id = (f.id ^ (uint8_t)*p) * 1099511628211ull;   /* the same file keeps its link */
    next.f[next.n++] = f;
}

void send_list_end(void)
{
    pthread_mutex_lock(&mu);
    List old = files; files = next;
    pthread_mutex_unlock(&mu);
    memset(&next, 0, sizeof(next));
    list_free(&old);
}


/* ---------- who's connected ---------- */

typedef struct { int fd, used, download, drain; char name[96]; long long sent, total; } Conn;
static Conn conn[MAX_CONN];
static int nconn, seen, nsent;
static char last_name[96];
static volatile int quit;
static int lfd = -1, port;
static pthread_t listener;
static int listening;
static char code[CODE_LEN + 1];

/* ---------- receiving (off unless the person turns it on at the Brick) ---------- */

static int recv_on;
static SendAccept recv_accept;
static int up_busy;                       /* one file at a time */
static char up_name[96];
static long long up_got, up_total;
static int up_n;
static char up_last[96];
static int pend_ready, pend_taken, pend_verdict;    /* a finished upload, the app has it, the answer (1 yes, 2 no) */
static char pend_msg[200];
static SendUpload pend;

/* ---------- writing ---------- */

static int put(int fd, const void *p, size_t n)
{
    const char *s = p;
    while (n) {
        ssize_t w = send(fd, s, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0 || quit) return 0;
        s += w; n -= (size_t)w;
    }
    return 1;
}

typedef struct { char *s; size_t n, cap; int bad; } Buf;

static void add(Buf *b, const char *s, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 32768) + n;
        char *t = realloc(b->s, cap);
        if (!t) { b->bad = 1; return; }
        b->s = t; b->cap = cap;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}
static void adds(Buf *b, const char *s) { add(b, s, strlen(s)); }
static void __attribute__((format(printf, 2, 3))) addf(Buf *b, const char *fmt, ...)
{
    char t[600];
    va_list ap; va_start(ap, fmt);
    vsnprintf(t, sizeof(t), fmt, ap);
    va_end(ap);
    adds(b, t);
}
static void add_html(Buf *b, const char *s)
{
    for (; *s; s++) switch (*s) {
        case '&': adds(b, "&amp;"); break;
        case '<': adds(b, "&lt;"); break;
        case '>': adds(b, "&gt;"); break;
        case '"': adds(b, "&quot;"); break;
        case '\'': adds(b, "&#39;"); break;
        default: add(b, s, 1);
    }
}
static void add_url(Buf *b, const char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (isascii(c) && (isalnum(c) || strchr("-_.~", c))) add(b, s, 1);
        else addf(b, "%%%02X", c);
    }
}

#define SAFE "Connection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"

static void plain(int fd, const char *status, const char *text)
{
    char h[700];
    int n = snprintf(h, sizeof(h), "HTTP/1.1 %s\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %zu\r\n" SAFE "\r\n%s",
                     status, strlen(text), text);
    put(fd, h, (size_t)n);
}

/* ---------- the page ---------- */

static const char *HEAD =
"<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>FERRIC</title><style>"
":root{color-scheme:dark}*{box-sizing:border-box}"
"body{margin:0 auto;max-width:820px;padding:20px 16px 60px;background:#0b0b0d;color:#d6d4cc;font:17px/1.4 -apple-system,system-ui,sans-serif}"
"h1{margin:0;color:#ffb02e;font:700 28px ui-monospace,Menlo,monospace;letter-spacing:2px}"
"h1+p{margin:6px 0 0;color:#b6b4ac}"
"h2{margin:34px 0 4px;padding-bottom:10px;color:#f2efe6;font-size:19px;border-bottom:2px dashed #ffb02e}"
"h2 span{color:#b6b4ac;font-weight:400}"
".f{display:flex;flex-wrap:wrap;align-items:center;gap:12px;padding:12px 0;border-bottom:1px solid #26262a}"
".t{flex:1 1 180px;min-width:0}.t b{display:block;color:#f2efe6;overflow-wrap:anywhere}.t small{color:#b6b4ac;overflow-wrap:anywhere}"
"a,button{display:inline-block;min-height:44px;padding:10px 16px;border-radius:8px;font-family:inherit;font-size:16px;font-weight:600;line-height:22px;text-decoration:none;cursor:pointer}"
"a{background:#ffb02e;color:#0b0b0c;border:1px solid #ffb02e}button{background:none;color:#3fd8c8;border:1px solid #2b7d75}"
"audio{flex:1 1 100%;width:100%}.no{flex:1 1 100%;margin:0;color:#b6b4ac}"
"footer{margin-top:34px;color:#b6b4ac;font-size:15px}"
"input[type=file]{flex:1 1 100%;color:#d6d4cc;font:inherit}progress{flex:1 1 100%;width:100%}"
"</style><h1>FERRIC</h1><p>Tap Download and it lands in your Downloads. On an iPad that's in the Files app.</p>";

static const char *TAIL =
"<footer>Keep the SEND screen open on the Brick while you download.<br>"
"Mixdowns are one stereo file per tape (SHELF, SELECT, mix down). Tracks are the four mono tracks of a tape, to bring into a DAW.</footer><script>"
"document.addEventListener('click',function(e){var b=e.target;if(b.tagName!='BUTTON')return;var f=b.parentNode,m=f.querySelector('audio,.no');"
"if(m){if(m.pause)m.pause();m.remove();b.textContent='Play';return}"
"document.querySelectorAll('audio').forEach(function(x){x.pause()});"
"m=document.createElement('audio');m.controls=true;"
"m.onerror=function(){if(!m.parentNode)return;var p=document.createElement('p');p.className='no';p.textContent=\"This browser can't play this file, but you can still download it.\";m.replaceWith(p)};"
"m.src=b.dataset.p;f.appendChild(m);b.textContent='Close';var r=m.play();if(r)r.catch(function(){})})"
"</script></html>";

static void size_text(char *b, int n, long long s)
{
    if (s >= 1000000000) snprintf(b, n, "%.1f GB", s / 1e9);
    else if (s >= 1000000) snprintf(b, n, "%.1f MB", s / 1e6);
    else snprintf(b, n, "%lld KB", (s + 999) / 1000);
}

static void page(int fd, int head)
{
    static const char *title[SEND_KINDS] = { "Mixdowns and taped output", "Tracks, one WAV each" };
    Buf b = { 0 };
    adds(&b, HEAD);
    pthread_mutex_lock(&mu);
    if (recv_on) {   /* only while the person has turned receiving on at the Brick */
        adds(&b, "<h2>Send to the Brick</h2><div class=f><p class=no>Choose a WAV or AIFF file. It becomes a new tape on the Brick, with the sound on track 1.</p>"
                 "<input type=file id=uf accept='.wav,.aif,.aiff,audio/wav,audio/x-wav,audio/aiff,audio/x-aiff'>"
                 "<button id=ub>Send</button><progress id=upr max=1 value=0 hidden></progress><p class=no id=um></p></div><script>"
                 "document.getElementById('ub').onclick=function(){var i=document.getElementById('uf'),f=i.files[0],m=document.getElementById('um'),p=document.getElementById('upr'),b=this;"
                 "if(!f){m.textContent='Choose a file first.';return}var x=new XMLHttpRequest();x.open('POST','/");
        adds(&b, code);
        adds(&b, "/u');x.setRequestHeader('X-Ferric-Upload','1');x.setRequestHeader('X-Ferric-Name',encodeURIComponent(f.name));"
                 "x.setRequestHeader('Content-Type','application/octet-stream');"
                 "x.upload.onprogress=function(e){if(e.lengthComputable){p.hidden=false;p.value=e.loaded/e.total}};"
                 "x.onload=function(){p.hidden=true;b.disabled=false;m.textContent=x.responseText||('Error '+x.status)};"
                 "x.onerror=function(){p.hidden=true;b.disabled=false;m.textContent=\"It didn't get through. Is the Brick's SEND screen still open, and receiving on?\"};"
                 "b.disabled=true;m.textContent='Sending '+f.name+'...';x.send(f)}</script>");
    }
    for (int k = 0; k < SEND_KINDS; k++) {
        int n = 0;
        for (int i = 0; i < files.n; i++) n += files.f[i].kind == k;
        if (!n) continue;
        addf(&b, "<h2>%s <span>%d</span></h2>", title[k], n);
        for (int i = 0; i < files.n; i++) {
            const File *f = &files.f[i];
            if (f->kind != k) continue;
            char sz[32], when[40] = "", link[80];
            struct tm tm;
            size_text(sz, sizeof(sz), f->size);
            if (localtime_r(&f->when, &tm)) strftime(when, sizeof(when), " &middot; %b %e, %H:%M", &tm);
            snprintf(link, sizeof(link), "%016llx", (unsigned long long)f->id);
            adds(&b, "<div class=f><div class=t><b>"); add_html(&b, f->name);
            addf(&b, "</b><small>%s%s", sz, when);
            if (f->note[0]) { adds(&b, " &middot; "); add_html(&b, f->note); }
            addf(&b, "</small></div><button data-p='/%s/p/%s/", code, link);
            add_url(&b, f->name);
            addf(&b, "'>Play</button><a download href='/%s/d/%s/", code, link);
            add_url(&b, f->name);
            adds(&b, "'>Download</a></div>");
        }
    }
    if (!files.n) adds(&b, "<h2>Nothing here yet</h2><p>Record something on the Brick, then open SEND again.</p>");
    pthread_mutex_unlock(&mu);
    adds(&b, TAIL);
    if (b.bad) { free(b.s); plain(fd, "500 Error", "The Brick ran out of memory."); return; }
    char h[400];
    int n = snprintf(h, sizeof(h), "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n" SAFE "\r\n", b.n);
    if (put(fd, h, (size_t)n) && !head) put(fd, b.s, b.n);
    free(b.s);
}

/* ---------- a file ---------- */

static const char *type_of(const char *name)
{
    static const char *t[][2] = { { ".mp4", "video/mp4" }, { ".m4v", "video/mp4" }, { ".mov", "video/quicktime" }, { ".mkv", "video/x-matroska" },
        { ".avi", "video/x-msvideo" }, { ".ts", "video/mp2t" }, { ".3gp", "video/3gpp" }, { ".wav", "audio/wav" }, { ".aif", "audio/aiff" },
        { ".aiff", "audio/aiff" }, { ".mp3", "audio/mpeg" }, { ".m4a", "audio/mp4" }, { ".aac", "audio/aac" }, { ".flac", "audio/flac" },
        { ".ogg", "audio/ogg" }, { ".opus", "audio/ogg" }, { ".caf", "audio/x-caf" } };
    const char *e = strrchr(name, '.');
    for (size_t i = 0; e && i < sizeof(t) / sizeof(t[0]); i++) if (!strcasecmp(e, t[i][0])) return t[i][1];
    return "application/octet-stream";
}

/* the value of a header in the request, "" if it isn't there */
static void header(const char *req, const char *name, char *v, int n)
{
    v[0] = 0;
    size_t len = strlen(name);
    for (const char *l = strstr(req, "\r\n"); l; l = strstr(l, "\r\n")) {
        l += 2;
        if (strncasecmp(l, name, len) || l[len] != ':') continue;
        l += len + 1;
        while (*l == ' ' || *l == '\t') l++;
        int i = 0;
        while (l[i] && l[i] != '\r' && i < n - 1) { v[i] = l[i]; i++; }
        v[i] = 0;
        return;
    }
}

/* "bytes=a-b", "bytes=a-" or "bytes=-n": 1 a part, 0 the whole file, -1 outside the file */
static int part_of(const char *r, long long size, long long *a, long long *b)
{
    *a = 0; *b = size - 1;
    if (strncmp(r, "bytes=", 6) || strchr(r, ',')) return 0;
    r += 6;
    char *e;
    errno = 0;
    if (*r == '-') {
        if (!isdigit((unsigned char)r[1])) return 0;
        long long n = strtoll(r + 1, &e, 10);
        if (*e) return 0;
        if (errno || n > size) n = size;
        if (n <= 0) return -1;
        *a = size - n;
        return 1;
    }
    if (!isdigit((unsigned char)*r)) return 0;
    *a = strtoll(r, &e, 10);
    if (*e != '-') return 0;
    if (errno) return -1;
    r = e + 1;
    if (*r) {
        if (!isdigit((unsigned char)*r)) return 0;
        long long to = strtoll(r, &e, 10);
        if (*e || to < *a) return 0;
        if (!errno && to < *b) *b = to;
    }
    return *a >= size ? -1 : 1;
}

static void file(Conn *c, const char *req, const char *path, const char *name, int download, int head)
{
    int in = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (in < 0 || fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (in >= 0) close(in);
        plain(c->fd, "404 Not Found", "That file isn't on the card any more. Open SEND on the Brick again, then reload this page.");
        return;
    }
    long long size = st.st_size, a, b;
    char range[100], ifr[100], tag[60], h[300];
    snprintf(tag, sizeof(tag), "\"%llx-%llx\"", (unsigned long long)size, (unsigned long long)st.st_mtime);
    header(req, "Range", range, sizeof(range));
    header(req, "If-Range", ifr, sizeof(ifr));
    if (ifr[0] && strcmp(ifr, tag)) range[0] = 0;                /* the file changed: from the start */
    int part = part_of(range, size, &a, &b);
    if (!part) { a = 0; b = size - 1; }                          /* asked for in a way it doesn't know: all of it */
    if (part < 0) {
        int n = snprintf(h, sizeof(h), "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%lld\r\nContent-Length: 0\r\n" SAFE "\r\n", size);
        put(c->fd, h, (size_t)n);
        close(in);
        return;
    }
    Buf o = { 0 };
    addf(&o, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\nAccept-Ranges: bytes\r\nETag: %s\r\nCache-Control: no-cache\r\n" SAFE,
         part ? "206 Partial Content" : "200 OK", type_of(path), b - a + 1, tag);
    if (part) addf(&o, "Content-Range: bytes %lld-%lld/%lld\r\n", a, b, size);
    adds(&o, download ? "Content-Disposition: attachment; filename*=UTF-8''" : "Content-Disposition: inline; filename*=UTF-8''");
    add_url(&o, name);
    adds(&o, "\r\n\r\n");
    int ok = !o.bad && put(c->fd, o.s, o.n);
    free(o.s);
    if (ok && !head) {
        if (download) {
            pthread_mutex_lock(&mu);
            snprintf(c->name, sizeof(c->name), "%s", name);
            c->sent = a; c->total = size; c->download = 1;
            pthread_mutex_unlock(&mu);
            nlog("send: %s from %lld of %lld", name, a, size);
        }
        size_t cap = 128 * 1024;
        char *buf = malloc(cap);
        long long left = b - a + 1;
        ok = buf && lseek(in, (off_t)a, SEEK_SET) >= 0;
        while (ok && left > 0 && !quit) {
            ssize_t n = read(in, buf, left < (long long)cap ? (size_t)left : cap);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0 || !put(c->fd, buf, (size_t)n)) { ok = 0; break; }
            left -= n;
            pthread_mutex_lock(&mu);
            c->sent += n;
            pthread_mutex_unlock(&mu);
        }
        free(buf);
        if (download) {
            int all = ok && !left && b == size - 1;
            pthread_mutex_lock(&mu);
            c->download = 0;
            if (all) { nsent++; snprintf(last_name, sizeof(last_name), "%s", name); }
            pthread_mutex_unlock(&mu);
            nlog("send: %s %s", name, all ? "sent" : "stopped before its end");
        }
    }
    close(in);
}

/* ---------- a file coming in ---------- */

/* what the page called it, made safe to keep: plain letters, digits, space . - _ (and nothing that climbs out of uploads/) */
static void safe_name(const char *raw, char *out, int n)
{
    char dec[300];
    int k = 0;
    for (int i = 0; raw[i] && k < (int)sizeof(dec) - 1; i++) {
        if (raw[i] == '%' && isxdigit((unsigned char)raw[i + 1]) && isxdigit((unsigned char)raw[i + 2])) {
            char h[3] = { raw[i + 1], raw[i + 2], 0 };
            dec[k++] = (char)strtol(h, NULL, 16);
            i += 2;
        } else dec[k++] = raw[i];
    }
    dec[k] = 0;
    int o = 0, last_dash = 0;
    for (int i = 0; dec[i] && o < n - 1 && o < 60; i++) {
        unsigned char c = (unsigned char)dec[i];
        if (c >= 0x80) continue;                                          /* accents and the like: left out */
        int ok = isalnum(c) || c == ' ' || c == '.' || c == '-' || c == '_';
        if (!ok) { if (o && !last_dash) out[o++] = '-'; last_dash = 1; continue; }
        if ((c == '.' || c == ' ') && o == 0) continue;                  /* no hidden files, no leading space */
        out[o++] = (char)c; last_dash = c == '-';
    }
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '.' || out[o - 1] == '-')) o--;
    out[o] = 0;
    if (!o) snprintf(out, (size_t)n, "upload");
}

static int write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 0;
        p += w; n -= (size_t)w;
    }
    return 1;
}

static int receiving_now(void) { pthread_mutex_lock(&mu); int r = recv_on; pthread_mutex_unlock(&mu); return r; }

/* POST /code/u : the file is the body. hdr: the request's headers; body: what came with them already. */
static void upload(Conn *c, const char *hdr, const char *body, size_t have)
{
    char v[300];
    header(hdr, "Content-Length", v, sizeof(v));
    char *e;
    errno = 0;
    long long len = v[0] ? strtoll(v, &e, 10) : 0;
    if (!v[0] || *e || errno || len <= 0) { plain(c->fd, "411 Length Required", "The file's size wasn't given."); c->drain = 1; return; }
    if (len > MAX_UPLOAD) { plain(c->fd, "413 Too Large", "That file is too big for the Brick to take (400 MB at most)."); c->drain = 1; return; }
    header(hdr, "X-Ferric-Upload", v, sizeof(v));
    if (strcmp(v, "1")) { plain(c->fd, "400 Bad Request", "Use the Send button on the FERRIC page."); c->drain = 1; return; }
    char raw[300], name[96];
    header(hdr, "X-Ferric-Name", raw, sizeof(raw));
    safe_name(raw, name, sizeof(name));

    pthread_mutex_lock(&mu);
    int on = recv_on, busy = up_busy;
    SendAccept accept = recv_accept;
    if (on && !busy) { up_busy = 1; up_got = 0; up_total = len; snprintf(up_name, sizeof(up_name), "%s", name); }
    pthread_mutex_unlock(&mu);
    if (!on) { plain(c->fd, "403 Not Receiving", "The Brick isn't receiving right now. On the Brick's SEND screen, press X to turn it on."); c->drain = 1; return; }
    if (busy) { plain(c->fd, "409 Busy", "The Brick is still taking in another file. Try again in a moment."); c->drain = 1; return; }

    int fd = -1;
    char part[64] = "uploads/.in-upload.part", final[320] = "";
    char *buf = NULL;
    struct statvfs fs;
    char why[200] = "";
    unsigned char first[16];
    size_t nfirst = 0;
    long long got = 0;
    const char *bad = NULL, *badtext = NULL;       /* status and text of a refusal */

    if (statvfs(".", &fs) == 0 && (long long)fs.f_bavail * (long long)fs.f_frsize < len + 64LL * 1024 * 1024) {
        bad = "507 Card Full"; badtext = "There isn't room on the Brick's card for that file."; c->drain = 1;
        goto out;
    }
    header(hdr, "Expect", v, sizeof(v));
    if (!strncasecmp(v, "100-continue", 12)) put(c->fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);

    /* the first bytes say what it is */
    for (size_t i = 0; i < have && nfirst < sizeof(first); i++) first[nfirst++] = (unsigned char)body[i];
    while (nfirst < 12 && (long long)nfirst < len) {
        ssize_t r = recv(c->fd, first + nfirst, 12 - nfirst, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0 || quit) goto out;
        nfirst += (size_t)r;
        have = 0;
    }
    if (nfirst < 12) { bad = "415 Unsupported"; badtext = "That file is too small to be a sound."; c->drain = 1; goto out; }
    if (accept && !accept(first, (int)nfirst, why, sizeof(why))) {
        bad = "415 Unsupported"; badtext = why[0] ? why : "FERRIC can't use that file."; c->drain = 1; goto out;
    }

    mkdir("uploads", 0755);
    fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    buf = malloc(128 * 1024);
    if (fd < 0 || !buf) { bad = "500 Error"; badtext = "The Brick couldn't make room for the file."; c->drain = 1; goto out; }
    /* what's already in hand: the bytes that came with the headers (first[] holds the start of them, or the start read above) */
    if (have > 0) {
        size_t n = have < (size_t)len ? have : (size_t)len;
        if (!write_all(fd, body, n)) { bad = "507 Card Full"; badtext = "The Brick couldn't write the file to its card."; goto out; }
        got = (long long)n;
    } else {
        if (!write_all(fd, (const char *)first, nfirst)) { bad = "507 Card Full"; badtext = "The Brick couldn't write the file to its card."; goto out; }
        got = (long long)nfirst;
    }
    while (got < len) {
        if (quit || !receiving_now()) { bad = "403 Not Receiving"; badtext = "Receiving was turned off on the Brick."; goto out; }
        size_t want = (size_t)(len - got < 128 * 1024 ? len - got : 128 * 1024);
        ssize_t r = recv(c->fd, buf, want, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { bad = "408 Stopped"; badtext = "The upload stopped part way."; goto out; }
        if (!write_all(fd, buf, (size_t)r)) { bad = "507 Card Full"; badtext = "The Brick couldn't write the file to its card."; goto out; }
        got += r;
        pthread_mutex_lock(&mu);
        up_got = got;
        pthread_mutex_unlock(&mu);
    }
    if (close(fd) != 0) { fd = -1; bad = "507 Card Full"; badtext = "The Brick couldn't write the file to its card."; goto out; }
    fd = -1;

    /* whole: hand it to the app and wait for its answer */
    snprintf(final, sizeof(final), "uploads/%s", name);
    remove(final);
    if (rename(part, final) != 0) { bad = "500 Error"; badtext = "The Brick couldn't keep the file."; goto out; }
    nlog("send: received %s, %lld bytes", name, got);
    pthread_mutex_lock(&mu);
    snprintf(pend.path, sizeof(pend.path), "%s", final);
    snprintf(pend.name, sizeof(pend.name), "%s", name);
    pend_taken = 0; pend_verdict = 0; pend_msg[0] = 0; pend_ready = 1;
    pthread_mutex_unlock(&mu);
    int verdict = 0, taken = 0;
    char msg[200] = "";
    for (int i = 0; i < 3600 && !quit; i++) {            /* up to three minutes */
        pthread_mutex_lock(&mu);
        verdict = pend_verdict; taken = pend_taken;
        if (verdict) snprintf(msg, sizeof(msg), "%s", pend_msg);
        pthread_mutex_unlock(&mu);
        if (verdict) break;
        usleep(50000);
    }
    pthread_mutex_lock(&mu);
    pend_ready = 0;
    pthread_mutex_unlock(&mu);
    if (!verdict && !taken) remove(final);               /* nobody picked it up */
    if (verdict == 1) plain(c->fd, "200 OK", msg[0] ? msg : "Received.");
    else if (verdict == 2) plain(c->fd, "422 Not Used", msg[0] ? msg : "The Brick couldn't use that file.");
    else if (taken && !quit) plain(c->fd, "202 Accepted", "Received. The Brick is still working on it: look at its screen.");
    goto done;

out:
    if (fd >= 0) close(fd);
    remove(part);
    if (bad) plain(c->fd, bad, badtext);
done:
    free(buf);
    pthread_mutex_lock(&mu);
    up_busy = 0;
    pthread_mutex_unlock(&mu);
}

/* ---------- a request ---------- */

static void answer(Conn *c)
{
    char req[8192];
    size_t n = 0;
    for (;;) {
        if (n == sizeof(req) - 1) { plain(c->fd, "431 Too Large", "Too long"); return; }
        ssize_t r = recv(c->fd, req + n, sizeof(req) - 1 - n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0 || quit) return;
        n += (size_t)r;
        req[n] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    char method[8], url[1600];
    if (sscanf(req, "%7s %1599s", method, url) != 2) { plain(c->fd, "400 Bad Request", "?"); return; }
    int head = !strcmp(method, "HEAD");
    int post = !strcmp(method, "POST");
    if (post && !receiving_now()) post = 0;     /* send-only unless the person turned receiving on at the Brick */
    if (!head && !post && strcmp(method, "GET")) { plain(c->fd, "405 Method Not Allowed", "This page only sends files."); return; }
    char *q = strchr(url, '?');
    if (q) *q = 0;
    if (url[0] != '/' || strncmp(url + 1, code, CODE_LEN) || (url[1 + CODE_LEN] && url[1 + CODE_LEN] != '/')) {
        /* browsers ask for these by themselves; anything else is a wrong code, and guessing is made slow */
        if (strcmp(url, "/") && strcmp(url, "/favicon.ico") && strncmp(url, "/apple-touch-icon", 17))
            for (int i = 0; i < 20 && !quit; i++) usleep(50000);
        plain(c->fd, "404 Not Found", "Scan the code on the Brick's SEND screen again, or type the whole address, with the letters at its end.");
        return;
    }
    const char *p = url + 1 + CODE_LEN;
    if (post) {
        if (strcmp(p, "/u")) { plain(c->fd, "405 Method Not Allowed", "This page only sends files."); return; }
        char *he = strstr(req, "\r\n\r\n");
        size_t hl = (size_t)(he - req) + 2;                 /* the headers, up to and including the last line's end */
        char *hdr = malloc(hl + 1);
        if (!hdr) { plain(c->fd, "500 Error", "The Brick ran out of memory."); return; }
        memcpy(hdr, req, hl); hdr[hl] = 0;
        size_t used = (size_t)(he + 4 - req);
        upload(c, hdr, req + used, n > used ? n - used : 0);
        free(hdr);
        return;
    }
    if (!p[0] || !strcmp(p, "/")) {
        pthread_mutex_lock(&mu); seen = 1; pthread_mutex_unlock(&mu);
        page(c->fd, head);
        return;
    }
    if (p[1] && strchr("dp", p[1]) && p[2] == '/') {
        char *e;
        uint64_t id = strtoull(p + 3, &e, 16);
        char *path = NULL, *name = NULL;
        pthread_mutex_lock(&mu);
        for (int i = 0; e == p + 19 && i < files.n; i++)
            if (files.f[i].id == id) { path = strdup(files.f[i].path); name = strdup(files.f[i].name); break; }
        pthread_mutex_unlock(&mu);
        if (path && name) file(c, req, path, name, p[1] == 'd', head);
        else if (path || name) plain(c->fd, "500 Error", "The Brick ran out of memory.");
        if (path || name) { free(path); free(name); return; }
    }
    plain(c->fd, "404 Not Found", "That isn't here any more. Go back and reload the page.");
}

static void *conn_run(void *arg)
{
    Conn *c = arg;
    answer(c);
    if (!quit) {                /* let the last of it arrive before hanging up */
        shutdown(c->fd, SHUT_WR);
        struct timeval tv = { 5, 0 };
        setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        char t[4096];
        long long left = c->drain ? 64LL * 1024 * 1024 : 32768;   /* a refused upload: let the rest go by, so the answer isn't lost */
        for (ssize_t r; left > 0 && !quit && (r = recv(c->fd, t, sizeof(t), 0)) > 0; ) left -= r;
    }
    pthread_mutex_lock(&mu);
    close(c->fd);
    c->used = 0;
    nconn--;
    pthread_mutex_unlock(&mu);
    return NULL;
}

static void *listen_run(void *arg)
{
    (void)arg;
    while (!quit) {
        struct pollfd pf = { lfd, POLLIN, 0 };
        if (poll(&pf, 1, 100) <= 0) continue;
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0) { usleep(20000); continue; }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        struct timeval in = { 10, 0 }, out = { 60, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &in, sizeof(in));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &out, sizeof(out));
        Conn *c = NULL;
        pthread_mutex_lock(&mu);
        for (int i = 0; i < MAX_CONN && !c; i++) if (!conn[i].used) c = &conn[i];
        if (c) { memset(c, 0, sizeof(*c)); c->fd = fd; c->used = 1; nconn++; }
        pthread_mutex_unlock(&mu);
        if (!c) { plain(fd, "503 Busy", "The Brick is busy. Try again in a moment."); close(fd); continue; }
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_t th;
        if (pthread_create(&th, &at, conn_run, c) != 0) {
            pthread_mutex_lock(&mu); close(fd); c->used = 0; nconn--; pthread_mutex_unlock(&mu);
        }
        pthread_attr_destroy(&at);
    }
    return NULL;
}

/* ---------- receiving: the app's side ---------- */

void send_receive_set(int on, SendAccept accept)
{
    pthread_mutex_lock(&mu);
    recv_on = on ? 1 : 0;
    recv_accept = on ? accept : NULL;
    pthread_mutex_unlock(&mu);
    if (on) {
        mkdir("uploads", 0755);
        remove("uploads/.in-upload.part");
    }
    nlog("send: receiving %s", on ? "ON" : "off");
}

int send_receive_on(void) { return receiving_now(); }

int send_receive_take(SendUpload *u)
{
    int r = 0;
    pthread_mutex_lock(&mu);
    if (pend_ready && !pend_taken && !pend_verdict) { *u = pend; pend_taken = 1; r = 1; }
    pthread_mutex_unlock(&mu);
    return r;
}

void send_receive_done(int ok, const char *msg)
{
    pthread_mutex_lock(&mu);
    snprintf(pend_msg, sizeof(pend_msg), "%s", msg ? msg : "");
    pend_verdict = ok ? 1 : 2;
    if (ok) { up_n++; snprintf(up_last, sizeof(up_last), "%s", pend.name); }
    pthread_mutex_unlock(&mu);
}

/* ---------- on and off ---------- */

static void make_code(void)
{
    static const char *abc = "abcdefghjkmnpqrstuvwxyz23456789";      /* nothing that looks like something else */
    uint8_t r[CODE_LEN] = { 0 };
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC), ok = fd >= 0 && read(fd, r, sizeof(r)) == (ssize_t)sizeof(r);
    if (fd >= 0) close(fd);
    if (!ok) for (int i = 0; i < CODE_LEN; i++) r[i] = (uint8_t)((unsigned)time(NULL) * 2654435761u >> (i * 5)) ^ (uint8_t)getpid();
    for (int i = 0; i < CODE_LEN; i++) code[i] = abc[r[i] % 31];
    code[CODE_LEN] = 0;
}

int send_on(void) { return listening; }
int send_port(void) { return port; }
const char *send_code(void) { return code; }

int send_start(char *err, int errn)
{
    if (listening) return 1;
    if (!code[0]) make_code();                /* the same until FERRIC is closed, so an open page keeps working */
    lfd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (lfd < 0) { snprintf(err, errn, "The network isn't available"); nlog("send: socket: %s", strerror(errno)); return 0; }
    int yes = 1, ok = 0;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    for (port = 8080; port < 8090; port++) {
        struct sockaddr_in a = { 0 };
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons((uint16_t)port);
        if (bind(lfd, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(lfd, 16) == 0) { ok = 1; break; }
    }
    quit = 0;
    seen = nsent = 0; last_name[0] = 0;
    pthread_mutex_lock(&mu);
    recv_on = 0; recv_accept = NULL; up_busy = 0; up_n = 0; up_last[0] = 0; pend_ready = pend_taken = pend_verdict = 0;
    pthread_mutex_unlock(&mu);
    if (ok) ok = pthread_create(&listener, NULL, listen_run, NULL) == 0;
    if (!ok) { snprintf(err, errn, "Couldn't start sending"); nlog("send: %s", strerror(errno)); close(lfd); lfd = -1; return 0; }
    listening = 1;
    nlog("send: on, port %d, %d files", port, files.n);
    return 1;
}

void send_stop(void)
{
    if (!listening) return;
    quit = 1;
    pthread_join(listener, NULL);
    close(lfd);
    lfd = -1;
    for (;;) {                                /* everyone off the line, then wait until they've let go */
        pthread_mutex_lock(&mu);
        int n = nconn;
        for (int i = 0; i < MAX_CONN; i++) if (conn[i].used) shutdown(conn[i].fd, SHUT_RDWR);
        pthread_mutex_unlock(&mu);
        if (!n) break;
        usleep(10000);
    }
    listening = 0;
    pthread_mutex_lock(&mu);
    recv_on = 0; recv_accept = NULL;
    pthread_mutex_unlock(&mu);
    nlog("send: off, %d sent", nsent);
}

const char *send_url(double now)
{
    static char url[64], was[64];
    static double at = -10;
    if (now - at < 2) return url;
    at = now;
    struct ifaddrs *all, *i;
    char ip[INET_ADDRSTRLEN] = "", wifi[INET_ADDRSTRLEN] = "";
    if (getifaddrs(&all) == 0) {
        for (i = all; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
            if (!(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_RUNNING) || (i->ifa_flags & IFF_LOOPBACK)) continue;
            struct in_addr in = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
            if (ntohl(in.s_addr) >> 16 == 0xa9fe) continue;          /* 169.254: no real address yet */
            inet_ntop(AF_INET, &in, !strncmp(i->ifa_name, "wl", 2) ? wifi : ip, INET_ADDRSTRLEN);
        }
        freeifaddrs(all);
    }
    const char *use = wifi[0] ? wifi : ip;
    if (use[0]) snprintf(url, sizeof(url), "http://%s:%d/%s", use, port, code);
    else url[0] = 0;
    if (strcmp(url, was)) { nlog("send: %s", use[0] ? use : "no Wi-Fi"); snprintf(was, sizeof(was), "%s", url); }
    return url;
}

void send_state(SendState *s)
{
    memset(s, 0, sizeof(*s));
    pthread_mutex_lock(&mu);
    s->seen = seen; s->sent = nsent;
    s->recv_on = recv_on; s->recv_going = up_busy; s->recv_n = up_n;
    snprintf(s->recv_name, sizeof(s->recv_name), "%s", up_name);
    s->recv_part = up_total > 0 ? (float)((double)up_got / (double)up_total) : 0.f;
    snprintf(s->recv_last, sizeof(s->recv_last), "%s", up_last);
    snprintf(s->last, sizeof(s->last), "%s", last_name);
    for (int i = 0; i < MAX_CONN; i++) {
        if (!conn[i].used || !conn[i].download) continue;
        if (s->going < SEND_SHOW) {
            snprintf(s->now[s->going].name, sizeof(s->now[0].name), "%s", conn[i].name);
            s->now[s->going].part = conn[i].total ? (float)((double)conn[i].sent / (double)conn[i].total) : 0;
        }
        s->going++;
    }
    pthread_mutex_unlock(&mu);
}
