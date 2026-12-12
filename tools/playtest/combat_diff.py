#!/usr/bin/env python3
"""Combat differential driver — Ring 5a (C-vs-original via corpus/shots-v1.json).

Loads tools/playtest/corpus/shots-v1.json, runs every record through the
C binary (btech-c --shot '<flat-args>', flat k=v in/out, no JSON parser in
C), and compares vs the recorded fields — same rule as replay_corpus
check_shot: verify whatever is present, never fail on absent fields.

Divergence classes (same as t3 comparator v1):
  D1  draw-count / rng_after mismatch (order bug / unreachable live stream)
  D2  value mismatch (algo bug: draws, observed, quotient, hitloc range)
  D3  outcome mismatch with draws aligned (rules bug: tn_roll vs hit,
      hits*dmg vs total on live records)
Rule-level records pin exact draws + state_after; the 4 live-battle shot
records carry only rng_before/rng_after (+ sparse hit/weapon fields), so for
those the driver verifies rng-stream reachability (op=rng until=, bounded)
plus whatever check_shot fields are present.

Usage:
    python3 tools/playtest/combat_diff.py [corpus.json]
Exit 1 on any divergence, 0 with the full agree line. Stdlib only.
"""

import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
CORPUS = os.path.join(ROOT, "tools", "playtest", "corpus", "shots-v1.json")
BIN = os.environ.get("BTECH_C", os.path.join(ROOT, "btech-c", "build",
                                             "btech-c"))
STREAM_HEAD = [0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8]
LIVE_REACH_CAP = 65536  # C-side cap for until= (live rounds are far below)


def run_shot(args):
    """One --shot call; returns dict of k=v stdout lines."""
    p = subprocess.run([BIN, "--shot", args], capture_output=True, text=True,
                       timeout=60)
    if p.returncode != 0:
        raise RuntimeError("--shot failed (%d): %s %s" %
                           (p.returncode, args, p.stderr.strip()))
    out = {}
    for line in p.stdout.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = v.strip()
    return out


def ints(csv):
    return [int(x) for x in csv.split(",") if x != ""]


def fmt_seed(seed):
    return ",".join(str(x) for x in seed)


def check_rng_like(r, op):
    """rng/die/d6 records: draws are D2, state_after is D1."""
    probs = []
    got = run_shot("op=%s seed=%s n=%d" % (op, fmt_seed(r["seed"]), r["n"]))
    want_draws = r["draws"]
    got_draws = ints(got.get("draws", ""))
    for i, (g, w) in enumerate(zip(got_draws, want_draws)):
        if g != w:
            probs.append(("D2", "draw %d: got %d want %d" % (i, g, w)))
            break
    else:
        if len(got_draws) != len(want_draws):
            probs.append(("D2", "draw count %d != %d" %
                          (len(got_draws), len(want_draws))))
    for i, v in enumerate(got_draws):
        lo, hi = (1, 6) if op == "die" else (2, 12) if op == "d6" else (0, 255)
        if not lo <= v <= hi:
            probs.append(("D2", "draw %d out of range %d" % (i, v)))
            break
    if ints(got.get("state_after", "")) != list(r["state_after"]):
        probs.append(("D1", "state_after %s != recorded %s" %
                      (got.get("state_after"), list(r["state_after"]))))
    return probs


def check_hitloc(r):
    probs = []
    got = run_shot("op=hitloc seed=%s link=%d base=%d fallback=%d" %
                   (fmt_seed(r["seed"]), r["link"], r["base"],
                    r["fallback"]))
    if int(got.get("observed", -1)) != r["observed"]:
        probs.append(("D2", "hitloc %s != recorded %s" %
                      (got.get("observed"), r["observed"])))
    if ints(got.get("state_after", "")) != list(r["state_after"]):
        probs.append(("D1", "state_after %s != recorded %s" %
                      (got.get("state_after"), list(r["state_after"]))))
    return probs


def check_kick(r):
    probs = []
    got = run_shot("op=kick seed=%s linkbyte=%d" %
                   (fmt_seed(r["seed"]), r["linkbyte"]))
    if int(got.get("observed", -1)) != r["observed"]:
        probs.append(("D2", "override %s != recorded %s" %
                      (got.get("observed"), r["observed"])))
    if int(got.get("quotient", -1)) != r["quotient"]:
        probs.append(("D2", "quotient %s != recorded %s" %
                      (got.get("quotient"), r["quotient"])))
    if int(got.get("q3103", -1)) != (r["q3103"] & 0xFF):
        probs.append(("D2", "[0x3103] %s != quotient %s" %
                      (got.get("q3103"), r["q3103"] & 0xFF)))
    if ints(got.get("state_after", "")) != list(r["state_after"]):
        probs.append(("D1", "state_after %s != recorded %s" %
                      (got.get("state_after"), list(r["state_after"]))))
    return probs


def check_kick_gate(r):
    probs = []
    got = run_shot("op=kick seed=%s gate=1" % fmt_seed(r["seed"]))
    if int(got.get("observed", -1)) != r["observed"]:
        probs.append(("D2", "gate leaked observed %s != %s" %
                      (got.get("observed"), r["observed"])))
    if int(got.get("mem_q3103", -1)) != r["mem_q3103"]:
        probs.append(("D2", "gate leaked mem %s != %s" %
                      (got.get("mem_q3103"), r["mem_q3103"])))
    if ints(got.get("state_after", "")) != list(r["state_after"]):
        probs.append(("D1", "gate drew: state_after %s != seed %s" %
                      (got.get("state_after"), list(r["state_after"]))))
    return probs


def check_cluster(r):
    probs = []
    got = run_shot("op=cluster seed=%s dmg=%d flag=%d" %
                   (fmt_seed(r["seed"]), r["dmg"], r["flag"]))
    if int(got.get("observed", -1)) != r["observed"]:
        probs.append(("D2", "total %s != recorded %s" %
                      (got.get("observed"), r["observed"])))
    if ints(got.get("state_after", "")) != list(r["state_after"]):
        probs.append(("D1", "state_after %s != recorded %s" %
                      (got.get("state_after"), list(r["state_after"]))))
    return probs


def check_shot(r):
    """Live-battle records: verify whatever is present, never fail on
    absent fields. rng_before->rng_after reachability is the D1 check
    (draw order open — the driver reports the draw count, it does not
    assume one)."""
    probs = []
    if r.get("tn_roll") is not None and r.get("tn") is not None \
            and r.get("hit") is not None:
        if (sum(r["tn_roll"]) < r["tn"]) != (not r["hit"]):
            probs.append(("D3", "tn_roll %s vs tn %s inconsistent with "
                                 "hit=%s" % (r["tn_roll"], r["tn"],
                                             r["hit"])))
    if r.get("hitloc") is not None and \
            not 0x11 <= r["hitloc"] <= 0x1B:
        probs.append(("D2", "hitloc %#x out of story range" % r["hitloc"]))
    if r.get("flag", 2) >= 2 and r.get("hits") is not None \
            and r.get("total") is not None and r.get("dmg") is not None:
        if r["hits"] * r["dmg"] != r["total"]:
            probs.append(("D3", "total %s != hits*dmg %s" %
                          (r["total"], r["hits"] * r["dmg"])))
    if r.get("rng_before") is not None and r.get("rng_after") is not None:
        got = run_shot("op=rng seed=%s until=%s" %
                       (fmt_seed(r["rng_before"]), fmt_seed(r["rng_after"])))
        if int(got.get("found", 0)) != 1:
            probs.append(("D1", "rng_after %s unreachable from %s "
                                 "(cap %d)" % (r["rng_after"],
                                               r["rng_before"],
                                               LIVE_REACH_CAP)))
    return probs


CHECKERS = {"rng": lambda r: check_rng_like(r, "rng"),
            "die": lambda r: check_rng_like(r, "die"),
            "d6": lambda r: check_rng_like(r, "d6"),
            "hitloc": check_hitloc,
            "kick": check_kick,
            "kick-gate": check_kick_gate,
            "cluster": check_cluster,
            "shot": check_shot}


def main(argv):
    path = argv[1] if len(argv) > 1 and not argv[1].startswith("-") else CORPUS
    if not os.path.isfile(BIN):
        print("FATAL: C binary not found: %s (build btech-c first)" % BIN)
        return 2
    # Stream-head self-test pin (same as replay_corpus.py): the C mirror
    # must open with 04 8d 58 90 b0 28 f5 b8 from the image default.
    try:
        head = run_shot("op=rng seed=4,3,2 n=8")
    except RuntimeError as exc:
        print("FATAL: %s" % exc)
        return 2
    if ints(head.get("draws", "")) != STREAM_HEAD:
        print("FATAL mirror drift: %s" % head.get("draws"))
        return 2
    with open(path) as f:
        doc = json.load(f)
    recs = doc["records"]
    bad, shown = 0, {"D1": 0, "D2": 0, "D3": 0}
    fails = []
    for r in recs:
        fn = CHECKERS.get(r["kind"])
        if fn is None:
            bad += 1
            fails.append((r.get("id", "?"),
                          [("D2", "unknown kind %s" % r["kind"])]))
            continue
        try:
            probs = fn(r)
        except RuntimeError as exc:
            probs = [("D2", "harness fault: %s" % exc)]
        if probs:
            bad += 1
            for cls, _ in probs:
                shown[cls] += 1
            if len(fails) < 15:
                fails.append((r.get("id", r["kind"]), probs))
    for rid, probs in fails:
        for cls, msg in probs:
            print("FAIL [%s] %s: %s" % (cls, rid, msg))
    total = len(recs)
    print("agree %d/%d (D1 %d, D2 %d, D3 %d)%s" %
          (total - bad, total, shown["D1"], shown["D2"], shown["D3"],
           "" if not bad else "  FAILURES=%d" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
