#!/usr/bin/env python3
"""Build and validate the DirtyWrap payloads bundled inside the ZSU manager.

Commands:
  helper  Compile the aarch64 crash-dump helper with the Android NDK.
  module  Build one DirtyWrap kernel module for a KMI with a local DDK image.
  verify  Validate every staged payload in an asset directory.

Only the Python standard library is used so this runs directly on CI runners.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import posixpath
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PAYLOAD_SOURCE_DIR = (
    ROOT / "src" / "core" / "session" / "backend" / "cve_2026_145930" / "payloads"
)
PAYLOAD_BUILD_DIR = ROOT / "build" / "dirtywrap" / "payloads"
PAYLOAD_OUTPUT_NAME = "crash_dump_helper"
PAYLOAD_SIZE_LIMIT = 1024 * 1024

DIRTYWRAP_BUILD_DIR = ROOT / "build" / "dirtywrap"
DIRTYWRAP_WORK_ROOT = DIRTYWRAP_BUILD_DIR / "work"
DIRTYWRAP_MODULE_SOURCE_DIR = ROOT / "kernel" / "cve_2026_145930"
DIRTYWRAP_MODULE_SOURCES = ("dirtywrap.c", "Makefile")
DIRTYWRAP_MODULE_OUTPUT_NAME = "dirtywrap"
DIRTYWRAP_MODULE_SIZE_LIMIT = 64 * 1024 * 1024

ASSET_DIR = ROOT / "build" / "dirtywrap-assets" / "dirtywrap"
HELPER_ASSET_NAME = "dirtywrap-crash-dump-helper"

KMIS = (
    "android12-5.10",
    "android13-5.10",
    "android13-5.15",
    "android14-5.15",
    "android14-6.1",
    "android15-6.6",
    "android16-6.12",
    "android17-6.18",
)
PATH_PLACEHOLDERS = (
    b"DIRTYWRAP_PLACEHOLDER_FORWARDER_PATH",
    b"DIRTYWRAP_PLACEHOLDER_ROOT_SCRIPT_PATH",
    b"DIRTYWRAP_PLACEHOLDER_GATE_DIR_PATH",
)

DDK_KERNEL_SRC_LABEL = "io.ddk.kernel.src"
DDK_KDIR_PREFIX = "/opt/ddk/kdir/"

PAYLOAD_CFLAGS = [
    "-O2",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-stack-protector",
    "-fno-unwind-tables",
    "-fno-asynchronous-unwind-tables",
    "-fno-ident",
    "-nostdlib",
    "-static",
]


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    sys.exit(1)


def run(cmd: list[str], *, cwd: Path = ROOT, check: bool = True) -> subprocess.CompletedProcess[str]:
    print(f"+ [{cwd.relative_to(ROOT) if cwd != ROOT else '.'}] {' '.join(cmd)}", flush=True)
    proc = subprocess.run(cmd, cwd=str(cwd), text=True)
    if check and proc.returncode != 0:
        sys.exit(proc.returncode)
    return proc


def host_prebuilt_tag() -> str:
    name = platform.system().lower()
    if name == "windows":
        return "windows-x86_64"
    if name == "darwin":
        return "darwin-x86_64"
    return "linux-x86_64"


def resolve_ndk(raw: str | None) -> Path:
    candidate = raw or os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT") or os.environ.get("NDK_ROOT")
    if not candidate:
        fail("Android NDK not found; pass --ndk or set ANDROID_NDK_HOME")
    ndk = Path(candidate)
    if not ndk.is_dir():
        fail(f"Android NDK directory does not exist: {ndk}")
    return ndk


def ndk_tool(ndk: Path, name: str) -> Path:
    suffix = ".exe" if os.name == "nt" else ""
    candidate = ndk / "toolchains" / "llvm" / "prebuilt" / host_prebuilt_tag() / "bin" / f"{name}{suffix}"
    if not candidate.is_file():
        fail(f"NDK tool not found: {candidate}")
    return candidate


def validate_aarch64_executable(path: Path) -> None:
    if not path.is_file():
        fail(f"missing dirtywrap payload {path}")
    size = path.stat().st_size
    if size <= 0 or size > PAYLOAD_SIZE_LIMIT:
        fail(f"invalid dirtywrap payload {path}: size {size} outside (0, {PAYLOAD_SIZE_LIMIT}]")
    data = path.read_bytes()
    if len(data) < 64 or data[:4] != b"\x7fELF":
        fail(f"invalid dirtywrap payload {path}: missing ELF header")
    if data[4] != 2 or data[5] != 1 or data[6] != 1:
        fail(f"invalid dirtywrap payload {path}: not ELF64 little-endian ELF version 1")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 2:
        fail(f"invalid dirtywrap payload {path}: e_type {e_type} is not ET_EXEC")
    if e_machine != 183:
        fail(f"invalid dirtywrap payload {path}: e_machine {e_machine} is not EM_AARCH64")
    phoff = struct.unpack_from("<Q", data, 32)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 54)
    if phnum == 0 or phentsize < 56:
        fail(f"invalid dirtywrap payload {path}: missing ELF64 program header table")
    if phoff > len(data) or phnum * phentsize > len(data) - phoff:
        fail(f"invalid dirtywrap payload {path}: truncated ELF64 program header table")
    has_load = False
    for index in range(phnum):
        p_type = struct.unpack_from("<I", data, phoff + index * phentsize)[0]
        if p_type == 2:
            fail(f"invalid dirtywrap payload {path}: contains PT_DYNAMIC")
        if p_type == 3:
            fail(f"invalid dirtywrap payload {path}: contains PT_INTERP")
        if p_type == 1:
            has_load = True
    if not has_load:
        fail(f"invalid dirtywrap payload {path}: missing PT_LOAD")


def validate_dirtywrap_module(path: Path) -> None:
    if not path.is_file():
        fail(f"missing dirtywrap module {path}")
    size = path.stat().st_size
    if size <= 0 or size > DIRTYWRAP_MODULE_SIZE_LIMIT:
        fail(f"invalid dirtywrap module {path}: size {size} outside (0, {DIRTYWRAP_MODULE_SIZE_LIMIT}]")
    data = path.read_bytes()
    if len(data) < 64 or data[:4] != b"\x7fELF":
        fail(f"invalid dirtywrap module {path}: missing ELF header")
    if data[4] != 2 or data[5] != 1 or data[6] != 1:
        fail(f"invalid dirtywrap module {path}: not ELF64 little-endian ELF version 1")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 1:
        fail(f"invalid dirtywrap module {path}: e_type {e_type} is not ET_REL")
    if e_machine != 183:
        fail(f"invalid dirtywrap module {path}: e_machine {e_machine} is not EM_AARCH64")
    for token in PATH_PLACEHOLDERS:
        count = data.count(token)
        if count == 0:
            fail(f"invalid dirtywrap module {path}: missing placeholder {token.decode('ascii')}")
        if count > 1:
            fail(
                f"invalid dirtywrap module {path}: duplicate placeholder "
                f"{token.decode('ascii')} ({count} occurrences)"
            )


def stage_asset(artifact: Path, name: str, out_dir: Path) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    staged = out_dir / name
    shutil.copy2(artifact, staged)
    print(f"+ [dirtywrap-assets] staged {staged} ({staged.stat().st_size} bytes)", flush=True)
    return staged


def cmd_helper(args: argparse.Namespace) -> None:
    ndk = resolve_ndk(args.ndk)
    sources = [
        PAYLOAD_SOURCE_DIR / "crash_dump_helper.c",
        PAYLOAD_SOURCE_DIR / "crash_dump_helper_aarch64.S",
    ]
    for source in sources:
        if not source.is_file():
            fail(f"missing dirtywrap payload source: {source}")
    clang = ndk_tool(ndk, f"aarch64-linux-android{args.api}-clang")
    PAYLOAD_BUILD_DIR.mkdir(parents=True, exist_ok=True)
    output = PAYLOAD_BUILD_DIR / PAYLOAD_OUTPUT_NAME
    output.unlink(missing_ok=True)
    run(
        [
            str(clang),
            *PAYLOAD_CFLAGS,
            *(str(source) for source in sources),
            "-Wl,--build-id=none",
            "-Wl,-z,max-page-size=4096",
            "-Wl,-e,_start",
            "-o",
            str(output),
        ]
    )
    validate_aarch64_executable(output)
    print(
        f"+ [dirtywrap-payload] validated {output} ({output.stat().st_size} bytes)",
        flush=True,
    )
    stage_asset(output, HELPER_ASSET_NAME, Path(args.out))


def inspect_ddk_image(image: str, kmi: str) -> str:
    proc = subprocess.run(
        ["docker", "image", "inspect", image],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        fail(f"failed to inspect DDK image {image}: {(proc.stderr or proc.stdout).strip()}")
    try:
        entries = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        fail(f"invalid docker image inspect JSON for {image}: {exc}")
    if not isinstance(entries, list) or not entries:
        fail(f"docker image inspect returned no metadata for {image}")
    config = entries[0].get("Config") or {}
    labels = config.get("Labels") or {}
    label = labels.get(DDK_KERNEL_SRC_LABEL)
    if label != kmi:
        fail(
            f"DirtyWrap DDK image {image!r} label "
            f"{DDK_KERNEL_SRC_LABEL}={label!r} does not match requested KMI {kmi!r}; "
            "refusing cross-KMI build"
        )
    kdir = ""
    for item in config.get("Env") or []:
        if isinstance(item, str) and item.startswith("KDIR="):
            kdir = item[len("KDIR="):]
            break
    if not kdir:
        fail(f"DirtyWrap DDK image {image!r} has no Config.Env KDIR")
    normalized = posixpath.normpath(kdir)
    if (
        not kdir.startswith(DDK_KDIR_PREFIX)
        or normalized != kdir.rstrip("/")
        or not normalized.startswith(DDK_KDIR_PREFIX)
        or normalized == DDK_KDIR_PREFIX.rstrip("/")
    ):
        fail(
            f"DirtyWrap DDK image {image!r} Config.Env KDIR={kdir!r} "
            f"must be a nonempty path under {DDK_KDIR_PREFIX}"
        )
    return normalized


def cmd_module(args: argparse.Namespace) -> None:
    if args.kmi not in KMIS:
        fail(f"unknown KMI {args.kmi!r}; supported: {', '.join(KMIS)}")
    for name in DIRTYWRAP_MODULE_SOURCES:
        if not (DIRTYWRAP_MODULE_SOURCE_DIR / name).is_file():
            fail(f"missing dirtywrap module source: {DIRTYWRAP_MODULE_SOURCE_DIR / name}")
    kdir = inspect_ddk_image(args.image, args.kmi)

    DIRTYWRAP_WORK_ROOT.mkdir(parents=True, exist_ok=True)
    DIRTYWRAP_BUILD_DIR.mkdir(parents=True, exist_ok=True)
    work_dir = DIRTYWRAP_WORK_ROOT / args.kmi
    if work_dir.exists():
        shutil.rmtree(work_dir)
    work_dir.mkdir(parents=True)
    for name in DIRTYWRAP_MODULE_SOURCES:
        shutil.copy2(DIRTYWRAP_MODULE_SOURCE_DIR / name, work_dir / name)

    work_rel = work_dir.relative_to(DIRTYWRAP_BUILD_DIR).as_posix()
    cmd = [
        "docker",
        "run",
        "--rm",
        "--network=none",
        "-v",
        f"{DIRTYWRAP_BUILD_DIR.resolve()}:/work",
        args.image,
        "make",
        "-C",
        kdir,
        f"M=/work/{work_rel}",
        "ARCH=arm64",
        "LLVM=1",
    ]
    if args.jobs is not None:
        if args.jobs <= 0:
            fail("--jobs must be a positive integer")
        cmd.append(f"-j{args.jobs}")
    cmd.append("modules")
    run(cmd)

    built = work_dir / f"{DIRTYWRAP_MODULE_OUTPUT_NAME}.ko"
    if not built.is_file():
        candidates = sorted(work_dir.glob("*.ko"))
        if len(candidates) != 1:
            fail(f"kernel module output not found in {work_dir}")
        built = candidates[0]
    validate_dirtywrap_module(built)
    staged = stage_asset(built, f"dirtywrap-{args.kmi}.ko", Path(args.out))
    print(f"+ [dirtywrap-module] validated {staged} ({args.kmi})", flush=True)


def cmd_verify(args: argparse.Namespace) -> None:
    asset_dir = Path(args.dir)
    helper = asset_dir / HELPER_ASSET_NAME
    validate_aarch64_executable(helper)
    missing: list[str] = []
    for kmi in KMIS:
        module = asset_dir / f"dirtywrap-{kmi}.ko"
        if not module.is_file():
            missing.append(kmi)
            continue
        validate_dirtywrap_module(module)
    if missing:
        fail(f"missing DirtyWrap kernel modules: {', '.join(missing)}")
    print(f"verified DirtyWrap helper and {len(KMIS)} kernel modules in {asset_dir}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    helper = sub.add_parser("helper", help="compile and stage the DirtyWrap helper")
    helper.add_argument("--ndk", help="Android NDK directory (default: $ANDROID_NDK_HOME)")
    helper.add_argument("--api", default="35", help="Android API level for clang wrapper (default: 35)")
    helper.add_argument("--out", default=str(ASSET_DIR), help="asset staging directory")
    helper.set_defaults(func=cmd_helper)

    module = sub.add_parser("module", help="build and stage one DirtyWrap kernel module")
    module.add_argument("--kmi", required=True, help="Kernel Module Interface token")
    module.add_argument("--image", required=True, help="local DDK Docker image reference or ID")
    module.add_argument("--out", default=str(ASSET_DIR), help="asset staging directory")
    module.add_argument("--jobs", type=int, default=None, help="parallel make jobs")
    module.set_defaults(func=cmd_module)

    verify = sub.add_parser("verify", help="validate all staged DirtyWrap assets")
    verify.add_argument("--dir", default=str(ASSET_DIR), help="asset directory to validate")
    verify.set_defaults(func=cmd_verify)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
