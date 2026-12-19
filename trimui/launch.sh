#!/bin/sh
# FERRIC on the stock TrimUI system (Brick Pro).
# Everything FERRIC writes (settings, tapes, mixdowns, logs) stays in this folder.
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR" || exit 1
export SKIFF_PLATFORM=trimui-stock
export LD_LIBRARY_PATH="$DIR/lib:/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
export HOME="$DIR"
chmod +x ./ferric 2>/dev/null
mkdir -p tapes mixdowns erased

# SKIFF, GRAFT or RASTER already know this pad's buttons? Borrow them.
for app in SKIFF GRAFT RASTER ETHER; do
    if [ ! -f "$DIR/pad.cfg" ] && [ -f "$DIR/../$app/pad.cfg" ]; then
        cp "$DIR/../$app/pad.cfg" "$DIR/pad.cfg"
    fi
done

# The screen was switched off and the app stopped unexpectedly? Switch it back on.
restore_backlight() {
    if [ -f "$DIR/.backlight-saved" ]; then
        read bl_path bl_val < "$DIR/.backlight-saved"
        [ -n "$bl_path" ] && [ -n "$bl_val" ] && echo "$bl_val" > "$bl_path" 2>/dev/null
        rm -f "$DIR/.backlight-saved"
    fi
}
restore_backlight

# The Brick's own output: the stock system only opens the codec's DAC volume
# while its own player runs, so FERRIC opens it here and puts it back when it ends.
MIX_SAVED="$DIR/.mixer-saved"
mixer_open() {
    command -v amixer >/dev/null 2>&1 || return
    v=$(amixer -c 0 sget 'DAC volume' 2>/dev/null | sed -n 's/.*Front Left: \([0-9]*\).*/\1/p')
    [ -z "$v" ] && return
    [ -f "$MIX_SAVED" ] || echo "$v" > "$MIX_SAVED"
    if [ "$v" -lt 120 ]; then amixer -c 0 sset 'DAC volume' 160 >/dev/null 2>&1; fi
}
mixer_restore() {
    [ -f "$MIX_SAVED" ] || return
    read v < "$MIX_SAVED"
    [ -n "$v" ] && amixer -c 0 sset 'DAC volume' "$v" >/dev/null 2>&1
    rm -f "$MIX_SAVED"
}
mixer_restore   # left over from a run that didn't finish? put it back first

# A note of what this system looks like, for when something needs fixing.
{
    echo "=== FERRIC launch $(date)"
    uname -a
    echo "--- sound cards"; cat /proc/asound/cards
    echo "--- SDL"; ls -l /usr/lib/libSDL2* /usr/trimui/lib/libSDL2* 2>&1
    echo "--- input"; cat /proc/bus/input/devices 2>/dev/null | grep -E "^N:|^H:"
    echo "--- backlight"; ls /sys/class/backlight 2>&1
} > launch-log.txt 2>&1

# Full speed while FERRIC runs keeps the sound from catching (see controls.cfg:
# full_speed = 0 saves battery, at a small risk of the odd pop).
FULL=$(sed -n 's/^ *full_speed *= *\([0-9]\).*/\1/p' "$DIR/controls.cfg" 2>/dev/null)
[ -z "$FULL" ] && FULL=1
SAVED="$DIR/.cpu-saved"
SYS="${FERRIC_SYS:-/sys}"   # (tests point this at a pretend system)
cpu_report() {
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        echo "  $p: $(cat $p/scaling_governor) $(cat $p/scaling_min_freq 2>/dev/null)-$(cat $p/scaling_max_freq 2>/dev/null) kHz, now $(cat $p/scaling_cur_freq 2>/dev/null)"
    done
    n=0; off=0
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] || continue
        n=$((n + 1)); [ "$(cat $s)" = "1" ] && off=$((off + 1))
    done
    echo "  deep naps: $n states, $off switched off"
}
cpu_fast() {
    # note everything first, then change it: several of these paths are the same setting
    : > "$SAVED"
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        echo "gov $p $(cat $p/scaling_governor)" >> "$SAVED"
        echo "min $p $(cat $p/scaling_min_freq)" >> "$SAVED"
    done
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] && echo "idle $s $(cat $s)" >> "$SAVED"
    done
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        grep -qw performance "$p/scaling_available_governors" 2>/dev/null && echo performance > "$p/scaling_governor" 2>/dev/null
        cat "$p/cpuinfo_max_freq" > "$p/scaling_min_freq" 2>/dev/null
    done
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] && echo 1 > "$s" 2>/dev/null
    done
}
cpu_restore() {
    [ -f "$SAVED" ] || return
    while read kind path val; do
        case "$kind" in
            gov) echo "$val" > "$path/scaling_governor" 2>/dev/null ;;
            min) echo "$val" > "$path/scaling_min_freq" 2>/dev/null ;;
            idle) echo "$val" > "$path" 2>/dev/null ;;
        esac
    done < "$SAVED"
    rm -f "$SAVED"
}
cpu_restore   # left over from a run that didn't finish? put it back first
trap 'cpu_restore; restore_backlight; mixer_restore; sync; exit' INT TERM HUP

{ echo "--- cpu before"; cpu_report; } >> launch-log.txt 2>&1
[ "$FULL" = "1" ] && cpu_fast
{ echo "--- cpu while FERRIC runs (full_speed $FULL)"; cpu_report; } >> launch-log.txt 2>&1

mixer_open
{ echo "--- the built-in output"; amixer -c 0 sget 'DAC volume' 2>&1 | tail -2; amixer -c 0 sget Headphone 2>&1 | tail -1; } >> launch-log.txt 2>&1
./ferric >> launch-log.txt 2>&1
code=$?
cpu_restore
restore_backlight
mixer_restore
{ echo "--- cpu put back"; cpu_report; } >> launch-log.txt 2>&1
echo "=== exit $code" >> launch-log.txt
sync
