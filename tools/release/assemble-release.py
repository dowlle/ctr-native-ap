#!/usr/bin/env python3
"""Assemble the complete CTR-AP release asset set from hosted build outputs.

This command only combines already-built bytes.  It does not build, publish,
tag, sign, or include game assets.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent))

import release_policy
from release_policy import (
    MANIFEST_NAME,
    VERSION,
    sha256,
    signed_asset_names,
    standard_asset_names,
)


ASSET_NAMES = release_policy.STANDARD_ASSET_NAMES
ASSET_DIR = "assets"
HEX40 = re.compile(r"^[0-9a-f]{40}$")
ARTIFACT_ARCHIVE = {
    "windows": re.compile(r"^ctr-ap-windows-x86-([0-9a-f]{12,40})\.zip$"),
    "linux": re.compile(r"^ctr-ap-linux-x86-([0-9a-f]{12,40})\.tar\.gz$"),
}
# The separate box authoring download (CTR_AP_AUTHORING). Its own CI archive,
# its own release asset; it never enters the player client archive or the
# signed manifest.
AUTHORING_ARCHIVE = {
    "windows": re.compile(r"^ctr-ap-authoring-windows-x86-([0-9a-f]{12,40})\.zip$"),
    "linux": re.compile(r"^ctr-ap-authoring-linux-x86-([0-9a-f]{12,40})\.tar\.gz$"),
}
AUTHORING_BINARY = {"windows": "ctr_native_ap_authoring.exe", "linux": "ctr_native_ap_authoring"}
NATIVE_COMPANIONS = (
    "ap/ap_version.h",
    "tools/release-versions.sh",
    "tools/ci/package-client.py",
    "tools/extract-assets/extract_assets.py",
    "SETUP.md",
    "ap-config.example.txt",
    "LICENSE",
    "THIRD_PARTY_NOTICES.md",
    "default_controls.ini",
    "support-bundle.bat",
    "support-bundle.ps1",
    "support-bundle.sh",
)


class AssemblyError(ValueError):
    """An input failed a release assembly gate."""


def fail(message: str) -> None:
    raise AssemblyError(message)


def refuse_existing_entries(output: Path, names: list[str]) -> None:
    """Reject any existing directory entry, including a dangling symlink.

    ``Path.exists()`` follows a symlink and reports a dangling one as absent, so
    a planted symlink would slip past a preflight and the writer would follow it
    and create a file outside the release directory.  ``os.path.lexists`` tests
    the directory entry itself without following it.
    """
    existing = [name for name in names if os.path.lexists(output / name)]
    if existing:
        fail(f"refusing to overwrite existing release asset(s): {', '.join(existing)}")


def write_manifest(output: Path, version: str) -> Path:
    """Write the signed client manifest from the final archive bytes.

    Called only after both client archives are final.  Sorted keys, UTF-8 and a
    single trailing LF keep the bytes deterministic for the out-of-CI signature.
    ``O_CREAT | O_EXCL`` refuses any existing directory entry, including a
    dangling symlink, and never follows one, so a check-then-write race cannot
    redirect the manifest outside the release directory.
    """
    tag = version if version.startswith("v") else f"v{version}"
    artifacts = {name: sha256(output / name) for name in signed_asset_names(tag)}
    destination = output / MANIFEST_NAME
    payload = (
        json.dumps(
            {"version": tag, "artifacts": artifacts},
            indent=2,
            ensure_ascii=True,
            sort_keys=True,
        )
        + "\n"
    ).encode("utf-8")
    try:
        handle = os.open(destination, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
    except FileExistsError:
        fail(f"refusing to overwrite existing {MANIFEST_NAME}")
    except OSError as error:
        fail(f"cannot create {MANIFEST_NAME}: {error}")
    with os.fdopen(handle, "wb") as stream:
        stream.write(payload)
    return destination


def safe_member(name: str) -> PurePosixPath:
    if "\\" in name:
        fail(f"archive member uses a backslash: {name!r}")
    path = PurePosixPath(name)
    if path.is_absolute() or any(part in ("", ".", "..") for part in path.parts):
        fail(f"unsafe archive member path: {name!r}")
    return path


def check_checksum(path: Path) -> None:
    sidecar = Path(str(path) + ".sha256")
    if not sidecar.is_file():
        fail(f"missing checksum sidecar: {sidecar}")
    lines = sidecar.read_text(encoding="utf-8").splitlines()
    if len(lines) != 1:
        fail(f"checksum sidecar must contain one line: {sidecar}")
    fields = lines[0].split()
    if len(fields) != 2 or fields[1] != path.name or not re.fullmatch(r"[0-9a-f]{64}", fields[0]):
        fail(f"malformed checksum sidecar: {sidecar}")
    actual = sha256(path)
    if fields[0] != actual:
        fail(f"checksum mismatch for {path.name}: sidecar has {fields[0]}, actual is {actual}")


def find_one(root: Path, predicate, label: str) -> Path:
    candidates = sorted(path for path in root.rglob("*") if path.is_file() and predicate(path))
    if len(candidates) != 1:
        names = ", ".join(str(path) for path in candidates) or "none"
        fail(f"expected exactly one {label} in {root}, found {len(candidates)}: {names}")
    return candidates[0]


def unpack_artifact(
    archive: Path, platform: str, destination: Path, authoring: bool = False
) -> tuple[Path, dict, list[tuple[Path, str]]]:
    """Extract a package-client archive after checking its complete shape.

    Returns the extracted native binary, its BUILD.json metadata, and the
    bundled ``assets/`` tree as ``(path, relative posix name)`` pairs.
    """
    if authoring:
        binary_name = AUTHORING_BINARY[platform]
    else:
        binary_name = "ctr_native_ap.exe" if platform == "windows" else "ctr_native_ap"
    helper_names = {"support-bundle.bat", "support-bundle.ps1"} if platform == "windows" else {"support-bundle.sh"}
    variant_names = {"HELP-PLACE-BOXES.md", "AUTHORING-BUILD.txt"} if authoring else {"ap-config.example.txt"}
    allowed = {
        binary_name,
        "versions.txt",
        "extract_assets.py",
        "SETUP.md",
        "LICENSE",
        "THIRD_PARTY_NOTICES.md",
        # Vendored code licenses shipped beside the client (package-client.py).
        "LICENSE-xdelta3.txt",
        "LICENSE-utf8proc.md",
        "default_controls.ini",
        "BUILD.json",
        "BUILD-NOTICE.txt",
        *variant_names,
        *helper_names,
    }
    # Build archives carry a build-only notice that never ships in a release.
    dropped = {"BUILD-NOTICE.txt"}
    members: list[tuple[str, bytes]] = []
    root_name: str | None = None

    def classify(name: str) -> str | None:
        """Validate one member and return its path relative to the archive root."""
        nonlocal root_name
        path = safe_member(name)
        if len(path.parts) < 2:
            fail(f"build archive member must live under a single root: {name!r}")
        root_name = root_name or path.parts[0]
        if root_name != path.parts[0]:
            fail(f"build archive has more than one root directory: {name!r}")
        relative = PurePosixPath(*path.parts[1:])
        if len(relative.parts) == 1:
            if relative.parts[0] not in allowed:
                fail(f"unexpected build archive member: {name!r}")
        elif relative.parts[0] != ASSET_DIR:
            fail(f"unexpected build archive directory: {name!r}")
        return str(relative)

    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as bundle:
            for info in bundle.infolist():
                if info.is_dir():
                    safe_member(info.filename.rstrip("/"))
                    continue
                if (info.external_attr >> 16) & 0o170000 == 0o120000:
                    fail(f"symlink in build archive: {info.filename!r}")
                relative = classify(info.filename)
                members.append((relative, bundle.read(info)))
    else:
        with tarfile.open(archive, "r:gz") as bundle:
            for info in bundle.getmembers():
                if info.isdir():
                    safe_member(info.name.rstrip("/"))
                    continue
                if not info.isfile() or info.issym() or info.islnk():
                    fail(f"non-regular build archive member: {info.name!r}")
                relative = classify(info.name)
                stream = bundle.extractfile(info)
                if stream is None:
                    fail(f"cannot read build archive member: {info.name!r}")
                members.append((relative, stream.read()))
    if root_name is None:
        fail(f"empty build archive: {archive}")
    names = [name for name, _ in members]
    if len(names) != len(set(names)):
        fail(f"duplicate build archive member in {archive.name}")
    required = {binary_name, "BUILD.json"}
    if authoring:
        required |= {"HELP-PLACE-BOXES.md", "AUTHORING-BUILD.txt"}
    missing = sorted(required - set(names))
    if missing:
        fail(f"build archive lacks required member(s): {', '.join(missing)}")
    destination.mkdir(parents=True)
    assets: list[tuple[Path, str]] = []
    for name, data in members:
        if name in dropped:
            continue
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        os.chmod(target, 0o644)
        if PurePosixPath(name).parts[0] == ASSET_DIR:
            assets.append((target, name))
    if platform == "linux":
        os.chmod(destination / binary_name, 0o755)
    try:
        metadata = json.loads((destination / "BUILD.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        fail(f"invalid BUILD.json in {archive.name}: {error}")
    if not isinstance(metadata, dict):
        fail(f"BUILD.json must contain an object: {archive.name}")
    assets.sort(key=lambda item: item[1])
    return destination / binary_name, metadata, assets


def load_package_client(source: Path):
    script = source / "tools" / "ci" / "package-client.py"
    if not script.is_file():
        return None
    spec = importlib.util.spec_from_file_location("ctr_package_client", script)
    if spec is None or spec.loader is None:
        return None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def validate_build(
    source: Path, platform: str, archive: Path, debug: Path, binary: Path, metadata: dict,
    authoring: bool = False,
) -> None:
    expected_commit = subprocess.check_output(
        ["git", "-C", str(source), "rev-parse", "HEAD"], text=True
    ).strip()
    if not HEX40.fullmatch(expected_commit):
        fail(f"native source HEAD is not a full commit id: {expected_commit!r}")
    if metadata.get("source_commit") != expected_commit:
        fail(f"{platform} artifact source_commit does not match native source HEAD")
    variant = "authoring" if authoring else "ap"
    if metadata.get("platform") != platform or metadata.get("variant") != variant:
        fail(f"{platform} artifact is not an {variant} {platform} build")
    if bool(metadata.get("authoring")) != authoring:
        fail(f"{platform} artifact authoring flag does not match its variant")
    if metadata.get("executable_sha256") != sha256(binary):
        fail(f"{platform} BUILD.json executable hash does not match archive bytes")
    if metadata.get("debug_sha256") != sha256(debug):
        fail(f"{platform} BUILD.json debug hash does not match sidecar bytes")
    match = (AUTHORING_ARCHIVE if authoring else ARTIFACT_ARCHIVE)[platform].match(archive.name)
    if match is None or not expected_commit.startswith(match.group(1)):
        fail(f"{platform} archive name does not identify native source commit")
    # package-client performed the platform ABI, split-debug and debuglink gates
    # while creating this artifact. Repeat them here whenever the required host
    # inspection tools can parse the extracted native binary.
    package_client = load_package_client(source)
    if package_client is not None:
        try:
            package_client.verify(platform, binary, variant)
        except Exception as error:
            fail(f"{platform} package-client validation failed: {error}")


def read_source_identity(source: Path) -> tuple[str, str]:
    header = source / "ap" / "ap_version.h"
    text = header.read_text(encoding="utf-8")
    compat = re.search(r'^#define\s+CTR_AP_COMPAT_VERSION\s+"([^"]+)"', text, re.MULTILINE)
    build = re.search(r'^#define\s+CTR_AP_VERSION\s+"([^"]+)"', text, re.MULTILINE)
    if compat is None or build is None:
        fail(f"could not read release identities from {header}")
    return compat.group(1).removeprefix("v"), build.group(1).removeprefix("v")


def validate_tracked_companions(source: Path) -> None:
    result = subprocess.run(
        ["git", "-C", str(source), "ls-files", "--error-unmatch", "--", *NATIVE_COMPANIONS],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    if result.returncode != 0:
        detail = result.stderr.strip() or "a release companion is not tracked"
        fail(f"native source has an untracked or missing release companion: {detail}")


def validate_apworld(path: Path, version: str, source_compat: str) -> None:
    if path.name != "ctr.apworld":
        fail(f"apworld must be named ctr.apworld, got {path.name}")
    if not path.is_file():
        fail(f"missing apworld: {path}")
    with zipfile.ZipFile(path) as bundle:
        names: set[str] = set()
        for info in bundle.infolist():
            member = safe_member(info.filename)
            if member.parts and member.parts[0] != "ctr":
                fail(f"apworld contains an unexpected top-level path: {info.filename!r}")
            if info.is_dir():
                continue
            if info.filename in names:
                fail(f"apworld contains duplicate member: {info.filename!r}")
            names.add(info.filename)
        required = {"ctr/archipelago.json", "ctr/version.py"}
        if not required <= names:
            fail(f"apworld lacks required identity files: {sorted(required - names)}")
        try:
            manifest = json.loads(bundle.read("ctr/archipelago.json"))
            version_py = bundle.read("ctr/version.py").decode("utf-8")
        except (json.JSONDecodeError, UnicodeDecodeError, KeyError) as error:
            fail(f"cannot read apworld identity: {error}")
    manifest_version = manifest.get("world_version")
    compat = re.search(r'^COMPAT_VERSION\s*=\s*"([^"]+)"', version_py, re.MULTILINE)
    build = re.search(r'^BUILD_VERSION\s*=\s*"([^"]+)"', version_py, re.MULTILINE)
    expected_compat = version.split("-", 1)[0]
    if manifest.get("game") != "Crash Team Racing":
        fail("apworld manifest is not Crash Team Racing")
    if manifest_version != expected_compat or manifest_version != source_compat:
        fail(f"apworld compatibility {manifest_version!r} does not match release {expected_compat}")
    if compat is None or compat.group(1) != expected_compat:
        fail("apworld COMPAT_VERSION does not match its manifest/release")
    if build is None or build.group(1).removeprefix("v") != version:
        fail("apworld BUILD_VERSION does not match the requested release version")


def validate_template(path: Path, version: str, source_compat: str) -> None:
    if not path.is_file() or path.stat().st_size == 0:
        fail(f"missing or empty generated template: {path}")
    text = path.read_text(encoding="utf-8-sig")
    if "game: Crash Team Racing" not in text or "Crash Team Racing:" not in text:
        fail("template does not describe Crash Team Racing")
    expected = f"Crash Team Racing: {source_compat}"
    if expected not in text:
        fail(f"template does not require apworld version {source_compat}")
    if version.split("-", 1)[0] != source_compat:
        fail("release build version and compatibility version disagree")


def write_checksum(path: Path) -> None:
    path.with_name(path.name + ".sha256").write_text(f"{sha256(path)}  {path.name}\n", encoding="utf-8")


SOLO_RUNTIME_DIR = "solo-runtime"
SOLO_INTERPRETER = {"windows": "python/python.exe", "linux": "python/bin/python3.12"}


def read_runtime_manifest(text: str) -> dict[str, str]:
    """RUNTIME.txt is `key: value` lines (tools/solo/build-runtime.py)."""
    result = {}
    for line in text.splitlines():
        key, sep, value = line.partition(":")
        if sep and not line.startswith("#"):
            result[key.strip()] = value.strip()
    return result


SOLO_RUNTIME_FROM = (0, 3, 0)  # releases from 0.3.0 on must carry the solo runtime (#89)


def solo_runtime_required(version: str) -> bool:
    numbers = re.match(r"^v?(\d+)\.(\d+)\.(\d+)", version)
    return bool(numbers) and tuple(int(n) for n in numbers.groups()) >= SOLO_RUNTIME_FROM


def runtime_tree_sha256(files: list[tuple[str, str]]) -> str:
    """Same digest as tools/solo/build-runtime.py: sorted (relative path,
    file SHA-256) pairs of every file except RUNTIME.txt."""
    import hashlib
    digest = hashlib.sha256()
    for rel, file_sha in sorted(files):
        if rel == "RUNTIME.txt":
            continue
        digest.update(rel.encode() + b"\0" + file_sha.encode() + b"\n")
    return digest.hexdigest()


def solo_runtime_entries(runtime: Path, platform: str, apworld: Path) -> list[tuple[Path, str]]:
    """Check a built solo runtime (#89) and return its archive entries."""
    manifest_path = runtime / "RUNTIME.txt"
    if not manifest_path.is_file():
        fail(f"{platform} solo runtime has no RUNTIME.txt: {runtime}")
    manifest = read_runtime_manifest(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("platform") != platform:
        fail(f"solo runtime platform is {manifest.get('platform')!r}, expected {platform}")
    if manifest.get("interpreter") != SOLO_INTERPRETER[platform]:
        fail(f"{platform} solo runtime names interpreter {manifest.get('interpreter')!r}")
    if manifest.get("ctr.apworld sha256") != sha256(apworld):
        fail(f"{platform} solo runtime was built for another ctr.apworld")
    entries = []
    for path in sorted(runtime.rglob("*")):
        if path.is_symlink():
            fail(f"solo runtime contains a symlink: {path}")
        if path.is_file():
            entries.append((path, f"{SOLO_RUNTIME_DIR}/{path.relative_to(runtime).as_posix()}"))
    names = {name for _, name in entries}
    for needed in (SOLO_INTERPRETER[platform], "ctr_solo.py", "archipelago/MultiServer.py"):
        if f"{SOLO_RUNTIME_DIR}/{needed}" not in names:
            fail(f"{platform} solo runtime lacks {needed}")
    # The files must be the ones RUNTIME.txt describes.
    tree = runtime_tree_sha256([(path.relative_to(runtime).as_posix(), sha256(path)) for path, _ in entries])
    if manifest.get("tree sha256") != tree:
        fail(f"{platform} solo runtime files differ from its RUNTIME.txt (tree sha256)")
    if manifest.get("ctr_solo.py sha256") != sha256(runtime / "ctr_solo.py"):
        fail(f"{platform} solo runtime ctr_solo.py differs from its RUNTIME.txt")
    if b"preview-pads" in (runtime / "ctr_solo.py").read_bytes() and f"{SOLO_RUNTIME_DIR}/pad_preview.py" not in names:
        fail(f"{platform} solo runtime lacks pad_preview.py")
    return entries


def create_archive(destination: Path, root_name: str, entries: list[tuple[Path, str]], linux: bool) -> None:
    """Write one release bundle from ``(source path, relative posix name)`` pairs."""
    ordered = sorted(entries, key=lambda item: item[1])
    seen = [name for _, name in ordered]
    if len(seen) != len(set(seen)):
        fail("duplicate member in release bundle")
    if linux:
        executables = {"ctr_native_ap", AUTHORING_BINARY["linux"], "support-bundle.sh",
                       f"{SOLO_RUNTIME_DIR}/{SOLO_INTERPRETER['linux']}"}
        with tarfile.open(destination, "w:gz") as bundle:
            written: set[str] = set()

            def add_directory(name: str) -> None:
                if name in written:
                    return
                written.add(name)
                info = tarfile.TarInfo(name)
                info.type = tarfile.DIRTYPE
                info.mode = 0o755
                bundle.addfile(info)

            add_directory(root_name)
            for path, relative in ordered:
                parts = PurePosixPath(relative).parts
                for depth in range(1, len(parts)):
                    add_directory(f"{root_name}/" + "/".join(parts[:depth]))
                info = bundle.gettarinfo(str(path), arcname=f"{root_name}/{relative}")
                if not info.isfile():
                    fail(f"release input is not a regular file: {path}")
                info.mode = 0o755 if relative in executables else 0o644
                with path.open("rb") as stream:
                    bundle.addfile(info, stream)
    else:
        with zipfile.ZipFile(destination, "w", zipfile.ZIP_DEFLATED) as bundle:
            for path, relative in ordered:
                bundle.write(path, f"{root_name}/{relative}")


def assemble_authoring(source: Path, version: str, platform: str, artifact_dir: Path,
                       output: Path, temp: Path) -> Path:
    """Repackage the box authoring CI archive as its own release download.

    Same gates as the player client (checksums, BUILD.json provenance, exact
    member set, platform checks), then the archive is rewritten under a
    release-named root without the build-only files. Returns the archive path.
    """
    archive = find_one(
        artifact_dir,
        lambda p: AUTHORING_ARCHIVE[platform].fullmatch(p.name) is not None,
        f"{platform} box authoring archive",
    )
    check_checksum(archive)
    debug_name = AUTHORING_BINARY[platform] + ".debug"
    debug = find_one(artifact_dir, lambda p: p.name == debug_name, f"{platform} box authoring debug sidecar")
    check_checksum(debug)
    staging = temp / f"authoring-{platform}"
    binary, metadata, _ = unpack_artifact(archive, platform, staging, authoring=True)
    shutil.copy2(debug, staging / debug_name)
    validate_build(source, platform, archive, debug, binary, metadata, authoring=True)
    entries = []
    for path in sorted(p for p in staging.rglob("*") if p.is_file()):
        relative = path.relative_to(staging).as_posix()
        if relative in ("BUILD.json", debug_name):
            continue
        entries.append((path, relative))
    tag = f"v{version}"
    name = release_policy.authoring_asset_name(tag, platform)
    destination = output / name
    create_archive(destination, f"ctr-archipelago-{tag}-box-authoring", entries, linux=platform == "linux")
    write_checksum(destination)
    return destination


def assemble(args: argparse.Namespace) -> list[Path]:
    version = args.version.removeprefix("v")
    if not VERSION.fullmatch(version):
        fail(f"invalid release version: {args.version!r}")
    source = args.native_source.resolve()
    output = args.output_dir.resolve()
    if not (source / ".git").exists():
        fail(f"native source is not a git checkout: {source}")
    clean = subprocess.run(
        ["git", "-C", str(source), "diff", "--quiet", "HEAD", "--"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    if clean.returncode != 0:
        detail = clean.stderr.strip() or "tracked changes are present"
        fail(f"native source checkout is not clean: {detail}")
    validate_tracked_companions(source)
    source_compat, source_build = read_source_identity(source)
    rehearsal = getattr(args, "rehearsal", False)
    if not rehearsal and source_build != version:
        fail(f"native source CTR_AP_VERSION is {source_build!r}, requested {version!r}")
    if source_compat != source_build.split("-", 1)[0]:
        fail("native source compatibility version does not match requested release")
    validate_apworld(args.apworld.resolve(), source_build, source_compat)
    validate_template(args.template.resolve(), source_build, source_compat)
    output.mkdir(parents=True, exist_ok=True)
    expected_assets = standard_asset_names(version)
    authoring_assets = release_policy.authoring_asset_names(version) if getattr(args, "authoring", False) else []
    refuse_existing_entries(output, [*expected_assets, *authoring_assets, MANIFEST_NAME])
    with tempfile.TemporaryDirectory(prefix="ctr-release-") as temporary:
        temp = Path(temporary)
        staged: dict[str, tuple[Path, dict, list[tuple[Path, str]]]] = {}
        artifact_inputs = (
            ("windows", args.windows_artifacts.resolve()),
            ("linux", args.linux_artifacts.resolve()),
        )
        for platform, artifact_dir in artifact_inputs:
            archive = find_one(
                artifact_dir,
                lambda p, platform=platform: ARTIFACT_ARCHIVE[platform].fullmatch(p.name) is not None,
                f"{platform} AP archive",
            )
            check_checksum(archive)
            debug_name = "ctr_native_ap.exe.debug" if platform == "windows" else "ctr_native_ap.debug"
            debug = find_one(
                artifact_dir,
                lambda p, debug_name=debug_name: p.name == debug_name,
                f"{platform} debug sidecar",
            )
            check_checksum(debug)
            unpacked, metadata, assets = unpack_artifact(archive, platform, temp / platform)
            staged[platform] = (unpacked, metadata, assets)
            # package-client.verify resolves the sidecar as <binary>.debug.
            shutil.copy2(debug, temp / platform / debug_name)
            validate_build(source, platform, archive, debug, unpacked, metadata)
        root_name = f"ctr-archipelago-v{version}"
        common = [
            source / "tools" / "extract-assets" / "extract_assets.py",
            source / "SETUP.md",
            source / "ap-config.example.txt",
            source / "LICENSE",
            source / "THIRD_PARTY_NOTICES.md",
            source / "default_controls.ini",
            args.apworld.resolve(),
        ]
        helper = [source / "support-bundle.bat", source / "support-bundle.ps1"]
        for path in common + helper:
            if not path.is_file():
                fail(f"missing release companion file: {path}")
        versions = subprocess.check_output(
            ["bash", str(source / "tools" / "release-versions.sh")], cwd=source, text=True
        )
        identity_version = source_build if rehearsal else version
        if f"CTR-AP build: v{identity_version}" not in versions and f"CTR-AP build: {identity_version}" not in versions:
            fail("versions.txt does not carry the requested build identity")
        (temp / "versions.txt").write_text(versions, encoding="utf-8")
        bundle_common = [*common, temp / "versions.txt"]
        # The player client vendors xdelta3 and utf8proc for the patch importer;
        # their licenses ship beside it under the names package-client.py uses.
        vendor_licenses = [
            (source / "vendor" / "xdelta3" / "LICENSE", "LICENSE-xdelta3.txt"),
            (source / "vendor" / "utf8proc" / "LICENSE.md", "LICENSE-utf8proc.md"),
        ]
        for path, _ in vendor_licenses:
            if not path.is_file():
                fail(f"missing release companion file: {path}")
        if not (source / "support-bundle.sh").is_file():
            fail("missing release companion file: support-bundle.sh")
        windows_assets = staged["windows"][2]
        linux_assets = staged["linux"][2]
        if [name for _, name in windows_assets] != [name for _, name in linux_assets]:
            fail("windows and linux build archives carry different asset trees")
        for (windows_path, name), (linux_path, _) in zip(windows_assets, linux_assets):
            if sha256(windows_path) != sha256(linux_path):
                fail(f"windows and linux build archives disagree on asset bytes: {name}")
        windows_files = [
            (staged["windows"][0], "ctr_native_ap.exe"),
            *((path, path.name) for path in [*bundle_common, *helper]),
            *vendor_licenses,
            *windows_assets,
        ]
        linux_files = [
            (staged["linux"][0], "ctr_native_ap"),
            *((path, path.name) for path in bundle_common),
            (source / "support-bundle.sh", "support-bundle.sh"),
            *vendor_licenses,
            *linux_assets,
        ]
        # The solo runtime (#89) ships inside both client archives, so the
        # signed manifest covers it. Both or neither.
        solo_windows = getattr(args, "solo_runtime_windows", None)
        solo_linux = getattr(args, "solo_runtime_linux", None)
        if (solo_windows is None) != (solo_linux is None):
            fail("give both --solo-runtime-windows and --solo-runtime-linux, or neither")
        if solo_windows is None and solo_runtime_required(version):
            fail(f"release {version} needs the solo runtime: give --solo-runtime-windows and --solo-runtime-linux")
        if solo_windows is not None:
            windows_files += solo_runtime_entries(solo_windows.resolve(), "windows", args.apworld.resolve())
            linux_files += solo_runtime_entries(solo_linux.resolve(), "linux", args.apworld.resolve())
        windows_archive = output / f"ctr-archipelago-v{version}-windows-x86.zip"
        linux_archive = output / f"ctr-archipelago-v{version}-linux-x86.tar.gz"
        create_archive(windows_archive, root_name, windows_files, linux=False)
        create_archive(linux_archive, root_name, linux_files, linux=True)
        shutil.copy2(temp / "windows" / "ctr_native_ap.exe.debug", output / "ctr_native_ap.exe.debug")
        shutil.copy2(temp / "linux" / "ctr_native_ap.debug", output / "ctr_native_ap.debug")
        authoring_outputs = []
        if authoring_assets:
            for platform, artifact_dir in artifact_inputs:
                authoring_outputs.append(
                    assemble_authoring(source, version, platform, artifact_dir, output, temp)
                )
    shutil.copy2(args.apworld, output / "ctr.apworld")
    shutil.copy2(args.template, output / "Crash.Team.Racing.yaml")
    for name in (
        f"ctr-archipelago-v{version}-windows-x86.zip",
        "ctr_native_ap.exe.debug",
        "ctr.apworld",
        f"ctr-archipelago-v{version}-linux-x86.tar.gz",
        "ctr_native_ap.debug",
    ):
        write_checksum(output / name)
    assets = [output / name for name in expected_assets]
    if any(not path.is_file() for path in assets):
        fail("assembly did not produce the complete eleven-asset set")
    manifest = write_manifest(output, version)
    extras = [output / name for name in authoring_assets]
    if any(not path.is_file() for path in extras):
        fail("assembly did not produce the box authoring download")
    return [*assets, *extras, manifest]


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument("--native-source", type=Path, required=True)
    result.add_argument("--windows-artifacts", type=Path, required=True)
    result.add_argument("--linux-artifacts", type=Path, required=True)
    result.add_argument("--apworld", type=Path, required=True)
    result.add_argument("--template", type=Path, required=True)
    result.add_argument(
        "--version",
        required=True,
        help="numeric semver, with optional prerelease and optional leading v",
    )
    result.add_argument("--output-dir", type=Path, required=True)
    result.add_argument("--solo-runtime-windows", type=Path, default=None,
                        help="solo-runtime folder from tools/solo/build-runtime.py --platform windows")
    result.add_argument("--solo-runtime-linux", type=Path, default=None,
                        help="solo-runtime folder from tools/solo/build-runtime.py --platform linux")
    result.add_argument(
        "--authoring",
        action="store_true",
        help="also emit the separate box authoring download (both platforms)",
    )
    result.add_argument(
        "--rehearsal", action="store_true",
        help="label temporary output with --version while checking embedded identities against source",
    )
    return result


def main() -> int:
    try:
        assets = assemble(parser().parse_args())
    except (AssemblyError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile, tarfile.TarError) as error:
        print(f"release assembly failed: {error}", file=sys.stderr)
        return 1
    print(json.dumps({"assets": [str(path) for path in assets]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
