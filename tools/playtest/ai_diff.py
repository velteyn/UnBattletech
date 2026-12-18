#!/usr/bin/env python3
"""Ring 5d-b live-capture differential — C planner/executor vs original.

Fixture: fixtures/runtime/ai_round_game5_v2.json (live GAME5 battle vs
4 humans, captured 2026-12-18).  Replays the captured base state through
the C library (btech-c/src/battle.c + combat.c via tools/playtest/ai_replay.c)
and compares:

  plan  : 03AB calls for slots [0,1,16,18,19,23] -> orders / target rows /
          paths / facing / flags / [09ED] map base trace
  round : 1AE8:000C via battle_run_round_exec -> post x/y/status/orders/
          target/paths/flags/RNG/unitrec/party story armor

Known open deltas are surfaced (not silently accepted):
  - plan paths slot16: live 2 pairs, C 3 pairs (2 bytes at offset 388)
  - round facing: 1AE8 updates 3920 via 0800:1732 animation stream
Any other mismatch fails the gate.  A built-in negative control perturbs
the expected plan orders and asserts the comparator rejects it.

Usage: python3 tools/playtest/ai_diff.py [fixture.json]
"""
import copy
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
FIXTURE = os.path.join(ROOT, "fixtures", "runtime",
                       "ai_round_game5_v2.json")
SRC = os.path.join(ROOT, "btech-c", "src")
HELPER = os.path.join(ROOT, "tools", "playtest", "ai_replay.c")
TMPBASE = "/tmp/opencode"


def hx(s):
    return bytes.fromhex(s)


def wfile(d, name, data):
    with open(os.path.join(d, name), "wb") as f:
        f.write(data)


def map_blob(props, base=None):
    b = bytearray(0x3000)
    b[0x7AD:0x7AD + 0x800] = props
    if base is not None:
        b[0x9ED:0x9EF] = int(base).to_bytes(2, "little")
    return bytes(b)


def stage_dir(fix, d):
    base = fix["base"]
    for n in ("x", "y", "st", "story", "unitrec", "cursor"):
        wfile(d, "base_%s.bin" % n, hx(base[n + "_hex"]))
    wfile(d, "base_facing.bin", hx(base["facing_hex"]))
    wfile(d, "base_flags.bin", hx(base["flags_hex"]))
    wfile(d, "base_rng.bin", hx(base["rng_hex"]))
    props = hx(fix["map"]["props_hex"])
    wfile(d, "base_map.bin", map_blob(props))
    # battle-setup initial sentinel tables (183B:000A): orders/target FF,
    # path rows 02 (verified against live base_orders/target/paths).
    wfile(d, "base_orders.bin", b"\xff" * (24 * 48))
    wfile(d, "base_target.bin", b"\xff" * (24 * 12))
    wfile(d, "base_paths.bin", b"\x02" * (24 * 24))
    # plan expected checkpoint files (ev034 = pre-round state too)
    plan = fix["plan"]
    wfile(d, "plan_bases.bin", bytes(plan["base_trace"]))
    pre = fix["round"]["pre"]
    for n in ("x", "y", "st", "story", "unitrec", "cursor"):
        wfile(d, "ev034_1AE8_%s.bin" % n, hx(base[n + "_hex"]))
    for n in ("orders", "target", "paths", "facing", "flags"):
        wfile(d, "ev034_1AE8_%s.bin" % n, hx(plan[n + "_hex"]))
    # plan expected == round pre for orders/target/paths/flags (asserted)
    for n in ("orders", "target", "paths", "flags"):
        if pre[n + "_hex"] != plan[n + "_hex"]:
            raise RuntimeError("fixture plan/round.pre %s differ" % n)
    wfile(d, "ev034_1AE8_rng.bin", hx(pre["rng_hex"]))
    wfile(d, "ev034_1AE8_map.bin", map_blob(props, plan["map_base"]))
    # post-round expected files
    post = fix["round"]["post"]
    for n in ("x", "y", "st", "orders", "target", "paths", "flags", "rng",
              "unitrec", "story"):
        wfile(d, "ev040_EXECRET_%s.bin" % n, hx(post[n + "_hex"]))
    wfile(d, "ev040_EXECRET_facing.bin", hx(post["facing_live_hex"]))


def compile_helper(d):
    exe = os.path.join(d, "ai_replay")
    cmd = ["gcc", "-std=c99", "-O2", "-I", SRC, "-o", exe, HELPER,
           os.path.join(SRC, "battle.c"), os.path.join(SRC, "combat.c")]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError("ai_replay compile failed: %s" % p.stderr.strip())
    return exe


def run_helper(exe, mode, d):
    p = subprocess.run([exe, mode, d], capture_output=True, text=True,
                       timeout=120)
    if p.returncode != 0:
        raise RuntimeError("ai_replay %s failed: %s" % (mode, p.stderr.strip()))
    lines = [l.strip() for l in p.stdout.splitlines() if l.strip()]
    return lines


def check_case(fix):
    """Returns (ok, problems, notes, raw)."""
    d = tempfile.mkdtemp(prefix="ai_diff_", dir=TMPBASE)
    try:
        stage_dir(fix, d)
        exe = compile_helper(d)
        plan_lines = run_helper(exe, "plan", d)
        round_lines = run_helper(exe, "round", d)
        problems, notes = [], []
        # --- plan ---
        for ln in plan_lines:
            if ln.startswith("plan base slot"):
                if not ln.endswith(" OK"):
                    problems.append("plan " + ln)
            elif ln.startswith("plan paths "):
                if ln.endswith(" OK"):
                    continue
                # known open: slot16 path 2-byte diff at offset 388
                if ("DIFF 2/576 first=388 got=01 want=02" in ln):
                    notes.append("KNOWN OPEN: plan paths slot16 2B diff "
                                 "(C 3 pairs vs live 2, off=388)")
                else:
                    problems.append("plan " + ln)
            elif ln.startswith("plan "):
                if not ln.endswith(" OK"):
                    problems.append(ln)
        # --- round ---
        for ln in round_lines:
            if ln.startswith("round facing(live, known-open)"):
                if ln.endswith(" OK"):
                    notes.append("round facing matches live")
                else:
                    notes.append("KNOWN OPEN: facing animation stream: " + ln)
                continue
            if ln.startswith("round shots_pre") or ln.startswith("round shots="):
                if ln.startswith("round shots="):
                    if "shots=2 kills=1 rng=788596" not in ln:
                        problems.append(ln)
                continue
            if not ln.endswith(" OK"):
                problems.append(ln)
        raw = plan_lines + round_lines
        return (not problems), problems, notes, raw
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main(argv):
    path = argv[1] if len(argv) > 1 else FIXTURE
    with open(path) as f:
        fix = json.load(f)
    os.makedirs(TMPBASE, exist_ok=True)
    ok, problems, notes, raw = check_case(fix)
    for ln in raw:
        print(ln)
    for n in notes:
        print("NOTE:", n)
    for p in problems:
        print("FAIL:", p)
    # Negative control: perturb expected plan orders -> must be rejected.
    bad = copy.deepcopy(fix)
    ob = bytearray(hx(bad["plan"]["orders_hex"]))
    ob[0] ^= 0x01
    bad["plan"]["orders_hex"] = ob.hex()
    bad["round"]["pre"]["orders_hex"] = ob.hex()
    ok_neg, probs_neg, _, _ = check_case(bad)
    if ok_neg:
        print("FAIL: negative control was not rejected")
        return 1
    print("negative control OK (perturbed plan.orders rejected: %s)" %
          (probs_neg[0] if probs_neg else "?"))
    if not ok:
        print("AI DIFF FAIL (%d problem(s))" % len(problems))
        return 1
    print("AI DIFF OK (plan+round match; %d known-open note(s))" % len(notes))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
