# btech-c Reconstruction Plan — master completion plan + historical ring/slice record

> **Honesty rule (binding, inherited from the archived Godot roadmap `docs/archive/godot-track/roadmap.md`).** A step
> is done only with a verification artifact: Unicorn-vs-C `agree N/M`, a
> byte/pixel diff, or a green differential run. "Code written" ≠ "done".
> Anything inferred is marked **inferred**; anything unknown is **open**.
> D-class divergences are surfaced, never fitted.
>
> **Single active plan (consolidated 2026-12-22).** This file is the canonical
> active C-track plan. **Part I** is the master completion plan: goal/acceptance,
> milestones M0–M7, verification strategy, unknown-closure register, audio
> policy and immediate work order. **Part II** preserves the historical ring/
> slice plan/record (Phases A–D, C1–C7); its status snapshots are superseded by
> [`README.md`](README.md) and [`../docs/WIP.md`](../docs/WIP.md).
> Live open status: [`../docs/WIP.md`](../docs/WIP.md) and topic docs in
> [`../docs/INDEX.md`](../docs/INDEX.md). The frozen Godot roadmap is
> [`../docs/archive/godot-track/roadmap.md`](../docs/archive/godot-track/roadmap.md) (archived historical only).
> This plan never declares an item verified — only a fixture, differential
> artifact, capture or green real-play run does.

Companion references: [`README.md`](README.md) (rings/gates),
[`../docs/WIP.md`](../docs/WIP.md) (live open items),
[`../docs/engine/main-loop.md`](../docs/engine/main-loop.md),
[`../docs/engine/viewport.md`](../docs/engine/viewport.md),
[`../docs/story/story-system.md`](../docs/story/story-system.md),
[`../docs/combat-system.md`](../docs/combat-system.md),
[`../docs/economy.md`](../docs/economy.md),
[`../docs/world-map.md`](../docs/world-map.md),
[`../docs/formats/memory-map.md`](../docs/formats/memory-map.md),
[`../docs/formats/bld-bytecode.md`](../docs/formats/bld-bytecode.md),
[`../docs/formats/anm-format.md`](../docs/formats/anm-format.md),
[`../docs/formats/file-formats.md`](../docs/formats/file-formats.md),
[`../docs/techniques.md`](../docs/techniques.md),
[`../docs/t3-differential.md`](../docs/t3-differential.md),
[`../docs/tools/spice86-mcp.md`](../docs/tools/spice86-mcp.md),
[`../AGENTS.md`](../AGENTS.md).

---

## Part I — Master completion plan (2026-12-22)

## 1. Goal and hard acceptance criteria

The target is a **faithful, data-driven reconstruction** that runs the shipped
`original/` data (MTP/ICN/CMP/ANM/BLD/SIF/saves) and behaves like the original
`UNBTECH.exe` for every player-visible and state-visible rule.

A milestone is done only when all of the following hold for its scope:

1. **Original behaviour** — same state bytes, RNG draw sequence, branch/menu
   outcomes, timers and visuals as the original under equivalent inputs.
   Hardware/disk boot prompts are skipped by decided platform policy
   ([`../docs/engine/main-loop.md`](../docs/engine/main-loop.md)); the title presentation from
   `INFOCOM` onward is preserved in the verified original order.
2. **Original data only** — assets and scripts come from `original/` (or the
   project data directory); no pre-baked replacement art, guessed string tables
   or hand-authored map data.
3. **Evidence** — byte/pixel/state diff, live capture, differential corpus or
   real SDL user-play artifact; no fitting; inferred/open marked as such.
4. **Real user play** — every player-facing slice is driven through the real
   SDL app under Xvfb/xdotool (or equivalent) with key input, screenshots and
   state/assertion checks, not only selftest/headless calls.
5. **Regression preservation** — all existing selftest groups, 26 BLD replay
   pins, 209-record `combat_diff` corpus, AI/full-loop/round-ledger/live-shots
   gates, fixture verification and BLD tool checks remain green.
6. **Documentation closure** — canonical docs, duplicates/pointers, `WIP.md`,
   fixture anchors, wiki and megamemory are synced in the same turn; a fixed
   or newly verified claim must not survive stale anywhere.

### Final acceptance (definition of done for the whole project)

- **Startup:** default launch on clean data shows the original title
  presentation (`INFOCOM.CMP` → `BTTITLE.CMP`/decorations/atlas/dither →
  `WWOODBT.SIF` music wait → `Is this your first time playing BattleTech?`/
  load-old-game prompt → load menu or new game → `O15.ANM` door animation →
  MAP1 main loop), with only the 1988 adapter/drive prompts omitted by policy.
- **Fresh game:** a new game starts at the exact MAP1 position in front of the
  Citadel (`A44B=0x0C45/A44D=0xC019`, tile `(34,12)`) and is playable through
  every mission, building, economy/equipment flow and story branch to the
  WINSCENE endgame and death/restart paths.
- **Combat:** full world→encounter→round/turn→AI→damage/critical/salvage→
  wrap-up→presentation loop works with original draw ordering and visuals.
- **Rendering/UI:** world map tiles, block grids, borders, left panel, cursor,
  map tile animation, mech/NPC sprites and walk animations, BLD windows/
  menus/text, stats/status screens, combat presentation, ANM scenes and title
  screens render from original assets.
- **Saves:** every shipped `original/saves/GAME1..6` loads into live state,
  behaves like the original, and saves back byte-compatibly (unknown fields
  preserved); saves produced by the C port are consumable by the original
  emulator or the exact compatibility limits are documented and accepted.
- **Verification:** a scripted full campaign run plus the original-save matrix
  and real SDL playthrough pass; all gates above are green; every remaining
  unknown is explicitly closed, marked HARNESS, or formally out of scope.

---

### Decided audio policy (2026-12-22, user-directed)

Audio is a small part of the game and will be reproduced **in rudimentary form
through SDL2 audio**, using the original data/streams — not left silent by
default and not requiring bit-exact PC-speaker hardware timing.

- **Architecture:** SDL2 audio device (44.1 kHz mono S16 callback/queue or
  `SDL_QueueAudio`) with a tiny software square-wave generator; a small event
  list `{PIT divisor / Hz, duration_ms}` derived from original tables; no
  external audio library. A `--mute`/`--no-audio` option and silent fallback
  when `SDL_Init(SDL_INIT_AUDIO)`/device open fails (headless, dummy driver,
  CI/selftest) keep all gates deterministic.
- **Title music (`WWOODBT.SIF`/`204B`):** parse the 4352-byte SIF stream using
  the decoded PC-speaker path (`204B:0298`: rest/note ticks, note length 4)
  into tone/rest events and play them while the title waits for key or music
  end; stop/restore on key. Tandy/SN76489 path (`204B:024F`, 4 bytes/tick) and
  exact PIT/PWM waveform/timing are HARNESS/out-of-scope; only the PC-speaker
  logical stream and audible notes/rests are targeted.
- **Sound effects (`0800:19BF`/`1000:7C52`, table `DS:0x5008`, `E4`):** the
  cue stream and all 18 cue entries are already fully decoded
  (`combat-system.md` §28.1: 3-byte tone commands, 6/7-byte ops `0x3E9..0x3EC`,
  workers + leaf PIT programming). Build a command walker → rudimentary tone/
  delay event player (square tones at `1193182/divisor` Hz, approximate command
  durations from the delay fields), hook `E4` BLD events and `0800:19BF(cue)`
  call sites (combat/menu) to it, and speaker-off after each cue. Exact
  multi-leaf PIT effects (op-specific vibrato/envelopes if any) may be reduced
  to simple tone/arpeggio patterns; cue selection, command order and note
  divisors must be exact and verified against the table by selftests.
- **Verification:** deterministic selftests validate SIF/cue parsing and the
  event list (cue id → divisor/count/duration order) without needing an audio
  device; optional SDL dummy/real-device smoke test emits/records events; real
  play confirms audible title music/cues with `--mute` fallback. Timing is
  approximate (retrace/wall-clock ms), not a cycle-exact PIT emulator.

## 2. Baseline at 2026-12-22

**Implemented and differential/real-play verified (high level):**

- **New game / Training Center entry:** slices 1A/1B (`2bb1041`, `737b084`,
  `cecc79e`): exact `0800:4DC7` new-game state/cursor/RNG seeding, dither and
  MAP1 runtime (`2DA8` tail, stock rows, `051B` unit0), `1467:08A8` written
  quiz, `TRAINING.BLD` opening through `F5 01`, persistent `BldState` carry,
  70 Hz retrace pacing, real Xvfb/SDL key verification. **77 OK groups**
  (data + no-data), 26 BLD pins. **M1.1 ANM decoder/player landed (`a95f551`, group
  43):** XOR-delta RLE `207F:23EC` exact, big-endian extended counts, O0–O21 complete
  frame counts corrected to 18,14,29,12,13,8,31,6,3,12,5,6,11,3,9,6,7,1,1,1,1,1,
  O15 6 shown frames / 146 retraces / 88×88 at (8,8), `48B7/1AFD` timing/gate/state
  machine, `--render-anm`; independent Python reference hashes; title wiring M1.2 next.
  **M1.2/M1.3 title + prompts landed (`1d3178c`, palette/clear fix `c8f183d`, group 44):**
  new `startup.c/.h`; default no-arg SDL runs INFOCOM (exact 2368 decode, 700 retraces/
  key skip) → BTTITLE/decorations/atlas/dither (256 draws) → WWOODBT.SIF parsed 4352
  PC events + rudimentary SDL2 square-wave music wait (silent-safe/`--mute`) → key →
  clear + 4DC7/MAP1 staging (exact 4DC7 8 + 2DA8 8 draws) → window6 exact copyright +
  first-time prompt → No → exact load question with 2 scrolls → window3 Load Game menu
  (menu 0x28, One..Six/Cancel, no frame) → new game/Cancel → O15 (1 draw, AA 81 50) →
  MAP1; load-slot callback stub (no fake load, M1.4 next); palette correction both
  INFOCOM/title use `2FE8:0` via `1F3D:0525` (`00D1(130/230)` CGA tables no-op on EGA);
  title stages `w4FBC=1`; real Xvfb/SDL user play verified screenshots/keys.
  **M1.4 live save load/write subset landed (`b51a305`, group 45):** `saveload.c/.h` maps
  GAME1..6 body into GameState/BldState (units/story/state aliases/BldPosRec known fields/
  credits/holdings/flags/stored/unit_id/marker arrays/cursor; raw body retained and opaque
  tails preserved), load→capture→write byte-identical for all six; load menu callback wired
  (path search original/saves/GAME<N>/Game<N>/root); RNG not restored (not in save); MAP1
  assumed (no map id in save); real Xvfb/SDL GAME5 route verified; invalid-save DS:0601/
  post-load redraw/action-menu Save-Load wiring remain OPEN.
  **M2.1/M2.2 world paint landed (`465cf0a`, CLI fix `b95f11f`, group 46):** explicit-segment
  dither/104E/0BFB/1886/11BB/ramp; `render_world_paint` 1314→18EF→06C3/245C/24D7→chunky;
  phase_render paints MAP1 when w014A!=0/UI not owning fb; A400 cached BTTLTECH; visible
  terrain in real Xvfb/SDL, scrolling works, CLI `--render-world` fixed to seed dither (pixel
  FNV de4150ae); 104E list/1314 prop/plane hashes verified; left panel later landed M2.3a;
  left panel and 051B/2A93 sprites/overlay later closed M2.3a/M2.3b; animation/fresh W3a
  differential OPEN.
  **M6.2a sound cues/E4 (`da51c2b`, group 47):** `audio.c/.h` parses `DS:0x5008`/EXE 0x3F1B8
  (18 cues, command walker, tone projections; exact cue/order/divisors, ops1/3/4/timing
  simplified HARNESS); `BLD_EV_SOUND`/E4 -> `audio_play_cue`, main feeds SDL square-wave
  backend; future combat `19BF` API exposed; 47 OK.
  **M2.3a world left EGA panel (`867ac43`, group 48):** `world_panel.c/.h` ports
  `4CAC/4AA6/4BC1/1FDF` (BDC/pilot rows/bars/C-Bills), persistent O15 window4, full
  map+panel `world_paint_full`/`--render-world`; FNV gates a50bcf3d/76b828f9/fa254ea7
  matched; full map+overlay+panel pin 96CB3402 (earlier map+panel C2029B6C superseded); real SDL prompt+O15+panel+MAP1 and GAME5 load
  verified; walk1 direction label matched AF82112F (landed 2026-12-27c).
  **M2.3b sprites/overlay (`160141e`, group 49):** `world_overlay.c/.h` MECHSHAP 376
  sprite extraction (070A expanded 0572 staging), 0377 AC00 blit, 27C9/2A93 markers,
  051B party/story/fade + 191B formation; overlay between 18EF and 06C3 commit;
  fresh party descriptor **0xA6** at (208,96), 32-px diff in 8×8; pins map-only DE4150AE,
  map+overlay 89554320, full 96CB3402 (CLI md5 c0067d44…), panel 7DF2D70B; real SDL
  mech visible/scrolling; group 49.
  **M2.3c animation (`4e90ba0`, group 50):** `world_anim.c/.h` 1732 streams corrected
  (0xFD marker/no-skip, 0xFE subtract, 0xFF bounded), 16×8B facing table 0x2B4F0,
  ANIMATE→0572→0A76→2892:D582 source closed (11:55 A400 0 diffs phase0), 240B 10 tiles
  3-phase cadence, 24C2 NPC wander; pins unchanged; real arrows scroll, tile/walk anim
  gated by story slots/no shipped map tile hits (exact behavior); group 50.
  **M2.4 traversal (`1dcc5ba`, group 51):** `world.c/.h` strict passability `prop<gate`,
  deep-water mask/slot/water, property-index identity, formation table helpers, direction
  labels; `map_window.c/.h` exact `207F` cursor wrap/page shift/3-cell rebuild/queue; `loop`
  exact traversal + `[015A]` repeat/D55C; trigger split corrected (party X exact, story/NPC
  X±1, unit0==cursor); corrected pins; real SDL 5U Citadel prompt, corrected-map Training route,
  scroll without panel damage; group 51.
  **M4.1 mission engine (`e03ac64`, group 52):** new `mission.c/.h` `0FDC:0629` args 0..9,
  `0D49` spawn/`134B`/`19F3`/`19DD`/grading/epilogue, `TRAINING.BLD` routing after F5 01;
  `BldLink.mission` yield/resume, loop host wiring; RNG/corrections; 52 OK; real SDL arg0
  mission run to pass (`ticks=201`), pins unchanged.
  **M4.2a BLD helpers/tails/contracts (`2a8b323`, group 53):** `137F/1441` `[54EC]` writes +
  ledger corrected **0/5/10/7**; `152F` save/restore + STINGER; `1762` ammo-purchase screen;
  `1467:0002` menu/reset modes; `17B9` contract + 0B5E initial wrap; `0CDE` geometry;
  `183B:000A` conditional rules/host callback; `text_menu_set_top` +2; `4CAC(1)` body +
  `135D:0004` tail; group 53; real SDL regression; residual HARNESS/OPEN documented.
  **M4.2b BLD runtime hardening + sound hooks (`54bbcbc`, group 54):** strict dispatch pause
  HARNESS APIs + `BldState.yield_dispatch_case`; wait phase `BldLink.wait_phase`/`frames_phase0/1`
  + loop APIs (`[32AC]` 0/1); `[56F2]:458C` recorder `key_record` + demo counters; correction
  `0x48↔F10` is `'h'→'H'` (F10 extended `0xFFBC`); E4/19BF `[015C]` guard/hooks, bridge+direct
  audio play, hit cue 4 via `battle_set_sound_cb`; group 54; default auto-resume/pins unchanged.
  **M4.3a story-hub buildings (`42e2687`, group 55):** `BldRoomHandlerCb`/`BldCondActionCb`
  E9/EA hooks (`0FDC:04CC/0494`, `[5462]:3938==0`); `D30C[0x0E]` corrected to F5 case 0x0E
  occupied unit-slot count 1..7 (not raid flag); CITADEL/BARRACKS/BARRACK2/COMSTAR/LOUNGE/
  PARTY/MAYOR/JAIL interactive branches (38 real-BLD scenarios) -> group 55; real SDL/CLI
  entry all eight hubs; residual HARNESS/OPEN documented in story-system.
  **M4.3b service/amenity buildings (`7c1e262`, group 56):** weapon price table 11 entries
  ending `...,250,1500,1500` (entry10 inferno `DS:0x4F6C`=1500); 81 real-BLD scenarios across
  ARMOR/WEAPON/WEAPON2/CLOTHES/REPAIR/GARAGE/HOSPITAL/ARENA/THEATER, deterministic twice; all
  nine entered from real map slots in SDL/CLI; group 56 OK; residual HARNESS/OPEN documented.
  **M4.3c cache/endgame buildings (`c79055b`, group 57):** HUT/FINDIT/FROB/ENTRANCE/INSTRUCT/
  VIEWDISK/ENDMECH/WINSCENE 26 real-BLD scenarios + carried endgame flag chain; HUT gauntlet
  passable correction; FROB ends 0xDD9; TRAINING leave-vs-raid correction; map-number
  `[53D0]:0x00FC`/`b0057` findings (loader consumer closed M4.4a `59275a0`, U-R8); group 57 OK; real SDL/CLI
  entries verified.
  **M4.4a map transition + story-state closure (`59275a0`, group 58):** new `story.c/.h`
  (`story_prop_11ab`, `StoryMapState`/`story_map_*`, NPC nibble/timer/remap, marker append/clear);
  `[53D0]:0xFC/+0x64`/`[5604]:0xFC` write-only (no reader); MAP11 explicit `2DA8(0x0B,4)` +
  different MTP; `1631:11AB` budget-loop/prop20 counter swap corrections; marker D517 never
  cleared; flag refs D333/D335 decoded; no runtime tile-property writer; group 58
  `selftest_story_state` 58 OK; playtest replay compile lists link `story.c`.
  **M3.1 natural encounters + spawner integration (`b74b749`, group 59):** `loop_encounter_gate/
  roll` exact gate (unconditional draw; `(RNG&(s16)D330)==0 && D310!=0 && D346==0`), `D310` =
  `D30C[4]` invasion flag (only writer `0FDC:0629`, pristine no encounters until invasion),
  `LoopCombatSource` STAGED/NATURAL, `loop_combat_arena`, `battle_setup_scan_28db`/
  `battle_marker_27c9`, `phase_timer` suspension, `loop_run` NATURAL, `--encounter MASK`;
  natural spawner pin 92 draws/records 10/13/15/active {15,18,21,23}; GAME5 captured-map seed
  10 03 02 battle 3 rounds/credits 57→60; real SDL natural encounter 9 rounds/49 shots→world
  cursor preserved; group 59 OK; arena/183B presentation HARNESS + live-world prop-0x0F staging
  gap OPEN (U-C12).
  **M3.2a combat integration closure (`cd21f72`, group 60):** live-world prop-0x0F root cause was
  `--world` HARNESS origin cursor (0,2) reading dither tail; real cursor 0C45/C019 gives 576/576
  passable natural encounters; unified 24-slot record views (`400C=4004+8` etc)/`pos_409a` 24/
  `409A/D55E/40A2` mirrors; 183B args (arg0 save+spawner, arg≠0 forced engagement, arg2 map
  state); group 60 `selftest_combat_integration` 60 OK; real SDL live MAP1 natural encounter
  9 rounds/49 shots → world cursor preserved; arena/183B presentation/U-C12 auto-wire + 40A2
  consumer + party-wipe death prompt remain OPEN (M3.2b).
  **M3.2b combat residual closure (`0a531c5`, group 61):** arena `0629(8)` synchronous auto-wire
  via `BldLink.mission` + `scene_setup(2)`/`loop_combat_arena` + D32D verdict; 3992 shared
  word/writers/readers; 4014/4024 view sync; 40A2 write-only/no consumer (whole-EXE scan);
  [569A]:0x65B=URBANMECH template; marker 0x7C pack/unpack/bit0 toggle; group 61; 60 prior
  groups/26 BLD pins/fresh pins unchanged; residual D55E live staging/C620/dummy/16AB/AI f88978/
  movement-turn-order/183B presentation/party-wipe death prompt OPEN.
  **M3.3a combat loop wiring + battle presentation bridge (`4964d7b`, group 62):**
  `loop_battle_view_draw`/audit + battle message sink, natural/arena party-wipe clears [014A]/
  latches 0800:0496, loop_run live death prompt Yes→4DC7 full restart +world render invalidation
  /No→[0152]=1; salvage 04F9 before wrap-up/scrap/1251 tail (grant consumes wreck/no scrap);
  battle map+units `(rel&0x7F)<<3`/messages; M3.3a panel/bars were HARNESS (`PARTY WIPED` absent
  from UNBTECH.exe); group 62 `selftest_combat_presentation`; M3.3a "no 2DA8" claim corrected
  M3.3c.
  **M3.3b combat presentation HUD/effects (`771aa10`, group 63):** exact HUD windows 4/3 88×88
  at (8,8)/(8,104) from 0x2B9B0, exact force/engage/shot/crit/weapon/armor/party texts,
  `battle_setup_engage` (Yes 0 draws; No 1 raw draw `(draw&3)!=0` evaded), fire stream
  DS:0x41D8 `7C 7D 7C FF`, blit bases 0x68/0xFA, walk gate Tandy-only, marker toggle only
  0x7C/0x7D, path glyph DS:0x3B06; pins S62/S63_PANEL_FNV 0x19FE7E9E, S62/S63_REAL_FNV
  0xCC4C1847; group 63 `selftest_combat_hud`.
  **M3.3c full 4DC7 restart correction (`23dd7e4`, group 64):** verified `0800:4DC7` calls
  `2DA8(4,1)` at `0800:4FF8` (8 draws + map stage) and `051B` at `0800:5094`; new
  `loop_restart_new_game_full` + death-Yes full sequence, startup 273-draw pin preserved; group
  64 `selftest_restart_4dc7`; **64 OK**; 63 prior/26 BLD/fresh pins & HUD pins unchanged;
  real SDL death-Yes returns MAP1 world C45/C019; residual interactive turns/ANM/LoS/ammo/swap OPEN.
- **BLD interpreter:** raw container/cipher/28-opcode VM, event bridge,
  window/menu/Yes-No/numeric-editor/text renderers, all 47 `F5` dispatch cases
  have bodies (several delegated UI/helper bodies still open), world entry and
  script replay pins. `0FDC:0629` mission grading + TRAINING routing landed M4.1
  (`e03ac64`, group 52; host callbacks HARNESS); remaining UI/presentation bodies
  are HARNESS/OPEN.
- **Combat core:** formulas, AI plan/picker, 12-pass sequencing engine, kill
  cleanup, wrap-up, salvage/loot/swap subsets, spawner library (`C1a`),
  post-combat state subset; 209-record corpus exact, full-loop strict with
  zero known-open notes, round ledger exact.
- **World/render libraries:** 64K map window core, `18EF` 13×13 composer,
  `24D7` commit, planar→chunky, `0260` expansion, `063B/049D` ICN decode,
  `BTTLTECH.ICN` A400 atlas, 9-patch windows/text. **`phase_render` now paints MAP1 tiles
  via M2.1/M2.2 (`465cf0a`); left EGA panel landed M2.3a (`867ac43`); cursor/unit/marker
  sprites/overlay landed M2.3b (`160141e`); animation remains OPEN (M2.3c).**
- **Saves:** 3913-byte container parse/write/anchors; all six `GAME1..6`
  round-trip byte-identically (`savegame.c`). Live load/save UI and state
  mapping are not wired.
- **Startup audit:** exact boot/title/prompt/animation/music order and assets
  decoded (see [`../docs/engine/main-loop.md`](../docs/engine/main-loop.md)); presentation
  implementation landed in M1.2/M1.3 (`1d3178c`/`c8f183d`); M1.4 live save loading landed
  (`b51a305`, 45 OK).
- **Economy/story content:** story text fully extracted; placements/triggers/
  tables largely mapped; economy/story/system unknowns listed in §4/§5 and
  canonical docs.

Everything not proven above is tracked in the unknown register (§5) and live
canonical open items. The old Godot track stays frozen.

---

## 3. Milestones and workstreams

Milestones are ordered by **player-visible dependency**. Several can run in
parallel once their prerequisite fixture exists (e.g. combat presentation can
advance alongside BLD grading), but no milestone is accepted until every item
in its exit gate is green. Each slice gets a fresh worktree/commit, preserves
all prior gates, and updates docs/wiki/memory per the discovery rule.

### M0 — Verification rails and unknown register (continuous)

**Purpose:** every later slice is measurable; unknowns are explicitly owned.

**Slices**

- **M0.1 Unknown register:** convert every open item in §5 and canonical docs
  into a tracked ID with owner doc, exact question, required evidence and the
  gate/fixture that will close it. New unknowns found while working are added
  in the same turn; nothing is silently dropped.
- **M0.2 Capture/bench rails:**
  - Build/repair the **W3a same-frame capture** script: paused `1DE9` 64K,
    `2A0F` 64K, four VRAM planes via EGA GC4 selector (`0x3CE`/`0x3CF`) +
    restore, registers/mode/palette screenshot, cursor `A44B/A44D`, `w014A`,
    `w4FBC`, `tB764`, `w5800`, map/party, emulator sha. Never pair outputs/
    inputs from different moments/states (11:55 vs v2 precedent). Extend
    `verify_fixture.py` for the capture.
  - Standardize live watchpoint recipes (Spice86 MCP `bt_*`/`add_breakpoint`,
    DOSBox-X equivalent) for unknown-writer probes; note the Spice86 checkout
    stays pristine and MCP tools live in repo code.
  - Standardize isolated Unicorn benches + corpus record → C mirror → diff
    harness for routines that are impractical to capture live.
  - Provide a repeatable Xvfb + xdotool + screenshot real-play driver for
    `btech-c` (walk/keys/menu delays at 70 Hz retrace timing).
- **M0.3 Fixture/document discipline:** every verified byte/table/behavior
  gets a fixture anchor (or explicit existing citation), canonical doc update,
  WIP/wiki/memory update and `verify_fixture.py`/`verify_bld_tools.py` pass.

**Exit gate M0:** capture tooling works or a concrete fixture is committed;
all register IDs exist; the real-play driver and gate commands are documented;
no open item exists only in conversation memory.

---

### M1 — Startup presentation + live save/load (next slice)

**Purpose:** turn on the original title-to-MAP1 experience and make the
"load an old game" branch real with original saves.

**Slices**

- **M1.1 ANM decoder/player:** implement the verified `207F:23EC` big-endian
  XOR-delta RLE (`0xF20` frame, 0x33 header, flag semantics), EGA 4-plane
  expansion/draw and frame timing (`1F3D:0006` retraces). Gate on all `O0–O21`
  frame counts/content against decoded references; O15 frames 0..5, 88×88 at
  `(8,8)` window 4, header stop at first zero, 1 raw RNG draw `43`; optional
  scene-table cutscenes later in M6. Add selftest group.
- **M1.2 Title/boot presentation:** replace the slice-1A jump with the verified
  sequence:
  1. `INFOCOM.CMP` static full-screen (`063B/049D/0260/0086`), 700 retraces
     or key-skip, no music;
  2. `BTTITLE.CMP`; `BTBORDER.CMP`/`TINYLAND.CMP`/`MECHSHAP.CMP` setup;
     `ANIMATE.ICN`/`BTTLTECH.ICN`; 256-byte dither fill from seed `04 03 02`
     (256 raw draws); `w4FBA=2` fixed adapter;
  3. `WWOODBT.SIF` PC-speaker music start (`204B:0048/0306/02E4`), wait for
     key or music end; stop/restore. Play it through the decided rudimentary
     SDL2 square-wave player (see Decided audio policy); exact PIT/Tandy timing
     is HARNESS and audio fails safe to silent in headless/CI; key/mouse/quit
     and title duration semantics stay exact;
  4. normal key branch (`0800:5126`): `3938=0`, drain keys, `4DC7`, prompt;
     attract no-key branch (`51F9`): implement/decide `DEMOFILE` replay/seed
     `25 13 90`/`3938=1`/`0000(1)` (U-START-3/U-S7) or document if the attract
     loop is explicitly out of scope.
- **M1.3 First-time/load prompts:** window 6 `(14,1,25,23)` + frame 0 +
  copyright strings (`DS:0B0E/0B4C/0B90/0BE2`) and
  `Is this your first time playing BattleTech?` (`DS:0C0D`, default Yes; keys
  `Y/N/Enter/Space/Left/Right`); No → window 6 load question (`DS:0C39`,
  default Yes); Yes → `0800:32B3` window 3 `(1,0x0D,0x0B,0x0B)` Load menu
  (`DS:05C7` `Load Game:\rOne..Six\rCancel`, menu `0x28`, Cancel→`35AD`,
  slots `Game1..Game6`); exact line breaks verified from `03F5` replay/live
  capture; `458C` gate honoured (writer probe in M0/M1 if still open).
- **M1.4 Live save loader/writer:**
  - Wire `0800:32B3` load semantics: validate `INFOCOM.CMP` presence/signature
    `0x0C`, read `0x0F44` body into the mapped live state (`C614..D557`),
    restore cursor words `A44B/A44D` and world/session/dither/grid/marker
    fields, retain unknown fields for save-back.
  - Complete save body field mapping and `0800:35D3` writer; wire Save/Load
    action-menu entries and invalid-save messages; implement byte-exact
    load→save-without-play for `GAME1..6` and cross-load in the original
    emulator (or document exact boundary).
  - Close U-SAVE-1..5 with memory fixtures/live probe; add selftest group
    covering load→save identity, unknown-byte preservation, bad signature,
    missing/empty slots, cursor restore, RNG/state preservation.
  - **Landed `b51a305` (45 OK):** GAME1..6 load→capture byte identity, mapped fields,
    opaque preservation, callback wired; remaining U-SAVE-4 invalid `DS:0601` message,
    post-load redraw/action-menu Save/Load wiring stay open.
- **M1.5 `51E0` → `0000(0)` → O15 → main loop:** clear `458C`, play O15,
  compute/drive `48B7(0x0F)` (1 raw draw `43`), enter main loop at MAP1.
- **M1 gate:** default SDL boot under Xvfb/xdotool shows exact title/prompt/
  load/new-game sequence with real keys; load `GAME1..6` into live state and
  save back byte-identically; O15 frames/timing verified; state/RNG checkpoints
  match; existing gates green; new selftest groups added; docs/wiki/memory
  synced.

---

### M2 — World map rendering and traversal presentation

**Purpose:** replace the heartbeat/black placeholder with the visible original
world: tiles, panels, sprites and animated movement.

**Slices**

- **M2.1 Block grids and tile selection:** implement exact
  `207F:104E/0BFB/0D07/0D79/0DF8/1886/11BB`, `2DA8` marker helper with
  explicit 256-byte dither parameter, `0x564..0x7A3`/`0x664`/`0x424` derivation
  from MAP1 load + static `1DE9:B0B` + cursor; retain raw MTP bytes for the
  `0x101D` overlap; close U-R2 (ring walk, B0B geometry, `0x9F9` index past
  `0xFF`, `0x101D`, party-marker bounds). Gate against a W3a capture/fixture
  and a fresh deterministic seed `04 03 02` reference.
- **M2.2 `phase_render` world paint:** wire `1314 → 18EF → 06C3/245C/24D7`
  (4 planes/composition page), A400 atlas from `BTTLTECH.ICN`, `0260`,
  planar→chunky palette presentation into `g_fb`; left panel cols 0..12,
  map cols 13..39, border `CMP` pages, cursor and map overlays; remove the
  heartbeat/blank-clear exceptions; wire `--render-world`/capture diff and
  screenshot comparison against original captures (chunky/plane FNV).
- **M2.3 World sprites and animation:** `MECHSHAP` sprite atlas/extraction
  descriptors, 4-id facing/walk stream (not 2-frame; table 16×8 B at file 0x2B4F0), wreck
  sprite, cursor/party markers, NPC sprites, tile animation (`240B` page swap,
  `24C2`/`5800`), ANM title/scene overlays where applicable; verify frames
  against live captures and sprite sheets.
- **M2.4 Traversal and map rules:** exact 8-unit formation/position updates,
  passability tile gate (`t0150`/tile property), terrain costs/16AB adjacency,
  deep-water/block rules, scroll/wrap, `051B`/`218F` state/marker rules,
  building trigger/entry/return, map transitions and tile mutations
  (MAP1→post-attack maps), encounter-roll hook to spawner. (Landing `1dcc5ba`: passability,
  deep-water block, formation/unit0==cursor, cursor scroll/wrap, `[015A]` repeat, trigger
  split; remaining U-R8 map transitions/tile mutations.)
- **M2 gate:** fresh default boot shows MAP1 with visible Citadel/Training
  Center terrain/palace, cursor and player walking animation; walking to the
  Citadel and Training Center triggers prompts with visible map; map frame
  differential vs original capture passes; movement/trigger/entry state and
  RNG checkpoints pass; real-play artifacts captured.

---

### M3 — Combat: full integration and presentation

**Slices**

- **M3.1 Natural encounters/spawner integration:** wire `C1b`/`28DB` entry,
  `0DAB:0D3D` spawner from world encounters (`RNG & D330==0` during world/
  vehicle contexts, map/party staging), arena case `0x23`, enemy props/marker
  overlay, battle start/return transitions; close U-C12. **Landed `b74b749` (group 59):**
  exact gate/28DB/183B arg0/spawner integration + AI-executor battle start/return, natural
  encounter pin + GAME5 captured-map battle pin; `D310` corrected to `D30C[4]` invasion flag;
  arena `183B(arg1/2)` staging HARNESS (U-C12 arena setup/render remains OPEN) + live-world
  prop-0x0F staging gap OPEN.
- **M3.2 Combat engine residual closure:** close engine unknowns listed in §5
  U-C1..U-C11: `D55E` staging, marker `0x7C`/`D497/D517`, tail scratch gate,
  `C620` alias, room `[569A]:0x65B`, dummy flag, `16AB` presentation, manual
  redraw, `0D39/0D6E`/42F6 stale-vs-fresh, no-target/193B guards, A4 halve,
  mech record layout offsets, optional `32AE/3750/D346` live checks, AI
  `f88978` fixture, movement occupancy/cost/16AB/`0006` parity, full 12-pass
  execution and turn order. Preserve draw ledger 209/209 + full-loop strict.
  **M3.2a landed `cd21f72` (group 60):** live-world staging root cause/fix,
  arena 183B args + unified 24-slot record views/`409A/D55E/40A2` mirrors;
  residual above + arena auto-wire/40A2 consumer/party-wipe death prompt in M3.2b.
  **M3.2b landed `0a531c5` (group 61):** arena `0629(8)` auto-wire/D32D, 3992, 4014/4024,
  40A2 write-only, [569A]:0x65B=URBANMECH, marker 0x7C; remaining U-C11/U-C3/C620/dummy/16AB/
  AI f88978/movement/183B presentation/party-wipe death prompt tracked.
- **M3.3 Combat presentation and post-combat wiring:** battle map/units/
  props/sprite animation, fire beams/missiles, hit/explosion/wreck/death
  animation (`48B7`/ANM), armor/structure/heat bars, left panel/target/LoS
  display, messages (`0FAE`/`1000:5847`), critical messages/`4586`, ammo/
  heat status, movement path animation, salvage/loot/weapon-swap UI, repair/
  heal/credit sync, death prompt/restart/traitor cleanup wired into `loop_run`.
  **M3.3a landed `4964d7b` (group 62):** loop death prompt/restart/traitor
  cleanup wired into `loop_run`, salvage 04F9 ordering, battle map/units
  presentation bridge (HARNESS panel bars/audit; `PARTY WIPED` not real).
  **M3.3b landed `771aa10` (group 63):** exact HUD windows 4/3 88×88 at
  (8,8)/(8,104), exact force/engage/shot/crit/weapon/armor/party texts,
  fire stream/blit ids/Tandy-only walk gate/marker mask/path glyph APIs.
  **M3.3c landed `23dd7e4` (group 64):** corrected `0800:4DC7` full restart
  (calls `2DA8(4,1)` at `0800:4FF8` and `051B` at `0800:5094`; 16 draws total;
  `loop_restart_new_game_full`; death-Yes wired; startup pin preserved).
  residual interactive turns/beams/ANM/ammo/LoS/swap menu OPEN.
- **M3 gate:** real SDL play from world map through natural combat, all weapon/
  melee/ammo/heat/crit/kill/salvage/repair paths, victory/flee/defeat and
  restart; presentation screenshots and draw/state/RNG/full-loop differential
  pass; all combat open items closed or explicitly HARNESS/documented.

---

### M4 — Story, BLD, mission grading and campaign content

**Slices**

- **M4.1 `0FDC:0629` mission grading engine (audit complete 2026-12-23; see `docs/combat-system.md` §25.6.12 full flow/spawn/134B/routing/plan):** implement all grading cases:
  timed mission (`C724==0x4C`, corner reach + tick threshold `0xD7`), rubble
  (`C724!=0x4C`), gunnery args 2..7 with `C61B/C61C` RNG coin flips, hands
  check (`C724!=0x4C` texts), invasion trigger words (`3772`, `D310`, `D311`),
  tired gate `D30C[0]=2`, fail-count increments, pass/fail table routing and
  epilogues (`F8` jumps `0x1C66`/`0x1C69`), stop/tails. Wire TRAINING.BLD
  menu/Locust/Wasp/Chameleon selections → missions 0..7 → results/completion
  flags → final exam → Citadel attack trigger. Close U-B1/U-B2. **Landed `e03ac64`
  (group 52):** engine + routing + tests; remaining host-callback bodies/HARNESS and
  post-raid Citadel BLD/IVT OPEN as documented in combat-system §25.6.12.
- **M4.2 Remaining BLD case/helper bodies and UI:** `0FDC:0629(8)`,
  `11B8:104E` tail (`183B:000A(0xFFFF)`), `11B8:137F/1441/152F/1762`,
  `1467:0002`, endgame `135D` room graphics/rest, `4CAC` body, `D118/3248` state identity,
  `17B9` contract, numeric editor erase geometry, menu/window top offsets,
  `1CD3` F5 `0C` key waits, F2/FB demo-recorder `458C`/`0x48↔F10`, phase word
  `32AC`, strict dispatch pause, `E4` sound hooks. Close U-B3..U-B7. **M4.2a landed
  `2a8b323` (group 53):** `104E` tail/`137F`/`1441`/`152F`/`1762`/`1467:0002`/`17B9`/
  `0CDE` geometry/`4CAC(1)`/`135D:0004` tail/`menu +2`; residual HARNESS/OPEN documented in
  bld-bytecode.md. **M4.2b landed `54bbcbc` (group 54):** strict dispatch pause HARNESS,
  `32AC` phase, F2/FB recorder `458C` + `'h'→'H'` correction, `E4`/19BF sound hooks; remaining
  HARNESS/OPEN: hardware retrace host, host menu cursor reset, other 19BF presentation sites,
  runtime buffers/identities. **M4.3a landed `42e2687` (group 55):** CITADEL/BARRACKS/
  BARRACK2/COMSTAR/LOUNGE/PARTY/MAYOR/JAIL interactive branches + E9/EA hooks + `D30C[0x0E]`
  count correction. **M4.3b landed `7c1e262` (group 56):** ARMOR/WEAPON/WEAPON2/CLOTHES/
  REPAIR/GARAGE/HOSPITAL/ARENA/THEATER 81 real-BLD scenarios + weapon entry10 price. **M4.3c
  landed `c79055b` (group 57):** HUT/FINDIT/FROB/ENTRANCE/INSTRUCT/VIEWDISK/ENDMECH/WINSCENE
  interactive branches + carried flag chain + TRAINING raid-path correction + map-number
  findings. All building scripts now have real-BLD branch coverage; remaining story
  transition MAP1→MAP11 resolved M4.4a `59275a0` (write-only byte; explicit `2DA8(0x0B,4)` +
  MAP11 MTP). Remaining M4.4b: `2DA8` graphics body/3×3 map block/`[014C]`, `DS:2E38` source/
  4586/E484 consumers, per-map NPC schedules/natural live 24C2 walk frames (forced render+settled
  state captured 2026-12-27i; initial 2DA8 records/high-nibble meaning closed 2026-12-27f), `D311` reader, `D333` reader
  branches, MAP11 tile-data diff, `D390` row meaning, `D346`/`D118/3248` identities, tile
  writers/NPC schedules (24C2 walk/buttons closed 2026-12-27f; per-map rows/natural walk frames remain);
  tracked U-R8/U-B9/U-B10/U-E1.
- **M4.3 All buildings and story branches:** interactive scripts/real play for
  every building (Armor, Weapon/Weapon2, Clothes, Repair/Mechit-Lube, Garage,
  Hospital, ComStar, Arena, Barracks/Barrack2, Lounge, Theater, Jail, Mayor,
  Party, Frob, Hut/Tellhim gauntlet, Findit, Entrance/cache, Instruct,
  Viewdisk, Training, Citadel, endgame) and every story transition: training
  completion, Citadel attack, MAP1/MAP11 mutation, escape, cache discovery,
  WINSCENE; NPC movement/schedules, markers, traitor/invasion state; all
  dialogue/menu branches and failure paths.
- **M4.4 Story-state unknown closure:** remaining `D30C` byte semantics/writers,
  `393C/3954/D457/D497/D517` marker arrays, `D333/D343/D335/D342/D334/D33A/
  D33F/D340` roles, `b0055/56/57/58`/`wE484` event mapping, tile-property
  writers, NPC schedules (24C2 walk/gates closed 2026-12-27f, per-map rows/natural walk frames
  remain), map-transition writers; live watchpoint probes and
  scripted differentials. **M4.4a landed `59275a0` (group 58):** map transition resolved
  (write-only `[53D0]:0xFC/[5604]:0xFC`; explicit `2DA8(0x0B,4)`/MAP11 MTP; DESTRUCT.ICN
  latch), 1631:11AB budget loop/prop20 counters/sub3/sub4 corrected, marker append/clear
  helper semantics, D333/D335 ref counts decoded, NPC 24C2 remap helpers; remaining items
  above stay OPEN for M4.4b.
- **M4 gate:** C/SDL plays the full campaign with original outcomes; every
  mission/building/property event passes checkpoint/differential fixtures; all
  26 BLD files replay with scripts/pins; all four endings/death/restart paths
  verified; remaining unknowns closed or out of scope.

---

### M5 — Economy, equipment, character progression and save completeness

**Slices**

- **M5.1 Economy/day-cycle:** implement allowance tick (+15/5 min/threshold
  `D33F:D340`), day cycle (`D323`), stock masks/prices/ticker shadow/D390
  rows, holdings/buy/sell/bulk rules, ComStar matrix, credit formatting and
  shop displays; close U-E1/U-E2/U-E3/U-E7 with live fixtures
  (`GAME5`/visits/transactions).
- **M5.2 Equipment/mech/party/health:** F5 cases `0F/15/20`, armor repair,
  weapon/armor/clothes purchases, inventory/holdings, garage impound/theft,
  hospital fees/doctor/healing, Barracks sleep/tired flag, party slots/
  recruits, pilot stats/skills, mech record offsets (ammo/heat/actuators/
  walk/jump), Tech/salvage, criticals, arena rewards. Close U-E4..U-E6 and
  U-C7.
- **M5.3 Save completeness and compatibility:** map every body byte
  (`D40C..D44F`, `D50x..D557`, `D390` layout, marker high byte, `D55D`), keep
  unknown fields round-trip opaque, wire Save/Load from action menu, validate
  `GAME1..6` load→play→save in C and save→load in original emulator; add
  original-save differential fixtures. Close U-SAVE-1..6.
  **M5.3a landed `b467e49` (group 65):** `0800:2C50` SPACE action menu + `0800:32B3` Load
  menu + `0800:35D3` Save menu wired live; new loop_menu_* APIs, saveload_load_slot_status/
  save_slot(_path)/overrides, world_write_file; exact window/files/cursors/bar/frame/strings,
  persistent shared menu selection, temp save unknown-byte preservation; tracked GAME1..6
  untouched; remaining non-Load/Save rows stubs + refusal delay collapsed + invalid-load
  U-SAVE-4 + truncation/other-map OPEN.
  **M5.3b landed `a8111a3` (group 66):** SPACE settings `0800:3BD0` (window1 main/menu0x21,
  movement 0x27→[015A] 1/2/4, speed 0x22→[015E] 0..5 default2, sound XOR [015C], outtake
  0x26→D35B=state[0x4F] + DS:AC4 masks 3/F/3F, quit Yes/No→[0152]) + Heal `0800:2D72`→
  `1431:000A(0)` via `bld_hospital_free` with 4CAC panel/heal sink; Allocate 4D57/Inspect 378D/
  Overhead 3D40 remained stubs at M5.3b (closed M5.3c/M5.3d below); timing/combat-speed/
  outtake-presentation HARNESS/OPEN.
  **M5.3c landed `4a01e8d` (group 67):** Allocate `4D57` (9-byte 1DE9:[7A4..7AC]&0x80 gate,
  pass 1467:0002(0)/4CAC(1)/0388, fail window7/DS:ACE+keywait; bld_assign_1467_0002/
  bld_party_menu_candidates/BldState.heat[8]/loop_world_block_codes) + Inspect Character
  `378D` + detail `0DAB:1AFE` (window6 prompt/char/mech rosters, armor/traitor/flags, BTSTATS
  background, fields/bars/armament/actuators, pre-detail heat zero); Overhead 3D40 landed
  M5.3d below; 1467:0002 interactive loop/1AFE palette cycling/heat blink HARNESS/OPEN;
  0x7A4 load-refresh closed M4.4b1 below.
  **M5.3d landed `d92a227` (group 68):** Show Overhead Map `0800:3D40`/`3FAE` wired
  (`LOOP_MENU_OVERHEAD`, visibility[2048] mapped in save, `bld_invoke_0800_2da8`); 3×5 map
  strips/3×3 cell blocks/24×40 fog pass, center `MAP<n>.MTP`, `<0x90` TINYLAND / `>=0x90`
  MAP chunk, hint 09F7/0A16, 2×2 cursor RNG iff on-screen, exit 3×3 2DA8 only D346==0 +
  1DA8 + world repaint; all SPACE action rows now wired; blink collapse/endgame 135D room reveal no-ops (ENTRANCE arg14/D342)/missing
  MAP retry/TINYLAND range HARNESS/OPEN.
  **M4.4b1 landed `743530c` (group 69):** full `0800:2DA8` body + parallel exact 1DE9 model
  (`Bld2da8Host`, host/invoke APIs, `loop_world_exact_*`/`loop_world_invoke_2da8`/
  `loop_world_refresh_after_load`), MTP reads/tables/ramp/latch/ICN/28CC drive-select, static
  cell table 2965:0030/EXE 0x2B2B0; 32B3 load/3D40 exit/4D57 gate exact 1DE9:7A4..7AC codes;
  GAME5 MAP5 codes `98..3c`/ev028 cursor 0x0220; fresh MAP1 exact codes `93..a5` while legacy
  paint pins unchanged; mirror refresh preserves save RNG/D390 HARNESS; GAME5 paint MAP1/EGA
  00D1/missing-file retry/non-EGA OPEN.
- **M5 gate:** all shops/economy/equipment/character flows differential or
  real-play verified; original-save acceptance matrix green; no unmapped
  saved byte that affects behavior without a decision.

---

### M6 — Remaining engine surface, animation/audio, polish

**Slices**

- **M6.1 Animation/content completion:** all O0–O21 clips via the M1 ANM
  player, scene-table cutscenes (`DS:0x141A`), `MECHSHAP` sheets, `TINYLAND`/
  border/cursor/icon assets, tile animations, palette loads/`0525` per
  adapter (fixed EGA path), stats/status View A/B (`1467`/`0DAB`), local-map
  and interior rendering paths.
- **M6.2 Audio rudimentary SDL implementation:** title `WWOODBT.SIF` player and
  `DS:0x5008` cue sequencer/E4 landed (`da51c2b`, 47 OK); remaining: wire `0800:19BF`
  cues at actual combat/menu call sites when those slices land, refine ops1/3/4 leaf
  shapes/runtime `0x5006` calibration, exact PIT/Tandy HARNESS.
- **M6.3 UI/engine edge cases:** unlabelled helpers reached by game paths,
  EGA edge cases, timing/retrace exactness, input edge cases (ESC/pause,
  ignored keys, repeat, quit), window close/death/ending, deterministic replay
  of demo/recorder hooks if in scope.
- **M6 gate:** every player-visible screen/asset in the original is either
  rendered from original data and screenshot-verified or explicitly documented
  out-of-scope/HARNESS with user approval; audio decision recorded.

---

### M7 — Full-game verification and release gate

**Slices**

- **M7.1 Scripted full campaign differential:** fresh boot → all training
  missions → Citadel attack → escape → all mandatory quests → cache →
  WINSCENE, with input script and state/RNG checkpoints compared against the
  original emulator (or verified captured fixtures where live timing is
  non-deterministic); plus alternate branches/death/restart.
- **M7.2 Original save acceptance:** automated matrix for `GAME1..6`:
  load→fixed inputs→save, byte compare / diff explanation, play in original
  emulator, new C save load in original; preserve unknown bytes.
- **M7.3 Release checks:** clean C99 builds (`make` + CMake, 0 warnings),
  ASan/UBSan/LSan, all selftest groups data/no-data, 209+ corpus, BLD tools,
  fixture verification, real SDL Xvfb/mouse/key playthrough with screenshot
  archive, cross-platform behavior, docs/wiki/memory final audit.
- **Final gate:** all acceptance criteria in §1 demonstrated; no OPEN item
  remains without an explicit closure/HARNESS/out-of-scope decision.

---

## 4. Verification strategy (applies to every slice)

1. **Static proof first** — re-verify every address with bytes (`file` offset
   conventions in [`../AGENTS.md`](../AGENTS.md)), decompiled/Reko/r2
   cross-check; never trust labels or old summaries.
2. **Capture/differential** — same-frame live captures (Spice86/DOSBox-X) or
   Unicorn bench; exact state/RNG/plane/chunky/text compare; D-class failures
   are surfaced and fixed, never fitted.
3. **C implementation + fixtures** — portable C99 library/API, selftest group
   with data and no-data (loud skips), fixtures added to
   `fixtures/unbtech_exe.json`/runtime corpus, `verify_fixture.py` and
   `verify_bld_tools.py` green.
4. **Regression matrix** — clean make/CMake 0 warnings; selftest all groups;
   ASan/UBSan/LSan; `combat_diff.py` 209/209; `ai_diff.py`;
   `full_loop_diff.py` strict; `round_ledger.py`; `live_shots_diff.py`;
   `git diff --check`.
5. **Real user play** — Xvfb + xdotool + ffmpeg screenshots; walk with actual
   arrow keys/menu keys, wait original retrace delays, verify visible output
   and state artifacts. Any discrepancy between user recollection and code is
   resolved by evidence and recorded (e.g. boot prompt precedes O15 animation).
6. **Documentation/memory closure** — canonical owner doc first, fix all
   duplicates/pointers/status tables/WIP, update wiki (push HTTPS), update
   megamemory and read back; commit `docs:` separately.
7. **Unknown protocol** — every open item has an ID; closing requires an
   artifact; HARNESS must state what is stubbed and why; out-of-scope needs an
   explicit user decision. No "plausible" implementation is promoted to
   verified without evidence.

---

## 5. Unknown-closure register

Stable IDs below own the **closure artifact** required. Live status and detailed open
items stay canonical in [`../docs/WIP.md`](../docs/WIP.md) and the topic docs (not
duplicated here); a row closes only when the named artifact/test lands and the canonical
docs/wiki/memory are updated.

Each row is a work item, not a blocker to hide. Status is live in `WIP.md` and
canonical docs; IDs are stable for commits/tests. **Resolution artifact
column** is the minimum proof required to close.

### Startup / presentation / save

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-START-1 | Exact line-wrap table for window-6 copyright/first-time and load-old-game strings (`story-system`/`main-loop`) | Port/replay `1E56:03F5` + live capture at prompt; pixel/text-line match in SDL screenshot test |
| U-START-2 | Nonzero writer of gate `[5402]:458C`, and downstream effect | Static byte/xref exhaustive check; live write watchpoint; document gate truth table |
| U-START-3 | Attract `DEMOFILE` replay semantics/format (music ends without key) | Static decode + DOSBox/Spice86 capture; decide in-scope/out-of-scope with user; fixture if implemented |
| U-START-4 | Palette bytes at `2FE8:0` and per-screen palette/`0525` path | Live capture palette state/PNG colors; compare decoded EGA indices |
| U-START-5 | `WWOODBT.SIF` tune identity / sequence semantics / `204B` PC-speaker divisor/rest mapping | **PC timing closed 2026-12-27h:** `204B:0048` PIT0 divisor 0x0FFF (291.375 Hz), `204B:0306(1,...,4)`, `204B:0298` 1 byte/4 ticks = 13.728 ms/event, 59.744 s total; bit7 rest/divisor 0x000E, note table `204B:0121` + `(1193182/base)<<(8-octave)`, `00 00` end; group 44 + fixture `title_music_timing_v1`; Tandy 4-byte/20-tick ~74.67 s and SN76489 output HARNESS |
| U-START-6 | Exact title timer/key/music edge behavior (INFOCOM 700 retraces, key drains, quit) | Live capture/step timings + deterministic selftest group |
| U-SAVE-1 | Meaning of remaining body fields `D40C..D44F`, `D50x..D557` | Compare `GAME1..6` + live watchpoints; document offsets or preserve-opaque proof |
| U-SAVE-2 | `D390` row layout/meaning and marker high byte | Save fixtures + live capture after transactions; static readers |
| U-SAVE-3 | Full live `0800:32B3`/`0800:35D3` state transfer and unknown-byte preservation | Load→save byte-identical for `GAME1..6`; cross-load in original; selftest |
| U-SAVE-4 | Load-menu exact wrapped lines, cursor/slot colors, invalid-save messages | Static `03F5`/live capture + SDL screenshot match |
| U-SAVE-5 | Save/Load action-menu wiring (`0800:2C50` rows, cursor, restore) | Real-play script + state diff |

### World rendering / traversal / animation

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-R1 | W3a complete same-frame 64K capture fixture | Build capture tool (M0), commit/verify fixture with hashes |
| U-R2 | `104E/0BFB/0D07/0D79/0DF8/1886/11BB` ring-walk and block-grid geometry (`B0B` 768 B, `0x9F9`, `0x101D`, party-marker bounds) | Exact C replica vs captured fixture + deterministic seed reference; selftest |
| U-R3 | `ANIMATE.ICN`/`240B`/`24C2`/`w5800` tile animation timing/pages | Static replay + captured frame/plane hashes |
| U-R4 | `MECHSHAP` sprite descriptors/extraction, player 4-id facing/walk stream (file 0x2B4F0), wreck/NPC/cursor/party sprites (landed M2.3b/M2.3c; marker cull borrow/[398E] remain) | Static `070A`/atlas decode + live captures + SDL frame diff |
| U-R5 | Left-panel/map/border geometry, palette, overlay ordering, cursor parity | Same-frame capture differential + real-play screenshot |
| U-R6 | `051B` party/marker overlay geometry and `0x7C` ring behavior | Live watchpoint/capture + selftest |
| U-R7 | Traversal: 8-unit formation, passability/tile gate, terrain cost/16AB adjacency, deep water, scroll/wrap | Live move captures vs C; deterministic movement corpus |
| U-R8 | Map transitions/tile mutations (`MAP1`→`MAP11`, other maps) and tile-property writers | M4.4a `59275a0`: `[53D0]:0xFC/+0x64`/`[5604]:0xFC` write-only (no reader in EXE); MAP11 via explicit `2DA8(0x0B,4)` + different MTP; `2DA8` DESTRUCT.ICN/latch 3988/restore BTTLTECH 4621; no runtime tile-property writer; remaining `2DA8` graphics body/3×3 map block/`[014C]` + MAP11 tile diff OPEN |

### BLD / story / campaign

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-B1 | `0FDC:0629` full grading engine (timed/rubble/gunnery/hands/invasion/tired/fail/pass) | Landed M4.1 `e03ac64` (group 52, args 0..9 + routing); residual host callbacks/post-raid BLD OPEN |
| U-B2 | `183B:000A(0xFFFF)` tail and party generation | M4.2a `2a8b323` conditional rules/host callback landed; full battle driver HARNESS/OPEN |
| U-B3 | Endgame `135D:0004` ENTRANCE arg0x14/D342 room reveal graphics/0AB6, `D118/3248` identities | M4.2a `2a8b323`: `4CAC(1)` body + endgame `135D` state tail landed; **ordinary BLD entry scene clip** (`DS:0x141A`→O17 etc, window7 prompt) landed 2026-12-27e (73 OK, original-frame parity); endgame room graphics chain/0AB6/D118/3248 identities OPEN |
| U-B4 | `1467:0002`, `11B8` helper/UI bodies (`104E` tail, `137F`, `1441`, `152F`, `1762`), `17B9` contract | Landed M4.2a `2a8b323` (group 53); runtime buffers/host windows still OPEN; 1467:0B98 party pilot/mech formatter closed 2026-12-27l (group 77) |
| U-B5 | F5 `0C` internal key waits, strict dispatch pause, `F2` phase word `32AC` | `0C` verified M4.2a; strict pause/`32AC` landed M4.2b `54bbcbc`; hardware retrace/boot phase HARNESS/OPEN |
| U-B6 | `E4`/`0800:19BF`/`1FC5` sound effects and sequencer tables | M6.2a walker + M4.2b `54bbcbc` E4/19BF hooks (`[015C]`, bridge/direct, hit cue 4); other 19BF presentation sites/leaf-PIT HARNESS/OPEN |
| U-B7 | `[56F2]:458C` demo key-recorder branch, `0x48↔F10`, recorder formats | M4.2b `54bbcbc`: recorder/`key_record`/`[0152]`/`0x48` marker landed; mapping is `'h'→'H'` not F10; host menu cursor reset HARNESS |
| U-B8 | Interactive scripts/expected behavior for all 26 BLD files | Scripted replay corpus + differential pins; no unpinned branch |
| U-B9 | Remaining `D30C` bytes/writers and `393C/3954/D457/D497/D517` arrays | M4.4a `59275a0`: marker append/clear helpers + `393C/3954` alias confirmed (D517 never cleared); D333 6 readers/2 writers, D335 2/3 counts; D333 reader branches/remaining D30C writers/D390 row OPEN |
| U-B10 | Story property events / flags `b0055/56/57/58`, `wE484`, progression mapping | M4.4a `59275a0`: exact `1631:11AB` budget loop/prop1F/prop20 counters + `163E`; `DS:2E38` source/`4586`/`E484` consumers OPEN |
| U-B11 | NPC movement/schedules/animation and event triggers | Live capture + static state machine mapping |
| U-B12 | Endgame details `WINSCENE`/`ENDMECH`/`VIEWDISK`/cache and fail/death paths | Extract/decode BLDs + replay scripts + real play |
| U-B13 | HOSPITAL `Set 05=FA` ↔ TRAINING `F7 05` collision semantics | Static/live probe; document exact effect |

### Combat

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-C1 | `D55E` staging/clip identity (AI/combat) | Live capture + fixture; compare draws/state |
| U-C2 | Marker id `0x7C` identity, `D497/D517` semantics | Static + live watchpoint/capture |
| U-C3 | Tail scratch gate, `C620` alias writer, room `[569A]:0x65B`, dummy-flag writer | M3.2b `0a531c5`: `[569A]:0x65B` = URBANMECH template (`0x2965:0x65B`, file 0x2B8DB FNV 0824F0ED); 40A2 write-only; tail scratch/C620 writer/dummy-flag live writer OPEN |
| U-C4 | `16AB` presentation/manual redraw, `17BB`/`0D39`/`0D6E` presentation calls | Static + capture; model call-conditional draws in ledger |
| U-C5 | No-target/193B degenerate guard differences (original unbounded) | Keep C guards; prove parity on reachable inputs; document divergence |
| U-C6 | A4 halve listing gap `07EB-084A` / scratch-only hypothesis | Live watchpoint sweep; record artifact |
| U-C7 | Mech record 125-byte field conflicts (ammo, heat sinks, walk/jump, actuators/crits) | Static data reads + live battle fixtures; update memory map with offsets |
| U-C8 | Optional live confirmations: `32AE/3750` infantry branch, `D346!=0` star-map branch, gap-11 damage delta, `45CE/4554` state | Targeted live captures; add corpus when non-zero case found |
| U-C9 | AI fixture probe 1/7/f88978 unreproduced | Rerun/derive fixture; explain or pin |
| U-C10 | Movement occupancy/tile cost/16AB adjacency/`0006` parity, turn/initiative ordering | Scenario differentials + full-loop/corpus records |
| U-C11 | Combat presentation: beams/missiles/hit/death/wrecks, `48B7` call-conditional `0D39/0D6E`, stale-vs-fresh 42F6 cache | SDK capture/screenshot compare + ledger/full-loop pins |
| U-C12 | Natural spawner/`28DB` entry integration and arena `0x23` setup/render | M3.1 gate/28DB/arg0/spawner+AI executor; M3.2a live-world cursor root cause+24-slot; M3.2b `0a531c5`: arena `0629(8)` synchronous auto-wire via `BldLink.mission`/`scene_setup(2)`/`loop_combat_arena`+D32D, 3992 shared word, 4014/4024 sync, 40A2 write-only; 183B render/prsentation HARNESS remains |
| U-C13 | Crit presentation `"\rCritical!"`/`0x4586`, ammo/status display | 2026-12-28a: `0FAE:11AB` sets `flag_4586` via `combat_messages` (`DS:2E38`, default 0) before overkill; `loop_battle_view_draw` renders DS:0x315E; tests v11 + HUD gate. Still OPEN: 183B:24F0 prompt/default + live [2E38], cross-shot lifecycle, ammo/status display |

### Economy / equipment / character

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-E1 | `D390` row layout/meaning, ticker shadow writer, `D33F/D340` threshold writer/post-entry value | M4.4a ref counts D333/D335 decoded; D390 row meaning + ticker shadow/D33F/D340 post-entry value remain OPEN |
| U-E2 | `4F26/4F44` price-table index origins / entry-0 pointer semantics | Byte/table decode + live shop transaction capture |
| U-E3 | Stock masks/prices/holdings/ticker update semantics (`GAME5` cases) | Transaction matrix corpus + live snapshots |
| U-E4 | Equipment slots `0F/15/20`, repair/armor/weapon/clothes/garage/impound/theft edge rules | Static BLD/case decode + live play captures |
| U-E5 | Pilot stats/skills/rank/heal/XP/salvage/Tech outcomes | Scripted training/hospital/salvage captures |
| U-E6 | `C61B/C61C/C61D/C61E/C61F/C623` consumers/strided aliases | Static read/write map + live probe |
| U-E7 | `D55D` finance block bytes and all shop UI geometry | Static reads + live capture/screenshot |

### Audio / miscellaneous / documentation

| ID | Unknown (owner doc) | Resolution artifact / method |
|---|---|---|
| U-A1 | `1FC5` sequencer table / `204B` IRQ/PIT timing / `SIF` stream race | Decided rudimentary SDL2 square-wave playback with event-list selftests; title PC 204B timing decoded 2026-12-27h (PIT0 0x0FFF, 4 ticks/byte, 13.728 ms, 59.744 s; exact microsecond tone lengths); Tandy/SN76489 + cue hardware timing HARNESS/silent-safe |
| U-A2 | EGA animation/timer edge cases (`1F3D:0006`, palette retrace) | Retrace parity test + real-play timing log |
| U-A3 | ~1400 unlabelled Reko functions / engine runtime helpers | Targeted call-site census for reached paths; no blanket claim |
| U-A4 | Stale claims/duplicate docs discovered during work | Same-turn canonical correction + wiki/memory sync + grep verification |

---

## 6. Recommended immediate order (next 10 work orders)

1. **M0.2** build the W3a capture tool + real-play driver + capture fixture
   (unblocks M2 and future combat/title captures).
2. **M1.1** ANM decoder/player + fixtures for `O0–O21`/O15 placement/timing.
3. **M1.2 + M1.3** INFOCOM/BTTITLE/decorations/atlas/dither/music wait +
   first-time/load prompt rendering/key semantics (real SDL screenshots).
4. **M1.4 + M5.3 save subset** live `32B3` load / `35D3` save, cursor/world
   restoration, `GAME1..6` load→save byte identity, then M1.5 O15/main loop.
5. **M2.1 + M2.2** exact block grids (`104E/0BFB/0DF8`) + `phase_render`
   world paint (`1314→18EF→06C3→245C/24D7`), visible MAP1 tiles/palace/border/
   cursor; real-play start→Citadel/Training Center.
6. **M2.3 + M2.4** map sprites, 4-id facing/walk streams + tile animations + exact
   formation/passability/scroll/map transitions (M2.3a–c + M2.4 landed; map transitions
   U-R8 remain).
7. **M4.1** `0FDC:0629` grading + TRAINING mission loop through all eight
   missions/Citadel attack trigger (engine + routing landed `e03ac64`; host
   callback bodies/post-raid BLD remain HARNESS/OPEN).
8. **M3.1 + M3.2** C1b/28DB natural spawner integration + combat executor
   residual closure (full-loop/ledger/corpus gates; M3.1 landed `b74b749`, M3.2
   residual closure + arena setup/render + presentation follow).
9. **M3.3** combat presentation/UI/animations + post-combat/salvage/repair/
   death/restart loop wiring; real-play combat acceptance (M3.3a `4964d7b`
   loop wiring/battle bridge; M3.3b `771aa10` exact HUD/effects; interactive
   turns/remaining presentation OPEN).
10. **M4.2/M4.3 + M5.1/M5.2 + M6 + M7** remaining BLD UI/story buildings,
    economy/equipment/save completeness, audio/ANM edge cases, scripted full
    campaign + original-save acceptance + release gates.
Every work order keeps the 42 existing selftest groups (plus new groups),
26 BLD replay pins, 209-record combat corpus and all differential gates green;
no milestone is accepted on code alone — only on the evidence artifacts and
real user play listed above.

---

## Part II — Historical ring/slice plan and record (pre-2026-12-22)

## H0. State of the union (historical snapshot; live status in README/WIP)

Live ring status, gates and open items are owned by [`README.md`](README.md) (ring table) and
[`../docs/WIP.md`](../docs/WIP.md) (deduplicated open items). Last verified gates (2026-12-18,
`4179684`; updated `198262e`, `a4b4f57`, `df69133`, `9fdb216`, `4eba3c9`, `32fb18a`, `a6cb2f2`, `b5ddf57`, `6a18183`, `d9b48da`, `8da6daf`, `c5e6c77`, `7c51815`, `fc5e45a`, `c0e1faa`, `46d0488`, `8216daa`, `cb0b264`, `42681e1`, `7234fbc`, `558a5ad`, `2722d41`, `1b08411`, `6f74ce4`, `aa362d1`, `ffc9157`, `41e85fc`, `a12fb6d`, `bbcb104`, `2bb1041`, `737b084`, `cecc79e`): clean `make`, `--selftest` 42 OK, `combat_diff.py` 209/209 (`D1 0, D2 0, D3 0`);
`replay_corpus.py check` 209/209 needs the Unicorn venv. Do not duplicate the status table here.

## H1. Strategy: slices, not systems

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

## H2. Phase A — combat testbenches (Unicorn slices vs C)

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

## H3. Phase B — visual rendering compares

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
  counts pinned: 18,14,29,12,13,8,31,6,3,12,5,6,11,3,9,6,7 — corrected 2026-12-22 from
  old hdr-run+1 values 19,15,30,...), (5) combat map
  + units + beams/missiles, (6) shops/UI overlays.
- Constraints discovered the hard way, baked in: adapter-4 boot for Mode
  13h captures (`shot_png.py` is Mode-13h-only); CGA paths need `w4FBA=0`
  boots (0163 precedent); per-frame vs commit-time artifacts distinguished
  (corruption-test pattern).
- Gate B: each scene diff-empty (or explicitly explained deltas).

## H4. Phase C — game-system loops (all aspects)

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
  phase-gate/waits comments; strict dispatch pause later landed M4.2b `54bbcbc`). Combat audit slice landed
  (`2a577ca`: 3986 setter/0D76 clear, 42F6 pre-refresh gate, 1E46 marker ring, SRM2 skew pin;
  v35/v37/v39/v40). World entry F3b landed (`c0e1faa`: world.c/.h MTP parser verified
  offsets, 26-name BLD table EXE 0x3F072, building trigger Y exact (M2.4: party X exact,
  story/NPC X±1), D55C latch, slot
  resolver, loop_enter_bld_slot/name, CLI --bld/--map --enter, TRAINING pin; selftest_bld_world
  → 26 OK groups). World/loop F4 landed (`46d0488`: world session, key dispatch, building
  prompt/entry, restore, `--world MAP1`, Citadel/Training pins; selftest_bld_world_loop →
  27 OK groups then). C6a save container landed (`8216daa`: `savegame.c/.h` 3913-byte
  parse/write/anchors, GAME1..6 byte-exact round-trip, `selftest_savegame` → 28 OK groups
  then). BLD UI small slice landed (`cb0b264`: menu17 selection sync, `11B8:1441` 0/5/10/7 (M4.2a correction; old 0/5/10/5 wrong)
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
  training.c/.h, persistent BldState into staged BLD, group 42; 0629/map later landed
  `e03ac64`/M2); retrace
  pacing + UI clears (`cecc79e`; 70Hz `plat_wait_retrace`, real SDL user play verified).
  BLD roster W1 capacity/active split landed (`2722d41`: cap 16/8/24 vs
  active 8/4/4, active-only stored/saved/backup/3248 preserved, BldSnap field-wise, new
  `selftest_bld_roster_w1` → **33 OK groups**). 11B8:104E prefix+party generation landed
  (`1b08411`: record1/D456, COMMANDO template 0x2B6E7, slot4 alias, 24-slot arrays, RNG
  3 base + per-unit 6&1+19DD+%8, tail `BLD_UI_183B_000A`/0xFFFF no draws; `selftest_bld_104e`
  → **34 OK groups**). BLD outer 0FDC:0008 cleanup landed (`7234fbc`:
  deferred post-FF windows/UI + slot 14 D342/135D:0004 state subset, entry index staging,
  outer ledger/runs, `selftest_bld_outer` → **31 OK groups**; endgame 135D room graphics rest/4CAC
  body/D118/3248 identities OPEN). Unlocks scripted everything (menus, shops, story).
  Next: world render W3a capture/W2 CLI+phase_render hook, C1b spawner integration/28DB,
  11B8:104E tail
  `183B:000A(0xFFFF)` (prefix landed `1b08411`), BLD outer endgame 135D room graphics/4CAC body/D118/3248 identities (ordinary entry scene clip landed 2026-12-27e), exact world step/scroll/wrap/formation/
  passability/deep-water, save loading into loop, world tile rendering + ordinary building entry scene clip (2026-12-27e); endgame 135D room art,
  strict dispatch pause (later landed M4.2b `54bbcbc`).
- **C5 story gates**: `b0057` family + `wE484`, citadel/ENDMECH/WINSCENE
  transitions, win/lose paths.
- **C6 saves**: GAME1-6 load→save→byte-compare round trip.
- **C7 sound (policy decided 2026-12-22):** rudimentary SDL2 square-wave playback
  from original data — title `WWOODBT.SIF` PC stream (`204B:0298`) + decoded cue
  table (`DS:0x5008`/`0800:19BF`) and `E4` hook; event-list selftests and
  silent-safe fallback; exact PIT/Tandy timing HARNESS (see
  this plan M6.2 / Decided audio policy).

Gate C: per-area corpus records + agree counts; scenario diffs vs emulator
for the stateful ones (allowance ticks, shop transactions, day advance).

## H5. Phase D — full-loop integration

Wire rings into the main loop behind `--selftest`-gated phases (existing
pattern): loop → BLD → combat encounter → wrap-up → map, with the
differential running scripted scenarios end-to-end (replay `DEMOFILE`-style
scripts via `[0x3938]` harness where deterministic). Godot stays frozen
until the C loop is green; the Godot port then consumes verified C logic,
not fresh guesses.

## H6. Standing open items (triage, not blockers)

- Halve trigger (sar/08xx): scratch-side hypothesis; A4 static audit scratch-only (live sweep optional).
- Draw-order census gaps: A9 per-site counts closed via ledger (round2 exact); A8 `1AD6` modeled, outer `0D39`/`0D6E` call-conditional; tail gate scratch; single-shot rule draws pinned (`0971`/`09D9`/`0A12`/`0A1A`/`0A42`/`1E52`). Full-loop fixture `full_loop_game5_v1.json` + `full_loop_diff.py` tracked: **FULL LOOP DIFF OK strict** (plan+4 rounds+wrap+32AE/3750/45CE/4554/map_base exact; 0 known-open; 10 negative controls). v31 closes post-round rout draw `183B:0EC2` (`battle_post_round_rout`) and actor `396C` clear `1AE8:1E28`; v32 adds `battle_present_0e4b` cache helper; v33 wires it into executor movement/post-shot presentation (`1AE8:11DF-1286`/`12C7->1631:1F09`, 17BB cursor center `C620<8?C620:4`, 1ECE save/restore, 18EF base) and gates 32AE/3750/45CE/4554/map_base at every checkpoint (10 negative controls; fixture size 127,085 sha `4bccfb90…`). v35/d1acfad implements conditional `1AE8:1AD6` 48B7/ANM raw draw (round2 ledger exact, 0 known-open); presentation-only 240B/06C3/324C/327C confirmed no RNG/gated state; v36 (44c06cb) ports 0FAE:0C63 trailing C614 loop `0EA5-0F1F`; v37/v38 (dc9f9a2) model outer 0D39/0D6E 48B7 gates (`battle_present_post_shot`) and E48E room teardown (`battle_present_room_dummy`, 0E4B once, story slots6/7 copies, no RNG). Closed 2026-12-19 (`2a577ca`): 0BA4/0C71 setter + 0D76 clear, 42F6 pre-refresh snapshot, 1E46 marker ring, SRM2 skew pin. Open: D55E staging/clip identity, marker 0x7C identity/D497/D517, tail scratch-gate attribution, C620 alias writer, room [569A]:0x65B, staged dummy_flag writer, 16AB presentation, manual redraw, original-unbounded guards.
- Slot-swap timing; phantom-hit D3s; E5 per-battle (not per-shot) shapes;
  composer-table population source; `1E37`/`28EB` non-2-adapter behavior.
- Rule: any work order that touches these must leave them *more* pinned
  than it found them, with the evidence in-corpus.

## H7. Work-order template (copy/paste for briefs)

> Port/test [routine] ([SEG:OFF], file [offset], verified [how]). Reference:
> [reko path / bench file / doc section] (read-only). Deliverable: [bench
> and/or C files], corpus records in [file], gate [agree count / FNV /
> byte-diff]. Open items touched: [list or "none"]. Out of scope: [loop
> wiring / Godot / wiki / docs beyond the touched section]. Report: files,
> gate output, D-class items surfaced (never fitted).


### Fresh-new-game start correction — landed 2026-12-27 (70 OK)

- `051B:068F` party layer `409E[i]+D562[i]` = `409A[4+i]+D55E[4+i]`: fresh descriptor
  `0xA6` (8×8 on-foot) at (208,96), replacing wrong descriptor 0 (Locust) from 409A[0]/D55E[0].
- Exact map staging `104E(w)→2DA8(4,1) ramp→1886→1314`; cursor block changes use exact
  32B3/3D40 `world_refresh_block_window`; `ov_exit` mirrors 2DA8 on paint segment;
  `loop_world_set_cursor` syncs formation; SDL keeps/installs `2FE8:0` palette fold.
- Live 11:55 planes raw `FA1BAA06`/map `3622A872`/left `A50BCF3D` and `map_mcp.png` mapped
  `3C775705`/map `20C3C435` both match our fresh 4-frame render 64000/64000. Pins map-only
  `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B`; PPM md5
  `c0067d448630bb05953802f108af1551`; HUD real-map battle view `CC4C1847`.
- Corrected city map blocks old straight 23L+89D at prop `0x79`; BFS route (167 steps) +
  Right triggers Training Center (group 51/group 70/training). v60 fresh forced encounter
  keeps mask/draws/rejects but 28DB no-engage (rounds/shots 0). New group 70
  `selftest_fresh_start` -> **70 OK data+no-data**; real SDL full startup to MAP1 verified.
  OPEN: animation phase varies per instant. (Render-only MTP page refresh/WorldMap tables
  closed 2026-12-27b; building prompt window7 + entry scene clip closed 2026-12-27e.)


### World page-transition runtime table refresh — landed 2026-12-27 (71 OK)

- `world_traverse_exact` follows exact `0800:218F` order using new `map_window_scroll_step`
  per-axis calls: vertical scroll -> `world_process_refresh_queue` (9F3/9F6 -> `OV_CELL_TABLE`
  map -> full `bld_invoke_0800_2da8_host` MTP read/tables/ramp/8 shared-RNG stock draws +
  `map_window_1886`, clear slot) -> horizontal scroll -> drain again -> 1314/1DF8; exact 1DE9
  page synced from paint after every moved step; `s_world_paint_w` updated.
- `world_map_apply_raw` (new `WorldMap.tile_cap`) syncs runtime WorldMap tables/tiles from
  the 2DA8 host; `loop_2da8_grid_ramp` updates exact+paint pages; GAME5 `refresh_after_load`
  promotes WorldMap to MAP5 (old GAME5 paint MAP1 OPEN closed).
- New group 71 `selftest_world_page_tables`: apply_raw MAP1/MAP5 round-trip/truncated; real
  C4→C3 MAP5 queue load (WorldMap 32×32/slot0=5/Mechit-Lube/0x022C,0xC008; BldState tables;
  calls=1/rng_draws=8/file=MAP5.MTP; RNG +8; codes sync; paint stable); diagonal down+right
  0B7F/607F→0C00/7000 drains vertical w=0x7B→0x8A MAP2 cell6 then horizontal w=0x7C→0x7D MAP3
  cell5 (calls=2/rng_draws=16/last_map=3/last_cell=5; final WorldMap MAP3 0x0D36,0x7038;
  RNG +16; codes sync); CC→CD empty no map/RNG; GAME5 refresh MAP5. **71 OK data+no-data**;
  70 prior/26 BLD/fresh/HUD/save pins green. OPEN direct harness paint-only jumps/full save matrix.

### Direction-label consumer + 8-way normalized world movement — landed 2026-12-27c (71 OK)

- `world_dispatch_key` canonical+`0D1D` normalizes input and dispatches all 8 `DS:0x160`
  directions (arrows + PgUp/Home/End/PgDn diagonals + W/A/S/D/numpad aliases), calls
  `world_facing_key(dir)`, `loop_world_repeat_key(dx,dy)` (exact) or `loop_world_step`
  (legacy), then if `D55C` clear (deep/trigger latches 0, not BLD/prompt) prints the matched
  `world_direction_label` into window 4 via new `world_panel_print_direction` (1E56:03F5
  CR/end-flush/07CB scroll; persistent `WorldPanel.win4_cx/cy`, reset by clear).
- Added `KEY_PGUP/KEY_HOME/KEY_END` (+ SDL PageUp/Home/End). `walk1` GAME5+"South" panel
  gate now matches **AF82112F** (all data checks green, zero skips). Group 71 checks C4→C3
  label "West" and diagonal `KEY_PGDN` label "Southeast" with MAP2→MAP3 split drain.
  Real Xvfb/SDL `--new-game --frames 90` + xdotool Right: panel-other unchanged, window4
  85 white-on-black pixels around (8,16); map scrolls. **71 OK data+no-data**; gates green.
  OPEN: direct harness paint-only jumps/full save matrix; other window4 writers beyond
  O15/direction label.

### Emulated-original world visual parity — verified 2026-12-27d (72 OK)

- Live Spice86 `UNBTECH.exe` (EGA adapter 3/drive 3/title Enter/first-time Enter -> fresh
  MAP1) paused GC[4] 4-plane dump -> 320x200 EGA-index frames (no palette fold).
- C vs original all byte-identical 64000/64000 across 3 `240B` animation phases:
  fresh (`FA1BAA06/A10B8F3E/628AA36B`, cursor 0C45/C019, 35cr); right (`FAA3BBCB/B1849540/
  58D7BA32`, cursor 0C46/C019, 50cr, window4 `"East"`); right+pgdn diagonal
  (`0888B2C1/B604A143/14BDD7B0`, 0C47/C01A, window4 `"East"`/`"Southeast"`) — 9/9 frames
  0 pixel diff. New group 72 `selftest_world_visual_parity`; required fixture
  `fixtures/runtime/world_visual_parity_v1.json` (manifest `world_visual_parity_v1`);
  local original/C frames + side-by-side PNGs `/mnt/data/opencode/world-visual-verify/`.
  **72 OK data+no-data**; gates green. Scope next: title/O15/prompts and deeper
  selectors/combat capture matrix.

### BLD entry scene clip + Citadel/Request-Katrina original-frame parity — landed 2026-12-27e (73 OK)

- **Verified entry flow:** `0FDC:008E..00AC` reads the 26-byte table `DS:0x141A[bld_index]`
  (file `0x3B5CA`, fixture `DS_141A_bld_scene_anm`, sha `710b0d54…`): `0,17,0,21,21,18,0,0,
  18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0` — CITADEL(1)→O17, REPAIR(5)/GARAGE(8)→O18,
  PARTY(11)→O19, ARENA(10)→O20, WEAPON(3)/ARMOR(4)/WEAPON2(15)→O21. Nonzero calls
  `0800:48B7(scene,1)` before `0FDC:01C0`: builds `"O<decimal>.ANM"`, always consumes one raw
  `207F:0BC0` draw, gate forced for index>7 (all table values), frame 0 drawn at window 4
  `(8,8)` over the retained world panel; outer epilogue `0FDC:015D` clears window 4.
- **Prompt/entry fix:** world prompt `0800:1C12:1E02` uses `1CD3:17C6` = window 7
  `(14,10,25x5)` select + clear + 9-patch frame 0, then `DS:0x430`/name/`DS:0x444` + `1A13(1)`;
  old C used window 0 full-screen clear and `render_clear(0)` in prompt answer, wiping the
  panel/map. `135D:0004` is endgame ENTRANCE arg 0x14/D342 Star League cache room reveal only
  (`0FDC:018C/01B7`; STARLEAG.ICN→A400/w3988=2, `0AB6`, recursive `0FDC:0008(0x17)` INSTRUCT),
  not ordinary interiors.
- **C:** `loop.c` adds `s_bld_scene_anm[26]`/`world_entry_scene()`/`loop_world_bld_scene_index`/
  `loop_world_scene_plays`/`loop_world_scene_last`; call in `loop_world_enter_name`;
  `world_prompt_begin` window7; prompt answer no full clear; outer clear resets
  `WorldPanel.win4`.
- **Golden/tests:** live Spice86 4-plane EGA-index frames: Citadel entry FNV `F7B1CBB7`
  (md5 `169a875d…`, sha `7d944e14…`), Request Katrina FNV `93D5B540` (md5 `d544c566…`,
  sha `702c3b70…`), O17 88×88 crop FNV `AF24C68A`. C matches both full 320×200 frames
  **byte-identical 64000/64000** (0 differing pixels). New required fixture
  `fixtures/runtime/citadel_scene_visual_v1.json` (manifest `citadel_scene_visual_v1`);
  local frames `/mnt/data/opencode/citadel-visual-verify/`. Group 73 `selftest_citadel_scene`
  checks table/EXE bytes, O17 crop, one entry RNG draw, both frame FNV pins, wait-hold
  blocking -> **73 OK data+no-data**; 72 prior groups/26 BLD pins/fresh/HUD/save/action pins
  green. HARNESS/OPEN: entry clip 50-retrace pre-delay/frame waits collapsed to final shown
  frame; direct `--bld`/`loop_enter_bld_name/slot` does not route world-entry scene clip;
  endgame `135D:0004` room graphics/0AB6/D118/3248 identities remain partial OPEN.

### Citadel Talk to others blocking flow + world NPC 24C2 walk — landed 2026-12-27f (74 OK)

- **Interactive blocking talk:** F5 case 0x0C now stages nested key/menu waits when the real
  loop has `wait_hold` (`BldState.blocking_ui`, `talk_wait` KEY/MENU14, `bld_talk_continue`);
  loop bridge renders/drives the waits (`bld_bridge_enter_nested_talk`, menu 0x14 row/selection
  sync) and resumes the interpreter past F5 on completion; legacy/headless synchronous path
  and 26 BLD pins unchanged. Original captured frames (live Spice86 EGA adapter 3, 4-plane
  A0000) match C byte-identical 64000/64000: Nobody + FB wait FNV `AAAB7A7E`/md5 `396769e5…`;
  after-key menu8 row3 `AB41F65B`; NPC list with slot1 `b8=0x12,b9=5` `4DB27C0B`; selected
  NPC row0 dialogue + wait `A02EA051`. Required fixture `fixtures/runtime/citadel_talk_visual_v1.json`
  (manifest `citadel_talk_visual_v1`), local `/mnt/data/opencode/talk-visual-verify/`.
- **World NPC 24C2/pathfinder:** `world_anim.c`/`bld.c`/`loop.c` port the real 1631:0006
  step/blocker (`loop_world_move_0006`, `loop_world_blocker_16ab`) over the live 1DE9 window
  rebuilt by `map_window_rebuild_1314`, with gate `w0150`, shared stall timer/parity
  DS:0x315A/0x315C (0x64/0 initial), turn table, occupancy scans. Fixed signed dx/dy
  thresholds (`0xFF80` X; `0xF080`/`0x0F80` Y) then `+0x1A`/`+0x0C`. Mirrored unified
  `4024/4056` and `4014/4046` aliases of `4004/4036[8..23]` at new-game/2DA8/104E/combat
  141A/4024 sync/all 24C2 stores. 051B now draws story/NPC slots only when unified `b9==0`
  (`D1F9` aliases b9; old inverted gate and `d1f9` field removed).
- **Tests:** group 74 `selftest_citadel_talk` checks four original frame hashes, blocking
  key/menu state, selection retention, and real MAP1 walk: slot4 expiry to 0C45/C014, 16 Right
  cursor to 0C55/C019, 24C2/1631:0006 walk/arrival t=104 at 0C66/C014 -> `b8=0x27`,
  `b9=0x17`, dest 0C11/C059, aliases cleared. Groups 49/50/60/61 updated for alias/gate
  corrections -> **74 OK data+no-data**. OPEN/HARNESS: natural full live 24C2 walk frame
  sequence not captured (forced-state render + settled state captured 2026-12-27i); per-map
  waypoint/lookup tables beyond MAP1 staged only.

### Map-animation cadence / original idle-retrace gate — landed 2026-12-27g (75 OK)

- **Original decode:** `fn0800_0000` clears `[bp-0x12]` each iteration; when
  `fn1F3D_002F()==0` (no key, `[3938]==0`) it calls `fn1F3D_0006(1)` -> `207F:0B40`
  one vertical retrace, decrements `[bp-0x1A]`, and `JNS 0800:020A` skips phases 2-6
  (timer/encounter/economy/`240B`/`24C2`/`1314/18EF/051B/06C3`/BLD) while the result
  is non-negative. `l0800_044A` reloads `[bp-0x1A]=0x0A` before `240B`; initial value is
  0. So active map render/animation spins happen every **11 vertical retraces**
  (~157 ms min at 70.086 Hz; ~6.37 Hz), or immediately on key input; `24C2` every 3rd
  spin (~33 retraces, ~471 ms min). Live Spice86 fresh-MAP1 `w5800` capture: 26
  transitions/5 s, mean 0.1938 s (min 0.1806, max 0.2068), required fixture
  `fixtures/runtime/world_anim_timing_v1.json` (manifest `world_anim_timing_v1`,
  sha `9c4438e9…`, 3156 B).
- **C fix:** `loop.c` adds `loop_idle_spin_step` / `LOOP_MAINLOOP_IDLE_RELOAD 0x0A`;
  normal-world `loop_run` waits one retrace per no-key iteration and skips active
  phases until release (then reloads 0x0A before `phase_render`); key input forces an
  immediate active spin; modal owners (BLD/quiz/prompt/menu/mission) keep per-retrace
  service cadence. `D320=0xFF` cooldown corrected to 255 active spins ≈ 40 s idle.
- **Tests:** group 75 `selftest_world_timing` (initial zero active, reload 10 => ten
  skips + 11th active, key immediate, NULL guard); C probe 300 iterations = 4.215 s /
  phase 1 (~28 active spins); real Xvfb/SDL Citadel/Talk frames unchanged. **75 OK
  data+no-data**; prior 74 groups/26 BLD pins/fresh/HUD/save/action/Talk pins unchanged.
  OPEN/HARNESS: no wall-clock render-cost modelling beyond vertical retraces; live
  cadence includes emulator render/poll overhead.

### Title SIF music timing (204B PIT0 0x0FFF) — fixed 2026-12-27h (75 OK)

- **Original PC path:** `204B:0048` (file base `0x1B8B0`) hooks INT8 -> `204B:0020` and
  programs PIT ch0 mode 0x36 divisor `0x0FFF` (291.375 Hz, 3432 us/tick). `204B:0020`
  calls far `[cs:0016]` every tick. `204B:0306(1, off=244B, seg=246C, reload=4)` calls
  `204B:0233` (stream ptr/reload4) and sets `[cs:0016]=0x0298`. `204B:0298` advances
  one `WWOODBT.SIF` byte every 4 ticks: `13.727998 ms`/event (~72.845/s), 4352 bytes =
  **59.744 s**. Bit7=rest (PIT divisor `0x000E`); else note via `204B:0121` table and
  `divisor=(1193182/base)<<(8-octave)`; `00 xx` escape, `00 00` end -> `204B:0179`
  speaker off/pointer 0x0186. Old C used default 18.2 Hz PIT tick (54925 us) -> 219.7 ms
  /956.1 s, 16x too slow. Tandy `02E4/024F`: 4 bytes/event reload 0x14 (20 ticks) ≈74.67 s.
- **C:** `STARTUP_PIT_HZ`, `STARTUP_TIMER_DIVISOR 0x0FFF`, `STARTUP_IRQ_US 3432`,
  `STARTUP_EVENT_US 13728`; exact PIT note Hz (`0x4C` -> 1319); `StartupTone.us` +
  `PlatTone.us` exact microsecond playback; group 44 checks 4351 events at 4187
  retraces, 4352/ATTRACT at 4188. Required fixture `fixtures/runtime/title_music_timing_v1.json`
  (manifest `title_music_timing_v1`, sha `71771d5a…`, 3364 B); **75 OK data+no-data**.
  OPEN/HARNESS: Tandy SN76489 path/cue PIT timing approximate; square-wave backend not
  cycle-exact.

### NPC world visibility (sign-extended cull + 409A alias) — fixed 2026-12-27i (75 OK)

- **Causes/fix:** `0800:0848` `83 7E E8 8D` sign-extends imm8 `8Dh` to `-0x73` (not
  `+0x8D`; same bound at `2A93` `0800:2BC5` `83 7E FA 8D`); `overlay_window_cull` lower
  bound fixed to `-0x73`. `409A[16..23]` aliases `40AA[0..7]`/`40A6[4..11]`; new
  `bld_pos_409a_aliases()` mirrors `pos_40a6`/`pos_40aa` at 4DC7, 2DA8, combat
  `141A`/`bld_return`, `world_anim_sync_party`. Fresh NPC descriptor is `0x10+0xFE=0x10E`
  (24C2 stream `0x14` → `0x112`), not `0xFE`; combat 141A's `40AA=0x10` overwrites
  `409A[16..23]` (group 60 corrected).
- **Evidence/tests:** required fixture `fixtures/runtime/world_npc_visible_v1.json`
  (sha `7cb3bb5a…`, 5583 B; manifest `world_npc_visible_v1`; anchor
  `WORLD_NPC_CULL_0800_0848` file `0x3c48` len `0x3a`) records live forced-state render
  descriptor `0x10E` 8×8 at `(104,96)` (25 map pixels changed) and live settled state
  `slot4 b8=0x12,b9=0, 4004[20]=0C5F/C017, 409A[20]=0x14` → id `0x112`. Group 70 checks
  fresh step4 visible NPC `0C45/C014` id `0x10E` at `(208,56)` frame `A639913F`, then
  step88 settled live state/pins; group 72 pre-rolls 90 phase_render spins to settled
  state then 9/9 live frames 64000/64000; group 49 adds `-0x73`/`-0x74` cull and `0x10E`
  pixel checks. **75 OK data+no-data**; all gates green.
- **OPEN/HARNESS:** natural full 24C2 walk frame sequence from boot not captured frame-by-
  frame; off-window NPCs freeze until cursor approaches; per-map schedule rows beyond MAP1.


### ComStar blocking stock picker + 1543:0CDE numeric editor — fixed 2026-12-27j (76 OK)

- **Root cause:** `bld_disp_stock` called synchronous `menu_cb(7)`/`number_cb` inside F5
  dispatch; in real play the picker returned the current fixed row and `bld_number_headless`
  returned 0, so stock choice/quantity could not be entered. Event bridge also left
  `BldState.text_y/draw_col` stale and `1631:1FDF` only recorded the UI id.
- **Fix:** `bld.c/.h` split stock prompts/menu/finish and added blocking continuation state
  (`BLD_STOCK_WAIT_MENU7`/`BLD_STOCK_WAIT_NUMBER`, `stock_buy`/`stock_sel`/`stock_num_len`/`stock_num_buf[8]`,
  `bld_stock_wait_kind`/`continue_menu`/`number_key`). Shared menu7 row semantics
  (Buy→DefHes row0, Sell→NasDiv row1, last pick persists) and raw-key 1543:0CDE editor
  (digits len<7 leading-zero collapse, Backspace, ESC reset, Enter accept). `loop.c/.h`
  adds `LOOP_BLD_PAUSE_STOCK_MENU`/`LOOP_BLD_PAUSE_STOCK_NUMBER`, per-pass `text_03f5_len`
  + `text_fill_rect_1fb` erase band with live window geometry, FE/FD/F0/03F5 cursor/geometry
  sync into `text_x/text_y/num_*/draw_col`, `1631:1FDF` left-panel credit redraw, exit sync,
  and SDL Backspace/Escape/numpad mappings. Legacy sync path/26 BLD pins unchanged.
- **Tests/real play:** new group 76 `selftest_comstar_interactive` (all 3 stocks, wrap,
  defaults, digit/backspace/ESC/7-digit/leading-zero input, buy/sell/clamps/gates/zero,
  prospectus, Talk to others, live `1FDF` panel refresh, exit sync) => **76 OK data+no-data**
  (no-data 122 skips). Real Xvfb/SDL fresh MAP1: 33 Right + 5 Up -> ComStar prompt -> Return
  entry menu -> Inspect accounts -> Buy picker all 3 stocks -> `1,2,Backspace,0`=10 NasDiv
  (panel 35→25 vs stale account 35) -> `9,9,Escape,4`=4 BakPhar (25→21) -> Sell default
  NasDiv row1, 3 sold (21→24). All gates green (make/CMake 0 warnings, ASan/UBSan/LSan,
  combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141,
  fixture/BLD tools, diff-check). Open/HARNESS: non-stock F5 0x2C ammo qty was fixed
  2026-12-27k group 77 (blocking REPAIR ammo path); 1543:0CDE raw selector identities
  inferred; no original-frame FNV for ComStar screens yet.


### REPAIR/Mechit-Lube ammo purchase blocking F5 0x2C — fixed 2026-12-27k (77 OK)

- **Second 1543:0CDE caller:** `11B8:1762` (REPAIR.BLD menu row3 "Buy 'Mech ammunition")
  uses the numeric editor for ammo rounds per ammo-using weapon; Dr. Tellhim/HUT has no
  numeric input. Previously the real world path still used `bld_number_headless`, so ammo
  quantity was always 0.
- **Fix:** `bld_disp_1762_blocking` + `BldState.ammo_wait/stage/i/raw/damaged/found[10]/
  diff/price/num_len/num_buf[8]`, public `bld_ammo_wait_kind/continue_menu/number_key/
  key_dismiss`; loop pause kinds `LOOP_BLD_PAUSE_AMMO_MENU/NUMBER/KEY` drive 1467:0B98
  party menu 0x17 (candidate story-name lines), 0CDE prompt/render, and full/carry/money/
  no-ammo/damaged key waits. Exact per-round price table `0A 0F 19 1E 1E 3C 50` (raw 0x18
  constant 2), signed capacity clamp, credits/ammo byte update, 1FDF per round + final.
  Legacy sync path/26 BLD pins unchanged.
- **Tests:** new group 77 `selftest_repair_ammo_interactive` (two-mech party menu, WASP
  LRM10 qty12->clamp8 = 120cr, LOCUST LRM5 qty5 with 25cr buys2 and blocks out-of-money
  residual, full magazine, no-ammo, damaged-only, Leave credit sync) => **77 OK data+no-data**
  (no-data 123 skips); gates green (make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff
  209/209, ai_diff OK, full_loop 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools,
  diff-check). Open: ammo screens not yet original-frame FNV pinned; D324 party-menu
  pilot/mech formatter completed 2026-12-27l; 1762 damaged-weapon OOB closed 2026-12-28b (`bld_ammo_weapon_ok`/`bld_ammo_price_for` bounds + raw sweep); raw 0CDE selectors inferred; crit presentation flag/DS:2E38 gate added 2026-12-28a (see U-C13).
