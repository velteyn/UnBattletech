#!/usr/bin/env python3
"""Verify the frozen UNBTECH.exe fixture manifest.

Golden rule (binding): the executable bytes and witnessed runtime artifacts are
truth; documents/wiki/memory are caches. This script verifies the binary identity,
every byte-anchored function slice and data-table fixture, and the tracked replay
corpus hash/count. Optional live artifacts are verified when present.

Usage:
    python3 tools/verify_fixture.py [--exe PATH] [--manifest PATH]

Exit 0 only when the binary hash/size and all required byte fixtures match.
"""

import argparse
import hashlib
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_MANIFEST = os.path.join(ROOT, "fixtures", "unbtech_exe.json")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def find_exe(manifest, explicit):
    candidates = []
    if explicit:
        candidates.append(explicit)
    env_exe = os.environ.get("UNBTECH_EXE")
    if env_exe:
        candidates.append(env_exe)
    binary = manifest.get("binary", {})
    canonical = binary.get("canonical_path")
    if canonical:
        candidates.append(canonical if os.path.isabs(canonical)
                            else os.path.join(ROOT, canonical))
    for p in binary.get("fallback_paths", []):
        candidates.append(p)
    for p in candidates:
        if p and os.path.isfile(p):
            return p
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--exe", help="path to unpacked UNBTECH.exe")
    ap.add_argument("--manifest", default=DEFAULT_MANIFEST,
                    help="fixture manifest JSON")
    args = ap.parse_args()

    try:
        with open(args.manifest, "r", encoding="utf-8") as f:
            man = json.load(f)
    except Exception as e:
        print("FIXTURE FAIL: cannot read manifest %s: %s" % (args.manifest, e),
              file=sys.stderr)
        return 1

    errors = []
    exe = find_exe(man, args.exe)
    if not exe:
        print("FIXTURE FAIL: UNBTECH.exe not found (pass --exe PATH or set "
              "UNBTECH_EXE)", file=sys.stderr)
        return 1
    with open(exe, "rb") as f:
        data = f.read()

    want_size = man["binary"]["size"]
    want_sha = man["binary"]["sha256"]
    if len(data) != want_size:
        errors.append("binary size %d != manifest %d (%s)" %
                      (len(data), want_size, exe))
    if sha256(data) != want_sha:
        errors.append("binary sha256 %s != manifest %s (%s)" %
                      (sha256(data), want_sha, exe))
    else:
        print("OK binary %s size=%d sha256=%s" %
              (os.path.relpath(exe, ROOT) if exe.startswith(ROOT) else exe,
               len(data), want_sha))

    base = int(man.get("ds_file_base", "0x0"), 0)

    for a in man.get("address_anchors", []):
        off = int(a["file_offset"], 0)
        n = int(a["length"])
        got = data[off:off + n]
        if len(got) != n:
            errors.append("%s: slice past EOF at %#x+%d" % (a["id"], off, n))
            continue
        if a.get("bytes_hex") and got.hex() != a["bytes_hex"]:
            errors.append("%s: bytes at %#x differ from fixture" %
                          (a["id"], off))
        if sha256(got) != a.get("sha256"):
            errors.append("%s: slice sha256 differs from fixture" % a["id"])
        print("OK anchor %-22s file=%#x len=%d sha=%s" %
              (a["id"], off, n, sha256(got)[:16]))

    for t in man.get("data_fixtures", []):
        off = int(t["file_offset"], 0)
        ds_off = int(t["ds_offset"], 0)
        n = int(t["length"])
        if base and off != base + ds_off:
            errors.append("%s: file_offset %#x != ds_file_base%#x+%#x" %
                          (t["id"], off, base, ds_off))
        got = data[off:off + n]
        if len(got) != n:
            errors.append("%s: slice past EOF at %#x+%d" %
                          (t["id"], off, n))
            continue
        if got.hex() != t["bytes_hex"]:
            errors.append("%s: bytes at %#x differ from fixture" %
                          (t["id"], off))
        if sha256(got) != t["sha256"]:
            errors.append("%s: slice sha256 differs from fixture" % t["id"])
        print("OK table  %-22s ds=%#06x file=%#x len=%d sha=%s" %
              (t["id"], ds_off, off, n, sha256(got)[:16]))

    for r in man.get("golden_runtime_fixtures", []):
        p = r.get("local_path", "")
        path = p if os.path.isabs(p) else os.path.join(ROOT, p)
        required = bool(r.get("required", False))
        if not os.path.isfile(path):
            if required:
                errors.append("%s: required runtime fixture missing: %s" %
                              (r["id"], p))
            else:
                print("SKIP optional runtime fixture %-24s (not local: %s)" %
                      (r["id"], p))
            continue
        with open(path, "rb") as f:
            rb = f.read()
        if r.get("size") is not None and len(rb) != r["size"]:
            errors.append("%s: size %d != fixture %d" %
                          (r["id"], len(rb), r["size"]))
        if sha256(rb) != r.get("sha256"):
            errors.append("%s: sha256 differs from fixture" % r["id"])
        pin_id = r.get("pins_runtime_fixture")
        if pin_id:
            targets = {x.get("id"): x
                       for x in man.get("golden_runtime_fixtures", [])}
            tgt = targets.get(pin_id)
            if tgt is None:
                errors.append("%s: pins unknown runtime fixture %s" %
                              (r["id"], pin_id))
            else:
                try:
                    pin = json.loads(rb).get("source_corpus", {}).get("sha256")
                except Exception as e:
                    pin = None
                    errors.append("%s: cannot read source pin: %s" %
                                  (r["id"], e))
                if pin is not None and pin != tgt.get("sha256"):
                    errors.append("%s: source pin %s != %s sha256 %s" %
                                  (r["id"], pin, pin_id, tgt.get("sha256")))
                elif pin is not None:
                    print("OK pin     %-23s -> %s sha=%s" %
                          (r["id"], pin_id, pin[:16]))
        exp_n = r.get("expected_records")
        if exp_n is not None:
            try:
                j = json.loads(rb)
                got_n = len(j["records"])
                if got_n != exp_n:
                    errors.append("%s: records %d != expected %d" %
                                  (r["id"], got_n, exp_n))
            except Exception as e:
                errors.append("%s: cannot read records: %s" % (r["id"], e))
        print("OK runtime %-23s size=%d sha=%s" %
              (r["id"], len(rb), sha256(rb)[:16]))

    if errors:
        print("FIXTURE FAIL: %d problem(s)" % len(errors), file=sys.stderr)
        for e in errors:
            print("  - " + e, file=sys.stderr)
        return 1
    print("FIXTURE OK: binary + all mandatory byte fixtures verified (%s)" %
          man.get("fixture_id", "no-id"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
