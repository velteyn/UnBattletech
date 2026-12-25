#!/usr/bin/env python3
"""Pack whole files into one readable corpus for the bulk-evidence reader.

Small use (single file or set):

    pack_corpus.py OUT.txt --files reko/UNBTECH.exe.h --files docs/foo.md

Large use (a tree, split into context-sized parts):

    pack_corpus.py OUT.txt --glob 'reko/segments/*.c' --root . --max-bytes 2000000

8,000,000 bytes per part is the default budget for the paid OpenCode Go
bulk-evidence model `subq-savant-1.5` (4M context, ~2M tokens). For a 1M-token
Go fallback (`deepseek-v4.1-flash`, `muse-ember-1.1`, `hy4-flash`), use
`--max-bytes 2000000` (~500K tokens). Single files larger than the cap keep
their own part and trigger a warning so the caller can split them.

Every file becomes one section headed
`===== FILE <relative path> (<n> chars) =====`, sorted by path. With
`--max-bytes N` the output is split on section boundaries into
`OUT.partNN.txt` plus `OUT.manifest.txt`; a single oversized section keeps
its own part. Read-only; packs are regenerable scratch (put them under
/tmp/opencode/corpus/ or /mnt/data/opencode/corpus/, not in the repo).
"""
from __future__ import annotations

import argparse
import glob as globmod
import os
import sys


def section(header: str, text: str) -> str:
    return f"===== {header} =====\n{text}\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--files", action="append", default=[], metavar="PATH",
                    help="append one file (relative to --root or absolute)")
    ap.add_argument("--glob", action="append", default=[], metavar="PATTERN",
                    help="append files matching PATTERN (relative to --root, sorted)")
    ap.add_argument("--root", default=".")
    ap.add_argument("--max-bytes", type=int, default=0,
                    help="split into parts of at most this many bytes (0 = single file)")
    args = ap.parse_args()

    paths: list[str] = []
    for p in args.files:
        paths.append(p if os.path.isabs(p) else os.path.join(args.root, p))
    for pattern in args.glob:
        full = pattern if os.path.isabs(pattern) else os.path.join(args.root, pattern)
        paths.extend(sorted(globmod.glob(full, recursive=True)))

    sections: list[tuple[str, str]] = []
    missing: list[str] = []
    seen: set[str] = set()
    for path in paths:
        if not os.path.isfile(path) or path in seen:
            if not os.path.isfile(path):
                missing.append(path)
            continue
        seen.add(path)
        try:
            with open(path, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
        except OSError:
            missing.append(path)
            continue
        rel = os.path.relpath(path, args.root)
        sections.append((f"FILE {rel} ({len(text)} chars)", text))

    out_dir = os.path.dirname(os.path.abspath(args.out))
    os.makedirs(out_dir, exist_ok=True)

    if args.max_bytes <= 0:
        with open(args.out, "w", encoding="utf-8") as fh:
            for header, text in sections:
                fh.write(section(header, text))
        print(f"wrote {args.out}: {os.path.getsize(args.out)} bytes")
    else:
        stem, ext = os.path.splitext(args.out)
        part_no, buf, buf_headers, buf_bytes, parts = 0, [], [], 0, []

        def flush() -> None:
            nonlocal part_no, buf, buf_headers, buf_bytes
            if not buf:
                return
            part_no += 1
            path = f"{stem}.part{part_no:02d}{ext}"
            with open(path, "w", encoding="utf-8") as fh:
                fh.write("".join(buf))
            if buf_bytes > args.max_bytes:
                print(f"warning: {path} is {buf_bytes} bytes (> --max-bytes "
                      f"{args.max_bytes}); split the oversized source file",
                      file=sys.stderr)
            parts.append((buf_headers, [path], buf_bytes))
            buf, buf_headers, buf_bytes = [], [], 0

        for header, text in sections:
            block = section(header, text)
            size = len(block.encode("utf-8"))
            if buf and buf_bytes + size > args.max_bytes:
                flush()
            buf.append(block)
            buf_headers.append(header)
            buf_bytes += size
        flush()

        manifest = os.path.splitext(args.out)[0] + ".manifest.txt"
        with open(manifest, "w", encoding="utf-8") as fh:
            fh.write("PACK %s\n" % args.out)
            fh.write("sections %d parts %d max_bytes %d\n"
                     % (len(sections), len(parts), args.max_bytes))
            for headers, paths_, size in parts:
                fh.write("\n%s %d bytes\n" % (paths_[0], size))
                for h in headers:
                    fh.write("  %s\n" % h)
        print(f"wrote {manifest}: {len(sections)} sections, "
              f"{len(parts)} parts")

    if missing:
        print("missing:", ", ".join(missing), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
