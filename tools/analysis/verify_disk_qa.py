#!/usr/bin/env python3
"""Host-side replica of the shipped $VERIFY.EXE disk-integrity QA checker.

$VERIFY.EXE (16,281 B, MS-DOS MZ, Microsoft C 5.0, 1988-10-25; SHA-256
b410e7135dc48523452dfd14f2288a1374f9d26f6774337a554190811e1a856d) is a
floppy-verification utility never referenced by the game.  It checks a fixed
list of 91 entries (44 "Game Disk" + 47 "Disk 2"; 78 distinct filenames,
13 names counted twice: 12 shared between passes plus INFOCOM.CMP twice in the
Disk 2 list) by summing every unsigned byte of every listed file into one
32-bit accumulator and comparing against 0x0440e075:

    GOOD     if sum(bytes of all 91 entries) mod 2^32 == 0x0440e075
    NO GOOD  otherwise

There is no per-file checksum table in $VERIFY.EXE: per file it prints only a
"%d%%" progress line (no filename), then a single final GOOD / NO GOOD.  If a
sentinel file (pass 1: BTECH.EXE; pass 2: INFOCOM.CMP) cannot be opened it
prompts for that disk and waits for a key before retrying.

This script reproduces that exact check on a host directory, reports missing
files or the aggregate delta, and can parse the tables directly from a local
copy of $VERIFY.EXE (to guard against drift in this transcription).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

# Verified from the image: file = 0x400 + load-offset; DS link paragraph 0x2b2
# -> DS base file offset 0x400 + 0x2b2*16 = 0x2f20.
LOAD_BASE = 0x400
DS_BASE = LOAD_BASE + 0x2B2 * 0x10
NAME_PTRS_DS = 0x3C6
LIST1_DS = 0x502       # Disk 1 ("Game Disk"), length at DS:0x55e
LIST2_DS = 0x52E       # Disk 2, length at DS:0x560
LEN1_DS = 0x55E
LEN2_DS = 0x560
EXPECTED_SUM = 0x0440E075
VERIFY_SHA256 = "b410e7135dc48523452dfd14f2288a1374f9d26f6774337a554190811e1a856d"
VERIFY_SIZE = 16281
NUM_NAMES = 79

DEFAULT_CANDIDATES = (
    Path("original/other/$VERIFY.EXE"),
    Path("/home/velteyn/projects/Reversing/BATTLETECH_CHI/$VERIFY.EXE"),
    Path("BATTLETECH_CHI/$VERIFY.EXE"),
)


def _cstr(data: bytes, start: int) -> str:
    end = data.find(b"\x00", start)
    if end < 0:
        raise ValueError(f"unterminated string at file offset {start:#x}")
    return data[start:end].decode("latin1")


def parse_verify_exe(path: Path) -> dict:
    """Extract filename list, both pass lists, and constants from $VERIFY.EXE."""
    data = path.read_bytes()
    if len(data) < DS_BASE + 0x600:
        raise ValueError("file too short for $VERIFY.EXE layout")
    names = []
    for i in range(NUM_NAMES):
        off, seg = struct.unpack_from("<HH", data, DS_BASE + NAME_PTRS_DS + i * 4)
        if seg != 0x2B2:
            raise ValueError(f"unexpected string segment {seg:#x} at name {i}")
        names.append(_cstr(data, LOAD_BASE + seg * 16 + off))
    len1, len2 = struct.unpack_from("<HH", data, DS_BASE + LEN1_DS)
    list1 = list(data[DS_BASE + LIST1_DS : DS_BASE + LIST1_DS + len1])
    list2 = list(data[DS_BASE + LIST2_DS : DS_BASE + LIST2_DS + len2])
    if any(i >= len(names) for i in list1 + list2):
        raise ValueError("name index out of range")
    # Main compares the 32-bit sum against 0x0440e075 (file 0x5ae..0x5bd):
    #   cmp word [bp-0xa], 0xe075 ; jne fail
    #   cmp word [bp-8],   0x0440 ; je done
    cmp_bytes = bytes.fromhex("817ef675e07507817ef84004")
    if cmp_bytes not in data:
        raise ValueError("expected constant compare instruction not found")
    return {"names": names, "list1": list1, "list2": list2,
            "expected": EXPECTED_SUM, "num_names": len(names)}


def default_manifest() -> dict:
    """Embedded transcription (used when no local $VERIFY.EXE is supplied)."""
    names = [
        "BTECH.EXE", "O0.ANM", "O1.ANM", "O2.ANM", "O3.ANM", "O4.ANM", "O5.ANM",
        "O6.ANM", "O7.ANM", "O8.ANM", "O9.ANM", "O10.ANM", "O11.ANM", "O12.ANM",
        "O13.ANM", "O14.ANM", "O15.ANM", "MAP1.MTP", "MAP2.MTP", "MAP3.MTP",
        "MAP4.MTP", "MAP5.MTP", "MAP6.MTP", "MAP7.MTP", "MAP8.MTP", "MAP9.MTP",
        "MAP10.MTP", "MAP11.MTP", "MAP12.MTP", "MAP13.MTP", "MAP14.MTP",
        "MAP15.MTP", "BTSTATS.CMP", "BTBORDER.CMP", "MECHSHAP.CMP", "TINYLAND.CMP",
        "ENDMECH.CMP", "BTTITLE.CMP", "INFOCOM.CMP", "INFOCOM.CMP", "GARAGE.BLD",
        "COMSTAR.BLD", "ARMOR.BLD", "WEAPON.BLD", "BARRACKS.BLD", "REPAIR.BLD",
        "LOUNGE.BLD", "HOSPITAL.BLD", "PARTY.BLD", "CLOTHES.BLD", "ARENA.BLD",
        "JAIL.BLD", "MAYOR.BLD", "WEAPON2.BLD", "THEATER.BLD", "TRAINING.BLD",
        "CITADEL.BLD", "FROB.BLD", "VIEWDISK.BLD", "BARRACK2.BLD", "ENTRANCE.BLD",
        "HUT.BLD", "ENDMECH.BLD", "INSTRUCT.BLD", "FINDIT.BLD", "WINSCENE.BLD",
        "WWOODBT.SIF", "DEMOFILE", "BTTLTECH.ICN", "ANIMATE.ICN", "DESTRUCT.ICN",
        "STARLEAG.ICN", "MAP.ICN", "O16.ANM", "O17.ANM", "O18.ANM", "O19.ANM",
        "O20.ANM", "O21.ANM",
    ]
    list1 = [
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 18, 19, 20, 21, 22, 23, 24, 25, 26,
        28, 29, 32, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54,
        73, 74, 75, 76, 77, 78,
    ]
    list2 = [
        1, 11, 12, 13, 14, 15, 16, 17, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
        36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 55, 56, 57, 58, 59, 60, 61,
        62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72,
    ]
    return {"names": names, "list1": list1, "list2": list2,
            "expected": EXPECTED_SUM, "num_names": len(names)}


def check_dir(directory: Path, manifest: dict, show_list: bool = False) -> dict:
    entries = []
    total = 0
    missing = []
    per_file = {}
    names = manifest["names"]
    for pass_no, ids in ((1, manifest["list1"]), (2, manifest["list2"])):
        for pos, idx in enumerate(ids):
            name = names[idx]
            path = directory / name
            if not path.is_file():
                missing.append({"file": name, "disk": pass_no, "index": idx})
                sum_bytes = None
            else:
                if name not in per_file:
                    b = path.read_bytes()
                    per_file[name] = (len(b), sum(b) & 0xFFFFFFFF,
                                      hashlib.sha256(b).hexdigest())
                size, sum_bytes, sha = per_file[name]
                total = (total + sum_bytes) & 0xFFFFFFFF
            pct = ((pos + 1) * 100) // len(ids)
            entries.append({"disk": pass_no, "step": pos + 1, "total_steps": len(ids),
                            "file": name, "sum": sum_bytes, "percent": pct})
            if show_list:
                print(f"disk{pass_no} {pos + 1:2d}/{len(ids)} {pct:3d}% {name}"
                      + ("" if sum_bytes is not None else "  MISSING"))
    expected = manifest["expected"]
    delta = (total - expected) & 0xFFFFFFFF
    # Interpret delta as signed for display.
    signed_delta = delta - 0x100000000 if delta >= 0x80000000 else delta
    return {"directory": str(directory), "entries": entries,
            "distinct_files": len(per_file), "missing": missing,
            "sum": total, "expected": expected, "delta": delta,
            "signed_delta": signed_delta, "good": not missing and delta == 0}


def resolve_verify_exe(arg: str | None) -> Path | None:
    if arg:
        return Path(arg)
    for cand in DEFAULT_CANDIDATES:
        if cand.is_file():
            return cand
    return None


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("directory", nargs="?", default=".",
                    help="directory holding the shipped game assets (default: .)")
    ap.add_argument("--verify-exe", help="path to $VERIFY.EXE (default: auto-detect; "
                    "otherwise uses the embedded manifest)")
    ap.add_argument("--json", action="store_true", help="emit machine-readable JSON")
    ap.add_argument("--list", action="store_true", help="print each listed file")
    args = ap.parse_args(argv)
    directory = Path(args.directory)
    if not directory.is_dir():
        print(f"error: not a directory: {directory}", file=sys.stderr)
        return 2
    vpath = resolve_verify_exe(args.verify_exe)
    if vpath and vpath.is_file():
        try:
            manifest = parse_verify_exe(vpath)
            data = vpath.read_bytes()
            sha = hashlib.sha256(data).hexdigest()
            if manifest["expected"] != EXPECTED_SUM:
                raise ValueError("unexpected compare constant")
            source = f"{vpath} (sha256 {sha})"
        except Exception as exc:  # fall back with a warning
            print(f"warning: could not parse {vpath}: {exc}; using embedded manifest",
                  file=sys.stderr)
            manifest = default_manifest()
            source = "embedded manifest"
    else:
        if args.verify_exe:
            print(f"error: $VERIFY.EXE not found: {args.verify_exe}", file=sys.stderr)
            return 2
        manifest = default_manifest()
        source = "embedded manifest"
    result = check_dir(directory, manifest, show_list=args.list)
    result["manifest_source"] = source
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        print(f"manifest: {source}")
        print(f"entries: {len(result['entries'])} ({len(manifest['list1'])} disk1 + "
              f"{len(manifest['list2'])} disk2; {result['distinct_files']} distinct files)")
        if result["missing"]:
            print(f"MISSING ({len(result['missing'])}): "
                  + ", ".join(m["file"] for m in result["missing"][:10])
                  + (" ..." if len(result["missing"]) > 10 else ""))
        print(f"byte-sum: {result['sum']:#010x} expected {result['expected']:#010x} "
              f"delta {result['signed_delta']:+d}")
        print("GOOD" if result["good"] else "NO GOOD")
    return 0 if result["good"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
