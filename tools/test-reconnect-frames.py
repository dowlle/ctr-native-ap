#!/usr/bin/env python3
"""Build and run test-reconnect-frames.cpp in every mode (#147).

    python3 tools/test-reconnect-frames.py            # from the repo root, after fetch-deps.sh
    python3 tools/test-reconnect-frames.py --binary X # reuse a built harness

Needs the `websockets` package and a 32-bit toolchain. Loopback only. HOME and
the working directory are temporary, so no player file is read or written.
The first connection must also handle every name package before the hub opens;
--late-packages breaks that order on purpose and must be reported as a failure.
Limits are far above a healthy run: they catch a stall, not a slow machine.
"""

import argparse
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
VENDOR = "ap/vendor"
BUILD = ("g++ -std=c++17 -O1 -m32 -DCTR_AP -DCTR_CUSTOM_TRACKS -DAP_NO_SCHEMA -DASIO_STANDALONE "
         "-D_WEBSOCKETPP_CPP11_THREAD_=1 -D_WEBSOCKETPP_CPP11_STL_=1 "
         f"-I{VENDOR}/apclientpp -I{VENDOR}/wswrap/include -I{VENDOR}/websocketpp -I{VENDOR}/asio/include "
         f"-I{VENDOR}/json/include -Iap tools/test-reconnect-frames.cpp ap/ap_net.cpp ap/ap_seedcfg.cpp "
         "-lssl -lcrypto -lz -ldl -pthread -o").split()
FIXTURE = ROOT / "tools/fixtures/content-plan/final-two-races.json"
REJOIN_CPU_MS = 500
OFFLINE_MS = 1000
HUB_CPU_MS = 50


def start(binary, work, mode, *server_args, items=1500):
    folder = work / mode
    folder.mkdir()
    env = {**os.environ, "HOME": str(folder), "XDG_CACHE_HOME": str(folder / "cache")}
    if mode in ("silent", "dns"):
        return None, subprocess.Popen([binary, mode], cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = str(probe.getsockname()[1])
    server = subprocess.Popen([sys.executable, "-B", ROOT / "tools/fake-ap-reconnect-server.py", "--port", port,
                               "--items", str(items), *server_args], stdout=subprocess.PIPE, text=True)
    if server.stdout.readline().strip() != "READY":
        sys.exit("the fake server did not start (is `websockets` installed?)")
    checks = sorted(c["location"] for c in json.loads(FIXTURE.read_text(encoding="utf-8"))["content_plan"]["checks"])
    codes = [str(c) for c in checks[300:302]]
    client = subprocess.Popen([binary, mode, f"ws://127.0.0.1:{port}", str(items), "3", *codes], cwd=folder, env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    return server, client


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--binary", type=Path)
    parser.add_argument("--late-packages", action="store_true", help="negative control for the first connection")
    args = parser.parse_args()
    failures = []
    with tempfile.TemporaryDirectory(prefix="ctr-reconnect-") as name:
        work = Path(name)
        binary = args.binary and args.binary.resolve()
        if not binary:
            binary = work / "harness"
            subprocess.run([*BUILD, binary], cwd=ROOT, check=True)
        big = ("--games", "20", "--names", "12000", "--compress")
        if args.late_packages:
            big += ("--late-packages", "0.5", "--hold", "2")
        runs = {"session": start(binary, work, "session", *big),
                "interrupted": start(binary, work, "interrupted", *big, "--hold", "0.15"),
                "silent": start(binary, work, "silent"), "dns": start(binary, work, "dns")}
        for mode, (server, client) in runs.items():
            out = client.communicate(timeout=120)[0]
            print(f"== {mode}\n" + "\n".join(l for l in out.splitlines() if l.startswith(("RESULT", "FAIL"))))
            if client.returncode:
                failures.append(f"{mode}: the client harness reported a failure")
            for row in re.findall(r"RESULT (\S+) .*?worst_ms=(\S+) worst_cpu_ms=(\S+)", out):
                if not server and float(row[1]) > OFFLINE_MS:
                    failures.append(f"{mode}: one frame blocked for {row[1]} ms without a connection")
                if row[0] == "hub" and float(row[2]) > HUB_CPU_MS:
                    failures.append(f"{mode}: the first connection spent {row[2]} ms of CPU in one frame after the hub opened")
                if server and row[0] != "connection=1" and float(row[2]) > REJOIN_CPU_MS:
                    failures.append(f"{mode}: {row[0]} spent {row[2]} ms of CPU in one frame")
            if server:
                report = json.loads(server.communicate(timeout=30)[0].splitlines()[-1])
                print("SERVER", json.dumps({k: report[k] for k in ("checks", "connections", "package_bytes", "slots")}))
                earned = re.findall(r"EARNED (\d+)", out)
                if not earned or report["checks"] != {code: 1 for code in earned}:
                    failures.append(f"{mode}: offline checks {earned} must each arrive once, got {report['checks']}")
                if set(report["slots"]) != {"Harness"}:
                    failures.append(f"{mode}: the slot changed: {report['slots']}")
    for failure in failures:
        print("FAIL", failure)
    print("FAILED" if failures else "PASSED")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
