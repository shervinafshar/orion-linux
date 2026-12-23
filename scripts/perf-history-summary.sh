#!/usr/bin/env bash
# Median benchmark values per commit and mode, from perf-history.csv.
#
# usage: perf-history-summary.sh [CPU_FILTER [FILE]]
#
# CPU_FILTER is a case-insensitive substring of the cpu_model column (empty or - = all rows).
# FILE defaults to stdin. Rows are only comparable on the same CPU model, so always filter.
# Example:
#   git show origin/perf-history:perf-history.csv | scripts/perf-history-summary.sh EPYC
set -eu
FILTER=${1:-}
[ "$FILTER" = - ] && FILTER=
FILE=${2:--}
[ "$FILE" = - ] && FILE=/dev/stdin
awk -F, -v f="$FILTER" '
function med(key, col,   n, i, j, t, a) {
  n = cnt[key]
  for (i = 1; i <= n; i++) a[i] = v[key, col, i]
  for (i = 2; i <= n; i++) { t = a[i]; for (j = i - 1; j >= 1 && a[j] + 0 > t + 0; j--) a[j + 1] = a[j]; a[j + 1] = t }
  return (n % 2) ? a[(n + 1) / 2] : (a[n / 2] + a[n / 2 + 1]) / 2
}
NR == 1 { next }
f != "" && index(tolower($7), tolower(f)) == 0 { next }
{
  key = $2 "," $15
  if (!(key in cnt)) { order[++k] = key; first[key] = substr($1, 1, 10); cpu[key] = $7 }
  c = ++cnt[key]
  v[key, 16, c] = $16; v[key, 17, c] = $17; v[key, 18, c] = $18
}
END {
  printf "%-10s %-10s %-5s %-4s %9s %8s %10s  %s\n", "first_seen", "sha", "mode", "n", "rss_mb", "cpu_s10", "idle_ticks", "cpu_model"
  for (i = 1; i <= k; i++) {
    key = order[i]; split(key, p, ",")
    printf "%-10s %-10s %-5s %-4d %9g %8g %10g  %s\n", first[key], p[1], p[2], cnt[key], med(key, 16), med(key, 17), med(key, 18), cpu[key]
  }
}' "$FILE"
