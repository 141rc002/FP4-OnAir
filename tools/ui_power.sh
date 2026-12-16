#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# What the window costs while it sits there: processor time, memory and frame rate of the running program, idle and receiving the test
# signal, for one or more builds one after the other (.github/workflows/ui-shots.yml, job "Power"). OpenGL is drawn in software there, so
# the processor time holds the work a graphics card would do.
#   tools/ui_power.sh <label>=<program> [<label>=<program>...]
# Needs an X display (xvfb-run). Prints a Markdown table.
set -u
SETTLE=${SETTLE:-25}; SPAN=${SPAN:-30}
STATES=(
  "idle|"
  "FM|--pick FM --autostart"
  "DVB-T2|--pick DVB --autostart"
  "ADS-B|--pick ADS-B --autostart"
  "FT8|--pick FT8 --autostart"
)
ticks() { awk '{print $14 + $15}' "/proc/$1/stat" 2>/dev/null || echo 0; }
kb() { awk -v k="$2:" '$1 == k {print $2}' "/proc/$1/status" 2>/dev/null; }
HZ=$(getconf CLK_TCK)
echo "| state | build | processor % | memory MB | peak MB | threads | frames |"
echo "| --- | --- | --- | --- | --- | --- | --- |"
for st in "${STATES[@]}"; do
  name=${st%%|*}; args=${st#*|}
  for b in "$@"; do
    label=${b%%=*}; bin=${b#*=}
    home=$(mktemp -d); mkdir -p "$home/.config/onair"; echo "lowPowerDraw=2" > "$home/.config/onair/settings.conf"
    # shellcheck disable=SC2086
    HOME=$home XDG_CONFIG_HOME=$home/.config XDG_DATA_HOME=$home/.local/share LIBGL_ALWAYS_SOFTWARE=1 DECT2_PERF=1 DECT2_WINSIZE=1600x1000 \
      "$bin" --mute --no-first-run $args > "$home/out.log" 2>&1 &
    pid=$!
    sleep "$SETTLE"
    if ! kill -0 $pid 2>/dev/null; then echo "| $name | $label | stopped | | | | |"; tail -5 "$home/out.log" >&2; rm -rf "$home"; continue; fi
    t0=$(ticks $pid); sleep "$SPAN"; t1=$(ticks $pid)
    frames=$(grep -a '^perf:' "$home/out.log" | tail -1 | sed -E 's/^perf: ([^;]*), process.*/\1/')
    echo "| $name | $label | $(( (t1 - t0) * 100 / HZ / SPAN )) | $(( $(kb $pid VmRSS) / 1024 )) | $(( $(kb $pid VmHWM) / 1024 )) | $(kb $pid Threads) | $frames |"
    kill $pid 2>/dev/null
    for _ in $(seq 20); do kill -0 $pid 2>/dev/null || break; sleep 0.5; done
    kill -9 $pid 2>/dev/null; wait $pid 2>/dev/null
    rm -rf "$home"
  done
done
