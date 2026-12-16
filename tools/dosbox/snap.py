#!/usr/bin/env python3
"""Live-memory snapshots for radiff2 diffing (UNBTECH dosbox rig).

Workflow: snap.py take <label>  ->  snaps/<label>/{mem.bin,regs.json,manifest.json}
          snap.py diff <a> <b>    ->  radiff2 -j summary (+ optional region names)

Dumps conventional RAM (0..640K) + registers via the agent socket, so any two
moments (pre/post battle, pre/post trip, idle-idle) become diffable files.
Named regions (story slots etc.) are DS-relative, resolved live from regs —
add entries to REGIONS only once verified on this rig.

RULE: never run while the opencode dosbox-unbtech server is mid-call; the
bridge holds :8387 TCP persistently, but the agent socket is only used per
call on both ends, so sequential use is safe. Never interleave.
"""
from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from agent import Agent  # noqa: E402

SNAPDIR = "/mnt/data/opencode/dosbox-unbtech/snaps"
SOCK = "/mnt/data/opencode/dosbox-unbtech/dosbox-agent.sock"

# (name, seg_source, offset, length) — seg_source: 'ds' = live DS, or int seg.
REGIONS = [
    # story slots: 8 x 125B at DS:0xC724 (layout per 11-07 session; seg live)
    ("story_slots", "ds", 0xC724, 8 * 125),
]


def take(label: str):
    os.makedirs(os.path.join(SNAPDIR, label), exist_ok=True)
    a = Agent(SOCK)
    ses = a.call("session.attach", {})["session_id"]
    try:
        a.pause(ses)
    except RuntimeError:
        pass
    regs = a.regs(ses)
    mem = b"".join(a.read_linear(ses, base, 0x10000) for base in range(0, 0xA0000, 0x10000))
    a.cont(ses)
    d = os.path.join(SNAPDIR, label)
    with open(os.path.join(d, "mem.bin"), "wb") as f:
        f.write(mem)
    with open(os.path.join(d, "regs.json"), "w") as f:
        json.dump(regs, f, indent=1)
    ds = int(regs["segments"]["ds"], 16)
    named = {}
    for name, seg, off, ln in REGIONS:
        base = (ds if seg == "ds" else seg) * 16 + off
        named[name] = {"linear": hex(base), "bytes": mem[base:base + ln].hex()}
    man = {"label": label, "t": time.time(), "ds": hex(ds),
           "cs_ip": [regs["segments"]["cs"], regs["instruction_pointer"]],
           "note": "conventional RAM 0..640K; use radiff2 on mem.bin"}
    with open(os.path.join(d, "manifest.json"), "w") as f:
        json.dump(man, f, indent=1)
    with open(os.path.join(d, "regions.json"), "w") as f:
        json.dump(named, f, indent=1)
    print(f"snapshot {label}: {len(mem)} bytes, ds={hex(ds)}, {regs['segments']['cs']}:{regs['instruction_pointer']}")
    return d


def diff(a: str, b: str):
    fa = os.path.join(SNAPDIR, a, "mem.bin")
    fb = os.path.join(SNAPDIR, b, "mem.bin")
    r = subprocess.run(["radiff2", "-j", fa, fb], capture_output=True, text=True)
    try:
        j = json.loads(r.stdout or "{}")
    except json.JSONDecodeError:
        print("radiff2 raw:", (r.stdout or "")[:500], (r.stderr or "")[:200])
        return
    # radiff2 -j shape varies; print compactly
    print(json.dumps(j, indent=1)[:3000])


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("usage: snap.py take <label> | diff <a> <b>")
        sys.exit(1)
    if sys.argv[1] == "take":
        take(sys.argv[2])
    elif sys.argv[1] == "diff":
        diff(sys.argv[2], sys.argv[3])
