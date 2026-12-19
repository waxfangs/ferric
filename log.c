/* SKIFF - log file */
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include "log.h"

static FILE *lf;

void nlog_open(const char *path) { lf = fopen(path, "w"); }

void nlog(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (lf) {
        va_list cp;
        va_copy(cp, ap);
        vfprintf(lf, fmt, cp);
        va_end(cp);
        fputc('\n', lf);
        fflush(lf);
        fsync(fileno(lf));
    }
    vprintf(fmt, ap);
    putchar('\n');
    fflush(stdout);
    va_end(ap);
}

void nlog_close(void) { if (lf) { fclose(lf); lf = NULL; } }
