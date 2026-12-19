/* SKIFF - a log file that is written out line by line (skiff-log.txt),
 * so it is complete even if the Brick is switched off without quitting. */
#ifndef SKIFF_LOG_H
#define SKIFF_LOG_H

void nlog_open(const char *path);
void nlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void nlog_close(void);

#endif
