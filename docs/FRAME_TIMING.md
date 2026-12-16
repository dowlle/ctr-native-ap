# Diagnosing slow frames

The AP client records whole-loop timing when launched with `--perf` or
`--perf-dir <directory>`. The existing CPU and GPU CSV formats are unchanged.
The new file is `ctr-frame-times.csv` in the same output directory. With
`--perf` alone the directory is `debug/perf/perf-latest`.

For private Steam tests configure CMake with `-DCTR_AP_FRAME_CAPTURE=ON`.
This setting defaults to off. With no performance arguments, that build
writes only `ctr-frame-times.csv` in the client working directory. It does
not enable GPU timer queries or the legacy per-frame file writes. No change
to the player config or shortcut is needed.

## Capturing a sample

1. Reproduce the issue and exit normally within ten minutes at 30 FPS.
   The in-memory ring retains the last 18,000 loops. A forced exit can lose
   the recording. Copy the file before the next session overwrites it.
2. Record build, device, graphics settings, track and what was happening.
   Compare the same camera and route with the same room and inventory.
   Keep first loads, reconnects and steady racing separate.
3. Run `python3 tools/frame-report.py <path-to-ctr-frame-times.csv>`.
   It groups intervals by mode, level, pause and connection, and reports
   nearest-rank percentiles and counts strictly over 40, 50 and 100 ms.
   Inspect the worst loop and its neighbours in the raw rows.

## Reading the columns

- **Loop and presentation.** `total_ms` spans the whole main-loop body up to
  the watchdog. `interval_ms` measures wall time between completed swaps,
  which can span two loops. It includes pacing and blocking. The first swap
  and loops without swaps have zero interval. Multiple swaps in one loop
  keep the last interval. Only single-swap rows with a positive interval
  enter the summary. These timings do not measure display scanout.
- **Joining traces.** `cpu_index` matches the legacy CPU CSV frame index,
  which starts after the AP update. `gpu_index` matches the renderer query
  index. A missing index is -1. A recorded index does not guarantee a GPU
  timing result. The GPU scope now includes the tracker overlay.
- **Attribution.** Columns from `ap_ms` through `vsync_ms` are exclusive
  watchdog buckets. Their difference from total is unclassified work.
  Detail timings starting with `poll_ms` overlap those buckets and can nest.
  For instance, unlock tracking runs inside the item update. Do not sum
  detail columns. `splits` and `uniforms` count renderer work.
- **Network.** `journal_ms` covers client persistence before sending.
  `responses` and `response_max_ms` measure matching hosted location
  updates or Solo self-receipts since sending, including polling delay.
  A response is not a disk durability signal. The last 256 distinct pending
  sends are sampled, with room reset clearing the samples. A Solo check sent
  to another player may have no matching echo. On clean Play Solo shutdown,
  the room server log records the maximum registration and save times
  separately. The maxima can come from different batches.
- **Privacy.** The new CSV contains counters and timings without connection
  strings, credentials, player names or item IDs. Check other logs before
  sharing them.

## Repeatable performance checks

Use the same device, room, inventory, camera, route, build options, refresh
rate and graphics settings. Keep each scenario in separate files. Compare
three matching 90-second runs per build after warmup. Keep first loads
separate from repeats. Record the track revision and rule set alongside the
files because a level number alone cannot identify a custom track.

| Scene | Check |
|---|---|
| Quiet Citadel, then populated pads | Move the same route and watch hints update after an unlock. |
| Retail control, then Sunset Vista | Compare interval tails, submission, swaps and visual detail at corners, water and mirrors. |
| Pickup-heavy race | Compare colours, collection order and check echoes during repeated voice playback. |
| At least 100 installed revisions | Compare join, menu responsiveness and time to Ready separately. Try rescan and a missing mode. |
| Repeated entries | Repeat ten times, watching process memory after each return. Include pause tracker and a focus change. |
| Reconnect and a 32-item batch | Check progression, receipt order and that pending entry stays closed until verification finishes. |

Run the comparison on the recorded files with Python 3. The second group
is the candidate. A negative delta means the metric decreased.

```sh
python3 tools/frame-report.py a1.csv a2.csv a3.csv --against b1.csv b2.csv b3.csv
```

The report uses the median of each run's statistics, weighting every run
equally. Threshold rates are per 1,000 intervals. Unmatched groups are
flagged. Compare run and frame counts before drawing conclusions. A short
transition can span loops with no swaps, so inspect raw rows around it too.

The second capture format appends VBlank counts. `vblanks` includes the
`catchups` already due when the scheduler ran. `rebases` counts long-stall
schedule resets. The game still advances through VBlank callbacks. With
background verification, `preflight_ms` measures foreground work only.
The worker can still be active while that column is zero.

CI checks deterministic behavior separately through `test-frame-pacing.py`,
`test-frame-report.py`, `test-frame-watch.c`, `test-terrain-frustum.c`,
`test-terrain-projection.c`, `test-vram-batches.py`, `test-render-caches.py`,
`test-spu-memory.c`, `test-net-inflight-checks.cpp` and
`test-preflight-lifecycle.py`. Keep hardware timing thresholds out of CI.
