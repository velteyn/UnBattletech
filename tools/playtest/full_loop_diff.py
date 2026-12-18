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

Field comparison is per-field (x/y/st/orders/target/paths/flags/facing
3920/weapon_map 396C/cursor/link45b6 45B6/unitrec/credits/rng/kills and
active story-slot modeled fields).  Only these explicit known-open C
residuals are allowed, with printed NOTE lines:

  1. 396C/weapon_map side-channel: live kept FF while C wrote a step
     direction.  Allowed ONLY for the observed (slot, C value) pairs
     {(1,0x05),(12,0x01),(23,0x05)} at observed post/plan checkpoints;
     expected must be FF.  Any other weapon_map mismatch fails.
  2. Between-round RNG draws outside 1AE8: live draws extra RNG between
     EXECRET and the next 03AB (ev128 887240->c4e480, ev168 719201->b82402)
     and between ev193 EXCRET and ev194 0728 (db4023->6d8047).  C has no
     between-round consumer; allowed ONLY at the exact observed
     (tag, got, want) pairs from r3_pre onward / wrap; any other RNG
     mismatch fails.

Captured fields NOT gated (C API limitation, reported as INFO/UNMODELED):
  - 32AE heat_vis / 3750 heat_range: BattleState fields exist and are loaded
    from base, but battle.c has no writer (writer 0800:0E4B map refresh is
    unported); live map-refresh values after plan are stored in the fixture
    but emitted only as UNMODELED info.
  - 45CE (and 4554): stored raw in fixture; no BattleState field.
  - Map props/window: base map segment drives replay; only plan map_base is
    gated (existing ai_diff pattern), live map refresh/presentation writes
    are outside the C replay API.

Wrap-up C API note: BattleState has no separate wrap-up result object;
battle_wrap_up(OUTCOME_VICTORY, rng) is compared via resulting BattleState
fields (active story armor/structure/actuators/ammo/crit/aux/story-links,
credits, rng, plus carried x/y/st/orders/paths/facing/weapon_map/link45b6/
unitrec).  Live 0728->WRAPRET restored 6 bytes of story slot1 armor and left
credits 57 and RNG 6d8047 unchanged; C matches those modeled fields.  True
open: live extra RNG between EXCRET round4 and 0728 entry (covered by the
same between-round RNG known-open allowance), and any wrap presentation/UI
outside BattleState is not modeled.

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
}

# Observed known-open 396C/weapon_map side diff: live FF vs C step direction.
ALLOWED_WM_TAGS = {
    "r1_post", "r2_pre", "r2_post", "r3_pre", "r3_post",
    "r4_pre", "r4_post", "wrap_pre", "wrap_post",
}
ALLOWED_WM_PAIRS = {(1, 0x05), (12, 0x01), (23, 0x05)}

# Observed live between-round RNG gaps (C has no between-round consumer).
# tag -> (C got rng, live want rng) from the captured checkpoints on main.
ALLOWED_RNG = {
    "r3_pre": (bytes.fromhex("887240"), bytes.fromhex("c4e480")),
    "r3_post": (bytes.fromhex("e2c900"), bytes.fromhex("719201")),
    "r4_pre": (bytes.fromhex("e2c900"), bytes.fromhex("b82402")),
    "r4_post": (bytes.fromhex("b82402"), bytes.fromhex("db4023")),
    "wrap_pre": (bytes.fromhex("b82402"), bytes.fromhex("6d8047")),
    "wrap_post": (bytes.fromhex("b82402"), bytes.fromhex("6d8047")),
}


def hx(s):
    return bytes.fromhex(s)


def wfile(d, name, data):
    with open(os.path.join(d, name), "wb") as f:
        f.write(data)


def compile_helper(d):
    exe = os.path.join(d, "full_loop_replay")
    cmd = ["gcc", "-std=c99", "-O2", "-I", SRC, "-o", exe, HELPER,
           os.path.join(SRC, "battle.c"), os.path.join(SRC, "combat.c")]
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
                "45b6", "32ae", "3750"):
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
    """Return (allowed, note). Only the two explicit known-open classes are
    allowed; any other DIFF returns (False, '')."""
    m = re.match(r"^CHECK (\S+) (\S+) DIFF ", line)
    if not m:
        return False, ""
    tag, field = m.group(1), m.group(2)
    allv = parse_all(line)
    if allv is None:
        return False, ""
    if field == "weapon_map":
        if tag not in ALLOWED_WM_TAGS:
            return False, ""
        if not allv:
            return False, ""
        for idx, got, want in allv:
            if want != 0xFF or (idx, got) not in ALLOWED_WM_PAIRS:
                return False, ""
        detail = ",".join("%d:%02x>ff" % (idx, got)
                          for idx, got, _ in allv)
        return True, ("known-open 396C/weapon_map side diff at %s: %s "
                      "(C step-direction side-channel, live kept FF)"
                      % (tag, detail))
    if field == "rng":
        exp = ALLOWED_RNG.get(tag)
        if exp is None:
            return False, ""
        n = 3
        if len(allv) != n:
            return False, ""
        got = bytes(v for idx, v, _ in allv if idx < n)
        want = bytes(w for _, _, w in allv)
        if got != exp[0] or want != exp[1]:
            return False, ""
        return True, ("known-open between-round RNG at %s: C=%s live=%s "
                      "(extra draws outside 1AE8 not modeled)"
                      % (tag, got.hex(), want.hex()))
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
                unmodeled.append(ln)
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
        if unmodeled:
            print("INFO: %d UNMODELED line(s) above are captured "
                  "32AE/3750/map_base values not gated (battle.c has no "
                  "writer for 32AE/3750; 0800:0E4B map refresh unported). "
                  "45CE/4554 raw fields are stored in fixture only (no "
                  "BattleState field); map props/window beyond plan map_base "
                  "are not gated." % len(unmodeled))
        for p in problems:
            print("FAIL:", p)
        neg = negative_controls(fix, exe)
        for name, first in neg:
            print("negative control OK (%s rejected: %s)" % (name, first))
        if not ok:
            print("FULL LOOP DIFF FAIL (%d problem(s))" % len(problems))
            return 1
        print("FULL LOOP DIFF OK (plan+4 rounds+wrap match; "
              "%d known-open note(s); %d negative control(s))" %
              (len(notes), len(neg)))
        return 0
    finally:
        shutil.rmtree(build_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
