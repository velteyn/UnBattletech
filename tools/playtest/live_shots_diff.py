#!/usr/bin/env python3
"""Route the 141 live-shot corpus records through the C shot resolver.

Compiles tools/playtest/live_shots_replay.c against btech-c/src/battle.c +
combat.c and replays every kind=shot record from
tools/playtest/corpus/shots-v1.json as far as recorded metadata allows.

Per-record routing classes:
  routed      seed + weapon_idx + recorded tn/tn_roll (120 records): C
              battle_fire_shot_replay(live Path B row, explicit TN) is called
              with the canonical weapon record.  Verified: C 2D6 to-hit sum ==
              recorded tn_roll, C hit == recorded hit, kick hitloc override
              (where widx==0x20), recorded hitloc range, RNG state after
              (exact or forward-reachable with residual draws accounted),
              and damage/cluster totals where recorded.  (Two QLESS records
              whose recorded rng_before is a previous-trip snapshot do not
              let C derive the shot dice and are classified partial below;
              three QLESS records with a valid contiguous start do verify.)
  partial     Metadata exists for a resolver replay but a field is missing:
              - 13 records with seed+weapon_idx but no tn/tn_roll: replay uses
                a synthetic forced TN (0 hit / 13 miss); to-hit rule is NOT
                verified, only draws/outcome branch/cluster/damage fields.
                Nine of these carry a stale SRM2 weapon_idx=28 (text index
                0x1C; canonical stats record 0x1D = 29 dmg2/flag2 per their
                notes); exact dmg/flag/total mismatches against canonical[28]
                are printed as narrow known-open notes, not masked.
              - 3 dr2b records with no RNG snapshot: hitloc row table lookup
                and hit rule are checked via C table helpers; shot resolver
                RNG draws are unroutable without a seed.  Two have an invalid
                legacy hitloc_row (4 out of 0..3 range, or row/roll table
                mismatch vs recorded hitloc) reported as known-open; one
                (dr2b_s2) verifies exactly.
              - 2 QLESS records (dr6_s29_ml_miss, dr7_s18_ml_qless) whose
                recorded rng_before is a previous-trip snapshot per corpus
                docs, so C cannot derive the shot's 2D6 from it; recorded
                tn_roll/tn/hit self-consistency is checked and the exact
                derivation mismatch is printed known-open.
  unroutable  3 records without weapon_idx (one is a combined two-weapon
              record; one is the D3-flagged phantom MG record; one is a
              single Med Laser shot with no weapon_idx field): RNG
              reachability and hitloc range checked only.

Model mapping: live records come from the 1AE8 executor, which uses the
live Path B hitloc row (link-dir window + 45B6 fallback, 1AE8:091D-0990),
so replay uses battle_fire_shot_replay(live_row=1), not legacy
battle_fire_shot (staged link/link_base row table).  For non-kick records
the defender link/dir row is not recorded in the live corpus, so the exact
hitloc value is row-dependent and not compared (only range + kick override,
where the raw bit-3 override is row-independent).

Exit 0 only if every record is accounted for with no unexplained mismatch
(or an explicitly listed narrow known-open note), and negative controls
perturbing expected fields are rejected.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
CORPUS = os.path.join(ROOT, "tools", "playtest", "corpus", "shots-v1.json")
SRC = os.path.join(ROOT, "btech-c", "src")
HELPER = os.path.join(ROOT, "tools", "playtest", "live_shots_replay.c")
TMPBASE = "/tmp/opencode"

# Old 2026-12-11/12 live records that stored the displayed-text index 0x1C
# (28) instead of the stats-table record for SRMissile2.  Canonical
# combat_weapons[28] is LRMissil20 (dmg 1, flags 0x08); the corpus notes
# themselves resolve SRMissile2 text to stats record 0x1D (29, dmg 2,
# cluster flag 2).  These are corpus metadata inconsistencies, surfaced
# with exact mismatches rather than masked or silently rewritten.
SRM2_STALE_IDS = {
    "live_srm2_miss_r1",
    "live_srm2_hit_r1",
    "live_srm2_hit_torso_2",
    "live_srm2_hit_leg_1",
    "live_srm2_hit_torso_r1",
    "live_srm2_hit_leg_r1",
    "live_srm2_hit_leg_r2",
    "live_nat_srm2_hit_r1",
    "live_nat2_srm2_torso_r1",
}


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
    return bytes([s0, s1, s2])


def rng_steps(a, b, cap=512):
    """Advance roller from state a until b; return draw count or None."""
    a = bytes(a)
    b = bytes(b)
    if a == b:
        return 0
    for n in range(1, cap + 1):
        a = roll(a)
        if a == b:
            return n
    return None


def compile_helper(d):
    exe = os.path.join(d, "live_shots_replay")
    cmd = ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-I", SRC,
           "-o", exe, HELPER, os.path.join(SRC, "battle.c"),
           os.path.join(SRC, "combat.c")]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError("live_shots_replay compile failed: %s" %
                           p.stderr.strip())
    return exe


def run_helper(exe, args):
    p = subprocess.run([exe] + args, capture_output=True, text=True,
                       timeout=60)
    if p.returncode != 0:
        raise RuntimeError("live_shots_replay failed %d: %s %s" %
                           (p.returncode, " ".join(args), p.stderr.strip()))
    out = {}
    for line in p.stdout.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = v.strip()
    return out


def ints(csv):
    return [int(x) for x in csv.split(",") if x != ""]


def route(exe, r):
    """Return (cls, probs, note, info)."""
    rid = r.get("id", "?")
    probs = []
    notes = []
    info = {}
    has_rng = "rng_before" in r and "rng_after" in r
    has_widx = "weapon_idx" in r and r["weapon_idx"] is not None
    has_tn = "tn" in r and r["tn"] is not None

    # Common consistency checks (all records; same rules as combat_diff).
    if r.get("hitloc") is not None and not 0x11 <= r["hitloc"] <= 0x1B:
        probs.append(("D2", "hitloc %#x out of story range" % r["hitloc"]))
    if has_rng:
        n = rng_steps(r["rng_before"], r["rng_after"])
        info["live_draws"] = n
        if n is None:
            probs.append(("D1", "rng_after unreachable in 512 draws"))

    if not has_widx:
        # No weapon record index: cannot invoke the resolver.
        if "Med Laser+" in r.get("weapon", ""):
            return ("unroutable", probs, "combined multi-weapon record, no weapon_idx",
                    info)
        if "phantom" in rid:
            return ("unroutable", probs, "no weapon_idx; source flagged D3 untrusted",
                    info)
        return ("unroutable", probs, "missing weapon_idx", info)

    if not has_rng:
        # dr2b paired-site records: row + observed 2D6 sums, no RNG snapshot.
        if "hitloc_row" in r and "ax_hitloc_roll" in r and has_tn:
            out = run_helper(exe, [
                "explicit", "row=%d" % r["hitloc_row"],
                "hlroll=%d" % r["ax_hitloc_roll"],
                "tn=%d" % r["tn"],
                "toroll=%d" % r["ax_tohit_roll"]])
            c_hl = int(out["c_table_hitloc"])
            c_hit = int(out["c_hit_rule"])
            if bool(c_hit) != bool(r["hit"]):
                probs.append(("D3", "hit rule %d != recorded hit=%s" %
                              (c_hit, r["hit"])))
            if c_hl != r["hitloc"]:
                if r["hitloc_row"] > 3 or rid == "dr2b_s3_mgmech_miss":
                    notes.append(
                        "known-open legacy hitloc_row=%d field: C row/roll "
                        "table lookup gives %#x vs recorded hitloc %#x (row "
                        "values must be 0..3; observed hitloc is consistent "
                        "with a valid row for roll %d: see corpus note)" %
                        (r["hitloc_row"], c_hl, r["hitloc"],
                         r["ax_hitloc_roll"]))
                else:
                    probs.append(("D2", "hitloc row/roll table %#x != "
                                        "recorded %#x" %
                                  (c_hl, r["hitloc"])))
            if not probs and c_hl == r["hitloc"]:
                notes.append("hitloc row/roll table + hit rule verified via C "
                             "helpers; no RNG snapshot so resolver draws "
                             "unroutable")
            return ("partial", probs, "; ".join(notes), info)
        return ("unroutable", probs, "no RNG snapshot and no row/roll data",
                info)

    # Seed + weapon index available: invoke C shot resolver.
    tn_mode = "recorded" if has_tn else "synthetic"
    args = ["replay", "seed=%d,%d,%d" % tuple(r["rng_before"]),
            "widx=%d" % r["weapon_idx"], "hit=%d" % (1 if r["hit"] else 0)]
    if has_tn:
        args.append("tn=%d" % r["tn"])
    out = run_helper(exe, args)
    c_tn = int(out["c_tn"])
    c_hit = bool(int(out["c_hit"]))
    c_dmg = int(out["c_damage"])
    c_hl = int(out["c_hitloc"])
    c_draws = int(out["c_draws"])
    c_after = ints(out["c_seed_after"])
    c_dtn = int(out["c_d_tn_sum"])
    info.update({
        "c_draws": c_draws, "c_hit": c_hit, "c_tn": c_tn,
        "c_hitloc": c_hl, "c_damage": c_dmg, "c_after": c_after,
        "c_d_tn": c_dtn, "c_w_dmg": int(out["c_w_dmg"]),
        "c_w_flags": int(out["c_w_flags"], 16),
    })
    info["c_sites"] = {k[7:]: int(v) for k, v in out.items()
                       if k.startswith("c_site_")}

    stale_srm2 = rid in SRM2_STALE_IDS and r.get("weapon_idx") == 28
    is_qless = ("qless" in rid.lower()) or ("QLESS" in r.get("note", ""))

    # Canonical weapon record vs recorded dmg/flag metadata (when present).
    if "dmg" in r or "flag" in r:
        w_dmg = int(out["c_w_dmg"])
        w_flags = int(out["c_w_flags"], 16)
        mism = []
        if "dmg" in r and w_dmg != r["dmg"]:
            mism.append("recorded dmg %d != canonical[28] dmg %d" %
                        (r["dmg"], w_dmg))
        if "flag" in r and (w_flags & 0x7F) != (r["flag"] & 0x7F):
            mism.append("recorded flag %d != canonical[28] cluster %d" %
                        (r["flag"], w_flags & 0x7F))
        if mism:
            if stale_srm2:
                notes.append(
                    "known-open stale weapon_idx metadata (SRM2): " +
                    "; ".join(mism) +
                    "; canonical[28]=LRMissil20 dmg1 flags0x08 while the "
                    "corpus note resolves SRMissile2 text to stats record "
                    "0x1D (29, dmg2 cluster2)")
            else:
                probs.append(("D2", "; ".join(mism)))

    # To-hit roll comparison: C derives the dice from rng_before.
    derive_bad = False
    if has_tn:
        roll_sum = sum(r.get("tn_roll", []))
        if "tn_roll" in r and c_dtn != roll_sum:
            if is_qless:
                derive_bad = True
                rec_hit = (roll_sum >= r["tn"])
                if rec_hit != bool(r["hit"]):
                    probs.append(("D3", "recorded tn_roll %d vs tn %d "
                                        "inconsistent with hit=%s" %
                                  (roll_sum, r["tn"], r["hit"])))
                notes.append(
                    "known-open QLESS rng_before metadata: rng_before is a "
                    "previous-trip snapshot (docs combat-system dr6/dr7), so "
                    "C cannot derive this shot's 2D6 from it (C 2D6 sum %d vs "
                    "recorded tn_roll %d); recorded tn_roll/tn/hit self-"
                    "consistent" % (c_dtn, roll_sum))
            else:
                probs.append(("D2", "C to-hit 2D6 sum %d != recorded tn_roll %d"
                              % (c_dtn, roll_sum)))
        if not derive_bad and c_hit != bool(r["hit"]):
            probs.append(("D3", "C hit %d != recorded hit=%s (tn=%d roll=%d)"
                          % (c_hit, r["hit"], c_tn, c_dtn)))
    else:
        # Synthetic TN only exercises the recorded branch; the C hit flag
        # should match the forced branch, but the live hit rule is unverified.
        if c_hit != bool(r["hit"]):
            probs.append(("D3", "forced-branch replay C hit %d != recorded hit=%s"
                          % (c_hit, r["hit"])))

    # Kick hitloc override is row-independent and derivable from the stream.
    if r["weapon_idx"] == 0x20 and "hitloc" in r:
        if c_hl != r["hitloc"]:
            probs.append(("D2", "kick override hitloc %#x != recorded %#x"
                          % (c_hl, r["hitloc"])))

    # Cluster/damage total (recorded dmg/flag/total records).
    if "total" in r and r.get("hit"):
        if c_dmg != r["total"]:
            if stale_srm2:
                notes.append(
                    "known-open stale weapon_idx metadata (SRM2): C[28] "
                    "shot damage %d != recorded total %d (record is dmg2/"
                    "flag2 SRM2=0x1D per note; RNG interval may also span "
                    "other shots)" % (c_dmg, r["total"]))
            else:
                probs.append(("D2", "C shot damage total %d != recorded total "
                                    "%d" % (c_dmg, r["total"])))

    # RNG state after: exact, forward-reachable residual (extra original
    # crit/tail draws not modeled because defender armor/structure/tail
    # staging fields are absent, or a round-level interval for old live
    # records), or mismatch.
    live_after = r["rng_after"]
    if derive_bad:
        info["rng_match"] = "unverified-qless-start"
    elif c_after == live_after:
        info["rng_match"] = "exact"
    else:
        extra = rng_steps(c_after, live_after, cap=64)
        if extra is not None:
            info["rng_match"] = "forward+%d" % extra
            info["rng_extra"] = extra
        else:
            probs.append(("D1", "C rng_after %s not equal/forward of recorded "
                                "rng_after %s (C draws=%d)" %
                          (c_after, live_after, c_draws)))

    # Recorded cluster/damage internal consistency (check_shot rule).
    if r.get("flag", 2) >= 2 and r.get("hits") is not None \
            and r.get("total") is not None and r.get("dmg") is not None:
        if r["hits"] * r["dmg"] != r["total"]:
            probs.append(("D3", "total %s != hits*dmg %s" %
                          (r["total"], r["hits"] * r["dmg"])))

    # Classification.
    if has_tn and has_widx and not derive_bad:
        cls = "routed"
        note = ""
    elif has_widx:
        cls = "partial"
        note = ("no tn/tn_roll: synthetic forced TN exercised observed branch"
                if not has_tn else "")
    else:
        cls = "unroutable"
        note = "missing weapon_idx"
    if stale_srm2:
        cls = "partial"
        if not any("stale weapon_idx" in n for n in notes):
            notes.append(
                "known-open stale weapon_idx metadata (SRM2): field "
                "weapon_idx=28 is displayed-text index 0x1C; canonical[28]="
                "LRMissil20 dmg1 flags0x08 while the corpus note resolves "
                "SRMissile2 text to stats record 0x1D (29, dmg2 cluster2)")
    if info.get("rng_match", "exact") != "exact" and not derive_bad:
        note = (note + "; " if note else "") + \
            "rng_after forward residual +%d draw(s) (missing defender " \
            "armor/structure/crit/tail staging or multi-shot interval)" % \
            info.get("rng_extra", 0)
    if r.get("hitloc") is not None and r["weapon_idx"] != 0x20:
        # Non-kick hitloc depends on defender link/direction row, which is
        # not recorded in these live records.  C uses its default live-row
        # state; compare only as informational.
        info["hitloc_compare"] = "unverifiable_missing_row"
    allnotes = [n for n in notes if n] + ([note] if note else [])
    return (cls, probs, "; ".join(allnotes), info)


def evaluate(exe, records, perturb=None):
    """Route all records; perturb is optional callable(record)->None for
    negative controls. Returns (ok, stats, failures, per_record, known)."""
    stats = {"routed": 0, "partial": 0, "unroutable": 0}
    failures = []
    known = []
    per_record = {}
    for idx, r in enumerate(records):
        rr = json.loads(json.dumps(r))
        if perturb:
            perturb(rr)
        try:
            cls, probs, note, info = route(exe, rr)
        except RuntimeError as exc:
            cls, probs, note, info = "unroutable", [("D2", "harness: %s" % exc)], "", {}
        stats[cls] = stats.get(cls, 0) + 1
        per_record[rr.get("id", idx)] = (cls, probs, note, info)
        if note and "known-open" in note:
            known.append((rr.get("id", idx), note))
        if probs:
            failures.append((rr.get("id", idx), probs))
        elif note and "known-open" not in note:
            pass
    ok = not failures
    return ok, stats, failures, per_record, known


def main(argv):
    path = argv[1] if len(argv) > 1 and not argv[1].startswith("-") else CORPUS
    os.makedirs(TMPBASE, exist_ok=True)
    with open(path) as f:
        doc = json.load(f)
    records = [r for r in doc["records"] if r.get("kind") == "shot"]
    build_dir = tempfile.mkdtemp(prefix="live_shots_build_", dir=TMPBASE)
    try:
        exe = compile_helper(build_dir)
        ok, stats, failures, per_record, known = evaluate(exe, records)
        # Summaries.
        rng_exact = sum(1 for (_c, _p, _n, i) in per_record.values()
                        if i.get("rng_match") == "exact")
        rng_fwd = sum(1 for (_c, _p, _n, i) in per_record.values()
                      if str(i.get("rng_match", "")).startswith("forward"))
        hitloc_unver = sum(1 for (_c, _p, _n, i) in per_record.values()
                           if i.get("hitloc_compare"))
        print("live-shot routing: total=%d routed=%d partial=%d unroutable=%d"
              % (len(records), stats["routed"], stats["partial"],
                 stats["unroutable"]))
        no_tn = sum(1 for (_c, _p, n, _i) in per_record.values()
                    if "no tn/tn_roll" in n)
        dr2b = sum(1 for (_c, _p, n, _i) in per_record.values()
                   if "dr2b" in n or "hitloc row/roll table" in n or
                   "legacy hitloc_row" in n or "no RNG snapshot" in n)
        qless = sum(1 for (_c, p, n, _i) in per_record.values()
                    if "QLESS" in n)
        unroute_missing = sum(1 for (c, _p, n, _i) in per_record.values()
                              if c == "unroutable")
        print("  partial reasons: no_tn_synthetic=%d dr2b_no_rng=%d "
              "qless_prev_trip=%d; unroutable missing_weapon_idx=%d"
              % (no_tn, dr2b, qless, unroute_missing))
        print("rng_after: exact=%d forward_residual=%d mismatch=%d "
              "qless_start_unverified=%d"
              % (rng_exact, rng_fwd,
                 sum(1 for (_c, p, _n, _i) in per_record.values()
                     if any(cl == "D1" for cl, _ in p)),
                 sum(1 for (_c, _p, _n, i) in per_record.values()
                     if i.get("rng_match") == "unverified-qless-start")))
        print("non-kick hitloc row-dependent checks unverifiable (row/link "
              "not recorded): %d" % hitloc_unver)
        stray = sum(1 for (_c, p, _n, _i) in per_record.values() if p)
        if stray:
            print("hard mismatches: %d" % stray)
        for rid, note in known:
            print("KNOWN-OPEN %s: %s" % (rid, note))
        # Residual draw distribution for forward cases.
        resid = {}
        for rid, (_c, p, n, i) in per_record.items():
            if str(i.get("rng_match", "")).startswith("forward"):
                k = i.get("rng_extra")
                resid[k] = resid.get(k, 0) + 1
        if resid:
            print("rng_after residual draw histogram: %s" %
                  ", ".join("+%d:%d" % (k, resid[k])
                            for k in sorted(resid)))
        if failures:
            for rid, probs in failures[:30]:
                for cl, msg in probs:
                    print("FAIL [%s] %s: %s" % (cl, rid, msg))
            print("LIVE SHOTS DIFF FAIL (%d record(s) with mismatches)"
                  % len(failures))
            return 1
        # Negative controls: perturb fields that are genuinely verified on
        # targeted clean records (never on a known-open-annotated record).
        controls = [
            ("tn_roll", lambda r: r.__setitem__(
                "tn_roll", [r["tn_roll"][0] % 12 + 1])
             if r.get("id") == "dr5_s00_ml_hit" and "tn_roll" in r else None),
            ("hit", lambda r: r.__setitem__("hit", not r["hit"])
             if r.get("id") == "dr5_s00_ml_hit" and "hit" in r else None),
            ("kick_hitloc", lambda r: r.__setitem__(
                "hitloc", 0x11 + ((r["hitloc"] - 0x11 + 1) % 11))
             if r.get("id") == "dr6_s14_kick_hit" and "hitloc" in r else None),
            ("total", lambda r: r.__setitem__(
                "total", r["total"] + 1)
             if r.get("id") == "live_ml_hit_torso_full" and "total" in r
             else None),
            ("rng_after", lambda r: r.__setitem__(
                "rng_after", [r["rng_after"][0] ^ 1, r["rng_after"][1],
                              r["rng_after"][2]])
             if r.get("id") == "dr5_s00_ml_hit" and "rng_after" in r else None),
            ("dr2b_hlroll", lambda r: r.__setitem__(
                "ax_hitloc_roll", 9 if r["ax_hitloc_roll"] != 9 else 10)
             if r.get("id") == "dr2b_s2_mgmech_hit" else None),
        ]
        neg_ok = 0
        for name, fn in controls:
            seen = [False]
            def pert(rr, fn=fn, seen=seen):
                if seen[0]:
                    return
                before = json.dumps(rr, sort_keys=True)
                fn(rr)
                if json.dumps(rr, sort_keys=True) != before:
                    seen[0] = True
            n_ok, _s, n_fail, _pr, _kn = evaluate(exe, records, pert)
            if not seen[0]:
                print("negative control SKIPPED (target missing): %s" % name)
                return 1
            if n_ok:
                print("negative control FAILED (not rejected): %s" % name)
                return 1
            neg_ok += 1
            first = n_fail[0] if n_fail else ("?", [])
            print("negative control OK (%s rejected: %s %s)" %
                  (name, first[0],
                   first[1][0][0] + " " + first[1][0][1]))
        print("LIVE SHOTS DIFF OK (%d/%d accounted; %d known-open note(s); "
              "%d negative control(s))" %
              (len(records), len(records), len(known), neg_ok))
        return 0
    finally:
        shutil.rmtree(build_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
