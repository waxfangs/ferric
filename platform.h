/* SKIFF - which machine it is running on, and how that machine is doing.
 * The same program runs on the TrimUI Brick and on a Raspberry Pi box; the
 * few things that differ (names of the outputs, power off, the chip's health)
 * ask here. SKIFF_PLATFORM=pi or =brick in the environment overrides the guess. */
#ifndef SKIFF_PLATFORM_H
#define SKIFF_PLATFORM_H

int platform_is_pi(void);

/* The chip's temperature in degrees C, or -1 if unknown. */
float platform_temp_c(void);

/* Raspberry Pi only: what the firmware reports right now.
 * low_power: the supply can't keep up; slowed: the chip is running slower
 * than it should (heat or power). Both 0 when unknown or elsewhere. */
void platform_health(int *low_power, int *slowed);

/* The name for an output that isn't a USB adapter ("BRICK", "HDMI", "JACK"). */
const char *platform_builtin_label(const char *card_name);

#endif
