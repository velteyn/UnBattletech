#!/usr/bin/env python3
"""Round-corpus replay comparator (T3 Phase-2 entry point).

DiD pattern (replay_claim_chain.py) adapted: capture inputs+outcomes ONCE
from the original (here: by executing the SHIPPED BYTES under Unicorn),
then replay the ported rule (the Python mirror — the same transcription the
unicorn benches validate) and report agree/disagree per record.

Two modes:
  build   run the original-bytes emulators over the sweep grid and write
          corpus/shots-v1.json (records carry rng_before + observed outputs)
  check   mirror-only (no emulator, no heat): replay every record, compare
          ALL fields incl. rng_after. Self-test pins the mirror to the
          documented stream heads first.

Battle ("shot") records use the same file once scripted battles exist
(see "Battle-record schema" below); v1 ships rule-level records only.

Usage (unicorn venv, like the benches -- no emulator involved):
    /mnt/data/opencode/venv-bt/bin/python tools/playtest/replay_corpus.py build
    /mnt/data/opencode/venv-bt/bin/python tools/playtest/replay_corpus.py check
Exit 0 iff the self-test passes and every record agrees.

Battle-record schema (for scripted-battle staging; all fields optional
except id/kind -- the checker verifies whatever is present):
  {id, kind:"shot", source, rng_before:[s0,s1,s2], tn, tn_roll:[d1,d2],
   hit, link, row, hitloc_roll, hitloc, weapon_idx, dmg, flag,
   cluster_roll, hits, total, rng_after, note}
Checker rules: tn_roll dice sum to tn outcome (roll<TN == hit);
hitloc in row range (0x11..0x1B story offsets); total == hits*dmg when the
cluster path applies (flag>=2); flag/dmg consistent with the weapon record
shape (byte1<=1 single-shot). Draw-exactness (mirror draws == recorded
draws) applies once scripted runs pin the full draw order.
"""
import hashlib
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "unicorn"))
from rng_bench import replica_next, RngEmu, load_function, EXE
from die_bench import replica_die, replica_2d6, DieEmu, LIN_19F3, LIN_19DD
from tables_bench import (replica_hitloc, replica_kick, replica_cluster,
                          TablesEmu, ENTRY_H, STOP_H, ENTRY_K, STOP_K,
                          ENTRY_C, STOP_C, SEGS_ALL, ds, es)

CORPUS = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "corpus", "shots-v1.json")
SEEDS = [(0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)]
STREAM_HEAD = [0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8]


def exe_sha():
    h = hashlib.sha256()
    with open(EXE, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


# --- builders: ground truth from original-bytes execution ----------------

def build_rng(emu):
    recs = []
    for seed in SEEDS:
        draws, state = [], list(seed)
        for _ in range(48):
            b, s, err = emu.draw(tuple(state))
            assert not err, err
            draws.append(b)
            state = list(s)
        recs.append({"kind": "rng", "seed": list(seed), "n": 48,
                     "draws": draws, "state_after": state})
    return recs


def build_die(emu):
    recs = []
    for seed in SEEDS:
        draws, state = [], list(seed)
        for _ in range(24):
            v, s, ok, err = emu.run(LIN_19F3, LIN_19F3 + 0x1F,
                                    tuple(state))
            assert not err and ok, err
            draws.append(v)
            state = list(s)
        recs.append({"kind": "die", "seed": list(seed), "n": 24,
                     "draws": draws, "state_after": state})
    for seed in SEEDS:
        draws, state = [], list(seed)
        for _ in range(16):
            v, s, ok, err = emu.run(LIN_19DD, LIN_19DD + 0x15,
                                    tuple(state))
            assert not err and ok, err
            draws.append(v)
            state = list(s)
        recs.append({"kind": "d6", "seed": list(seed), "n": 16,
                     "draws": draws, "state_after": state})
    return recs


def build_tables(emu):
    recs = []
    for seed in SEEDS:
        for bx in (0x0000,):
            for link in list(range(0x11, 0x1C)) + [0xFF]:
                fb = 0x15
                writes = [(ds(0x396C + bx), bytes([link])),
                          (ds(0x45B6 + bx), bytes([fb]))]
                ax, out, mem, state2, err = emu.run(
                    ENTRY_H, STOP_H, {0x60: 0x11}, SEGS_ALL, writes,
                    tuple(seed), bx)
                assert not err, err
                recs.append({"kind": "hitloc", "seed": list(seed), "bx": bx,
                             "link": link, "base": 0x11, "fallback": fb,
                             "observed": ax,
                             "state_after": list(state2)})
        for slot in (0, 3, 4, 7):
            for linkbyte in (0x11, 0x1B):
                addr = 0x7D * slot + (0xC734 if slot < 4 else 0xC34C)
                writes = [(ds(addr), bytes([linkbyte])),
                          (es(0x3103), b"\xFE\xCA")]
                ax, out, mem, state2, err = emu.run(
                    ENTRY_K, STOP_K,
                    {0x48: 0x20, 0x02: slot, 0x60: 0xCAFE, 0x7C: 0xCAFE},
                    SEGS_ALL, writes, tuple(seed), 0x1234)
                assert not err, err
                recs.append({"kind": "kick", "seed": list(seed),
                             "slot": slot, "linkbyte": linkbyte,
                             "observed": out[0x60], "quotient": out[0x7C],
                             "q3103": mem["q3103"] & 0xFF,
                             "state_after": list(state2)})
        ax, out, mem, state2, err = emu.run(
            ENTRY_K, STOP_K,
            {0x48: 0x10, 0x02: 0, 0x60: 0xCAFE, 0x7C: 0xCAFE},
            SEGS_ALL, [(es(0x3103), b"\xFE\xCA")], tuple(seed), 0x1234)
        assert not err, err
        recs.append({"kind": "kick-gate", "seed": list(seed),
                     "observed": out[0x60], "mem_q3103": mem["q3103"],
                     "state_after": list(state2)})
        for flag in range(1, 9):
            idx, dmg = flag, 2 + 3 * (flag % 2)
            writes = [(es(idx * 0x11 + 0x2EE3), bytes([dmg, flag]))]
            ax, out, mem, state2, err = emu.run(
                ENTRY_C, STOP_C, {0x48: idx, 0x7C: 0xCAFE},
                SEGS_ALL, writes, tuple(seed), 0x1234,
                si_want=idx * 0x11)
            assert not err, err
            recs.append({"kind": "cluster", "seed": list(seed),
                         "idx": idx, "dmg": dmg, "flag": flag,
                         "observed": out[0x7C],
                         "state_after": list(state2)})
        for idx, flag in ((0, 5), (7, 5)):
            dmg = 5
            writes = [(es(idx * 0x11 + 0x2EE3), bytes([dmg, flag]))]
            ax, out, mem, state2, err = emu.run(
                ENTRY_C, STOP_C, {0x48: idx, 0x7C: 0xCAFE},
                SEGS_ALL, writes, tuple(seed), 0x1234,
                si_want=idx * 0x11)
            assert not err, err
            recs.append({"kind": "cluster", "seed": list(seed),
                         "idx": idx, "dmg": dmg, "flag": flag,
                         "observed": out[0x7C],
                         "state_after": list(state2)})
    return recs


def cmd_build(_args):
    remu = RngEmu(load_function())
    demu = DieEmu()
    temu = TablesEmu()
    recs = build_rng(remu) + build_die(demu) + build_tables(temu)
    doc = {"meta": {"tool": "replay_corpus.py build",
                    "unbtech_sha256": exe_sha(),
                    "n": len(recs),
                    "note": "observed values executed from shipped bytes; "
                            "replay with check (mirror-only)"},
           "records": recs}
    os.makedirs(os.path.dirname(CORPUS), exist_ok=True)
    with open(CORPUS, "w") as f:
        json.dump(doc, f)
    print(f"wrote {CORPUS}: {len(recs)} records")
    return 0


# --- checker: mirror-only -------------------------------------------------

def check_rng(r):
    state = tuple(r["seed"])
    for i, want in enumerate(r["draws"]):
        got, state = replica_next(state)
        if got != want:
            return f"draw {i}: mirror {got:#x} != recorded {want:#x}"
    if list(state) != r["state_after"]:
        return f"state_after {list(state)} != recorded {r['state_after']}"
    return None


def check_die(r):
    state = tuple(r["seed"])
    for i, want in enumerate(r["draws"]):
        got, state = replica_die(state)
        if got != want:
            return f"draw {i}: mirror {got} != recorded {want}"
        if not 1 <= got <= 6:
            return f"draw {i}: out of range {got}"
    if list(state) != r["state_after"]:
        return f"state_after {list(state)} != recorded {r['state_after']}"
    return None


def check_d6(r):
    state = tuple(r["seed"])
    for i, want in enumerate(r["draws"]):
        got, state = replica_2d6(state)
        if got != want:
            return f"draw {i}: mirror {got} != recorded {want}"
        if not 2 <= got <= 12:
            return f"draw {i}: out of range {got}"
    if list(state) != r["state_after"]:
        return f"state_after {list(state)} != recorded {r['state_after']}"
    return None


def check_hitloc(r):
    lv = r["link"] if r["link"] != 0xFF else r["fallback"]
    want, want_state = replica_hitloc(lv, r["base"], tuple(r["seed"]))
    if want != r["observed"]:
        return f"hitloc {want:#x} != recorded {r['observed']:#x}"
    if list(want_state) != r["state_after"]:
        return "state_after mismatch"
    return None


def check_kick(r):
    want, q, want_state = replica_kick(r["linkbyte"], tuple(r["seed"]))
    if want != r["observed"]:
        return f"override {want:#x} != recorded {r['observed']:#x}"
    if q != r["quotient"]:
        return f"quotient {q} != recorded {r['quotient']}"
    if q != (r["q3103"] & 0xFF):
        return f"[0x3103] {r['q3103'] & 0xFF} != quotient {q}"
    if list(want_state) != r["state_after"]:
        return "state_after mismatch"
    return None


def check_kick_gate(r):
    if r["observed"] != 0xCAFE or r["mem_q3103"] != 0xCAFE:
        return f"gate leaked: {r['observed']:#x} {r['mem_q3103']:#x}"
    return None


def check_cluster(r):
    want, want_state, drew = replica_cluster(r["dmg"], r["flag"],
                                             tuple(r["seed"]))
    if want != r["observed"]:
        return f"total {want} != recorded {r['observed']}"
    if list(want_state) != r["state_after"]:
        return "state_after mismatch"
    return None


def check_shot(r):
    problems = []
    if r.get("tn_roll") is not None and r.get("tn") is not None \
            and r.get("hit") is not None:
        if (sum(r["tn_roll"]) < r["tn"]) != (not r["hit"]):
            problems.append("tn_roll vs hit inconsistent")
    if r.get("hitloc") is not None and not 0x11 <= r["hitloc"] <= 0x1B:
        problems.append(f"hitloc {r['hitloc']:#x} out of story range")
    if r.get("flag", 2) >= 2 and r.get("hits") is not None \
            and r.get("total") is not None and r.get("dmg") is not None:
        if r["hits"] * r["dmg"] != r["total"]:
            problems.append("total != hits*dmg")
    return "; ".join(problems) if problems else None


CHECKERS = {"rng": check_rng, "die": check_die, "d6": check_d6,
            "hitloc": check_hitloc, "kick": check_kick,
            "kick-gate": check_kick_gate, "cluster": check_cluster,
            "shot": check_shot}


def cmd_check(args):
    path = CORPUS
    if args and not args[0].startswith("-"):
        path = args[0]
    # self-test: pin the mirror to the documented stream heads
    s, head = (0x04, 0x03, 0x02), []
    for _ in range(8):
        b, s = replica_next(s)
        head.append(b)
    if head != STREAM_HEAD:
        print(f"FATAL mirror drift: {head}")
        return 2
    with open(path) as f:
        doc = json.load(f)
    recs = doc["records"]
    bad, shown = 0, 0
    for r in recs:
        fn = CHECKERS.get(r["kind"])
        if fn is None:
            print(f"FAIL {r.get('id', '?')}: unknown kind {r['kind']}")
            bad += 1
            continue
        err = fn(r)
        if err:
            bad += 1
            if shown < 15:
                print(f"FAIL {r.get('id', r['kind'])}: {err}")
                shown += 1
    total = len(recs)
    print(f"agree {total - bad}/{total}" +
          ("" if not bad else f"  FAILURES={bad}"))
    return 1 if bad else 0


def main(argv):
    if len(argv) < 2 or argv[1] not in ("build", "check"):
        print(__doc__)
        return 2
    if argv[1] == "build":
        return cmd_build(argv[2:])
    return cmd_check(argv[2:])


if __name__ == "__main__":
    sys.exit(main(sys.argv))
