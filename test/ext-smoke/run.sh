#!/usr/bin/env bash
# Extension smoke test for Orion on a virtual display. No network, no product changes.
#
# What it checks, on an empty profile with two small extensions installed:
#   1. A page opened at launch (ads.html) has its 3 ad requests handled by the blocking
#      webRequest extension: gpt.js cancelled, analytics.js redirected, ad.png cancelled,
#      and none of the /ads/ files is ever fetched from the server.
#   2. A content script registered by an extension runs in the top frame and in an iframe,
#      and the two messages reach the background with different sender.frameId values.
#   3. Orion does not crash, including a --web-app launch on a fresh profile (phase 0).
#
# Usage: test/ext-smoke/run.sh
# Env:   APP           path to oriongtk (default build/linux-system-webkit-release/app/oriongtk)
#        OUT           output dir for logs (default ext-smoke-out)
#        PORT          local test server port (default 8765)
#        XVFB_DISPLAY  display number to start Xvfb on when DISPLAY is unset (default 98)
#        TIMEOUT       seconds allowed for each wait (default 60)
# Exit:  0 pass, 1 fail.

set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
APP=${APP:-$ROOT/build/linux-system-webkit-release/app/oriongtk}
OUT=${OUT:-$PWD/ext-smoke-out}
PORT=${PORT:-8765}
TIMEOUT=${TIMEOUT:-60}
XVFB_DISPLAY=${XVFB_DISPLAY:-98}
OUT=$(mkdir -p "$OUT" && cd "$OUT" && pwd)

XVFB_PID=""; SERVER_PID=""; ORION_PID=""

say() { echo "[ext-smoke] $*"; }

# poll <seconds> <command...>: run the command every 0.5 s until it succeeds or time runs out.
poll() {
  local limit=$1; shift
  local end=$((SECONDS + limit))
  while ! "$@"; do
    [ $SECONDS -ge $end ] && return 1
    sleep 0.5
  done
  return 0
}

stop_orion() {
  [ -n "$ORION_PID" ] || return 0
  # Orion runs in its own session (setsid), so its group id is its pid: this signals
  # only this instance and its WebKit children.
  kill -TERM -- "-$ORION_PID" 2>/dev/null || kill -TERM "$ORION_PID" 2>/dev/null
  poll 15 orion_gone || { kill -KILL -- "-$ORION_PID" 2>/dev/null || kill -KILL "$ORION_PID" 2>/dev/null; }
  wait "$ORION_PID" 2>/dev/null
  ORION_PID=""
}
orion_gone() { ! kill -0 "$ORION_PID" 2>/dev/null; }
orion_alive() { kill -0 "$ORION_PID" 2>/dev/null; }

cleanup_all() {
  stop_orion
  [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null
  [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null
  SERVER_PID=""; XVFB_PID=""
}
trap cleanup_all EXIT

start_xvfb() {
  if [ -n "${DISPLAY:-}" ]; then say "using display $DISPLAY"; return 0; fi
  Xvfb ":$XVFB_DISPLAY" -screen 0 1400x900x24 >"$OUT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  export DISPLAY=":$XVFB_DISPLAY"
  poll 20 test -S "/tmp/.X11-unix/X$XVFB_DISPLAY" || { say "Xvfb did not start"; return 1; }
}

start_server() {
  : >"$OUT/server.log"
  python3 "$HERE/server.py" "$PORT" "$STAGE/pages" "$OUT/server.log" >"$OUT/server.out" 2>&1 &
  SERVER_PID=$!
  poll 15 server_up || { say "test server did not start"; return 1; }
}
server_up() { kill -0 "$SERVER_PID" 2>/dev/null && (exec 3<>"/dev/tcp/127.0.0.1/$PORT") 2>/dev/null; }

# stage_ext <name>: copy an extension with the port filled in, and zip it.
stage_ext() {
  rm -rf "$STAGE/$1"; mkdir -p "$STAGE/$1"
  cp "$HERE/$1"/* "$STAGE/$1/"
  sed -i "s/__PORT__/$PORT/g" "$STAGE/$1"/*.js
  (cd "$STAGE/$1" && zip -qr "$STAGE/$1.zip" .)
}

# start_orion <log> [url]: empty-profile Orion in its own session.
start_orion() {
  local log=$1 url=${2:-}
  export GDK_BACKEND=x11 LANG=C.UTF-8 LC_ALL=C.UTF-8
  # Test harness only: the CI container cannot always start WebKit's bubblewrap sandbox.
  export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
  export XDG_DATA_HOME="$PROFILE/data" XDG_CONFIG_HOME="$PROFILE/config" XDG_CACHE_HOME="$PROFILE/cache"
  setsid dbus-run-session -- timeout 600 stdbuf -oL "$APP" $url >"$log" 2>&1 &
  ORION_PID=$!
}

# Lines the server logged since the start of the current phase.
phase_log() { tail -n +"$((PHASE_START + 1))" "$OUT/server.log"; }
mark_phase() { PHASE_START=$(wc -l <"$OUT/server.log"); }
has_log() { phase_log | grep -q -- "$1"; }

fail() { say "FAIL: $*"; FAILURES="$FAILURES\n- $*"; }

crashed() {
  grep -qE 'Segmentation fault|SIGSEGV|core dumped|Aborted|AddressSanitizer|Bus error' "$1" 2>/dev/null
}

# One full run. Returns 0 pass, 1 timing/assert failure, 2 crash.
attempt() {
  local n=$1
  A="$OUT/attempt$n"; PROFILE="$A/profile"; STAGE="$A/stage"
  rm -rf "$A"; mkdir -p "$PROFILE" "$STAGE"
  FAILURES=""
  say "attempt $n"
  [ -x "$APP" ] || { say "no Orion binary at $APP"; return 1; }
  mkdir -p "$STAGE/pages"; cp -r "$HERE/pages/." "$STAGE/pages/"
  stage_ext ext-block; stage_ext ext-cs
  start_server || return 1

  # Phase 0: --web-app on a fresh profile. The header bar asks for the current tab while
  # the window is still being built, which used to crash the primary instance.
  say "phase 0: --web-app on a fresh profile"
  local real_profile=$PROFILE
  PROFILE="$A/profile-webapp"; mkdir -p "$PROFILE"
  mark_phase
  start_orion "$A/app-0.log" "--web-app=http://127.0.0.1:$PORT/edge.html"
  poll "$TIMEOUT" has_log "^REQ /edge.html" || fail "web-app page was not requested"
  sleep 2
  orion_alive || fail "Orion exited early in phase 0"
  crashed "$A/app-0.log" && { fail "crash in --web-app launch on a fresh profile"; stop_orion; PROFILE=$real_profile; return 2; }
  stop_orion
  PROFILE=$real_profile
  [ -z "$FAILURES" ] || return 1

  # Phase 1: first start creates the profile database.
  say "phase 1: create profile"
  mark_phase
  start_orion "$A/app-1.log"
  poll "$TIMEOUT" python3 "$HERE/profile.py" ready "$PROFILE/data" || { fail "profile not created"; stop_orion; return 1; }
  stop_orion
  python3 "$HERE/profile.py" nofilters "$PROFILE/data"
  python3 "$HERE/profile.py" seed "$PROFILE/data" "$STAGE/ext-block.zip" "Smoke Blocker" || { fail "seeding blocker failed"; return 1; }
  python3 "$HERE/profile.py" seed "$PROFILE/data" "$STAGE/ext-cs.zip" "Smoke Content Script" || { fail "seeding content script ext failed"; return 1; }

  # Phase 2: start with the extensions so they install and run once. The content-script
  # extension opens edge.html (with an iframe) only in this phase (phase.txt = cs).
  say "phase 2: install extensions, content script in a page with an iframe"
  echo cs >"$STAGE/pages/phase.txt"
  mark_phase
  start_orion "$A/app-2.log"
  if ! poll "$TIMEOUT" has_ext_ready; then
    fail "extensions did not start (blocker ready / content script registered)"
    stop_orion; return 1
  fi
  local cs_ok=0
  poll "$TIMEOUT" has_cs && cs_ok=1
  sleep 1
  orion_alive || { fail "Orion exited early in phase 2"; crashed "$A/app-2.log" && { stop_orion; return 2; }; }
  crashed "$A/app-2.log" && { fail "crash during phase 2"; stop_orion; return 2; }
  stop_orion
  phase_log >"$A/server-phase2.log"

  # Check 2: content script in top frame and iframe, with distinct frame ids.
  local top frame
  top=$(sed -n 's/^LOG CS top=true frameId=\([0-9]*\) path=\/edge.html$/\1/p' "$A/server-phase2.log" | head -1)
  frame=$(sed -n 's/^LOG CS top=false frameId=\([0-9]*\) path=\/frame.html$/\1/p' "$A/server-phase2.log" | head -1)
  say "content script frame ids: top=${top:-none} iframe=${frame:-none}"
  if [ $cs_ok = 0 ] || [ -z "$top" ] || [ -z "$frame" ]; then
    fail "content script did not run in both the top frame and the iframe"
  elif [ "$top" != 0 ] || [ "$frame" = 0 ]; then
    fail "expected sender.frameId 0 in the top frame and non-zero in the iframe (top=$top iframe=$frame)"
  fi

  # Phase 3: restart with the ads page on the command line. The test does not depend on
  # what else opens at startup: Orion starts with a new window instead of the last
  # session's tabs, and the content-script extension opens no tab (phase.txt = ads).
  say "phase 3: open ads page at launch"
  python3 "$HERE/profile.py" nosession "$PROFILE/data" || { fail "could not turn off session restore"; return 1; }
  echo ads >"$STAGE/pages/phase.txt"
  mark_phase
  ORION_WR_DEBUG=1 start_orion "$A/app-3.log" "http://127.0.0.1:$PORT/ads.html"
  local page_ok=0
  poll "$TIMEOUT" has_log "^LOG ADS " && page_ok=1
  sleep 1
  orion_alive || { fail "Orion exited early"; crashed "$A/app-3.log" && { stop_orion; return 2; }; }
  crashed "$A/app-3.log" && fail "crash in phase 3"
  stop_orion
  phase_log >"$A/server-phase3.log"

  # Check 1: ad requests handled, 3 of 3.
  local ads; ads=$(grep '^LOG ADS ' "$A/server-phase3.log" | tail -1)
  if [ $page_ok = 0 ]; then
    fail "ads page never reported (page did not load)"
    say "saved tabs after phase 3:"
    python3 "$HERE/profile.py" tabs "$PROFILE/data" | sed 's/^/[ext-smoke]   /'
  else
    say "page report: ${ads#LOG }"
    echo "$ads" | grep -q '"gpt":"blocked"' || fail "gpt.js was not blocked"
    echo "$ads" | grep -q '"analytics":"redirected"' || fail "analytics.js was not redirected"
    echo "$ads" | grep -q '"png":"blocked"' || fail "ad.png was not blocked"
  fi
  grep -q '^REQ /ads/' "$A/server-phase3.log" && fail "server received a /ads/ request (blocker let it through)"

  # Check 3: no crash anywhere.
  for f in "$A"/app-*.log; do crashed "$f" && { fail "crash found in $f"; return 2; }; done

  [ -z "$FAILURES" ]
}
has_ext_ready() { has_log BLOCKER_READY && has_log CS_REGISTERED; }
has_cs() {
  phase_log | grep -q '^LOG CS top=true frameId=[0-9]* path=/edge.html$' &&
  phase_log | grep -q '^LOG CS top=false frameId=[0-9]* path=/frame.html$'
}

start_xvfb || exit 1

RESULT=1
for n in 1 2; do
  attempt "$n"; RESULT=$?
  stop_orion
  [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null; SERVER_PID=""
  [ $RESULT = 0 ] && break
  [ $RESULT = 2 ] && { say "crash, not retrying"; break; }
  [ $n = 1 ] && say "retrying once"
done

if [ $RESULT = 0 ]; then
  say "PASS"; exit 0
fi
echo -e "[ext-smoke] failures in the last attempt:$FAILURES"
say "FAIL (logs in $OUT)"
exit 1
