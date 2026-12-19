/* FERRIC - reading sound files: WAV (8, 16, 24, 32-bit, or float) and AIFF/AIFC, any rate, any number of
 * channels (mixed to mono). MP3 and M4A are only recognised, so they can be turned away politely. */
#ifndef FERRIC_DECODE_H
#define FERRIC_DECODE_H

enum { DEC_OK, DEC_NOFILE, DEC_BAD, DEC_UNSUPPORTED };
enum { KIND_UNKNOWN, KIND_WAV, KIND_AIFF, KIND_MP3, KIND_M4A };

/* what a file is, from its first bytes (12 are enough) */
int dec_kind(const unsigned char *head, int n);

typedef struct Dec Dec;
/* err: DEC_OK, DEC_NOFILE (can't open), DEC_BAD (not a sound file, or damaged), DEC_UNSUPPORTED (a kind of sound it can't read) */
Dec *dec_open(const char *path, int *err);
int  dec_rate(const Dec *d);
long dec_frames(const Dec *d);
int  dec_channels(const Dec *d);
/* up to max frames, mixed to one channel, on the 16-bit scale (-32768 .. 32767). Returns how many, 0 at the end. */
long dec_read(Dec *d, float *mono, long max);
void dec_close(Dec *d);

#endif
