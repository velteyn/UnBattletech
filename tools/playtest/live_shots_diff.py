#!/usr/bin/env python3
"""Route the 141 live-shot corpus records through the C shot resolver.

Compiles tools/playtest/live_shots_replay.c against btech-c/src/battle.c +
combat.c and replays every kind=shot record from
tools/playtest/corpus/shots-v1.json as far as recorded metadata allows.

The corpus is a frozen witness: it is never rewritten.  Audit-resolved
metadata qualifications live in the required, sha-pinned overlay
tools/playtest/corpus/shots-v1.normalize.json (schema shots-normalize-v1),
keyed by record id.  The overlay is validated on every run (source sha pin,
known ids, canonical index range, no duplicate/conflicting entries) and
recorded corpus fields stay visible and unmodified.  Overlay uses:
canonical_weapon_idx (C replays the canonical stats record), stale_dmg_flag
(recorded dmg/flag describe an old text index; kept, not compared),
total_check=interval_only (recorded total is a witness from a wider RNG
interval; the interval and hit/damage fields are still verified),
hitloc_row provenance (derived/ambiguous rows are re-verified against the C
row table) and rng_before_kind=previous_trip (QLESS snapshot).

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
                Nine of these are SRM2 records whose recorded weapon_idx=28
                is the text index 0x1C; the overlay replays canonical[29]
                (0x1D, dmg2/cluster2).  One of them has stale recorded dmg/
                flag and two have interval-only totals; those qualifications
                are printed as OVERLAY lines, never hidden.
              - 3 dr2b records with no RNG snapshot: hitloc row table lookup
                and hit rule are checked via C table helpers; shot resolver
                RNG draws are unroutable without a seed.  Two have an invalid
                legacy hitloc_row (4 out of 0..3 range, or row/roll table
                mismatch vs recorded hitloc) reported as known-open; the
                overlay records the derived/ambiguous valid rows and replay
                re-verifies them against the C row table.  One (dr2b_s2)
                verifies exactly.
              - 2 QLESS records (dr6_s29_ml_miss, dr7_s18_ml_qless, overlay
                rng_before_kind=previous_trip) whose recorded rng_before is a
                previous-trip snapshot per corpus docs, so C cannot derive
                the shot's 2D6 from it; recorded tn_roll/tn/hit
                self-consistency is checked and the exact derivation
                mismatch is printed known-open.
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
import copy
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
CORPUS = os.path.join(ROOT, "tools", "playtest", "corpus", "shots-v1.json")
OVERLAY = os.path.join(ROOT, "tools", "playtest", "corpus",
                       "shots-v1.normalize.json")
SRC = os.path.join(ROOT, "btech-c", "src")
HELPER = os.path.join(ROOT, "tools", "playtest", "live_shots_replay.c")
TMPBASE = "/tmp/opencode"

# The corpus is a frozen witness and is never rewritten.  Audit-resolved
# metadata qualifications (canonical weapon record for text-index records,
# stale recorded fields, interval-only totals, legacy hitloc-row provenance,
# previous-trip rng_before snapshots) live in the immutable overlay
# shots-v1.normalize.json, keyed by record id and pinned to the corpus sha.
OVERLAY_SCHEMA = "shots-normalize-v1"
ENTRY_FIELDS = {
    "canonical_weapon_idx", "stale_dmg_flag", "total_check",
    "hitloc_row_invalid", "derived_hitloc_row", "hitloc_row_ambiguous",
    "rng_before_kind", "reason",
}


class OverlayError(Exception):
    pass


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _no_dup_keys(pairs):
    d = {}
    for k, v in pairs:
        if k in d:
            raise ValueError("duplicate JSON key %r" % k)
        d[k] = v
    return d


def validate_overlay(doc, records, corpus_sha):
    """Validate a parsed overlay against the loaded corpus records."""
    if doc.get("schema") != OVERLAY_SCHEMA:
        raise OverlayError("overlay schema %r != %s" %
                           (doc.get("schema"), OVERLAY_SCHEMA))
    src = doc.get("source_corpus") or {}
    pin = src.get("sha256")
    if not isinstance(pin, str) or len(pin) != 64:
        raise OverlayError("overlay source_corpus.sha256 missing/invalid")
    if pin != corpus_sha:
        raise OverlayError("overlay source pin %s != corpus sha256 %s" %
                           (pin, corpus_sha))
    if not str(doc.get("description", "")).strip():
        raise OverlayError("overlay description missing")
    entries = doc.get("records")
    if not isinstance(entries, dict) or not entries:
        raise OverlayError("overlay records must be a non-empty object")
    by_id = {r.get("id"): r for r in records if r.get("id")}
    for rid, ent in entries.items():
        if rid not in by_id:
            raise OverlayError("overlay id %r not in corpus shot records" %
                               rid)
        if not isinstance(ent, dict):
            raise OverlayError("%s: entry must be an object" % rid)
        bad = set(ent) - ENTRY_FIELDS
        if bad:
            raise OverlayError("%s: unknown field(s) %s" % (rid, sorted(bad)))
        if not str(ent.get("reason", "")).strip():
            raise OverlayError("%s: reason missing" % rid)
        if not set(ent) - {"reason"}:
            raise OverlayError("%s: no annotation besides reason" % rid)
        rec = by_id[rid]
        if "canonical_weapon_idx" in ent:
            v = ent["canonical_weapon_idx"]
            if (isinstance(v, bool) or not isinstance(v, int) or
                    not 0 <= v <= 32):
                raise OverlayError("%s: canonical_weapon_idx %r out of 0..32" %
                                   (rid, v))
        if "stale_dmg_flag" in ent:
            s = ent["stale_dmg_flag"]
            if not isinstance(s, dict) or set(s) != {"recorded", "canonical"}:
                raise OverlayError(
                    "%s: stale_dmg_flag needs recorded+canonical" % rid)
            for part in ("recorded", "canonical"):
                p = s[part]
                if not isinstance(p, dict) or set(p) != {"dmg", "flag"}:
                    raise OverlayError("%s: stale_dmg_flag.%s needs dmg+flag" %
                                       (rid, part))
                for k in ("dmg", "flag"):
                    if isinstance(p[k], bool) or not isinstance(p[k], int):
                        raise OverlayError("%s: stale_dmg_flag.%s.%s not int" %
                                           (rid, part, k))
            if (s["recorded"]["dmg"] != rec.get("dmg") or
                    s["recorded"]["flag"] != rec.get("flag")):
                raise OverlayError("%s: stale recorded dmg/flag %s != corpus "
                                   "%s/%s" % (rid, s["recorded"],
                                              rec.get("dmg"), rec.get("flag")))
            if "canonical_weapon_idx" not in ent:
                raise OverlayError(
                    "%s: stale_dmg_flag needs canonical_weapon_idx" % rid)
        if "total_check" in ent:
            if ent["total_check"] != "interval_only":
                raise OverlayError("%s: total_check %r unsupported" %
                                   (rid, ent["total_check"]))
            if "total" not in rec:
                raise OverlayError("%s: total_check but corpus has no total" %
                                   rid)
        if "hitloc_row_invalid" in ent:
            if ent["hitloc_row_invalid"] is not True:
                raise OverlayError("%s: hitloc_row_invalid must be true" % rid)
            if "derived_hitloc_row" not in ent:
                raise OverlayError("%s: hitloc_row_invalid without "
                                   "derived_hitloc_row" % rid)
        if "hitloc_row_invalid" in ent and "hitloc_row_ambiguous" in ent:
            raise OverlayError("%s: hitloc row marked both invalid and "
                               "ambiguous" % rid)
        for key in ("derived_hitloc_row", "hitloc_row_ambiguous"):
            if key in ent:
                rows = ent[key]
                if (not isinstance(rows, list) or not rows or
                        len(set(rows)) != len(rows) or
                        any(isinstance(x, bool) or not isinstance(x, int) or
                            not 0 <= x <= 3 for x in rows)):
                    raise OverlayError("%s: %s must be unique ints 0..3" %
                                       (rid, key))
                if "hitloc_row" not in rec or "ax_hitloc_roll" not in rec:
                    raise OverlayError("%s: %s but corpus has no row/roll" %
                                       (rid, key))
        if "rng_before_kind" in ent:
            if ent["rng_before_kind"] != "previous_trip":
                raise OverlayError("%s: rng_before_kind %r unsupported" %
                                   (rid, ent["rng_before_kind"]))
            if "rng_before" not in rec:
                raise OverlayError("%s: rng_before_kind but corpus has no "
                                   "rng_before" % rid)


def load_overlay(path, records, corpus_path=CORPUS):
    if not os.path.isfile(path):
        raise OverlayError("required overlay missing: %s" % path)
    with open(path, "rb") as f:
        raw = f.read()
    try:
        doc = json.loads(raw.decode("utf-8"), object_pairs_hook=_no_dup_keys)
    except (ValueError, UnicodeDecodeError) as exc:
        raise OverlayError("overlay %s is not valid JSON: %s" % (path, exc))
    validate_overlay(doc, records, sha256_file(corpus_path))
    return doc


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
           os.path.join(SRC, "combat.c"), os.path.join(SRC, "story.c")]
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


def route(exe, r, ov=None):
    """Return (cls, probs, note, info).  ov is this record's overlay entry."""
    ov = ov or {}
    rid = r.get("id", "?")
    probs = []
    notes = []
    info = {}
    has_rng = "rng_before" in r and "rng_after" in r
    has_widx = "weapon_idx" in r and r["weapon_idx"] is not None
    has_tn = "tn" in r and r["tn"] is not None
    # Overlay metadata: the corpus bytes are never modified.  eff_widx is
    # only the stats-table record handed to the C resolver.
    eff_widx = ov.get("canonical_weapon_idx", r.get("weapon_idx"))
    stale = ov.get("stale_dmg_flag")
    interval_only = ov.get("total_check") == "interval_only"
    derived_rows = ov.get("derived_hitloc_row")
    ambiguous_rows = ov.get("hitloc_row_ambiguous")
    prev_trip = ov.get("rng_before_kind") == "previous_trip"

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
            # Overlay row provenance is verified against the C row table:
            # every claimed row must reproduce the recorded hitloc, and an
            # ambiguity claim must be exactly the set of rows that do.
            if derived_rows:
                got = []
                for row in derived_rows:
                    o2 = run_helper(exe, [
                        "explicit", "row=%d" % row,
                        "hlroll=%d" % r["ax_hitloc_roll"],
                        "tn=%d" % r["tn"],
                        "toroll=%d" % r["ax_tohit_roll"]])
                    if int(o2["c_table_hitloc"]) == r["hitloc"]:
                        got.append(row)
                if got != list(derived_rows):
                    probs.append(("D2", "overlay derived_hitloc_row %s does "
                                        "not reproduce recorded hitloc %#x "
                                        "(matching rows: %s)" %
                                  (derived_rows, r["hitloc"], got)))
            if ambiguous_rows:
                matching = []
                for row in range(4):
                    o2 = run_helper(exe, [
                        "explicit", "row=%d" % row,
                        "hlroll=%d" % r["ax_hitloc_roll"],
                        "tn=%d" % r["tn"],
                        "toroll=%d" % r["ax_tohit_roll"]])
                    if int(o2["c_table_hitloc"]) == r["hitloc"]:
                        matching.append(row)
                if matching != list(ambiguous_rows):
                    probs.append(("D2", "overlay hitloc_row_ambiguous %s != "
                                        "rows reproducing recorded hitloc "
                                        "%#x (%s)" %
                                  (ambiguous_rows, r["hitloc"], matching)))
            if c_hl != r["hitloc"]:
                if (derived_rows or ambiguous_rows or
                        r["hitloc_row"] > 3 or rid == "dr2b_s3_mgmech_miss"):
                    extra = ""
                    if derived_rows:
                        extra = ("; overlay: recorded row %d is invalid, "
                                 "row(s) %s reproduce recorded hitloc" %
                                 (r["hitloc_row"], derived_rows))
                    elif ambiguous_rows:
                        extra = ("; overlay: recorded row %d is ambiguous, "
                                 "row(s) %s reproduce recorded hitloc" %
                                 (r["hitloc_row"], ambiguous_rows))
                    notes.append(
                        "known-open legacy hitloc_row=%d field: C row/roll "
                        "table lookup gives %#x vs recorded hitloc %#x (row "
                        "values must be 0..3; observed hitloc is consistent "
                        "with a valid row for roll %d%s)" %
                        (r["hitloc_row"], c_hl, r["hitloc"],
                         r["ax_hitloc_roll"], extra))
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

    # Seed + weapon index available: invoke C shot resolver with the
    # overlay's canonical stats record (recorded weapon_idx stays in the
    # corpus and in the miss/hit messages).
    tn_mode = "recorded" if has_tn else "synthetic"
    args = ["replay", "seed=%d,%d,%d" % tuple(r["rng_before"]),
            "widx=%d" % eff_widx, "hit=%d" % (1 if r["hit"] else 0)]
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

    is_qless = prev_trip or ("qless" in rid.lower()) or \
        ("QLESS" in r.get("note", ""))

    # Canonical weapon record vs recorded dmg/flag metadata (when present).
    # A stale_dmg_flag overlay entry marks recorded fields that describe the
    # old text index; they stay visible but are not compared.  The marker
    # itself is verified against the corpus and the C canonical record.
    if "dmg" in r or "flag" in r:
        w_dmg = int(out["c_w_dmg"])
        w_flags = int(out["c_w_flags"], 16)
        if stale:
            rec = stale["recorded"]
            can = stale["canonical"]
            if ((("dmg" in r) and rec["dmg"] != r["dmg"]) or
                    (("flag" in r) and rec["flag"] != r["flag"])):
                probs.append(("D2", "overlay stale_dmg_flag recorded %s does "
                                    "not match corpus dmg=%s flag=%s" %
                              (rec, r.get("dmg"), r.get("flag"))))
            if (can["dmg"] != w_dmg or
                    (can["flag"] & 0x7F) != (w_flags & 0x7F)):
                probs.append(("D2", "overlay stale_dmg_flag canonical %s does "
                                    "not match C[%d] dmg=%d flags=%#x" %
                              (can, eff_widx, w_dmg, w_flags)))
            info.setdefault("overlay_note", []).append(
                "recorded dmg=%s flag=%s are stale corpus metadata (kept "
                "visible, not compared); canonical[%d] dmg=%d cluster=%d" %
                (r.get("dmg"), r.get("flag"), eff_widx, w_dmg,
                 w_flags & 0x7F))
        else:
            mism = []
            if "dmg" in r and w_dmg != r["dmg"]:
                mism.append("recorded dmg %d != canonical[%d] dmg %d" %
                            (r["dmg"], eff_widx, w_dmg))
            if "flag" in r and (w_flags & 0x7F) != (r["flag"] & 0x7F):
                mism.append("recorded flag %d != canonical[%d] cluster %d" %
                            (r["flag"], eff_widx, w_flags & 0x7F))
            if mism:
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
                    "known-open QLESS rng_before metadata%s: rng_before is a "
                    "previous-trip snapshot (docs combat-system dr6/dr7), so "
                    "C cannot derive this shot's 2D6 from it (C 2D6 sum %d vs "
                    "recorded tn_roll %d); recorded tn_roll/tn/hit self-"
                    "consistent" % (" (overlay rng_before_kind=previous_trip)"
                                    if prev_trip else "", c_dtn, roll_sum))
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

    # Cluster/damage total (recorded dmg/flag/total records).  With an
    # interval_only overlay entry the recorded total is a witness from the
    # wider round interval: it is kept and reported, but only accepted when
    # the RNG interval really is wider than this single-shot resolution.
    if "total" in r and r.get("hit"):
        if c_dmg != r["total"]:
            if interval_only:
                info["total_interval_only"] = {"recorded": r["total"],
                                               "c_start": c_dmg}
            else:
                probs.append(("D2", "C shot damage total %d != recorded total "
                                    "%d" % (c_dmg, r["total"])))
        elif interval_only:
            info["total_interval_only"] = {"recorded": r["total"],
                                           "c_start": c_dmg, "exact": True}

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

    # Interval-only totals: an exact RNG interval leaves nothing
    # unattributed, so a differing recorded total would be a real mismatch.
    tio = info.get("total_interval_only")
    if tio and not tio.get("exact"):
        if not str(info.get("rng_match", "")).startswith("forward"):
            probs.append(("D2", "overlay total interval-only but the RNG "
                                "interval is %s (not a wider forward "
                                "interval) and C damage %d != recorded total "
                                "%d" % (info.get("rng_match"), tio["c_start"],
                                        tio["recorded"])))
        elif tio["c_start"] > tio["recorded"]:
            probs.append(("D2", "overlay total interval-only but C interval "
                                "start damage %d already exceeds recorded "
                                "total %d" % (tio["c_start"],
                                              tio["recorded"])))
        else:
            info.setdefault("overlay_note", []).append(
                "recorded total %d kept as witness only (overlay "
                "interval-only): C interval start damage %d, rng_after %s" %
                (tio["recorded"], tio["c_start"], info.get("rng_match")))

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


def evaluate(exe, records, perturb=None, overlay=None):
    """Route all records; perturb is optional callable(record)->None for
    negative controls and overlay overrides the per-id metadata map.
    Returns (ok, stats, failures, per_record, known)."""
    stats = {"routed": 0, "partial": 0, "unroutable": 0}
    failures = []
    known = []
    per_record = {}
    overlay = overlay or {}
    for idx, r in enumerate(records):
        rr = json.loads(json.dumps(r))
        if perturb:
            perturb(rr)
        try:
            cls, probs, note, info = route(exe, rr,
                                           overlay.get(rr.get("id"), {}))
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


def overlay_guard_checks(doc, records, corpus_sha, corpus_path):
    """Exercise overlay rejection paths (not counted as replay controls)."""
    def rejects(fn):
        try:
            fn()
        except (OverlayError, ValueError):
            return True
        return False

    def missing_file():
        load_overlay(os.path.join(TMPBASE, "no-such-overlay.json"),
                     records, corpus_path)

    def pin_mismatch():
        bad = copy.deepcopy(doc)
        bad["source_corpus"]["sha256"] = "0" * 64
        validate_overlay(bad, records, corpus_sha)

    def unknown_id():
        bad = copy.deepcopy(doc)
        bad["records"]["no_such_record_id"] = {
            "rng_before_kind": "previous_trip", "reason": "guard check"}
        validate_overlay(bad, records, corpus_sha)

    def duplicate_id():
        raw = json.dumps(doc).replace(
            '"records": {', '"records": {"live_srm2_miss_r1": {}, ', 1)
        json.loads(raw, object_pairs_hook=_no_dup_keys)

    def bad_index():
        bad = copy.deepcopy(doc)
        next(iter(bad["records"].values()))["canonical_weapon_idx"] = 33
        validate_overlay(bad, records, corpus_sha)

    checks = [("missing_file", missing_file), ("pin_mismatch", pin_mismatch),
              ("unknown_id", unknown_id), ("duplicate_id", duplicate_id),
              ("canonical_idx_range", bad_index)]
    return [(name, rejects(fn)) for name, fn in checks]


def main(argv):
    path = argv[1] if len(argv) > 1 and not argv[1].startswith("-") else CORPUS
    os.makedirs(TMPBASE, exist_ok=True)
    with open(path) as f:
        doc = json.load(f)
    records = [r for r in doc["records"] if r.get("kind") == "shot"]
    corpus_sha = sha256_file(path)
    try:
        overlay_doc = load_overlay(OVERLAY, records, corpus_path=path)
    except OverlayError as exc:
        print("LIVE SHOTS DIFF FAIL: overlay: %s" % exc)
        return 1
    overlay = overlay_doc["records"]
    build_dir = tempfile.mkdtemp(prefix="live_shots_build_", dir=TMPBASE)
    try:
        exe = compile_helper(build_dir)
        ok, stats, failures, per_record, known = evaluate(
            exe, records, overlay=overlay)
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
        ov_counts = [
            ("canonical_weapon_idx", sum(
                1 for e in overlay.values() if "canonical_weapon_idx" in e)),
            ("stale_dmg_flag", sum(
                1 for e in overlay.values() if "stale_dmg_flag" in e)),
            ("total_interval_only", sum(
                1 for e in overlay.values()
                if e.get("total_check") == "interval_only")),
            ("hitloc_row", sum(
                1 for e in overlay.values()
                if "derived_hitloc_row" in e or
                "hitloc_row_ambiguous" in e or "hitloc_row_invalid" in e)),
            ("rng_before_kind", sum(
                1 for e in overlay.values() if "rng_before_kind" in e)),
        ]
        print("overlay applied: %d record(s) from %s (pin %s): %s" %
              (len(overlay), os.path.basename(OVERLAY), corpus_sha[:16],
               " ".join("%s=%d" % kv for kv in ov_counts)))
        for rid, (_c, _p, _n, i) in per_record.items():
            for msg in i.get("overlay_note", []):
                print("OVERLAY %s: %s" % (rid, msg))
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
        # targeted clean records (never on a known-open-annotated record),
        # plus one overlay control: the canonical SRM2 record must not be
        # silently interchangeable with the stale text index.
        controls = [
            ("tn_roll", lambda r: r.__setitem__(
                "tn_roll", [r["tn_roll"][0] % 12 + 1])
             if r.get("id") == "dr5_s00_ml_hit" and "tn_roll" in r else None,
             None),
            ("hit", lambda r: r.__setitem__("hit", not r["hit"])
             if r.get("id") == "dr5_s00_ml_hit" and "hit" in r else None,
             None),
            ("kick_hitloc", lambda r: r.__setitem__(
                "hitloc", 0x11 + ((r["hitloc"] - 0x11 + 1) % 11))
             if r.get("id") == "dr6_s14_kick_hit" and "hitloc" in r else None,
             None),
            ("total", lambda r: r.__setitem__(
                "total", r["total"] + 1)
             if r.get("id") == "live_ml_hit_torso_full" and "total" in r
             else None, None),
            ("rng_after", lambda r: r.__setitem__(
                "rng_after", [r["rng_after"][0] ^ 1, r["rng_after"][1],
                              r["rng_after"][2]])
             if r.get("id") == "dr5_s00_ml_hit" and "rng_after" in r else None,
             None),
            ("dr2b_hlroll", lambda r: r.__setitem__(
                "ax_hitloc_roll", 9 if r["ax_hitloc_roll"] != 9 else 10)
             if r.get("id") == "dr2b_s2_mgmech_hit" else None, None),
            ("overlay_widx", None,
             lambda ov: ov["live_srm2_hit_torso_2"].__setitem__(
                 "canonical_weapon_idx", 28)),
        ]
        neg_ok = 0
        for name, fn, ofn in controls:
            ov2 = copy.deepcopy(overlay)
            changed = False
            if ofn:
                before = json.dumps(ov2, sort_keys=True)
                ofn(ov2)
                changed = json.dumps(ov2, sort_keys=True) != before
            seen = [changed]
            def pert(rr, fn=fn, seen=seen):
                if fn is None or seen[0]:
                    return
                before = json.dumps(rr, sort_keys=True)
                fn(rr)
                if json.dumps(rr, sort_keys=True) != before:
                    seen[0] = True
            n_ok, _s, n_fail, _pr, _kn = evaluate(exe, records, pert, ov2)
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
        guards = overlay_guard_checks(overlay_doc, records, corpus_sha, path)
        guard_bad = [n for n, gok in guards if not gok]
        if guard_bad:
            print("overlay guard FAILED (not rejected): %s" %
                  ", ".join(guard_bad))
            return 1
        print("overlay guard OK (%s rejected)" %
              ", ".join(n for n, _g in guards))
        print("LIVE SHOTS DIFF OK (%d/%d accounted; %d known-open note(s); "
              "%d negative control(s))" %
              (len(records), len(records), len(known), neg_ok))
        return 0
    finally:
        shutil.rmtree(build_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
