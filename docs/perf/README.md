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
