# BattleTech CHI — C recreation (`btech-c/`)

A from-scratch C99 + SDL2 recreation of BattleTech: The Crescent Hawk's Inception
(1988), built the way the original authors built it: **main loop first, then grow
outward in a spiral**. The original is Microsoft C 5.0 (detected by Reko), so C is
the nearest possible vehicle — decompiled routines transliterate almost directly,
and `stdint.h` reproduces the original's 16-bit arithmetic exactly.

Canonical spec: [`docs/engine/main-loop.md`](../docs/engine/main-loop.md).
Address mapping: runtime `file - 0x1C30` = live linear; resolve by byte signature.

## The spiral (each ring gated by T3 differential vs the emulator)

- [x] **Ring 0 — main loop + video + input (this scaffold).** `main.c` runs the
      6-phase loop with stub phases; SDL2 window shows the live 320×200
      framebuffer; `--dump-fb` writes it as PPM for headless verification.
- [x] Ring 1 — timer + economy tick (`phase_timer`, `phase_economy` real logic).
- [x] Ring 2 — tile decode + 1bpp composition buffer (`assets.c` library only; no loop wiring).
- [x] Ring 3 — border strip (`06C3` dispatch; adapter-specific per `w4FBA`).
      `src/blit.h/.c` library only (dispatch + `1CB8` planar branch + `24D7`
      row loop + `0163` XLAT expander incl. CGA path; the EGA tail skips `0163`
      in the original); pinned by `--selftest` (branch/args,
      SI=0xA17F/DI=0x1F74/DX=0 finals, 21600/5400-byte geometry, no strays).
- [x] Ring 4 — BLD interpreter core (`0FDC_01C0` + `1CD3` dispatch table).
      `src/bld.h/.c` (raw-file loader `bld_load_raw`: 2-byte LE payload length +
      payload copied to staged `BLD_BASE=0xA0` and decrypted; original
      `fn1F3D_063B`+`fn0FDC_1D30`; absolute-`_ip` fetch/dispatch, all 28
      opcode bodies, ED 8-slot signed unit check, F9 explicit bounds, F3
      `ip+2` table base, no implicit OOB slack) + **resumable replay**
      (`bld_run_yield`/`bld_resume`, `BldState.ip`, yields at F2/FB/FC/F5/FF
      text flushes and F6/F9 input callbacks; one-shot `bld_run` unchanged);
      pinned by `--selftest` (26 corrected replay pins, resumable
      BARRACKS/FROB equivalence, perturbation, loader/ED/F9/OOB tests).
      `loop.c phase_bld()` advances a **harness-staged** decrypted BLD session
      one yield per frame (`loop_stage_bld`/`loop_bld_state`); default startup
      is a no-op — interactive menu/Yes-No and all 47 F5 dispatch cases 0x01..0x2F implemented (state/UI split; UI small slice menu sync/1441 ledger/2DA8 state/0CDE editor landed `cb0b264`; remaining delegated 0629(8)/104E/endgame 135D room presentation/4CAC body documented OPEN; 0629 later landed M4.1 `e03ac64`).
      **Text-window library** `1E56:0281/0388/03F5/07CB` (`TextWindow`,
      `text_window_load/clear`, `text_03f5`, `text_07cb`) landed in `font.c/.h`
      with BARRACKS yield integration selftest (60 OK groups; BldLink/F2/FB + dispatch slices B/C/D1/D2 + room push/pop + hospital 0x18 + heavy 01/29/0C/1E/2D + arena 0x23 + runtime F1/F2/F3a hardening + world entry F3b + world/loop F4 + C6a save container + BLD UI small slice + L-AI-1 phase_combat AI plan + BLD outer cleanup + L-AI-2 map staging + BLD roster W1 split + 11B8:104E prefix + L-AI-3a post-combat state + world render W0/W1 + W1a ICN/0260 + L-AI-3b1 death/restart subset + C1a spawner library + L-AI-3b2 salvage/swap subset + slice 1A exact new-game startup/dither/2DA8/051B/font + slice 1B Training written quiz/TRAINING opening user play + 70Hz retrace pacing/UI clear + M1.1 ANM decoder/player library/O15 timing + M1.2/M1.3 title/boot presentation + first-time/load prompts + load menu + rudimentary SDL audio + M1.4 live GAME1-6 save load/write subset + M2.1/M2.2 block grids/phase_render MAP1 paint + M6.2a cue sequencer/E4 hook + M2.3a world left EGA panel/O15 window persistence + M2.3b MECHSHAP 376 sprites/0377 blit/051B-2A93 overlay + M2.3c 1732/240B/24C2 world animation + M2.4 traversal/passability/deep-water/formation/scroll + M4.1 mission engine/TRAINING routing + M4.2a BLD helpers/tails/contracts + M4.2b BLD runtime/sound hooks + M4.3a story-hub buildings + M4.3b service/amenity buildings + M4.3c cache/endgame buildings + M4.4a map transition/story-state closure + M3.1 natural encounters/spawner integration + M3.2a combat integration closure added). **Render event bridge**
      (`f6810ec`): verified `BldEvent`/`BldEventSink` (TEXT/WINDOW/CLEAR/FRAME/
      CURSOR/WAIT/DISPATCH/HALT/SOUND) emitted at original opcode sites while
      legacy harness text/yield/FNV stream stays pinned; embedded static
      descriptor table `0x2B9B0`/`0x368` + `TextWindowTable`/`text_window_select`
      save-back; `loop.c` bridge drives window select/clear/cursor/`text_03f5`
      and records frame id/event counts. BARRACKS opening draws in static id6
      before F9 yield. **Interactive input** (`198262e`): `1E56:0B5E` highlight
      menu (`text_menu_*`, menu records, `2B87` XOR bar, `0D1D` normalization),
      `0800:1A13` Yes/No (`text_yesno_*`, verified prompt strings, `text_03f5_len`),
      staged key queue + interactive mode APIs in `loop.c` (default OFF keeps
      legacy auto-resume/FNV pins; interactive pauses at F9/F6/FB until keys).
      BARRACKS Down->Enter -> target 0x0094 tested. **FA 9-patch frames**
      (`7e412fc`): `text_frame_*` ports `1E56:0004/01E7`/`207F:275C`, embedded
      verified BTBORDER 8-cell page (256 B; original `207F:22F8` signed-repeat
      RLE fixed, FNV `0x06efbe26`), frame ids 0..4 drawn via FRAME event.
      **F5 dispatch slice A (`78bb47b`):** `BldDispatchCb`, `BLD_YIELD_DISPATCH`,
      `bld_dispatch_state` pure-state cases `0E/10/11/16/19/1A/1C/1D/1F/25/2F`,
      `BldRoomState` staging, FF outer `1CD3:0004(0x0E)` once via dispatch
      (`loop_bld_set_dispatcher`, `loop_bld_post_ff_dispatches`); default NULL
      keeps legacy pins. **BldLink + F2/FB waits (`a4b4f57`):** opt-in shared
      RNG/frame/key callbacks (`BldLink`, `BldState.link`, `loop_bld_set_link`/
      `loop_bld_link_game_rng`/`loop_bld_wait_ticks`, `bld_rng_seed_new_game` =
      25 13 90); F2 counts 50 retraces + drains keys, FB implements 0x48/0x50/
      pending discard/timeout; NULL keeps 26 pins. **F5 dispatch slice B (`df69133`):**
      text/display cases `02/04/0A/24/26` emit `BLD_EV_PRINT`/`WINDOW_FG`/
      `DRAW_TEXT` (arg2/arg3 appended to BldEvent), `BldPrintSource` verified
      EXE strings, `bld_format_num16/32` (207F:3BB6/3BD2 signed base-10),
      `font_draw_00d5` direct draw, adapter/unit_id_counter fields; pilot-table
      11..51 and out-of-range slots OPEN (NULL payload). **F5 dispatch slice C (`9fdb216`):**
      state cases `03/0F/15/17/1B/2A/2B/2E` (marker arrays D457/D497/D4D7[64],
      d55e[4], BldPosRec/pos_save_x/y/pos_src staging, single cursorY++ on 2A)
      plus UI-request cases `12/13/14/27/28/2C` emitted as `BLD_EV_UI` (`BldUiId`;
      helper bodies OPEN, no RNG drawn; 0x28 D334 if w014a==0); `loop_bld_last_ui_id/arg`.
      **F5 dispatch slice D1 (`4eba3c9`):** cases `05` training purchase, `06` stock
      display, `09` armour buy, `0B` weapon buy, `0D` unit-slot menu; verified
      training/level/skill/stock strings, `menu_sel[0x29]` + menu17/text_x/y/stock_count
      staging, UI `0FDC:13DE`/`15E6` (arg1/arg2), case 0x09 no-dec correction.
      **F5 dispatch slice D2 (`32fb18a`):** `07`/`08` stock trading (`menu_cb(7)`,
      `BldNumberCb` 1543:0CDE, u32 holdings `state[0x68+4i]`, credits +/-, draw_col/text_y
      draws, 35 appended verified PRINT sources) and `20` armour repair (`4DDC`/`4F3E`
      by type-1, nested case 0x0A, `yesno_cb`, per-point repair loop, key waits via BldLink).
      **Room push/pop (`a6cb2f2`):** cases `21`/`22` (0FDC:1C9B/1A26) with
      `BldRoomState.story_backup/saved_primary/secondary/unit_backup/cur_story/room_active`,
      static LOCUST template file `0x2B570`, 1467:0B98 party-menu model, clear+prompt/PRINT
      events. **Hospital (`b5ddf57`):** case `18` + `1431:000A` (fees, 25cr fail
      quirk, D335 cooldown, doctor max `C61E`, nested `0x17`, 2601 dice/1D6 rejection via
      `bld_rng_draw`, C623 cap, `BLD_UI_0800_4CAC`). **Heavy `6a18183`:** cases `01`
      (static 2965 templates/UI requests/24 passes) and `29` (equip swap `15E6` + HP clamp),
      plus public `bld_room_restore` = `0FDC:1B41`. **Heavy2 (`d9b48da`):** `0C` building
      talk (map4602/npc_name/bldg_name/menu14_rows staging, 8 bump+16 activity strings,
      one conditional raw RNG), `1E` originally UI request `BLD_UI_11B8_104E` (prefix+generation
      landed `1b08411`; tail `BLD_UI_183B_000A` OPEN),
      `2D` `w4fbc` 0→1 + `BLD_UI_1CD3_2D` transition request. **Arena `0x23` (`8da6daf`):**
      all 47 F5 cases now have bodies; arena P1 prefix + D32F normal/escape split +
      story matrix + `0FDC:1B41`/UI delegation (models 48B7 and 137F single raw RNGs).
      **UI small slice (`cb0b264`):** public `text_menu_set_selection` + `bld_menu_cells_in`
      menu17 rows+selection sync (record +2 top OPEN); `11B8:1441` draw ledger 0/5/10/7 via
      `bld_rng_draw`; `0800:2DA8` state subset (`w0150` 0x55/0x21 when signed first arg v==0x0E,
      D346 0/1, `[014C]==0` 8 draws pos_rec/pos_save/397C/40AA, host tables + graphics OPEN;
      new snapshot fields); `1543:0CDE` internal `bld_number_edit` fallback with BldLink keys
      and WINDOW_FG 2/1->0F (M4.2a later adds per-pass buffer print + erase geometry);
      arena value3 draw pin 2->7 (M4.2a corrects ledger to 0/5/10/7, value3 total 9 draws).
      **Runtime F1 (`c5e6c77`):** `loop_bld_state_mut`, `loop_bld_set_number_cb`, synchronous
      nested menu/YesNo key-queue callbacks, `w4FBC` mirror, scripted FB skip; real
      `WEAPON.BLD` replay pinned (Enter/Enter; WAIT=0 because menu 0x0F target 0x16D5 is
      EXIT). **Runtime F2 (`7c51815`):** length-bounded `text_03f5_len` PRINT bridge,
      `text_menu_set_rows` menu17 row sync + confirmed-row writeback to `menu_sel`, `loop_bld_feed_event`
      test hook, real THEATER(F6 N)/ENDMECH(0x2D w4FBC)/ARMOR/COMSTAR/FROB replay pins (all
      25 OK groups then, 26 after F3b, WEAPON legacy pin unchanged). Open: remaining delegated
      UI bodies/variable RNG (`0629(8)`/`0D49`, `11B8:104E` tail `183B:000A(0xFFFF)` after prefix landed, live arena fixture),
      2DA8 graphics/host tables; record +2 top sync/E4 hooks/FB [458C] recorder/'h'→'H'
      (not F10)/wait `[32AC]` phase/4CAC body later landed M4.2a/M4.2b; BLD outer endgame 135D room graphics
      body/D118/3248 identities, strict
      dispatch pause API, full world movement/formation/passability/save loading/interior
      wiring, MTP header byte semantics. **World entry F3b (`c0e1faa`):**
      `world.c/.h` MTP parser (verified offsets 0x00/0x03/0x04/0x05/0x85/0x185/0x1A5/0x1C5/
      0x1E5/0x205/0x215/0x21D), 26-name BLD table EXE 0x3F072, slot resolver (0x12/>=0x16
      bypass), building trigger (Y exact; M2.4: party X exact / story X±1; D55C latch), `loop_enter_bld_slot/name` +
      CLI `--bld`/`--map --enter`, TRAINING pin (text FNV ec9bc5ab, trace 3a8baee2),
      `selftest_bld_world` → 26 OK groups data/no-data (21 skips no-data).
      **World/loop F4 (`46d0488`):** loop world session APIs (`loop_world_load/unload/
      map/set_unit/unit/trigger/prompt_*/step/enter_*/bld_active`), `loop_dispatch_key`,
      arrow step/trigger prompt (`0800:1A13` text_yesno)/enter BLD (interactive+RNG link+
      dispatcher)/key routing/terminal restore, CLI `--world MAP1`; one-unit step bounds-
      only HARNESS (passability/scroll/formation beyond unit0/open; world tile rendering
      still heartbeat). `selftest_bld_world_loop` → 27 OK groups (Citadel 6E147638/
      D8E087D7, Training 067A63DD/BC4B4FC0). **C6a save container (`8216daa`):** new
      `savegame.c/.h` (0xF49 = 0x0C version + 0xF44 body [0x3092]:C614..D557 + LE cursor
      X A44B/Y A44D), `savegame_parse/write`, typed anchors/accessors, synthetic + all six
      `original/saves/GAME1..6` 3913-byte round-trip + GAME5 anchors; `selftest_savegame`
      → **28 OK groups** at C6a; full body map/load→save live identity OPEN. **UI small slice
      (`cb0b264`)**: menu17 selection sync, 1441 ledger, 2DA8 state subset, internal 0CDE
      editor; `selftest_bld_ui_small` → **29 OK groups** at UI small (30 now after L-AI-1).
      **L-AI-1 (`42681e1`):** optional `LoopCombatPlan` AI mode (default SCRIPTED unchanged),
      formation deltas DS:3A16/1E/26/2A (file 0x3DBC6, fixture `DS_3A16_formation_deltas`)
      plus explicit positions, records staging, `battle_run_round_ai`+`battle_post_round_rout`
      under `combat_active`/sides/64-cap, credits D370 sync through wrap-up, combat before
      economy; `selftest_loop_combat_ai` → **30 OK groups** at L-AI-1 (derived pins 6 rounds/
      6 shots/RNG 472F07/694 cr, seed9 5/5/D7E421/641; twin deterministic; audit probe
      1/7/f88978 unreproduced OPEN). **L-AI-2 (`558a5ad`):** `BattleTileMap.col/row_off` +
      `battle_map_update_base` all 1DF8 words; `LoopCombatMap`/`loop_stage_combat_map`
      host-staged 1DE9 segment/window/gate; cursor copy; formation mapping fixed (3A26/2A→
      units0..3, 3A16/1E→C614 records0..7 units4..11; enemy cursor HARNESS until C1);
      `selftest_loop_combat_map` v42 → **32 OK groups** at L-AI-2 (1DF8 vectors, synthetic
      blocked map 64 rounds/0 shots/RNG 08C61C/500cr twin, 1314 rebuild, formation, GAME5 save
      staging; L-AI-1 explicit pins unchanged). **BLD roster W1 (`2722d41`):** capacity/active
      split `BLD_UNIT_CAP16/BLD_STORY_CAP8/BLD_D55E_CAP24` vs `BLD_ACTIVE_UNITS8/
      STORY4/D55E4`; stored/saved/unit_backup/3248 active-only; BldSnap field-wise; new
      `selftest_bld_roster_w1` → **33 OK groups** at W1 (26 BLD pins unchanged).
      **11B8:104E prefix (`1b08411`):** `bld_disp_104e` cursor/record1/D456, COMMANDO template
      `2965:0x467` file `0x2B6E7`, first `D452==FF` else slot4 alias, 24-slot arrays, 3-base +
      per-unit RNG (`6&1 + 19DD 2D6 + %8`), tail delegated `BLD_UI_183B_000A` arg `0xFFFF`
      with no tail draws; `selftest_bld_104e` → **34 OK groups** at 104E (heavy2 1E updated).
      **L-AI-3a (`6f74ce4`):** `OUTCOME_PARTY_WIPE`, `BattleLootResult`/`battle_pocket_loot`
      (0DAB:094B N draws/floor2), `battle_heal_sum`/heal callback, `battle_traitor_cleanup`,
      `LoopCombatTraitor`/setup cb/`LoopCombatResult`/`loop_combat_story_out`; victory tail
      D335=0/loot/heal, party wipe skips wrap/tail, traitor gate before rout; g.w014A
      untouched; `selftest_loop_combat_post` v43 → **35 OK groups** at L-AI-3a (L-AI-1
      pins unchanged). **World render W0/W1 (`aa362d1`):** `map_window.c/.h` 64K core
      (`13d9/1314/1df8`, battle wrappers delegate), `render_world_compose/compose_stats/
      commit/planar_to_chunky` (exact 182-call 18EF walk, `tile=prop` not prop>>3, latch
      4-plane copy, map region cols 13..39/rows 0..199, 24D7 27 B/row×200 copy);
      `selftest_world_compose` → **36 OK groups** at W0/W1 (5 cursor parities vs literal
      reference walk, exact coverage, commit/chunky). **W1a (`ffc9157`):**
      `render_expand_0260` + `render_icn_load` (`063B` prefix + `049D` fmt1/2) +
      `render_a400_from_icn` + exact `decode_col_major_2368`; live BTTLTECH vs A400 diff
      0/9/4/2 bytes (animated tiles 105/111/113); `selftest_world_icn` → **37 OK groups**.
      `phase_render` still heartbeat (suppressed while prompt/quiz/BLD owns `g_fb`); W2 CLI/hook, W3 capture, A400 grid/left panel OPEN.
      **L-AI-3b1 (`41e85fc`):** loop.h/c death prompt gate + `0800:4DC7` restart vector/8
      draws (`loop_death_prompt`, `loop_restart_new_game`, `rng_draw_from`; [01A8]=
      menu_sel[0x11], D562=D55E+4); `selftest_loop_restart` → **38 OK groups**; loop_run
      wiring/HARNESS UI OPEN. **C1a (`a12fb6d`):** spawner.c/.h `battle_spawn_enemies`
      0DAB:0D3D stages 1-6, static LOCUST/WASP/STINGER + equip table/t0150, story/40a2
      mirrors, exact placement with cap 0x10000; `selftest_combat_spawner` → **39 OK
      groups**; C1b integration/28DB OPEN. **L-AI-3b2 (`bbcb104`):** battle_salvage_gate +
      battle_salvage_wrecks 04F9 (2 draws/attempt, refusal/grant), 094B weapons_flag +
      battle_loot_apply_swaps/battle_weapon_swap_15e6, literal C6EB walk/15E6 correction;
      `selftest_battle_salvage` → **40 OK groups**; presentation/loop wiring OPEN.
      **Slice 1A (`2bb1041`):** `loop_new_game_state/loop_new_game/loop_new_game_bld`
      exact MAP1 new game: seed `04 03 02`, 256 dither draws, `4DC7` 8, `2DA8(4,1)` MAP1
      runtime 8, `48B7(0x0F)` 1 = 273 draws end `AA 81 50`; cursor `C45/C019` (tile 34,12);
      `LoopWorldRuntime` dither/block_grid/051B offsets/RNG snapshots; default no-arg SDL
      startup starts new game and loads live font; `selftest_new_game` → **41 OK groups**;
      O15.ANM presentation and map viewport still OPEN. **Slice 1B (`737b084`):** new
      `training.c/.h` + loop integration implements `1467:08A8` written quiz (gate
      index0/D320/(3938|458C), BTSTATS background, 3 dedup picks, 4×`031C` silhouette +
      `01FB` mask, menu `0x25` 20 answers, `DS:28EC`, pristine fail vs `--quiz-cracked`)
      and TRAINING.BLD opening through `F5 01`; persistent new-game `BldState` carried
      into staged BLD sessions/synced back; `selftest_new_game_training` → **42 OK groups**;
      `phase_render` heartbeat suppressed while UI owns `g_fb`; `0FDC:0629` body later
      landed M4.1 `e03ac64` and map viewport M2; **M1.1 ANM (`a95f551`):** `anm.c/.h` exact XOR-delta RLE
      decoder `207F:23EC` (big-endian extended counts), `anm_play_frames` header-stop
      rule, O15 placement (8,8) 88×88/6 frames/146 retraces, `48B7/1AFD` timing/gate/
      player state machine, `--render-anm`; `selftest_anm` → **43 OK groups**; frame table
      corrected (complete/playable frames; old hdr-run+1 counts removed). **M1.2/M1.3
      (`1d3178c`, palette/clear fix `c8f183d`):** new `startup.c/.h` state machine; default
      no-arg SDL runs INFOCOM (format 0x02 exact 2368, 700 retraces/key skip) → BTTITLE/
      decorations/atlas/dither 256 draws → WWOODBT.SIF parsed 4352 PC events + rudimentary
      SDL2 square-wave audio wait (silent-safe/`--mute`) → key → clear + 4DC7/MAP1 staging
      → window6 exact copyright/first-time prompt → No → load question (2 scrolls) → window3
      Load Game menu (menu 0x28, One..Six/Cancel) → O15 → MAP1; `--new-game` direct path
      unchanged; live save-slot callback wired in M1.4 (`b51a305`); INFOCOM/title EGA palette source
      `2FE8:0` via `1F3D:0525` (0x130/230 are `00D1` CGA tables; DAC RGB HARNESS/OPEN);
      `selftest_startup_title` → **44 OK groups**; real Xvfb/SDL verified. **M1.4 save
      load (`b51a305`):** `saveload.c/.h` maps GAME1..6 units/story/state aliases/pos_rec/
      credits/holdings/flags/markers/cursor into live state, retains opaque raw body; all
      six load→capture→write byte-identical; load menu callback wired; RNG not restored;
      MAP1 assumed (no map id); real Xvfb/SDL GAME5 route verified; `selftest_save_live`
      → **45 OK groups**; invalid `DS:0601`/redraw/action-menu Save-Load wiring OPEN.
      **M2.1/M2.2 world paint (`465cf0a`, CLI fix `b95f11f`):** block-grid helpers dither/
      104E/0BFB/1886/11BB/ramp; `render_world_paint` 1314→18EF→06C3/245C/24D7→chunky;
      `phase_render` paints visible MAP1 when world loaded/UI idle; `WorldMap.raw_tiles`
      retained for 0x101D; cached A400 BTTLTECH; `--render-world` CLI seeds dither (pixel
      FNV de4150ae); real Xvfb/SDL title→prompt Yes→O15→visible terrain + Right scrolling;
      `selftest_world_paint` → **46 OK groups**; left panel/cursor/sprites/animation/W3a
      fresh differential OPEN. **M6.2a audio (`da51c2b`):** `audio.c/.h` parses `DS:0x5008`
      EXE 0x3F1B8 (18 cues, command walker, tone events; exact commands/divisors, ops1/3/4/
      durations HARNESS), BLD `E4` -> `audio_play_cue`, SDL square-wave backend; group 47.
      **M2.3a panel (`867ac43`):** `world_panel.c/.h` ports 4CAC/4AA6/4BC1/1FDF (BDC,
      pilots, bars, C-Bills), persistent O15 window4, panel+map composite; FNV gates
      a50bcf3d/76b828f9/fa254ea7 matched; full map+overlay+panel pin 96CB3402 (earlier map+panel C2029B6C superseded); group 48 -> **48 OK
      groups**; real SDL prompt/O15/panel/MAP1 + GAME5 load verified. **M2.3b sprites/
      overlay (`160141e`):** `world_overlay.c/.h` MECHSHAP 376 ids (expanded 0572 staging/
      070A), 0377 blit, 27C9/2A93 marker layer, 051B party/story/fade/formation; overlay
      AC00 before commit; fresh party descriptor **0xA6** at (208,96), 32-px diff in 8×8; pins
      map-only DE4150AE / overlay 89554320 / full 96CB3402 / panel 7DF2D70B; group 49 -> **49 OK
      groups**; real SDL visible mech at (208,96) + scrolling verified.
      **M2.3c animation (`4e90ba0`):** `world_anim.c/.h` corrected 1732 streams (FD marker/
      FE subtract/FF bounded), 16×8B facing table 0x2B4F0, ANIMATE→0572→0A76 source closed
      (live A400 0 diffs phase0), 240B 10 tiles 3-phase, 24C2 NPC wander; pins unchanged;
      group 50 -> **50 OK groups**.
      **M2.4 traversal (`1dcc5ba`):** `world.c/.h` strict `prop < gate` passability, deep-water
      mask/slot/water (`DS:4A0`/`ES:7A4` 8×8 blocks), property-index identity, formation
      helpers, direction labels; `map_window.c/.h` exact `207F` cursor wrap/page shift/3-cell
      rebuild/queue; `loop` exact traversal + `[015A]` repeat/D55C; corrected trigger split
      (party X/Y exact, story/NPC X±1/Y exact, unit0 == cursor); pins unchanged; real SDL 5U
      Citadel prompt + corrected-map Training Center route (straight 23L+89D blocks at prop 0x79)
      + scroll/panel intact; group 51 ->
      **51 OK groups**.
      **M4.1 mission engine (`e03ac64`):** `mission.c/.h` `0FDC:0629` args 0..9 jump table,
      `MissionHost` callbacks, `Mission` state, `mission_begin/step/grade/spawn/place_cursor`,
      `19F3/19DD`, `0D49` spawn/`134B`/grading/epilogue, embedded DS tables/strings,
      `mission_training_route` fail/pass/briefings 0xAA4/0xFE0/0x219, mech menu 0xA3F/0xA72
      (Locust leaves state[2], Wasp=1, Chameleon=2), raid 0x171F, pass epilogue 0x1C66/fail
      0x1C69; `bld` `BldLink.mission` F5 01 yield/resume; loop `loop_mission_*` host wiring
      (enabled by `loop_run`); RNG sequences verified; `selftest_mission` -> **52 OK groups**;
      real SDL arg0 mission run to pass (`MISSION DONE arg=0 ticks=201 pass=1`), pins
      unchanged; residual host-callback bodies/HARNESS documented in combat-system §25.6.12.
      **M4.2a BLD helpers (`2a8b323`):** `137F`/`1441` record `[54EC]` staging writes and
      ledger corrected **0/5/10/7** (value3 7 draws, file `0xE3C2`); `152F` save/restore +
      STINGER `2965:3EA`; `1762` ammo-purchase screen (not position/state); `1467:0002`
      arg0/1 reset/rebuild + menu17 staging; `17B9` 0x0C contract + `0B5E` initial wrap;
      `0CDE` per-pass print + erase geometry; `183B:000A` conditional rules via
      `BldCombatSetupCb`; `text_menu_set_top` +2 sync; `4CAC(1)` body via
      `world_panel_draw(clear=arg)`; `135D:0004` tail; `selftest_bld_helpers` -> **53 OK
      groups**; real SDL regression clean; residual HARNESS/OPEN in bld-bytecode.md.
      **M4.2b BLD runtime + sound hooks (`54bbcbc`):** `loop` strict dispatch pause HARNESS APIs
      (`loop_bld_set_dispatch_wait`/`dispatch_*`/`complete_dispatch`, default OFF keeps faithful
      auto-resume) + `BldState.yield_dispatch_case`; wait phase `BldLink.wait_phase`/
      `frames_phase0/1` + `loop_bld_set_wait_phase`/`wait_phases` (`[32AC]` 0/1); `[56F2]:458C`
      demo recorder `BldLink.demo_recorder`/`key_record` + `demo_keys_recorded`/`demo_h_remaps`;
      correction `1F3D:0287` remaps `'h'(0x68)→'H'(0x48)` (F10 extended `0xFFBC`), `[0152]`/
      `0x48` marker/`0x50`/buffer paths; `audio_set_cue_cb`/`audio_set_enabled`/`audio_last_cue`
      + `BattleSoundCb`/`battle_set_sound_cb`; E4 bridge+direct play, 19BF hit cue 4, `[015C]`
      guard, 0 RNG; `selftest_bld_runtime_m42b` -> **54 OK groups**; pins unchanged; real SDL
      regression clean; HARNESS/OPEN documented.
      **M4.3a story-hub buildings (`42e2687`):** `BldRoomHandlerCb`/`BldCondActionCb` E9/EA
      hooks (`0FDC:04CC/0494`, `[5462]:3938==0`); `D30C[0x0E]` corrected to F5 case 0x0E
      occupied unit-slot count 1..7 (not raid flag); full interactive branches for CITADEL,
      BARRACKS, BARRACK2, COMSTAR, LOUNGE, PARTY, MAYOR, JAIL (`selftest_story_hub_buildings`,
      38 real-BLD scenarios, deterministic twice) -> **55 OK groups**; real SDL title→prompt→
      O15→MAP1+loop and `--map/--enter` all eight hubs verified; 54 prior groups/26 BLD pins/
      fresh pins unchanged; HARNESS/OPEN documented in story-system.md.
      **M4.3b service/amenity buildings (`7c1e262`):** weapon price table extended to 11
      entries ending `...,250,1500,1500` (entry10 inferno `DS:0x4F6C`=0x05DC/file 0x3F11C;
      entry11+ overlaps 0x4F6E OPEN); 81 real-BLD scenarios across ARMOR/WEAPON/WEAPON2/
      CLOTHES/REPAIR/GARAGE/HOSPITAL/ARENA/THEATER (deterministic twice), new
      `selftest_service_buildings` -> **56 OK groups**; real SDL title→prompt→O15→MAP1 and all
      nine real map-slot entries verified; 55 prior groups/26 BLD pins/fresh pins unchanged.
      **M4.3c cache/endgame buildings (`c79055b`):** only `main.c`; HUT/FINDIT/FROB/ENTRANCE/
      INSTRUCT/VIEWDISK/ENDMECH/WINSCENE 26 real-BLD scenarios + carried-state endgame chain
      (group 57 `selftest_cache_endgame`) -> **57 OK groups**; HUT gauntlet passable correction
      (Q1 Tech +9→0x946, Q2 Medical +10→0xDBE success page, F4 35=1/F4 36=1); FROB ends 0xDD9
      (no E0+); TRAINING leave path F4 0D 00+F5 0C@0x1BE6 not raid; map-number `[53D0]:0x00FC`
      findings + `b0057` property-0x1F increments (loader consumer closed M4.4a `59275a0`); 56 prior groups/26 BLD
      pins/fresh pins unchanged; real SDL title→prompt→O15→MAP1 + CLI entries verified.
      **M4.4a story-state closure (`59275a0`):** new `story.c/.h` (`story_prop_11ab`,
      `StoryMapState`/`story_map_*`, NPC nibble/timer/remap, marker append/clear); `[53D0]:0xFC/
      +0x64` & `[5604]:0xFC` write-only (no reader in EXE); MAP11 via explicit `2DA8(0x0B,4)` +
      different MTP; `2DA8` DESTRUCT.ICN/w4FBC=1/latch 3988 and non-0xB restore BTTLTECH 4621;
      no runtime tile-property writer; corrected `1631:11AB` budget loop/prop20 counter order/
      sub3/sub4; marker D517 never cleared; D333/D335 ref counts; group 58
      `selftest_story_state` -> **58 OK groups**; 57 prior groups/26 BLD pins/fresh pins
      unchanged; playtest replay helpers link `story.c`.
      **M3.1 natural encounters + spawner (`b74b749`):** `loop_encounter_gate/roll` exact gate
      (unconditional `207F:0BC0` draw then `(RNG&(s16)D330)==0 && D310!=0 && D346==0`; D335
      decremented but untested; D310 = D30C[4] invasion flag, only writer `0FDC:0629` mission
      grading -> pristine no encounters until invasion); `LoopCombatSource` STAGED/NATURAL,
      `loop_combat_arena`, `loop_stage_natural_bld`, `battle_setup_scan_28db`/`battle_marker_27c9`,
      `phase_timer` 0800 suspension, `loop_run` NATURAL, CLI `--encounter MASK`; natural pin
      92 draws/records 10/13/15/active {15,18,21,23}, GAME5 captured-map seed 10 03 02 battle
      3 rounds/credits 57→60, real SDL natural encounter 9 rounds/49 shots → world cursor
      preserved; `selftest_encounter_spawn` -> **59 OK groups**; 58 prior groups/26 BLD pins/
      fresh pins unchanged; arena/183B presentation HARNESS + live-world prop-0x0F staging gap
      OPEN (U-C12).
      **M3.2a combat integration closure (`cd21f72`):** live-world prop-0x0F root cause `--world`
      HARNESS origin cursor (0,2) reading dither tail (real cursor 0C45/C019 gives 576/576
      passable natural encounters); unified 24-slot record views `400C=4004+8`/`403E=4036+8`/
      `4072=406A+8`, `pos_409a` 24, 24-slot D55E/409A/40A2 staging mirrors; 183B args (arg0
      save+spawner, arg≠0 forced engagement, arg2 map state); `LoopNaturalResult` extra fields;
      `selftest_combat_integration` group 60 — 24-slot stage/mirror/twins, arena args, live MAP1
      natural encounter active 00A40000/91 spawner draws/0 rounds/0 shots on corrected city map
      (old 12/39 inverted-map) → **60 OK groups**;
      real SDL live MAP1 natural encounter 9 rounds/49 shots party wipe kills with cursor/RNG
      27AD85 preserved; 59 prior/26 pins/fresh pins unchanged.
      **M3.2b combat residual closure (`0a531c5`):** arena `0629(8)` synchronous auto-wire via
      `BldLink.mission`/`scene_setup(2)`/`loop_combat_arena` + D32D verdict (`183B:136D`);
      `3992` shared word (`BldState.ui_3992`) writers/readers; `4014/4024 = +0x10` view macros/
      sync; `40A2` write-only (whole-EXE `A2 40` scan: 4 writer hits, no consumer);
      `[569A]:0x65B` = runtime URBANMECH template `0x2965:0x65B` (file 0x2B8DB FNV 0824F0ED);
      marker 0x7C pack/unpack/bit0 toggle two-frame impact (`story_marker_*`); group 61
      `selftest_combat_residual` -> **61 OK groups**; 60 prior groups/26 BLD pins/fresh pins
      unchanged; real SDL MAP1 render + gdb natural encounter 9 rounds/49 shots; residual D55E
      live staging/C620/dummy/16AB/AI f88978/movement-turn-order/183B presentation/party-wipe
      death prompt (later closed M3.3a `4964d7b`).
      **M3.3a combat loop wiring + battle presentation bridge (`4964d7b`):** `LoopBattleMessage`
      + `LoopBattlePresentFn`/callback, `loop_battle_view_draw`/`LoopBattleViewAudit` (map/units
      `(rel&0x7F)<<3`/panel armor-structure-heat bars/messages), `loop_combat_death_pending`/
      `loop_combat_aftermath_reset`/`loop_combat_death_restart`, salvage/swap callbacks; natural/
      arena drivers clear `[014A]`/latch 0800:0496, `loop_run` live death prompt Yes→full 4DC7
      (M3.3c `23dd7e4`: pre-vector+8 draws+2DA8(4,1) 8 draws/map stage+051B)/No→[0152]=1; 04F9 salvage before wrap-up/
      scrap/1251 tail (grant consumes wreck→no scrap); M3.3a panel/bars were HARNESS
      (`PARTY WIPED` absent from UNBTECH.exe); group 62 `selftest_combat_presentation`;
      real SDL natural encounter battle+wipe frame37, `--death-answer no` exits/yes restarts
      200 frames MAP1 4DC7 full-restart cursor (M3.3c `23dd7e4`).
      **M3.3b combat presentation HUD/effects (`771aa10`):** exact HUD windows 4/3 88×88 at
      (8,8)/(8,104) from descriptor table 0x2B9B0, rendered via text-window engine with exact
      force/engage strings, 10/8-item menu (0B5E XOR bar record 3 colour 0x0E), shot/crit
      messages (Killed him!/Critical!), fire-FX sprite DS:0x41D8 7C 7D 7C FF; new battle APIs
      force/engage/shot/crit/weapon/armor/party text, engage Yes 0 draws/No 1 raw draw
      (draw&3)!=0 evaded, blit ids stream+0x68/0xFA, walk gate Tandy-only w4FBA==1, marker
      toggle only 0x7C/0x7D, path glyph DS:0x3B06 width3 slots0-3/12-15; pins S62/S63_PANEL_FNV
      0x19FE7E9E, S62/S63_REAL_FNV 0xCC4C1847; group 63 `selftest_combat_hud` -> **63 OK groups**;
      62 prior/26 BLD/fresh pins unchanged; real SDL exact windows + command menu + Killed him!,
      party wipe frame37, death-answer no/yes restart, reruns byte-identical; remaining OPEN
      interactive turns/beams/ANM/ammo/heat/LoS/swap menu/C6EB/183B:0660.
      **M3.3c full 4DC7 restart correction (`23dd7e4`):** verified `fn0800_4DC7`
      (`0800:4DC7..5135`) calls `2DA8(4,1)` at `0800:4FF8` (8 stock draws + map staging) and
      `051B` at `0800:5094` (unit projection); M3.3a "does not call 2DA8/no map re-stage" was
      wrong (caught by free bulk-evidence A/B). `loop_restart_new_game` kept as pre-2DA8 helper;
      new `loop_restart_new_game_full(gs,bs)` runs pre-vector+2DA8 tail+051B via
      `loop_new_game_map` against loaded map/runtime (missing map/NULL bs guard);
      `loop_death_prompt` Yes calls full; `loop_world_runtime()` mutable; startup
      `loop_new_game_state` 273-draw pin preserved. Group 64 `selftest_restart_4dc7` -> **64 OK
      groups**; 63 prior/26 BLD/fresh pins & HUD pins unchanged; real SDL
      `--new-game --encounter 0x1F --death-answer yes --frames 200` returns MAP1 world
      C45/C019, `--death-answer no` exits frame37.
      **M5.3a SPACE action menu + Save/Load menus (`b467e49`):** exact `0800:2C50` action menu
      (fresh 7 rows/party 8 with Allocate row2, window1 top/height 13/12, menu1 rows 7/8,
      frame1, cursor 17,6/17,7) + `0800:32B3` Load menu (window3 (1,13,11×11) at (8,104) no
      frame, DS:05C7, menu0x28 0x2BCC0, bar/slot path DS:0158 Game1..6, Cancel row6) +
      `0800:35D3` Save menu (gate D34E==state[0x42], refusal window7 (14,10,25×5) DS:6D2,
      normal window3 DS:0673 no frame cursor (6,7), no overwrite confirm; success silent,
      failure clear/fg4 DS:6AD+key wait); new `loop_menu_*` APIs, `saveload_load_slot_status`,
      `saveload_save_slot(_path)`, test overrides, `world_write_file`; persistent shared menu
      selection across reopen faithful; group 65 `selftest_save_load_menus` -> **65 OK groups**;
      64 prior/26 BLD/fresh/HUD pins unchanged; real SDL temp workdir fresh SPACE 7 rows, Load
      Five GAME5 -> 57cr/Jason/Rex/Russ/cursor, Save temp GAME3 3913 B differs GAME5 one byte
      (offset 3344 D323 0x58->0x44) proving unknown-byte preservation; tracked saves untouched;
      remaining non-Load/Save rows stubs, refusal delay collapsed, U-SAVE-4/truncation/other-map
      OPEN.
      **M5.3b settings menu + Heal Characters (`a8111a3`):** `0800:3BD0` settings using current
      window1 (no 0281/0004): main DS:896/dynamic DS:8C9 "ff"/DS:8CC "n"/DS:8CE, menu0x21 yoff0
      w25 r6 col0E cursor (6,5); movement DS:8F9/menu0x27 yoff1 r3 selection [015A]-1 -> [015A]
      1/2/4 (D34E forces1), cursor (10,3); speed DS:92F/menu0x22 -> [015E] 0..5 default2 +
      4CAC(1), cursor (8,5); outtake DS:95D/menu0x26 -> D35B=state[0x4F] + DS:AC4 masks 3/F/3F
      (raw&mask)==0, cursor (12,3); quit DS:993/9CF default No Y/y/Left=Yes N/n/Right=No
      Enter/Space -> [0152]; heal 0800:2D72 -> 1431:000A(0) via new `bld_hospital_free`
      (same helper as BLD case0x18, 4CAC(1)/4CAC(0) panel/heal sink); new LoopMenuKind modes
      SETTINGS/MOVE/SPEED/OUTTAKE/QUIT/HEAL + LoopSettingsKind/LoopHealResult/loop_settings_*
      accessors; `BLD_STATE_35B=0x4F`, `SAVEGAME_DS_OUTTAKE=0xD35B`; group 66
      `selftest_action_settings_heal` -> **66 OK groups**; 65 prior/26 BLD/fresh/HUD pins
      unchanged; real SDL temp workdir verified all settings submenus/values/dynamic sound/quit
      Yes, heal fresh/GAME5 Nobody is wounded, wounded temp GAME5 Russ Hospital Surgery/Field
      Surgery Kit/Jason healing/Press a key; Allocate/Inspect/Overhead remained stubs at
      M5.3b (closed M5.3c/M5.3d below) + combat-speed delays/outtake presentation/heal
      timing HARNESS OPEN.
      **M5.3c Allocate + Inspect Character (`4a01e8d`):** `0800:4D57` 9-byte
      `1DE9:[0x7A4..0x7AC]&0x80` gate (live GAME5 values 9d 9e 9f 3e 3c 26 3f 39 27 refusal),
      pass `1467:0002(0)`→4CAC(1)→0388, fail window7+DS:0ACE+delay+keywait; `0800:378D`
      window6 prompt/character screen (armor 4DDB−C622, traitor D333&&D331==slot DS:7FF sets
      374A, MedKit/Mapper/Field Surgery Kit flags, mech roster) + `0DAB:1AFE` detail
      (header/name/tons/pilot/rider, skill/armament/armor bars, armament rows/actuators, heat
      clamp, pre-detail heat zero) with BTSTATS.CMP load-once background; new
      `bld_assign_1467_0002`, `bld_party_menu_candidates`, `BldState.heat[8]`,
      `loop_world_block_codes[_set]`, inspect menu kinds/accessors; group 67
      `selftest_action_allocate_inspect` -> **67 OK groups**; 66 prior/26 BLD/fresh/HUD pins
      & BLD case0x18/M5.3a/b checks green; real SDL temp workdir fresh Inspect char screen,
      GAME5 party/roster/detail with BTSTATS, Allocate pass/refusal staged gdb; remaining
      Overhead 3D40 later wired M5.3d; 1467:0002 interactive loop/1AFE palette cycling/heat
      blink HARNESS OPEN; 0x7A4 load-refresh later closed M4.4b1.
      **M5.3d Show Overhead Map (`d92a227`):** `0800:3D40`/`3FAE` wired with
      `LOOP_MENU_OVERHEAD`; `BldState.visibility[2048]` mapped from/to save body visibility
      (no longer opaque), `bld_invoke_0800_2da8`; 3×5 strips/3×3 cell blocks/24×40 fog pass,
      center `MAP<cellByte>.MTP` load, `<0x90` TINYLAND state:4588 + tile*0x20 / `>=0x90` MAP
      chunk 45C2/1F51, `1F04` stride 0x28, 0971 DX clear, forced non-SPACE exit
      `D346!=0||D310==0`, hints 09F7/0A16, 2×2 cursor color RNG one draw iff on-screen; exit
      3×3 `2DA8` only D346==0 + 1DA8 + 1314/18EF/051B/06C3/4CAC(1)/0388/014C=0; group 68
      `selftest_action_overhead_map` -> **68 OK groups**; 67 prior/26 BLD/fresh/HUD/action
      menu pins unchanged; real SDL temp workdir fresh hidden-map/cursor/hint + Right returns
      pixel-identical world, GAME5 map/hint/arrows/SPACE exit 0-pixel-diff world/panel; blink
      collapse/endgame 135D room reveal no-op (ENTRANCE arg14/D342; ordinary entry scene clip landed 2026-12-27e)/missing MAP retry/TINYLAND range HARNESS OPEN.
      **M4.4b1 full `0800:2DA8` refresh (`743530c`):** `Bld2da8Host`/`bld_invoke_0800_2da8_host`/
      `bld_invoke_0800_4621` full body + loop parallel exact 1DE9 model (`loop_world_exact_*`,
      `loop_world_invoke_2da8`, `loop_world_refresh_after_load`), MTP reads every n (only
      trailing `28CC(2)` conditional; 28CC = DOS drive-select AH=0Eh), MTP layout/0x90++ ramp,
      static cell table 2965:0030/EXE 0x2B2B0, latch/DESTRUCT/BTTLTECH restore; 32B3 load/3D40
      exit/4D57 gate exact `1DE9:7A4..7AC` codes (GAME5 MAP5 cursor 0x0215/0xC035 =
      `98 99 9a 9c 9d 9e 3e 3e 3c`; ev028 `9d..27` = cursor 0x0220/0xC041; fresh MAP1 exact
      4DC7 order codes `93 94 95 9b 9c 9d a3 a4 a5`; legacy paint staging fixed 2026-12-27); group 69
      `selftest_bld_2da8_full` -> **69 OK groups**; 68 prior/26 BLD/fresh/HUD/save/action pins
      green; real SDL fresh overhead/Inspect/GAME5 natural Allocate refusal without gdb staging,
      tracked saves untouched; mirror refresh preserves save RNG/D390 (original would advance/
      rewrite), GAME5 paint MAP1, EGA 00D1/missing-file retry/non-EGA OPEN.
      **Retrace pacing (`cecc79e`):** `plat_wait_retrace` 14 ms ≈70Hz
      per loop iteration (`1F3D:0006(1)`); clears `g_fb` on prompt answer/quiz fail/BLD
      return; real Xvfb/SDL user play verified pristine fail/cooldown/re-entry and pass/
      greeting/briefing/mech-menu/mission-fail paths.
      **BLD outer cleanup (`7234fbc`):** deferred post-FF epilogue windows 4/clear/3 +
      `0800:4CAC(1)` request; conditional slot 0x14 && D342 -> `D118[i][0]=0` and `135D:0004`
      state subset (`story_saved_3248`, story byte0 FF, unit `+0xC=0`, cursor 0xC06/0xC07E);
      `bld_set_entry_index`/`bld_outer_cleanup`, loop outer ledger/runs APIs, BldSnap
      extended; `selftest_bld_outer` → **31 OK groups** (endgame 135D room graphics rest/4CAC body/D118/
      3248 identities OPEN).
      **Combat slice `2a577ca`:** 3986
      `0BA4`/`0C71` setter + `0D76` clear, `42F6` pre-refresh gate snapshot, `1E46` marker
      ring (0x7C), `combat_text_to_stats[0x1C]=0x1D` skew pin; v35/v37/v39/v40. **Runtime F3a (`fc5e45a`):** `BldSnap`
      exact-size extended snapshot (fixes 408-vs-407 uninit UB) + host-answer HALT bypass,
      fresh-stage interactive OFF, `LoopBldEventHook` observer, `loop_bld_post_ff_result`,
      phase-gate/wait comments; 25 OK selftests then, ASan/UBSan clean.
- [x] Ring 5 — combat DG wired into the main loop (`phase_combat`, harness-gated).
      `battle_fire_shot` implements the verified v3 per-shot model:
      dispatch is by **target** slot class (mech 0-3/12-15 → Path B,
      infantry 4-11/16-23 → Path A). Path B order: hitloc 2D6 → [kick raw]
      → [cluster iff masked col>1] → to-hit → decoded damage-transfer loop
      (armor→structure via `0x0E31:0x1122`, crit-flag 2D6 roll hooks at
      site-1/site-2, Head/CT kill flag, structure-zero kill). Kick damage
      pool = attacker tonnage ÷ 5 (attacker `+0x10`), defender link/5 kept
      only as presentation `kick_quot`. Path A: pre-roll pool BEFORE the
      confirm 2D6 — flag-0x80 records consume high-nibble pool dice on every
      shot (hit or miss), others use 0x7F with no dice — then confirm 2D6;
      on hit §23.2b armor→health runs `flags & 0x7F` passes on the 16×0x11
      infantry-record array (`+0x0E`/`+0x0F`; slots 4-11→0-7, 16-23→8-15),
      reusing/mutating the same pool across passes; hp==0 marks dead.
      Story setup maps story slots 4-7 → combat units 12-15
      (verified map) and loads `CurrentStructure[8]` (+0x1C) + tonnage
      (+0x10). The dr1 5-shot round still replays EXACT (seed `08c61c` →
      `6a41a0`, 17 draws, armor idx0 20→18 / idx4 20→15). **A7 wrap-up
      ported** (`battle_wrap_up`: armor/structure pool repair, Tech>=2/3
      crit salvage, scrap credits; `v13_wrap_up`). **A6 kill cleanup
      ported** (`battle_kill_cleanup`: status/marker, 0x3800 table scan,
      story byte0 save/clear, flags, owned-unit unlink; `v14_kill_cleanup`).
      **12-pass sequencing engine ported** (`battle_run_round_staged`:
      12 outer passes × 24 units × 12 stages over `target_table` with
      0x80 consume, stage-0xB kick/skip, `combat_active` 0x14A guard,
      heat once; `v15_sequence`; legacy `battle_run_round` maps orders to
      stage 0). **Ring 5d-b destination/map/LoS/path + autoplanner/executor
      ported** (v21–v26): `battle_ai_select_target`/`battle_ai_pick_weapon`/
      `battle_ai_plan_all_ex`, `battle_build_path` (193B), `battle_los_1bfe`
      + `207F:1314/13D9` dynamic map window + `1DF8` base, `battle_run_round_ai`/
      `manual`/`exec` sharing `battle_run_round_exec_core`, `0800:1732` facing
      streams; live GAME5 capture v2 `ai_diff.py` reports 0 known-open notes.
      **v27–v30 fixes:** enemy ammo `C363` alias; `03AB` no-target slot-0x17
      edge; `193B` cross-row reads/writes; Path B hit-location row
      (`[0x2D11][link - dir]` + `45B6` fallback, `battle_hitloc_row_live`/
      `battle_sync_link45b6`); pilot skill subtraction (`1AE8:071B-0747`);
      weapon heat `+0x0D` low nibble; dead-unit x/y clear. **v31 (full-loop
      audit):** `battle_post_round_rout` (`183B:0D6D..0ED2` post-round
      remainder-rout RNG draw `&1`, enemy-mech branch clears `[374C]`) and
      `1AE8:1E28` actor-only `396C=FF` clear; enemy planning clears `[374C]`.
      **Tracked full-loop fixture:** `full_loop_game5_v1.json` +
      `tools/playtest/full_loop_diff.py` — **FULL LOOP DIFF OK (strict)**:
      plan + 4 rounds + wrap + 32AE/3750/45CE/4554/map_base all match live
      exactly (0 known-open notes, 10 negative controls). `32AE`/`3750` are
      render-derived terrain/tile caches (legacy `heat_vis`/`heat_range` names),
      not heat; v32 `battle_present_0e4b` writes them and v33 wires it into
      executor movement (`1AE8:11DF-1286`) and post-shot (`12C7 -> 1631:1F09`)
      presentation with 17BB cursor centering (`C620<8?C620:4`), 1ECE save/
      restore and 18EF base updates (selftests v32/v33).
      **Combat audit (2026-12-19):** A8 `5847` = `1465:12C7` ANM raw draw at `1AD6`
      implemented (`battle_present_anm_index` + `battle_present_shot`, site
      `present_48b7`, v35); outer `0D39`/`0D6E` modeled by `battle_present_post_shot`
      (v37, dc9f9a2) and E48E room branch by `battle_present_room_dummy` (v38);
      presentation `240B/06C3/324C/327C` no RNG/gated state; 0C63 trailing C614 loop
      `0EA5-0F1F` implemented v36 (`44c06cb`, `battle_clear_empty_c614`).
      **T3 tools (2026-12-18, closed 2026-12-19):** `BattleDrawLedger`/
      `battle_fire_shot_replay` in `battle.c/.h`; `tools/playtest/round_ledger.py`
      matches live4 round draw totals and every per-shot sequence exactly (round2
      `[9,12,13]` with `present_48b7` modeled at `1AE8:1AD6`, `d1acfad`, 0
      known-open, 4 negative controls); `tools/playtest/live_shots_diff.py` routes
      all 141 live-shot corpus records through C (120 routed/18 partial/3
      unroutable/0 hard mismatch; immutable overlay `shots-v1.normalize.json` (067ad12)
      leaves 4 explicit known-open notes (2 dr2b + 2 QLESS), 7 negative controls).
      OPEN: world render W2 CLI/phase_render hook, W3 capture (dither), A400/block-grid
      derivation/left panel, fmt2 no shipped live gate; death prompt/restart and
      salvage/swap presentation/loop wiring/HARNESS UI, C1b spawner integration/28DB (C1a landed),
      map gate provenance, C units4..11 model, 0x55D2/55D6/55E0 identities;
      17BB epilogue presentation; D55E staging/clip identity (needs live
      capture); marker 0x7C identity + D497/D517 semantics; tail scratch-gate attribution;
      C620 alias writer semantics; room `[569A]:0x65B`; dummy_flag writer; 16AB presentation;
      manual redraw; populated guards for original unbounded no-target/193B. Closed
      2026-12-19 (`2a577ca`): 3986 `0BA4`/`0C71` setter + `0D76` clear, 42F6 pre-refresh
      snapshot, 1E46 marker ring, SRM2 skew pin.
      (MaxStructure loaded;
      `0FAE:11AB` crit handler ported; heat generation + full `wLoc06`
      dissipation modeled; TN/tail scratch derive from target
      `heat_vis`/`heat_range`; A4 halve static audit = scratch-only;
      presentation/flag side effects and live scratch confirmation remain
      optional.)
- [ ] Ring 6 — sound: **title `WWOODBT.SIF` + `DS:0x5008` cue sequencer/E4 landed
      (`da51c2b`, group 47; rudimentary SDL2 square-wave, silent-safe/`--mute`)**;
      remaining cue call-site wiring and leaf/PIT timing HARNESS/OPEN (see PLAN.md
      M6.2 / Decided audio policy).

## Build & run

```bash
make            # builds build/btech-c (cc -std=c99 -Wall; needs SDL2 dev)
./build/btech-c # runs; ESC or window-close quits (or --frames N)
./build/btech-c --dump-fb frame.ppm   # headless: run N frames, dump framebuffer
make run        # xvfb-run equivalent for headless hosts (uses SDL dummy if needed)
./build/btech-c --selftest  # no window: executes main-loop phases, checks invariants
./build/btech-c --workdir /path/to/repo  # same, with game data resolved
                                         # from DIR instead of the CWD
# from repo root: python3 tools/verify_fixture.py  # frozen binary/fixture gate
```

Key bindings mirror the original scancodes (`docs/engine/input-navigation.md`):
arrows move the cursor, SPACE opens the action menu, ENTER confirms, ESC quits.

### Original game data (optional, needed for file-backed checks only)

`--selftest` runs fully from in-code vectors except the Ring 2 decoders and
the 0163 live vectors, which read the original game files:

- `original/cmp/BTBORDER.CMP`, `original/cmp/BTTITLE.CMP`,
  `original/icn/MAP.ICN` (gitignored — extract from your copy of the game)
- `docs/engine/0163-vectors/*.bin` (checked in)

Run from the repo root or `btech-c/`, or point anywhere else explicitly:

```bash
./build/btech-c --workdir /path/to/repo --selftest
```

Without the files, those checks print `selftest: SKIP ...` lines plus a
final `NOTE N file-dependent check(s) skipped` summary — everything else
still gates normally, and the exit code stays 0. This is the normal state
on a fresh clone: the game itself never needs the files (all loop phases
are stubs or in-code tables so far).

### Build on Windows (CMake)

The sources are strict C99 + SDL2 with no Unix-isms (`src/platform.*` is the
only non-portable file), so the same tree builds natively on Windows via
`btech-c/CMakeLists.txt`. The Makefile stays the Unix default.

```bat
:: Visual Studio 2022 + vcpkg (recommended)
vcpkg install sdl2:x64-windows
cmake -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake
cmake --build build --config Release
.\build\Release\btech-c.exe --selftest

:: MSYS2 MinGW-w64 alternative (inside the MINGW64 shell)
pacman -S mingw-w64-x86_64-toolchain mingw64-x86_64-cmake mingw-w64-x86_64-SDL2
cmake -B build -G "MinGW Makefiles" && cmake --build build
```

Notes: `--selftest` / `--shot` / `--dump-fb` run headless in a console (no
xvfb equivalent needed — Windows opens a real window only for interactive
runs). Python tooling (`tools/playtest`, `tools/unicorn`) works in a Windows
venv (`py -m venv venv; venv\Scripts\activate; pip install unicorn pillow`).
The DLL is copied next to the `.exe` automatically at build time.

## Ring 2 verification (decoder equivalence vs the Python reference)

`--selftest` pins lengths, FNV-1a/32 checksums and spot vectors in-code.
The FULL 32000-byte comparison is a manual step (32 KB vectors don't belong
in the test binary) — reference outputs live in `/mnt/data/opencode/ring2/`
(`border.ref`, `map.ref`, `title.ref`, generated from
`tools/assets/extract_assets.py`):

```bash
# regenerate references (repo root)
python3 -c "
import sys; sys.path.insert(0,'tools/assets')
from extract_assets import InceptionExtractor
ex = InceptionExtractor()
open('/mnt/data/opencode/ring2/border.ref','wb').write(bytes(ex.decompress_format_02_robust(open('original/cmp/BTBORDER.CMP','rb').read(),3)))
open('/mnt/data/opencode/ring2/map.ref','wb').write(bytes(ex.decompress_format_01(open('original/icn/MAP.ICN','rb').read(),3)))
open('/mnt/data/opencode/ring2/title.ref','wb').write(bytes(ex.decompress_format_02_robust(open('original/cmp/BTTITLE.CMP','rb').read(),3)))"
# expected fingerprints (asserted in --selftest too)
# BTBORDER.CMP col-major: 276 bytes written, FNV 0xb255aaa9 (legacy Python decoder bug)
#   NOTE (corrected 2026-12-18): BTBORDER.CMP is format byte 0x01 and the game uses
#   fn207F_22F8 row-major signed-repeat RLE (0x80..0xFF = repeat count, not literal):
#   true output 32000 bytes, FNV 0x06efbe26, top-left 64x8 = 8 frame cells.
# MAP.ICN      row-major: 32000 bytes written, FNV 0x7ac22cac
# BTTITLE.CMP  col-major: 32000 bytes written, FNV 0x0ab25950
```

## Naming convention (binding for all rings)

C identifiers are **meaningful snake_case names** — never raw decompiler labels.
Every ported function carries a two-line header comment:

```c
/* Synthetic one-line summary of what it does.
 * Original: fnXXXX_YYYY [(SEG:OFF, ...)] [, file 0x... if pinned live]. */
```

- Line 1 (*synthetic*) says what the function does in game terms.
- Line 2 (*provenance*) gives the exact original label(s) so anyone can jump
  from the port back to Reko (`reko/segments/`), r2 (`file - 0x3400`), or the
  live address (`file - 0x1C30`) and verify the transliteration.
- State fields cite original DS offsets; constants cite observed values.
- Harness-only helpers (`render_save_ppm`, `--selftest`, `--dump-fb`) are marked
  `HARNESS` — they exist for verification, not as ported behavior.

## Layout

- `src/main.c` — entry point, arg parsing, the loop driver.
- `src/loop.h`, `src/loop.c` — `fn0800_0000` mirror: 6 phase functions.
- `src/types.h` — `u8/u16/...` aliases, EGA palette, screen dims, key codes.
- `src/state.h` — global game state (`w0152`, cursor, credits, `w4FBA` adapter const, `w4FBC`, `tB764`, `w014A`).
- `src/assets.h`, `src/assets.c` — Ring 2 library: RLE decoders + 1bpp tile blit (no loop wiring yet).
- `src/platform.h`, `src/platform.c` — SDL2 video/input/timer behind a thin interface (the only non-portable code).
- `src/render.h`, `src/render.c` — 320×200 chunky framebuffer + present + PPM dump.


## Latest correction — fresh new-game start + page-transition tables + emulated visual parity + BLD entry scene clip + Citadel Talk + map-animation timing + title music timing + NPC visibility + ComStar blocking stock flow + REPAIR ammo blocking (2026-12-27, **77 OK groups**)

- **11B8:1762 damaged-weapon bounds audit/guard (2026-12-28b, 77 OK):** verified signed `jl`
  at `11B8:19B2` skips damaged bit-7 raws `0x90..0xA0` before name/price lookup; added
  explicit C `bld_ammo_weapon_ok` (0x18 or signed >=0x1A and <=0x20) and
  `bld_ammo_price_for` guards in both legacy/blocking ammo paths. Group 53 sweeps all
  0x90..0xA0 damaged raw values plus mixed damaged+valid entry; 77 OK data+no-data.
- **0FAE:11AB critical presentation flag (2026-12-28a, 77 OK):** added `BattleState.combat_messages`
  (`DS:2E38` mirror, default 0) and made `battle_crit_handler(BattleState*,...)` set
  `flag_4586=1` when messages are enabled and the entry 2D6 budget is nonzero (before the
  overkill branch, exact message-path order). `loop_battle_view_draw` renders
  `"\rCritical!"` while the flag is set; tests stage Brief/Verbose/None in `v11_crit`.
  `183B:24F0` prompt/default wiring, live `[2E38]`, and full cross-shot lifecycle remain OPEN.
- **1467:0B98 party-menu formatter + Godot track archived (2026-12-27l, 77 OK):**
  completed the party-mech menu candidate print (pilot table DS:0x1CA[story[+0x79]] +
  DS:0x2900 `"'s "` + mech name; D324!=0 reconstructs stored first char `D452[slot]` +
  `story[slot]+1` via `207F:3B68`) for room pop, legacy and blocking ammo paths; append-only
  `BLD_PRINT_ROOM_PILOT_SUFFIX`; bounded at 0x7D stride. Group 77 checks "Jason's LOCUST" /
  "Rex's WASP"; room pop tests cover pilot/suffix/D324 reconstruction. Archived frozen
  Godot docs under `docs/archive/godot-track/` with `docs/rebuild/README.md` pointer.
- **REPAIR/Mechit-Lube ammo purchase blocking F5 0x2C (2026-12-27k, 77 OK):** the second
  `1543:0CDE` caller (`11B8:1762`, REPAIR.BLD menu row3 "Buy 'Mech ammunition"). Added
  `bld_disp_1762_blocking` + `BldState.ammo_wait/stage/i/raw/damaged/found[10]/diff/price/
  num_len/num_buf[8]` and APIs `bld_ammo_wait_kind/continue_menu/number_key/key_dismiss`;
  loop pauses `LOOP_BLD_PAUSE_AMMO_MENU/NUMBER/KEY` drive party menu 0x17 with candidate
  story names, the 0CDE quantity prompt ("Your <weapon> could use some ammunition... How
  many do you want to buy?"), and full-bay/over-capacity/out-of-money/no-ammo/damaged
  key waits; exact per-round pricing (`0A 0F 19 1E 1E 3C 50`, raw 0x18 constant 2), credits/
  ammo increment and 1FDF per round + final. Legacy sync path/26 BLD pins unchanged. New
  group 77 `selftest_repair_ammo_interactive` covers two-mech menu, LRM10 clamp 12->8 =
  120cr, LRM5 partial 5->2 rounds then out-of-money wait at 5cr, full magazine, no-ammo,
  damaged-only and Leave sync. **77 OK data+no-data** (no-data 123 skips); all gates green.
- **ComStar blocking stock picker + quantity input (2026-12-27j, 76 OK):** F5 0x07/0x08
  previously called synchronous `menu_cb(7)`/`number_cb` inside dispatch (`menu_cb` returned
  the fixed current row, `bld_number_headless` returned 0); real stock picker could not move
  and quantity stayed 0. `bld.c/.h`: split prompts/menu/finish, async `BLD_STOCK_WAIT_MENU7`/
  `BLD_STOCK_WAIT_NUMBER` state (`stock_wait`/`stock_buy`/`stock_sel`/`stock_num_len`/`stock_num_buf[8]`), public
  `bld_stock_wait_kind`/`continue_menu`/`number_key` for the shared menu7 picker and raw-key
  1543:0CDE editor (Enter, digits len<7 leading-zero collapse, ESC reset, Backspace, others
  ignored, u32 clamp/transfer/messages/UI 1FDF). `loop.c/.h`: `LOOP_BLD_PAUSE_STOCK_MENU/
  NUMBER`, per-pass `text_03f5_len` + new `text_fill_rect_1fb` (1F3D:01FB) using live window
  geometry; FE/FD/F0/03F5 sync `text_x/y/num_*/draw_col` (F5 0x06 live text_y row 5, account
  label at window6 col 14); `BLD_EV_UI 1631:1FDF` redraws left-panel C-Bills from live session
  credits; exit syncs credits/holdings. SDL maps Backspace/Escape/numpad digits. New group 76
  `selftest_comstar_interactive` covers all 3 stocks, shared menu7 wraparound/defaults,
  digits/Backspace/ESC/7-digit/leading zeros, clamps/gates/zero sell, prospectus, Talk to
  others, panel refresh and Leave ComStar sync. Legacy 26 BLD pins/groups 1-75 unchanged.
  Real Xvfb/SDL fresh MAP1: 33 Right + 5 Up -> ComStar prompt -> menu/accounts/Buy-Sell flow
  with live panel credits 35→25→21→24. Docs economy/bld-bytecode/story-system/viewport/WIP/
  wiki/memory synced.
- **NPC world visibility fix (2026-12-27i):** two defects hid all nearby NPCs. (1) `0800:0848`
  is `83 7E E8 8D`: x86 sign-extends imm8 `8Dh` to `0xFF8D` = **-0x73**, not `+0x8D`; C's
  `overlay_window_cull` used `+0x8D` (same bound in 2A93 at `0800:2BC5`). Fixed lower bound
  `-0x73` (upper `+0xA7`, y `0xF080..0x0F98`). (2) `409A[16..23]` aliases `40AA[0..7]` and
  `40A6[4..11]` in one 24-byte region `409A..40B1`; C kept separate arrays, so fresh
  `pos_409a[16..23]` stayed 0 (descriptor `0xFE` instead of `0x10+0xFE=0x10E`) and 24C2's
  1732 stream id was not mirrored. Added `bld_pos_409a_aliases()` used at 4DC7/2DA8/combat
  `141A`/`bld_return`/`world_anim_sync_party`; group 60's post-141A expectation now reflects
  `40AA=0x10` overwriting slots 16..23. New fixture
  `fixtures/runtime/world_npc_visible_v1.json` (sha `7cb3bb5a…`, 5583 B; anchor
  `WORLD_NPC_CULL_0800_0848` file `0x3c48` len `0x3a`) records the live forced-state render
  (descriptor `0x10E` at `(104,96)`, 25 changed map pixels) and live settled state
  (`slot4 b8=0x12,b9=0, 4004[20]=0C5F/C017, 409A[20]=0x14 → id 0x112`). Group 70 checks
  step4 `0C45/C014` visible NPC `0x10E` at `(208,56)` frame `A639913F`, then step88
  `0C5F/C017` + live phase pins; group 72 pre-rolls 90 spins to that settled state and
  matches all 9 live frames; group 49 checks `-0x73`/`-0x74` cull boundary + `0x10E` pixels.
  **75 OK data+no-data**.
- **Fix:** `0800:051B:068F` party layer is `409E[i]+D562[i]` = `409A[4+i]+D55E[4+i]`;
  fresh `0x10+0x96=0xA6` is the 8×8 on-foot Jason figure (old code drew descriptor 0 =
  Locust from `409A[0]+D55E[0]`). Map staging now uses exact `104E(w)→2DA8(4,1) ramp→1886→1314`
  and exact `32B3/3D40` block refresh (`world_refresh_block_window`/`world_stage_mtp_cell`);
  `ov_exit` mirrors 2DA8 on the paint segment; `loop_world_set_cursor` syncs formation; SDL
  keeps/installs the `2FE8:0` attribute palette fold in-game instead of resetting to identity.
- **Evidence:** live 11:55 planes `map_plane0..3.bin` raw chunky `0xFA1BAA06`/map `0x3622A872`/
  left `0xA50BCF3D` and `map_mcp.png` mapped `0x3C775705`/map `0x20C3C435` both match
  `--new-game --frames 4` 64000/64000. Static pins: map-only `DE4150AE`, overlay `89554320`,
  full `96CB3402`, panel `7DF2D70B`; `--render-world` PPM md5
  `c0067d448630bb05953802f108af1551`; HUD real-map battle view pin `CC4C1847`.
- **Corrected-map consequences:** straight 23L+89D to Training blocks at prop `0x79`; route is
  verified BFS detour (167 steps, ends 0C2D/C072) + Right; M3.2a fresh forced encounter keeps
  mask `00A40000`/91 draws/6 rejects but 28DB scan does not engage (rounds/shots 0). New group
  70 `selftest_fresh_start` pins slots/blocks/hashes/palette/live golden frame. Real Xvfb/SDL
  default INFOCOM→title→MUSIC_WAIT→prompt→O15→MAP1 (250 frames, music 1/1) shows on-foot Jason
  in the correct city/palace map; `--new-game` colors match the live capture.
- **Page-transition follow-up (71 OK):** `world_traverse_exact` follows exact 0800:218F order
  with new `map_window_scroll_step` per-axis calls: vertical scroll → `world_process_refresh_queue`
  (full `2DA8` MTP read/tables/ramp/8 shared-RNG stock draws + `1886`) → horizontal scroll →
  drain again → `1314/1DF8`; `loop_2da8_grid_ramp` updates both exact/paint pages and calls new
  `world_map_apply_raw` so `WorldMap` trigger/name/tile tables track loaded MAPn pieces
  (`WorldMap.tile_cap` growth); exact 1DE9 codes mirror from paint after every moved step;
  `s_world_paint_w` updated. Tested C4→C3 loads MAP5 into cell3 (WorldMap 32×32/slot0=5/
  Mechit-Lube/0x022C,0xC008, RNG +8 draws, calls=1/file=MAP5.MTP), diagonal down+right
  0B7F/607F→0C00/7000 drains MAP2 cell6 then MAP3 cell5 (calls=2/rng_draws=16/last_map=3/
  last_cell=5, final Map3 0x0D36,0x7038, RNG +16), CC→CD empty keeps MAP1/no RNG, and GAME5
  refresh promotes WorldMap to MAP5. Group 71 `selftest_world_page_tables`; **71 OK data+no-data**.
  OPEN: direct harness paint-only jumps, full save/other-map matrix.
- **Direction-label consumer + 8-way movement (71 OK):** `world_dispatch_key` normalizes via
  canonical+0D1D and dispatches all eight DS:0x160 directions (arrows + PgUp/Home/End/PgDn
  diagonals + W/A/S/D/numpad aliases) through `world_facing_key` and exact repeat/legacy
  step; when D55C is clear it prints `world_direction_label` into window4 at fg 0x0F via new
  `world_panel_print_direction` (1E56:03F5 CR/flush/07CB scroll; persistent
  `WorldPanel.win4_cx/cy`). Added KEY_PGUP/KEY_HOME/KEY_END + SDL mappings. `walk1` GAME5+
  "South" gate now matches `AF82112F` (zero data skips); in-code tests row/cursor/scroll/
  clear; group 71 checks real C4→C3 "West" and diagonal KEY_PGDN "Southeast" + MAP2→MAP3.
  Real Xvfb/SDL Right paints 85 window4 pixels at (8,16), panel-other unchanged. 71 OK
  data+no-data; OPEN direct paint-only jumps/full save matrix/other window4 writers.

- **Emulated-original visual parity (72 OK):** Live Spice86 `UNBTECH.exe` (EGA adapter 3,
  drive 3, title Enter, first-time Enter -> fresh MAP1) paused GC[4] 4-plane dump compared
  directly to C `g_fb` 320x200 EGA-index frames (no palette fold). All 3 `240B` animation
  phases match byte-identical 64000/64000 for fresh (`FA1BAA06/A10B8F3E/628AA36B`, 35cr),
  Right (`FAA3BBCB/B1849540/58D7BA32`, 50cr, `"East"`), and Right+PgDn diagonal
  (`0888B2C1/B604A143/14BDD7B0`, `"East"`/`"Southeast"`) = 9/9 frames, 0 differing
  pixels. Group 72 `selftest_world_visual_parity`; fixture
  `fixtures/runtime/world_visual_parity_v1.json` (required, manifest
  `world_visual_parity_v1`); local frames/side-by-side PNGs
  `/mnt/data/opencode/world-visual-verify/`. Gates green; title/O15/prompts/deeper
  selectors/combat remain future visual capture matrix.

- **BLD entry scene clip + Citadel/Request-Katrina original-frame parity (73 OK):** fixed the
  reported missing Citadel left-panel picture/viewport rendering. `0FDC:008E..00AC` calls
  `0800:48B7(scene,1)` when `DS:0x141A[bld_index]` is nonzero (26-byte table, file `0x3B5CA`,
  fixture `DS_141A_bld_scene_anm`): CITADEL(1)→O17, REPAIR(5)/GARAGE(8)→O18, PARTY(11)→O19,
  ARENA(10)→O20, WEAPON(3)/ARMOR(4)/WEAPON2(15)→O21; 0 = no call. `loop.c` adds
  `s_bld_scene_anm[26]`/`world_entry_scene()` (one raw RNG draw, `anm_play_gate`,
  `anm_load_index`/`anm_stream_next`, `world_panel_set_o15_frame`, `anm_draw_frame` at
  window4 `(8,8)`) called on world entry; the scene frame persists over the retained left
  panel and the BLD script paints window-6 text on the right. The world prompt is now exact
  `1CD3:17C6` window 7 `(14,10,25x5)` select/clear/9-patch frame 0 instead of full-screen
  window 0, and `loop_world_prompt_answer` no longer calls `render_clear(0)`. Outer epilogue
  clear erases `WorldPanel.win4` before `4CAC(1)`. `135D:0004` corrected: endgame ENTRANCE
  arg 0x14/D342 Star League cache room reveal only (loads STARLEAG.ICN→A400, recurses
  `0FDC:0008(0x17)` INSTRUCT), **not** ordinary building interiors.
- **Golden frames:** live Spice86 4-plane EGA-index captures: Citadel entry full frame FNV
  `F7B1CBB7`, Request Katrina FNV `93D5B540`, O17 88×88 crop FNV `AF24C68A`; C matches both
  full 320×200 frames **byte-identical 64000/64000** (0 differing pixels). New required
  fixture `fixtures/runtime/citadel_scene_visual_v1.json` (manifest
  `citadel_scene_visual_v1`); local originals/C frames under
  `/mnt/data/opencode/citadel-visual-verify/`. New group 73 `selftest_citadel_scene` ->
  **73 OK data+no-data**; all prior 72 groups/26 BLD pins/fresh/HUD/save/action pins green.
  HARNESS/OPEN: scene pre-delay/per-frame waits collapsed to final shown frame; direct
  `--bld`/`loop_enter_bld_name/slot` harness does not route the world-entry scene call;
  endgame `135D:0004` room graphics/0AB6/D118/3248 identities remain partial OPEN.

- **Citadel “Talk to others” blocking flow + world NPC walk (74 OK):** F5 case 0x0C now
  stages real nested waits in interactive wait-hold mode (`BldState.blocking_ui`,
  `talk_wait` KEY/MENU14, `bld_talk_continue`); the loop bridge renders/drives key waits and
  menu 0x14, preserving Citadel menu 8 row 3 across returns; legacy/headless sync path and
  26 BLD pins unchanged. Four live Spice86 EGA 4-plane-index frames match C **byte-identical
  64000/64000**: Nobody + FB wait (`AAAB7A7E`), after-key menu8 row3 (`AB41F65B`), NPC list
  with slot1 `b8=0x12,b9=5` (`4DB27C0B`), selected Marcos Lyton dialogue + wait (`A02EA051`);
  fixture `fixtures/runtime/citadel_talk_visual_v1.json` (manifest `citadel_talk_visual_v1`),
  local `/mnt/data/opencode/talk-visual-verify/`. World `24C2` now uses the real ported
  `1631:0006` path step/blocker with rebuilt 1DE9 window, fixed signed dx/dy thresholds,
  mirrored `4024/4056`/`4014/4046` aliases of `4004/4036[8..23]`, and the corrected 051B
  gate (`b9==0` draws NPC; `D1F9` aliases b9). Group 74 `selftest_citadel_talk` proves real
  MAP1 slot4 expiry→16 Right→walk→arrival (`0C45/C014` → `0C66/C014`, `b8=0x27`, `b9=0x17`,
  dest `0C11/C059`, aliases cleared). Natural full live 24C2 walk frame sequence remains OPEN
  (live forced render + settled state captured 2026-12-27i; see above).

- **Map-animation cadence mirror (75 OK):** original `0800:0000` idle gate decoded:
  `[bp-0x1A]` init 0, reload `0x0A` at `l0800_044A`; each no-key iteration calls
  `1F3D:0006(1)` (one vertical retrace via `207F:0B40`), then `DEC`/`JNS 0800:020A` skips
  timer/encounter/economy/`240B`/`24C2`/render until the counter goes negative. Thus idle
  map animation advances every **11 vertical retraces** (~157 ms min, 6.37 Hz; `24C2`
  every 3rd spin ~33 retraces), and any key forces an immediate spin. C `loop_run` now
  mirrors this via `loop_idle_spin_step` / `LOOP_MAINLOOP_IDLE_RELOAD 0x0A`, keeping
  modal BLD/quiz/prompt/menu/mission service per retrace. Live Spice86 fresh-MAP1 `w5800`
  capture (26 transitions/5 s, mean 0.1938 s) is stored in required fixture
  `fixtures/runtime/world_anim_timing_v1.json` (manifest `world_anim_timing_v1`,
  sha `9c4438e9…`, 3156 B); new group 75 `selftest_world_timing` -> **75 OK data+no-data**.
  C probe: 300 loop iterations = 4.215 s, ~28 active spins (phase=1), not 300. Real
  Xvfb/SDL Citadel prompt/menu/Talk frame hashes unchanged. Related fix: `D320=0xFF`
  cooldown is 255 active spins ≈ 40 s idle, not 3.6 s/255 raw retraces.

- **Title SIF music timing correction (75 OK):** `204B` PC path decoded: `204B:0048`
  reprograms PIT channel 0 to divisor `0x0FFF` (291.375 Hz, 3432 µs/tick); `204B:0306(1,
  244B, 246C, 4)` sets stream `246C:244B`, reload `4`, handler `[cs:0016]=0x0298`;
  `204B:0298` reads one SIF byte every 4 ticks = **13.727998 ms** (~72.845 events/s),
  bit7 = rest (PIT divisor `0x000E`), else note via table `204B:0121` and
  `divisor=(1193182/base)<<(8-octave)`; `00 00` ends. 4352 bytes = **59.744 s** (old C
  used default 18.2 Hz PIT tick 54925 µs -> 219.7 ms/event / 956.1 s = 16× too slow).
  C now uses `STARTUP_TIMER_DIVISOR 0x0FFF`, `STARTUP_IRQ_US 3432`, `STARTUP_EVENT_US
  13728`, exact PIT-divisor note Hz (`0x4C`→1319), and `StartupTone.us`/`PlatTone.us`
  exact microsecond playback; group 44 checks 4351 events at 4187 retraces and 4352 +
  ATTRACT at 4188. Required fixture `fixtures/runtime/title_music_timing_v1.json`
  (manifest `title_music_timing_v1`, sha `71771d5a…`, 3364 B); **75 OK data+no-data**;
  Tandy 4-byte/20-tick path (~74.67 s) and cue timing remain HARNESS/approximate.
