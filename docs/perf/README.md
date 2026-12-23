# Performance history

`results.csv` keeps one row per launch of a daily binary, so changes can be compared over time.
Rows are only comparable when the `machine` column is the same.

## Add rows for a build

1. Download the binary from the "Daily binary" workflow run for the commit.
2. Run `scripts/perf-bench.sh /path/to/oriongtk <short-sha> 3` on a machine with `weston`.
3. Append the printed rows to `docs/perf/results.csv` (set `PERF_BENCH_CSV` to do it for you).

Each run launches twice on one profile: `cold` is the first launch, where WebKit compiles the
filter lists, and `warm` is the second launch.

## Columns

| Column | Meaning |
|---|---|
| `peak_rss_mb` | Highest sum of RSS over the whole process tree, in the first 24 s |
| `cpu_s_at_10s` | CPU seconds used by the process tree after 10 s |
| `idle_cpu_ticks_per_10s` | CPU ticks between 10 s and 20 s, scaled to 10 s. 100 ticks = one full core |
| `compile_thread_nice` | Nice value of the `ListStore Queue` thread. 10 from `fdb7dcc` on |
| `children_at_20s` | Direct child processes of the main process |

## Notes

- `peak_rss_mb` on `warm` rows is a start-up peak, not a steady value.
- `cold` idle ticks include the filter compile, which still runs at 10 to 20 s on the VM.
- The Daily binary workflow runs the benchmark after packaging (2 runs). Rows go to the job
  summary and to the `perf-results` artifact (kept 90 days). CI runner machines change between
  runs, so only compare rows with the same `machine` value. The step never fails the build.
- Rows for `8f5866b` and `fdb7dcc` were measured on the same VM (4 cores, headless weston with
  the pixman renderer) on 2026-12-23. `fdb7dcc` adds PR #52 (one list at a time, compile thread at
  nice 10).

## CI history (`perf-history` branch)

Every CI benchmark row is kept for good in `perf-history.csv` on the `perf-history` branch.
Each push to `daily` runs the benchmark and the "Store perf history" step appends its rows with
`scripts/perf-history-append.sh`. The commit is made by `github-actions[bot]`, carries
`[skip ci]`, and lands only on `perf-history`, never on `daily`. PR runs and dispatches from
feature branches store nothing. Parallel runs retry with a fresh fetch, up to 6 times. The step
is `continue-on-error`, so a failed push never fails the build.

Read it with `git fetch origin perf-history` and then
`git show origin/perf-history:perf-history.csv`.

Columns, in order:

| Column | Meaning |
|---|---|
| `ts_utc` | Date and time (UTC) of the append. Seed rows from the VM have a date only |
| `sha` | Short commit sha of the benchmarked build |
| `run_id`, `run_attempt` | Workflow run id and attempt number |
| `branch` | Branch the run was on |
| `runner` | Runner label (the shape, for example 8x16) |
| `cpu_model`, `cpu_cores`, `mem_mb` | From `/proc/cpuinfo`, `nproc` and `/proc/meminfo` |
| `kernel`, `webkitgtk`, `weston` | `uname -r`, `pkg-config --modversion webkitgtk-6.0` (dpkg as fallback), `weston --version` |
| `sandbox` | `bwrap-ok` when bubblewrap can create namespaces, `bwrap-failed` when not, `disabled` when the WebKit sandbox is switched off |
| `machine` and the rest | The columns of `perf-bench.sh`, as in the table above |

`unknown` means the value was not recorded. The first 20 rows are seed rows: the 12 VM rows from
`results.csv` (machine `ubuntu-on-parallels`, 4 cores, headless weston with pixman, no other
context kept; `ts_utc` is the date only) and the 8 CI rows from runs 51377043256 and 51382838142
(runner shape 8x16, CPU and versions not recorded, `ts_utc` is the run start time).

Compare runs only when `cpu_model` and `cpu_cores` match. To print the median per commit and mode
for one CPU model:

```bash
git show origin/perf-history:perf-history.csv | scripts/perf-history-summary.sh "EPYC"
```

The filter is a case-insensitive part of the `cpu_model` text; leave it out or use `-` for all rows.
The columns are `n` (rows in the median), RSS in MB, CPU seconds at 10 s and idle ticks per 10 s.

To test the append path from a feature branch, dispatch "Daily binary" with `history_branch` set
to a throwaway name, then delete that branch. Setting it to `perf-history` or `daily` is ignored.
