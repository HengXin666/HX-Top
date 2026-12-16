#!/usr/bin/env bash
# tools/idle-cpu.sh <hx-top binary> <tag> <secs> [ENV=v ...]   (ARGS="--page cpu" for another page)
# Idle CPU of hx-top on 总览, total and per thread. Private headless KWin (own XDG_RUNTIME_DIR and D-Bus, owner's real ~/.config), scale 1.6, hx-top on 总览,
# 15 s settle, then process and per-thread CPU over <secs>; kills only the fcitx5 / portal its own session started
BIN=$1; TAG=$2; SECS=$3; shift 3
OUT=${OUT_ROOT:-/tmp/hx-top-perf}/$TAG; mkdir -p "$OUT"
export XDG_RUNTIME_DIR=$OUT/rt-$$
mkdir -p -m700 "$XDG_RUNTIME_DIR"
unset DISPLAY WAYLAND_DISPLAY
OWNER_FCITX=" $(pgrep -x fcitx5 | tr '\n' ' ') "
export QT_FORCE_STDERR_LOGGING=1 BIN OUT TAG SECS OWNER_FCITX
dbus-run-session -- bash -c '
  echo $DBUS_SESSION_BUS_PID > $OUT/dbus.pid
  kwin_wayland --virtual --no-lockscreen --width 2560 --height 1600 --socket hxpf-wl > $OUT/kwin.log 2>&1 &
  KW=$!
  for i in $(seq 50); do [ -S $XDG_RUNTIME_DIR/hxpf-wl ] && break; sleep 0.2; done
  export WAYLAND_DISPLAY=hxpf-wl
  sleep 1
  kscreen-doctor output.1.scale.1.6 > $OUT/kscreen.log 2>&1
  sleep 1
  env "$@" "$BIN" $ARGS > $OUT/app.log 2>&1 &
  app=$!
  sleep 15
  snap() { for t in /proc/$app/task/*; do echo "$(basename $t) $(cat $t/comm | tr " " "_") $(awk "{print \$14+\$15}" $t/stat)"; done; }
  snap > $OUT/t0
  read -r a < <(awk "{print \$14+\$15}" /proc/$app/stat)
  sleep $SECS
  read -r b < <(awk "{print \$14+\$15}" /proc/$app/stat)
  snap > $OUT/t1
  hz=$(getconf CLK_TCK)
  rss=$(awk "/VmRSS/{print \$2}" /proc/$app/status)
  echo "tag=$TAG cpu_pct=$(awk "BEGIN{printf \"%.2f\", ($b-$a)*100/$hz/$SECS}") rss_kb=$rss secs=$SECS" > $OUT/perf.txt
  join <(sort $OUT/t0) <(sort $OUT/t1) | awk -v hz=$hz -v s=$SECS "{d=\$5-\$3; if(d>0) printf \"%6.2f%%  %s (%s)\n\", d*100/hz/s, \$2, \$1}" | sort -rn >> $OUT/perf.txt
  kill $app; wait $app 2>/dev/null
  for p in $(pgrep -x fcitx5); do
    case "$OWNER_FCITX" in *" $p "*) continue ;; esac
    tr "\0" "\n" < /proc/$p/environ 2>/dev/null | grep -qx "XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR" && kill $p
  done
  for p in $(pgrep -x xdg-document-po); do
    tr "\0" "\n" < /proc/$p/environ 2>/dev/null | grep -qx "XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR" && kill $p
  done
  kill $KW; wait $KW 2>/dev/null
' bash "$@"
rm -rf "$XDG_RUNTIME_DIR" 2>/dev/null
cat $OUT/perf.txt
