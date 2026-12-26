"""Join probe output into the option matrix. Exit 1 when an admitted room is unfinishable."""
import json
import sys
from pathlib import Path

rooms, probe, table = Path(sys.argv[1]), json.loads(Path(sys.argv[2]).read_text()), Path(sys.argv[3])
rows, bad = [], []
for path in sorted(rooms.iterdir()):
    option, _, value = path.stem.partition("=") if path.suffix == ".json" else path.name[:-6].partition("=")
    if path.suffix == ".error":
        text = path.read_text()
        rows.append((option, value, "UNTESTED" if text == "no value list" else "GENERATOR", text[:160]))
        continue
    r = probe[str(path)]
    if "parser" in r:
        rows.append((option, value, "PARSER", r["parser"]))
        bad.append((path.stem, "parser refused: " + r["parser"]))
        continue
    dead = ", ".join(f"{n} {k}" for k, n in r["unpaid"].items())
    complete = r["goal"] and not dead
    idle = r["inactive"]
    if r["blocked"]:
        rows.append((option, value, "REFUSED", ", ".join(r["blocked"]) + (" (routes would pay)" if complete else "")))
    elif complete:
        rows.append((option, value, "INACTIVE" if idle else "PLAYABLE", ", ".join(idle)))
    else:
        rows.append((option, value, "BROKEN", f"goal={r['goal']} {dead}"))
        bad.append((path.stem, f"admitted, goal={r['goal']}, unpaid: {dead or 'none'}"))
table.write_text("option\tvalue\tstatus\tdetail\n" + "".join("\t".join(r) + "\n" for r in rows))
totals = {}
for r in rows:
    totals[r[2]] = totals.get(r[2], 0) + 1
print(len(rows), "cases", totals)
for name, why in bad:
    print("FAIL", name, why)
sys.exit(bool(bad))
