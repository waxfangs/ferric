/* SKIFF - battery level, read from the kernel (/sys/class/power_supply) */
#ifndef SKIFF_BATTERY_H
#define SKIFF_BATTERY_H

/* percent 0..100, or -1 if no battery was found; charging 1/0 */
void battery_read(int *percent, int *charging);

#endif
