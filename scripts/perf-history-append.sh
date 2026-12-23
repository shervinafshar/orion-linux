#!/usr/bin/env bash
# Appends benchmark rows to perf-history.csv on a history branch, then pushes it.
#
# usage: perf-history-append.sh ROWS_FILE BRANCH [REMOTE]
#
# ROWS_FILE holds rows in the perf-history.csv column order (no header). The branch is created
# when it does not exist: from origin's perf-history when that exists (so a test branch carries
# the seed rows), otherwise as an empty orphan branch. Concurrent runs are handled by fetching
# the branch again and retrying the commit and push, up to 6 times.
# Env: GIT_AUTHOR_NAME/EMAIL default to github-actions[bot]; PERF_HISTORY_NO_SIGN=1 turns
# commit signing off (the CI runner does not sign anyway).
set -eu
ROWS=${1:?rows file}
BRANCH=${2:?history branch}
REMOTE=${3:-origin}
FILE=perf-history.csv
HEADER="ts_utc,sha,run_id,run_attempt,branch,runner,cpu_model,cpu_cores,mem_mb,kernel,webkitgtk,weston,sandbox,machine,mode,peak_rss_mb,cpu_s_at_10s,idle_cpu_ticks_per_10s,compile_thread_nice,children_at_20s"
[ -s "$ROWS" ] || { echo "perf-history: no rows to add"; exit 0; }
ROWS=$(cd "$(dirname "$ROWS")" && pwd)/$(basename "$ROWS")
W=$(mktemp -d "${TMPDIR:-/tmp}/perf-history.XXXXXX")
trap 'git worktree remove --force "$W/wt" >/dev/null 2>&1 || true; find "$W" -depth -delete' EXIT
NROWS=$(wc -l <"$ROWS")
REF="HEAD:refs/heads/$BRANCH"

for try in 1 2 3 4 5 6; do
  git worktree remove --force "$W/wt" >/dev/null 2>&1 || true
  if git fetch -q "$REMOTE" "$BRANCH" 2>/dev/null; then
    git worktree add -q --detach "$W/wt" FETCH_HEAD
  elif git fetch -q "$REMOTE" perf-history 2>/dev/null; then
    git worktree add -q --detach "$W/wt" FETCH_HEAD
  else
    git worktree add -q --detach "$W/wt" HEAD
    git -C "$W/wt" checkout -q --orphan "$BRANCH"
    git -C "$W/wt" rm -rq --cached . >/dev/null 2>&1 || true
    find "$W/wt" -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +
  fi
  [ -f "$W/wt/$FILE" ] || echo "$HEADER" >"$W/wt/$FILE"
  # A file that did not end in a newline would glue the first new row to its last row.
  [ -z "$(tail -c1 "$W/wt/$FILE")" ] || echo >>"$W/wt/$FILE"
  cat "$ROWS" >>"$W/wt/$FILE"
  git -C "$W/wt" add "$FILE"
  if [ -z "$(git -C "$W/wt" status --porcelain)" ]; then
    echo "perf-history: nothing changed"
    exit 0
  fi
  SIGN=()
  [ "${PERF_HISTORY_NO_SIGN:-}" = 1 ] && SIGN=(-c commit.gpgsign=false)
  git -C "$W/wt" "${SIGN[@]}" \
    -c user.name="${GIT_AUTHOR_NAME:-github-actions[bot]}" \
    -c user.email="${GIT_AUTHOR_EMAIL:-41898282+github-actions[bot]@users.noreply.github.com}" \
    commit -q -m "perf: add $NROWS rows [skip ci]"
  if git -C "$W/wt" push -q "$REMOTE" "$REF"; then
    echo "perf-history: pushed $NROWS rows to $BRANCH"
    exit 0
  fi
  echo "perf-history: push lost a race, retry $try" >&2
  sleep $((RANDOM % 5 + try))
done
echo "perf-history: gave up after 6 tries" >&2
exit 1
