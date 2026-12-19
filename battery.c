/* SKIFF - battery level */
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include "battery.h"
#include "log.h"

static char dir[512];
static int searched;

static int read_line(const char *path, char *out, int n)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = fgets(out, n, f) != NULL;
    fclose(f);
    if (ok) out[strcspn(out, "\r\n")] = 0;
    return ok;
}

/* the Brick's battery may be called axp2202-battery or similar: look for it by type */
static void find(void)
{
    searched = 1;
    DIR *d = opendir("/sys/class/power_supply");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[512], type[32];
        snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", e->d_name);
        if (read_line(path, type, sizeof(type)) && !strcmp(type, "Battery")) {
            snprintf(dir, sizeof(dir), "/sys/class/power_supply/%s", e->d_name);
            nlog("battery: %s", e->d_name);
            break;
        }
    }
    closedir(d);
    if (!dir[0]) nlog("battery: none found");
}

void battery_read(int *percent, int *charging)
{
    *percent = -1;
    *charging = 0;
    if (!searched) find();
    if (!dir[0]) return;
    char path[300], buf[32];
    snprintf(path, sizeof(path), "%s/capacity", dir);
    if (read_line(path, buf, sizeof(buf))) {
        int p = 0;
        if (sscanf(buf, "%d", &p) == 1) *percent = p < 0 ? 0 : p > 100 ? 100 : p;
    }
    snprintf(path, sizeof(path), "%s/status", dir);
    if (read_line(path, buf, sizeof(buf))) *charging = !strcmp(buf, "Charging") || !strcmp(buf, "Full");
}
