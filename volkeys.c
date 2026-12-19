/* FERRIC - the Brick's own volume buttons (see volkeys.h). Linux only; elsewhere none are found. */
#include "volkeys.h"
#include "log.h"
#include <stdio.h>
#include <string.h>
#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

#define MAXD 4
static int fds[MAXD], nfd;

static int has_key(int fd, int code)
{
    unsigned char bits[KEY_MAX / 8 + 1];
    memset(bits, 0, sizeof(bits));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) return 0;
    return (bits[code / 8] >> (code % 8)) & 1;
}

int volkeys_open(void)
{
    for (int i = 0; i < 32 && nfd < MAXD; i++) {
        char path[32]; snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (has_key(fd, KEY_VOLUMEUP) || has_key(fd, KEY_VOLUMEDOWN)) {
            char name[64] = "";
            ioctl(fd, EVIOCGNAME(sizeof(name)), name);
            nlog("volume buttons: %s (%s)", path, name);
            fds[nfd++] = fd;
        } else close(fd);
    }
    if (!nfd) nlog("volume buttons: none found");
    return nfd;
}

int volkeys_poll(void)
{
    int d = 0;
    struct input_event ev[16];
    for (int k = 0; k < nfd; k++) {
        ssize_t n;
        while ((n = read(fds[k], ev, sizeof(ev))) > 0) {
            for (size_t i = 0; i < (size_t)n / sizeof(ev[0]); i++) {
                if (ev[i].type != EV_KEY || ev[i].value == 0) continue;   /* 1 pressed, 2 held (repeats) */
                if (ev[i].code == KEY_VOLUMEUP) d++;
                else if (ev[i].code == KEY_VOLUMEDOWN) d--;
            }
        }
    }
    return d;
}

void volkeys_close(void) { for (int k = 0; k < nfd; k++) close(fds[k]); nfd = 0; }
#else
int volkeys_open(void) { return 0; }
int volkeys_poll(void) { return 0; }
void volkeys_close(void) {}
#endif
