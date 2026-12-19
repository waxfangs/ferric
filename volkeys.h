/* FERRIC - the Brick's own volume buttons. The system keeps them too (nothing is
 * grabbed); FERRIC just hears them, so they can turn its level when the sound goes
 * out through a USB adapter (which the system's volume doesn't reach). */
#ifndef FERRIC_VOLKEYS_H
#define FERRIC_VOLKEYS_H

int  volkeys_open(void);    /* how many devices with volume buttons were found */
int  volkeys_poll(void);    /* presses since last asked: +n up, -n down (holding repeats) */
void volkeys_close(void);

#endif
