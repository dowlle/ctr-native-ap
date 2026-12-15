from io import StringIO
from pathlib import Path
from runpy import run_path

report = run_path(str(Path(__file__).with_name("frame-report.py")))["report"]
capture = StringIO("loop,cpu_index,gpu_index,mode,level,paused,connected,swaps,interval_ms\n")
capture.seek(0, 2)
for i, elapsed in enumerate((0, 40, 50, 100, 110)):
    capture.write(f"{i},9,10,race,12,0,1,1,{elapsed}\n")
capture.write("5,11,12,race,12,1,1,1,55\n6,-1,-1,load,12,0,1,0,0\n")
capture.seek(0)
race, pause = report(capture)
assert race["frames"] == 4 and race["p50_ms"] == 50 and race["p99_ms"] == 110
assert (race["above_40"], race["above_50"], race["above_100"]) == (3, 2, 1)
assert race["worst_loop"] == "4" and pause["frames"] == 1
print("PASS frame report intervals, thresholds and pause segmentation")
compare = run_path(str(Path(__file__).with_name("frame-report.py")))["compare"]
long_run = dict(race, frames=400, above_40=300, p95_ms=220)
short_run = dict(race, frames=2, above_40=1, p95_ms=45)
pair, missing = compare([[race, pause], [race], [long_run]], [[short_run]])
assert pair["before_p95_ms"] == 110 and pair["delta_p95_ms"] == -65
assert pair["delta_above_40_per_1000"] == -250 and pair["before_runs"] == 3
assert missing["status"] == "unmatched" and missing["after_frames"] == 0
print("PASS equal run weighting, normalized counts and missing scenes")
