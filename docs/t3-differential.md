# T3 Combat Differential — Phase 1 design

> Status 2026-11-08 (design); **updated 2026-12-18:** RNG + rule slices are live;
> `combat_diff.py` is 209/209 (68 rule-level + 141 live-shot records) and
> `ai_diff.py` replays one live AI plan+round (`fixtures/runtime/ai_round_game5_v2.json`)
> with **0 known-open notes**. **Deterministic staging is solved:** the shipped
> record/replay engine is the universal key-wait, proven live (`[0x3938]=1` +
> a key script = full scripted play, mid-game). Emulator stopped/ports free.
> **Live-shot C routing (2026-12-18, `tools/playtest/live_shots_diff.py` + `live_shots_replay.c`):**
> all 141 live shot records in `shots-v1.json` are now routed through the C resolver
> (`battle_fire_shot_replay`, live Path B row mode, canonical `combat_weapons`, seed
> `rng_before`, recorded TN where present): **120 routed, 18 partial, 3 unroutable, 0 hard
> mismatches**; routed checks include exact C 2D6 to-hit sum == recorded `tn_roll`, exact
> hit/miss, kick override hitloc 4/4, ML damage totals 4/4, `rng_after` exact 125 /
> forward-residual 8 / mismatch 0; **4 explicit known-open notes** after immutable overlay
> `tools/playtest/corpus/shots-v1.normalize.json` (`067ad12`, pinned to corpus sha
> `e76efffb…`; 9 stale SRM2 `weapon_idx=28` records replay as canonical 29/0x1D, stale
> dmg/flag annotated, 2 torso totals interval-only witnesses, 2 dr2b legacy `hitloc_row`
> issues, 2 QLESS previous-trip `rng_before` records), 7 negative controls rejected (incl.
> overlay widx 29→28). Non-kick live hitloc remains row/link-dependent on unrecorded defender
> staging (111 records range-checked only).
> **Per-site draw ledger (2026-12-18, closed 2026-12-19, `BattleDrawLedger` +
> `tools/playtest/round_ledger.py`):** C ledger totals match live4 RNG fixture exactly for
> plan 0, round1 83, round2 34, round3 2, round4 4, rout 0/1/1/1, wrap 0 (raw `0BC0`
> advances; rejection draws counted). Per-shot all rounds exact: round1
> `[4,8,4,13,4,10,6,7,3,12,12]`, round2 `[9,12,13]`, round3 `[2]`, round4 `[4]`. The former
> round2 known-open (`C [8,13,13]` vs live `[9,12,13]`) was the post-shot `0800:48B7`
> ANM-entry raw draw at `1AE8:1AD6`: modeled in C (`battle_present_shot` /
> `BATTLE_DRAW_PRESENT_48B7`, `d1acfad`) under hit ∧ widx>=7 ∧ target visible `42F6!=0` ∧
> `[BP-0x24]!=0`; the next shot's die rejection (`0x77 &7=7`) realigns totals at shot3.
> 0 known-open; 4 negative controls rejected (including the old `[8,13,13]` signature).
> Live per-site addresses are not separable from 1C49 snapshots (aggregate/per-shot only).
> **Full-loop fixture 2026-12-18:** tracked
> `fixtures/runtime/full_loop_game5_v1.json` (127,085 B; raw live4 capture + 4554_hex:
> 196 events, plan + 4 rounds `1AE8`/`EXCRET` + wrap `0728`/`WRAPRET`, raw
> `32AE`/`3750`/`45B6`/`45CE`/`3920`/`396C`) with `tools/playtest/full_loop_diff.py`
> (`full_loop_replay.c` compiles against battle.c/combat.c). Current result:
> **FULL LOOP DIFF OK (strict)** — plan, all 4 rounds and wrap-up match live
> exactly (RNG, x/y/st, orders/target/paths/facing/396C/link45b6/unitrec/story/
> credits + `32AE`/`3750`/`45CE`/`4554`/`map_base` at every checkpoint) with **0 known-open notes** and **10 negative controls** rejected.
> v31 model fixes: `183B:0EC2` post-round rout RNG draw (`battle_post_round_rout`)
> and `1AE8:1E28` actor-only 396C clear. v33 wires `0800:0E4B` presentation
> (`battle_present_0e4b`) into executor movement/post-shot call sites with 17BB cursor
> centering/1ECE save-restore/18EF base; all `32AE`/`3750`/`45CE`/`4554` and
> `map_base` now gate strictly at every checkpoint. Remaining unmodeled: paint/sprite
> side effects (`240B`/`06C3`/324C/327C), `1AE8:1D0C` E48E room branch.

## Goal (Phase 1)

One scripted 3-round battle, fixed setup, scripted orders both sides (no AI).
Per-round JSON trace each side (unit pos/armor/hit-miss/kill + RNG state).
Comparator replays the original's draws from recorded pre-state and flags
divergences. Done = one battle traced end-to-end with draw counts aligned.

Non-goals: menus/shop/story draws, sound, graphics (AI-vs-AI plan+round is now covered by `tools/playtest/ai_diff.py` + `fixtures/runtime/ai_round_game5_v2.json`).

## Original RNG (verified static, `reko/gencode-combat`)

- Single source: `19FC:0BC0` — the ONLY byte roller. No `0x1021`, no LFSR, no
  INT 1Ah per-roll in any dumped caller (26 call sites, all funnel here).
- State: 3 bytes at `ES:0x4FC0` with `ES=0x3858` (main DS). **Correction 2026-11-08
  (was: "no other writer")**: a seed **writer exists in the shipped image** — the
  attract-demo path writes `[0x4FC0]=0x1325` and `[0x4FC2]=0x0090` right after
  `fread("DEMOFILE")` (see [`tools/staging-triggers.md`](tools/staging-triggers.md)).
  Normal play never takes that path, so for a normal-play session the state is
  still a pure function of draw count since boot; the old "no writer in either
  dump" was a **dump-coverage artifact** (the demo path never executed).
- Image default (file `0x3F170`): `04 03 02`. Live 2026-11-08: `91 b8 9b`.
- Step (order matters; `rcl/rcr` single-bit through CF):
  ```
  carry = (s0 >> 1) & 1; al = s0 >> 2
  s2 = rotl1(s2, carry); carry = old bit7(s2)
  s1 = rotl1(s1, carry); carry = old bit7(s1)
  carry = ~carry
  al = (al - s0_old - carry) & 0xFF
  c = al & 1; al >>= 1
  s0 = (s0_old >> 1) | (c << 7)
  return (s0 ^ s1) & 0xFF        # AH = 0
  ```
  Preserves BX/CX/DX/DI/SI (only AX + flags clobbered) — so caller leftovers
  (e.g. CX≈damage at 12C7 entry) survive RNG calls. This CONFIRMS the "regs are
  caller leftovers" verdict by mechanism.
- Single die `017D:19F3`: `0BC0(); v = AX & 7; if (v > 5) re-roll; return v+1`
  (rejection — rejected draws still advance state). Rebuild `RngDie` shape was
  already correct; only the byte source was wrong.
- 2D6 `017D:19DD`: die()+die(). Rebuild `Roll2D6` shape correct.

## Draw-order table (combat path, `1465:000C` region)

| Site | Call (verified address = the `lcall 19DD` / raw site; old doc labels pointed ≤5 B past) | Purpose (executed) | Rebuild counterpart |
|---|---|---|---|
| `1465:07D9` (doc said `07DE` = cmp after the call) | 19DD (2D6), 1×2D6 = 2+R raw | **TN CONFIRM, not build** (slice A draws 0, re-proven; reads TN, never writes `[BP-48]`); middle-slot path ONLY (slots 4–11/16+, three-way dispatch at `0743–0755` thresholds 4/`0x0C`/`0x10`; slots 0–3/12–15 `jmp 091D` over it). LT→`07E3` "Missed!" `0x3ECD` + zero hit/loop; GE→`084B` "Hit!" `0x3ED6` + damage loop. Same rule as `0A42` | ComputeTargetNumber + Roll2D6 |
| `1465:093F–098D` | link + 19DD + 2 tables | hitloc: `[BP-70]`=link (`2A0F:[BX+0x396C]`, `FF`→fallback `0x45B6`); row=`[0x2D11]`[link−[BP-96]]; **hitloc=`[0x2E40]`[row×11+2D6]** (roll 2..12 = 11 cols directly); `AX≥0x0C→−8` slot normalize. Call site proper `0971` (doc "0976" = inside) | RollHitLocation — ✅ VERIFIED exact port (2D6 + 11-wide rows; unicorn tables_bench 48/48) |
| `1465:0990–09EE` + `09D9` raw | mod-5 + raw 0BC0 (exactly 1 draw when taken, hook-counted; 0 otherwise) | gated on `[BP-72]==0x20` (kick ONLY; non-kick: 0 draws): mech-check, `idiv 5` quotient→`[0x3103]`, bit-3 pick `[0x2E43]`[0/8]→`[BP-96]` (override), link select slot<4 vs ≥4 | kick override — ✅ VERIFIED (draw_bench: 0/1 exact; X1/X2 compositions land exact) |
| `1465:09F1–0A0F` | — | **SI=`[BP-72]`×`0x11` (stride live+static ✓)**; dmg=`[SI+0x2EE3]`, flags/count=`[SI+0x2EE4]` (bit7=tested: set→destroyed-path, open) | GetWeaponDamage — ✅ VERIFIED per-record (A1: full 33-row image table) |
| `1465:0A12` gate (no dice) | `cmp byte [SI+0x2EE4],1; jna 0A42` — verified both stops | flag≤1→`0A42` (single shot, 0 cluster draws); flag>1→`0A1A` | cluster gate — ✅ VERIFIED |
| `1465:0A1A–0A3C` (`0A1A` proper; doc "0A1F" = `mov CX,7` after the call) | 19DD (2D6), 1×2D6 = 2+R raw | cluster (skipped if flag≤1): `7×2D6+flag` → shared table `[0x2E5E]` → hits; `[BP-124]`=hits×dmg | RollClusterHits — ✅ VERIFIED exact port |
| `1465:0BC2` | `sub ES:[BX-14556],CL` | **THE story-armor write (watchpoint-proven ×4 live 2026-11-08)**: BX=`0x7D`×slot+hitloc (hitloc = story offset `0x11..0x1B` directly), −14556≡+0xC724. CX=damage=record-byte0 (MG 2, SRM 2, ML 5). Text/stats skew: text name = stats[idx−1] (×3). DI = attacker combat X. WP arming order = armor order (bpN→idxN−1, proven live 2026-12-12: bp1→idx0 Left Arm, bp3→idx2 Left Leg, bp4→idx3 Head, bp7→idx6 Right Torso, bp8→idx7 Right Leg — each single-trip/single-delta coinciding). Partial slot layout: 0=Left Arm, 2=Left Leg, 3=Head, 6=Right Torso, 7=Right Leg | ApplyLocationDamage — target formula exact; add text-skew map (story writes are full record dmg) |
| `1465:085B–08FE` | per-shot loop (`[BP-52]`=count byte) | `sar` + halve/absorb fork present in ASM; **all live story writes are FULL record dmg (MG 2, ML 5, SRM2 2x1), so the halve path is scratch-side ([BP-124]/pre-slot scratch per Nov-08 REA) or on an unobserved gate — never on the story write** (corrected 2026-12-12; was misread as halve-if-armored) | ApplyLocationDamage — full-dmg story write; sar/halve trigger OPEN |
| `1465:0CD3` | 12C7 setup | 10-word frame order: `[BP-86],[BP-12],[BP-58],[BP-44],[BP-6],[BP-88],[BP-72],[BP-40],[BP-2]`+`DX:AX` | probe context decoded |
| flags | — | `[BP-86]`=hit(1)/miss(0), `[BP-44]`=bypass(structure-0 precheck), `[BP-58]`=kill (via `0EC0:0A35`, uncovered by dumps), `[BP-88]`=geometry copy of `[BP-96]`, `[BP-40]`=defender/`FFFF`, `[BP-2]`=counter | — |
| `1465:0A42–0A4F` (`0A42` proper; doc "0A47" inside) | 19DD (2D6), 1×2D6 = 2+R raw | **to-hit: 2D6 < TN → `0x3EDE` Missed**; TN = `[BP-92]`×2+4 (action×2+4 ✓ rebuild shape) + `>>3` term added at `092E`; kick (`[BP-72]`==`0x20`)→3 ✓, + table addends (`1B44` skill ×2; `[0x5654]` order-mode byte+1 = attacker movement 0/1/2/3; `[0x5656]:0x2D1A[target moved steps]` = target movement modifier) — A1: all five D2s ported with signed semantics | ComputeTargetNumber — ✅ VERIFIED (A1: 72 tn + 9 to-hit, zero D2) |
| `1465:1E52` tail (inside `1E46` proc; only 19DD in `1465:12C7..1F60`, zero raw 0BC0) | 19DD (2D6), 1×2D6 = 2+R raw, conditional | `1E46` fires ONLY via miss-path scratch (`0A99`) or middle-path scratch (`0839`); roll→`[BP-2]`; roll∈[5,9]→skip to epilogue (no-op), else body→`lcall 103B:27C9(0x7C,x,y)` marker append (`battle_marker_append`, 2a577ca v40; roll 5..9 no-op, no extra RNG). Both stops observed 62/62 | marker ring modeled; scratch-gate values not in corpus (tail-gate attribution OPEN) |
| `19BF` ×10 (sites `152B/154F/1561/1579/1591/1678/19FF/1A14/1C7A/1CA3`) | **none — exactly 0 draws** (hook-counted, both `[0x15C]` branches × 3 cue ids × 2 seeds) | sound cues on hit/miss/kill paths; proc = 2 far calls only | — verified no-dice |

Non-combat 0BC0 callers exist (017D system ×8 incl. die roller, c3 menu/BLD ×11,
0FAE ×1, 11B8 ×3) — encounter/elude/shop draws interleave BEFORE battle start.
Phase 1 controls this by snapshotting state AT battle start and scripting from
there; full-boot determinism is Phase 2.
**Known second stream (P2):** `BldInterpreter.RollD6` uses `GD.Randi()`, but the
original funnels BLD/menu draws through the same single `0BC0` state — rebuild
currently runs two independent streams. Route BLD through `CombatRng` in P2.

## Static data map (all segs live-verified; tables = `0x3858`)

- Hitloc row table `0x2D11`, hitloc table `0x2E40`, bit-3 table `0x2E43`,
  cluster table `0x2E5E` — **byte-identical in EXE image** (`file = 0x3A1B0+off`
  verified live-vs-file) → verifiable offline, zero heat.
- Weapon records `0x2EE3`, stride `0x11`, layout stats[6]+name[11]
  (byte0=dmg, byte1=count/flags; idx0=Knife, idx0x10=LargeLaser dmg 5,
  idx0x17=Flamer dmg 2) — **NOT in image** (file shows pointers there) →
  runtime-initialized, read live only. Weapon-source hunt open. Live
  name↔idx correlations (MedLaser/MG/SRM) now SUSPECT (idx0x10 reads
  LargeLaser; enemy text↔SI mapping needs re-pairing per round).
- **Full 33-record table captured live 2026-11-08** (see WIP mini-session):
  melee rows 00–0E all byte1=`0x81`, idx9 "SR Missile" `0x84`, idx0B
  "LaserPistl" dmg `0xFF` (empty-marker?), idx20 empty, Inferno/Kick clear.
- Cluster mechanism: single-shot iff byte1≤1 (LRM5 correctly skips);
  else hits=`[0x2E5E]`[byte1+7×2D6], total=hits×dmg. Decoded windows:
  SRM4 1..2, SRM6 1..4 (≠ tabletop 6 — original stands), LRM10 1..5,
  LRM15 3..10, LRM20 5..15. **SRM2 (base 8) anomaly: window reads 6..20 —
  impossible for a 2-rack; record possibly stale/unused. DO NOT "fix".**
  Needs live firing test (E3).
- Melee/odd branch: byte1 bit7 set → `0A05 jmp 0CD3` = straight to the 12C7
  call, bypassing ALL damage/to-hit/cluster computation. `0CD3` pushes the
  full 10-word frame: `[BP-86],[BP-12],[BP-58],[BP-44],[BP-6],[BP-88],`
  `[BP-72],[BP-40],[BP-2]` + `DX:AX` (+CS = 12 words ✓) — caller-frame
  Rosetta stone (local-by-local mapping now trivially next).
- Segments: tables/`0x5656`/`0x5652`/`0x5668`/`0x566A`/`0x566C` = `0x3858` (static);
  **correction (live 2026-11-08):** `0x5654`/`0x5662`/`0x5416`/`0x563C`/`0x5666`/`0x5648`/`0x5412` = `0x2A0F` (story/live; combat order/heat state zeros at field).
- TN formula (all shapes verified vs rebuild `ComputeTargetNumber`): base action×2+4, kick→3,
  + skill (`[0x5656]` table: `00 00 00 01 01 02 02 03 03 03 04 04 04…`, or `1B44`×2 for kick),
  + attacker movement mode (`[0x5654]:32C6` order byte0 +1: stationary 0/walk +1/run +2/jump +3), + target movement (`0x2D1A[target moved steps]` = 00 00 00 01 01 02 02 03 03 03 04 04 04), + target terrain/cover modifier (`[0x32AE]` signed: `>>3` mech targets 0-3/12-15, `>>1` non-mech; legacy field heat_vis; `1465:0924/0771`), + story (+2 on nonzero byte).
- Wrap-up callers (both in `11B8:000A` scan): per-unit restore `0728:0002` (verified spec in
  `combat-system.md` §25.6.13: enemy-armor pool `[0x393C]`-gated, min-need descending, Tech gates;
  NO rout-gate — rout restores too, presumably; E4 optional); crit path `0728:04F9` UNRECOVERED.
- E2: saves don't store RNG (no writer in dumps + load draws exactly 76; caveat: dumps = executed paths only).

- `[0x5648]` NEVER rewritten in either dump → story seg throughout; 08xx (`0x11`×idx−14814) target is NOT story-armor for any integer idx (watchpoint queued → answered below: 0BC2 is the armor write; 08xx target still open, ammo suspect).
- Post-victory wrap-up (0728 loop, live 2026-11-08): observed max armor restore (template `+0x56..+0x60`); exact pool/min-need + Tech-gate spec is in `combat-system.md` §25.6.13 (static 2026-12-17). Battle armor damage is TRANSIENT; scavenge text = the repair. Rout can pay (13cr observed). Enemy slots (4,5) zeroed.
- Nibble-masked `[BP-124]` entry (`& 0x0F` at 07A8) vs full-byte at 0A08: RESOLVED via text/stats skew — MG-enemy uses idx `0x17` (dmg byte0=2 ✓), ML-enemy uses idx `0x10` (dmg 5 ✓). damage=byte0 stands in all verified cases; `0x14` record (idx `0x16`) is simply not the fired record.
- `0EC0:0A35` (live disasm 2026-11-08; full decode 2026-12-17): kill cleanup — unit status `0x406A=0`, marker `0x393C=1`, `0x3800` 24×12 target-table scan equal-to-slot → `0xFF`, story byte0 saved to `0x323E[idx]` then set `0xFF` (idx=slot or slot−8 if ≥12), flags `0x4586/0x3986=0`, party primary/secondary unit unlink/pos copy, `0x37FE=0x0F`. No path-step write (the separate `0000:EAEE`/`1467:0D7E` routine zeroes the `40B4` per-unit path-step array; there is no combat fog grid).
- `0728:04F9` (recovered): max-status selector + visibility/path scan (crit path).
- Draw census (live disasm 2026-11-08, CORRECTED 2026-12-14 by executed Unicorn slices — old labels pointed ≤5 B past each call): per-shot draws ALL in `1465`, but on TWO disjoint paths, not one linear order — middle-slot path: `07D9` (TN-confirm 2D6, slots 4-11/16+ only; slots 0-3/12-15 `jmp 091D` over it) + conditional `1E46` tail; 091D path: `0971` (hitloc 2D6, always) → `09D9` raw (exactly 1, kick only) → `0A12` gate (flag≤1 skips cluster) → `0A1A` (cluster 2D6, flag>1 only) → `0A42` (to-hit 2D6, always) + conditional `1E46`-via-miss-scratch tail. Compositions land EXACT on corpus records: X1 solo-ML-hit-flag1 = `0971+0A42` (D=4); X2 ML+SRM2-1-hit-flag2 = `0971+0A42` + `0971+0A1A+0A42` (D=16). Each 19DD = 2 dice + R rejections (200-seed max 7 raw draws/site). `1000`: direct path zero dice (`4889–4C3F` = TN/messages/strings), **but** `521D→5847` (`5847 = 1465:12C7`, file `0x17547`) has one transitive RNG path: `1465:1AD6 → 0800:48B7` (`play_anm`, file `0x7D00` entry `0800:4900` unconditional 1 raw `0BC0` draw) under hit ∧ widx>=7 ∧ target visible ∧ `[BP-0x24]!=0`; plus outer post-return `1AE8:0D39`/`0D6E` each 1 raw draw, at most one per shot (neither fires in live4). `1E46` tail (`1E52`) is separate miss-path. `0728` (×4) + `0FAE` (×1) draws are wrap-up-phase. Open: `1E46` tail-gate scratch values (not in corpus → miss-round compositions keep a ±1×2D6 ambiguity); per-round sequencing ported (`battle_run_round_staged` v15 + `battle_run_round_exec_core`, v24–v26); `BattleDrawLedger` + `round_ledger.py` (2026-12-18; `present_48b7` added 2026-12-19) instrument the 1AE8 inline path (`hitloc/kick/cluster/tohit/tail/crit_roll/crit_die/crit_mark/path_a_pool/path_a_confirm/rout/wrap_scrap/present_48b7`), matching all round totals and per-shot sequences exactly including round2 `[9,12,13]` (0 known-open, 4 controls); `1AD6` ANM raw draw implemented (`d1acfad`), outer `0D39`/`0D6E` modeled by `battle_present_post_shot` (`dc9f9a2`, v37; 3986 setter/clear `2a577ca`), 42F6 stale-vs-fresh gate snapshot implemented (`2a577ca`, v35), `1E46` marker append implemented (`2a577ca`, v40), `D55E` staging still OPEN; live per-site addresses not separable from 1C49 snapshots.
- Heat EXACT: thresholds `8/0xD/0x11/0x18` on `[0x6E]` and `[0x66]` pools (= rebuild 8/13/17/24 ✓).
- Beam window: `12C7:1CDB–1D11`, class-invariant per call; shape id varies via `13D9`; E5 (per-shot shape log) + SRM streak count open.
- 08xx branches complete; halve does NOT reach story (0A08 resets full; 0BC2 writes full). 08xx = pre-slot scratch loop, purpose open.
- Caller-frame decode: 7 of 9 locals closed (open: `[BP-6]` beyond loop-flag, `[BP-58]` trigger conditions).

## Trace format v1 (per round)

```json
{"round":1,"rng_pre":"91b89b","rng_post":"…",
 "units":[{"slot":0,"x":..,"y":..,"armor":[..11..],"alive":true}],
 "rolls":{"to_hit":[..],"hitloc":[..],"crit":[..]},
 "msgs":["…Hit…","…Missed!…"]}
```

Sources: HTTP range reads (armor `0x2A0F0+0xC724+slot*0x7D+0x11`,
rng `0x38580+0x4FC0`), `03F5`/`12C7` probe log lines, screenshots.
`tools/playtest/t3_trace.py` implements snapshot + diff (manual drive in v1;
scripted orders = v2).

## Comparator v1

Input: pre-round rng state + scripted orders. Replay: run `CombatRng` draws in
rebuild order, compare vs recorded original post-state + outcomes. Divergence
classes: D1 draw-count mismatch (order bug), D2 value mismatch (algo bug),
D3 outcome mismatch with draws aligned (rules bug). D1 is expected first —
that IS the diagnostic.

**Implemented 2026-12-11: `tools/playtest/replay_corpus.py`** (DiD
replay_claim_chain pattern). `build` executes the shipped bytes under Unicorn
over a sweep grid and writes `tools/playtest/corpus/shots-v1.json` (209 records
= 68 rule-level records: rng/die/2D6/hitloc/kick/kick-gate/cluster with
`rng_before` + observed outputs + `rng_after` grounded to the binary hash in
`meta`, plus 141 live-battle shot records added through 2026-12-15). `check`
is mirror-only (no emulator, no heat): replays every record through the ported
rule transcription, compares ALL fields, prints DiD-style `agree N/M`
(`agree 209/209`; negative control verified: 2 corrupted records → 2 FAILs,
exit 1). The mirror is pinned by a stream-head self-test
(`04 8d 58 90 b0 28 f5 b8`). Live-battle shot records carry sparse fields and
`rng_before`/`rng_after`; `combat_diff.py check_shot` currently checks internal
consistency + RNG reachability only, not the C resolver.

## Rebuild fix checklist

1. ✅ New `CombatRng` (Godot-free): exact 0BC0 step, 3-byte state, image
   default `04 03 02`, `SetState` for harness. `CombatResolver` delegates.
   `RngDie`/`Roll2D6` keep shape (verified vs `19F3`/`19DD`).
2. Runner vectors from image seed: bytes `04 8d 58 90 …`, dice `5,6 / 1,1 …`.
3. ✅ CLOSED 2026-12-11: `RollHitLocation` = exact `0x2E40[row*11+2D6]` port
   (unicorn tables_bench H-slice 48/48, incl FF-fallback row path); bit-3 =
   kick-only `[0x2E43][RNG&8]` override (K-slice 24/24 + gate 2/2); mod-5 `09C0`
   quotient → `[0x3103]` verified same slice. Still open: `0971` geometry
   (`[BP-88]`, geometry copy).
4. ✅ CLOSED 2026-12-11: `19FE` = 2FDC's popped-and-restored far-return IP
   (`lcall 017D:19F9` returns to `19FE`) — caller leftover, not damage.
   Die path verified in DieEmu (CX = return IP after every 2FDC call);
   consistent with the 12C7 "regs are context" verdict (WIP 2026-11-08).

## Experiment queue (all closed or moved live — updated 2026-11-08)

- E1 (fresh-boot reseed): CLOSED for normal play. Image `04 03 02` at boot → #272 at title → #348 post-load. Never reseeded *on the normal path*; pure draw-count. Harness: seed image default or snapshot-and-continue. **Caveat 2026-11-08:** the demo/attract path *does* write the state (`0x1325/0x0090`), so "no writer exists" is false and RNG-injection is a legal, in-binary operation (we use exactly that to stage).
- E2 (save coverage): CLOSED static — saves do not store the 3 state bytes; GAME5 load consumes exactly 76 draws. Reload determinism therefore requires the post-load draw count, not a stored seed.
- E3 (per-round snapshots): tooling live-verified (`t3_trace.py`); needs scripted battle loop (v2). **Scripted input is now solved (2026-11-08):** set `[0x2A0F:0x3938]=1` + `[0x2A0F:0x39F8]=<index>` + write key codes at `0x2A0F:0x27B0`; the universal key-wait *is* the replay player (`173D:0259` → runtime `18BA:0259`), `kbhit` returns 1 while `[0x3938]≠0`, and all four side-effect branches are input-only. Proven live mid-game (25 script bytes consumed). Use this instead of RNG-clocking for staging; pad with `0x48` delays. See [`tools/staging-triggers.md`](tools/staging-triggers.md#the-replay-wrapper-is-the-universal-key-wait--proven-2026-11-08).
- E4 (rout-restore): open — damaged-then-rout battle: does wrap-up restore without victory?
- Wrap-up loop (`0728:00C7–018D`): pool = Σ enemy slots (12–15→story 4–7, `[0x393C]`-gated) remaining armor; per-loc-descending min(need,pool) to party 0–3; net = armor:=template on victory.

## Why Phase 1 got easier (2026-11-07/08 findings)

No-copy verdict → comparison points are plain story reads (no snapshot
reconstruction). 12C7 signature → probe columns are context; CX mirrors
damage; draw sites identified. Full 11-location armor map → damage assertions
are amount-exact.

## Weapon table (live `0x3858:0x2EE3`, stride `0x11`, stats[6]+name[11], 2026-11-08)

byte0=damage (verified 2/2/5 live), byte1=count/flags (`0x80`=skip mech-fire path),
byte5 nibble→heat accumulator. **Text/stats skew ×7+**: text name = stats[idx−1]
(MG 0x16↔0x17, SRM2 0x1C↔0x1D, ML 0x0F↔0x10, LL 0x10↔0x11 (dmg 8 ✓), PPC 0x11↔0x12 (10 ✓),
AC/2 0x12↔0x13 (2 ✓), AC/5 0x13↔0x14 (5 ✓), AC/10 0x14↔0x15 (10 ✓)). Rebuild `WeaponData`
damages match THROUGH the skew (all ✓); heats mostly 3 in binary vs varied rebuild (open);
kick special-cased (`[BP-72]`==`0x20`→empty record + TN 3 + mod-5 path; `0x1F` row name-only?);
melee byte0 (17–48) never fires (meaning open — price?); `0x0B` LaserPistl dmg `0xFF` = empty marker.

```
idx name         dmg flg b2 b3 b4 ht5
00 Knife         17 81  00 21 02 00
01 Sword         16 81  00 21 02 00
02 VibroBlade    34 81  00 21 02 00
03 Shortbow      48 81  00 21 02 00
04 Longbow       17 81  00 66 09 00
05 Crossbow      19 81  00 87 0D 00
06 Pistol        35 81  00 88 0E 00
07 Rifle         35 81  00 65 09 01
08 MachineGun    48 81  00 F0 1F 02
09 SR Missile    48 84  00 88 0B 02
0A Inferno        2 01  00 FF 28 03
0B LaserPistl   255 01  00 FF 28 03
0C LaserRifle    64 81  00 87 0D 01
0D Flamer        66 81  00 F6 2B 02
0E SmallLaser    32 81  00 65 07 01
0F Med Laser      3 01  01 43 0C 03
10 LargeLaser     5 01  03 87 1E 03
11 PPC            8 01  08 CB 30 03
12 AutoCann/2    10 01  3A ED 39 03
13 AutoCann/5     2 01  41 F0 4B 03
14 AutoCann10      5 01  31 ED 39 03
15 AutoCann20     10 01  03 CB 30 03
16 MachineGun    20 01  07 87 1E 03
17 Flamer         2 01  00 43 0C 03
18 LRMissile5     2 01  03 43 0C 03
19 LRMissil10     1 04  62 EF 42 03
1A LRMissil15     1 06  64 EF 42 03
1B LRMissil20     1 07  65 EF 42 03
1C SRMissile2     1 08  66 EF 42 03
1D SRMissile4     2 02  02 87 1E 03
1E SRMissile6     2 03  03 87 1E 03
1F Kick           2 05  04 87 1E 03
20 (empty)        0 01  00 21 02 04
```

## Firing visuals (beam/missiles — mechanism closed 2026-11-08)

`1000:5847`→`5528`→`542D`→`4739` chain (see combat-system §25.5); aim `19FC:1314` +
shape-select `19FC:13D9` (attrs→`1DE9:[0x272]/[0x273]`, shape→`[0x2C9]/[0x2CA]`);
rasterizer `19FC:0DF8` (display-list walk, fixed-point `shr DX,1`, `cmp DL,0x80` decision);
blitter `19FC:18EF` (13-row); buffer `19FC:1ECE`; pacer `18BA:06C3`. Beam/missiles =
shaped sprites stepped per frame (NOT line primitives); shape tables live-captured
(`1DE9:0x424` 48B + `1DE9:0x564` masks). Open: per-frame advance loop, class→shape map
(E5: log `[0x2C9]` per shot in a firing battle).


## Non-kick hitloc capture profile (111 records; audit 2026-12-19)

The 111 non-kick live-shot records with hitloc cannot be routed from existing fields
(`row = [2D11][link−dir]`, `hitloc = [2E40][row*11+roll]` has multiple unknowns).
Required extra fields per record (or `hitloc_ctx` object):
`target_slot` (`[BP-0x28]`), `weapon_map_396c = [0x563C]:[target+0x396C]`,
`link45b6 = [0x5666]:[target+0x45B6]` (fallback only if 396C==FF), `dir = [BP-0x60]`
(or attacker/target x/y), `ax_hitloc_roll` right after `19DD` (independent die check),
`hitloc`, `weapon_idx = [BP-0x72]`. Anchors: hitloc `19DD` call `1465:0971` = file
`0x16BF1` (runtime return addr `0x14FC6`); to-hit `1465:0A42` file `0x16CC2`; kick raw
`1465:09D9` file `0x16C59`; RNG `3858:4FC0` (file `0x1C7B0`); row table window
`DS:2D11−7` file `0x3CEC1`; hitloc table `DS:2E40` file `0x3CFF0`; seed `4FC0` file
`0x3F170` = `04 03 02`. Capture via Spice86/DOSBox exec breakpoint at `0x14FC6` reading
registers/stack/array cells, then validate `[2E40][row*11+roll] == hitloc`. Do not fit
row/link/dir from recorded hitloc.
