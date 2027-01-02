#!/usr/bin/env python3
"""Multi-connection Archipelago server for test-reconnect-frames.cpp.

Plays one room over several connections. Each connection replays the complete
ReceivedItems history, as a real server does, and all but the last end in an
abrupt socket loss. Data packages carry checksums and are served on request.
Loopback only. Prints one JSON report about what the client sent.
"""

import argparse
import asyncio
import collections
import hashlib
import json
from pathlib import Path

import websockets

ITEM_BASE = 35010000
GAME = "Crash Team Racing"


def dumps(value):
    return json.dumps(value, separators=(",", ":"))


def apply(value, operation):
    kind, operand = operation["operation"], operation.get("value")
    if kind == "default":
        return value
    if kind == "replace":
        return operand
    if kind == "or":
        return value | operand
    if kind == "and":
        return value & operand
    if kind == "max":
        return max(value, operand)
    if kind == "min":
        return min(value, operand)
    if kind == "add":
        return value + operand
    if kind == "update":
        return {**value, **operand}
    raise ValueError(f"operation {kind} is not supported here")


def synthetic(games, names):
    """Deterministic packages, about 40 bytes per name."""
    out = {GAME: {"item_name_to_id": {f"CTR reward {i:04d}": ITEM_BASE + i for i in range(271)},
                  "location_name_to_id": {f"CTR track check number {i:06d}": 35100000 + i for i in range(20000)}},
           "Archipelago": {"item_name_to_id": {"Nothing": -1},
                           "location_name_to_id": {"Cheat Console": -1, "Server": -2}}}
    for game in range(games):
        base = 100000000 + game * 100000
        out[f"Other Game {game:02d}"] = {
            "item_name_to_id": {f"G{game:02d} item with a name {i:05d}": base + i for i in range(names // 4)},
            "location_name_to_id": {f"G{game:02d} location, some room {i:05d}": base + i for i in range(names - names // 4)}}
    return out


async def run(args):
    if args.packages:
        packages = json.loads(Path(args.packages).read_text(encoding="utf-8"))["games"]
        keep = [GAME, "Archipelago"] + sorted((g for g in packages if g not in (GAME, "Archipelago")),
                                              key=lambda g: -len(packages[g]["location_name_to_id"]))
        packages = {g: packages[g] for g in keep[:args.games + 2]}
    else:
        packages = synthetic(args.games, args.names)
    for data in packages.values():
        data.pop("checksum", None)
        data["checksum"] = hashlib.sha1(dumps(data).encode()).hexdigest()
    slot = json.loads(Path(args.slot_data).read_text(encoding="utf-8"))
    locations = sorted(check["location"] for check in slot["content_plan"]["checks"])
    checked = set(locations[:args.checked])
    others = [g for g in packages if g not in (GAME, "Archipelago")] or [GAME]
    slots = {1: ("Harness", GAME)}
    slots.update({i + 2: (f"Player{i + 2}", g) for i, g in enumerate(others)})
    items = [{"item": ITEM_BASE + i * 7 % 190, "location": 900000 + i,
              "player": 2 + i % (len(slots) - 1), "flags": i % 5} for i in range(args.items)]
    storage, report = {}, {"connections": 0, "checks": collections.Counter(), "package_requests": [], "slots": []}
    finished = asyncio.Event()

    async def handler(ws):
        report["connections"] += 1
        connection = report["connections"]
        lock = asyncio.Lock()
        heard = asyncio.get_running_loop().time()

        async def send(*commands):
            async with lock:
                await ws.send(dumps(commands))

        async def later(reply):
            await asyncio.sleep(args.late_packages)
            try:
                await send(reply)
            except websockets.ConnectionClosed:
                pass

        async def lose():
            # A stalled client says nothing. Count from its last message.
            while asyncio.get_running_loop().time() - heard < args.hold:
                await asyncio.sleep(0.05)
            if connection <= args.drops:
                ws.transport.abort()
            else:
                finished.set()

        version = {"major": 0, "minor": 6, "build": 7, "class": "Version"}
        await send({"cmd": "RoomInfo", "time": 0.0, "version": version, "generator_version": version,
                    "seed_name": "reconnect-harness", "games": sorted(packages), "password": False, "permissions": {},
                    "datapackage_checksums": {g: d["checksum"] for g, d in packages.items()}})
        try:
            async for message in ws:
                heard = asyncio.get_running_loop().time()
                for command in json.loads(message):
                    kind = command["cmd"]
                    if kind == "GetDataPackage":
                        wanted = command.get("games") or list(packages)
                        report["package_requests"].append(len(wanted))
                        reply = {"cmd": "DataPackage", "data": {"games": {g: packages[g] for g in wanted}}}
                        if args.late_packages:
                            asyncio.create_task(later(reply))
                        else:
                            await send(reply)
                    elif kind == "Connect":
                        report["slots"].append(command["name"])
                        await send({"cmd": "Connected", "team": 0, "slot": 1, "slot_data": slot,
                                    "players": [{"team": 0, "slot": i, "alias": n, "name": n} for i, (n, _) in slots.items()],
                                    "slot_info": {str(i): {"name": n, "game": g, "type": 1, "group_members": []}
                                                  for i, (n, g) in slots.items()},
                                    "checked_locations": sorted(checked),
                                    "missing_locations": [c for c in locations if c not in checked]},
                                   {"cmd": "ReceivedItems", "index": 0, "items": items})
                        await send({"cmd": "Bounced", "tags": ["DeathLink"],
                                    "data": {"time": connection, "source": "Player2", "cause": f"death {connection}"}})
                        asyncio.create_task(lose())
                    elif kind == "LocationScouts":
                        await send({"cmd": "LocationInfo", "locations": [
                            {"item": ITEM_BASE + n % 190, "location": c, "player": 1, "flags": 0}
                            for n, c in enumerate(command["locations"])]})
                    elif kind == "LocationChecks":
                        report["checks"].update(command["locations"])
                        fresh = [c for c in command["locations"] if c not in checked]
                        checked.update(fresh)
                        if fresh:
                            await send({"cmd": "RoomUpdate", "checked_locations": fresh})
                    elif kind == "Get":
                        await send({"cmd": "Retrieved", "keys": {k: storage.get(k) for k in command["keys"]}})
                    elif kind == "Set":
                        old = storage.get(command["key"])
                        value = old if old is not None else command["default"]
                        for operation in command.get("operations", []):
                            value = apply(value, operation)
                        storage[command["key"]] = value
                        if command.get("want_reply"):
                            await send({"cmd": "SetReply", "key": command["key"],
                                        "value": value, "original_value": old})
                # Packing a large reply takes this server a while. That is not silence.
                heard = asyncio.get_running_loop().time()
        except websockets.ConnectionClosed:
            pass

    async with websockets.serve(handler, "127.0.0.1", args.port, max_size=None,
                                compression="deflate" if args.compress else None):
        print("READY", flush=True)
        await asyncio.wait_for(finished.wait(), timeout=90)
        await asyncio.sleep(1.5)  # the client leaves first
    report["checks"] = {str(k): v for k, v in report["checks"].items()}
    report["package_bytes"] = sum(len(dumps(d)) for d in packages.values())
    report["package_games"] = len(packages)
    print(json.dumps(report, sort_keys=True), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--items", type=int, default=1500)
    parser.add_argument("--games", type=int, default=20, help="other games in the room")
    parser.add_argument("--names", type=int, default=2500, help="names per synthetic game")
    parser.add_argument("--packages", help="JSON with real packages, instead of synthetic ones")
    parser.add_argument("--checked", type=int, default=200)
    parser.add_argument("--drops", type=int, default=2)
    parser.add_argument("--hold", type=float, default=1.0, help="seconds of silence before the socket loss")
    parser.add_argument("--compress", action="store_true")
    parser.add_argument("--late-packages", type=float, default=0.0,
                        help="answer GetDataPackage out of order after this many seconds to simulate late delivery")
    parser.add_argument("--slot-data", default=str(Path(__file__).parent / "fixtures/content-plan/final-two-races.json"))
    asyncio.run(run(parser.parse_args()))


if __name__ == "__main__":
    main()
