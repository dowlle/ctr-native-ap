"""Exercise the native client's embedded YAML export adapter."""

import json
import runpy
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
adapter = (root / "ap/ap_solo_track_visibility.hpp").read_text().split('R"PY(', 1)[1].split(')PY"', 1)[0]
wrapper = r'''
import hashlib
import json
import os
import sys
from pathlib import Path
from types import SimpleNamespace

GAME = "Crash Team Racing"
CORTEX_FOLDER = "cortex-vortex"
CORTEX_ID = "cortex-vortex"
CORTEX_FILES = ("race.lev", "race.vrm", "relic.lev", "relic.vrm")
CORTEX_PINS = [(name.split(".")[1], "", len(name)) for name in CORTEX_FILES]

def _loose_tracks(paths, assets):
    return SimpleNamespace(has=lambda pins: True)

def sha256_file(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def _descriptor_sources(paths):
    return []

def _custom_tracks(doc):
    return doc[GAME].get("custom_tracks", [])

def _section(doc):
    return doc[GAME]

def _cortex_pick(section):
    return section.get("cortex_vortex_track") in ("in_pool", "own_pad")

class SoloError(ValueError):
    pass

def _carry_relic_pair():
    pass  # The wrapper can pair split modes.

def descriptor(key, revision, merged=False):
    def pins(kind):
        return [{"role": role, "sha256": f"{key}/{revision}/{kind}/{role}", "bytes": 10}
                for role in ("lev", "vrm")]
    entry = {"content_id": key, "revision": revision, "files": pins("main")}
    if merged:
        entry["relic_files"] = pins("relic")
    return entry

def _world_module(name):
    if name == "cortex_vortex":
        pins = [hashlib.sha256(filename.encode()).hexdigest() for filename in CORTEX_FILES]
        return SimpleNamespace(CORTEX_TRACK_KEY="cortex-vortex", CORTEX_VORTEX="Cortex Vortex",
                               CORTEX_LEV_SHA256=pins[0], CORTEX_VRM_SHA256=pins[1],
                               CORTEX_RELIC_LEV_SHA256=pins[2], CORTEX_RELIC_VRM_SHA256=pins[3])
    if name == "content_plan":
        return SimpleNamespace(PACKAGES=[], CORTEX_LAPS=3)
    if name == "destinations":
        return SimpleNamespace(equivalent_track_keys=lambda key: [key])
    if name == "custom_packages":
        def admit_all(entries):
            if len({row["content_id"] for row in entries}) != len(entries):
                raise ValueError("duplicate key")
        return SimpleNamespace(admit_all=admit_all)
    raise AssertionError(name)

def installed_tracks(paths, assets, listed=()):
    rows = []
    for key, revision, merged, origin, usable in [
            ("split", "1.0.0", True, "saphi", True),
            ("split", "2.0.0", False, "saphi", True),
            ("normal", "1.2.0", False, "saphi", True),
            ("normal", "1.10.0", False, "saphi", True),
            ("legacy", "1.0", False, "saphi", True),
            ("registry-only", "1.0.0", False, "local", True),
            ("size-conflict", "1.0.0", False, "saphi", True),
            ("orphan-relic", "1.0.0", True, "saphi", True),
            ("missing-relic", "1.0.0", True, "saphi", True),
            ("patch", "1.0.0", False, "patch", True),
            ("known-patch", "1.0.0", False, "local", True),
            ("local", "1.0.0", False, "local", True),
            ("tt-only", "1.0.0", False, "saphi", False)]:
        entry = descriptor(key, revision, merged)
        if origin == "patch":
            entry["locator"] = {"source_url": "https://example.invalid/patch"}
        rows.append(dict(id=key + revision, display_name=key, revision=revision, descriptor=entry,
                         origin={"kind": origin}, seed_usable=usable))
    return rows

def _note(text):
    print(text, file=sys.stderr)

def _installed_versions_by_pins(root, files):
    return {"1.0.0"} if files[0]["sha256"].startswith("split/") else set()

def _pinned_file(folders, pin):
    return None

def read_player_yaml(path):
    return json.loads(Path(path).read_text())

def apply_overrides(doc, name, settings):
    if name:
        doc["name"] = name
    for item in settings:
        key, value = item.split("=", 1)
        doc[GAME][key] = json.loads(value)
    return doc

def apply_tracks(paths, doc, assets, picked, guaranteed, page=False):
    if page:
        doc[GAME]["custom_tracks"] = [descriptor(key, "1.0.0", True) for key in picked]
        doc[GAME]["required_entries"] = guaranteed
    return doc

def stamp_requires(doc):
    doc.setdefault("requires", {"version": "0.6.7"})
    return doc

def dump_yaml(doc, path):
    Path(path).write_text(json.dumps(doc))
    if doc.get("fail_dump"):
        raise OSError("simulated write failure")
    if doc.get("competing_file"):
        (Path(path).parent.parent / "yamls" / Path(path).name).write_text("other file")

def clear_tmp(paths):
    pass

def main():
    if sys.argv[1:2] == ["--track-folders"]:
        sys.argv.pop(1)
        assert sys.argv[1] in ("generate", "save-room-yaml", "tracks")
    command, base = sys.argv[1:3]
    folder = Path(base)
    if sys.platform.startswith("linux"):
        def unsupported_link(*args):
            raise OSError("filesystem does not support hard links")
        os.link = unsupported_link
    paths = SimpleNamespace(solo=base, yamls=str(folder / "yamls"), tmp=str(folder / "tmp"),
                            check_one=lambda f: None)
    if command == "tracks":
        result = installed_tracks(paths, base)
    elif command == "generate":
        result = generate(paths, folder / "source.yaml", "RoomPlayer", ["goal_wumpa=800"], True,
                          None, None, "", {"assets": base, "picked": ["new-track"],
                                           "guaranteed": ["new-track"], "page": True})
    else:
        result = save_room_yaml(paths, base, [], [], "RoomPlayer")
    print(json.dumps(result))
    return 0
'''

with tempfile.TemporaryDirectory() as tmp:
    temp = Path(tmp)
    script = temp / "ctr_solo.py"
    script.write_text(wrapper)
    (temp / "tmp").mkdir()
    mock = runpy.run_path(str(script))
    fallback, registry, patches = [], {}, {}
    for row in mock["installed_tracks"](None, tmp):
        entry = row["descriptor"]
        key = entry["content_id"]
        main = ":".join(pin["sha256"] for pin in entry["files"])
        if row["origin"]["kind"] == "saphi":
            fallback.append(main)
        if key == "registry-only":
            registry[main] = [[10, 10, True]]
        if key == "size-conflict":
            registry[main] = [[10, 11, True]]
        if key == "known-patch":
            patches[main] = {"kind": "xdelta", "patch_sha256": "a" * 64, "bigfile_index": 12,
                             "source_url": "https://example.invalid/known-patch", "patch_name": "known.xdelta"}
        if key in ("split", "missing-relic") and "relic_files" in entry:
            fallback.append(":".join(pin["sha256"] for pin in entry["relic_files"]))
    snapshot = temp / "sources.json"
    snapshot.write_text(json.dumps(dict(fallback=fallback, registry=registry, patches=patches)))
    original = {"name": {"Old": 1}, "game": "Crash Team Racing",
                "Crash Team Racing": {"death_link": "on", "custom_tracks": [{"content_id": "old-track"}]}}
    source = temp / "source.yaml"
    source.write_text(json.dumps(original))
    cortex = temp / "tracks/cortex-vortex"
    cortex.mkdir(parents=True)
    for filename in ("race.lev", "race.vrm", "relic.lev", "relic.vrm"):
        (cortex / filename).write_bytes(filename.encode())

    def export(command, *extra):
        run = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                              command, *extra, tmp], check=True, capture_output=True, text=True)
        result = json.loads(run.stdout)
        path = Path(result["yaml_path"])
        return result, path, json.loads(path.read_text())

    bulk_args = ("export-ready-yaml", "[300,200,100]", str(snapshot))
    first, first_path, bulk = export(*bulk_args)
    second, second_path, repeated = export(*bulk_args)
    assert first_path.parent == temp / "exports" and first_path != second_path and bulk == repeated
    assert first["exported"] == second["exported"] == 7 and first["omitted"] == 7
    tracks = {entry["track_key"]: entry for entry in bulk["Crash Team Racing"]["custom_tracks"]}
    assert "relic_files" in tracks["split"] and tracks["split"]["revision"] == "1.0.0"
    assert tracks["normal"]["revision"] == "1.10.0" and tracks["legacy"]["revision"] == "1.0"
    assert [pin["role"] for pin in tracks["cortex-vortex"]["relic_files"]] == ["lev", "vrm"]
    assert tracks["cortex-vortex"]["relic_targets"] == {"sapphire": 300, "gold": 200, "platinum": 100}
    assert tracks["patch"]["locator"]["source_url"].endswith("/patch")
    assert tracks["known-patch"]["locator"]["bigfile_index"] == 12
    assert "registry-only" in tracks and "size-conflict" not in tracks and "orphan-relic" not in tracks
    assert "missing-relic" not in tracks
    assert bulk["Crash Team Racing"]["cortex_vortex_track"] == "in_pool"
    subset = temp / "subset.json"
    split = tracks["split"]
    chosen = dict(title="My track", revision=split["revision"],
                  files=":".join(p["sha256"] for p in split["files"] + split["relic_files"]))
    bundle = dict(name="Relic picks", solo=True, tracks=[chosen])
    subset.write_text(json.dumps(dict(json.loads(snapshot.read_text()), collection=bundle)))
    args = ("export-ready-yaml", "[300,200,100]", str(subset))
    result, chosen_path, exported = export(*args)
    assert result["exported"] == 1 and chosen_path.parent == temp / "yamls"
    assert exported["Crash Team Racing"]["custom_tracks"] == [split]
    assert "cortex_vortex_track" not in exported["Crash Team Racing"]
    chosen["files"] += ":wrong"
    subset.write_text(json.dumps(dict(json.loads(snapshot.read_text()), collection=bundle)))
    failed_subset = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                                    *args, tmp], capture_output=True, text=True)
    assert failed_subset.returncode and "No YAML saved" in failed_subset.stderr
    assert list((temp / "yamls").iterdir()) == [chosen_path]
    chosen_path.unlink()
    # Expanded sends its global flag before the command. Its host knows
    # which pairs are enabled even when all loose files remain on disk.
    listed = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                             "--track-folders", "tracks", tmp], capture_output=True, check=True, text=True)
    split_row = json.loads(listed.stdout)[0]
    main_pair = ":".join(p["sha256"] for p in split["files"])
    relic_pair = ":".join(p["sha256"] for p in split["relic_files"])
    assert split_row["collection_files"] == main_pair + ":" + relic_pair
    active = dict(json.loads(snapshot.read_text()), enabled=[main_pair, relic_pair],
                  split={main_pair: relic_pair})
    subset.write_text(json.dumps(active))
    result, expanded_path, expanded_doc = export("--track-folders", *args)
    assert expanded_doc["Crash Team Racing"]["custom_tracks"] == [split]
    assert result["exported"] == 1 and expanded_path.parent == temp / "exports"
    chosen["files"] = split_row["collection_files"]
    active.update(collection=bundle, enabled=[main_pair])
    subset.write_text(json.dumps(active))
    disabled = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                               "--track-folders", *args, tmp], capture_output=True, text=True)
    assert disabled.returncode and "No YAML saved" in disabled.stderr
    _, expanded_room_path, expanded_room = export("--track-folders", "export-room-yaml")
    expanded_room_path.unlink()
    _, room_path, room = export("export-room-yaml")
    assert expanded_room == room
    assert room_path.parent == temp / "yamls" and room["name"] == "RoomPlayer"
    assert room["requires"] == {"version": "0.6.7"} and json.loads(source.read_text()) == original
    settings = room["Crash Team Racing"]
    assert settings["death_link"] == "on" and settings["goal_wumpa"] == 800
    assert settings["required_entries"] == ["new-track"]
    expected = mock["descriptor"]("new-track", "1.0.0", True)
    expected["track_key"] = expected.pop("content_id")
    assert settings["custom_tracks"] == [expected]
    source.write_text(json.dumps({"name": "Test", "Crash Team Racing": {"custom_tracks": ["new-track"]}}))
    script.write_text(wrapper + """
def _expand_track_keys(section, path):
    assert section["goal_wumpa"] == 800
    assert section["custom_tracks"] == ["new-track"]
    section["custom_tracks"] = [descriptor("new-track", "1.0.0", True)]

def apply_tracks(paths, doc, assets, picked, guaranteed, page=False):
    entry = descriptor(picked[0], "1.0.0", True)
    if entry not in doc[GAME]["custom_tracks"]:
        doc[GAME]["custom_tracks"].append(entry)
    return doc
""")
    _, shorthand_path, shorthand = export("--track-folders", "export-room-yaml")
    assert shorthand["Crash Team Racing"]["custom_tracks"] == [expected]
    shorthand_path.unlink()
    source.write_text(json.dumps(original))
    # The preset runtime resolves its installed pool itself. Export must
    # take the same path as generation, after applying option edits.
    script.write_text(wrapper + """
def _is_custom_chaos(paths, source):
    return Path(source).name == "source.yaml"

def _apply_custom_chaos(paths, doc, tracks):
    assert doc[GAME]["goal_wumpa"] == 800
    assert tracks["picked"] == ["new-track"]
    doc[GAME]["custom_tracks"] = [descriptor("chaos-track", "1.0.0")]
    return doc
""")
    _, chaos_path, chaos = export("export-room-yaml")
    assert chaos["Crash Team Racing"]["custom_tracks"][0]["track_key"] == "chaos-track"
    chaos_path.unlink()
    script.write_text(wrapper)
    source.write_text(json.dumps(dict(original, fail_dump=True)))
    failed = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                             "export-room-yaml", tmp], capture_output=True, text=True)
    assert failed.returncode != 0 and "simulated write failure" in failed.stderr
    assert list((temp / "yamls").iterdir()) == [room_path]
    assert not list((temp / "tmp").iterdir())
    source.write_text(json.dumps(dict(original, competing_file=True)))
    collision = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                                "export-room-yaml", tmp], capture_output=True, text=True)
    competing, = set((temp / "yamls").iterdir()) - {room_path}
    assert collision.returncode != 0 and competing.read_text() == "other file"
    assert not list((temp / "tmp").iterdir())
    # Current runtimes pass parsed single-player and multi-document YAML straight
    # to _prepare_document. They skip read_player_yaml on this generation path.
    script.write_text(wrapper + '''
def _prepare_document(paths, original, source, name, settings, stamp, tracks):
    return original

def generate(paths, source, name, settings, stamp, seed, preset, apworld_sha, tracks):
    originals = json.loads(Path(source).read_text())
    docs = [_prepare_document(paths, doc, source, name, settings, stamp, tracks) for doc in originals]
    return {"docs": docs, "originals": originals}
''')
    cortex_key = "cortex-vortex"
    old_half = {"content_id": cortex_key, "display_name": "Cortex Vortex", "files": [
        {"role": role, "sha256": mock["sha256_file"](cortex / ("relic." + role))} for role in ("lev", "vrm")]}
    game = mock["GAME"]
    own_pad = {game: {"custom_tracks": [old_half], "required_entries": ["Cortex Vortex"]}}
    for originals in ([own_pad], [own_pad, {game: {"custom_tracks": [old_half]}}]):
        source.write_text(json.dumps(originals))
        normal = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                                 "generate", tmp], capture_output=True, text=True, check=True)
        prepared = json.loads(normal.stdout)
        assert prepared["originals"] == originals
        assert [doc[game]["cortex_vortex_track"] for doc in prepared["docs"]] == ["own_pad", "in_pool"][:len(originals)]
        assert all("custom_tracks" not in doc[game] for doc in prepared["docs"])
    script.write_text(wrapper.replace("CORTEX_RELIC_VRM_SHA256=", "OLD_RUNTIME_VRM_SHA256="))
    legacy = subprocess.run([sys.executable, "-I", "-B", "-c", adapter, str(script), "",
                             *bulk_args, tmp], capture_output=True, text=True)
    assert legacy.returncode != 0 and "matching Play Solo runtime and apworld" in legacy.stderr

print("Production YAML export checks passed")
