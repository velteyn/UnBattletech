#!/usr/bin/env python3
"""1AE8 executor per-site draw ledger comparator (live4 vs C).

Compiles tools/playtest/full_loop_replay.c in `ledger` mode against
btech-c/src/{battle,combat}.c, replays the tracked full-loop fixture
fixtures/runtime/full_loop_game5_v1.json, and compares the C BattleDrawLedger
against live RNG evidence:

  * Per-round draw totals derived from the tracked fixture pre/post RNG
    states via the exact 19FC:0BC0 roller replica (round 1 52c876->05975f = 83,
    round 2 05975f->887240 = 34, round 3 c4e480->719201 = 2, round 4
    b82402->db4023 = 4), plus the 183B:0EC2 post-round rout draws between
    rounds (0,1,1,1) and wrap scrap (0).  Planning must draw 0.
  * Per-shot draw counts derived from the raw live4 trace_meta.json 1C49
    breakpoint RNG snapshots when /mnt/data/opencode/full-loop-live4 exists
    (override with LIVE4_RAW_DIR).  Each non-zero transition between
    consecutive 1C49 snapshots in a round is one fired shot's raw draw count.
  * C per-site breakdown (raw 0BC0 advances by tag) is printed for every
    round; the live trace has no per-site addresses, so the live side
    verifies per-round and per-shot aggregate counts only.  A per-shot
    boundary difference that matches the static post-shot 0800:48B7
    presentation raw-draw signature (one extra draw after a shot, compensated
    by the next shot's leading die-rejection draw, total unchanged) is
    classified as a narrow known-open note -- never silently accepted.

Usage: python3 tools/playtest/round_ledger.py [fixture.json]
Exit 0 only if all round/rout/wrap totals match, per-shot sequence matches
or exactly matches the documented known-open 48B7 signature, and negative
controls perturbing expected data are rejected.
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
                       "full_loop_game5_v1.json")
SRC = os.path.join(ROOT, "btech-c", "src")
HELPER = os.path.join(ROOT, "tools", "playtest", "full_loop_replay.c")
RAW_DIR = os.environ.get("LIVE4_RAW_DIR",
                         "/mnt/data/opencode/full-loop-live4")
TMPBASE = "/tmp/opencode"
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import full_loop_diff as fld  # noqa: E402


def roll(state):
    s0, s1, s2 = state
    carry = (s0 >> 1) & 1
    al = s0 >> 2
    nc = (s2 >> 7) & 1
    s2 = ((s2 << 1) & 0xFF) | carry
    carry = nc
    nc = (s1 >> 7) & 1
    s1 = ((s1 << 1) & 0xFF) | carry
    carry = nc
    carry ^= 1
    al = (al - s0 - carry) & 0xFF
    c = al & 1
    al >>= 1
    s0 = (s0 >> 1) | (c << 7)
    return bytes([s0, s1, s2]), (s0 ^ s1) & 0xFF


def advance(state, n):
    state = bytes(state)
    for _ in range(n):
        state, _ = roll(state)
    return state


def rng_steps(a, b, cap=100000):
    a = bytes(a)
    b = bytes(b)
    if a == b:
        return 0
    for n in range(1, cap + 1):
        a, _ = roll(a)
        if a == b:
            return n
    return None


def compile_helper(d):
    exe = os.path.join(d, "full_loop_replay")
    cmd = ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-I", SRC,
           "-o", exe, HELPER, os.path.join(SRC, "battle.c"),
           os.path.join(SRC, "combat.c")]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError("full_loop_replay compile failed: %s" %
                           p.stderr.strip())
    return exe


def expected_from_fixture(fix):
    rounds = sorted(fix["rounds"], key=lambda r: int(r["round"]))
    exp = {"round_draws": [], "round_pre": [], "round_post": [],
           "rout_draws": [], "wrap_draws": None, "live_shots": None}
    for rd in rounds:
        pre = bytes.fromhex(rd["pre"]["rng_hex"])
        post = bytes.fromhex(rd["post"]["rng_hex"])
        exp["round_pre"].append(pre)
        exp["round_post"].append(post)
        exp["round_draws"].append(rng_steps(pre, post))
    # Inter-round route draws: round i post -> next round pre; last round
    # post -> wrap pre.
    for i in range(len(rounds)):
        if i + 1 < len(rounds):
            nxt = bytes.fromhex(rounds[i + 1]["pre"]["rng_hex"])
        else:
            nxt = bytes.fromhex(fix["wrap_up"]["pre"]["rng_hex"])
        exp["rout_draws"].append(rng_steps(exp["round_post"][i], nxt))
    wpre = bytes.fromhex(fix["wrap_up"]["pre"]["rng_hex"])
    wpost = bytes.fromhex(fix["wrap_up"]["post"]["rng_hex"])
    exp["wrap_draws"] = rng_steps(wpre, wpost)
    if any(x is None for x in exp["round_draws"] + exp["rout_draws"] +
           [exp["wrap_draws"]]):
        raise RuntimeError("fixture RNG transition not on roller cycle")
    return exp


def live_shots_from_raw(exp):
    """Derive per-round non-zero draw transitions between 1C49 snapshots."""
    meta_path = os.path.join(RAW_DIR, "trace_meta.json")
    if not os.path.isfile(meta_path):
        return None
    with open(meta_path) as f:
        meta = json.load(f)

    def rng(prefix):
        p = os.path.join(RAW_DIR, prefix + "_rng.bin")
        with open(p, "rb") as rf:
            return rf.read()

    live = []
    cur = None
    for ev in meta:
        if ev.get("event") == "1AE8":
            cur = {"states": [], "pre": rng(ev["prefix"])}
        elif cur is not None and ev.get("event") == "1C49":
            cur["states"].append(rng(ev["prefix"]))
        elif cur is not None and ev.get("event") == "EXECRET":
            cur["states"].append(rng(ev["prefix"]))
            live.append(cur)
            cur = None
    if len(live) != len(exp["round_draws"]):
        raise RuntimeError("raw trace has %d rounds, fixture %d" %
                           (len(live), len(exp["round_draws"])))
    out = []
    for r, cur in enumerate(live):
        sts = cur["states"]
        if cur["pre"] != exp["round_pre"][r] or sts[0] != exp["round_pre"][r]:
            raise RuntimeError("raw round %d pre RNG mismatch" % (r + 1))
        if sts[-1] != exp["round_post"][r]:
            raise RuntimeError("raw round %d post RNG mismatch" % (r + 1))
        shots = []
        prev = sts[0]
        for s in sts[1:]:
            d = rng_steps(prev, s)
            if d is None:
                raise RuntimeError("raw round %d unreachable RNG transition"
                                   % (r + 1))
            if d:
                shots.append(d)
            prev = s
        if sum(shots) != exp["round_draws"][r]:
            raise RuntimeError("raw round %d shot sum %d != %d" %
                               (r + 1, sum(shots),
                                exp["round_draws"][r]))
        out.append(shots)
    return out


def run_ledger(exe, fix, d):
    fld.stage_dir(d, fix)
    p = subprocess.run([exe, "ledger", d], capture_output=True, text=True,
                       timeout=120)
    if p.returncode != 0:
        raise RuntimeError("ledger helper failed %d: %s" %
                           (p.returncode, p.stderr.strip()))
    data = {"round": {}, "rout": {}, "wrap": {}, "plan": {},
            "shots": {}}
    for ln in p.stdout.splitlines():
        if ln.startswith("ROUND "):
            # ROUND r shots=N kills=N post_rng=...
            parts = ln.split()
            r = int(parts[1])
            for tok in parts[2:]:
                if tok.startswith("shots="):
                    data.setdefault("round_shots", {})[r] = int(tok[6:])
        elif ln.startswith("LEDGER "):
            parts = ln.split()
            tag = parts[1]
            num = int(parts[2])
            fields = {}
            for tok in parts[3:]:
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    fields[k] = int(v)
            if tag == "round":
                data["round"][num] = fields
            elif tag == "rout":
                data["rout"][num] = fields
            elif tag == "wrap":
                data["wrap"][num] = fields
            elif tag == "plan":
                data["plan"][num] = fields
        elif ln.startswith("LEDGER_SITE "):
            parts = ln.split()
            tag = parts[1]
            num = int(parts[2])
            name = parts[3]
            draws = int(parts[4])
            calls = int(parts[5])
            if tag in ("round", "rout", "wrap", "plan"):
                ent = data[tag].setdefault(num, {})
                ent.setdefault("sites", {})[name] = (draws, calls)
        elif ln.startswith("LEDGER_SHOT "):
            parts = ln.split()
            r = int(parts[1])
            k = int(parts[2])
            draws = None
            sites = {}
            for tok in parts[3:]:
                if tok.startswith("draws="):
                    draws = int(tok[6:])
                elif tok.startswith("sites="):
                    val = tok[6:]
                    if val != "-":
                        for item in val.split(","):
                            nm, d, c = item.split(":")
                            sites[nm] = (int(d), int(c))
            data["shots"].setdefault(r, []).append(
                {"k": k, "draws": draws, "sites": sites})
    return data


def known_open_48b7_pattern(round_no, c_list, live_list, pre_state):
    """Check the exact documented post-shot 48B7 raw-draw signature.

    Returns a note string when the mismatch is exactly: one extra live draw
    after shot j and one fewer at shot j+1, with all other shot counts equal,
    and the next raw draw at C's post-shot-j state is a rejected 19F3 roll
    (v&7 > 5) so the next shot's die faces/total realign.  Otherwise None.
    """
    if len(c_list) != len(live_list):
        return None
    diffs = [i for i in range(len(c_list)) if c_list[i] != live_list[i]]
    if len(diffs) != 2 or diffs[1] != diffs[0] + 1:
        return None
    j = diffs[0]
    if live_list[j] != c_list[j] + 1:
        return None
    if live_list[j + 1] != c_list[j + 1] - 1:
        return None
    # cumulative realignment from shot j+2 onward
    if sum(live_list[:j + 2]) != sum(c_list[:j + 2]):
        return None
    st = advance(pre_state, sum(c_list[:j + 1]))
    _, v = roll(st)
    if (v & 7) <= 5:
        return None
    return ("known-open post-shot 0800:48B7 presentation raw draw not "
            "modeled in C: live shot %d has +1 draw (slot j=%d) and shot %d "
            "has -1 (next shot starts after that raw byte; next die roll "
            "rejects it: v=0x%02x &7=%d >5), totals realign from shot %d "
            "onward; static 1AE8:0D32/0D6E/1AD6 call site + 0800:48B7 "
            "entry draw (reko/UNBTECH_0800.asm:8680 calls 207F:0BC0) "
            "not modeled" % (j + 1, j, j + 2, v, v & 7, j + 3))


def compare(c_data, exp, raw_live, pre_states):
    """Return (problems, notes, report_lines)."""
    problems, notes, report = [], [], []
    # Plan must be draw-free.
    p = c_data.get("plan", {}).get(0)
    if not p or p.get("total_draws") != 0:
        problems.append("plan ledger total_draws=%s != 0" %
                        (p.get("total_draws") if p else "missing"))
    for r in range(1, len(exp["round_draws"]) + 1):
        c = c_data["round"].get(r)
        if not c:
            problems.append("missing C ledger round %d" % r)
            continue
        want = exp["round_draws"][r - 1]
        got = c["total_draws"]
        sites = c.get("sites", {})
        site_sum = sum(d for d, _c in sites.values())
        if got != want:
            problems.append("round %d C total_draws %d != fixture RNG total %d"
                            % (r, got, want))
        if site_sum != got:
            problems.append("round %d C site draw sum %d != total %d" %
                            (r, site_sum, got))
        shots = c_data.get("shots", {}).get(r, [])
        shot_sum = sum(s["draws"] for s in shots)
        if shot_sum != got:
            problems.append("round %d C shot draw sum %d != total %d" %
                            (r, shot_sum, got))
        report.append(
            "ROUND %d live_fixture_total=%d C_total=%d shots=%d "
            "sites=%s" % (r, want, got, len(shots),
                          ",".join("%s:%d/%d" % (k, v[0], v[1])
                                   for k, v in sorted(sites.items()))))
        if raw_live is not None:
            live_list = raw_live[r - 1]
            c_list = [s["draws"] for s in shots]
            if c_list == live_list:
                report.append("  SHOTS round %d C==live %s" %
                              (r, live_list))
            else:
                note = known_open_48b7_pattern(r, c_list, live_list,
                                               pre_states[r - 1])
                if note:
                    notes.append("round %d: %s" % (r, note))
                    report.append("  SHOTS round %d C=%s live=%s (%s)" %
                                  (r, c_list, live_list, note))
                else:
                    problems.append(
                        "round %d C per-shot draws %s != live 1C49 sequence %s"
                        % (r, c_list, live_list))
        else:
            report.append("  SHOTS round %d C=%s (raw trace unavailable; "
                          "live per-shot verification skipped)" %
                          (r, [s["draws"] for s in shots]))
    for r in range(1, len(exp["rout_draws"]) + 1):
        c = c_data["rout"].get(r)
        want = exp["rout_draws"][r - 1]
        got = c["total_draws"] if c else None
        if got != want:
            problems.append("rout round %d C total_draws %s != fixture %d"
                            % (r, got, want))
        report.append("ROUT %d C_total=%s fixture=%d sites=%s" %
                      (r, got, want,
                       ",".join("%s:%d/%d" % (k, v[0], v[1])
                                for k, v in sorted(
                                    (c or {}).get("sites", {}).items()))))
    cw = c_data["wrap"].get(0)
    gotw = cw["total_draws"] if cw else None
    if gotw != exp["wrap_draws"]:
        problems.append("wrap C total_draws %s != fixture %d" %
                        (gotw, exp["wrap_draws"]))
    report.append("WRAP C_total=%s fixture=%d" % (gotw, exp["wrap_draws"]))
    report.append("PLAN C_total=%s fixture=0" %
                  (p.get("total_draws") if p else "missing"))
    return problems, notes, report


def main(argv):
    path = argv[1] if len(argv) > 1 and not argv[1].startswith("-") else FIXTURE
    os.makedirs(TMPBASE, exist_ok=True)
    with open(path) as f:
        fix = json.load(f)
    exp = expected_from_fixture(fix)
    raw_live = live_shots_from_raw(exp)
    build_dir = tempfile.mkdtemp(prefix="round_ledger_build_", dir=TMPBASE)
    stage_dir = tempfile.mkdtemp(prefix="round_ledger_stage_", dir=TMPBASE)
    try:
        exe = compile_helper(build_dir)
        data = run_ledger(exe, fix, stage_dir)
        problems, notes, report = compare(data, exp, raw_live,
                                          exp["round_pre"])
        for ln in report:
            print(ln)
        for n in notes:
            print("KNOWN-OPEN", n)
        print("live per-shot source: %s" %
              ("raw trace " + RAW_DIR if raw_live is not None
               else "unavailable (fixture round totals only)"))
        if problems:
            for p in problems:
                print("FAIL:", p)
            print("ROUND LEDGER DIFF FAIL (%d problem(s))" % len(problems))
            return 1
        # Negative controls: perturb expected and C ledger copies and ensure
        # the same compare() rejects them.
        neg = []
        bad_exp = copy.deepcopy(exp)
        bad_exp["round_draws"][0] += 1
        p2, _n, _r = compare(data, bad_exp, raw_live, exp["round_pre"])
        if not p2:
            print("negative control FAILED: round total perturbation")
            return 1
        neg.append(("round1_total", p2[0]))
        bad_data = copy.deepcopy(data)
        bad_data["round"][1]["total_draws"] += 1
        p2, _n, _r = compare(bad_data, exp, raw_live, exp["round_pre"])
        if not p2:
            print("negative control FAILED: C ledger perturbation")
            return 1
        neg.append(("C_round1_total", p2[0]))
        if raw_live is not None:
            bad_exp = copy.deepcopy(exp)
            bad_live = copy.deepcopy(raw_live)
            bad_live[0][0] += 1
            p2, _n, _r = compare(data, bad_exp, bad_live, exp["round_pre"])
            if not p2:
                print("negative control FAILED: per-shot perturbation")
                return 1
            # Note: compare() uses the passed raw_live, but pre_states from
            # exp; it reads raw_live for round1 shot list.
            neg.append(("round1_shot0", p2[0]))
        else:
            bad_exp = copy.deepcopy(exp)
            bad_exp["rout_draws"][1] += 1
            p2, _n, _r = compare(data, bad_exp, raw_live, exp["round_pre"])
            if not p2:
                print("negative control FAILED: rout perturbation")
                return 1
            neg.append(("round2_rout", p2[0]))
        for name, first in neg:
            print("negative control OK (%s rejected: %s)" % (name, first))
        print("ROUND LEDGER DIFF OK (matching rounds=%d, rout=%d, wrap=%d; "
              "known-open=%d; negative control(s)=%d)" %
              (len(exp["round_draws"]), len(exp["rout_draws"]),
               len(exp["round_draws"]), len(notes), len(neg)))
        return 0
    finally:
        shutil.rmtree(build_dir, ignore_errors=True)
        shutil.rmtree(stage_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
