"""Offline audit of a Luardex portable prerelease. Never extracts or runs the EXE."""
import argparse
import hashlib
import io
from pathlib import Path
import re
import struct
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[3]

# GitHub Releases asset digests of the checksum lists, recorded 2026-12-26.
PINS = {
    7: "dce7a9c81d914559b1dbf40fb35efeb8f95de98e77f293b05afbf2b739fe3826",
    8: "d39710a8e6e650374ab5ddd4dcfe66a5927e73b5e380218787814db4262f36d9",
}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def checked(path, digest):
    data = path.read_bytes()
    check(hashlib.sha256(data).hexdigest() == digest, f"SHA-256 mismatch: {path.name}")
    return data


def members(archive):
    names = archive.namelist()
    check(len(set(names)) == len(names), "duplicate ZIP member")
    return {n for n in names if not n.endswith("/")}


def same_source(original, released):
    return original == released or (
        b"\0" not in original and released.replace(b"\r\n", b"\n") == original
    )


def inspect_pe(exe, version):
    pe = struct.unpack_from("<I", exe, 60)[0]
    check(exe.startswith(b"MZ") and exe[pe:pe+6] == b"PE\0\0\x64\x86", "expected AMD64 PE")
    optional = pe + 24
    check(struct.unpack_from("<H", exe, optional)[0] == 0x20B, "expected PE32+")
    check(struct.unpack_from("<H", exe, optional+68)[0] == 2, "expected Windows GUI")
    check((version + "\0").encode("utf-16le") in exe, "missing release version string")
    size = struct.unpack_from("<I", exe, optional+112+4*8+4)[0]
    print(f"  AMD64 GUI, {len(exe)} bytes, certificate table {size} bytes")


def verify(folder, number, pin):
    version = f"0.1.0-alpha.{number}"
    tag = "v" + version
    prefix = "Luardex-" + version
    portable, source = prefix + "-win-x64.zip", prefix + "-source.zip"
    listing = checked(folder / f"Luardex-alpha{number}-SHA256.txt", pin)
    entries = {}
    for line in listing.decode("ascii").splitlines():
        digest, name = line.split("  ", 1)
        check(re.fullmatch("[0-9a-f]{64}", digest) and name not in entries, "invalid checksum list")
        entries[name] = digest
    check(entries.keys() == {portable, source, "Luardex.exe"}, "unexpected checksum targets")
    sha = subprocess.check_output(
        ["git", "rev-parse", "--verify", "--end-of-options", f"refs/tags/{tag}^{{commit}}"],
        cwd=ROOT,
    ).strip()
    check(re.fullmatch(rb"[0-9a-f]{40}(?:[0-9a-f]{24})?", sha), "expected a full Git commit ID")
    print(tag, sha.decode())
    with zipfile.ZipFile(io.BytesIO(checked(folder / portable, entries[portable]))) as archive:
        check(sorted(archive.namelist()) == ["Luardex.exe", "START-HERE.txt"], "unexpected portable contents")
        exe = archive.read("Luardex.exe")
        check(hashlib.sha256(exe).hexdigest() == entries["Luardex.exe"], "EXE hash mismatch")
        inspect_pe(exe, version)
        guide = archive.read("START-HERE.txt").replace(b"\r\n", b"\n")
        for token in [tag, "--dev-profile --keep-taskbar --settings", "--dev-profile --exit",
                      "--restore-windows", "DesktopExtension.Dev"]:
            check(token.encode() in guide, f"missing guide text: {token}")

    # Compare all file names and bytes, allowing only LF -> CRLF for text exported on Windows.
    reference = subprocess.check_output(
        ["git", "-c", "core.autocrlf=false", "archive", "--format=zip", "--", sha.decode("ascii")],
        cwd=ROOT,
    )
    with zipfile.ZipFile(io.BytesIO(reference)) as tree, \
            zipfile.ZipFile(io.BytesIO(checked(folder / source, entries[source]))) as dist:
        check(dist.comment == sha, "source ZIP commit mismatch")
        files = members(tree)
        check(members(dist) == {prefix + "/" + f for f in files}, "source file list differs")
        crlf = 0
        for f in sorted(files):
            original = tree.read(f)
            released = dist.read(prefix + "/" + f)
            check(same_source(original, released), f"source content differs: {f}")
            crlf += original != released
        check(tree.read("packaging/Portable-Start.txt") == guide, "guide differs from tag")
        check(f'set(written "{version}")'.encode() in tree.read("cmake/LuardexVersion.cmake"), "CMake version")
        for f in ("README.md", "README.en.md"):
            check(portable.encode() in tree.read(f), f"download name in {f}")
        print(f"  OK: checksums, guide, source {len(files)} files ({crlf} CRLF-only)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("alpha", type=int)
    parser.add_argument("--list-sha256", help="independently recorded digest for a new release")
    args = parser.parse_args()
    pin = PINS.get(args.alpha, args.list_sha256)
    if not pin:
        parser.error("record the checksum list digest first")
    try:
        verify(args.folder, args.alpha, pin)
    except (ValueError, OSError, zipfile.BadZipFile, struct.error, subprocess.CalledProcessError) as exc:
        sys.exit(f"FAIL: {exc}")
