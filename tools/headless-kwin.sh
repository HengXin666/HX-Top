#!/usr/bin/env bash
# tools/headless-kwin.sh [--size WxH] [--scale S] -- <command> [args...]
# Runs <command> inside a private nested KWin (own XDG_RUNTIME_DIR, own D-Bus, own KWin config
# so a scale change never lands in ~/.config/kwinoutputconfig.json), WAYLAND_DISPLAY set for it.
# One run at a time (flock), the whole run at nice 19 / idle IO in its own process group, and on
# exit, signal or timeout the group gets SIGTERM, 2 s, then SIGKILL: `kwin_wayland --virtual`
# can survive SIGTERM, and every leaked one (plus its dbus-daemon and xdg-desktop-portal) kept
# costing the real desktop's compositor. Exit 75 when another run is still active.
set -u
SIZE=1440x900 SCALE=1.6
while [ $# -gt 0 ]; do
  case $1 in --size) SIZE=$2; shift 2 ;; --scale) SCALE=$2; shift 2 ;; --) shift; break ;; *) break ;; esac
done
[ $# -gt 0 ] || { sed -n '2,8p' "$0" >&2; exit 2; }
SOCK=hxtop-wl
kwins() { pgrep -f -- "--socket hxto[p]-wl"; }

if [ -z "${HXTOP_KWIN_INNER:-}" ]; then
  exec 9>"${TMPDIR:-/tmp}/hxtop-kwin.lock"
  flock -w 150 9 || { echo "headless-kwin: another run is still active" >&2; exit 75; }
  # with the lock held, every run dir left over is a leaked run: kill its group
  for d in "${TMPDIR:-/tmp}"/hxtop-kwin-[0-9]*; do
    [ -d "$d" ] && kill -KILL -- -"${d##*-}" 2>/dev/null; rm -rf "$d"
  done
  for k in $(kwins); do kill -9 "$k" 2>/dev/null && echo "headless-kwin: reaped leaked KWin $k" >&2; done
  HXTOP_KWIN_INNER=1 setsid nice -n 19 ionice -c3 "$0" --size "$SIZE" --scale "$SCALE" -- "$@" 9>&- &
  pg=$!
  reap() { kill -TERM -- -"$pg" 2>/dev/null; sleep 2; kill -KILL -- -"$pg" 2>/dev/null; rm -rf "${TMPDIR:-/tmp}/hxtop-kwin-$pg"; }
  # a SIGKILLed caller cannot trap; a watcher in its own session reaps the run then
  setsid bash -c 'while kill -0 $0 2>/dev/null; do sleep 1; done
    kill -TERM -- -$1 2>/dev/null; sleep 2; kill -KILL -- -$1 2>/dev/null; rm -rf "$2"' \
    $$ "$pg" "${TMPDIR:-/tmp}/hxtop-kwin-$pg" 9>&- </dev/null >/dev/null 2>&1 &
  trap 'reap; exit 130' INT TERM HUP
  wait "$pg"; rc=$?
  reap
  exit $rc
fi

RT=${TMPDIR:-/tmp}/hxtop-kwin-$$
mkdir -p -m700 "$RT/cfg"
for f in kwinrc kdeglobals; do [ -f "$HOME/.config/$f" ] && cp "$HOME/.config/$f" "$RT/cfg/"; done
export XDG_RUNTIME_DIR=$RT
unset DISPLAY WAYLAND_DISPLAY
exec dbus-run-session -- bash -c '
  XDG_CONFIG_HOME=$XDG_RUNTIME_DIR/cfg kwin_wayland --virtual --no-lockscreen \
    --width ${0%x*} --height ${0#*x} --socket '"$SOCK"' > $XDG_RUNTIME_DIR/kwin.log 2>&1 &
  for i in $(seq 50); do [ -S $XDG_RUNTIME_DIR/'"$SOCK"' ] && break; sleep 0.2; done
  export WAYLAND_DISPLAY='"$SOCK"'
  XDG_CONFIG_HOME=$XDG_RUNTIME_DIR/cfg kscreen-doctor output.1.scale.$1 > /dev/null 2>&1
  shift; "$@"
' "$SIZE" "$SCALE" "$@"
