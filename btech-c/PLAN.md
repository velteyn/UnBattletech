# btech-c Replication Plan — from verified core to full reconstruction

> **Honesty rule (binding, inherited from `docs/rebuild/roadmap.md`).** A step
> is done only with a verification artifact: Unicorn-vs-C `agree N/M`, a
> byte/pixel diff, or a green differential run. "Code written" ≠ "done".
> Anything inferred is marked **inferred**; anything unknown is **open**.
> D-class divergences are surfaced, never fitted.

Companion docs: [`README.md`](README.md) (rings + gates), `docs/techniques.md`
§7 (differential method), `docs/t3-differential.md` (combat static map),
`docs/rebuild/roadmap.md` (Godot track — this plan is the **C track**).
**Master completion order + unknown-closure register (2026-12-22):**
[`../docs/complete-rebuild-plan.md`](../docs/complete-rebuild-plan.md) — M0 rails,
M1 startup/save, M2 world render, M3 combat, M4 BLD/story, M5 economy/equipment,
M6 polish/audio, M7 full verification. This file keeps the historical ring/slice
record; the master plan owns the remaining sequence and IDs.

## 0. State of the union

Live ring status, gates and open items are owned by [`README.md`](README.md) (ring table) and
[`../docs/WIP.md`](../docs/WIP.md) (deduplicated open items). Last verified gates (2026-12-18,
`4179684`; updated `198262e`, `a4b4f57`, `df69133`, `9fdb216`, `4eba3c9`, `32fb18a`, `a6cb2f2`, `b5ddf57`, `6a18183`, `d9b48da`, `8da6daf`, `c5e6c77`, `7c51815`, `fc5e45a`, `c0e1faa`, `46d0488`, `8216daa`, `cb0b264`, `42681e1`, `7234fbc`, `558a5ad`, `2722d41`, `1b08411`, `6f74ce4`, `aa362d1`, `ffc9157`, `41e85fc`, `a12fb6d`, `bbcb104`, `2bb1041`, `737b084`, `cecc79e`): clean `make`, `--selftest` 42 OK, `combat_diff.py` 209/209 (`D1 0, D2 0, D3 0`);
`replay_corpus.py check` 209/209 needs the Unicorn venv. Do not duplicate the status table here.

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
| A6 | Kill cleanup | `0EC0:0A35` (`0x406A=0`, `0x393C=1`, `0x3800` 24×12 target-table clear, story byte0→`0x323E` + `0xFF`, `0x4586/0x3986=0`, party primary/secondary owned-unit unlink+pos, `0x37FE=0x0F`; E48E room branch + `0EC0:0C72` open) | ✅ ported 2026-12-17 (`battle_kill_cleanup`, `v14_kill_cleanup`); spec `docs/combat-system.md` §7.14.6 |
| A7 | Wrap-up loop | `0728:0002` (pool = Σ enemy slots 12–15→story 4–7 gated `[0x393C]`; per-location-descending min(need,pool); structure gated max Tech ≥ 4; Tech≥2/3 crit salvage; scrap credits) | ✅ ported 2026-12-17 (`battle_wrap_up`, `v13_wrap_up`); spec `docs/combat-system.md` §25.6.13 |
| A8 | Post-fire message path | `1000:521D→5847` = `1465:12C7` file `0x17547` (miss `DS:0x3EDE`, hit `0x3EE7`, kill `0x41FC`, 11-arg call, weapon-class cue dispatch) | Message/cue body mapped; **draw 2026-12-19 implemented (`d1acfad`):** `1AD6→0800:48B7` (`play_anm`, entry `0800:4900` 1 raw draw) if hit ∧ widx>=7 ∧ target visible ∧ `[BP-0x24]!=0`; `battle_present_anm_index`/`battle_present_shot`, `BATTLE_DRAW_PRESENT_48B7`, v35, round2 ledger exact 0 known-open. Outer `0D39`/`0D6E` modeled by `battle_present_post_shot` (v37, dc9f9a2) with 3986 `0BA4`/`0C71` setter + `0D76` clear (`2a577ca`, v39); 42F6 pre-refresh snapshot v35; `1E52` in `1E46` marker ring v40. |
| A9 | TN end-to-end | full `000C` draw census: hitloc `0971` → kick raw `09D9` → cluster gate `0A12` → cluster `0A1A` → to-hit `0A42` + conditional tail `1E52`; Path A pool/confirm `13601/1364A` (old labels `07DE→0976→09D9→0A1F→0A47` were ≤5 B past the real call sites, see `docs/t3-differential.md` §Draw census) | **Pins the draw order** — the single most valuable artifact: turns every live round into exact dice. **Status 2026-12-19:** `BattleDrawLedger` + `round_ledger.py` implement per-site census for 1AE8 inline path: all round totals and per-shot sequences exact incl. round2 `[9,12,13]` with `present_48b7` (`1AE8:1AD6`, `d1acfad`), 0 known-open, 4 negative controls; live per-site addresses not separable; A8 outer `0D39`/`0D6E` modeled v37/2a577ca |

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
  **Status 2026-12-18:** core + corrected loader done: raw file = 2-byte LE
  payload length + payload raw[2..] staged at `BLD_BASE=0xA0`/decrypted
  (`bld_load_raw`), 26 replay pins regenerated, ED unit array/staging,
  F9 explicit image bounds, F3 table `ip+2` fix, no implicit OOB slack
  (`ad43de2`, `b3e6d38`). Text-window library `1E56:03F5/07CB/0281/0388`
  landed (4179684; selftest 11 OK); render event bridge landed (`f6810ec`):
  `BldEvent`/`BldEventSink`, embedded static descriptor table `0x2B9B0`/`0x368`
  + `TextWindowTable`/`text_window_select`, loop bridge driving window/cursor/
  03F5 (BARRACKS opening in id6 before F9 yield). Interactive input bridge landed
  (`198262e`): `1E56:0B5E` highlight menu + `0800:1A13` Yes/No prompt via
  `text_menu_*`/`text_yesno_*`, `0D1D` normalization, staged key queue/interactive
  pause APIs in loop (legacy OFF keeps pins). Still open: FA 9-patch pixels
  (0004/01E7/0AE5/275C), F5 `1CD3:0004` body (slice A `78bb47b`, slice B `df69133`,
  slice C `9fdb216`, slice D1 `4eba3c9`, slice D2 `32fb18a` stock/armour cases, room
  push/pop `a6cb2f2`, hospital 0x18 `b5ddf57`, heavy 01/29+1B41 `6a18183`, heavy2
  0C/1E/2D `d9b48da`, arena 0x23 `8da6daf`; all 47 F5 cases have bodies), E4 sound, FF
  outer dispatch (0x0E landed). F2/FB wait semantics + shared RNG `BldLink` landed
  (`a4b4f57`); BLD runtime F1 (`c5e6c77`: mutable staging, number_cb, nested sync callbacks,
  w4FBC, WEAPON.BLD replay) + F2 (`7c51815`: bounded PRINT, menu17 row sync + menu_sel
  writeback, loop_bld_feed_event, THEATER/ENDMECH/ARMOR/COMSTAR/FROB pins) landed (25 OK
  groups then). F3a runtime hardening landed (`fc5e45a`: BldSnap exact-size extended snapshot +
  host-answer HALT bypass, fresh-stage interactive OFF, LoopBldEventHook, post-FF result,
  phase-gate/waits comments; strict dispatch pause OPEN). Combat audit slice landed
  (`2a577ca`: 3986 setter/0D76 clear, 42F6 pre-refresh gate, 1E46 marker ring, SRM2 skew pin;
  v35/v37/v39/v40). World entry F3b landed (`c0e1faa`: world.c/.h MTP parser verified
  offsets, 26-name BLD table EXE 0x3F072, building trigger Y exact X±1, D55C latch, slot
  resolver, loop_enter_bld_slot/name, CLI --bld/--map --enter, TRAINING pin; selftest_bld_world
  → 26 OK groups). World/loop F4 landed (`46d0488`: world session, key dispatch, building
  prompt/entry, restore, `--world MAP1`, Citadel/Training pins; selftest_bld_world_loop →
  27 OK groups then). C6a save container landed (`8216daa`: `savegame.c/.h` 3913-byte
  parse/write/anchors, GAME1..6 byte-exact round-trip, `selftest_savegame` → 28 OK groups
  then). BLD UI small slice landed (`cb0b264`: menu17 selection sync, `11B8:1441` 0/5/10/5
  ledger, `0800:2DA8` state subset, `1543:0CDE` internal editor; `selftest_bld_ui_small` →
  29 OK groups then). L-AI-1 `phase_combat` optional AI plan landed (`42681e1`:
  LoopCombatPlan default SCRIPTED/AI, formation deltas file 0x3DBC6 + explicit positions,
  records staging, 3AB/193B/1AE8 via `battle_run_round_ai` + `battle_post_round_rout`,
  credits sync, combat before economy; `selftest_loop_combat_ai` → **30 OK groups**;
  derived 6/6/472F07/694 seed9 5/5/D7E421/641; audit probe 1/7/f88978 unreproduced OPEN;
  L-AI-2 map/props staging landed (`558a5ad`: BattleTileMap col/row_off 1DF8, LoopCombatMap
  host-staged 1DE9 segment/window/gate, cursor copy, formation mapping fixed 3A26/2A→units
  0..3 & 3A16/1E→C614 records0..7 slots4..11, enemy cursor HARNESS until C1;
  `selftest_loop_combat_map` v42 → **32 OK groups**; blocked map 64 rounds/0 shots/RNG
  08C61C/500cr twin, GAME5 save staging; gate provenance/C units4..11/0x55D2 identities/
  C1/L-AI-3 OPEN)). L-AI-3a post-combat state subset landed (`6f74ce4`: OUTCOME_PARTY_WIPE,
  loot 094B N draws/floor2, D335=0, heal sum/callback, traitor cleanup, story_out/result;
  `selftest_loop_combat_post` v43 → **35 OK groups**; death prompt/restart/04F9/swap OPEN).
  World render W0/W1 landed (`aa362d1`: 64K `map_window.c/.h`, `18EF` composer/commit/
  planar→chunky, `tile=prop` correction; `selftest_world_compose` → **36 OK groups**;
  `phase_render` heartbeat; W1a/W2/W3 OPEN at W0/W1). World render W1a landed (`ffc9157`:
  `render_expand_0260`, `render_icn_load` 063B+049D fmt1/2, `render_a400_from_icn`, exact
  `decode_col_major_2368`; BTTLTECH vs live A400 diff 0/9/4/2; `selftest_world_icn` →
  **37 OK groups**; W2 CLI/hook/W3 capture OPEN). L-AI-3b1 death prompt + 0800:4DC7 restart
  state/RNG subset landed (`41e85fc`: loop_death_prompt/loop_restart_new_game/rng_draw_from,
  group 38; loop_run wiring/HARNESS UI OPEN). C1a enemy spawner library landed (`a12fb6d`:
  spawner.c/.h battle_spawn_enemies stages/placement, static templates, group 39; C1b
  integration/28DB OPEN). L-AI-3b2 salvage/swap subset landed (`bbcb104`: battle_salvage_gate/
  battle_salvage_wrecks 04F9, BattleLootResult weapons_flag, battle_loot_apply_swaps/
  battle_weapon_swap_15e6, literal C6EB walk correction; group 40; UI/loop wiring OPEN).
  Slice 1A exact new-game startup landed (`2bb1041`: `loop_new_game_state`/`loop_new_game`,
  seed 04 03 02 + 256 dither + 4DC7 8 + 2DA8 8 + 48B7 1 = 273 draws, cursor C45/C019,
  LoopWorldRuntime dither/block_grid/stock rows, default SDL startup + live font; group 41;
  O15.ANM presentation/map viewport OPEN). Slice 1B Training written quiz (`1467:08A8`,
  gate/index0/D320/flags, BTSTATS background, 3 dedup picks, 031C silhouette, menu 0x25,
  pristine fail vs --quiz-cracked) + TRAINING.BLD opening user play landed (`737b084`;
  training.c/.h, persistent BldState into staged BLD, group 42; 0629/map OPEN); retrace
  pacing + UI clears (`cecc79e`; 70Hz `plat_wait_retrace`, real SDL user play verified).
  BLD roster W1 capacity/active split landed (`2722d41`: cap 16/8/24 vs
  active 8/4/4, active-only stored/saved/backup/3248 preserved, BldSnap field-wise, new
  `selftest_bld_roster_w1` → **33 OK groups**). 11B8:104E prefix+party generation landed
  (`1b08411`: record1/D456, COMMANDO template 0x2B6E7, slot4 alias, 24-slot arrays, RNG
  3 base + per-unit 6&1+19DD+%8, tail `BLD_UI_183B_000A`/0xFFFF no draws; `selftest_bld_104e`
  → **34 OK groups**). BLD outer 0FDC:0008 cleanup landed (`7234fbc`:
  deferred post-FF windows/UI + slot 14 D342/135D:0004 state subset, entry index staging,
  outer ledger/runs, `selftest_bld_outer` → **31 OK groups**; 135D graphics rest/4CAC
  body/D118/3248 identities OPEN). Unlocks scripted everything (menus, shops, story).
  Next: world render W3a capture/W2 CLI+phase_render hook, C1b spawner integration/28DB,
  11B8:104E tail
  `183B:000A(0xFFFF)` (prefix landed `1b08411`), BLD outer 135D graphics/4CAC body/D118/3248 identities, exact world step/scroll/wrap/formation/
  passability/deep-water, save loading into loop, world tile rendering/interior art,
  strict dispatch pause.
- **C5 story gates**: `b0057` family + `wE484`, citadel/ENDMECH/WINSCENE
  transitions, win/lose paths.
- **C6 saves**: GAME1-6 load→save→byte-compare round trip.
- **C7 sound (policy decided 2026-12-22):** rudimentary SDL2 square-wave playback
  from original data — title `WWOODBT.SIF` PC stream (`204B:0298`) + decoded cue
  table (`DS:0x5008`/`0800:19BF`) and `E4` hook; event-list selftests and
  silent-safe fallback; exact PIT/Tandy timing HARNESS (see
  `docs/complete-rebuild-plan.md` M6.2).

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

- Halve trigger (sar/08xx): scratch-side hypothesis; A4 static audit scratch-only (live sweep optional).
- Draw-order census gaps: A9 per-site counts closed via ledger (round2 exact); A8 `1AD6` modeled, outer `0D39`/`0D6E` call-conditional; tail gate scratch; single-shot rule draws pinned (`0971`/`09D9`/`0A12`/`0A1A`/`0A42`/`1E52`). Full-loop fixture `full_loop_game5_v1.json` + `full_loop_diff.py` tracked: **FULL LOOP DIFF OK strict** (plan+4 rounds+wrap+32AE/3750/45CE/4554/map_base exact; 0 known-open; 10 negative controls). v31 closes post-round rout draw `183B:0EC2` (`battle_post_round_rout`) and actor `396C` clear `1AE8:1E28`; v32 adds `battle_present_0e4b` cache helper; v33 wires it into executor movement/post-shot presentation (`1AE8:11DF-1286`/`12C7->1631:1F09`, 17BB cursor center `C620<8?C620:4`, 1ECE save/restore, 18EF base) and gates 32AE/3750/45CE/4554/map_base at every checkpoint (10 negative controls; fixture size 127,085 sha `4bccfb90…`). v35/d1acfad implements conditional `1AE8:1AD6` 48B7/ANM raw draw (round2 ledger exact, 0 known-open); presentation-only 240B/06C3/324C/327C confirmed no RNG/gated state; v36 (44c06cb) ports 0FAE:0C63 trailing C614 loop `0EA5-0F1F`; v37/v38 (dc9f9a2) model outer 0D39/0D6E 48B7 gates (`battle_present_post_shot`) and E48E room teardown (`battle_present_room_dummy`, 0E4B once, story slots6/7 copies, no RNG). Closed 2026-12-19 (`2a577ca`): 0BA4/0C71 setter + 0D76 clear, 42F6 pre-refresh snapshot, 1E46 marker ring, SRM2 skew pin. Open: D55E staging/clip identity, marker 0x7C identity/D497/D517, tail scratch-gate attribution, C620 alias writer, room [569A]:0x65B, staged dummy_flag writer, 16AB presentation, manual redraw, original-unbounded guards.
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
