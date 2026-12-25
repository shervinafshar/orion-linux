#!/usr/bin/env bash
# Startup, memory and CPU benchmark for an oriongtk binary, one CSV row per launch.
#
# usage: perf-bench.sh BINARY LABEL [RUNS]
#
# Each run uses a fresh profile ("cold": first launch, filter lists get compiled) and then
# launches again on the same profile ("warm"). The app runs in a headless weston, so numbers
# are comparable only between runs on the same machine.
# Needs: weston, pgrep, awk. Appends rows to $PERF_BENCH_CSV when it is set.
#
# Columns: date,label,machine,mode,peak_rss_mb,cpu_s_at_10s,idle_cpu_ticks_per_10s,
#          compile_thread_nice,children_at_20s
# RSS is the sum over the whole process tree. Ticks are 1/100 s, so 100 ticks = one full core.
set -u
BIN=${1:?binary path}
LABEL=${2:?label, for example a commit sha}
RUNS=${3:-3}
ROOT=$(mktemp -d "${TMPDIR:-/tmp}/perf-bench.XXXXXX")
# Remove the scratch dir on exit, error or Ctrl+C. INT and TERM go through exit so the EXIT trap runs.
# shortcut: helpers started inside one_launch are not killed here, their own timeouts (60 s, 40 s) end them; upgrade if that matters.
cleanup() {
  trap - EXIT INT TERM
  # shellcheck disable=SC2046
  kill $(jobs -p) 2>/dev/null || true
  find "$ROOT" -depth -delete
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
  XDG_RUNTIME_DIR=$ROOT/xdg
  mkdir -m 700 "$XDG_RUNTIME_DIR"
fi
export XDG_RUNTIME_DIR
HZ=$(getconf CLK_TCK)
MACHINE=$(uname -n)

tree() { # all descendants of $1, including $1
  local p=$1 c
  echo "$p"
  for c in $(pgrep -P "$p"); do tree "$c"; done
}

one_launch() { # $1 profile dir, $2 mode
  local R=$1 mode=$2 sock="bench$$_$RANDOM"
  timeout 60 weston --backend=headless --socket="$sock" --renderer=pixman >/dev/null 2>&1 &
  sleep 2
  (
    export WAYLAND_DISPLAY=$sock GDK_BACKEND=wayland
    export XDG_DATA_HOME=$R/d XDG_CONFIG_HOME=$R/c XDG_CACHE_HOME=$R/k
    echo $BASHPID >"$R/pid"
    exec timeout -k 3 40 "$BIN" about:blank >"$R/log" 2>&1
  ) &
  sleep 1
  local P peak=0 t10=0 t20=0 at10=0 at20=0 nice=NA kids=0
  P=$(pgrep -P "$(cat "$R/pid")" | head -1)
  if [ -z "$P" ]; then
    echo "perf-bench: the app did not start, last log lines:" >&2
    tail -n 20 "$R/log" >&2
    return 1
  fi
  # Sampling is slow on a busy machine, so checkpoints use elapsed seconds, not loop counts.
  local start=$SECONDS el
  while [ $((SECONDS - start)) -lt 24 ]; do
    sleep 1
    el=$((SECONDS - start))
    local rss=0 ticks=0 p r s
    for p in $(tree "$P"); do
      r=$(awk '/^VmRSS/{print $2}' "/proc/$p/status" 2>/dev/null)
      rss=$((rss + ${r:-0}))
      s=$(sed 's/.*) //' "/proc/$p/stat" 2>/dev/null | awk '{print $12+$13}')
      ticks=$((ticks + ${s:-0}))
    done
    [ "$rss" -gt "$peak" ] && peak=$rss
    if [ "$el" -ge 10 ] && [ "$at10" = 0 ]; then
      at10=$el
      t10=$ticks
    fi
    if [ "$el" -ge 20 ] && [ "$at20" = 0 ]; then
      at20=$el
      t20=$ticks
      kids=$(pgrep -P "$P" | wc -w)
      local th
      for th in /proc/"$P"/task/*; do
        if [ "$(cat "$th/comm" 2>/dev/null)" = "ListStore Queue" ]; then
          nice=$(sed 's/.*) //' "$th/stat" | awk '{print $17}')
        fi
      done
    fi
  done
  # The app ends at timeout's deadline. Wait until it and its helpers are gone.
  wait
  for _ in $(seq 1 20); do pgrep -f "^$BIN|webkitgtk-6.0" >/dev/null || break; sleep 1; done
  if [ "$peak" -eq 0 ]; then
    echo "perf-bench: the app was gone before the first sample, last log lines:" >&2
    tail -n 20 "$R/log" >&2
    return 1
  fi
  local idle=0
  [ "$at20" -gt "$at10" ] && idle=$(((t20 - t10) * 10 / (at20 - at10)))
  echo "$(date +%F),$LABEL,$MACHINE,$mode,$((peak / 1024)),$((t10 / HZ)),$idle,$nice,$kids"
}

for i in $(seq 1 "$RUNS"); do
  R=$ROOT/p$i
  mkdir -p "$R"
  for mode in cold warm; do
    row=$(one_launch "$R" "$mode") || continue
    echo "$row"
    [ -n "${PERF_BENCH_CSV:-}" ] && echo "$row" >>"$PERF_BENCH_CSV"
  done
done
