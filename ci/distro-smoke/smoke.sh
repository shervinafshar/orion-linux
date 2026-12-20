#!/bin/bash
# Runs inside a distro container. /orion holds the unpacked daily binary
# folder (read-only). Exits non-zero if a library is missing or the browser
# does not stay alive for 20 s on X11 (Xvfb) and on Wayland (weston headless).
set -u
. /etc/os-release
echo "== $PRETTY_NAME"
for p in libadwaita-1.so.0 libgtk-4.so.1 libwebkitgtk-6.0.so.4 libsoup-3.0.so.0; do
  f=$(ldconfig -p | awk -v p="$p" '$1==p{print $NF; exit}')
  echo "$p -> $(readlink -f "$f")"
done
ldd --version | head -1

fail=0
export LD_LIBRARY_PATH=/orion/lib
if LD_LIBRARY_PATH=/orion/lib ldd /orion/oriongtk | grep "not found"; then
  echo "FAIL: missing libraries"; fail=1
fi
if LD_LIBRARY_PATH=/orion/lib ldd -r /orion/oriongtk 2>&1 | grep "undefined symbol"; then
  echo "FAIL: undefined symbols"; fail=1
fi

export XDG_RUNTIME_DIR=/tmp/xdg; mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
export HOME=/tmp/home XDG_DATA_HOME=/tmp/data XDG_CONFIG_HOME=/tmp/config
mkdir -p "$HOME"
export GTK_A11Y=none WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1

# timeout exits 124 when the browser was still running at the limit: a pass.
run() {
  name=$1; shift
  rm -rf /tmp/data /tmp/config
  timeout 20 env "$@" /orion/oriongtk about:blank >"/tmp/$name.log" 2>&1
  rc=$?
  if [ "$rc" = 124 ]; then echo "PASS: $name stayed up for 20 s"
  else echo "FAIL: $name exited with $rc"; tail -20 "/tmp/$name.log"; fail=1; fi
}

Xvfb :9 -screen 0 1280x800x24 >/tmp/xvfb.log 2>&1 &
XPID=$!
sleep 2
run x11 DISPLAY=:9 GDK_BACKEND=x11
kill $XPID 2>/dev/null

weston --backend=headless --socket=w1 --renderer=pixman >/tmp/weston.log 2>&1 &
WPID=$!
sleep 3
run wayland WAYLAND_DISPLAY=w1 GDK_BACKEND=wayland
kill $WPID 2>/dev/null

mkdir -p /out && cp /tmp/*.log /out/ 2>/dev/null
exit $fail
