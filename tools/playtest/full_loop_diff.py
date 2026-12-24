#!/usr/bin/env python3
"""Full-loop live-capture differential — C plan + 4 rounds + wrap-up vs live.

Fixture: fixtures/runtime/full_loop_game5_v1.json (raw deterministic GAME5
full-loop capture /mnt/data/opencode/full-loop-live4, 196 breakpoint events).
Compiles tools/playtest/full_loop_replay.c against btech-c/src/battle.c +
combat.c and replays the captured base state through:

  plan      : C battle_ai_plan_unit over live base slots -> ev024_1AE8
  rounds 1-4: C battle_run_round_exec at each 1AE8/EXCRET checkpoint, with
              between-round planning (all alive slots) matching the captured
              03AB/193B sweeps
  wrap-up   : C battle_wrap_up(OUTCOME_VICTORY) -> ev194_0728 / ev195_WRAPRET

Field comparison is per-field, **strict exact at every checkpoint**
(plan, each round pre/post, wrap pre/post): x/y/st/orders/target/paths/
flags/facing 3920/weapon_map 396C/cursor/link45b6 45B6/unitrec/credits/rng/
kills, active story-slot modeled fields, map_base, and the 0800:0E4B
render-cache outputs 32AE (heat_vis), 3750 (heat_range), 45CE
(mech_row_above) and 4554 (mech_y_parity).  v33 wires the verified
`battle_present_0e4b` cache helper into the 1AE8:11DF movement presentation
and 1AE8:12C7->1631:1F09 post-shot presentation call sites (cursor centered
on C620<8?C620:4, 1314 window save/restore via 3092:4314 buffer, 18EF base
update, 0E4B cache update), so all previous UNMODELED/known-open fields are
gone. The 4554 fixture field is the 24-byte raw live capture (first 16 bytes
= 4554[16] array; trailing 8 bytes are adjacent capture data).

Wrap-up C API note: BattleState has no separate wrap-up result object;
battle_wrap_up(OUTCOME_VICTORY, rng) is compared via resulting BattleState
fields (active story armor/structure/actuators/ammo/crit/aux/story-links,
credits, rng, plus carried x/y/st/orders/paths/facing/weapon_map/link45b6/
unitrec and the 0E4B cache fields).  Live 0728->WRAPRET restored 6 bytes of
story slot1 armor and left credits 57 and RNG 6d8047 unchanged; C matches
those modeled fields.

Usage: python3 tools/playtest/full_loop_diff.py [fixture.json]
Exit 0 only if all gated fields match (including negative controls proving
perturbed expected data is rejected).
"""
import copy
import json
import os
import re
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
TMPBASE = "/tmp/opencode"

# state field key -> staged binary name (read by full_loop_replay.c)
STATE_FILE_MAP = {
    "x_hex": "x", "y_hex": "y", "st_hex": "st",
    "orders_hex": "orders", "target_hex": "target", "paths_hex": "paths",
    "facing_hex": "facing", "weapon_map_hex": "weapon_map",
    "flags_hex": "flags", "cursor_hex": "cursor", "rng_hex": "rng",
    "credits_hex": "credits", "unitrec_hex": "unitrec", "story_hex": "story",
    "45b6_hex": "45b6", "32ae_hex": "32ae", "3750_hex": "3750",
    "45ce_hex": "45ce", "4554_hex": "4554",
}

# Strict comparator: no known-open field allowances remain (v31).


def hx(s):
    return bytes.fromhex(s)


def wfile(d, name, data):
    with open(os.path.join(d, name), "wb") as f:
        f.write(data)


def compile_helper(d):
    exe = os.path.join(d, "full_loop_replay")
    cmd = ["gcc", "-std=c99", "-O2", "-I", SRC, "-o", exe, HELPER,
           os.path.join(SRC, "battle.c"), os.path.join(SRC, "combat.c"),
           os.path.join(SRC, "story.c")]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError("full_loop_replay compile failed: %s" %
                           p.stderr.strip())
    return exe


def stage_state(d, prefix, st):
    for key, name in STATE_FILE_MAP.items():
        if key not in st:
            raise RuntimeError("fixture state missing %s" % key)
        wfile(d, "%s_%s.bin" % (prefix, name), hx(st[key]))
    if "map_base" in st:
        wfile(d, "%s_map_base.bin" % prefix,
              int(st["map_base"]).to_bytes(2, "little"))


def stage_dir(d, fix):
    base = fix["base"]
    # Base map segment + base state fields.
    seg = hx(fix["map"]["segment_hex"])
    if len(seg) != 0x3000:
        raise RuntimeError("map segment length %d != 0x3000" % len(seg))
    wfile(d, "base_map.bin", seg)
    if hx(fix["map"]["props_hex"]) != seg[0x7AD:0x7AD + 0x800]:
        raise RuntimeError("map.props_hex does not match segment[0x7AD]")
    for key, name in STATE_FILE_MAP.items():
        if key in base:
            wfile(d, "base_%s.bin" % name, hx(base[key]))
    for req in ("story", "unitrec", "x", "y", "st", "orders", "target",
                "paths", "facing", "flags", "cursor", "rng", "credits",
                "45b6", "32ae", "3750", "45ce", "4554"):
        if not os.path.isfile(os.path.join(d, "base_%s.bin" % req)):
            raise RuntimeError("fixture base missing staged %s" % req)
    states = {
        "plan": fix["plan"]["state"],
        "wrap_pre": fix["wrap_up"]["pre"],
        "wrap_post": fix["wrap_up"]["post"],
    }
    for i, rd in enumerate(fix["rounds"]):
        r = int(rd.get("round", i + 1))
        if r != i + 1:
            raise RuntimeError("round numbering mismatch at index %d" % i)
        states["r%d_pre" % r] = rd["pre"]
        states["r%d_post" % r] = rd["post"]
    for tag, st in states.items():
        stage_state(d, tag, st)


def parse_all(line):
    m = re.search(r"all=([^ ]+)", line)
    if not m or m.group(1).startswith(".."):
        return None
    out = []
    for item in m.group(1).split(","):
        mm = re.match(r"^(\d+):([0-9a-f]{2})>([0-9a-f]{2})$", item)
        if not mm:
            return None
        out.append((int(mm.group(1)), int(mm.group(2), 16),
                    int(mm.group(3), 16)))
    return out


def classify_known_open(line):
    """No known-open allowances: every CHECK DIFF is a failure."""
    return False, ""


def run_case(fix, exe):
    d = tempfile.mkdtemp(prefix="full_loop_", dir=TMPBASE)
    try:
        stage_dir(d, fix)
        p = subprocess.run([exe, "run", d], capture_output=True, text=True,
                           timeout=120)
        if p.returncode != 0:
            return (False, ["helper rc=%d stderr=%s" %
                            (p.returncode, p.stderr.strip())], [], [], [])
        raw = [ln.rstrip("\n") for ln in p.stdout.splitlines() if ln.strip()]
        problems, notes, unmodeled = [], [], []
        for ln in raw:
            if ln.startswith("CHECK ") and " DIFF " in ln:
                ok, note = classify_known_open(ln)
                if ok:
                    notes.append(note + " :: " + ln)
                else:
                    problems.append(ln)
            elif ln.startswith("UNMODELED "):
                # No UNMODELED fields remain in v33; treat any as failure.
                problems.append(ln)
        return (not problems), problems, notes, unmodeled, raw
    finally:
        shutil.rmtree(d, ignore_errors=True)


def perturb_hex(st, key, byte_idx, xor=0x01):
    b = bytearray(hx(st[key]))
    b[byte_idx] ^= xor
    st[key] = b.hex()


def negative_controls(fix, exe):
    cases = []

    # 1. plan orders perturbed (baseline ai_diff-style control)
    bad = copy.deepcopy(fix)
    perturb_hex(bad["plan"]["state"], "orders_hex", 0)
    cases.append(("plan.orders", bad))

    # 2. RNG at round1 post perturbed -> must fail (allowance scoped to rounds 3-4)
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][0]["post"], "rng_hex", 0)
    cases.append(("round1_post.rng", bad))

    # 3. story armor at round2 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][1]["post"], "story_hex", 1 * 0x7D + 0x11)
    cases.append(("round2_post.story_armor", bad))

    # 4. weapon_map expected value non-FF at round2 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][1]["post"], "weapon_map_hex", 0)
    cases.append(("round2_post.weapon_map", bad))

    # 5. 45B6 fallback at wrap post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["wrap_up"]["post"], "45b6_hex", 0)
    cases.append(("wrap_post.45b6", bad))

    # 6. 32AE render-cache (heat_vis) at round1 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][0]["post"], "32ae_hex", 12)
    cases.append(("round1_post.32ae", bad))

    # 7. 3750 render-cache (heat_range) at round4 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][3]["post"], "3750_hex", 0)
    cases.append(("round4_post.3750", bad))

    # 8. 45CE mech_row_above at round2 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][1]["post"], "45ce_hex", 0)
    cases.append(("round2_post.45ce", bad))

    # 9. 4554 mech_y_parity at round3 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    perturb_hex(bad["rounds"][2]["post"], "4554_hex", 0)
    cases.append(("round3_post.4554", bad))

    # 10. map_base at round1 post perturbed -> must fail
    bad = copy.deepcopy(fix)
    bad["rounds"][0]["post"]["map_base"] ^= 1
    cases.append(("round1_post.map_base", bad))

    results = []
    for name, bad in cases:
        ok, problems, notes, _, _ = run_case(bad, exe)
        if ok:
            raise RuntimeError("negative control %s was NOT rejected" % name)
        results.append((name, problems[0] if problems else "?"))
    return results


def main(argv):
    path = argv[1] if len(argv) > 1 else FIXTURE
    os.makedirs(TMPBASE, exist_ok=True)
    with open(path) as f:
        fix = json.load(f)
    build_dir = tempfile.mkdtemp(prefix="full_loop_build_", dir=TMPBASE)
    try:
        exe = compile_helper(build_dir)
        ok, problems, notes, unmodeled, raw = run_case(fix, exe)
        for ln in raw:
            if ln.startswith("CHECK ") and " DIFF " in ln:
                allowed, _ = classify_known_open(ln)
                if allowed:
                    continue
                print("FAIL:", ln)
            else:
                print(ln)
        for n in notes:
            # print concise NOTE without duplicating raw line
            note = n.split(" :: ")[0]
            print("NOTE:", note)
        for p in problems:
            print("FAIL:", p)
        neg = negative_controls(fix, exe)
        for name, first in neg:
            print("negative control OK (%s rejected: %s)" % (name, first))
        if not ok:
            print("FULL LOOP DIFF FAIL (%d problem(s))" % len(problems))
            return 1
        print("FULL LOOP DIFF OK (plan+4 rounds+wrap match; "
              "strict 0 known-open notes; %d negative control(s))" %
              (len(neg),))
        return 0
    finally:
        shutil.rmtree(build_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
