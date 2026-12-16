#!/usr/bin/env bash
# tools/idle-cpu.sh <hx-top binary> <secs> [hx-top args...]
# Idle CPU of hx-top (总览 unless --page says otherwise) inside tools/headless-kwin.sh at 2560x1600, 1.6x:
# 15 s to settle, then the total and each thread over <secs>, in percent of one core, and RSS.
# Threads are named (hx-gather, each PollingService by class). Environment variables pass through to hx-top
set -u
[ $# -ge 2 ] || { sed -n '2,5p' "$0" >&2; exit 2; }
BIN=$(realpath "$1"); SECS=$2; shift 2
exec "$(dirname "$0")/headless-kwin.sh" --size 2560x1600 --scale 1.6 -- bash -c '
  BIN=$1; SECS=$2; shift 2
  "$BIN" "$@" > "$XDG_RUNTIME_DIR/app.log" 2>&1 &
  app=$!
  sleep 15
  ticks() { for t in /proc/$app/task/*; do echo "${t##*/} $(tr " " _ < $t/comm) $(awk "{print \$14+\$15}" $t/stat)"; done | sort; }
  total() { awk "{print \$14+\$15}" /proc/$app/stat; }
  t0=$(ticks); a=$(total)
  sleep "$SECS"
  t1=$(ticks); b=$(total)
  hz=$(getconf CLK_TCK)
  awk -v d=$((b - a)) -v hz=$hz -v s=$SECS -v rss=$(awk "/VmRSS/{print \$2}" /proc/$app/status) \
    "BEGIN { printf \"cpu_pct=%.2f rss_kb=%d secs=%d\n\", d * 100 / hz / s, rss, s }"
  join <(echo "$t0") <(echo "$t1") | awk -v hz=$hz -v s=$SECS "{ d = \$5 - \$3; if (d > 0) printf \"%6.2f%%  %s\n\", d * 100 / hz / s, \$2 }" | sort -rn
  kill $app; wait $app 2>/dev/null
' bash "$BIN" "$SECS" "$@"
