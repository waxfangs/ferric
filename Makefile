.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99
# the Brick's chip
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

CORE = engine.c fx.c store.c log.c weather.c
SRC  = main.c audio.c view.c draw.c battery.c platform.c $(CORE)
HDR  = $(wildcard *.h)

ferric: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(shell sdl2-config --cflags) -o $@ $(SRC) $(shell sdl2-config --libs) -lm -lpthread

# the Brick Pro's own system: copy the Apps folder onto the SD card
trimui: ferric
> rm -rf dist && mkdir -p dist/Apps/FERRIC/tapes dist/Apps/FERRIC/mixdowns
> cp ferric README.txt trimui/launch.sh trimui/config.json trimui/icon.png trimui/controls.cfg dist/Apps/FERRIC/
> chmod +x dist/Apps/FERRIC/ferric dist/Apps/FERRIC/launch.sh

# PC-only: a whole session through the real code (no SDL needed): timing, loops, undo, saving, screens
sim: test/sim.c $(CORE) view.c draw.c $(HDR)
> $(CC) $(CFLAGS) -o sim test/sim.c $(CORE) view.c draw.c -lm -lpthread && ./sim shots

# PC-only: the real app, buttons and all, on a pretend Brick (no SDL needed).
# A scripted first session (guide, measuring, recording, looping, bounce, shelf),
# then the app opened again to check everything came back, then a run with no
# adapter plugged in that records until the tape runs out.
brick: test/brick.c test/sdl/SDL.h $(SRC) $(HDR)
> $(CC) $(CFLAGS) -Itest/sdl -o brick test/brick.c $(SRC) -lm -lpthread
> FERRIC_RUN=1 FERRIC_SHOTS=shots ./brick > brick-run1.txt; s=$$?; grep -E "^  (ok|FAIL)|^run|measured|lines up" brick-run1.txt; [ $$s -eq 0 ]
> FERRIC_RUN=2 FERRIC_SHOTS=shots ./brick > brick-run2.txt; s=$$?; grep -E "^  (ok|FAIL)|^run" brick-run2.txt; [ $$s -eq 0 ]
> FERRIC_RUN=3 FERRIC_SHOTS=shots ./brick > brick-run3.txt; s=$$?; grep -E "^  (ok|FAIL)|^run" brick-run3.txt; [ $$s -eq 0 ]

clean:
> rm -rf ferric dist sim brick shots brick-run*.txt

.PHONY: trimui clean sim brick
