# btech-c Replication Plan — from verified core to full reconstruction

> **Honesty rule (binding, inherited from `docs/rebuild/roadmap.md`).** A step
> is done only with a verification artifact: Unicorn-vs-C `agree N/M`, a
> byte/pixel diff, or a green differential run. "Code written" ≠ "done".
> Anything inferred is marked **inferred**; anything unknown is **open**.
> D-class divergences are surfaced, never fitted.

Companion docs: [`README.md`](README.md) (rings + gates), `docs/techniques.md`
§7 (differential method), `docs/t3-differential.md` (combat static map),
`docs/rebuild/roadmap.md` (Godot track — this plan is the **C track**).

## 0. State of the union (2026-12-12, all gated)

| Ring / asset | State | Gate artifact |
|---|---|---|
| Rings 0–3 (loop, timer/economy, RLE, border dispatch, 1CB8, 24D7, 0163 XLAT) | done | `--selftest` green incl. live vectors + perturbations |
| `tools/playtest/corpus/shots-v1.json` | 209 records | `replay_corpus.py check` + `combat_diff.py` green (209/209), negative controls green |
| Ring 5 combat (DG order + 0x80 exit + tail/kick + target-class dispatch; v3 transfer loop/crit hooks/Path A pre-roll pool + flags&0x7F repeated infantry passes; dr1 round replays exact, 17 draws) | done 2026-12-14; v3 model 2026-12-16 | `./build/btech-c --selftest` green (V1-V10 + perturbations) + `replay_corpus`/`combat_diff` 209/209 |
| Ring 5c combat model v3 (open items) | partial: AI C2, wrap-up pool A7, per-round sequencing, tail scratch/`tn_scratch` sources, heat wLoc06 extra source; MaxStructure loaded + victory structure restore scaffolded; crit `0FAE:11AB` handler modeled; heat gen + dissipation modeled with staged inputs; A4 halve static audit scratch-only | marked OPEN in `README.md` + `src/battle.h`; no fitting to corpus |
| Ring 5a combat core (rng/die/2d6/hitloc/kick/cluster/damage/TN/weapons+skew) | done | `--shot` CLI + `combat_diff.py` 72/72 |
| Open T3 items (carried, not blocking) | halve trigger (sar/08xx scratch-side hypothesis); draw-order pinning; slot-swap timing; phantom hits D3; E5 per-shot refuted→per-battle | recorded in corpus notes + `docs/WIP.md` |

## 1. Strategy: slices, not systems

Every work order below follows the same shape (proven 3×: Rings 2, 3, 5a):

1. **Slice the original** — one routine/loop, entry pinned by byte signature
   (never label arithmetic alone).
2. **Unicorn bench** — execute shipped bytes over a sweep grid
   (`tools/unicorn/<area>_bench.py`, venv `venv-bt` pattern), record
   inputs→outputs+rng into the corpus.
3. **C mirror** — transliterate into `btech-c/src/` (library only, no loop
   wiring), same naming/provenance conventions.
4. **Confront** — `combat_diff.py` (or per-area `*_diff.py`) replays corpus
   records through `--shot`-style CLI args; gate is `agree N/M` + green
   selftest + independent perturbation.
5. **Triage** — divergences classified D1 (draw-count/order), D2 (value/table),
   D3 (outcome with draws aligned). Surfaced, never fitted.

Brief a fresh builder per work order; verify before accept (clean
`-Wall -Wextra` build, green selftest, independent spot-checks + perturbation,
diff read for scope creep); fix docs first whenever a D-class item
contradicts them.

## 2. Phase A — combat testbenches (Unicorn slices vs C)

In rough dependency order. Entry points are file offsets into `UNBTECH.exe`
unless noted (all previously pinned; re-verify by signature).

| # | Slice | Entry | Confronts / decides |
|---|---|---|---|
| A1 | To-hit full path + TN addends | `1465:07DE` (2D6), TN `1465:0A42` region; tables `[0x5656]` (file `0x3A1B0+0x5656`), `[0x5654]` (story), `[0x32AE]>>3`, story+2 | Isolates each TN term with tables as data files; closes "TN shape vs sources" |
| A2 | Hitloc all rows + FF fallback + kick override + mod-5/quotient | `1465:093F-098D` (row `[0x2D11]`, table `[0x2E40]`), `0990-09EE` (`idiv 5`→`[0x3103]`, `[0x2E43][0/8]`), kick gate `[BP-72]==0x20` | Full 4×11 + fallback path + kick-only override; quotient register captured |
| A3 | Cluster, all flags | `1465:0A1F` (`7*2D6+flag` → `[0x2E5E]`), flag≤1 single-hit path | Flag-2..8 windows incl. SRM2 `{6,6,9,12,12,12,12,16,16,20,20}`; SRM2 live 7×1 as gate record |
| A4 | Damage write + halve hunt | `1465:0BC2` (`sub ES:[BX-14556],CL`, BX=`0x7D`*slot+hitloc); `085B-08FE` loop + 08xx fork | **2026-12-17 static audit (done):** the 08xx halve/absorb fork writes only the 16×0x11 pilot/infantry records (`0xC614+0x11*idx+0x0E/+0x0F`, max 0xC723 < story base 0xC724) and exits to `0CD3`; story writes `0BC2`/`0C59` always use the full `[BP-124]` pool. No reachable halved story write found (listing gap 07EB-084A + live watchpoint sweep optional). |
| A5 | Crit path | 2D6≥8 gate, aux effect (`aux[7]` 4→0 observed), `0x0D` handling | Separates crit damage from base damage (the srm_crit round conflated them) |
| A6 | Kill cleanup | `0EC0:0A35` (fog→0, destroyed=1, roster `0xFF` scan, `0x2A0F:0x3800` 0x18×12) | Roster/marker writes byte-exact |
| A7 | Wrap-up loop | `0728:00C7-018D` (pool = Σ enemy slots 12–15→story 4–7 gated `[0x393C]`; per-location-descending min(need,pool); victory template restore vs elude-skip) | E4's elude finding becomes a gate (restore iff victory) |
| A8 | Post-fire message path | `1000:521D→5847` (miss `DS:0x3EDE`, hit `0x3EE7`, kill `0x41FC`, 11-arg call, weapon-class cue dispatch) | Message + cue dispatch byte-exact |
| A9 | TN end-to-end | full `000C` draw census (`07DE→0976→09D9(raw)→0A1F→0A47` + 12C7 tail `19DD` at `1E52`) | **Pins the draw order** — the single most valuable artifact: turns every live round into exact dice |

Gate A: `combat_diff.py agree` on all new records + draw-order census documented (even if partially open, enumerate which sites are proven).

## 3. Phase B — visual rendering compares

Method (new harness `tools/playtest/render_diff.py`, stdlib + existing shots):
stage a scene in the emulator → dump the composition chain (render-seg
`0x244B` staging, `0xAC00` 1bpp plane, `0xA000` commit, B800 CGA path) + take
a screenshot → render the same scene in C (headless PPM, EGA palette) →
byte-compare buffers, perceptual-compare frames.

- **B0 harness first** (it pays off across all rings): scene staging scripts
  (title / map tile / building interior / combat map), dump helpers, compare
  with tolerance policy — chunky buffers byte-exact; screenshots EGA-exact
  colors, fuzzy only for blink/animation phases.
- Scenes in dependency order: (1) text screen (quiz/protection — simplest,
  exercises font path `1E56:03F5`), (2) title art, (3) world map + border
  strip + panel, (4) building interior + ANM frame (`1000:AC12`, O0–O16
  counts pinned: 19,15,30,13,14,9,32,7,4,13,6,7,12,4,10,7,8), (5) combat map
  + units + beams/missiles, (6) shops/UI overlays.
- Constraints discovered the hard way, baked in: adapter-4 boot for Mode
  13h captures (`shot_png.py` is Mode-13h-only); CGA paths need `w4FBA=0`
  boots (0163 precedent); per-frame vs commit-time artifacts distinguished
  (corruption-test pattern).
- Gate B: each scene diff-empty (or explicitly explained deltas).

## 4. Phase C — game-system loops (all aspects)

Each is a Ring-sized work order (Unicorn slice where logic-heavy, staged
live runs where stateful, corpus records always):

- **C1 spawner/encounters** (`0728:0F10+`): template table
  (`0x3858:0x2DF8` → seg `0x2965` templates), %3 pick, slot fill, dialog
  counts vs roster. Closes the natural-vs-implanted question formally.
- **C2 AI** (targeting by story offsets `0x33-0x55`, action by distance,
  weapon pick w/ ammo check) + **movement** (approach, collision, fog
  clearing) — scripted tactical scenarios, pre/post grid snapshots.
- **C3 economy ticks**: allowance (`+15`/5 min, holdings vs `0x32`-init),
  `D374/D378/D37C` table, day-cycle/sleep, shop buy/sell/repair/hospital
  (price tables verified), ComStar market (NOT the old 0x2A/0x2B
  attribution — see `docs/economy.md`).
- **C4 BLD interpreter core** (Ring 4 proper): `0FDC_01C0` + `F9`
  jump tables + all 26 files replayed headless with text-output compare.
  Unlocks scripted everything (menus, shops, story).
- **C5 story gates**: `b0057` family + `wE484`, citadel/ENDMECH/WINSCENE
  transitions, win/lose paths.
- **C6 saves**: GAME1-6 load→save→byte-compare round trip.
- **C7 sound**: decide per policy (format decode or formal out-of-scope;
  trivial beeps last in any case).

Gate C: per-area corpus records + agree counts; scenario diffs vs emulator
for the stateful ones (allowance ticks, shop transactions, day advance).

## 5. Phase D — full-loop integration

Wire rings into the main loop behind `--selftest`-gated phases (existing
pattern): loop → BLD → combat encounter → wrap-up → map, with the
differential running scripted scenarios end-to-end (replay `DEMOFILE`-style
scripts via `[0x3938]` harness where deterministic). Godot stays frozen
until the C loop is green; the Godot port then consumes verified C logic,
not fresh guesses.

## 6. Standing open items (triage, not blockers)

- Halve trigger (sar/08xx): scratch-side hypothesis; A4 decides.
- Draw-order census gaps (0976/0A47/tail roles); A9 decides.
- Slot-swap timing; phantom-hit D3s; E5 per-battle (not per-shot) shapes;
  composer-table population source; `1E37`/`28EB` non-2-adapter behavior.
- Rule: any work order that touches these must leave them *more* pinned
  than it found them, with the evidence in-corpus.

## 7. Work-order template (copy/paste for briefs)

> Port/test [routine] ([SEG:OFF], file [offset], verified [how]). Reference:
> [reko path / bench file / doc section] (read-only). Deliverable: [bench
> and/or C files], corpus records in [file], gate [agree count / FNV /
> byte-diff]. Open items touched: [list or "none"]. Out of scope: [loop
> wiring / Godot / wiki / docs beyond the touched section]. Report: files,
> gate output, D-class items surfaced (never fitted).
