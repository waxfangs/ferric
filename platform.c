/* SKIFF - which machine it is running on, and how that machine is doing. */
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>

static int read_text(const char *path, char *buf, int size)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int n = (int)fread(buf, 1, (size_t)(size - 1), f);
    fclose(f);
    if (n <= 0) return 0;
    buf[n] = 0;
    return 1;
}

int platform_is_pi(void)
{
    static int known = -1;
    if (known >= 0) return known;
    const char *env = getenv("SKIFF_PLATFORM");
    if (env && *env) return known = !strcasecmp(env, "pi");
    char model[128];
    known = read_text("/proc/device-tree/model", model, sizeof(model)) && strstr(model, "Raspberry Pi") != NULL;
    return known;
}

float platform_temp_c(void)
{
    char buf[32];
    if (!read_text("/sys/class/thermal/thermal_zone0/temp", buf, sizeof(buf))) return -1.f;
    long milli = strtol(buf, NULL, 10);
    if (milli <= 0) return -1.f;
    return (float)milli / 1000.f;
}

/* Older kernels: the firmware's own flags. Newer: the voltage sensor's alarm. */
void platform_health(int *low_power, int *slowed)
{
    *low_power = *slowed = 0;
    if (!platform_is_pi()) return;
    char buf[64];
    if (read_text("/sys/devices/platform/soc/soc:firmware/get_throttled", buf, sizeof(buf))) {
        unsigned long v = strtoul(buf, NULL, 16);
        *low_power = (v & 0x1) != 0;
        *slowed = (v & 0x6) != 0;   /* clock capped, or throttled */
        return;
    }
    DIR *d = opendir("/sys/class/hwmon");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[300];
        snprintf(path, sizeof(path), "/sys/class/hwmon/%s/name", e->d_name);
        if (!read_text(path, buf, sizeof(buf)) || strncmp(buf, "rpi_volt", 8) != 0) continue;
        snprintf(path, sizeof(path), "/sys/class/hwmon/%s/in0_lcrit_alarm", e->d_name);
        if (read_text(path, buf, sizeof(buf))) *low_power = atoi(buf) != 0;
        break;
    }
    closedir(d);
    float t = platform_temp_c();
    if (t >= 80.f) *slowed = 1;   /* the Pi starts slowing itself down around here */
}

static int has_ci(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++) if (!strncasecmp(s, w, n)) return 1;
    return 0;
}

const char *platform_builtin_label(const char *card_name)
{
    if (!platform_is_pi()) return "BRICK";
    if (card_name && has_ci(card_name, "hdmi")) return "HDMI";
    return "JACK";
}
