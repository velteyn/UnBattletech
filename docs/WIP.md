# Work In Progress — open gaps & next actions

> **Master sequence + unknown-closure register:** [`../btech-c/PLAN.md`](../btech-c/PLAN.md) (Part I).
> **Living document.** Update on every work session so nothing is lost across network/session

**Session 2026-12-28b (11B8:1762 damaged-weapon bounds audit/guard — 77 OK):** Picked the remaining explicit ammo-purchase open item (`1762 damaged-weapon out-of-range read`) from the TODO list.
- **Finding/fix (bld.c):** `11B8:1762` scan masks raw `&0x7F` to `0x10..0x20`, then `19B2` uses signed `cmp byte,1Ah; jl 199D`, so damaged bit-7 raws `0x90..0xA0` are skipped before any weapon-name (`DS:0x2EC7+raw*0x11`) or per-round price (`DS:0x2046+raw` / effective `DS:0x2060`) access. Added explicit C helpers `bld_ammo_weapon_ok(raw)` (only 0x18 or signed >=0x1A and <=0x20) and `bld_ammo_price_for(raw)` (bounds guard before `s_ammo_price[9]`) used by both legacy sync and blocking paths; no reachable behavior change.
- **Tests:** group 53 `selftest_bld_helpers` sweeps every damaged raw 0x90..0xA0 and asserts no weapon-name/signed-number print, no credit/round mutation, and only BUY/NONE/DAMAGED ammo text; plus mixed damaged 0x9A + valid 0x1A LRM5 offers only the valid weapon with qty 0. **77 OK data (0 skips) + no-data (123 skips)**; make/CMake 0 warnings, ASan/UBSan/LSan clean, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools/diff-check green. Docs bld-bytecode/story-system/WIP/PLAN/README/wiki/memory synced. **OPEN:** 1762 damaged-weapon OOB closed; remaining ammo/ComStar open items are screen FNV pins and inferred 0CDE raw selector identities.

**Session 2026-12-28a (0FAE:11AB critical presentation flag/`Critical!` side effect — 77 OK):** User asked to pick another item from the TODO list. Chose the open combat micro-item “Crit presentation side effects — `"\rCritical!"` / `0x4586` notification flag omitted in C”.
- **Fix (battle.h/.c):** added `BattleState.combat_messages` (`DS:2E38` mirror: 0=None,1=Brief,2=Verbose from `183B:24F0`; default 0 BSS/None because the `24F0` message-menu prompt/outcome wiring and live GAME5 `[2E38]` value remain OPEN). `battle_crit_handler` now takes `BattleState *b` and, after the entry 2D6 budget and before the overkill branch (exact `0FAE:11AB` order: message path precedes overkill `budget=0`), sets `b->flag_4586 = 1` when `combat_messages != 0 && budget != 0`. `battle_apply_damage_loop` passes `b` at both site-1/site-2 calls. `loop_battle_view_draw` already appends DS:0x315E `"\rCritical!"` while `flag_4586` is set; `battle_present_post_shot` remains the modeled `1AE8:0D09/0D41/0D6E` consumer (clear only when `3986!=0`, `0D6E` draw if `C620` matches mapped target and `2E3A!=0`).
- **Tests:** `v11_crit` now sets `combat_messages=1` and asserts the overkill call sets `flag_4586=1`; message gate 0 suppresses the flag and Verbose (2) sets it. All existing 2D6/overkill/163E draw expectations unchanged. **77 OK data (0 skips) + no-data (123 skips)**; make/CMake 0 warnings, ASan/UBSan/LSan clean, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools/diff-check green. Docs combat-system/WIP/PLAN/README/wiki/memory synced. **OPEN:** `183B:24F0` messages prompt/default wiring + live `[2E38]`; full cross-shot `0x4586` lifecycle/`24F0/2556` outcome enum; ammo/status display.

**Session 2026-12-27l (Godot roadmap archived + 1467:0B98 party-menu formatter complete — 77 OK):** User asked whether the remaining-items list was in the roadmap and suggested archiving the confusing old Godot approach, then picking another obvious item.
- **Archive:** moved the frozen Godot 4/C# documents out of `docs/rebuild/` into `docs/archive/godot-track/` (`roadmap.md`, `progress.md`, `fn1cd3-diff.md`, plus archive README) and left `docs/rebuild/README.md` as a pointer stub. Updated links in `docs/INDEX.md`, `docs/context.md`, `engine/viewport.md`, `formats/memory-map.md`, `docs/WIP.md`, `btech-c/PLAN.md`, and historical WIP notes; active plan remains `btech-c/PLAN.md` (M0–M7) + `docs/WIP.md`.
- **1467:0B98 formatter (bld.c/.h):** implemented the missing pilot + suffix + mech-name candidate print for F5 0x22 room pop, legacy 0x2C ammo, and blocking 0x2C ammo via shared `bld_party_print_candidate()`. Per assembly: pilot id = zero-extended `story[slot][0x79]` → DS:0x1CA table; `03F5` pilot; `03F5(DS:0x2900 "'s ")` (file 0x3CAB0, 3 B); if D324 (`state[0x18]`) == 0 print `story[slot]` from offset 0; else build scratch from `D452[slot]` (stored first char) + `strcpy(story[slot]+1)` (`207F:3B68`) and print it; then `1CD3:181E` newline. Append-only `BLD_PRINT_ROOM_PILOT_SUFFIX` source; safe 0x7D stride bound (original unbounded, OPEN guard). Legacy sync `bld_party_menu_model` now also prints candidates and sets `menu17_top=text_y`→1; blocking/room paths sync `room.cur_story`.
- **Tests:** group 77 now asserts "Jason's LOCUST" and "Rex's WASP" lines for D324 stored candidates; room pop tests cover pilot names, `"'s "`, normal story names, D324 stored-char reconstruction (`stored 'L' + story "OCUST"` etc), event counts and 0x7D unterminated guard. Existing legacy 0x2C test 1762 still passes. **77 OK data (0 skips) + no-data (123 skips)**; make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check green. Docs story-system/bld-bytecode/WIP/AGENTS/PLAN/wiki/memory synced. **OPEN/HARNESS:** ammo/ComStar screens still lack original-frame FNV pins; 0CDE raw selectors inferred; 1762 damaged-weapon bit7 raw read closed 2026-12-28b (signed skip + explicit range guard/test).

**Session 2026-12-27k (REPAIR/Mechit-Lube ammo purchase blocking F5 0x2C + 1543:0CDE second caller — 77 OK):** User recalled another in-game numeric input (a scientist/technician asking for a number). Audited all `1543:0CDE` callers: `11B8:18F4` (ammo purchase F5 0x2C) plus `1CD3:05B9/0814` (ComStar stock buy/sell); only `REPAIR.BLD` (Mechit-Lube) menu option 3 "Buy 'Mech ammunition" calls F5 0x2C, where the techs print "Your <weapon> could use some ammunition. You've expended N rounds. Reloads cost P C-bills each. How many do you want to buy?" (Dr. Tellhim/HUT has no numeric entry; its gauntlet is skill/menu/story checks).
- **Fix (bld.c/.h):** new blocking F5 0x2C path (`bld_disp_1762_blocking`) when `blocking_ui && resumable_active`; state fields `ammo_wait/stage/i/raw/damaged/found[10]/diff/price/num_len/num_buf[8]`; APIs `bld_ammo_wait_kind/continue_menu/number_key/key_dismiss`. Stages `BLD_AMMO_WAIT_MENU17` (1467:0B98 party menu, prints candidate story-name lines + newline, menu17 rows/top/selection), `BLD_AMMO_WAIT_NUMBER` (raw 1543:0CDE per ammo-using weapon; digits/leading-zero collapse/Backspace/ESC/Enter), `BLD_AMMO_WAIT_KEY` (full-magazine max message, over-capacity carry warning before buying, out-of-money residual, no-ammo, damaged-only). Exact purchase loop: price raw 0x18 constant 2 else table `0A 0F 19 1E 1E 3C 50`, credits/holding byte increments, UI 1FDF per round + final 1FDF, signed capacity clamp, qty 0 skip. Legacy sync path/26 BLD pins unchanged.
- **Fix (loop.c/.h):** new `LOOP_BLD_PAUSE_AMMO_MENU/NUMBER/KEY`; loop drives menu17 through text_menu_begin/step, renders the shared 0CDE band (`text_03f5_len` + `text_fill_rect_1fb` with live window geometry) from `ammo_num_buf`, blocks AMMO_KEY until a real key, and advances `bld_ammo_continue_menu`/`bld_ammo_number_key`/`bld_ammo_key_dismiss` across stages before resuming BLD after F5. (ComStar stock path shares the same renderer helper.)
- **Tests:** new group 77 `selftest_repair_ammo_interactive` enters shipped REPAIR.BLD via `loop_world_enter_name` with wait_hold=1 and covers two-mech party menu 0x17 with printed LOCUST/WASP lines, row1 selection, LRM10 price15 diff8, typed "12" carry warning blocks before buying then buys 8 rounds=120cr (300->180) with 1FDF, second visit LRM5 price10 with 25cr qty5 buys 2 rounds then out-of-money residual key wait (5cr/2 rounds), full-magazine max key wait, no-ammo message, damaged-bit no-ammo+damaged messages, and Leave row5 FF world return credit sync. **77 OK data (0 skips) + no-data (123 skips)**; make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check green. Docs story-system/bld-bytecode/viewport/WIP/README/PLAN/wiki/memory synced. **OPEN/HARNESS:** ammo screens not yet original-frame FNV pinned; D324 stored-party pilot-name formatter closed 2026-12-27l (next session); non-matching 0CDE raw selector identities stay inferred.

**Session 2026-12-27j (ComStar interactive stock selection + 1543:0CDE quantity input fixed — 76 OK):** User reported on ComStar you cannot choose all stocks and cannot input quantities; revised the whole ComStar flow.
- **Root causes:** `bld_disp_stock` (F5 0x07/0x08) called synchronous `menu_cb(7)`/`number_cb` inside F5 dispatch; in real play `menu_cb` returned the current menu7 row and `world_configure_bld` installed `bld_number_headless` returning 0, so the picker could not move and quantity was always 0 (while `bld_disp_stock` also bypassed the 1543:0CDE internal editor). The event bridge also did not mirror live window cursor/geometry into `BldState` (`text_y`/`draw_col` stale) and `BLD_EV_UI 1631:1FDF` only recorded the id (left-panel C-Bills stale).
- **Fix (bld.c/.h):** split stock trading into `bld_stock_begin_prompts`/`bld_stock_after_menu`/`bld_stock_finish`; when `blocking_ui && resumable_active` cases 0x07/0x08 return wait and stage `BLD_STOCK_WAIT_MENU7` then `BLD_STOCK_WAIT_NUMBER` (`stock_wait`/`stock_buy`/`stock_sel`/`stock_num_len`/`stock_num_buf[8]`). New `bld_stock_wait_kind`/`bld_stock_continue_menu`/`bld_stock_number_key` implement the shared menu7 picker (Buy row0 DefHes / Sell row1 NasDiv / shared selection persists) and raw-key 1543:0CDE semantics (Enter, digits len<7 leading-zero collapse, ESC reset, Backspace truncate, others ignored, u32 qty clamp/holding transfer/messages/UI 1FDF). Legacy sync callers and 26 BLD pins unchanged.
- **Fix (loop.c/.h, font.c/.h, platform.c):** new `LOOP_BLD_PAUSE_STOCK_MENU`/`LOOP_BLD_PAUSE_STOCK_NUMBER`; loop drives menu7 via `text_menu_begin/step` and the numeric editor each pass (`text_03f5_len` at saved cursor + new `text_fill_rect_1fb` 1F3D:01FB erase band with live window geometry, fg 2/adapter0 1 -> 0F). `bld_bridge_sync_window_state()` mirrors FE/FD/F0/03F5 window cursor/geometry into `text_x/text_y/num_*/draw_col`; `BLD_EV_UI 1631:1FDF` redraws the left panel C-Bills from live session credits; `world_bld_return`/`new_game_session_out` syncs credits/holdings; SDL maps Backspace=0x08/Escape=0x1B (no global quit)/KP0-9 digits.
- **Audit/tests:** new group 76 `selftest_comstar_interactive` enters shipped COMSTAR.BLD through `loop_world_enter_name` with wait_hold=1 and covers entry/talk F5 0C/Inspect accounts F5 06 (text_y=5 holding row)/account menu 0x0B/Buy-Sell-Cancel shared menu7 wrap + defaults/all 3 stocks/digits+Backspace+ESC+7-digit+leading zeros (45 DefHes, 25 NasDiv, 3 BakPhar)/sell 10 NasDiv/overbuy 9999->937 clamp/broke-buy gate/wrong-stock sell/zero sell/prospectus/confirmation wait-key/live left panel 1631:1FDF refresh/Leave ComStar exit sync. **76 OK data (0 skips) + no-data (122 skips)**; all gates green (clean make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, round_ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check). Real Xvfb/SDL on fresh MAP1: 33 Right + 5 Up -> ComStar prompt -> Return entry menu; Inspect accounts/story/account screen; Buy picker all 3 stocks; typed 1,2,Backspace,0=10 NasDiv -> left C-Bills 35->25 vs stale C-bill account 35; 9,9,Escape,4=4 BakPhar (25->21); Sell default NasDiv row1, 3 sold (21->24); account screen lists all holdings. Docs economy/bld-bytecode/story-system/viewport/WIP/README/PLAN/wiki/memory synced. **OPEN/HARNESS:** non-stock F5 0x2C ammo quantity was outside this ComStar fix (closed 2026-12-27k group 77 blocking ammo purchase); 1543:0CDE raw selector identities 39A0/39A4/3990 remain inferred (behavior uses live window geometry); zero-amount/full-buy panel etc covered by group 76; prospectus pages only text capture (no original-frame FNV yet).

**Session 2026-12-27i (NPC world visibility — sign-extended cull + 409A/40AA alias — 75 OK):** User reported not seeing NPCs wandering around the world map. The 24C2 walk and 051B draw path were already decoded (2026-12-27f), but two defects hid every nearby NPC:
- **Cull lower bound sign extension:** `0800:0848` is `83 7E E8 8D` = `cmp word [bp-0x18], imm8 8Dh`; x86 sign-extends `8Dh` to `0xFF8D` = **-0x73**, not `+0x8D`. C `overlay_window_cull` used `+0x8D` and culled every NPC near the cursor (same bound in `2A93` at `0800:2BC5` `83 7E FA 8D`). Upper x = `0x00A7` (`81 7E E8 A7 00`), y = `0xF080..0x0F98`, borrow sum must be 0. **Fix:** lower bound `-0x73`.
- **409A alias split:** original `409A` is one 24-byte region `409A..40B1`: `409A[12..23] == 40A6[0..11]`, `409A[16..23] == 40AA[0..7]`. C kept `pos_409a[24]`/`pos_40a6[12]`/`pos_40aa[8]` separate, so 4DC7 `505F`/2DA8 wrote `pos_40aa=0x10` while `pos_409a[16..23]` stayed 0; 051B therefore used descriptor `0xFE` instead of `0x10+0xFE=0x10E`, and 24C2's 1732 stream id in `409A[16+slot]` (live slot4 `0x14` → `0x112`) was not mirrored. **Fix:** new `bld_pos_409a_aliases()` (`bld.h/.c`) syncs `pos_40a6=pos_409a[12..23]`, `pos_40aa=pos_409a[16..23]` at 4DC7/2DA8 (`loop.c` + `bld.c`), combat `141A`/`bld_return`, and `world_anim_sync_party`. Combat `141A`'s `40AA=0x10` now correctly overwrites `409A[16..23]`; group 60 v60 mirror expectation was corrected (slots 0..15 mirror battle, slots 16..23 are 0x10 after 141A).
- **Live evidence (fixture `fixtures/runtime/world_npc_visible_v1.json`, sha `7cb3bb5a…`, 5583 B; manifest id `world_npc_visible_v1`; anchor `WORLD_NPC_CULL_0800_0848` file `0x3c48` len `0x3a` sha `28e85d30…`):** forced Spice86 state (cursor `0C45/C019`, slot16 `b9=0`, X/Y `0BB8/C019`, `409A[16]=0x10`, `D55E[16]=0xFE`) drew descriptor `0x10E` 8×8 at `(104,96)`; original frame matched the 8×8 pixel pattern exactly (25 map pixels changed; 7 opaque pixels coincided with base map colours). Natural fresh MAP1 live memory read after idle: `pos_rec[4] b8=0x12,b9=0`, `4004[20]=0C5F`, `4036[20]=C017`, `409A[16..23]=10 10 10 10 14 10 10 10`, `D55E[16..23]=FE×8` → slot4 descriptor `0x112`; the earlier 11:55 `world_visual_parity_v1` frames were captured in this settled state after slot4 left the same-page window.
- **C verification:** fresh golden (group 70) now checks step4 first 24C2 tick: record4 `b9=0`, `4004[20]=0C45`, `4036[20]=C014`, `409A[20]=0x10` + aliases, descriptor `0x10E` 8×8, frame FNV `A639913F` at `(208,56)`; then continues to step88 = 28 more 24C2 ticks where slot4 freezes at live state `0C5F/C017`, `409A[20]=0x14`/alias `0x14`, descriptor `0x112`, and the 11:55 live pins (raw `FA1BAA06`/map `3622A872`/panel `A50BCF3D`, mapped `3C775705`/`20C3C435`) all match. Group 72 `selftest_world_visual_parity` pre-rolls 90 `phase_render` spins (30 24C2 ticks, w5800/spin back to 0), asserts `0C5F/C017`, then dispatches Right/PgDn and matches all 9 live phase frames 64000/64000. Group 49 `selftest_world_overlay` adds cull `-0x73`/`-0x74` boundary checks and a live forced-state 8×8 plane check against `mechshap_desc(0x10E)`. **75 OK data+no-data**; all gates green (make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, round_ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check). Docs world-map/viewport/memory-map/story-system/fixtures README/WIP/README/btech README/PLAN/wiki/memory synced. **OPEN/HARNESS:** natural full 24C2 walk frame sequence from boot was not captured frame-by-frame (forced-state render + live settled state + C step4/88 state pinned); off-window NPCs freeze until cursor approaches; per-map schedule rows beyond MAP1 remain.

**Session 2026-12-27h (title SIF music timing decoded + fixed — 75 OK):** User reported the initial/title music is far too slow in C. Decoded `204B` module (file base `0x1B8B0`): `204B:0048` hooks `INT8` to `204B:0020` and reprograms PIT channel 0 to divisor `0x0FFF` (1193182/4095 = **291.375 Hz**, **3432 µs/tick**), not default 18.2 Hz. `204B:0020` calls far `[cs:0016]` every timer tick; PC path `204B:0306(1, off=244B, seg=246C, reload=4)` calls `204B:0233` (stores stream pointer, `[cs:020A]=4`, `[cs:0209]=1`) and sets `[cs:0016]=0x0298`. `204B:0298` decrements `[cs:0209]`, reloads `4` and reads one stream byte at zero: bit7 set → rest (PIT ch2 divisor `0x000E` ≈85 kHz inaudible); bit7 clear → note via `204B:0139` (`octave=note/12`, `semitone=note%12`, table `204B:0121` `{4186,4435,4699,4978,5274,5588,5920,6272,6645,7040,7459,7902}`, divisor `(1193182/base) << (8-octave)`, out `0x42`); `00 xx` escape and `00 00` end → `204B:0179` speaker off/pointer `0x0186`, `204B:033C` end detect, `204B:0091` restores INT8/PIT0 `0xFFFF`. One byte lasts `4*4095/1193182 = 13.727998 ms` (~72.845 events/s), so 4352 bytes = **59.744 s**; old C used `STARTUP_IRQ_US=54925` (default 18.2 Hz) → 219.7 ms/event/956.1 s, **16× too slow**. Tandy path `02E4/024F`: 4 bytes/event, reload `0x14` (20 ticks) ≈74.67 s (SN76489 not ported). **Fix:** `startup.h/.c`: `STARTUP_PIT_HZ 1193182`, `STARTUP_TIMER_DIVISOR 0x0FFF`, `STARTUP_IRQ_US 3432`, `STARTUP_EVENT_US 13728`; exact PIT-divisor note conversion (`startup_note_hz(0x4C)` now 1319, was floor 1318) and `StartupTone.us` exact duration; `platform.h/.c` `PlatTone.us` used for sample count (`audio_set_tone`); `main.c` forwards `us`; cue tones still ms-based; tests updated to expect `ms=14`,`us=13728`, `hz=1319`, and exact retrace boundary in group 44: 4187 retraces → `music_event=4351`/MUSIC_WAIT, 4188 → 4352/ATTRACT (`music_stops=1`). New required fixture `fixtures/runtime/title_music_timing_v1.json` (manifest `title_music_timing_v1`, sha `71771d5a…`, 3364 B); `fixtures/README` updated. **75 OK data+no-data** (group count unchanged); all gates green (clean make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop 0/10, ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check). Docs main-loop/file-formats/WIP/README/btech README/PLAN/wiki/memory synced. OPEN/HARNESS: Tandy SN76489 4-byte/20-tick output path not ported; PC square-wave backend still integer-period synthetic waveform and audio callback scheduling, not cycle-exact PIT/IRQ timing; cue DS:0x5008 durations still approximate.

**Session 2026-12-27g (map-animation cadence + original idle-retrace gate — 75 OK):** User reported world-map animations are much too fast in C. Decoded the original `0800:0000` idle gate rather than fitting a delay. `[bp-0x1A]` (main stack local) starts at 0 (`0800:000E`), reloads to `0x0A` at `l0800_044A` after each active spin, and each no-key iteration in the `1F3D:002F()==0` path calls `1F3D:0006(1)` (which calls `207F:0B40` once; arg-1 = one full vertical retrace via port `0x3DA` bit 3) then `DEC [bp-0x1A]` + `JNS 0800:020A`: phases 2-6 (input/051B, timer, encounter RNG, economy, `240B`/`24C2`, `1314/18EF/051B/06C3`, BLD phase) are skipped until the post-decrement value goes negative. Result: **11 vertical retraces per active spin** (~157 ms min / 6.37 Hz at 70.086 Hz; `24C2` every 3rd spin ≈ 33 retraces / 0.47 s min), while any key or `[3938]` input sets the activity flag and runs an immediate spin. The old C `loop_run` ran `phase_render` every 14 ms iteration (70 Hz), 11× too fast. **Live evidence:** fresh MAP1 Spice86 `w5800` transition capture (26 transitions / 5 s) mean `0.1938 s` (min 0.1806, max 0.2068; includes emulator render time and HTTP poll overhead) -> new required `fixtures/runtime/world_anim_timing_v1.json` (manifest `world_anim_timing_v1`, sha `9c4438e9…`, 3156 B). **Fix:** `loop.c` adds public `loop_idle_spin_step(int *counter, int had_input)` + `LOOP_MAINLOOP_IDLE_RELOAD 0x0A`; `loop_run` in normal world mode waits one retrace per no-key iteration, skips timer/combat/economy/render on the 10 non-negative decrements and runs active phases only on the release/key spin, reloading `0x0A` before render; modal owners (BLD/quiz/prompt/menu/mission) keep per-retrace service cadence so their inner waits/timers stay correct. **Related correction:** main-loop `D320` cooldown decrements once per active spin, so `D320=0xFF` is 255 spins ≈ 40 s idle (old docs 3.6 s/255 retraces corrected in main-loop/story/combat). **Tests:** new group 75 `selftest_world_timing` (initial 0 active on first retrace, reload 10 => 10 skips + 11th active, key immediate, NULL guard) => **75 OK data+no-data**; C loop probe 300 retrace iterations = 4.215 s, phase=1 (~28 active spins, not 300). Real Xvfb/SDL rechecked: Citadel prompt/menu/Talk frames unchanged (hashes identical; Nobody holds, Return restores row3). Gates green (make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, round_ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check). Docs main-loop/viewport/world-map/story/combat/memory-map/WIP/fixtures README/README/PLAN/wiki/memory synced. OPEN: no wall-clock rendering-cost modelling beyond vertical retraces; measured live cadence includes emulator render overhead; modal C service cadence remains per-retrace (HARNESS design).

**Session 2026-12-27f (Citadel “Talk to others” blocking flow + original-frame parity + world NPC 24C2 walk — 74 OK):** User reported Citadel → Talk to others didn’t behave like the original: in the original with no available NPC it prints “Nobody here seems interested in talking to you.” and waits for a key; with an available NPC it lists them, lets you pick, shows their dialogue and waits, then returns to the menu; NPCs themselves walk around the map and become available. Verified and fixed:
- **Interactive blocking F5 0x0C (`bld.c/.h`, `loop.c`):** `BldState.blocking_ui` set by `loop_bld_set_wait_hold`/`loop_stage_bld`; in interactive wait-hold mode `bld_disp_talk` returns wait and stages `BLD_TALK_WAIT_KEY`/`BLD_TALK_WAIT_MENU14`; `bld_talk_continue` advances Nobody/bump/dialogue key waits and menu 0x14 selection. The loop bridge (`bld_bridge_enter_nested_talk`, menu 0x14 row/selection sync via `bld_menu_cells_in`, `phase_bld` resume gating) renders/drives the nested waits with real keys, preserves selection (`Done` returns to Citadel menu 8 row 3), and keeps IP parked while waiting. Legacy/headless synchronous path and 26 BLD pins unchanged.
- **Golden original frames:** live Spice86 EGA (adapter 3, 4-plane A0000 dump) captured and C matched byte-identical 64000/64000: Nobody + FB wait FNV `AAAB7A7E`/md5 `396769e5…`; after-key menu8 row3 `AB41F65B`; NPC list menu14 with slot1 patched `b8=0x12,b9=5` `4DB27C0B`; selected NPC row0 dialogue + wait `A02EA051`. New required fixture `fixtures/runtime/citadel_talk_visual_v1.json` (4653 B, sha `67770a4b…`, manifest `citadel_talk_visual_v1`); local `/mnt/data/opencode/talk-visual-verify/`.
- **World NPC 24C2/pathfinding (`world_anim.c`, `loop.c`):** ported `1631:0006` world step/blocker (`loop_world_move_0006`, `loop_world_blocker_16ab`) using rebuilt 1DE9 properties (`map_window_rebuild_1314`), gate `w0150`, shared stall timer/parity DS:0x315A/0x315C (init 0x64/0), turn table, occupancy scans; fixed `24C2` signed dx/dy normalization thresholds to `0xFF80`/`0xF080`/`0x0F80` + `0x1A`/`0x0C`; unified `4024/4056` and `4014/4046` aliases of `4004/4036[8..23]` mirrored in new-game/`2DA8`/`104E`/combat `141A`/`bld_pos_4024_sync`/all 24C2 writes; fixed 051B NPC gate to draw only when record `b9==0` (`D1F9` aliases `D399`, old inverted gate and WorldOverlayState.d1f9 removed).
- **Existing-document corroboration:** `docs/walkthrough/bt-walkthrough-1.md` §intro (and `bt-walkthrough-2.md` §advice) already records the play pattern "hang around outside a building; when you see somebody enter, follow them inside and immediately try to talk." This is the 24C2 visible/countdown model: `b9==0` walking/drawn outside; on arrival position clears, `b9=RNG&0x1F` nonzero, `b8` high nibble becomes the Talk group → listed inside only during the countdown window; when `b9` expires the NPC re-emerges at the next waypoint. Also corrected §18.1: the old "generic background NPCs are 240B tile animation" claim is unsupported (no shipped map composes an animated tile); 24C2 slots are the visible walking/entering NPCs.
- **Verification:** new group 74 `selftest_citadel_talk` checks the four frame FNVs, menu state, key wait holds, return selection, and real MAP1 slot4 expiry (`b8=0x12,b9=1`) at `0C45/C014`, cursor 16 Right to `0C55/C019`, real 24C2/1631:0006 walk/arrival at t=104 (`0C66/C014` → `b8=0x27`, `b9=0x17`, dest `0C11/C059`), alias clears. Groups 49/50/60/61 updated for corrected alias/gate expectations. **74 OK data+no-data**; 73 prior groups/26 BLD pins/fresh/HUD/save/action pins unchanged. **OPEN/HARNESS:** live original 24C2 walk/arrival frame sequence not directly captured (C shares the verified 1631:0006 step and real MAP1 staging); eager 1DE9 rebuild happens before each 24C2 call matching previous render; other MTP waypoint/lookup values beyond MAP1 only file-staged. Docs world-map/viewport/bld-bytecode/memory-map/story-system/fixtures README/WIP/README/PLAN/AGENTS/wiki/memory synced.

**Session 2026-12-27e (BLD entry scene clip + Citadel/Request-Katrina original-frame parity — 73 OK):** User reported entering Citadel → Request to see Katrina shows a left-panel picture in the original but no picture/viewport rendering in C. Verified static + live: `0FDC:008E..00AC` checks the 26-byte **BLD entry scene table** `DS:0x141A[bld_index]` (file `0x3B5CA`, fixture `DS_141A_bld_scene_anm` sha `710b0d54…`; values `0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0` = CITADEL→O17, REPAIR/GARAGE→O18, PARTY→O19, ARENA→O20, WEAPON/ARMOR/WEAPON2→O21) and calls `0800:48B7(scene,1)` before `0FDC:01C0`; `48B7` always consumes one raw `207F:0BC0` draw, forces gate for index>7, plays frame 0 and leaves O17 at window 4 `(8,8)` over the retained world panel. The world prompt `0800:1C12:1E02` uses `1CD3:17C6` = select window **7** `(14,10,25x5)` + clear + 9-patch frame 0; the old C prompt used window 0 full-screen clear, and `loop_world_prompt_answer` called `render_clear(0)`, wiping left panel/map. `135D:0004` was also mislabeled general building interior: it is only the ENTRANCE arg 0x14/D342 endgame Star League cache room reveal (`0FDC:018C/01B7`), loading STARLEAG.ICN via `0260`→A400/w3988=2 and recursing `0FDC:0008(0x17)` INSTRUCT; ordinary buildings use the scene clip + window-6 BLD text. **Fix:** `loop.c` adds `s_bld_scene_anm[26]`/`world_entry_scene()` (one RNG draw, `anm_play_gate`, ANM decode, `world_panel_set_o15_frame`, `anm_draw_frame` at (8,8)), public `loop_world_bld_scene_index`/`loop_world_scene_plays`/`loop_world_scene_last`, called in `loop_world_enter_name`; `world_prompt_begin` performs the verified window-7 select/clear/frame0; prompt answer no longer full-screen clears; outer epilogue clear also clears `WorldPanel.win4` (erases scene before `4CAC(1)`). **Golden evidence:** live Spice86 4-plane EGA-index captures: Citadel entry full frame FNV `F7B1CBB7`/md5 `169a875d…`/sha `7d944e14…`; Request Katrina (menu 8 selection 0 → FB wait-key) FNV `93D5B540`/md5 `d544c566…`/sha `702c3b70…`; O17 88×88 crop FNV `AF24C68A`/sha `19574b44…`. C matches both full 320×200 frames **byte-identical 64000/64000** (0 differing pixels), including retained left panel and O17 pixels; full original prompt left panel/O17 exact (animation phase only differs on bottom-right map region). New required fixture `fixtures/runtime/citadel_scene_visual_v1.json` (manifest `citadel_scene_visual_v1`, sha `f664090f…`, 3032 B); local originals/C frames `/mnt/data/opencode/citadel-visual-verify/`. New selftest group 73 `selftest_citadel_scene` checks table/EXE bytes, O17 crop, one RNG draw, full-frame FNV pins, Request Katrina + wait-hold blocking => **73 OK data+no-data**; 72 prior groups/26 BLD pins/fresh/HUD/save/action pins unchanged. **OPEN/HARNESS:** entry clip's 50-retrace pre-delay/waits collapsed to final shown frame (pixels/RNG exact); direct `--bld` harness `loop_enter_bld_name/slot` does not invoke the world-entry scene clip; `135D:0004` endgame room graphics/0AB6/D118/3248 identities remain partial OPEN; other direct `0800:48B7(cond,action)` callsites outside startup/combat/arena/BLD-entry map remain per anm-format. Docs viewport/anm-format/memory-map/main-loop/bld-bytecode/story-system/combat-system/fixtures README/README/PLAN/AGENTS/wiki/memory synced.

**Session 2026-12-27 (fresh new-game start visual correction — 70 OK):** User reported fresh start showed a Locust (“training mission” look) instead of Jason on foot in front of the palace/city. Verified against live `viewport-live/map_plane0..3.bin` (11:55) and `map_mcp.png`: both are the **same fresh frame** after the resident `2FE8:0` palette attribute fold (planes folded → `map_mcp.png` 64000/64000; the old 6580-pixel “different instant” was palette-only). Root causes: (1) `0800:051B:068F` party layer reads `409E[i]=409A[4+i]` + `D562[i]=D55E[4+i]`; C used `409A[i]/D55E[i]` (`0+0` → descriptor 0 Locust; correct fresh `0x10+0x96=0xA6`, 8×8 on-foot). (2) legacy paint staging ran the 2DA8 ramp before `104E`, so `104E` regenerated cell 4 from B0B and wiped the ramp (green wilderness); corrected `world_stage_render_segment` to exact `4DC7` order `104E(w)→2DA8(4,1) ramp→1886→1314`, added exact `32B3/3D40` `world_refresh_block_window` (104E + static cell-table `2DA8` cells via `world_stage_mtp_cell` + 1886) for cursor block changes, mirrored 2DA8 onto the paint segment in `ov_exit`, and synced formation in `loop_world_set_cursor`. **Palette presenter fix:** SDL previously reset `plat_set_palette(NULL)` after startup and didn't install the map for `--new-game/--world`; now keeps/install the `2FE8:0` fold (1→0, 5→9, 9→1). **Live golden:** `--new-game --frames 4` raw chunky `0xFA1BAA06`/map `0x3622A872`/left `0xA50BCF3D` matches 11:55 planes 64000/64000; mapped full `0x3C775705`/map `0x20C3C435` matches `map_mcp.png` 64000/64000. New static fresh pins map-only `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B` (old fresh pins retracted); `--render-world` PPM md5 `c0067d448630bb05953802f108af1551`. **Corrected map consequences:** old straight 23L+89D Training path now blocks at prop `0x79` (tile 23,20); selftests use verified BFS route (167 steps → 0C2D/C072) + Right; M3.2a v60 fresh forced encounter keeps mask `00A40000`/91 draws/6 rejects but 28DB scan no longer engages on city map (rounds/shots 0; old 12/39 inverted-map); S62/S63 real-map battle view pin now `CC4C1847`. New group 70 `selftest_fresh_start` (70 OK data+no-data at the time; the one walk1 skip was closed 2026-12-27c): slots, 0xA6 8×8, block codes `93 94 95 9B 9C 9D A3 A4 A5`, hashes, palette fold, live 4-step golden raw+mapped. Real Xvfb/SDL: `--new-game` mapped colors on-foot in city matches map_mcp (left panel 0 diff); default INFOCOM→title→MUSIC_WAIT→prompt Enter→O15→MAP1 phase DONE 250 frames music 1/1 shows on-foot Jason in city; 5×Up Citadel prompt works. **Follow-up closures:** render-only MTP page refresh / WorldMap trigger-name tables were closed by 2026-12-27b page-transition sync; direction-label consumer closed by 2026-12-27c. **OPEN:** prompt/full-screen-clear issue fixed 2026-12-27e (window7 prompt + entry scene clip); animation phase varies by instant. Docs/README/PLAN/AGENTS/wiki/memory synced; see [`engine/viewport.md`](engine/viewport.md) Fresh-start visual correction.

**Session 2026-12-27d (emulated-original world visual parity — 72 OK):** Verified the new C output visually against the **same live emulated original** rather than manual old/new comparison. Booted Spice86 `original/exe/UNBTECH.exe` EGA adapter 3/drive 3/title Enter/first-time Enter to fresh MAP1; paused and dumped four GC[4]-selected A0000 planes -> 320x200 EGA-index frame (40 B/row MSB left, no palette fold). Captured all three `240B` animation phases for three states: **fresh** (cursor 0C45/C019, 35cr), **right** (one Right: 0C46/C019, 50cr, window4 `"East"`), **right_pgdn** (Right then PgDn diagonal: 0C47/C01A, stacked `"East"`/`"Southeast"`). C frames from `loop_new_game`/`loop_dispatch_key`/`phase_render` (credits set to same state) match every emulated phase **byte-identical 64000/64000**: fresh `FA1BAA06/A10B8F3E/628AA36B`; right `FAA3BBCB/B1849540/58D7BA32`; right_pgdn `0888B2C1/B604A143/14BDD7B0`; all 0 differing pixels, total 9/9 frames. New selftest group 72 `selftest_world_visual_parity` pins all 9 FNV hashes + cursor/window4 cursor/label states (**72 OK data+no-data**). New tracked required fixture `fixtures/runtime/world_visual_parity_v1.json` (sha `3cb37cf9…`, 5050 B; manifest id `world_visual_parity_v1`) records exact capture recipe, state, all FNV/MD5/SHA-256 hashes; local original/C frames + side-by-side PNGs in `/mnt/data/opencode/world-visual-verify/`. Gates: make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, verify_fixture OK, verify_bld_tools ALL CHECKS PASSED, diff-check clean. Docs/viewport/fixtures/README/WIP/PLAN/README/AGENTS/wiki/memory synced. Scope: current fresh world frame + Right/PgDn movement and direction labels; title/O15/prompts and deeper selectors/combat remain future capture matrix.

**Session 2026-12-27c (direction-label consumer + 8-way normalized world movement — 71 OK):** Implemented the remaining direction-label print path. `0800:00B3..00E3` consumer now prints the matched DS:0x1AA string (`"\rNorth"`..`"\rNorthwest"`) into persistent window 4 `(1,1,11x11)` at fg 0x0F via new `world_panel_print_direction` (1E56:03F5 CR/flush/07CB 8-px scroll semantics; `WorldPanel` gains `win4_cx/win4_cy` cursor, reset by `world_panel_clear_win4`/init). `world_dispatch_key` normalizes keys with canonical+0D1D and maps all eight DS:0x160 words to `(dx,dy,dir)` including PgUp/Home/End/PgDn diagonals and W/A/S/D/numpad aliases; facing keys then movement (`loop_world_repeat_key` exact / `loop_world_step` legacy); when `D55C` is clear (deep latch + trigger latch both clear; not BLD/prompt) it prints the direction label. Added `KEY_PGUP/KEY_HOME/KEY_END` (PGDN already 0xAF) and SDL PageUp/Home/End mapping. `walk1` GAME5+"South" gate now matches **AF82112F** (was only file-dependent selftest SKIP); in-code tests cover row placement/cursor advance/scroll cursor/clear/NULL guards; group 71 verifies real C4->C3 prints "West" and diagonal `KEY_PGDN` 0B7F/607F->0C00/7000 prints "Southeast" while draining MAP2->MAP3. Real Xvfb/SDL `--new-game --frames 90` + xdotool Right: panel-other 0 diff vs baseline, window4 85 white-on-black pixels around (8,16), map scrolls. **71 OK data+no-data, zero data SKIP**; gates green (make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools, diff-check). Docs/viewport/memory-map/world-map/input-navigation/WIP/README/PLAN/AGENTS/wiki/memory synced.

**Session 2026-12-27b (world page-transition runtime table refresh — 71 OK):** Implemented the fresh-start follow-up. `world_traverse_exact` now follows the exact 0800:218F order using new `map_window_scroll_step` per-axis calls: vertical scroll -> drain the 3-cell queue -> horizontal scroll -> drain again -> 1314/1DF8 (drains clear stale 00/FF slots even without a scroll; 9F3 cell index / 9F6 static-table index -> `OV_CELL_TABLE` map number -> full `bld_invoke_0800_2da8_host` MTP read/table copies/cell ramp/8 shared-RNG stock draws + `map_window_1886`, clear slot FF; temp BldLink RNG callback = global `rng_draw()`), mirrors the exact 1DE9 model page (0x272..0xAFA) after every moved step, and updates `s_world_paint_w` so paint doesn't redo full 104E. `loop_2da8_grid_ramp` now updates both exact and paint pages' raw tiles/ramp and calls new `world_map_apply_raw(&s_world_map, raw, raw_len)` (header/names/X/Y/alt/slotmap/tail8/raw+decoded tiles with tile-cap growth) matching 2DA8's single-memory-image runtime tables. `WorldMap` gains `tile_cap`; `world_map_parse` sets it; truncated apply rejected. Result: crossing C4->C3 (cursor 0400/C000 -> 037F/C000) queues static table C2 -> MAP5 cell3, updates WorldMap 32x32/1024/slot0=5/Mechit-Lube/0x022C,0xC008, BldState tables, calls=1/rng_draws=8/file=MAP5.MTP/last_map=5/last_cell=3, advances global RNG exactly 8 draws, exact codes == paint codes, paint keeps MAP5; empty CC->CD does no 2DA8/RNG and keeps MAP1; diagonal down+right 0B7F/607F -> 0C00/7000 drains vertical w=0x7B -> 0x8A MAP2 cell6 + 8 draws then horizontal w=0x7C -> 0x7D MAP3 cell5 + 8 draws (calls=2/rng_draws=16/last_map=3/last_cell=5/file=MAP3.MTP, WorldMap MAP3 32x32/0x0D36,0x7038, global RNG +16, codes sync); GAME5 `loop_world_refresh_after_load` now promotes WorldMap to MAP5 (closes GAME5 s_world_map paint MAP1 OPEN; save test assertions unchanged). New group 71 `selftest_world_page_tables` => **71 OK data+no-data**; 70 prior/26 BLD pins/fresh pins/HUD/save/action pins green. Gates green (make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools, diff-check). Remaining OPEN: direct harness paint-only cursor jumps don't update tables/RNG; full save/other-map matrix still M5.1/full-save residual; prompt window7/entry scene clip fixed 2026-12-27e; animation-phase variation remains. Docs/viewport/memory-map/WIP/README/PLAN/AGENTS/wiki/memory synced.

**Session 2026-12-17 (viewport + Westwood inner-engine uncover pass 1 — live plane proof + doc corrections):** Three audits (engine docs gap register, static viewport code map, live harness/experiment plan) plus primary live/static verification. Canonical result in [`engine/viewport.md`](engine/viewport.md) "Verified rendering model (2026-12-17)". Key verified changes: (1) **VRAM model**: physical `A0000-AFFFF` is 4 bit-planes sharing every offset (select plane via GC[4] Read Map Select); four 8KB/plane pages `A000` visible, `A400` 256×16×16 4bpp tile atlas, `A800` staged image page, `AC00` 4-plane map composition; `B800` CGA-only. Live plane-select dump + recombination matches MCP 320×200 screenshot **64000/64000** exactly; old "AC00 1-bpp plane / planes 1-3 zero at +0x2000" was an artifact of reading only the selected plane. (2) **Geometry**: 320×200, 40 B/row; map region cols 13..39 = 27 B = 216 px (`18EF DI=0x0D`; commit `06C3 → 245C(0,AC00,0,A000,0x0D,0,0x1B,200)`), left panel cols 0..12 = **104 px** (not 80; `0x50` is only the CGA `0163` decode width). (3) **Runtime segments/pointers**: UI/viewport `0x3858` (`w4FBA` at `0x4FBA`), render/config `0x1DE9` (Reko `246C`; font `A661`, staging `244B`, `tB764`, blitter ctx `B78A..B79C`), game state `0x2A0F`; selector table `DS:0x53A0` holds current segments (`53A0=3858, 53A2=1DE9, 53A4/53A6=2A0F, 53A8=3858`; boot `5408=3858`, `540A/540C=2A0F`, `53E8=3858`). `w4FBA` is **not** `0x569E:0x00FD` (live 0x569E:0x00FD=0; `[0x569E]`=0x2A0F). (4) **No canonical viewport struct / set-clip / push-pop**: `246C` is scattered renderer globals; only per-call blitter rect `B78A..B79C`. `fn207F_1B80` does not exist. `w4FBC` is **read only** in `1F3D:049D` (`w4FBA==0` CGA `0163` width 0x50 vs 0x04, optional `01D7`); live EGA `w4FBC=1` still has 104-px panel. (5) **Render modes**: `tB764` set only by `2CE1` (`0DAB:0C8F` copies `w4FBA`; live EGA `tB764=2`): `0`=CGA 2bpp B800; `1`=Tandy/4-plane; `2`=EGA/VGA 320×200 4-plane (`0x28×0xC8` clamp, GC `0x0105` = **write mode 1** 4-plane latch copy — old "write mode 2" label wrong); `3`=320-byte linear copy (not proven mode X). `18EF` composition sets GC `0x0205` write mode 2 + bit mask 0 (`GC[8]=0`), painters `1B71/1BDF/1C83` read atlas `A400` and copy latches into `AC00`; `0260` expands nibble staging `244B` → `A800`; `0086` blits `A800→A000`; text `1E56:03F5→1F3D:00D5→2251` writes direct to `A000`. (6) **Fingerprint**: FASA is only a trademark string; shared Westwood core = planar graphics/text primitives (not mode-13h-only); runtime mapping `runtime_phys = file - 0x1C30`. **a4FD4** shift table corrected to `[2,1,3]` (3 words; mode 3 skips); `a4FC4` is X alignment mask (`test x,...`), `a4FCC` end-X mask. Docs corrected across viewport/memory-map/main-loop/story/combat/bld/fingerprint/README/AGENTS/UNVERIFIED; wiki + megamemory synced. Live follow-up on the world-map screen: closed the menu, verified `w014A=1`, and all 4 planes × 200 rows × 27 bytes of `AC00` cols 13..39 == `A000` cols 13..39 (**21600/21600 byte-identical**; screenshot 64000/64000). **`w014A` semantics corrected:** in `0800` main loop Phase 5 world render runs when `w014A != 0`, Phase 6 BLD/text when `w014A == 0 || w01A8 != 0`; all `0800` tests are zero/nonzero (no value-2 branch); new-game init sets 1 (`0800:5094`), interior/removal paths clear 0 (`1CD3:139A`, `1AE8:1BD7`, `1631:1A9F`). Old "`w014A=1` suspends refresh / `w014A=2` suspends all" is contradicted live + statically. Live adapter matrix run (fresh Spice86 boots): key 1 → `w4FBA=tB764=0` + BIOS mode 0x04 (CGA 320×200×4); key 3 → `2/2` + mode 0x0D (EGA 320×200×16, title captured); key 4 → `3/3` + mode 0x13 (VGA 320×200×256); key 2 (Tandy) requests BIOS video mode 0x09; Spice86 aborts with `Unknown mode (modeId 9)` so Tandy cannot be run in this emulator (path confirmed, no capture). Artifacts `/mnt/data/opencode/viewport-live/adapter_matrix.{py,json}`, `adapter_*_space3.png`. **MCGA/mode-13h path verified live on world map:** `18EF` non-VGA branch composes 4-bpp nibble staging into render-seg `1DE9:244B` (`ES=DS`, `DI=247F`, A452=8/A454=994/A456=494; source [0270]); `06C3` adapter3 → `207F:1D3A` expands 108 B/row starting `244B+0x34` into A000 mode-13h at x=104 (216 px, `and ax,0x0FF0` bytes [L&F0,L&0F,...], row stride 160 source), left 104 px untouched; DAC 0x20..0xF0 duplicate 0x02..0x0F (0x10 black) and `round(v*255/63)` matches MCP screenshot **64000/64000** (artifacts `mode13_{fb,staging}.bin`, `mode13_palette.json`, `mode13_shot2.png`).

**Pass 2 (static + live):** `w37FE` resolved as primary text colour word (game state `0x2A0F:37FE` live 0x0F; companion `0x377E`; passed to `00D5`→`2127`; old "text mode flag/encounter count" wrong). `w3988` resolved as tile/location graphics load state (`0x2A0F:3988` live 0; nonzero skips `0800:240B` animation swap; writes 1 map setup, 2/3 location/room loads, 0/FFFF clears). A400 filled by `0260` from decoded `3092:4614` (`0800:2E89`, `135D:0129/06A6`) + animated tiles via `0800:240B`→`0A9F` (`3092:D582+(w5800<<7)`); A800 filled by `0260` in title/stats/rooms. 64-entry object layer mapped: `0x2A0F` arrays `D457` tile id, `D497` flags, `D4D7`/`D517` coords, counter `D557`; appended by `183B:27C9(tile,wordA,wordB)` (combat uses 0x7E; story/1631 too), cleared at new-game `0800:4F8F` and room transitions `1CD3:01FC/10EF`; `2A93` drains via table `[539E]+39FA`, anim toggle 0x7C–0x7F, paints `0377`→AC00 (adapter2) or `28EB`→staging; live map table all zero.

 **Pass 3:** `275C` fully decoded as 8×8 cell/pattern stamper `(srcOff,srcSeg,cellX,cellY)`: mode0 B800 2bpp banked, mode2 A000 4-plane (GC5=0/GC8=FF, sequencer map mask 1/2/4/8, 40B row), mode3 A000 mode13h nibble expand (`di=cellY*0xA00+cellX*8`, 0x0FF0 bytes), default Tandy B800; used by `1E56:0004` window-frame cells and `0800:4334` stats.

 **Pass 3b:** second `0163` caller resolved statically: `0800:1B3D` in `fn0800_1AFD` (called 0800:48B7 / 11B8:16B2), CGA branch after `23EC` ANM decode; args decoded frame -> `246C:336B`, DL=0x16, CX=0x790 (not map-entry border assembly).

Open next: `1C83` count resolved static (13 side calls/18EF; 182 total tile calls: 156 1AF4 + 12 side + 13 partial +1 partial side; 216x200 = 8+13x16 by 8+12x16; cursor parity picks side/top-bottom half row), `0377/28EB/2A93` object painter semantics and table population, `275C` full sub-modes, `w4FBC` gameplay meaning, `w3988`/`w37FE`, exact stats/combat layouts, full shared-function/engine spec (subsystems A–H).

**Session 2026-12-17 (Ring 5c per-round 12-pass sequencing engine ported):** `battle_run_round_staged` now implements `1465:000C` outer 12 passes × 24 units × stage scan 0..0xB over `BattleState.target_table[24][12]` (`0x3800`): plan filled at call start, cells consume with bit `0x80`, dead/invalid target cell set `0xFF` and scan continues same pass, one action per unit/pass, stage 0xB mech kick/skip (actuators +0x24/+0x25 bit3 both -> weapon 0x20 else cell 0xFF), guard `combat_active` (`0x14A`) checks per pass and skips heat epilogue when 0, heat dissipation once after all 12 passes; legacy `battle_run_round` builds a stage-0-only plan (preserves all existing single-shot/move vectors); `v15_sequence` tests 2-stage cross-pass firing, dead-target continuation, stage-11 kick/skip, guard, and all-12-stage consumption. Also `0FAE:0C63` part 1 target-table cleanup implemented in `battle_dissipate_heat` (`cell&=0x7F`; dead target->0xFF). Subagent audit resolved `BP-120`/`round_count` = per-slot accepted non-zero movement count (0..12; incremented at 113F; `[slot+0x78]` movement-table index), not outer pass index. Open: `0x3800` producer/AI C2, first movement/fog unit loop (100E-11D3), tile-update loop (0F03-0FF3 order rows 0x32C6), `17BB` epilogue, 10A2 weapon picker full semantics. Gates: build clean, selftest 10 OK, combat_diff 209/209.

**Session 2026-12-17 (Ring 5c A6 kill cleanup ported):** `battle_kill_cleanup` implements `0EC0:0A35` (full listing 0EC0:0A35-0C71; docs §7.14.6): status `alive=0`, marker `393C=1`, `0x3800` target table 24×12 scan (cells == slot -> 0xFF), `idx=slot` (or slot-8 if >=12) -> save `story_byte0` to `wreck_type[16]` (0x323E), story byte0/occupied=0xFF, flags 4586/3986=0; party idx<4 primary/secondary story+0x79/+0x7A unit slots -> aC614[unit][0x0C]=8, owned_status[8]=1, owned_x/y copies (secondary x+1, low-byte bit7 -> +0x80); death_anim_type (0x37FE)=0x0F; then text (omitted); `battle_mark_kill_if_stripped` now routes through it; adds `target_table[24][12]`, `wreck_type[16]`, `owned_status/x/y[8]`, flags to BattleState, story_byte0/79/7A to BattleUnit; selftest `v14_kill_cleanup`. Note: old 'fog→0' attribution was wrong — fog clear is separate `0000:EAEE`/`0DE4:0D7E` path; room/dummy E48E branches + `0EC0:0C72` body remain open. Gates: build clean, selftest 10 OK, combat_diff 209/209.

**Session 2026-12-17 (Ring 5c A7 wrap-up ported):** `battle_wrap_up` now implements `0728:0002`/`0DAB:0002` (full body in `reko/segments/UNBTECH_0DAB.asm`; 6-section doc §25.6.13): C614 records 0–7 max-Tech scan (signed `+0x09`), armor pool from enemy slots 12–15 marked `[0x393C]`, descending loc `0x1B..0x11` min-need repair, structure pool/repair only if max Tech >=4 (`0x23..0x1C`), Tech>=2 party `0xA2→0x22` via `183B:273D` probe (story+0x7B==0xC8 or structure nonzero), Tech>=3 high-bit clear bounded by enemy crit-item counts `0x10..0x20`, scrap `(holder * Σ((RNG&0x7F)+90))` added to credits `D370:D372` (holder index 0 skips; count not a Tech2 gate). C: `BattleUnit.occupied/marker_393c/story_7b`, `BattleState.credits`, kill marker subset in `battle_mark_kill_if_stripped`, `battle_wrap_up(...,rng)`, selftest `v13_wrap_up`; loop v6 test updated (no-wreck battle keeps damage). Gates: build clean, selftest 10 OK, combat_diff 209/209. A6 full kill cleanup remains open.

**Session 2026-12-17 (heat wLoc06 formula + TN/tail scratch resolved; audits for A7/round sequencing):** (a) **wLoc06** decoded (`0FAE:0D01-0D88`): `w = (s8)terrain+1` (raw byte, 0x32C6/0x3506 stride 0x30; **corrected pass 11: this is the order-queue byte0 movement mode — stationary FF/Walk0/Run1/Jump2 — not terrain**); if `w==3 && round_count>3` replace by `(s8)round_count` (ptrArg04 per-slot pass counter 0..12); `+5*crit_aux[0]` (+0x75) `− actuators[2]` (+0x26) `− count(crit_slots==0x22 raw, +0x33..+0x55)`; `+ (s16)(s8)heat_pool`; low byte added to penalty (`heat`). `battle_dissipate_heat` now computes this formula directly; removed `heat_extra`; added `BattleUnit.round_count` (staged; semantics open) + tests in `v12_heat` (order-mode/round_count replacement, 0x22 vs 0xA2, signed pool, relief/clamp/quirk). (b) **TN/tail scratch resolved**: TN target term = `(s8)target heat_vis >>3` for mech targets 0-3/12-15, `>>1` for non-mech slots (1465:091D/0771; replaces `tn_scratch`); tail gate = target `heat_vis !=0` && weapon `{0x0B,0x10,0x11,0x12}` && target `heat_range` in `0x10..0x3F` (1465:0A64/0839), consumes one 2D6 (roll 5..9 no-op); removed `BattleTailGate`/`tn_scratch` from `battle_fire_shot`; tests updated (`v4` target fields + range bounds, `v5` miss twin target infantry `heat_vis=20` → TN 18). (c) Bulk-evidence audits recorded: **A7 wrap-up** (`0728:0002`, pool repair with Tech gates / `0x393C`/`0x3954`; current C scaffold diverges), **per-round sequencing** (outer 12 passes × per-unit 12 stages, `[0x14A]` guard, heat once after passes; C model is per-round single sweep), **A4 halve** scratch-only. Gates: build clean, selftest 10 OK, `combat_diff` 209/209.

**Session 2026-12-17 (Ring 5c: heat dissipation + A4 halve audit):** (a) **Heat ported** from `fn1631_0C63`/`0FAE:0C63` (subagent decode + listing/pseudocode verification): weapon heat `+0x0D & 0x0F` is added to pools for mech slots 0-3/12-15 only (every shot, before hitloc/cluster/to-hit); end-of-round dissipation loops story slots 0-3/4-7: `penalty += pool + (u8)wLoc06`, pool cleared, `0xD576` surge `+6` + decrement, `-4` if `heat_vis != 0 && heat_range < 0x10`, lower clamp 0, upper clamp `0x1E` (original quirk: upper clamp indexes outer party slot g only, not second-group enemy unit); `wLoc06` itself (order-mode byte + stack `ptrArg04` (corrected pass 11: not terrain) + `5*record[+0x75] - record[+0x26] - count(0x22 crit bytes)`) remains unmodeled in `heat_extra` staged input; `heat_vis`/`heat_range` staged. `BattleUnit`: `heat` = penalty byte, new `heat_pool/heat_surge/heat_extra/heat_vis/heat_range`; selftest `v12_heat`. Gates: build clean, selftest 10 OK, `combat_diff` 209/209. (b) **A4 halve audit (static, subagent)**: `1465:085B-08FE`/`08xx` halve/absorb fork mutates only the 16×0x11 pilot/infantry records at `0xC614+0x11*idx+0x0E/+0x0F` (highest byte `0xC723 < 0xC724`) and exits to `0CD3`; it never reaches the story writes `1465:0BC2`/`0C59`, which always use the full `[BP-124]` pool. Conclusion: **scratch-only, no reachable halved story write** (high confidence); listing gap `07EB-084A` and optional live watchpoint sweep remain unprobed.

**Session 2026-12-17 (Ring 5c: MaxStructure + crit/structure handler 0FAE:11AB; docs offsets):** bulk-evidence audits (4 subagents) + live/static verification. (1) **MaxStructure loaded**: live GAME5 slots and wrap-up `0728:013E`/`020A` read max at record `0x45+loc` → `MaxArmour +0x56..+0x60`, `MaxStructure +0x61..+0x68` (slots confirmed: COMMANDO current struct `04 03 03 03 08 04 06 06` vs max `04 06 06 03 08 04 06 06`). `battle_setup_story` loads `max_structure` from `+0x61`; victory wrap-up restores structure from it (scaffold; original 0728 pool distribution A7 still open). Corrected stale `+0x58/+0x63` and §11 `+0x0F/+0x10/+0x1B/+0x63/+0x6E` tables in memory-map/file-formats; ammo/heat/walk offsets remain marked unverified (audit found code uses ammo `+0x27/+0x6B` vs docs `+0x29/+0x6F` or `+0x28/+0x7A`). (2) **Crit handler 0FAE:11AB** (file `0x128BB`) fully decoded (gencode listing + EXE tables): entry (unit,loc) on structure band after damage; overkill if record[loc]==0; 2D6 → budget 1 (roll>=8: `((roll-8)>>1)+1`); `DS:2E38` path prints `"\rCritical!"` (DS:0x315E, not ammo explosion) via font4 and sets `0x4586=1`; overkill sets budget 0, marks every nonzero byte of the location crit band (start/len tables DS:0x318A/0x3192 = `0x33/0x3A/0x4F/0x55/0x53/0x41/0x48/0x51` × `7/7/2/1/2/7/7/2`) with `|0x80`, and clears actuator nibbles (+0x24 high/low for loc 1C/1E; +0x25 for 21/23); non-overkill jump table CS:0x15E2 runs equipment-mark/action effects (163E marks one unprotected band byte with one raw RNG&3 draw; 15FA counts unprotected; tables 0x316A/3172/317A/3182; loc 1F/20 counters/aux +0x75..78 and destruction flag E484). Ported into `battle.c` (`battle_crit_handler`, crit_slots/actuators/crit_aux loaded from story +0x33/+0x24/+0x75) with selftest `v11_crit`; presentation text/flag side effects omitted at the time (flag set closed 2026-12-28a). Gates: build clean, selftest 10 OK, combat_diff 209/209. (3) Open after this slice: halve A4 (needs decisive sweep; all live story writes full), AI C2 (static spec in docs §3/§3.1), per-round sequencing (outer 0xB/subphase 0xB docs §25; guard/outer meaning open), wrap-up A7 pool/min-need distribution, tail scratch/`tn_scratch` sources, heat dissipation model (docs §24; `battle_dissipate_heat` no-op).

**Session 2026-12-17 (deep-water trigger VERIFIED live — corrects earlier entry):** user recalled "you cannot go deep in water". The EXE-only string `The water is too deep that way.` (file `0x3a5c0`, DS:0x410) is printed by the world-map arrow-key handler routine static `0x1C12` (file `0x5012`; live runtime `0x0824:0x1C12`, linear `0x9E52`). **Mechanism (live breakpoint `0x0824:0x1C99`, verified):** on a move it builds a direction mask only when the cursor's raw low nibble is on an 8-tile block edge (`dx>0 && X&0xF==0xF`, `dx<0 && X&0xF==0`, `dy>0 && Y&0xF==0xF`, `dy<0 && Y&0xF==0`), maps the mask through `DS:0x4A0` (`00 05 03 00 07 08 06 00 01 02…` → slot 1..8), and checks `ES:[0x7A4+slot] == 0x0F` (`ES=word[DS:0x53C8]=0x2490`). The 9-byte table `ES:0x7A4..0x7AC` is the 3×3 neighbourhood (NW,N,NE / W,C,E / SW,S,SE) of **8×8-tile block codes**, filled after each move by `lcall 0x187F:0x1314` (static `0x19B04`, file `0x1CF04`; live `0x20A3:0x1314`, linear `0x21D44`), which calls `0x19BC9` for each `raw>>4` block and returns `grid1[by*8+bx] | grid2[by*8+bx]` from the two 64-byte 8×8 block grids at `ES:0x424` and `ES:0x664`. If the selected neighbour byte is `0x0F`: sets `bD55C=1` (ES=`0x30B6`), prints `0x410` via `0x14D3:0x17EA`, returns non-zero so the handler skips the cursor-move call. **Live:** at cursor words `0x034F` / `0xC044` (tile `(39,34)`, block `(4,4)`) pressing Right hit `0x0824:0x1C99` with `BX=5` (E), `ES:[0x7A9]=0x0F` (table `1f 19 07 19 06 0f 06 0f 0f` = grid OR rows 3–5 × cols 3–5), took `0x0824:0x1CA1`, displayed the dialog **"The water is too deep that way."**, and the cursor did not move. Manual patch of `[0x7A9]=0x0F` reproduced `bD55C=1` + dialog. **Correction to the earlier 2026-12-17 entry above this session:** the per-tile property table (`0x2B13:0x7AD`) and the `0x0F/0x48/0xA2` tile IDs are NOT the deep-water trigger; the check is at 8×8-block granularity against the OR of the block grids (`0x424`/`0x664`). The starting area's block grids contain no `0x0F` block (values `0x90–0x9f`/`0x3e`/`0x3c`/`0x3f`), which is why stepping on tile `(12,34)` did not trigger; the coastal/sea grids (reloaded per map page/scroll fields) do contain a run of `0x0F` blocks (e.g. block `(5,4)` east of `(4,4)`). Ordinary water tile `0x00` remains passable/slow (training text line 73); south-edge wrap as observed. State restored: `bD310=1`, breakpoints cleared; GAME5 on the coast near tile `(39,34)` (cursor words `0x034F`/`0xC044`).

---

**Session 2026-12-17 pass 4 (engine-map audit + verification):** Verified the non-game engine map across all Reko segments. **MS C runtime corrections:** `207F:2FDC` = alloca/`__chkstk` stack probe (not segment save); `33D0` = stdio file open (INT21 3D) + `3580` fread (3F/^Z) + `366A` fgets-like + heap `38FD/3874/38E2/3A5E/3ACC`; `3EC4` = 32-bit right shift DX:AX>>CL; `3BDC` = kbhit (INT21 AH=0Bh); startup `207F:2D82–2E3B`, argv parser `207F:3000` (not text tokenizer). **Input:** `207F:0B8A` INT16 read negates extended keys; `1F3D:0259` buffers at `[56F4]:39F8`, remaps 0x68→0x48, waits ticks via `1F3D:0006` (0x1E after 0x48 else 1), calls `3BDC`; does not dispatch movement handlers (that is `0800:218F`). **Sound:** sequencer `1FC5:0002` reads DS:0x5008 bound by DS:0x5006; speaker helpers `207F:001C…00A9`; IRQ0/INT8 PWM player `204B`; wrapper `0800:19BF` gated `[015C]`. **Timing/palette:** `1F3D:0006`→`207F:0B40` retrace wait (3DA bit3); `1F3D:0525` is per-adapter 16-colour palette loader (Tandy `2B45` / EGA 16× `022A` / MCGA `207F:0FEE` INT10 AX=1010h), not an animation tick; stats-section palette calls at `0DAB:2297/2306` pass `DS:0x1348`/`0x1358` tables. **Corrections:** `1F3D:0FEE` does not exist (it is `207F:0FEE`; `19EF:0FEE` is a gencode alias); `135D` has 13 ordinary functions and **no** DISP/LOAD/INIT/CLEAR `+0x10/+0x20/+0x30` dispatch; `fn1F6F`/segment 1F6F has no code in Reko (coordinate primitives = `207F:0971` direction, `1314/1DF8` cursor↔tile); no EMS/XMS/INT33 code exists (A400 is not EMS). Shared-function map: the 25 TITAN-shared functions mix MS C runtime (alloca/stdio/heap/32-bit shift/kbhit/retrace) and Westwood planar/text code (`0313`, format-02 RLE `2368`, `1E56` window/text); full loader/input not shared. Docs synced: main-loop, segments-19ef-1000, memory-map, viewport, fingerprint, input-navigation, combat-system, engine README; wiki + megamemory updated.

**Session 2026-12-17 pass 5 (object-layer audit + verification):** Verified `183B:27C9(id,wordA,wordB)`: writes D457=id, D4D7=wordA&0x7F (X low7), D517=wordB&0x7F (Y low7), D497=high byte of (wordA|wordB) (2A93: low nibble=X bits8–11, high nibble=Y bits12–15), at D557 word index; D557 low byte wraps 0x40→0 (AH=0); D517 written at old index. All 9 call sites: 183B:0989/0BCA/0C01=0x7E, 183B:0B11=0x80/0x81 (D55E<1), 1631:1A50=0x7E, 1AE8:0B18=0x7F, 1AE8:1B7F=0x7E, 1AE8:1C6E=0x80/0x81 dynamic (NOT 1AE8:3268), 1AE8:1EA7=0x7C; contexts = removal/death/hit markers; 0x7C↔7D animation pair (M3.3b correction: 2A93's `(id&0x7E)==0x7C` mask matches only 0x7C/0x7D; old 0x7E↔0x7F pair claim wrong; doc Fire/Impact/Wreck names inferred). `2A93` culling math exact (`relX=X-A44B+0x1A`, `relY=Y-A44D+0x0C`, windows relX -0x73..+0xA7 (sign-extended imm8 8Dh; corrected 2026-12-27i from old +0x8D listing)/0xF080–0x0F98 + high-nibble tests), paints via descriptor table `[539E]+39FA + id*4` (far pointer; reader live 0x539E=0x2A0F; writer 1F3D:070A stores [56FC]+39FA, allocates via 05BC→heap INT21 48h; not asset segment). 0377 header: skip byte0, word1 low+1 rows, high columns; 7C/7D header 00 0D 02 00=14×2 cols (16px), 7E/7F 00 07 01 00=8×1 col (8px). Clears: 1CD3 case0x03 `(D457&0x7E)==0x7C`, case0x23 +D497==0x8A; new-game 0800:4F8F clears D497/D4D7/D517 + D557=0 but NOT D457. 051B clears 406A[0..B], paints 8+8+4 unit descriptors, repositions 8 units/4 mechs from D724, optional 4 fade entries [398E]≠0. Docs world-map/combat/memory-map/viewport fixed (D4D7=X, D517=Y, D497 packed high bits; 2A93 is marker overlay not base map).

**Session 2026-12-17 pass 6 (stats/status screen layout audit + verification):** U1 stats layout closed. **View A `0800:3D40`→`3FAE`:** sets `[014C]=1`, saves cursor, loops 3FAE→`1E56:0D1D`→key (SPACE exits); exit 3×3 unit-cell refresh via `2DA8`, clears 3 slots, `1DA8`, `1314/18EF/051B/06C3/4CAC/0388`, `[014C]=0`; input deltas B8/B7/B9 Y−0x2000, B0/AF/B1 Y+0x2000, B5/B9/B1 X−0x200, B3/B7/AF X+0x200. `3FAE`: `1FBE` clear; colBase clamp ((A44B>>8&0xF)−2,0,0xB), rowBase clamp ((A44D>>12&0xF)−0x10,0,0xD0); D346 branch copies `53FA:101D`→`53C6:644B` 0x1080 + fill 0x3C0 + 1F04(0x150); 3 bands (0,0x10,0x20)×5 strips via 104E/1F04(0x14*band+8*strip)/17C5; 3×3 map-cell block descriptors DS:0x170 + 0A38/0A46/0A54/0A62 offsets; 24×40 8×8 fog-gated pass via 275C (tile `<0x90`→TINYLAND 53FC:4588/458A+tile*0x20, `≥0x90`→45C2/1F51→642B — M5.3d correction, old order reversed; fog mask 0x80 sar, +0x0B row); black 01FB(0,0xC0,0x13F,0xC7,0); hint 00D5(0,0x18,0F,0) string 09F7 if D346==0&&D310!=0 else 0A16; blink 2×2 cursor with RNG&0F. **No BTSTATS.CMP load** in 3D40/3FAE. **View B `0DAB:1467`→`1AFE`:** load-once [5454:4594], 063B ds:1272→3092:A0, `[5456:4FBC]=0`, 00D1(0,3056), 049D→246C:244B, adapter2 0260→A800 + 245C full-screen else 0086; `1E56:0281(4)`/`0388`; header template ds:127E at (0,0) fg0F; fields: name (6,0) fg0E, tons (6,1) fg0E C734, pilot (6,2) fg2, rider (6,3) fg3/Unknown at (6,2) fg2 for slot≥4; skill bars 1858 at (0x25,0/1/2) counts 3/2/2 fill from C799/C79A/C79B; armament bar 1858(0x22,6,0x0A, fill=C74A+count prop22), rows at x0/x0B y6+, weapon name 3EDB:2EC7+val*0x11; actuators header (0,0x13), labels (0,0x14), conditions x0x0A y0x14..17; `1858` lights from fill onward 3×3-px cells 5/row; `174C(x,y,armor,aux)` draws bottom rect height aux colour4 iff aux≠0 then upper rect height armor colour2 iff armor≠0 (heights exact; old `vb−1`/order wrong); 11 bars at 131C/1332, armor +0x11..1B, aux +0x1C..23 via 1306; heat bar 174C(0x100,0xB7,0x1E−heat,heat) from [5458:slot+0x6E] clamp 0..0x1E; every 16 passes palette table 1348/1358 via 1F3D:0525 (not anim) and updates 134C/1360 from 1378/137C; waits any key 1F3D:0259. Docs viewport/memory-map fixed; wiki/memory synced.

**Session 2026-12-17 pass 7 (w4FBC + descriptor table closure):** Exhaustive grep confirms `4FBCh` has only two reads (both `1F3D:049D` inside the `w4FBA==0` CGA tail: `0163` width `0x04` vs `0x50`, optional `01D7`); all other references are writes. Therefore `w4FBC`'s only gameplay effect is CGA-only decode width (inert on adapters 1/2/3; live EGA `w4FBC=1` still 104-px panel). Descriptor table closure: `1F3D:070A` is sole writer (`39FA/39FC`: writer only `1F3D:070A`; readers `0800:051B`, `0800:0E4B`, `0800:2A93`, `1631:1F73`). Boot `0D27` loads `BTBORDER.CMP` (DS:0CAE), `TINYLAND.CMP` (DS:0CBB), `MECHSHAP.CMP` (DS:0CC8; file offsets base 0x3A1B0), then 27 `070A` loops extract IDs `0x00–0x177` (376 sprites) from decoded MECHSHAP staging `246C:244B` into heap descriptors: ranges 0x00–0x0B 24×3, 0x0C–0x0F 24×3, 0x10–0x23 8×1, 0x24–0x77 8×1, 0x78–0x7B 24×3, 0x7C–0x7D 14×2, 0x7E–0x7F 8×1, 0x80–0x81 16×2, 0x82–0x91 8×1, 0x92–0x9D 24×3, 0x9E–0xA1 24×3, 0xA2–0xA5 24×3, 0xA6–0xB9 8×1, 0xBA–0x10D 8×1, 0x10E–0x121 8×1, 0x122–0x175 8×1, 0x176–0x177 11×2; no per-scene repopulation.

**Session 2026-12-17 pass 8 (window/menu UI engine audit + live verification):** Full 1E56 text-window engine verified. Descriptor table selector `[56DE]=[53E4]=[53E6]=0x29D8` live; 16-byte records at id*16: +0 X, +2 Y, +4 width, +6 height, +8 fg, +A bg, +C cursorX, +E cursorY; live table ids 0–8 captured (`live_descriptors.bin`). Functions: `0281` load descriptor saving live state if [4FA2]≠0; `0388` bg clear via 01FB + cursor reset; `0004` 9-patch frame (far table [4FA4], shapes*32 bytes, corners 275C, edges 01E7); `01E7` shape-run stamper (not list renderer); `03F5` control text (0D newline, 02 flush+next bg, 06 flush+next fg, 09 flush+next cursorX, 13 pad-to-column, 20 wrap, bit7 mask+stop, not inversion); `07CB` flush/pad/scroll via 245C; `0A3B` 8×8 cell copy (adapter2 0313 planar; others stride 0x28/0x50); `0AE5` heap cells via 05BC return DX:AX; `0B5E` highlight menu record at `[56DE]:0x90+id*16` (+2 yoff,+4 width,+6 rows,+8 selection,+C colour; Up B8/Down B0 wrap; Enter/Space confirm; ESC ignored/unreachable restore); `0D1D` normalizer (W/w/8 Up, X/x/2/` Down, A/a/4 Left, D/d/6/0C Right, Q/q/7/\ Home, Z/z/1 End, E/e/9 PgUp, C/c/3 PgDn; arrows pass); 1543:0CDE numeric editor (7 digits, ESC resets, backspace, Enter returns DX:AX via 3E2E). **SPACE menu ROW RESOLUTION (static + live): party gate INSERTS Allocate (7→8 rows); Load ALWAYS present.** `2C50` initial `[53E4]:12=0D,:16=7`, `[53E6]:A6=7`; if story slot 0–3 byte at 0xC724+i*0x7D != FF: row count→8, top→0C, height→8, print Allocate chunk 0x543. `0x51F` = 4 chunks: 0x51F (2 rows), 0x543 Allocate, 0x55B (4 rows Inspect/Heal/Load/Save), 0x592 Show. Live: fresh 7 rows (Load index 4), descriptors 0D/07/07; after writing `0x2A0F:0xC724=0x00` live menu showed **8 rows** Return/Change/Allocate/Inspect/Heal/Load/Save/Show, descriptors 0C/08/08 (live_party_menu.png vs live_s2.png); byte restored. Old 2026-12-14 '7 rows both / swaps Allocate↔Load' was wrong. `1E56:021D` does not exist; cursor reset is 0388; `0x1DE9:A44B/A44D` is cursor (not 0x569E:+0x131). Docs input-navigation/viewport/memory-map/bld-bytecode/story-system/fingerprint updated; wiki/memory synced.

**Session 2026-12-17 pass 9 (combat UI audit + fog correction):** Verified combat UI/message pipeline from `183B`/`0FAE`/`1543`/`207F`. (1) **`40B4` is NOT fog**: `[55D8]:0x40B4..0x42F3` is one 24-slot ×24-byte per-unit **path-step array** (row stride 0x18 = twelve signed dx,dy pairs; `0x02` empty sentinel; `0x41D4` simply slots 12–23). `183B:000A` inits all 576 bytes to 2; `183B:193B(slot)` clears the row, walks the 0x30-byte order record at `55DC:32C6` (4-byte cells `{mode, packed x/y}`, `0xFF` skip), calls `0971` LoS + `1631:0006` steps and stores advances `458E/4590` into the row while decrementing `[3770]`; `183B:1774` replays pairs from (26,12) drawing glyphs `3B06[(dy+1)*4+(dx+1)]` via `00D5`; `1AE8:1037` consumes pair indexed by `[562E]:slot+0x78` for movement animation; `1467:0D7E` zeroes all 576 (called from `1AE8:0C3C`; old `0EAEE` "fog clear" claim retired). No combat fog-of-war grid exists. (2) **`183B:1774`**: width 3 for slots 0–3 and 12–15, width 1 for 4–11/16–23; calls `207F:2B87(x,y,width,0x0F)` (cell-coordinate block-fill/invert: EGA GC5=2/GC8=FF/GC3=18, width bytes ×8 scanlines, y*0x140+x; mode3 duplicates nibble iff `B782`); `B782` set to 1 here (read only in 2B87 mode3 path; no-op EGA); slots ≥0x0C return early; slots <0x0C call `22BC(slot, terrainByte)`/`2474(slot)` then `193B`; path text loop stores final x/y at `[5610]:3778/[5612]:377A`. (3) **`183B:28DB`** is setup scan/path trace (uses slot 4 or C620 slot coords, centers via `17BB`/`1314`/`1DF8`, scans slots 12–23, 30-step `1631:0006` trace, restores cursor via `2AA3`, returns nonzero iff active extended unit); not encounter placement. `183B:000A` sequence corrected (path array init, direct `03F5` strings 3402/3414/341B/3421/3428, no BLD 0x33FC, no w4FBC write, no `0525` palette call). (4) **Menus/UI**: `14C3` window 4 portrait + window 3 command menu; `24F0` messages→`[55F4]:2E38`, `2556` graphics→`[55F6]:2E3A`; `2E38` gates `0FAE:1DAB` message output; `2591` scan path calls `0DAB:1467(slot, sel*0x0C, flag)`; `0FAE:03AB` order/target builder, `0BB5` octile distance, `0F24` range band 0-3 (corrected 2026-12-18; not threat classes), `1057`/`1FDF` message gates, `1EA2/1F09/1F73` facing/camera/blit; `1AE8:12C7/1E46` post-fire presentation; `1543:0004/07CB` item picker. `32C6` was still provisionally called dual-use in this pass; **closed in pass 11** as the per-slot order/action queue (movement-mode byte0), not terrain. (5) **Doc contradictions fixed**: `w4FBC` narrow-panel claims removed; `1F3D:049D` 0x50/0x04 is CGA `0163` decode width not panel; 275C full decode no longer open; stats/combat "open" lists pruned. Docs viewport/combat-system/memory-map/input-navigation/engine README/WIP/UNVERIFIED updated; wiki + megamemory synced. **btech-c follow-up (done):** `BattleState.fog[2][...]` replaced by `path_steps[24][24]` (`BATTLE_PATH_ROW=24`, 0x02 sentinel init per 183B:000A) in battle.h/.c; comments/loop updated; `make` clean, selftest 10 OK, combat_diff 209/209.

**Session 2026-12-17 pass 10 (data tables closed):** Extracted remaining static data tables from `UNBTECH.exe` DS file base `0x3A1B0` (= runtime `0x3858`) and verified live: View A `A38/A46` 14×zero, `A54/A62` `[8,8,4,4,4,4,4,4,4,4,8,1,1,0]`, `A70` 13 words `[1000,1000,400×8,1000,200,200]`, label coords `A8A`/`A92`; descriptor table `DS:170` = nine far pointers offset `564,5A4,5E4,624,664,6A4,6E4,724,764` segment 1C6C (runtime 1DE9; 64-byte blocks runtime-filled by 104E); `1DE9:424/664` are runtime 8×8 mask/cell scratch (static zeros), not main DS; View B `1306`/`131C`/`1332` exact words, `1348` 16-byte palette, `1358` 32-byte packed MCGA DAC table, `1378`/`137C` animation values; path glyph table `3B06` and parity masks `3B12` `[9,3,12,6]`; `7AD` tile property byte + masks gives path cost 1/2/3 (not fog/visibility). Remaining open: `32C6` dual-use, live-only message placements, exact `2B87` colour-combine semantics.

**Session 2026-12-17 pass 11 (`32C6`/`2D1A` resolved: combat movement modifiers, not terrain):** Enumerated every `32C6`/`3506`/`32C7..C9` and `2D1A` reference across Reko segments. **`0x2A0F:32C6` is a 24-slot × 48-byte order/action queue** (row stride 0x30; 12 entries ×4 bytes `{mode, packed target coords}`, init FF in `183B:000A`; `3506` = `32C6+12*0x30` = enemy-mech rows 12–15; `32DE`/`351E` = byte +0x18 of those rows). Entry0 byte0 is the **movement mode**: `0xFF` = no move/stationary, `0x00` = Walk, `0x01` = Run, `0x02` = Jump. Player menu selection 0/1/2 is written by `183B:1C1F(slot, sel)` via the 4-byte entry `{sel, packed x/y}`; AI `1631:03AB` writes 1 (Run) when a mech's heat byte is 0 else 0 (Walk) and fills the `0x3800` target plan; Jump requires `C756!=0`. `183B:193B` scans 4-byte entries (mode+coords) for path building; `1AE8:0F08` matches target coords and shifts entries left (`+32CA`→`+32C6`, 44 bytes) as orders are consumed. **TN:** `1AE8:02E0` reads `32C6[attacker slot]` +1 → stationary `FF`→0, Walk 0→+1, Run 1→+2, Jump 2→+3 (**attacker movement modifier**, not terrain). `2D1A` (ES=[0x5656]) is indexed by the target's accepted-move count `[bp-78h]` (0..12): 13 bytes `00 00 00 01 01 02 02 03 03 03 04 04 04` (**target movement modifier** 0/1/2/3/4 by step bands; not terrain). **Heat:** `0FAE:0C63` starts `wLoc06` at `(s8)order_mode+1` (stationary 0/Walk1/Run2/Jump3), replaces by `round_count` if w==3 (Jump) and count>3; the rest of the formula is unchanged; `ptrArg04` is the per-slot accepted-step count. `183B:22BC`'s second arg is the order-mode byte (0 Walk/1 Run +50%+odd/2 Jump uses C756). **Consequences:** docs/combat-system.md §6.2/§24.2/§26 rewritten (no terrain TN/heat terms; `7AD[tile]` vs `t0150` is only passability/LoS); memory-map/t3-differential/engine README/UNVERIFIED/WIP fixed; C `BattleUnit.terrain` renamed `move_mode` (combat.c `tn` CLI key kept as legacy `terrain` alias for corpus compatibility) and default set to 0xFF stationary; gates build clean, selftest 10 OK, combat_diff 209/209. **Next:** Ring 5d `0x3800` producer/AI targeting C2 port (order queue + target plan) with `v16_ai_plan`.

**Session 2026-12-17 pass 12 (Ring 5d-a: `0x3800` producer / AI targeting C2 ported):** Ported the verified producer core of `1631:03AB` + `1631:10A2` + `1631:0BB5` to `btech-c` with selftest `v16_ai_plan`: (1) `BattleState.order_queue[24][12][4]` models the 24-slot ×0x30 order/action queue at 0x32C6 (12 ×4-byte entries, all-0xFF init per 183B:000A); entry0 layout `{mode, ((y>>12)&0xF)<<4|((x>>8)&0xF), x&0x7F, y&0x7F}` (high-nibble formula corrected 2026-12-18); `battle_order_entry0` also syncs `BattleUnit.move_mode`. (2) `BattleUnit.ammo_stage[12]` = story `+0x27+stage` gate (copied in `battle_setup_story`, harness default 0xFF), consumed by `battle_ai_pick_weapon`: scan `crit_slots` (story +0x33..+0x55) for raw&0x7F in 0x10..0x20, on match==stage return raw−1 (bit7 preserved) iff ammo_stage[stage]!=0 else 0xFF. (3) `battle_distance_octile` = `(max(|dx|,|dy|)>>1)+min` (corrected 2026-12-18; old max+min/2 label wrong); `battle_ai_select_target` = slot-class paired scan (party mech 0-3→12-15, party inf 4-11→16-23, enemy mech 12-15→0-3, enemy inf 16-23→4-11), skip dead, strict `<`. (4) `battle_ai_plan_unit/all` (`1631:03AB`): clear rows to FF; no target/dead leaves FF; mech mode Run=1 if heat==0 else Walk=0, write entry0 coords; heat>=0x1E sets order byte0 FF and target row FF (0B46); stages 0..9 = target where `battle_ai_pick_weapon != 0xFF`, stage 10 FF, stage 11 target; infantry Walk order + stage 0 target only. Docs `combat-system.md` §3.3 rewritten with verified selection/picker/producer details (old story-prop target scan claim corrected); gates: clean `make` 0 warnings, `--selftest` 10 OK incl. `v16_ai_plan`, `combat_diff.py` 209/209. **Open:** autonomous round consumer wiring (existing runner still scripted `BattleOrder plan`), `1BFE` LoS/range destination adjust, melee `097C`, D333/D331/no-target edge, bit7 special routing, queue-shift consumer (`1AE8:0F08`).

**Session 2026-12-17 pass 13 (fixture-first golden rule + frozen UNBTECH.exe fixture):** Created `fixtures/unbtech_exe.json` (schema 1) pinning `original/exe/UNBTECH.exe` size 260528 / SHA-256 `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`; 4 byte-anchored prologue slices (RNG `19FC:0BC0` file 0x1C7B0; key-wait `173D:0259`/runtime `18BA:0259` file 0x1AA29; `1F3D:06C3` file 0x1AE93 live 0x19263; `1F3D:00D5` file 0x1A8B1 live 0x18C75 with per-module 12-byte variance noted); 17 DS data-table fixtures (View A `A38/A46/A54/A62/A70/A8A+A92`/`0170`; View B `1306/131C/1332/1348/1358/1378/137C`; combat `2D1A/3B06/3B12`) verified at file `0x3A1B0 + ds_offset`; golden runtime fixtures: tracked `combat_corpus_shots_v1` (`tools/playtest/corpus/shots-v1.json` sha 2a02d5b6…, 209 records) + optional local `live_descriptors.bin`, `mode13_palette.json`, `mode13_shot2.png` (hashes recorded, SKIP if absent). Gate `tools/verify_fixture.py` (stdlib) verifies binary hash/size, every slice/table bytes+sha+DS offset relation, corpus hash/records, optional runtime fixtures; `FIXTURE OK` all green. Docs `fixtures/README.md`, AGENTS golden rule, SOURCES §0, techniques, README §5, btech-c README; wiki + megamemory synced. This is the anti-fitting rule: bytes/file offsets are truth, labels/docs/wiki/memory are caches; mark inferred/open; never fit. Remaining optional: add golden runtime captures (save state+keys+watchpoints for 03AB/0C63/193B plan bytes) as local fixtures, not required. Gates: `python3 tools/verify_fixture.py` OK; C build/selftest 10 OK; combat_diff 209/209 (unchanged).

**Session 2026-12-18 pass 14a (manual player order/target writers verified):** Subagent audit + primary source verification (`UNBTECH_183B.asm` 1C1F; `UNBTECH_1543.asm` 0004/07CB). `183B:1C1F(slot,sel)` is the manual move writer for menu selections `<3` (player) / enemy sel0: clears full 48-byte `32C6` row only for slot<0x0C when `3994!=0`; slots>=4 bypass mode/Jump/same-mode/confirm checks; scans 4-byte entries for first FF (full row stops at 0x30); `22BC`/`2474` + `193B` rebuild; cursor loop only if `[3770]!=0`, Space/Enter exits, clamp X 0x0D..0x27/Y 0..0x18; packs `{sel, hi=((Y&F000)|(X&0F00))>>8, xlo=X&7F, ylo=Y&7F}`; duplicate detection compares bytes +1..+3 only and suppresses new entry (sets empty slot byte0 FF, existing duplicate stays); full-row edge writes +0x30 into next slot (reachability open). `1543:0004` Use-Weapons: mech slot<4 lists story +0x33..55 raw 0x10..0x20, heat cap `[+0x6E]==0x1E` OR 0x80 x12 and exits, per-stage personal weapon raw&0x80 -> cell FF, ammo gate story +0x27+i, dead target -> cell FF, cell&=0x7F consume; stage menu `0B5E(5)` -> `07CB(slot,raw-1,stage)`; slot>=4 05FD single equipped weapon; `1543` never touches `32C6`. `1543:07CB` picker `[2B20]` starts 0xC: sel0 writes `3800[0xC*slot+stage]=[2B20]`, choice2 clears FF, choice1 advances/wraps 23->0C. Docs combat-system §3.5 added; WIP/memory/wiki synced. (Historical opens resolved/updated 2026-12-18: 3994 setter=03AB:0426, C756=story +0x32 Jump MP, manual plan C API v20; row-full writes +0x30 and picker all-dead unbounded remain open.)

**Session 2026-12-18 pass 14b (autonomous round executor `1AE8:000C` verified):** Subagent decode + primary source verification (`UNBTECH_1AE8.asm` 1AE8:000C/0F08/100E-11D3/0DDD-0F03; `UNBTECH_183B.asm` 193B). Structure: 12 passes guarded `[5630]:014A !=0`; per pass movement loop slots 0..23 consuming `path_steps[slot][[562E]:[slot+78]]` pairs via `1631:16AB(slot,dx,dy,1)` (accept on 0): increments `[slot+78]`, commits cursor→unit 4004/4036, increments `[bp-78h]` per-slot accepted count only if dx||dy nonzero; optional presentation; attack loop slots×stages 0..B reading `3800[0xC*slot+stage]`, heat-cap override (party<4 +6E>=1E / enemy 0xC-0xF +66>=1E → FFFF), skip bit0x80, class fork, stage B kick/bit3 actuator, `10A2` stage picker, bit7 skip, dead-target cell FF, `0F24` result >=3 skip, `0971` dir + `17BB` restore + `1BFE` LoS, Path A/B fire, `12C7` presentation, cell `|=0x80`, stage counter=C one action/unit/pass; order-queue consume rows 0..B: entry0 coords match unit packed X/Y → shift 44B +32CA→+32C6 and entry11 byte0 (+32F2)=FF. After passes `1631:0C63(&bp-78)` heat once. `193B` verified path build (clear 24B 40B4 to 02; 4-byte order scan; target packed coord unpack; 0971 facing conditions; 0006 steps; cost from 7AD + 3B12 parity masks XOR 0xA/0x5, 1/2/3; MP budget 3770 floor0; `3920` writeback clobber open). C `battle_run_round_staged` gaps enumerated in combat-system §3.6: scripted plan/weapon, no 193B path build/path_steps consumption/16AB/slot+78/order shift/heat-cap/1BFE/0F24, Manhattan move/range, extra same-side check; structure has 12×24×12/0x80/dead-FF/kick/guard/heat-once. Pending subagents: `03AB` movement/melee/1BFE detail; helpers `16AB`/`0F24`/`0006`/22BC/2474. Docs combat-system §3.6 added; wiki/memory synced; no C code change yet.

**Session 2026-12-18 pass 14c (`1631:03AB` movement/order destination + 1BFE verified):** Primary-verified subagent report. Target selection candidate ranges/exclusions (E48E cand 0x0D; enemy only D333!=0 && D331+4==cand); distance from cursor (centered on attacker by 17BB) octile; no-target word compare `bp-2==0x00FF` leaves slot 0x17 normally (reachability open). Order entry0 coords: ±6 branch for infantry targeting mech-class (dest=cursor±6 away from target as coded; carry fixes; sets 3992/374C; zeroes bp-2C/bp-32); range score bp-2C = min weapon 2EE6&0xE0 >>3 for mechs (0..28), (2EE6>>5)&7 for infantry via C5DB/C597; `1BFE` returns 1 clear/0 blocked; branch 0797: score==0→07A3 direct coords, else 1BFE!=0→07EB range-step destination, else 07A3; 07EB if dist<=score skip (entry0 remains FF) else per-axis sx/sy once from unsigned compare of packed dest vs cursor, do-while k=dist-score steps with carry fixes, 08AF writes entry0 from final pos (mixed-axis overshoot as-coded); packed logical X=hi*0x80+lo/Y=hi*0x80+lo. 1BFE ray march details (E48E target 0xD special; 7AD vs t0150; 0971 dir rotation ±1, DS tables 328A/329A/32AA/32BA/32CA; no iteration cap; tables not in corpus). Plan fill confirmed: infantry stage0 only; mech row clear; heat cap 0B46 entry0 byte0 FF + OR 0x80 no-op (coords preserved); stages 0..9 via 10A2 + stage 0xB target; 10A2 raw−1 bit7 iff story+0x27+stage!=0. Docs combat-system §3.3/§3.7 updated; wiki/memory synced. Still in flight: helpers 16AB/0F24/0006/22BC/2474. No C change yet.

**Session 2026-12-18 pass 14d (helper predicates verified):** Subagent + primary verification (`UNBTECH_1631.asm` 16AB/0F24/0006; `UNBTECH_183B.asm` 22BC/2474/193B). **16AB(slot,dx,dy,flag)** is movement-step blocker (dx/dy dead args): returns 1 if any non-self unit occupies/adjacent cursor (infantry scan slots 4-11/16-23; mech path `191B` + packed same-Y distance <2/3); 0 clear; flag!=0 attack branch clears 406A/C623/C614=FF/D55E, sets 409A=0x7E, 014A=0 for record<2, prints; no 393C/3994 writes (not a target selector). **0F24(target_slot, weapon_idx)** is **range band** (not threat class): reads target X/Y; mech target `<4` or `0xC..0xF` if 0BB5>3 nudges x ±1 toward cursor and y −2 w/ carry fixes; dist=0BB5; band=3, if weapon[2EE7]>dist ->2; M=2EE6&0x1F, S=2EE6>>5 ×3 unless 2EE4&0x80 or weapon==0x20; dist<M->1, dist<S->0; returns 0 short/1 medium/2 long/3 out. **0BB5 distance is `(max>>1)+min`, NOT max+min/2** (C `battle_distance_octile` fixed + tests). **0006(slot,tx,ty,cx,cy,anim)** one-step chooser: animation/facing 3920; 0971 dir + turn lerp; k=7..0 direction tables 310A/311A/312A/313A/314A; tile index `(ty>>1)*0x18+((tx-0D)>>1)` parity; blocked 7AD<0150; mech parity recheck; temp cursor +16AB(slot,dx,dy,0) occupancy; success stores E486/E488, facing 3920, advances 458E/4590 (`[561C]/[561E]` read via 557C/557A); no bounds/return contract. **22BC** mech MP exact formula (C755/C756, actuators C748/C749 bit8, clear bits 4/2/1 floor1, heat+6E/5, mode1 +50%+bit0, heat1E→0, clamp≥0 no upper); **2474** infantry MP (base6, slot>=0xC flat6, else -4, (3*C616)>>2 floor3, C621>1 halve, cap8; no -8 mapping). **193B** no 0x30 bound on order scan, 40B4 row write unbounded beyond 12 pairs, `[3920]` writeback may clobber 0006 facing if segments alias; 193B doesn't init 3770 (callers 22BC/2474 do). Docs combat-system §3.8, viewport/WIP references fixed (range band, 16AB role, 0BB5 formula); wiki/memory synced. **C follow-up (same pass):** fixed `battle_distance_octile` to `(max>>1)+min` + test; added `BattleUnit` staged `walk_mp/jump_mp/inf_move_mp/inf_armor`; `battle_mp_budget` (22BC/2474), `battle_range_band` (0F24 base; mech sub-tile nudge omitted/OPEN), `battle_order_queue_consume` (1AE8:0F08 rows 0..B shift 44B + entry11 FF); selftest `v17_executor_helpers`; gates: clean make 0 warnings, --selftest 10 OK, combat_diff 209/209, verify_fixture OK. Next: full `battle_run_round_ai` executor wiring using helper predicates + 193B path build (still needs map tile/LoS model).

**Session 2026-12-18 pass 14e (Ring 5d-b autonomous executor C slice):** Implemented `battle_build_path` (193B structure: clear 40B4 row 02, consume order_queue entries to packed target coords using `battle_mp_budget`, append up to 12 signed dx,dy pairs; **terrain 7AD/cost 1-3, 0006 parity/step tables simplified/OPEN**) and `battle_run_round_ai`: `battle_ai_plan_all` + build paths, 12 passes movement consuming `path_steps[slot][path_index]` with `path_index++` / `round_count++` on accepted non-zero step (occupancy-only blocker; 16AB adjacency/kill OPEN), attack stage loop over `target_table` with heat cap override, dead-target `0xFF`, 10A2 stage picker, stage-B kick actuators, `battle_range_band` (0F24 base; mech subtile nudge OPEN), `battle_fire_shot`, stage cell `|=0x80` + one action/unit/pass; order queue consume rows 0..B; heat once (`0FAE:0C63` cleanup clears 0x80 after round). Selftest `v18_ai_round` (AI plan/path/one-step move/fire/consume/cleanup; deterministic seed). Also fixed **order-entry high-nibble packing** in C to `hi=((y>>12)&0xF)<<4|((x>>8)&0xF)` (193B unpack; old y>>8 wrong for coords >255) + v17 high-nibble consume test. Docs combat-system §3.9 added; wiki/memory synced. Open/approximations explicit: terrain/cost/0006, 16AB exact adjacency/kill, 1BFE LoS treated clear, 0F24 mech sub-tile nudge, 03AB destination parity (±6/range-step/exclusions/no-target slot 17), bit7 special routing, manual path/plan, map tile/LoS model; scripted `battle_run_round_staged` unchanged for 209 corpus.

**Session 2026-12-18 pass 14f (1BFE/0006 table fixtures extracted; live emulator staged):** Added 10 byte-anchored DS table fixtures to `fixtures/unbtech_exe.json` (file = 0x3A1B0 + DS offset, verified by `tools/verify_fixture.py` FIXTURE OK): `310A` 16 signed bytes turn offsets (parity0 `+7,-6,+5,-4,+3,-2,+1,0`; parity8 `-7,+6,-5,+4,-3,+2,-1,0`); `311A/328A` dx `[0,1,1,1,0,-1,-1,-1]`; `312A/329A` dy `[-1,-1,0,1,1,1,0,-1]`; `313A/32AA` x carry `[0,128,128,128,0,-128,-128,-128]`; `314A/32BA` y carry `[-3968,-3968,0,3968,3968,3968,0,-3968]`; `32CA` rowstep `[-24,-24,0,24,24,24,0,-24]`. Live Spice86 emulator booted EGA adapter3/drive3/No/load GAME5 slot Five (57cr, Jason/Rex/Russ) and PAUSED on GAME5 map for the live AI-plan golden capture. Four bulk-evidence subagents running: live capture runbook, C executor gap audit, 1BFE/0006 table semantics, manual-plan C design.

**Session 2026-12-18 pass 14g (live AI-plan/round golden capture + fixture):** Captured the original game live on Spice86 (EGA adapter 3, drive 3, GAME5 slot Five, encounter `Attacking force: 3 humans`, manual mode `[0x2A0F:0x0090]=0`, RNG pinned to `04 03 02`): party slots 0/1 mechs + enemy slots 17/20/22 infantry. Located live code by prologue search (this run maps code segments link-0x683): `1631` base linear `0xFAE0` (`0006`=`0xFAE6`, `03AB`=`0xFE8B`, `1BFE`=`0x116DE`), `1AE8` base `0x14650` (`000C`=`0x1465C`), `183B` runtime seg `0x11B8`. Breakpoint trace: `03AB` for slot0/slot1 (ret `11B8:07CB`), enemies slot17/20/22 (ret `11B8:14B2`), then `1AE8:000C` (ret `11B8:088E`). Verified live plan bytes: slot0 target row `11x9 ff ff 11` (stage9 blocked by ammo gate `story+0x27+9==0`; nine crit weapon bytes `11,10,10,12,11,10,10,18,18`), order `01 c2 20 45`, path 7x(1,1); slot1 row `11x3 ffx8 11` (crit `11,1f,20`), order `01 c2 1e 49`, path 3x(1,1); infantry rows stage0 `01`, orders `00 c2 2a/2b/2c 4c` (cursor+6 ±6 branch). Planning consumed no RNG (`04 03 02` at round1 executor entry). Round1: slot0→`0x021C,0xC041`, slot1→`0x0218,0xC043`, enemy17 dead, 20/22→`0x0229/0x022A,0xC04A`, RNG `40 18 12`. Round2 at executor entry (RNG `40 18 12`): targets slot0/1→`14`(20), infantry→`00`; orders slot1 `01 c2 23 4e`, slot20/22 `00 c2 2f/30 50`; paths 3/1/4/4 pairs. Round2 clean at return `11B8:088E`: slot0→`0x021F,0xC044`, slot1→`0x0219,0xC044`, enemy20 dead (x/y cleared), 22→`0x022E,0xC04E`, RNG `ba 02 40`; dead-slot target cells cleared to FF. Saved tracked fixture `fixtures/runtime/ai_round_game5_v1.json` (manifest required, docs §3.10). Manual-plan bulk-evidence design (F1-F16 API/selftest list) received; C gap/table audits pending.

**Session 2026-12-18 pass 14h (C executor semantics patch + audits integrated):** Integrated all four bulk-evidence audits (live-capture runbook, C executor gap audit, 1BFE/0006 table semantics, manual-plan design). C `btech-c` patch (selftest `v19_executor_semantics`):
- **G1** `battle_round_begin` clears `path_index` + per-call `round_count` at each round start (1AE8:0034; old persisted across rounds).
- **G2** per-unit `[0x14A]` combat_active guard in AI attack loop (1AE8:0EDE).
- **G3** `battle_consume_ammo` mech decrement stage<0xB unless 0xFF (party 0-3 verified 0xC74B+stage; enemy 12-15 base 0xC363 alias verified 2026-12-18 v27).
- **G4/G5/G6** `battle_fire_shot_exec` TN: base = `0F24` band*2+4 (not `a->action`), kick popcounts from actuators +0x24/+0x25, target-move DS:2D1A[target.round_count] via new `combat_target_move_tn`; public `battle_fire_shot` unchanged (legacy action/kb0/skill) so corpus stays 209/209.
- **G7/G9** signed heat cap `(s8)heat>=0x1E` in executor and 03AB plan; stage 0xA routes through `10A2` picker too.
- **Docs fixed** (`combat-system.md` §3.6/§3.7/§3.8): Path A/B fork labels (mech targets 0-3/12-15 → 091D/Path B; infantry 4-11/16+ → 0758/Path A); 193B stops at FIRST FF mode (not 12 FF); 193B unpack X=`xlow|(high&0x0F)<<8`, Y=`ylow|(high&0xF0)<<8`; 1BFE/0006 blocked iff `7AD >= 0150`; packed logical bits8-11/12-15; table-328A-32CA fixture note; `310A` signed bytes documented.
- **1BFE/0006 table audit:** all 10 tables already pinned (no new fixture needed); `315A/315C` are mutable state with unknown init (not pinned as static). 1BFE step mechanics: init map_index=`[09ED]+0x96`, x_parity=1 (odd cursor X → index++ & parity 0), y_parity=cursor Y&1; X advances on parity rollover `+=dx`, Y advances `+=32CA[dir]`; blocked snaps to target and returns 0; dummy E48E!=0 && target==0xD returns 1. 0006: anim toggles 315A countdown 0x1E & 315C^=8; ring order parity0 d,d+1,d-1,…; parity8 reverses; mech recheck ±1; commit E486/E488/3920/458E/4590; no bounds.
- **Manual-plan design received** (API/fields/v19-style F1-F16 vectors) — not yet implemented.
- **Open flagged by audit (historical; most closed by v21–v29):** 16AB exact adjacency/kill branch; 1BFE LoS model; 193B terrain cost/0006 step; 0F24 packed sub-tile nudge; 03AB destination parity (±6/07EB/1BFE/exclusions/no-target 0x17 — no-target closed v28); manual plan API; enemy ammo base (closed v27); 0C63 enemy-group accepted-count quirk (G17); 0x3920/0x3994 polarity. C order-entry pack/unpack + queue consume verified faithful.

**Session 2026-12-18 pass 14i (manual plan C API + shared executor core, v20):** Implemented manual player plan writers in `btech-c/src/{battle.h,battle.c}` from verified `183B:1C1F`/`1543:0004`/`07CB`: BattleState fields `order_clear_flag[12]` (`[55E6]:3994`), `picker_cursor` (`[55CA]:2B20` init 0x0C), `plan_source` (`SCRIPTED/AI/MANUAL`); functions `battle_manual_move_prepare`, `battle_manual_move_check` (2=BYPASS/1=EXIT/0=PROCEED), `battle_manual_order_insert` (duplicate +1..+3 suppression, row-full -1 guard, pack + move_mode sync), `battle_manual_attack_prepare`, `battle_manual_attack_list`, `battle_manual_attack_heat_cap` (==0x1E OR 0x80), `battle_manual_attack_stage` (bit7/dead→FF, live &=0x7F), `battle_manual_attack_can_fire`, `battle_picker_step` (cursor wrap/select/cancel/dead skip bounded 12), and `battle_run_round_manual` (round_begin + build paths for non-FF order rows + shared executor core). Refactored `battle_run_round_ai` to call the same static exec core (plan_source=AI; manual=MANUAL). Selftest `v20_manual_plan` covers F1–F16 + manual move/fire/order-consume/ammo-decrement round. Gates: make 0 warnings, --selftest 10 OK, combat_diff 209/209, verify_fixture OK. Docs combat-system §3.11; (historical opens updated 2026-12-18: 3994 setter 03AB:0426, C756 story +0x32; row-full reachability/picker bound/0F24 nudge/move_mode mirror/presentation redraw remain open.)

**Session 2026-12-18 pass 14j (Ring 5d-b destination/map/LoS/193B full C port, v21–v23):** Implemented and selftested the remaining verified planner/helper slice in `btech-c`:
- **Map model:** `BattleTileMap` (`props[0x800]`, len/base=09ED/gate=0150), cursor/facing/anim/step/MP/room/D331/D333/3992/374C/396C fields; open-map init; `battle_map_prop` bounds guard.
- **207F:0971 `battle_dir8`** with live/file-pinned 16-byte table (`TABLE_0971_DIR16` anchor file 0x1FD00), `battle_unpack_x/y`; `battle_distance_octile` now unpacks packed words.
- **1BFE `battle_los_1bfe`** (v21 L1–L7) and **0006 `battle_step_0006`** (v22 S1–S4/S8 incl. ring order/anim/mech recheck/commit).
- **193B `battle_build_path`** full order scan/facing/310A–314A/Carry/3B12 cost 1-3/MP floor/facing writeback; **16AB exact** occupancy/adjacency/attack branch (mech + infantry paths); executor movement uses `0800:191B` packed carry steps + 16AB flag=1.
- **0F24 `battle_range_band`** packed nudge + band; **03AB full `battle_ai_plan_unit`**: class scan+one wrap/exclusions/0BB5 unpack, range score using raw crit byte indexing `combat_weapons[raw].b3 & 0xE0`, 1BFE branch, ±6 far-side branch with carry masks, 07EB `dist-score` step loop, 097C melee check, signed heat cap, target row fill, tail 193B; `battle_ai_select_target` wrap.
- **Weapon table** regenerated from live `DS:0x2ED8` 33×0x11 capture (names Cudgel..Kick, index32 Kick dmg10).
- **Tests:** v21_map_los, v22_step_path, v23_planner_dest (live GAME5 v1 slot0/slot1/infantry17/20/22 orders+target rows, ±6 carry 0x0305/0xD005, 0F24 packed vectors, 16AB occupancy/attack); v16/v18/v19 updated for verified full-plan semantics (range score/LoS gating, target placement, wrap to enemy infantry). Gates: make clean, --selftest 10 OK, combat_diff 209/209, verify_fixture OK (new anchor TABLE_0971_DIR16).
- **Live follow-up capture (local `/mnt/data/opencode/live-capture3/`):** GAME5 `2 Mechs and 6 humans` (slots 0/1 party; enemy mechs 12/13; infantry 16,19-23), per-03AB-call pointer/map segment snapshots and clean pre2exec/post2 at `11B8:088E`; map base `09ED` observed varying (`0x64→0xAC→...→0x39` at exec → `0x7B` post-round). C replay with per-call maps matched all 10 target rows, 9/10 orders, 6/10 paths; remaining diffs traced to 1BFE's `207F:1314/1DF8` map side effects (map snapshot must be taken at 1631:1C49/193B after calls) — open, next live capture. Also verified 2474 call-arg mapping (03AB passes local+bp36; party 4-11 record slot-4, enemy 16-19 record slot-12, 20-23 flat6) and corrected C `battle_mp_budget`/docs.
- **Open:** 1314/1DF8 viewport/map side effects; 16AB presentation/text/FX; 03AB no-target wrap edge (closed in-model v28; exotic bp-2==0xFF extension open); enemy ammo C363 (closed v27); 0C63 enemy-group count quirk; manual redraw. Docs combat-system §3.8/§3.9/§3.10/§3.12.

**Session 2026-12-18 pass 14k (live capture v2 + 1DF8/03AB/executor corrections, v24):**
Captured GAME5 battle vs `4 humans` on Spice86 with breakpoints at `03AB`, `1631:1C49` (inside 1BFE after `1314/1DF8`), `193B`, `1AE8:000C` and its return `0x1240E`; tracked fixture `fixtures/runtime/ai_round_game5_v2.json` (manifest required, FIXTURE OK) and comparator `tools/playtest/ai_diff.py` + `ai_replay.c` (negative control). Raw local capture `/mnt/data/opencode/live-capture4/`.
- **1BFE map base decoded:** `1BFE` calls `207F:1314` then `1DF8` before the E48E dummy check; `1DF8` recomputes `[09ED] = xt + 24*yt` with `xt=((A44B&0xFF)>>1&7)+2`, `yt=((A44D&0xFF)>>1&7)+2` (also `[09EF]=xt`, `[09F1]=yt*24`). `1314` writes `7A4..7AC` block codes + `0272/0273`, and **also rebuilds the full 24×24 properties window at 7AD..9EC** via `13D9` (see pass 14l). Observed actor-centered bases slot0/1/16/18/19/23 = `0x4c/0x94/0x39/0x32/0x32/0x33`; round LoS bases `0x65/0xad/0x4b`. C added `battle_map_update_base` called at 1BFE entry before E48E; v24 vectors.
- **03AB call order fixed:** range score first, then `1BFE` unconditionally at `06A5` before infantry→mech ±6 branch (which then zeroes score/LoS). C `battle_ai_plan_unit` reordered; v24 asserts map.base updates in ±6 branch.
- **Executor/round fixes (v24):** added `battle_run_round_exec` (round_begin + shared core on prebuilt plan/paths, no 193B rebuild); executor attack loop now calls `battle_los_1bfe` with cursor snapped to attacker before ammo/fire (blocked skips stage, no ammo/RNG/cell mark); Path A kill cleanup (1AE8:1B15) sets record byte0 `FF`, marker_393c=1, 409A=7E, D55E=0, clears target table cells equal target, x/y FFFF, 014A=0 if record idx<2; `battle_init` initializes all unit x/y to `FFFF` (183B:000A clear); enemy infantry equipped weapon from unitrec `C597` window record(slot-8)+0x0B (live slot16/18/19/23 = 07/03/07/08).
- **Live validation (`ai_diff.py`):** from base, 6 plan calls (slots 0,1,16,18,19,23) match live **orders/target/facing/flags/map base**; **paths 574/576** (only slot16 row 2-byte diff: live 2 pairs, C 3 pairs, off 388 — known open). Round replay from RNG `690d0b` matches post **x/y/st/orders/target/paths/flags/RNG `788596`/unitrec/party story armor**; 2 shots (slot1 Path A kills slot16 record8; slot23 Rifle bit7 silent exit); only residual **facing** diff (1AE8 `396C->3920` via 0800:1732 animation stream, known open). Negative control rejects perturbed orders. Gates: clean make, `--selftest` 10 OK, `combat_diff.py` 209/209, `verify_fixture.py` FIXTURE OK.
- **Open:** slot16 path pair (2474/193B edge with MP=3/cost1 unresolved); 1AE8 facing animation stream; post-round `[09ED]=0xc8`; older open items unchanged.

**Session 2026-12-18 pass 14l (slot16 path root cause + 207F:1314/13D9 dynamic map window C port, v25):**
Investigated the residual slot16 2-byte path diff in capture v2. Root cause was not 2474 MP (MP=3 confirmed by a fresh targeted live run: slot17 2474 arg9 -> MP3, path 3 pairs) but **map props are dynamic**: `1BFE` calls `207F:1314(cursorX,cursorY)` which calls `207F:13D9` 9 times to rebuild the entire 24×24 tile-property window at `1DE9:7AD..9EC` from the 3×3 8×8 block neighborhood of the cursor block (`blockX=(A44B&0xFF)>>4`, `blockY=(A44D&0xFF)>>4`). `13D9` writes one 8×8 block (row stride 0x18) from static map-seg source tables (`0x424`/`0x664` block grids with grid2=grid1+0x240; template at `0x0C1D+grid1*64`; lookup tables `0x211D`/`0x213D`; `0x209D`; scratch `0x20DD`), returns `grid1|grid2` stored at `7A4..7AC`, and handles boundary/wrap coords (0xFF/8), negative grid2 direct copy, 0x70 source 209D, and three orientation transforms.
- Python/C port verified against live map snapshots: ev024 (cursor block 1,4) and ev034/ev020 (block 1,3) match **0 diffs** in props (0x240), scratch, 7A4..7AC, and globals (0272/0273/02C9/02CA). At ev024 `props[0xAF]=0x2D`, mask 0x09 -> step cost 2, so slot16 MP3 yields 2 pairs; C static props had cost 1 -> 3 pairs. Plan replay now matches **paths 576/576** including slot16.
- **C implementation (v25):** `BattleTileMap` gains `raw[0x3000]` + `raw_len`; `battle_map_rebuild_1314` + `battle_map_13d9` in `battle.c`; called in `battle_los_1bfe` before `battle_map_update_base`/E48E; copies `raw[7AD..FAD]` to `props` (open-map raw_len=0 no-op). `v25_map_window` selftest (direct-copy synthetic grid + no-op default). Fixture `ai_round_game5_v2.json` now stores full `map.segment_hex` (base 1DE9 0x3000) and manifest sha/size updated; `ai_diff.py`/`ai_replay.c` load raw segment; `ai_diff` output now `plan paths OK`, only known-open `facing` animation stream; negative control still rejected.
- **Targeted fresh live check:** GAME5 forced encounter `2 Mechs and 2 humans`: 2474 calls arg9 (slot17) and arg13 (slot21); 193B MP slot17=3 path 3×(0,-1), slot21=6; 3 03AB enemy plans (12/13/17/21) + 1AE8 stop captured locally (`/tmp/opencode/dbg5*`; not a tracked fixture). Confirms 2474 record/MP behavior for enemy infantry; runtime env stopped/cleaned.
- Gates: clean make, `--selftest` 10 OK (v24/v25), `combat_diff.py` 209/209, `verify_fixture.py` FIXTURE OK (v2 sha `2bc33fa2…`), `ai_diff.py` AI DIFF OK (1 known-open facing note) + negative control.
- **Open:** 1AE8 facing animation stream (`396C->3920` via 0800:1732); post-round `[09ED]=0xc8`; 16AB presentation; residual no-target wrap extension; enemy ammo C363 (closed v27); 0C63 enemy-group quirk; manual redraw.

**Session 2026-12-18 pass 14m (1AE8 facing animation stream ported, v26 — final capture-v2 delta closed):**
Captured live facing animation data at GAME5 map (`/tmp/opencode/facing_live/`): table `0x3858:0x25A` = 16 far pointers to segment `0x2965` offsets `0x270+8*i`; stream block 128 B (`0x270..0x2EF`) is **static EXE data at file `0x2B4F0`** (verified byte-identical); step-direction table at `0x3858:2ED1` is 11-byte centered table at file `0x3D07C` (`07 00 01 00 06 00 02 00 05 04 03` = dirs N=0..NW=7 for signed index dy*4+dx). `0800:1732` stream ops: `FD <val>` writes `396C[slot]=val` (C `weapon_map`), `FE <N>` rewinds pointer by N (`FF` backs up one, `0x80..0xFC` skipped), non-negative returns as frame byte -> `409A`. 1AE8 accepted nonzero move: dir = table2ED1[dy*4+dx]; if `396C!=dir`, select stream idx dir (mech 0-3/12-15) or dir+8 (inf 4-11/16-23), load pointer; call 1732; store AL to 409A; copy `396C` to `3920[slot]`. Also corrected capture fixture semantics: 3920 facing array is 24 bytes; 396C side-channel 24 bytes at +0x4C; other captured bytes after 0x3938 are unrelated globals (e.g., 395C changed by battle) — comparator now loads/compares only 24-byte facing + 24-byte weapon_map.
- **C v26:** `battle_facing_streams[16][8]`, `battle_anim_1732`, `battle_step_direction`, per-unit `BattleUnit.anim_ptr`; executor movement accepted block performs dir compare/pointer/1732/409A/facing update; v26 selftest (1732 cycle + two-step SE move frames 5->6, facing/396C=3). Fixture/manifest anchors `FACING_STREAMS_16x8` (file 0x2B4F0 len0x80) and `TABLE_2ED1_STEPDIR` (file 0x3D07C len11) added; fixture `ai_round_game5_v2.json` update sha `04d9c51f…`, size 52989.
- **ai_diff result:** **AI DIFF OK (plan+round match; 0 known-open notes)** — plan orders/target/paths 576/576/facing/flags/map base, round x/y/st/orders/target/paths/flags/RNG 690d0b->788596/unitrec/story armor/facing 3920/weapon_map 396C all OK; negative control rejects perturbed orders. Gates: clean make (0 warnings), `--selftest` 10 OK (v24/v25/v26), `combat_diff.py` 209/209, `verify_fixture.py` FIXTURE OK (new anchors).
- **Open:** post-round `[09ED]=0xc8` presentation/refresh; 16AB presentation; residual no-target wrap extension; 0C63 enemy-group quirk; manual redraw.

**Session 2026-12-18 (backlog audit adjudicated — save size + parser bug verified):** all six
shipped save files are **3913 bytes = 0x0F49** (byte-checked; not 4096). `GAME5` ==
`GAME5.disabled`, `GAME1` == `GAME1.bak`, `radiff2 -n GAME1 GAME5` = 272; SHA-256s pinned in
[`formats/memory-map.md`](formats/memory-map.md) §SAVE GAME LAYOUT. The frozen Godot
`SaveManager` (const 4096, loads a "state array" at DS offset `0x0D30C` inside the buffer) is
broken — not evidence. C has no save code yet; save↔live-DS mapping and writer/reader sites
remain open (backlog work order = offline inventory + targeted live save/load radiff2).

**Session 2026-12-18 (Wave2 A: resumable BLD interpreter + harness-staged phase_bld; commit b7077d4):**
`BldState` gains `ip`, resume/yield fields; new `BLD_YIELD_TEXT`/`BLD_YIELD_INPUT`
and `bld_run_yield`/`bld_resume`. Yields occur at text flushes (`F2/FB/FC/F5/FF`,
yield slice appended to `text` incl. `\n`) and at `F6/F9` before callback
consumption (callback runs on next resume); `FF` yields final slice then next
resume returns `BLD_HALT_FF`. One-shot `bld_run` signature/behavior and all
26-file replay pins unchanged. `phase_bld()` now advances a harness-staged
decrypted session one yield per frame (`loop_stage_bld`/`loop_bld_state`;
default no-op, no loader/renderer/input/F5 dispatcher invented). Selftests:
BARRACKS resumed text/trace == one-shot (FNV `0x64233b9a`/`0xbed6fbc6`,
`HALT_FF`, caps 100000/4096); FROB menu=1/No resumed trace `0xedaf2107`
`HALT_LOOP` (callbacks deferred once; note `0x1ae3e501` is the menu=0/Yes
default-walk pin, not menu=1/No); INSTRUCT perturbation diverges. Gates green
(clean make, selftest 10 OK, combat_diff 209/209, ai_diff 0 known-open,
FIXTURE OK).

**Session 2026-12-18 (Wave2 B: ammo C363 alias + 03AB no-target slot 0x17 + 193B cross-row + ai_diff cleanup; commit c22699d):**
- **Enemy ammo alias verified statically:** `1AE8:0239-0297` player operand `add ax,0xC74B`
  at file `0x164CE` (`05 4B C7`), enemy `add ax,0xC363` at file `0x16500` (`05 63 C3`);
  `0xC363 = 0xC74B − 8·0x7D`, so enemy slots 12-15 map to story slots 4-7 at `+0x27+stage`.
  C behavior already matched staged `ammo_stage[]`; selftest `v27_ammo_alias`. Struct-layout
  offset conflict (`+0x27..+0x32` vs actuators/crit band) remains open in §19.
- **03AB no-target slot 0x17 edge implemented (v28):** verified bytes file `0x11B8E`
  (`bp-22=4`), `0x11BB1` (`bp-12=0x17`), `0x11C89` (`cmp word [bp-2],0x00FF` bytes
  `83 7E FE FF`). No target keeps target slot 0x17, LoS/plan read slot 0x17 coords while
  bp-2/bp-4 destination sentinel stays 0xFFFF; branch score==0/los==0 writes `{mode,FF,7F,7F}`;
  otherwise 07EB steps `0x7FFF−score` (via shared packed `battle_coord_step`) toward sentinel;
  target rows write 0x17. Selftest `v28_notarget_edge`; v16 updated. Residual: exotic wrap
  extension when `bp-2==0x00FF` (C bounds scan to 2 phases).
- **193B cross-row edges modeled (v29):** verified file `0x15166` order base `0x30*slot`
  with unbounded running offset (12-entry non-FF row reads next slot row) and file `0x152BF`
  path write `26 88 87 B4 40` with unbounded bp-12 (step 13 overwrites next slot path row).
  C models cross-row inside contiguous `order_queue[24][12][4]`/`path_steps[24][24]`, guards
  at array end (original touches following runtime globals; layout differs). Selftest
  `v29_193b_edges`.
- **ai_diff cleanup:** removed dead `round facing(live, known-open)` branch; expected
  `shots/kills/rng` summary derived from fixture JSON (`post.rng_hex`, alive→dead delta from
  `st_hex`, `post.shots`/`round.shots`/note `fired N shots`) instead of hard-coded literal;
  negative control still rejected. Gates: clean make 0 warnings, selftest 10 OK (v16–v29),
  combat_diff 209/209, ai_diff AI DIFF OK 0 known-open, FIXTURE OK.

**Session 2026-12-18 (Wave3 audits adjudicated + full-loop live capture; Path B hitloc row bug found):**
- **Full-loop live capture (raw `/mnt/data/opencode/full-loop-live3/`, untracked):** GAME5
  forced `2 Mechs and 4 humans`, auto-pilot, RNG plan/round start `52c876`, 4 rounds
  (`1AE8`/`EXECRET` seq 24/56, 82/128, 151/168, 188/193), wrap-up `0728:0002` seq194
  (ret `0x12CEE`) + WRAPRET seq195; per-event raw dumps include `45b6`, map segment,
  orders/target/paths/facing/unitrec/story/credits. C plan replay matches live exactly;
  round1 matches through LoS event 19 (first 7 shots RNG-identical).
- **Verified Path B hitloc row bug:** original `1AE8:091D-0990` computes
  `link=game[0x396C+target]` (FF→`game[0x45B6+target]`), `dir=207F:0971(actor,target)`
  (FFFF→0), `row=[3858:2D11][link-dir]` (signed index; bytes before 2D11 are valid rows),
  `hitloc=[3858:2E40][row*11+2D6]`. C `battle_fire_shot_core` uses staged default
  `d->link/link_base` (0x11/0x11 → row2), wrong for live Path B shots; first divergence
  round1 actor1 pass2 (live 12 draws hit+crit `e58e35→5d54e9`, C 10 draws miss). Fix +
  tracked fixture pending (high priority).
- **Audit fixes applied:** `battle_dissipate_heat` clears `heat_pool` for dead mapped
  story slots (0FAE:0C63 0CFE→0E81; v12 selftest extended); docs corrected for 3994 setter
  (`03AB:0426`; C already sets), C756 story `+0x32` Jump MP, row-full `+0x30`, picker
  all-dead unbounded, 16AB omitted presentation calls, 0C63 trailing C614 loop
  `0EA5-0F1F` (UNKNOWN, unported), 0C63 accepted-count/upper-clamp faithful.
- **Wave3 BLD audit received:** recommended next slice = render `BLD_YIELD_TEXT` via
  `1E56:03F5/07CB` + `0281/0388` (font primitives exist; no byte-exact original layout
  vector); protocol hardening ED unit array/F9 table length/ERR_OOB slack; loader+RNG
  bridge. Stale comments in bld.h/bld.c/loop.h noted (bld.h/bld.c comments fixed in main).
- **Gates after fix:** make clean, selftest 10 OK, combat_diff 209/209, ai_diff OK, FIXTURE OK.

**Session 2026-12-18 (Path B hitloc row + pilot skill/heat fix v30; full-loop rounds 1–2 exact):**
- **Fixes:** `battle_hitloc_row_live` (1AE8:091D-0990 `link-dir`, signed 18-byte row window
  from 3858:2D11, 396C/45B6 fallback), `battle_sync_link45b6` post-shot copy (1AE8:12C7
  actor then target), `battle_fire_shot_exec` live row mode (legacy `battle_fire_shot`
  preserved); pilot skill subtraction at 1AE8:071B-0747 (weapon +0x10 skill class indexes
  unit record `[4+class]`, record index story_79 for mechs / slot-4 / slot-8 for infantry);
  weapon heat generation corrected to +0x0D low nibble (`w->b2 &0x0F`, not skill class);
  `battle_kill_cleanup` clears dead unit x/y to FFFF. Selftest `v30_live_row_skill`.
- **Live3/live4 replay result:** C plan exact; round1 (shots11 kills1 rng `52c876→05975f`)
  and round2 (shots3 kills2 rng `05975f→887240`) match live **exactly** on RNG, x/y/st,
  orders/target/paths/flags/unitrec/facing/story armor; rounds3–4 state matches but live
  consumes extra RNG between rounds (live round2 post `887240` -> round3 pre `c4e480`;
  round3 post `719201` -> round4 pre `b82402`), C has no between-round consumer. Residual
  weapon_map/396C diffs (slot1 live FF vs C 05); full-loop fixture/comparator still pending.
- **Gates:** clean make, selftest 10 OK (v30), combat_diff 209/209, ai_diff OK, FIXTURE OK.
- **Wave3 BLD text-engine builder launched** in worktree `wave3-bld-text` (font/text window
  `03F5/07CB/0281/0388` + BARRACKS yield selftests).

**Session 2026-12-18 (Wave3 BLD text-window library landed; commit 4179684):**
- **Library:** `btech-c/src/font.h/.c` adds `TextWindow` + `text_window_load` (1E56:0281,
  16-byte descriptor: X/Y/W/H/fg/bg/curX/curY), `text_window_clear` (0388 bg fill +
  cursor reset), `text_03f5` (1E56:03F5 controls 0x0D, 0x02, 0x06, 0x09, 0x13, 0x20,
  0x00, bit7 stop; returns consumed count) and `text_07cb` (1E56:07CB draw/pad/advance/
  linefeed/scroll with 8-px window scroll + bottom clear), drawing to chunky `g_fb` via
  `font_blit8_chunky`/`font_table` (single framebuffer; no adapter switch). Inferred
  simplifications documented in code: no `[4FA2]` descriptor save-back, const line API,
  CBW operand sign-extension simplified (live ≤0x7F), bounds/truncation safety.
- **Selftest:** `selftest_text_window()` in `main.c` (11th OK line; all 10 existing intact)
  covers descriptor/clear, all 03F5 controls, 07CB advance/linefeed/wrap/scroll, and
  BARRACKS yield integration (strip trailing harness `\n`, consume all `BLD_YIELD_TEXT`
  slices, preserve text/trace FNV pins `0x64233b9a`/`0xbed6fbc6`).
- **Resolved 2026-12-18:** real loader (`bld_load_raw`), ED unit array, F9 explicit bounds,
  OOB slack investigation (no implicit slack); loop renderer event bridge (`f6810ec`); tools/bld
  converter (`ba707ec`); interactive menus/Yes-No/wait bridge (`198262e`). **Still open:**
  F5 dispatcher body; shared RNG bridge; F2 tick timing/FB ip nuance.
- **Gates:** clean make 0 warnings, `--selftest` 11 OK, combat_diff 209/209, ai_diff OK,
  FIXTURE OK.

**Session 2026-12-18 (full-loop audit v31: post-round rout draw + 396C clear; strict full-loop exact; BLD loader correction):**
- **Live4 audit (subagent, primary-verified):** between-round RNG is exactly one draw in the outer
  `183B:0D6D..0ED2` remainder-rout check after `1AE8:000C` returns (file `0x1451D..0x1469x`,
  draw call `183B:0EC2` = file `0x14672` `9A C0 0B 7F 18`): scan active enemies 12..23; skip if
  none or `[374C]==0`; if enemy mech 12..15 active, `0DDB` clears `[374C]=0` (no draw); else one
  `19FC:0BC0` draw, `[374C] = draw & 1`, odd -> "The enemy humans have fled!" and wrap-up. Live
  round2/3/4: `887240->c4e480`, `719201->b82402`, `db4023->6d8047`; round1 enemy mech alive -> no
  draw; wrap consumes 0. C `battle_post_round_rout` implements this (field battle; straggler-rout
  `0DB7-0EA0` remains unmodeled); `battle_ai_plan_all_ex` clear is equivalent to `183B:082F`.
- **396C side diff cause:** C never ran `12C7` end clear `1AE8:1E28-1E34` (actor-only
  `396C[actor]=FF` when `[3858:2E3A]!=0`; target/3920 untouched). Added after
  `battle_sync_link45b6` in `battle_run_round_exec_core`.
- **32AE/3750 semantics corrected:** these are render-derived caches, not heat. `0800:0E4B`
  writes `3750[slot]=map[0x7AD+cell]` raw tile prop, mech `45CE=map[0x795+cell]`/`4554` Y parity,
  and `32AE` terrain/cover modifier (infantry 0/2/4, mech 0/8/0x10; DS tables 0x372/0x364/0x39E;
  `D346==0`, `prop<0xF6`, `(prop&mask)!=0`, `(prop&0xF0)<0x30`); dead/offscreen skipped retaining
  stale values (live ev193 validates mech formula). C legacy field names `heat_vis`/`heat_range`
  kept but documented; **v32 (`6f3f41c`)** implements `battle_present_0e4b` cache helper
  (`visible`, `heat_vis`/32AE, `heat_range`/3750, `mech_row_above`/45CE, `mech_y_parity`/4554,
  `d346`; exact DS:364/39E/372 tables normalized rx 0x0B..0x27; live ev193 all 24/24/16/16
  match; selftest `v32_present_0e4b`). Not yet wired into executor/presentation call sites;
  sprite queue/324C/327C/painters and C620 cursor-centering remain open.
- **Result:** full-loop fixture/comparator now strict: plan + all 4 rounds + wrap exact, 0
  known-open notes, 5 negative controls. v31 selftest `v31_post_round_rout`. Gates: make clean, --selftest 11 OK groups (incl. v31), combat_diff 209/209, ai_diff OK, full_loop_diff strict OK, FIXTURE OK.
- **BLD loader + protocol hardening landed** (`ad43de2`, `b3e6d38`): ED unit array implemented
  (8×0x11 staged via `bld_units_clear/set/load`, signed C618 compare, empty skip, match jump);
  F9 explicit image bounds only (original has no table scan/clamp; overflow-safe huge index);
  no implicit zero-filled OOB slack (old LOUNGE/TRAINING/WEAPON `ERR_OOB` pins were artifacts of
  the wrong loader base; they now resolve to `HALT_LOOP`/`HALT_FF`/`HALT_FF`). `bld_load_raw`
  reads the 2-byte LE length prefix, copies payload raw[2..] to `BLD_BASE=0xA0`, decrypts staged
  payload; all 26 replay pins regenerated (status + text/trace FNV; BARRACKS starts
  "You are in the cadet barracks…"). Corrected stream exposed F3 table base bug: table word is
  `base+ip+2+state*2` (`0FDC:0311`), fixed. Selftests cover loader, ED/F9/OOB boundaries, F3
  regression, BARRACKS yield/opening text; gates clean (11 OK groups, 209/209, ai_diff,
  full_loop strict, FIXTURE OK). Docs formats/AGENTS updated; tools/bld converter still stale
  base (separate worktree launched).

**Session 2026-12-18 (BLD tools loader/domain correction; commit ba707ec):**
- `tools/bld/bld_json_converter.py`: raw 2-byte length prefix + payload raw[2:] decrypt/parse from
  payload offset 0 (no 0xA0 base/rawmeta); truthful container metadata (`raw_size`/`payload_len`/
  `prefix_hex`, `has_plaintext_header:false`); corrected operand handling (EA 2, ED 4, EF 4, E8 3,
  etc.) and inline F3/F9 target blocks; 26/26 JSON round-trip byte-identical.
- `opcode_coverage.py`: regenerated payload-offset-0 walk; total **1827** slots, distinct **27/28**
  (only E7 unobserved); docs table updated (notably FA 6/5→31/26, FE 16/6→39/26, FC 389/26→426/26,
  F7 64/18→88/20, E8 7/4→2/2).
- `extract_story.py`/`extract_bld_text.py`/`ascii_viewer.py` fixed payload decrypt; `decode_bld.py`/
  `decode_bld_interp.py` marked STALE/LEGACY. `docs/story/STORY_TEXT.txt` regenerated (old 2319
  lines/90451 B → 895 lines/87528 B; clean openings, `equipment`/`quite`/`request`/`question` present,
  stale garble strings absent). New `tools/bld/verify_bld_tools.py` passes all checks + roundtrip.
- Docs/wiki updated (bld-bytecode byte-domain/text/tools/opcode rows incl. E8 operand 3; coverage
  counts/method; file-formats text decoding; AGENTS tool table). Remaining caveat: F3/F9 inline
  table lengths use scan-ahead heuristic (`LE word < payload length`), exact runtime length depends
  on menu/state.

**Session 2026-12-18 (BLD renderer bridge audit + opcode/descriptor corrections):**
- **Audit verified original opcode semantics (fixing long-standing labels):** `E4` = sound
  `0800:19BF/1FC5:0002` (not WRITE_CHAR); `F0` = set text cursor X/Y (`2A0F:3748/374E`, not
  margins); `F2` = delay `1F3D:0006(0x32)` + `0800:2A2B` wait (no text render/flush); `F5` =
  synchronous `1CD3:0004(case)`; `FA` = 9-patch window frame `1E56:0004` (not sprite); `FB` =
  key wait; `FC` = inline `1E56:03F5(base+ip)` + `207F:3B9E` strlen, `ip += strlen+1` (no stream
  accumulator); `FD` = clear window `0388`; `FE` = select window `0281(id)`; `FF` = exit flag
  only (outer `0FDC:0008` calls `1CD3:0004(0x0E)`). `F6` width 3, `F7` width 4, `E8` width 4
  total. C `bld_run`/`bld_run_yield` text/trace/FNV stream is a legacy **harness model** kept
  for pins/equivalence; verified render path will use a synchronous event sink + `TextWindow`.
- **Static descriptor table verified:** runtime linear `0x29D80` (selector `[56DE]=0x29D8`,
  static word `0x285B`+0x17D) = EXE file `0x2B9B0`, len `0x368`: windows id0..8 at `+id*16`,
  menus at `0x90+id*16` (menu1 rows 8, +C=0x0E highlight colour), shapes at `0x320..0x367`
  (three 12-word arrays, sentinel **0x00FF**; `[4FA4]` 5 far pointers to `0x350/0x338/0x320`,
  frame ids 0..4). Live `live_descriptors.bin` is a mutated snapshot (id1 14,13,25×7 cursor
  17,7; id3 cursor 10,10; id6 cursor 6,18; menu1 rows 7/party 8; scratch), not defaults.
  BARRACKS `FE 06` selects static id6 `(14,1,25×23)`, not id2.
- **v32 (`6f3f41c`):** `battle_present_0e4b` cache helper implemented with selftest; live ev193
  validation all 24/24/16/16 exact; **v33 (`abe31b5`)** wires it into executor movement
  (`1AE8:11DF-1286`) and post-shot (`12C7 -> 1631:1F09`) presentation: 17BB cursor center
  `C620<8?C620:4`, 1314/1ECE save-restore/18EF base, `c620`/`combat_graphics` defaults,
  map_window_save 0x240; selftest `v33_present_wiring`; full-loop fixture adds 4554_hex
  (127,085 B, sha `4bccfb90…`), comparator strict-gates 32AE/3750/45CE/4554/map_base at
  every checkpoint, 10 negative controls.
- **Implemented (`f6810ec`):** `BldEvent`/`BldEventSink` (TEXT/WINDOW/CLEAR/FRAME/CURSOR/WAIT/
  DISPATCH/HALT/SOUND) emitted synchronously at verified opcode sites in both one-shot and
  resumable paths; legacy text/trace/FNV/yield streams/pins unchanged. `font.c/.h` embeds static
  EXE table `0x2B9B0` len `0x368` (sha `2791222f…`, FNV `0x2702b38d`) and adds `TextWindowTable`,
  `text_descriptors_defaults/stage`, `text_window_select` (1E56:0281 save-back + load). Loop
  bridge registers sink on `loop_stage_bld`, drives select/clear/cursor/text_03f5 from events
  (not legacy yield slices), records frame id and per-kind counts; audit APIs `loop_bld_window`,
  `loop_bld_last_frame_id`, `loop_bld_event_count`. BARRACKS test verifies events WINDOW id6,
  CLEAR, FRAME0, exact 133-byte FC opening slice (5×0x0D), id6 geometry `(14,1,25x23)` and
  opening drawn at F9 yield (`ip=0x8C`, menu 0x13) before default menu 0 -> 0x0BA9 HALT_FF;
  synthetic event/save-back/control tests added. Fixture anchor `TABLE_WINDOW_DESCRIPTORS`
  (file `0x2B9B0`, len `0x368`) pinned. **Still open:** FA 9-patch frame pixels
  (0004/01E7/0AE5/275C), WAIT timing/key-read, F5 `1CD3:0004` body, E4 sound driver, FF outer
  `1CD3:0004(0x0E)`, F6/F9 menu/YesNo input callbacks. Docs/wiki synced.

**Session 2026-12-18 (BLD interactive menu/Yes-No/wait input bridge; commit 198262e):**
- **Implemented (`d424fc4` cherry-pick `198262e`):** `1E56:0B5E` highlight menu engine
  (`text_menu_read/draw_bar/begin/step/run`): menu records at `0x90+id*16` (+2 Yoff, +4 width,
  +6 rows, +8 selection, +C colour), `207F:2B87` adapter-2 XOR highlight bar in chunky `g_fb`
  (pixel ^= colour&0x0F over exact cell rectangle; adapter 0/1/3 branches not separate), Up/Down
  wraparound XOR old/new bars, Enter/Space confirm, ESC/other ignored; `1E56:0D1D` normalizer
  (`text_key_normalize`, `text_key_canonical`). `0800:1A13` Yes/No engine (`text_yesno_*`) with
  verified prompt strings from EXE DS:0x3EE/file `0x3A59E` (default Yes) and DS:0x3FE/file
  `0x3A5AE` (default No), length-bounded `text_03f5_len` for embedded 0x00 fg/bg operands,
  Y/y/N/n/Left/Right/Enter/Space semantics, fg save/restore. `BldState.yield_input_arg` captures
  F9 menu id / F6 arg at resumable yields.
- **Loop staging:** `loop_bld_set_interactive`, `loop_bld_input_push/keys/clear/pending`, audit
  pause/menu/yesno/event APIs; default interactive OFF preserves legacy auto-resume F9=0/F6=Yes
  and all 26 FNV pins; interactive mode pauses at BLD_YIELD_INPUT until keys confirm then resumes
  with chosen menu index/answer (callbacks wired in loop). F2/FB WAIT audited; FB consumes queued
  key immediately or pauses one phase then consumes late key or auto-acks empty (documented
  headless simplification; F2 0x32 tick timing audit only). New `selftest_bld_input()` group
  covers menu fields/static menu1 rows8/colour0E, bar XOR/custom record, wrap, prompt pixels/keys,
  synthetic F9/F6/F2/FB, BARRACKS interactive Down->Enter -> target 0x0094 completion + no-key
  pause + legacy FNV pin equality.
- **Gates:** clean make 0 warnings, `--selftest` 12 OK groups, combat_diff 209/209, ai_diff OK,
  full_loop strict OK (10 negative controls), FIXTURE OK, verify_bld_tools OK. Remaining opens:
  FA 9-patch frame pixels (`0004/01E7/0AE5/275C`), F2 tick timing/FB pause-before-ip limitation,
  F5 `1CD3:0004` body, E4 sound driver, FF outer `1CD3:0004(0x0E)`.
- Docs/wiki/memory synced.

**Session 2026-12-18 (BLD FA 9-patch frames + BTBORDER cell page; commit 7e412fc):**
- Verified `1E56:0004/01E7` and `207F:275C`; five `[4FA4]` pointers (file `0x3F154`) map
  frame ids 0/1/2→shape 0x350, id3→0x338, id4→0x320 (12 words each, sentinel `0x00FF`);
  corners/edges exact; `01E7` resets to call's startIdx at sentinel (top/bottom repeat cell 4,
  left/right cell 5, returns 6/8/10/12).
- `BTBORDER.CMP` correction: header format byte `0x01`, original `207F:22F8` row-major uses
  `0x80..0xFF` as *negative/repeat* counts (`neg al; dec bx; test bx,1`), not literals. True
  output 32000 B FNV `0x06efbe26` with only top-left 64×8 px (8 cells) non-zero; old Python
  decoder/FNV `0xb255aaa9` was legacy bug. Added `decode_row_major_22f8` (legacy decoder kept
  for pins) + `border_cells_from_decoded`; embedded verified 8-cell page (256 B, FNV
  `0x014f3f93`, sha `76687e2c…`) in `font.c` (`text_frame_cells`).
- Implemented `font.c/h` `text_frame_shape_offset/shape/shape_run/draw/cell_pixel`;
  `loop.c` `BLD_EV_FRAME` now draws immediately via `text_frame_draw` (invalid ids bounded,
  `last_frame_id` audit preserved); chunky EGA colour index output clipped to 40×25 (adapter
  0/1/3 formats + original no-clip open). Selftest `selftest_text_frame` = **13 OK groups**;
  all existing pins/tests pass; BARRACKS frame0/text order verified.
- Docs updated (file-formats RLE/BTBORDER correction, viewport window/loader, README/PLAN/
  AGENTS/wiki). Gates: clean make, 13 OK groups, combat_diff 209/209, ai_diff OK, full_loop
  strict 0 known-open (10 negative controls), FIXTURE OK, verify_bld_tools OK.

**Session 2026-12-18 (T3 per-site draw ledger + 141 live-shot C resolver routing; commit 3e576ee):**
- **Ledger:** optional `BattleDrawLedger`/`BattleDrawEvent`/`BattleDrawSite` in battle.h/.c
  (`battle_draw_ledger_set/reset/get/site_name`), disabled by default/behavior-neutral; tracks
  raw 0BC0 advances incl. 19F3 rejection draws and 1-based shot index across 1AE8 sites:
  `hitloc`, `kick`, `cluster`, `tohit`, `tail`, `crit_roll`, `crit_die`, `crit_mark`,
  `path_a_pool`, `path_a_confirm`, `rout`, `wrap_scrap`. `battle_fire_shot_replay(...,
  tn_override)` (live Path B row mode; existing APIs unchanged) + selftest `v34_draw_ledger`.
  `round_ledger.py` matches live4 fixture RNG totals exactly: plan 0, round1 83, round2 34,
  round3 2, round4 4, rout 0/1/1/1, wrap 0; per-shot round1 `[4,8,4,13,4,10,6,7,3,12,12]`,
  round3 `[2]`, round4 `[4]` exact. C site breakdown: r1 hitloc28/tohit28/cluster4/crit_roll14/
  crit_die8/crit_mark1 (calls 22/20/4/12/7/1); r2 hitloc7/tohit7/cluster3/crit_roll15/
  crit_die2; r3 path_a_confirm2; r4 path_a_confirm4. **Known-open:** round2 live `[9,12,13]`
  vs C `[8,13,13]` = unmodeled post-shot `0800:48B7` presentation raw draw (closed 2026-12-19:
  modeled at `1AE8:1AD6`, C now `[9,12,13]`, 0 known-open; `0800:48B7` entry calls `207F:0BC0`;
  live extra byte `0x77`, next shot die rejects `&7=7`, totals realign at shot3). 3 negative controls.
- **Live-shot resolver:** `tools/playtest/live_shots_replay.c` + `live_shots_diff.py` route all
  141 `kind=shot` corpus records through C: **120 routed, 18 partial, 3 unroutable, 0 hard
  mismatches**. Routed: C 2D6 sum == recorded tn_roll, hit exact, rng_after exact 125 /
  forward residual 8 / mismatch 0, kick override 4/4, ML damage totals 4/4; non-kick hitloc
  row/link-dependent (111 range-checked only). Partial: no_tn_synthetic 13, dr2b_no_rng 3,
  qless_prev_trip 2; unroutable missing weapon_idx 3. 13 explicit known-open notes initially:
  9 stale SRM2 `weapon_idx=28` metadata (notes resolve SRMissile2 to stats record 0x1D=29
  dmg2 flag2; canonical[28]=LRMissil20), 2 dr2b legacy hitloc_row mismatches (row 4 invalid;
  row3/roll9 gives 0x12 vs recorded 0x13), 2 QLESS previous-trip rng_before records; 6
  negative controls. Resolved later by immutable overlay `shots-v1.normalize.json`
  (`067ad12`): 9 SRM2 canonical idx 29, interval-only torso totals, dr2b/Qless provenance
  kept; result 141/141 accounted, **4 known-open notes (2 dr2b + 2 QLESS), 7 negative
  controls** (corpus unchanged `e76efffb…`).
- **Gates:** clean make, 25 OK groups (updated; originally 13 at this entry), combat_diff
  209/209, ai_diff OK, full_loop strict 0 known-open/10 negative controls, round_ledger
  0 known-open/4 controls, live_shots_diff OK (141/141/4 known-open/7 controls), FIXTURE OK,
  verify_bld_tools OK.
- Remaining opens (updated 2026-12-19 after combat slice `2a577ca`): 3986 setter/clear
  (`0BA4/0C71/0D76`) + 42F6 pre-refresh snapshot + 1E46 marker ring + SRM2 skew pin landed
  v35/v37/v39/v40; E48E room branch modeled v38. Still open: D55E staging/clip identity
  (needs live capture), marker id 0x7C identity / D497/D517 semantics, tail scratch-gate
  attribution, C620 alias writer semantics, room [569A]:0x65B (later resolved M3.2b `3a23991` = URBANMECH), dummy_flag writer, 16AB
  presentation, manual redraw, live hitloc row/link staging absent (4 known-open notes:
  2 dr2b + 2 QLESS), live per-site addresses not separable.

**Session 2026-12-19 (BLD F5 dispatch slice A + FF outer 0x0E; post-shot 48B7 draw; BLD/combat runtime audits):**
- **BLD dispatch slice A landed (`e2dd9c2` cherry-pick `78bb47b`, docs in this commit):** `BldDispatchCb`,
  `BldState.dispatch_cb/ctx`, `BLD_YIELD_DISPATCH`, `BldRoomState` (`story[4][0x7D]`,
  `stored[4]`, reset/story/stored staging APIs), `BldState.w014a` mirror; `bld_dispatch_state`
  implements verified pure-state cases `0x0E` (bD31A = occupied units 1..7), `0x10/0x16`
  (bD31B = unit+0x10 &1/&2), `0x11` (bD31C = occupied story slots 0..3), `0x19/0x1A`
  (D450/D451 flags), `0x1C` (story byte0→D452 + clear story byte0, C620/C664 slots 4..7
  +0xC=8), `0x1D` (signed A..Z count of D452), `0x1F` (bD32B = unit+0x0D), `0x25`
  (w014A=0, C614[0]=FF), `0x2F` (signed C623[0]>5 -=4); state offsets bD31A=0x0E,
  bD31B=0x0F, bD31C=0x10, bD32B=0x1F; jump table file 0x19892 verified 47 entries.
  Default NULL dispatcher keeps 26 pins byte-identical; F5 callback runs after operand
  (nonzero return yields BLD_YIELD_DISPATCH in resumable walks; one-shot treats as continue).
  `loop_bld_set_dispatcher`, `loop_bld_post_ff_dispatches`; loop runs outer 0FDC:0008
  `1CD3:0004(0x0E)` once after BLD_HALT_FF and mirrors w014A to GameState.w014A.
  New selftest group → **14 OK groups** (15 after BldLink below).
- **Slice B implemented (`f8612b9` cherry-pick `df69133`):** F5 dispatch cases `0x02/0x04/0x0A/
  0x24/0x26` + text/display path. `BldEvent` appends `arg2/arg3`; new `BLD_EV_PRINT`
  (arg0=BldPrintSource, arg1=index), `BLD_EV_WINDOW_FG`, `BLD_EV_DRAW_TEXT` (arg0 col, arg1
  row, arg2 fg, arg3 bg); exact verified strings DS:48B3/48DF/48E4/48EE/4C18 and pilot table
  DS:0x1CA 0..10; `bld_format_num16/32` (207F:3BB6/3BD2 signed base-10, INT_MIN-safe, cap);
  `font_draw_00d5` (1F3D:00D5 chunky model, &0x7F, 0x0D newline, 40-col wrap, clipped);
  `BldState.adapter` default 2 synced from `g.w4FBA` (`phase_bld`), `unit_id_counter` default 1,
  `fmt[16]`. Case 0x04 reads contiguous `C614+4+i` (`C618+i`) — audit table had stride error,
  corrected. Pilot ids 11..51 / negative / out-of-range and slot out-of-range are OPEN (C emits
  NULL/0 PRINT); `[4FBE]` wrap counter and game-side D456 management OPEN. Loop bridge
  PRINT/WINDOW_FG/DRAW_TEXT tested; new `selftest_bld_dispatch_b` → **16 OK groups**. Gates
  clean/209/ai/full-loop strict/ledger/live_shots/fixture/bld_tools all green.
- **Slice D audit (read-only, 2026-12-19):** helper contracts decoded: `1543:0CDE` 32-bit decimal editor
  (digits/Enter/Esc/Backspace, 7 digits, no RNG), `1631:1FDF` credits display, `0FDC:13DE`/`15E6`
  hand-me-down armour/weapon dialogs (no RNG), `1431:000A` hospital heal (dice table DS:0x2601,
  1D6 rejection RNG, cap, D335=0x3F; level text table quirk at 25DA/25DE duplicate level3),
  `0800:1A13` Yes/No. Strings/tables: combined DS:0x4E7E far-pointer array (stocks 0..2, armor
  names 3..8, level text 9..13, skill text 14..16, BLD names 17..42), medical text 25E2, weapon
  names 2ED8 (0x11 stride, 33 entries), armor max 4DDB/4DDC, prices 4F26/4F44/4F3E/4F6E, heal dice
  2601. Slice D1 = 05/06/09/0B/0D; D2 = 07/08/18/20. OPEN: 4F26 index origin (entry0; 4F44
  entry10 resolved M4.3b `7c1e262`, entry11+ overlaps 4F6E OPEN) (old pair: entry0
  overlaps far-pointer/adjacent data), menu selection fields [56B6]:0178/0168/0198/01A8/01B8,
  fail +25cr quirk, medical level duplicate, C61E max inference, out-of-range state indices.
  Correction: 0x09 has NO `dec` on idx (docs/archive/godot-track/fn1cd3-diff.md fixed).
- **Room push/pop audit (read-only, 2026-12-19):** `0x21` (`1CD3:1052`→`0FDC:1C9B`, file `0xCE5B`)
  is a pure state copy + unit mask: for i<0x7D backup story[0] `C724`→`3780` and replace `C724`
  with static LOCUST template `2965:02F0` (file `0x2B570`, 0x7D bytes, `+0x7B=0`, name
  `"LOCUST         "`; template table 8 records at `0x2B570..0x2B85E`); for slot 1..7 set
  `unit[slot].+0xC=3` (`C620`) and `unit[slot-1].+0xC=3` (`C60F`) → all 8 slots +0xC=3,
  backup `3FE9[slot]=unit[slot].byte0`, clear `unit[slot].byte0=0xFF` (slot0 byte0 untouched);
  `E48E=1` (2A0F:0E48E). No args/UI/RNG. `0x22` (`1CD3:105A`→`0FDC:1A26`, file `0xCBE6`):
  saves `story[i].+0x79/+0x7A` → `430E/3FFA` for i<4; clears window, prints `DS:0x17A5`
  "Which 'Mech will you take into combat?\r" (file `0x3B955`), calls `1467:0B98` party-mech
  menu (builds candidate list from state[0x18] D324: stored non-FF else story non-FF; stores
  selection in word `2A0F:0068`; menu id 0x17); backups story[0]→3780, copies
  `story[cur_story]`→story[0], sets `story[0][0]=D452[cur_story]`; same slot1..7 +0xC=3/
  3FE9 backup/0xFF clear; `C79D=0` (story0 +0x79), `C79E=0xFF` (+0x7A), `E48E=0`.
  Correction: no `C794` access; 0x22 is save/load not restore; backup is write-only here;
  companion restore `0FDC:1B41` (case 0x23) branches on E48E and restores story/units.
  Correction to AGENTS: true Reko `0FDC` base is `0xB1C0` (`0FDC:0008` file `0xB1C8`), not
  `0x4E0B`/0x4E13 (same-prologue different function).
  New fields proposed: `BldRoomState.story_backup[0x7D]`, saved_primary/secondary[4],
  `unit_backup[8]`, `cur_story` u16, `room_active` u16 (E48E in 2A0F segment, file 0x3A1AE);
  static LOCUST template bytes file 0x2B570; cases 0x21/0x22 no RNG; ARENA.BLD only
  (0x22 payload 0x199; 0x21 0x6A0 before 0x23). OPEN: D324 meaning, template runtime
  mutability, cur_story bounds (original 8 slots unchecked), game intent.
- **Combat audit slice landed (`2575632` cherry-pick `2a577ca`):** battle.c/h, combat.c/h only;
  ASM verified 1AE8 base 0x16280 (1AD6+base=0x17D56). `battle_apply_damage_loop` sets
  `flag_3986` on exact-consume loc 0x1C/0x21 (`1AE8:0BA4` file 0x16E24/store 0x16E28) and
  overkill old!=0 (`1AE8:0C71` 0x16EF1/0x16EF5, `[bp-0x7C]-=[bp-0x52]` zeroed); clear at
  `1AE8:0D76` point (file 0x17019 after 0D39/0D6E before stage advance; `battle_present_post_shot`);
  kill clear preserved (0EC0:0B28). `battle_present_shot` snapshots `42F6[target]` before
  `0E4B` and gates `1AD6` on stale value (v35 stale no-draw vs pre-visible control draw).
  `combat_text_to_stats[0x1C]=0x1D` + full 33-entry skew pin (`{0x0F..0x16,0x1C}→+1` else
  identity; no gameplay caller). `1E46` marker epilogue: `battle_marker_append` mirrors
  `D457/D497/D4D7/D517/D557` in BattleState `marker_d457/d497/d4d7/d517/marker_d557`;
  Path A dx=0xFFFF, Path B dy=0xFFFF, `&0xF7F`/`&0xF07F` normalization, roll5..9 no-op;
  selftests v39 (0BA4/0C71/0D76 vectors) + v40 (marker ring/normalization/no-op/wrap),
  v35/v37 updated. Gates clean/25 OK data+no-data/209/ai/full-loop strict/ledger/live_shots
  (4 notes,7 controls)/fixture/bld_tools all green. OPEN: marker id 0x7C identity, D497/D517
  tier semantics, tail scratch-gate attribution, C620 alias, D55E staging, no-target/193B
  guards, room 0x65B (later resolved M3.2b `3a23991` = URBANMECH), E484, dummy_flag writer. Docs contest §3.9b/t3/WIP/wiki/memory synced.
- **Combat executor/presentation audit (read-only, 2026-12-19):** baseline full_loop strict green.
  **3986 writers verified (4 sites):** `1AE8:0BA4` (EXE 0x16E24/store 0x16E28) exact-consumption
  loc `[bp-0x60]==0x1C||0x21` after `[bp-0x7C]==C724[loc]`; `1AE8:0C71` (0x16EF1/0x16EF5)
  overkill old `[bp-0x52]!=0`, `[bp-0x7C]-=[bp-0x52]`, location zeroed, loc 0x1C/0x21;
  `1AE8:0D76` (0x17015/0x17019) unconditional clear after post-shot draws before stage advance
  (missing in C); `1543:0B1A` (0x11358) kill cleanup 4586=3986=0 (modeled). Shared segment
  `[5648]/[556C]/[5676]`=0x2892 (DS file 0x3F7F8/0x3F71C/0x3F826). C models consumer
  `battle_present_post_shot` + kill clear only (0BA4/0C71 setter + 0D76 clear unmodeled —
  fix in flight wave19-combat-0ba4). White-box vectors in docs/combat-system §3.9b.
  **42F6 order verified:** only writer `0800:0E4B`; in `fn1AE8_12C7` gate `1A25` (EXE 0x17CAC)
  reads `42F6[target]` before refresh `1A8D` (0x17D0D); `1AD6` draw (0x17D56) gated only by
  `[bp-0x24]`; C `battle_present_shot` currently uses fresh visible (fix in flight: snapshot
  before 0E4B); live4 has no discriminating shot; vector proven (stale0->post1 fresh draws1
  snapshot 0). D55E staging stays OPEN (read only for clip identity 1AE8:1623/1639 EXE
  0x178AA/0x178C0; no fixture field; needs live capture at 1A25/1AD6 with party energy shot +
  non-zero D55E[firer]). **Tail 1E46 verified deterministic:** EXE 0x180C6 one 19DD 2D6 then
  roll5..9 no-op else `183B:27C9(0x7C,x,y)` at 0x18127 with unit coords + deltas
  `{0,0xFFFF}`/`{0xFFFF,0}` (x&=0xF7F, y&=0xF07F), no extra RNG; marker write only; needs
  marker arrays D457/D4D7/D517/D497/D557. **No-target wrap docs were wrong:** EXE 0x11C89
  `83 7e fe ff` is `cmp word [bp-2],0xFFFF` (sign-extended imm8 ff), not 0x00FF; wrap happens
  when no candidate found; C already matches; original re-wraps unbounded past 0x17 (scan
  0x14..0x1B slots20-27 and can hang), C limits 2 phases (keep guard); docs corrected.
  **193B past-array-end:** `[55D8]:0x40B4` ends 0x42F4 immediately followed by `[567E]:0x42F6`
  visibility same segment 0x2892; slot23 abuts, 14th pair unreachable (MP flat 6); C guard
  equivalent for reachable states; unbounded overrun OPEN no live. **SRM2 text-index
  contradiction:** `combat.c` comment/pin `combat_text_to_stats[0x1C]==0x1C` stale 2026-12-11
  text superseded 2026-12-12; canonical is 0x1C→stats 0x1D (record 0x1C=LRM20 dmg1 flag8;
  SRMissile2=29/0x1D; live BP-0x48=0x1D); fix in flight (pin only, no gameplay caller).
  **Static:** C614+0x0C==C620 alias proven (unifying fields semantics open). Must NOT change
  without live capture: D55E staging/clip identity, [569A]:0x65B segment (later resolved M3.2b `3a23991`), C620 alias writer
  semantics, unbounded 193B/no-target rewrap, E484 0x1F/0x20 continuation. Next combat slices
  ranked: 42F6 snapshot (1), 0BA4+0D76 (2), 1E46 marker (3), dummy_flag/E484 writer (4), SRM2
  pin (5), no-target/193B extension (6, keep guards docs only). Combat builder wave19-combat-0ba4
  implementing 1-3+SRM2; docs §3.9b + wiki synced.
- **BLD world/loop F4 landed (`089038c` cherry-pick `46d0488`):** loop.h/c + main.c only
  (+724/-6); 27 OK groups. APIs: `loop_world_load/unload/map`, `loop_world_set_unit/unit/
  trigger/reset_trigger`, `loop_world_prompt_pending/slot/answer`, `loop_world_step`
  (`LoopWorldStep`), `loop_world_enter_slot/enter_name`, `loop_world_bld_active`,
  `loop_dispatch_key`; CLI `--world MAP1` (starts loop with map staged; phase_render
  remains heartbeat). Verified: one staged unit trigger tentative=unit+pending delta, Y
  exact, X exact/±1, slots 0..0xB first wins, D55C latch, 0x406A gate; slot map→26-name
  table; `0800:1A13` Yes/No prompt via text_yesno with EXE DS:0x430 lead + MTP building
  name + `?` (call order inferred OPEN); prompt halts step; Yes enters BLD with
  interactive ON + game RNG link + bld_dispatch_state + headless number callback; latch
  stays set after entry; BLD terminal restore preserves unit/cursor, clears latch HARNESS,
  sets w014A=1; BLD-active keys all to loop_bld_input_push. HARNESS: one unit vs 24,
  1-word arrow step bounds-only, prompt window0/geometry inferred, latch re-arm/restore
  sites OPEN. OPEN: exact 207F:158C/163B/16E3/17C5 step/scroll/wrap, formation beyond
  unit0, tile passability/deep-water, save loading, original latch-clear/exit restore,
  world tile rendering + ordinary building entry scene clip (2026-12-27e); endgame 135D room art/ANM wiring. Tests `selftest_bld_world_loop` (group27):
  Citadel slot1 N→Y run HALT_FF text FNV 6E147638 (217B) trace D8E087D7 (405B) events
  1 1 1 1 0 0 0 1 0 0 0 0 0; Training slot0 run FNV 067A63DD (1031B) trace BC4B4FC0 (2289B)
  events 8 4 6 2 0 4 2 1 0 0 0 0 7; Y-exact reject/X-exact/latched/MAP5 REPAIR prompt/
  direct slots 0x12,22/unload/key routing; 26 BLD pins unchanged. Also fixed pre-existing
  4-byte LeakSanitizer issue in F3b synthetic-map test; state.h w014A comment corrected.
  Gates clean/27 OK data+no-data (22 skips)/209/ai/full-loop strict/ledger/live_shots
  (4 notes,7 controls)/fixture/bld_tools green. Docs map-bld-triggers/bld-bytecode/WIP/
  README/PLAN/AGENTS/wiki/memory synced.
- **BLD delegated UI/RNG audit (read-only, 2026-12-19):** anchors verified by signature
  (`1543` base 0x10830, `207F` 0x1BBEA, `11B8` 0xCF80, `0FDC` 0xB1C0, `0800` 0x3400,
  `183B` 0x137B0, `135D` 0xE9D0). **Immediate small slices (all implemented `cb0b264`):**
  (1) menu_sel→TextWindowTable reverse sync (original writes +8 directly `1CD3:0B46-0B5C`;
  landed `text_menu_set_selection` + call in `bld_menu_cells_in`; +2 top sync OPEN);
  (2) `11B8:1441` draw ledger: M4.2a later corrected to **0/5/10/7** (value 3 loops
  bx=4..0x34 step 8 `cmp 0x3C`; earlier 0/5/10/5 was wrong); landed `bld_disp_arena_1441`
  draws + M4.2a `[54EC]` staging writes; sprite ids open;
  (3) `0800:2DA8` state subset (gate `[0150]=0x55`/0x21 when signed first arg **v==0x0E**
  — not cell; `D346`; optional 0x0B gfx; if `[014C]==0` 8 RNG draws for pos_rec/pos_save/
  397C/40AA; file 0x61A8; landed with `w014c` gate/arrays, graphics body OPEN);
  (4) `1543:0CDE` editor fully decoded (file 0x1150E; resets buf "0"; fg 2/1 adapter0→0F;
  digits len<7 leading-zero left-shift; ESC resets "0"; backspace; Enter returns u32 DX:AX
  multiply-add; no prompt own; erase geometry runtime pointers OPEN; landed internal
  `bld_number_edit` with BldLink/staged keys; BldNumberCb stays override). **Larger:** `11B8:104E` prefix fully
  decoded (file 0xDFCE; COMMANDO template 0x2B6E7; cursor 0x0A69/0x805E; C625=D456++;
  rec1 attrs+DS:1E7A 01 03 02 04 04 01 00; first D452==FF else slot4 story4; story[slot]
  template+[0]=FF/[0x79]=1; D452[slot]=0x43; D55E[slot]=0x92; clear story4..7/unit8..15/
  24 slots; RNG x/y/bound + 3+9*count per unit + rejection + variable `183B:000A(0xFFFF)`
  live-only; roster audit below: capacities 16/8/>=21 vs active bounds 8/4/4; W1 landed
  `2722d41`; no fitting 183B draws/slot4).
  **Arena ids:** `0629(8)`→`07F7` = `0D49(0x81,0)` 8 RNG sites variable + `183B:000A(2)`
  variable + force render (live-only); `11B8:137F` 1 draw&3 + constant sprite writes;
  `207F:104E`/`1DA8`/`1543:0C72` no RNG graphics/window copies; `0800:2DA8` state subset;
  `1543:0C72` 0x26-byte copy. **Outer `0FDC:0008` cleanup:** unconditional 1E56:0281(4)/
  0388/0281(3)/0800:4CAC(1); slot 0x14 && D342!=0 also D118[i*0x10]=0 + 135D:0004 state
  subset (story[0..3][0]→[54FC]:3248[i], story[0..3][0]=FF, units[i][+0xC]=0, cursor
  0xC06/0xC07E); landed `645efcf`/`7234fbc` (see above; endgame 135D room presentation rest + 4CAC body/
  D118/3248 identities OPEN). **T3 111 hitloc:** capture profile
  added to t3-differential (target_slot, 396C, 45B6, dir, ax_hitloc_roll, weapon_idx;
  breakpoint 0x14FC6/1465:0971 file 0x16BF1). Docs bld-bytecode/viewport/story-system/
  t3-differential + code comments corrected; wiki/memory synced. Next BLD small-slice
  builder after F4: menu reverse sync + 1441 ledger + 2DA8 state + 0CDE editor — implemented
  `cb0b264` (29 OK).
- **C6a save container landed (`2b92123` cherry-pick `8216daa`):** new `savegame.c/.h` +
  main.c/Makefile/CMakeLists. Constants SAVEGAME_VERSION 0x0C/BODY 0x0F44/TOTAL 0x0F49/DS
  base 0xC614/end 0xD557 + anchor DS offsets; `SaveGame {version, body[0xF44], cursor_x,
  cursor_y}`; `savegame_parse` (reject NULL/len!=0x0F49/version!=0x0C; LE cursors; out
  untouched on failure), `savegame_write` (0x0F49 or 0 on NULL/short cap), `savegame_byte`
  + accessors `savegame_credits`, `savegame_holdings`, `savegame_unit_record`,
  `savegame_story_slot`, `savegame_visibility`, `savegame_state_block`,
  `savegame_shared_table_row`, `savegame_marker_array` (bounds-checked; body_index =
  DS−0xC614, file=1+body_index). New selftest group 28 `selftest_savegame` (28 OK groups):
  synthetic vector parse/write byte-exact + NULL/len/version/short-cap rejects; accessor
  anchors/bounds incl write→parse roundtrip; file-backed `original/saves/GAME1..6`
  parse→write→memcmp 3913/3913 identical + GAME5 credits 57, holdings {0,13326,0}, cursor
  0x0215/0xC035, story0 CHAMELEON; loud per-file skips when data absent. Gates clean/28 OK
  data and no-data (28 skips no-data)/209/ai/full-loop strict/ledger/live_shots(4 notes,
  7 controls)/fixture/bld_tools green. OPEN full body map D40C..D44F/D50x..D557,
  load→save-without-play identity, [0x3092] vs live segment relocation, D390 row layout.
  **Updated 2026-12-22 (M1.4 b51a305):** live GAME1..6 load→capture/write identity and
  `BldPosRec` row-field mapping landed; row tails remain opaque; visibility mapped M5.3d
  (`BldState.visibility[2048]`), D118/D138 open;
  action-menu Save/Load wiring later closed M5.3a `b467e49`.
  Docs memory-map/file-formats/WIP/README/PLAN/AGENTS/wiki/memory synced.
- **BLD UI small slice landed (`5daac0e` cherry-pick `cb0b264`):** bld.c/.h, font.c/.h,
  loop.c, main.c (+546/-45). (1) public `int text_menu_set_selection(TextWindowTable*,
  u16 menu_id, u16 sel)` writes menu record +8 (`tw_menu_store_sel` delegates); `bld_menu_cells_in`
  syncs menu 0x17 rows + selection before `1E56:0B5E` (record +2 top sync OPEN). Tests:
  record sel 2/menu_sel 0/rows 5 -> begin 0, negative no-sync control 2, bounds/NULL, paused
  loop selection 2. (2) `11B8:1441` draw ledger verified **0/5/10/7** for `arena_render_10`
  0/1/2/3 (value 2 loops 4+6; value 3 loops bx=4..0x34 step 8 = 7 draws; M4.2a correction
  from 0/5/10/5) taken via `bld_rng_draw` in case 0x23 normal path before `BLD_UI_11B8_1441`;
  sprite-id writes presentation open; arena selftest M4.2a value 3 total 9 draws (48B7 1 +
  137F 1 + 1441 7), new ledger test asserts
  2+{0,5,10,5} total draws/calls. (3) `0800:2DA8` state subset (asm 5591-6054): `w0150=0x55`
  (`0x21` when signed first arg v==0x0E; **correction: compares v `[bp+8]`, not cell**),
  `state[0x3A]` D346 0/1; if `w014c==0` eight raw draws writing pos_rec[i].b9=1,
  b8=(d&7)<<4|cell_lookup[d&7], x/y/w4/w6 from pos_x/y_table[cell], pos_save_x/y,
  pos_397c=0xFF, pos_40aa=0x10; signed v>0x0A clears b9/x/y pos_save (D390/D392 kept);
  v=0x80 signed negative keeps; host tables OPEN, graphics/presentation body OPEN. New
  BldState fields `w014c[2]`, `w0150`, `pos_397c[8]`, `pos_40aa[8]`, `pos_cell_lookup[8]`,
  `pos_x_table[256]`, `pos_y_table[256]` (`BLD_POS_TABLE_N`; snapshot extended); `w014c`
  default 0 (only 1 inside 0800:3D40 at 0800:7306, cleared 0800:7559). Tests: 8 draws
  (10 total with prefix), gate w014c=1 0 loop draws/2 total mode writes still run, v=0x0E
  mode, v>0A clear, v=0x80 keep. (4) `1543:0CDE` numeric editor fully decoded and internal
  in bld.c `bld_number_edit` used by cases 0x07/0x08 when `number_cb==NULL` (`BldNumberCb`
  stays override): "0" buffer, Enter 0x0D accepts, digits while len<7 leading-zero
  left-shift, ESC resets "0", Backspace truncates (len!=0), others ignored, u32 multiply-add;
  keys via BldLink same source as 1F3D:0259 (`key_read`, or `key_buffer_read` scripted), dry/no
  source returns 0 without blocking (256-key guard), emits WINDOW_FG 2 (adapter0 1) on entry
  and 0x0F on accept; buffer print/erase rectangle 1F3D:01FB geometry OPEN. Tests vectors
  '4','2',Enter->42; '0','0','5',Enter->5; 7 digits + 8th ignored->1234567; '0',BS,Enter->0;
  '9',ESC,'7',Enter->7; 'A','5',Enter->5; fg 2->0F and adapter0 1->0F; dry/no-source/scripted
  buffer cases. New `selftest_bld_ui_small` group **29** (data; no-data green 22 skips); all
  26 BLD replay pins unchanged; arena value 3 draw pin 2->7 (verified). ASan/UBSan clean.
  Gates clean/29 OK data+no-data/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/
  fixture/bld_tools green. Docs bld-bytecode/story-system/viewport/WIP/README/PLAN/AGENTS/
  wiki/memory synced.
- **L-AI-1 `phase_combat` AI plan landed (`c643341` cherry-pick `42681e1`):** loop.h/c,
  battle.h/c, main.c (+410/-35). `LoopCombatPlan` (default `LOOP_COMBAT_PLAN_SCRIPTED`,
  optional `LOOP_COMBAT_PLAN_AI`), `loop_set_combat_plan`/`loop_combat_plan`,
  `loop_stage_combat_positions(party[4],enemy[4])`, `loop_stage_combat_records(16x0x11)`,
  audit `loop_combat_start/last/rounds/shots`; `battle_coord_step` (0800:191B) made public.
  `phase_combat`: scripted path unchanged byte-identical legacy orders/`battle_run_round`;
  AI path stages positions/records then per round `battle_run_round_ai` +
  `battle_post_round_rout` under rounds<64 / `combat_active` / side-alive;
  `b.credits=g.credits` before, `g.credits=b.credits` after `battle_wrap_up` (A7 scrap);
  `loop_run` order now timer->combat->economy to match `0800:0287..02B5` (183B:000A before
  economy 0800:02FE). Verified formation tables DS:3A16/3A1E/3A26/3A2A file 0x3DBC6
  (fixture `DS_3A16_formation_deltas`, sha `11edf046…`): signed party dx
  [0,0,0,1,-1,1,-1,1], party dy [0,-1,1,0,0,-1,1,1], enemy dx [0,0,3,-3], enemy dy
  [-2,4,1,1], applied around saved cursor via packed 191B stepping. HARNESS: plan/staging
  APIs, 64-round cap, side-alive termination, explicit positions, original position arrays
  0x55D2/55D6/55E0 OPEN. **L-AI-2 audit correction (fixed `558a5ad`):** original formation
  mapping verified 3A26/2A -> story slots 0..3 -> units 0..3 and 3A16/1E -> C614 records
  0..7 -> units 4..11; enemy 12..15 from spawner. Formation-default pin re-derived in L-AI-2
  to story0 cursor+(0,-2)=0xC033 / enemy cursor HARNESS. New
  `selftest_loop_combat_ai` group **30** (data + no-data green with loud skips; all 26 BLD
  pins and 29 prior groups unchanged): default SCRIPTED cap64/no RNG/no credit change/
  positions ignored; AI explicit positions weak enemy/LargeLaser/record1 Tech5 seed 08 C6
  1C -> 6 rounds/6 shots/RNG 472F07/credits 694, seed 09 C6 1C -> 5 rounds/5 shots/RNG
  D7E421/credits 641, twin deterministic; formation defaults party0=0x0215/0xC035
  enemy12=0x0215/0xC033; AI 64-round cap. Audit probe expected seed8 1 round/7 shots/
  f88978, seed9 2/9/fafa06 with no recorded setup; did not reproduce under derived staging
  and is NOT fitted (mismatch OPEN). Remaining OPEN (at L-AI-1; L-AI-2/L-AI-3a landed):
  L-AI-3b death prompt/restart/04F9/swap, C1 enemy spawner 0DAB:0D3D, traitor D330/cleanup implemented 6f74ce4,
  (audit above), loop rout reachability needs enemy infantry. ASan/UBSan clean; gates clean 0 warnings/30 OK
  data+no-data/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/
  bld_tools green. Docs combat-system §20.3b/WIP/README/PLAN/AGENTS/fixture manifest/wiki/
  memory synced.
- **L-AI-2 map/props staging audit (read-only, 2026-12-19):** Verified original normal
  (arg0) `183B:000A` loads **no map segment**; `1DE9` is already live. It copies 3×3 block-code
  window `[55D0]:7A4..7AC`, clears `32AE`/`3920`/`4004`/`4036`, places units; spawner
  `0DAB:0D3D` (`UNBTECH_0DAB.c:993-996`) and `183B:28DB` (`asm:4554-4565`) call
  `207F:1314(A44B,A44D)` + `207F:1DF8`; arg==2 adds `1314/18EF/0800:0E4B/1F3D:06C3`
  (`183B.asm:517-530`); `3750` is written later by `0E4B`, not initialized by `000A`. Tracked
  map segments: `segment[0x101D..0x141D] == MAP5.MTP[0x21D..0x61D]` 1024/1024 and
  `segment[0x141D..0x201D] == MAP1.MTP[0x61D..0x121D]` 3072/3072 raw MTP tile bytes (stale
  previous-map remainder). **C gaps:** `phase_combat` does not copy `g.cursor_x/y` into
  `b.cursor_x/y`; no map staged (`battle_init` open map len=0x800/gate1/props0 → 1BFE always
  clear, 193B cost1); `BattleTileMap` lacks `[09EF]=xt`/`[09F1]=yt*24` fields (1DF8 writes
  them; verified `UNBTECH_207F.c:2631-2643`; current `battle_map_update_base` sets base only);
  formation mapping mismatch (original 3A26/2A→slots0..3, 3A16/1E→C614 records0..7 slots
  4..11; C reversed/wrong); `3750` initial fidelity OPEN. Source: `WorldMap` decoded tiles /
  `GameState` / `SaveGame` visibility cannot reconstruct raw `1DE9`; needs host-staged
  `LoopCombatMap` (`segment[0x3000]`, `segment_len`, `window_len` live 0x800, `gate` live 0x55
  provenance OPEN) copied to `b.map.raw/raw_len/props/len/gate`, cursor from `g.cursor_x/y`,
  base left to 1DF8 callers, explicit enemy positions until C1 spawner. Proposed selftest
  vectors: unstaged control, staged copy/props/gate/cursor, 1DF8 col/row_off (0x0215/0xC035 →
  base 0x64 col4 row_off0x60; 0x1A/0x0C → base0xC7 col7 row_off0xC0), 1314 rebuild,
  save-backed GAME5 staging (cursor 0x0215/0xC035, credits 57, story0 0x43, unit0[0] 0), map
  consulted by AI (twin identical; derived pins not fitted). **Follow-ups:** L-AI-3 party-wipe/
  game-over + story/unit writeback (`183B:0CA1` traitor cleanup C614[sel]=FF/4072=0/D333=0/D330=0x7F,
  `183B:1251` 0DAB:094B+D335=0; party-wipe reset decode OPEN); C1 spawner `0DAB:0D3D` decoded
  structure; templates static exact, C1a library landed above a12fb6d/group 39; C1b/28DB later
  landed M3.1 `b74b749`. Docs
  combat-system §20.3b/§20.3c/WIP/wiki synced; implemented `f8204a3`/`558a5ad` (see above).
- **BLD outer `0FDC:0008` cleanup landed (`645efcf` cherry-pick `7234fbc`):** bld.c/.h,
  loop.c/.h, main.c (+489/-2). Verified bytes: epilogue `0FDC:015D..01BB` (file `0xB31D`):
  `1E56:0281(4)` call 0161, `1E56:0388` 0169, `1E56:0281(3)` 0172, `0800:4CAC(1)` 017E,
  slot `[bp+6]` cmp `0x14` 0186, D342 (`state[0x36]`) cmp 0 0190, D118 loop 019D
  (`bx=i<<4`, clears byte 0 of each of 8 records), `lcall 135D:0004` 01B7 (file 0xE9D4):
  story i<4 stride 0x7D saves `story[i][0]` to `story_saved_3248`/`[54FC]:3248` then
  `story[i][0]=FF`; units i<8 stride 0x11 `+0xC=0`; cursor 0xC06/0xC07E. Post-FF
  `1CD3:0004(0x0E)` at `0FDC:00C9` confirmed. APIs: `bld_set_entry_index`,
  `bld_outer_cleanup`; BldState fields `d118[8][0x10]`, `story_saved_3248[4]`,
  `entry_index`, `outer_ui_id/arg`, `outer_135d_calls` (BldSnap extended); loop
  `LoopBldOuterKind`/`LoopBldOuterStep`, `loop_bld_outer_ledger`, `loop_bld_outer_runs`,
  `loop_bld_set_entry_index`, `loop_bld_entry_index`. HARNESS timing: epilogue runs on the
  first `phase_bld` call AFTER terminal FF (same deferred boundary as world restore;
  synchronous epilogue broke exactly one existing pin `text: barracks final id6 window`;
  deferral keeps all prior pins). Window steps applied directly to bridge
  TextWindowTable/window (no synthetic BLD_EV counters); `0800:4CAC(1)` recorded as
  `BLD_UI_0800_4CAC` arg 1 in `outer_ui_id/arg` (body later landed M4.2a `2a8b323`: `world_panel_draw(clear=arg)`). Slot index set automatically by
  `loop_enter_bld_slot/name` from resolved name index; `loop_stage_bld` leaves unset (no
  conditional branch). New `selftest_bld_outer` group **31** (data+no-data green with loud
  skips; 30 prior groups and 26 BLD pins unchanged): ledger order/args, window3
  selected+cleared, D118 byte0 cleared/rest preserved, 3248 saved, story FF, unit `+0xC=0`,
  cursor, UI request, bridge counters untouched, once-per-session; negatives entry 0x13,
  D342=0, unset entry, staging bounds, ENTRANCE->0x14 (loud skip without data), d118
  snapshot false-HALT guard. Remaining OPEN: `135D:0004` graphics/presentation rest
  (207F:00D1 etc, 0800:2DA8(4,0x0E), 4FBC, 135D:0AB6, `+0xC=8` tail, recursive
  `0FDC:0008(0x17)`), `0800:4CAC(1)` body, D118 record identity, `[54FC]:3248` table
  identity. Gates clean 0 warnings/31 OK data+no-data/ASan+UBSan clean/209/ai/full-loop
  strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green. Docs
  bld-bytecode/story-system/WIP/README/PLAN/AGENTS/wiki/memory synced.
- **L-AI-2 map/props staging landed (`f8204a3` cherry-pick `558a5ad`):** loop.c/.h,
  battle.c/.h, main.c (+383/-32). `BattleTileMap.col`/`row_off` + `battle_map_update_base`
  writes all `207F:1DF8` words (col=xt, row_off=yt*0x18, base=col+row_off; verified
  UNBTECH_207F.c:2631-2643); `LoopCombatMap {segment[0x3000],segment_len,window_len,gate}` +
  `loop_stage_combat_map` (NULL clears; lengths clamped) HARNESS copies into
  `b.map.raw/raw_len/props/len/gate`, base left 0 (arg-0 183B:000A does not call
  1314/1DF8; spawner/28DB/1BFE do); `phase_combat` copies `g.cursor_x/y` -> `b.cursor_x/y`;
  no map keeps open-map default (raw_len 0/len0x800/gate1/props0). Formation mapping fixed:
  `3A26/2A` 4-entry -> story0..3/units0..3; `3A16/1E` 8-entry -> C614 records0..7 (+0xC>=8)
  -> slots4..11 (positions mirrored; C units4..11 never alive from records, targeting
  unaffected); enemy 12..15 default cursor HARNESS until C1 spawner. Formation-default v41 pin
  re-derived story0=0x0215/0xC033 (cursor+(0,-2)), enemy12=0xC035; explicit positions unchanged.
  New `selftest_loop_combat_map` group **32** (v42; data+no-data green; 31 prior groups/26 BLD
  pins unchanged): 1DF8 vectors 0x0215/0xC035 -> base0x64/col4/row_off0x60 and 0x1A/0x0C ->
  0xC7/7/0xC0; unstaged open-map control + cursor copy + L-AI-1 pins 6/6/472F07/694 and seed9
  5/5/D7E421/641; staged synthetic 0x3000 segment copy/props/len/gate + 1314 rebuild proof;
  synthetic blocked map derived pins 64 rounds/0 shots/RNG 08C61C/500cr + twin; formation
  story/record mapping; save-backed GAME5 staging via savegame_parse (cursor 0x0215/0xC035,
  credits 57, story0 0x43, unit0[0] 0; loud skip without data). HARNESS: map staging, base 0,
  enemy cursor default, 64 cap. OPEN: gate 0x55 provenance, C units4..11 not alive/targeting
  unaffected, 0x55D2/55D6/55E0 identities, 3750 initial fidelity, C1 spawner, L-AI-3. Gates
  clean 0 warnings/32 OK data+no-data/ASan+UBSan clean/209/ai/full-loop strict/ledger/
  live_shots(4 notes,7 controls)/fixture/bld_tools green. Docs combat-system §20.3b/§20.3c/
  WIP/README/PLAN/AGENTS/wiki/memory synced.
- **BLD roster W1 capacity/active split landed (`fa77a02` cherry-pick `2722d41`):** bld.h/.c
  + main.c (+550/-212). Constants: capacities `BLD_UNIT_CAP 16`, `BLD_STORY_CAP 8`,
  `BLD_D55E_CAP 24`; active `BLD_ACTIVE_UNITS 8`, `BLD_ACTIVE_STORY 4`, `BLD_ACTIVE_D55E 4`.
  Capacity sites (`units/d55e`, `BldRoomState.story`, BldSnap copies, `bld_units_clear`,
  `bld_unit_set/load/record/byte/mut`, `bld_room_reset`/story accessors, snap storage) use
  CAP; active interpreter loops (ED `bld_unit_match` 8; outer 135D story4/units8; room
  push/pop/1B41 8; party menu/story loops 4; room pop saved 4; arena 8/4; cases
  0x11/0x1C/0x1D/0x2E story4; 0x1B/0x2E d55e4; hospital/equip/talk/picker/count/heal 8)
  use ACTIVE. Kept active-only: `stored[4]` (D452[4]=D456, D452[5..7]=D457[0..2] aliases
  not widened), `saved_primary/secondary[4]`, `unit_backup[8]`, `story_saved_3248[4]`,
  `BLD_POS_RECS 8`. Tests: BldSnap/H2Snap room compare converted field-wise; existing
  boundary tests updated to capacity (ED 15/16, room story 8, stored 4, armour slot OOB
  8->16); new `selftest_bld_roster_w1` group **33** (33 OK data+no-data; 32 prior groups/26
  replay pins unchanged): defaults/clears over 16/8/24, accessor bounds unit15/16 story7/8
  d55e23/24, active-loop proofs (ED skips storage slot8 but sees slot7; 0x1C writes only 8
  `+0xC`; 0x1B writes only 4 D55E; party menu 4 of 8; count/picker 8), loop snapshot covers
  unit15/story7/d55e23. Gates clean 0 warnings/33 OK data+no-data/ASan+UBSan+LSan clean/209/
  ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green. Docs
  bld-bytecode/memory-map/story-system/WIP/README/PLAN/AGENTS/wiki/memory synced. Next:
  11B8:104E prefix+generation (landed `1b08411` above; tail `BLD_UI_183B_000A`, no fitted 183B draws).
- **11B8:104E prefix+party generation landed (`62dfee8` cherry-pick `1b08411`):** bld.c/.h
  + main.c (+518/-56). `bld_disp_104e` replaces case 0x1E delegation; verified ASM
  104E..136D file 0xDFCE: cursor A44B=0x0A69/A44D=0x805E; C625=old D456 then D456++;
  record1 `[1]=0C,[2]=09,[3]=08,[4..9]=DS:1E7A[0..5] (01 03 02 04 04 01, file 0x3C02A),
  [B]=07,[C]=08,[D..E]=0,[F]=0x78,[10]=0`, +0xA untouched; D563=d55e[5]=0; slot=first
  i<4 D452==FF else 4; COMMANDO template 2965:0x467 file 0x2B6E7 0x7D bytes (raw FNV
  0x4e9cf173 -> `0x5248ffee` after story[0]=FF/[0x79]=1) into story[slot]; D452[slot]=0x43
  (slot4 alias D456=0x43 overwrites post-inc), D55E[slot]=0x92; D390[0..7].x/y=4024/4056;
  clear story[4..7][0]=FF and units[8..15][0]=FF; 24-slot 393C=0/406A=0/4036=FFFF/4004=FFFF;
  4074=4072=1,3999=3998=0. RNG via bld_rng_draw: 3 base draws (xbase=(d&1)+0xA72,
  ybase=(d&1)+0x805D, bound=(d&3)+0xA), per i=8..bound-1: unit byte0=0,+0xC=8,
  D55E[8+i]=0xFE,40A2[i]=0x1C, stream pair 0x2E0/0x2FE8, 3928/3974[i]=6,407A[i]=1,
  4014/4046=DS:1E7A/1E82[i]+base; 6 &1 draws record +4..+9; bld_disp_d6 2D6 (same 19F3
  rejection) -> C615/C623=10*C615; 1 %8 draw -> C61F. New BldState `BLD_SPAWN_N 24`,
  pos_4036/pos_406a arrays (arena reads entry0), pos_393c/4004/407a/4014/4046,
  stream_0216[24][2], pos_40a2/3928/3974, pos_4074/4072/3999/3998; BldSnap extended.
  Append-only `BLD_UI_183B_000A` emitted arg 0xFFFF for tail push 0xFFFF/lcall 183B:000A
  file 0xE2ED with **no tail RNG/state**; `BLD_UI_11B8_104E` retained in enum but no longer
  emitted. New `selftest_bld_104e` group **34** (34 OK data+no-data; 33 prior groups/26 BLD
  pins unchanged): 23-draw staged sequence incl 1D6 rejections, max bound 0xD -> 48 draws/5
  units, record1 image, template FNV, slot0/1/4 branches + D456 alias, position copy, 24
  clears, generated fields, 16 snapshot fields; `selftest_bld_heavy2` case 0x1E updated
  (tail UI 0xFFFF, 21 draws, slot4 alias). Gates clean 0 warnings/34 OK data+no-data/
  ASan+UBSan+LSan clean/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/
  fixture/bld_tools green. Docs bld-bytecode/story-system/WIP/README/PLAN/AGENTS/wiki/memory
  synced. Tail 183B:000A(0xFFFF) later implemented M4.2a `2a8b323` (conditional rules/host callback; full battle driver HARNESS).
- **11B8:104E roster-widening audit (read-only, 2026-12-19):** verified storage capacities
  vs active BLD bounds: unit records **16** (`11B8.asm:1748-1758` clears slots 8..15;
  savegame 16), story **8** (`:1736-1746` clears story[4..7]; savegame 8), D55E **>=21/24**
  (`D563=D55E+5`; `D566=D55E+8` written at i=8..bound-1<=12 -> indices 16..20; combat writes
  up to 23; 24 assuming `[54C6]/[569C]/[567A]` one segment). Active BLD bounds stay **8**
  units (`ED` 0FDC:0539), **4** story (135D/1467:0B98/arena/0x11/0x1C/0x1D/0x2E), **4** D55E
  party loop (1CD3:1529); `D452[4]` aliases `D456`, `D452[5..7]` alias `D457[0..2]` (do not
  simply widen `stored`); `saved_primary/secondary` 4, `unit_backup` 8,
  `story_saved_3248` 4, `BLD_POS_RECS` 8 unaffected; `BldSnap` test embeds `BldRoomState` and
  memcmp's whole struct — convert to field-wise compare when widening (padding). Safe first
  slice **W1 = capacity/active split, no behavior change** (landed `2722d41`, see above):
  capacities units 16/story 8/D55E
  24 (or >=21) + named active bounds 8/4/4 used by existing loops; 26 BLD pins unchanged;
  owner decisions: alias D452[4]/D456 vs widen stored, public story API 8 vs 4 active, D55E
  capacity 24, 24-slot staging arrays for 393C/406A/4036/4004 needed before 104E prefix.
  **`11B8:104E` prefix verified** (asm 1633-1903, file 0xDFCE): cursor A44B=0x0A69/A44D=
  0x805E; C625=D456++ (record1 [1]=0C,[2]=09,[3]=08,[4..9]=DS:1E7A[0..5] 01 03 02 04 04 01,
  [B]=07,[C]=08,[D..E]=0,[F]=78,[10]=00, C631=8); D563=0 (`D55E+5`); first i<4 D452==FF
  else slot 4; copy 0x7D COMMANDO template 2965:467 file 0x2B6E7; D452[slot]=0x43,
  story[slot][0]=FF/[0x79]=1, D55E[slot]=0x92; copy D390[0..7] from 4024/4056; clear
  story[4..7][0]=FF, units[8..15][0]=FF; clear 24-slot 393C/406A/4036/4004; 4074=4072=1,
  3999=3998=0. RNG: 3 base draws (xbase=(d&1)+0xA72, ybase=(d&1)+0x805D, bound=(d&3)+0xA,
  generated slots 8..bound-1 count=bound-8 2..5); per unit 6 `&1` draws record +4..+9, 19DD
  2D6 -> C615/C623=10*C615, 1 `%8` draw -> C61F (9 base draws/unit + rejections); per unit
  units[i].byte0=0,+0xC=8,D55E[8+i]=0xFE,40A2[i]=0x1C,[i*4+0x216]=0x2E0/+0x218=0x2FE8,
  3928/3974[i]=6,407A[i]=1,4014/4046=DS:1E7A/1E82[i]+base; tail push 0xFFFF/call 183B:000A
  file 0xE2ED (4 direct RNG sites 0490/0660/0818/0EC2 + callees) remains live-only OPEN.
  W1 landed `2722d41`; prefix+generation landed `1b08411` (tail `BLD_UI_183B_000A` OPEN, no
  fitting 183B draws); docs bld-bytecode/memory-map/story-system/WIP/wiki synced; originally
  read-only, later implemented above.
- **L-AI-3 post-combat audit (read-only, 2026-12-19):** verified `183B:000A` tail; added
  canonical `combat-system.md` §20.3d. Keys: `183B:0CA1` traitor cleanup is the **only**
  ordinary combat `D330=0x7F` writer (gate `014A!=0 && D333!=0 && 374A!=0`; writes
  C614[D331]=FF, 4072[D331]=0, D333=0, D330=0x7F); ordinary victory/elude do not write
  D330. `183B:1251` calls `0DAB:094B` then sets `D335=0` at 125A; missing-HP sum
  `sum += 10*C615 - C623` over occupied C614 records 0..7, if nonzero calls
  `1431:000A(0)` at 12B4; `12E2` `014A==0` -> 141A; arg1..2 return message/window4/4CAC(1);
  141A restores 4024/4056 from D390/D392, 397C/396C=FF, 40AA=0x10. Wrap gate 114A..1173
  first record byte0!=FF && Tech(+9)>0 -> `0DAB:0002`; `04F9` grant gate 117C..124C
  (markers 393C/3954, record +C!=0 & C620>=8, story0..3 FF, 9-byte block window &0x80==0;
  [55D0] writer OPEN). **Loot correction:** `0DAB:094B` gate returns if no
  393C[4..11]/393C[16..23]; N = count of 3954=393C[16..23] markers; draws exactly N
  (0 at N=0), sum+=(raw&0xF)+3; floor max(2) reachable at N=0 -> credits +2, 0 draws
  (old audit "always 1 draw/+7" was wrong; docs/economy + §25.6.8 corrected). Strings
  verified: " has died..." DS:0xFB file 0x3A2AB, "Do you want to play again?" DS:0x12F file
  0x3A2DF (0x3A2BB/0x3A2EE interior, not starts); refs 0800:04BC/04C1/04C4/04E5; gate
  0800:0496 `[014A]==0 || [01A8]!=0`; Yes -> 0800:4DC7 restart zeroes D30C..D36F, ends
  014A=1; No -> [0152]=1; [014A]=0 writers 1631:1A9F/1AE8:1BD7/1CD3:139A. C gaps:
  phase_combat no OUTCOME_PARTY_WIPE (`combat_active==0`), no loot/D335/heal/04F9/traitor/
  death prompt/story-unit writeback; D330=rng_mask, D335=cooldown_a, 014A=w014A+
  combat_active; BldState.state/D30C unsynced; GameState has no story/unit arrays. Proposed
  subset: PARTY_WIPE skips wrap-up/tail; post-combat loot/D335=0/heal callback; BattleState
  d330/d335/w374a/party_wipe; traitor subset; out-of-band loop_combat_story_out/result
  APIs; owner decisions traitor scope/canonical story store/party-wipe UX/heal routing/
  04F9+swap defer/014A dual role; C1 spawner supplies enemy fire/markers/374A. Corrected
  test vectors: 393C marker only -> 0 draws, credits +2. Implemented `6f74ce4` (see above);
  docs combat-system §20.3d/§25.6.8/§25.6.13 + economy/world-map/story-system/WIP/wiki synced.
- **World-map render slice audit (read-only, 2026-12-19):** verified minimal EGA world render
  pipeline and added canonical `engine/viewport.md` section. Address correction: `1314`/
  `13D9`/`18EF` are `207F` routines (no `fn0800_1314`; `1CD3:1314` only BLD `2DA8` UI).
  Reko `246C` = runtime `1DE9`; EXE image file base `0x1FAC0`. Corrected static anchors
  (earlier audit off by 0x400): `TABLE_1DE9_209D` file `0x21B5D` len64 sha `e3a878f2…`,
  `TABLE_1DE9_211D` file `0x21BDD` len32 sha `513e0371…`, `TABLE_1DE9_213D` file `0x21BFD`
  len32 sha `d81bed15…` (byte-identical to both tracked runtime map segments; fixture
  anchors added). Pipeline: `207F:1314` (9× `13D9` 24×24 prop window) → `207F:18EF`
  (13 tile rows × 13 full + side byte from `A400` into `AC00`; 182 calls; mode2 `1C83=13`,
  `1BDF=13 if Y odd else 0`, `1B71=156/169`; **tile=prop** (A400+prop*32; old audit
  prop>>3 wrong), dest stride 0x28) → `1F3D:06C3`/`245C`/`24D7` commit
  cols 13..39 to `A000`; no RNG; `0800:051B` marker/unit layer separate; EGA left-panel
  writer OPEN. C gaps: exact `13D9/1314/1DF8` in battle.c but 0x3000 cap too small for world
  grid1 0x90..0x9F (needs 64K segment); no `18EF` composer/A400 atlas builder/0260/planar→
  chunky/24D7 plane wrapper; `phase_render` heartbeat; world.c discards raw MTP bytes.
  OPEN decode links: A400 atlas source chain (0/240 naive layout), 0x424/0x664 grid
  population, left EGA panel, cursor/unit/marker overlay, movement/scroll, palette loader
  0525. Proposed W0 shared map-window core 64K, W1 `18EF` composer+commit+planar→chunky,
  W2 `--render-world MAP1 OUT.ppm`/optional phase_render hook, W3 capture diff. Reference
  live hashes (not gates; 11:55 session has no cursor; input-side live-capture4/v2 cursor
  is 0x0215/0xC033, mismatched): AC strip `0x97f0ee3e`, full chunky `0xfa1baa06`,
  map region `0x3622a872`, left panel `0xa50bcf3d`, A400 `0x65552d71`; 11:39 plane set
  incoherent (must not pair). No code changed; docs viewport/WIP/wiki/memory synced.
- **L-AI-3a post-combat state subset landed (`bfc1d62` cherry-pick `6f74ce4`):** battle.h/c,
  loop.h/c, main.c (+847/-21). `BattleOutcome.OUTCOME_PARTY_WIPE`; BattleState fields
  `d330/d332/d335/w374a/party_wipe/heal_sum/heal_request/loot`; `BattleLootResult`;
  `BATTLE_DRAW_POCKET_LOOT`; battle APIs `battle_pocket_loot`, `battle_heal_sum`,
  `battle_traitor_cleanup`. Loop APIs `LoopCombatTraitor`/`loop_stage_combat_traitor`,
  `LoopCombatSetupCb`/`loop_stage_combat_setup_cb`, `BattleHealCb`/
  `loop_stage_combat_heal_cb`, `LoopCombatResult`/`loop_combat_result`,
  `loop_combat_story_out` (out-of-band copy; staged snapshot never mutated). `phase_combat`:
  stage D330=g.rng_mask, D335=g.cooldown_a, traitor fields, setup cb; per round
  `combat_active && d333 && w374a` -> traitor cleanup before rout; outcome fled->ELUDE,
  !combat_active->PARTY_WIPE (no wrap-up/tail, party_wipe latch), else VICTORY ->
  `battle_wrap_up` + `battle_pocket_loot` (0DAB:094B corrected: N=3954 count, exactly N raw
  draws, floor 2 reachable at N=0 -> +2) + `d335=0` + `battle_heal_sum` (10*C615-C623 over
  records0..7) and heal cb(0) if nonzero; RNG/credits writeback; D330 only if traitor cleanup
  changed it; D335 always; g.w014A untouched; latch cleared. Verified state only; HARNESS:
  staging APIs/setup cb markers+infantry+owned status, heal callback (no BLD hospital
  cross-call), round cap. OPEN: `04F9` wreck grant, weapon swap `C6A7/C61F/395C`, `C6EB`,
  death prompt/restart `0800:0496`/`4DC7`, turn texts `08FF/09AD/0B40/0BD4`, presentation
  branches, C1 spawner, `[014A]` dual role, canonical story store. New
  `selftest_loop_combat_post` group **35** (v43; 35 OK data+no-data; 34 prior groups/26 BLD
  pins unchanged): A L-AI-1 pins unchanged 6/6/`472F07`/694 + D335 0x3F->0; B one 3954
  marker 1 draw raw253 -> +16 -> 710 (`A35E0F`); C two markers draws 253/237 -> +32 -> 726
  (`51BC1F`); D 393C-only 0 draws +2 floor -> 696 (old audit 1 draw/+7 not used); E no
  markers 694; F elude no tail/D335 kept; G party wipe 1 round/D335 0x3F/no tail; H rout 3
  rounds/3 rout draws/RNG `C130E1`/500 cr/D335 cleared; I traitor D330 0xFB->0x7F,
  g.rng_mask writeback + gate-off control; heal sum 15 -> callback level0; J story_out
  byte0 FF/armor/structure + result fields + twin. Gates clean 0 warnings/35 OK data+no-data/
  ASan+UBSan clean/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/
  bld_tools green. Docs combat-system §20.3d/WIP/README/PLAN/AGENTS/wiki/memory synced.
- **World-map render deep audit (2026-12-19):** resolved atlas/grid links; appended canonical
  `engine/viewport.md` deep-audit section. **A400 source:** `063B` reads raw[2:] → `049D`
  fmt1 `22F8`/fmt2 `2368` → 32000 B nibble → `0260` 0x1F40 source bytes to 4 planes
  0..0x1F3F (8000 B/plane = 250×32 B tiles; tiles FA..FF stale). Tile index = linear
  32-byte planar/128-byte nibble chunks. `MAP*.MTP` never reaches A400; **world A400 =
  BTTLTECH.ICN** via `0800:4621` DS:0xA9A; MAP.ICN via `135D:055A` overhead/star map;
  STARLEAG via 0004; `0800:240B`/`0A9F` overwrites 10 animated tiles DS:0x4B0
  `57 58 59 5A 5B 69 6A 6B 6F 71` when [3988]==0. Independent verification: BTTLTECH.ICN
  decode+0260 expansion vs coherent 11:55 live A400 planes 0/1/2/3 differs 0/9/4/2 bytes,
  all in animated tiles 105/111/113. Live A400 hash `0x65552d71` verified as FNV-1a over
  four live planes×0x2000 in plane order (earlier test used wrong FNV offset basis). **Block grids:** 9×0x40 cells
  at 1DE9:564..7A3 via DS:0x170; 664 primary center, 424 shadow center; 424 is bit7-cleared
  copy of 664 via 1886 + 11BB (`value-0x80` at 0x1CEC3 bytes 8A D8 80 EB 80 C3); 0800:2DA8
  ramp 0x90++ writes arg6=4; 104E/0BFB uses static tile-type/region map 1DE9:B0B (768 B,
  703 nonzero, file 0x205CB, fixture anchor `TABLE_1DE9_B0B_TILE_TYPES`, matches runtime
  segments; **24×24 label inconsistent, true geometry OPEN**, block-corner reads stride
  0x10). No MTP raw-tile→grid-code mapping exists; 0x424/0x664 zero in EXE; exact grid
  population sequence OPEN. **W2/W3 plan:** capture full 1DE9 64K (or subset)+A400 4 planes
  +AC00/A000 planes+cursor A44B/A44D+w5800 phase+adapter on fresh MAP1 fixed cursor
  animation parked; 11:55 `map_plane{0..3}.bin` coherent (11:39 incoherent 15877/21600);
  no artifact records cursor at 11:55 (input-side live-capture4/base_cursor + v2 JSON do:
  0x0215/0xC033); reference hashes chunky A000 fa1baa06/map 3622a872/left a50bcf3d/A400
  65552d71/AC strip 97f0ee3e all reproducible from coherent 11:55 set. Recommended:
  W0 → W3a capture-first → W1a ICN load/0260 gate (BTTLTECH vs A400 diff only animated
  tiles) → W1b composer/commit/chunky → W2 CLI/world hook → later 104E/0BFB static grid.
  Some audit routine file offsets were off by a few bytes; pin future anchors by bytes/
  routine labels; only verified new fixture anchor is `TABLE_1DE9_B0B_TILE_TYPES`.
  No code changed; docs viewport/file-formats/WIP/wiki/memory synced.
- **World render W0/W1 landed (`2f1b00d` cherry-pick `aa362d1`):** new map_window.c/.h,
  render.c/.h, battle.c/.h, main.c, Makefile/CMakeLists (+1051/-161). **W0:** 64K segment
  core `map_window_13d9`/`rebuild_1314`/`base_1df8`/`base_calc` (16-bit offset wrap,
  bounds-guarded; reads past seg_len 0, writes dropped, word stores byte-guarded);
  `battle_map_13d9` public, wrappers delegate; `battle_map_update_base` does not write
  `[09ED]` into raw (props mirror overlap at raw+0x7AD); `battle.c` embeds private
  `MAP_WINDOW_EMBEDDED` copy for playtest helpers linking battle.c+combat.c only. Tests
  grid1 0x90->template 0x301D, 0x9F->0x33DD, 0x3000 cap guard, edge coords, wrapper parity,
  byte-guarded 1DF8; one-off 20000 random 64K differential (not gate). **W1:**
  `render_world_compose`/`compose_stats`/`commit`/`planar_to_chunky`; exact 18EF walk
  (wrappers push/pop DI; GC[5]=2/GC[8]=0 latch 4-plane byte copy; **tile=prop**
  (`A400+prop*32`; corrects earlier audit prop>>3); 13 tile rows × 13 full + half-width
  side byte, 8-px partial rows by Y parity; census 182 = side13 + top(13 if Y odd else0) +
  body(156 if Y odd else169); bytes 5400; only cols13..39/rows0..199 written exactly once);
  commit 24D7 mode2 clamp/no-op 06C3 args = 4-plane 27 B/row×200 copy; planar->chunky.
  Live A400/AC00 capture X odd/Y odd: 155/156 body blocks exact A400 copies tile ids
  15..249 (observed not gate). New `selftest_world_compose` group **36** (36 OK data+no-data;
  35 prior groups/26 BLD pins unchanged): W0/W1 tests incl 5 cursor parities vs independent
  literal reference walk, census, exact coverage/no strays, commit, chunky. HARNESS/OPEN:
  phase_render remains heartbeat/no loop wiring; caller-owned A400+prop; A400/0260,
  0x424/0x664 population, left EGA panel, cursor/unit/marker overlays, movement/scroll,
  palette loader 0525 OPEN. Gates clean 0 warnings/36 OK data+no-data/ASan+UBSan clean/209/
  ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green. Docs
  viewport/WIP/README/PLAN/AGENTS/wiki synced. Next (at W0/W1): W3a capture-first + W1a
  ICN/0260 (W1a then landed `ffc9157`), then W2 CLI/phase_render hook.
- **Block-grid derivation audit (read-only, 2026-12-19):** verdict **byte-exact fresh MAP1
  frame NOT derivable from shipped data alone**; appended viewport section. B0B 768 B static
  (geometry OPEN; old 24×24 label inconsistent; block-corner stride 0x10). 104E reads 4×4
  corner window at 0xAFA+wArg04 = B0B+(wArg04−0x11); world wArg04=(A44B|A44D)>>8; nine
  0x40 cells from overlapping 2×2 corner groups; 0BFB midpoint subdivision 0D07/0D79/0DF8
  with dither `[0x9FB+[0x9F9]]`, stores high nibbles only; live cursor 0x0215/0xC033 ->
  w=0xC2; replica matches NW corners and top row/left col 68/72 each (4 misses = 4×4
  party marker in centre cell 4). Blocker: 0800:50C8 fills 0x100-byte dither table
  1DE9:9FB..AFA from RNG at main-loop entry (one 207F:0BC0 draw/byte; play-history
  dependent, not shipped constant; zeroing changes 7/9 top edge, 8/9 left edge).
  0x664 gets 2DA8 0x90++ ramp (world arg6=4), 0x424 shadow via 1886/11BB (value≥0x80 ->
  value-0x80 else N/E/S/W bits); 135D:055A/079C fill overhead path 0xD1/0x90..9B; 1314
  reproduces live 0x7AD 576/576. OPEN: 0DF8 ring-walk, party-marker bounds local, 0x9F9
  indexing past 0xFF, B0B geometry, 0x101D overlap. Minimal W3a capture: 256B dither
  9FB..AFA + A44B/A44D + party position/units + adapter/map + A400/AC00 (or full 64K 1DE9
  for templates 0x301D..0x341D/MTP 0x101D); derive 0x564..0x7A3/0x424/0x7AD for check.
  Needs map_window 104E/0BFB/0D07/0D79/0DF8/1886/11BB + 2DA8 marker helper with explicit
  dither parameter; world.c keep raw MTP bytes. Owner decisions fresh MAP1 cursor
  (0x0C3C/0xC04F vs post-training), staged dither vs boot replay, capture 0x3000 vs 64K.
  No code changed; docs viewport/main-loop/WIP/wiki/memory synced.
- **World render W1a landed (`e43195c` cherry-pick `ffc9157`):** render.c/.h, assets.c/.h,
  main.c (+435/-0). `render_expand_0260`: exact `207F:0260` (CX=0x1F40 iterations, 4 source
  bytes -> one byte per 4 planes 0..0x1F3F; pixel bit p -> plane p; tile-linear 32-byte
  planar/128-byte nibble chunks; tiles 0xFA..0xFF untouched). `render_icn_load`: `1F3D:063B`
  validates u16 prefix (`prefix<=raw_len-2`, reads raw[2:]) + `1F3D:049D` fmt1 ->
  `decode_row_major_22f8(raw+3,prefix-1)`, fmt2 -> new exact `decode_col_major_2368`
  (assets.c/.h; legacy `decode_col_major` NOT exact vs 2368: BTTITLE.CMP exact FNV
  `0x5e04241e` vs legacy pin `0x0ab25950`, old ring-2 fmt2 pins preserved; fmt2 ASM-exact
  but no shipped fmt2 ICN live gate). `render_a400_from_icn` leaves 0x1F40..0x1FFF stale.
  Live gate: BTTLTECH.ICN decode+0260 vs coherent live A400 planes 0..3 differs 0/9/4/2
  bytes all animated tiles 105/111/113; decode FNVs BTTLTECH `0xc3537ad1`, MAP `0x8c561185`,
  STARLEAG `0xb83e5cdc`; live A400 hash `0x65552d71` verified FNV-1a over 4 planes×0x2000
  plane order (earlier test used wrong FNV basis). New `selftest_world_icn` group **37**
  (37 OK data+no-data; 36 prior groups/26 BLD pins unchanged): hand bit-order, tile-linear
  vs screen-row, literal reference walk, tail 0x1F40..0x1FFF untouched, NULL/short/zero
  prefix/truncated/unknown fmt rejects, prefix-bounds-stream, fmt2 routing, 2368 wrap/
  negative/16-bit zero count, BTTLTECH header/FNV/live diff, MAP/STARLEAG. HARNESS/OPEN:
  live-artifact paths loud-skip when absent; render_icn_load stricter than 049D (fmt1/2
  only, truncated rejected); W2 CLI/phase_render hook + W3 capture + A400/104E/0BFB/left
  panel OPEN. Gates clean 0 warnings/37 OK data+no-data/ASan+UBSan clean/209/ai/full-loop
  strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green. Docs viewport/
  file-formats/WIP/README/PLAN/AGENTS/wiki synced. Next: W3a capture-first + W2 CLI/hook.
- **New-game startup → MAP1 → Training Center audits (read-only, 2026-12-22):** canonical
  `story-system.md` §17.6 + `combat-system.md` §25.6.12 corrected. **Original new game starts
  on MAP1 exterior**, cursor `A44B=0xC45/A44D=0xC019` (tile `(34,12)`, opposite Citadel
  `(34,10)`), not inside TRAINING.BLD; `0C3C/C04F` are `1CD3:0027` building-entry staging.
  Boot `0D27`: adapter key 1-4 + drive 1-3 prompts; title InfoCom/BTTITLE/O15/logo; `50C8`
  dither fill 256 raw draws from seed `04 03 02` (FNV c4701a84, first16 04 8d 58 90 b0 28
  f5 b8 d9 e7 65 9f 15 3e f7 ab); title first-time/load questions; normal new-game branch
  calls `4DC7` (8 draws 96 AA 16 0D 0A 1C 3C FB → state 2A D1 C0, D55E[D/F]=92). `2DA8(4,1)`
  loads MAP1/runtime: 8 draws B6 4D 0B 5E 99 20 48 94 → state 54 C0 A8 (272 total), stock
  rows Price {C20,C45,C0F}/PC {C02C,C014,C06D}/Trend {63,51,35} matching live, block ramp
  90..CF, tile(34,12)=46. `48B7(0x0F)`=O15.ANM + 1 raw draw 43 (state AA 81 50). **Seed
  correction:** 25 13 90 at 522C is attract/DEMOFILE replay seed, not normal new game;
  normal uses image 04 03 02 (old docs mislabeled). 051B arms unit records with C614!=FF &&
  C620>=8 (record0 C614=0/C620=8) into 4072/400C/403E; story slots stay byte0 FF; exact
  unit0 formation offsets from 051B remain to verify in C. Entry into TRAINING: step
  trigger tile slot0 (23,57) + prompt `Will you enter the Training Center?` Yes → `0FDC:0008(0)`
  → written quiz `1467:08A8` (gate index==0, D320==0, (3938|458C)==0; 3 dedup RNG%10
  questions, 16×16 silhouette via 4×031C fg15 rects, 20-row menu 0x25 answers DS:4DE2,
  correct table DS:28EC; cracked 104DE=EB always passes, pristine fail sets D320=FF/aborts).
  Then TRAINING.BLD opening: window6 clear/frame0 "Greetings, cadet Youngblood... Are you
  ready to accept your first training mission?" Yes→briefing→menu7 Locust/Wasp/Chameleon→
  `F5 01` (1 raw RNG+48B7); No→decline→talk/exit; `0FDC:0629` mission engine still stub
  so C takes fail branch (later landed M4.1 `e03ac64`). **C gaps:** normal SDL app never loads `testdata/font_live.bin`
  (text invisible); quiz absent; new-game staging/font/startup not wired. No code changed
  by audit; docs story/combat/bld/WIP/wiki/memory synced.
- **Slice 1A exact new-game startup landed (`2bb1041`, 2026-12-22, group 41):**
  loop.c/.h/main.c (+505/-7). `loop_new_game_state(GameState*, BldState*, const WorldMap*,
  LoopWorldRuntime*)` cold-boots explicit state (global RNG untouched), `loop_new_game()` /
  `loop_new_game_active()` / `loop_new_game_bld()` / `loop_world_runtime()`; `LoopWorldRuntime`
  holds dither[256], block_grid[64]+base/len, 051B icon offsets, unit count, per-phase RNG
  snapshots/draw tally. `--new-game`; no-argument SDL startup now starts the same new game;
  normal SDL path installs live font `testdata/font_live.bin` before `loop_run` (missing font
  loud warning). Exact boot sequence verified: seed `04 03 02`, dither 256 (FNV C4701A84,
  first16 04 8d 58 90 b0 28 f5 b8 d9 e7 65 9f 15 3e f7 ab), 4DC7 8 (state 2A D1 C0), 2DA8
  8 (state 54 C0 A8), 48B7(0F) 1 (state AA 81 50) = **273 draws**. 2DA8 tail: [0150]=55,
  D346=0, block ramp 1DE9:664 0x90..0xCF row*8+col, stock rows Price {C20,C45,C0F}/PC
  {C02C,C014,C06D}/Trend {63,51,35} indexed by tail; 051B record0 arms 400C/403E/4072=cursor
  (exact-cursor mode; no story slots -> 406A[0..3]=0); 4DC7 cursor A44B=C45/A44D=C019 (MAP1
  tile 34,12, opposite Citadel 34,10), credits 20/holdings 0/threshold 50/D30C..D36F zero.
  Byte anchors: 2DA8 EXE file 0x61A8, 4DC7 0x81C7, 50C8 0x84C8, 051B 0x391B, 48B7 0x7CB7
  (file = 0800 offset +0x3400). Trigger at start: none. HARNESS/OPEN: O15.ANM presentation
  omitted (its draw consumed), adapter/drive/title/first-time/load prompts skipped, w4FBC
  unstaged, one-unit world model, formation beyond unit0/passability/scroll/8-unit party
  array OPEN, 051B icon offsets are screen coords (unit0 D0/60), stock-row persistence into
  staged BLD session on entry landed in slice 1B (`737b084`); no map viewport renderer yet. New `selftest_new_game`
  group 41 (41 OK data/no-data; 36 skips no-data; 40 prior groups/26 BLD pins unchanged).
  Gates clean make/CMake 0 warnings, 41 OK data+no-data, ASan+UBSan clean, combat_diff
  209/209, ai OK, full_loop strict 0/10, ledger 0/4, live_shots 141/141 (4 notes,7 controls),
  fixture OK, bld_tools ALL CHECKS PASSED.
- **M1.1 ANM decoder/player landed (`a95f551` cherry-pick, 2026-12-22, group 43):** new
  `btech-c/src/anm.c/.h` (+main/Makefile/CMake). Exact `207F:23EC` XOR-delta RLE
  (0xF20/ frame, literal/repeat/BIG-ENDIAN extended, running XOR, consumed byte count
  incl. truncated run), `anm_stream_frames`, `anm_frame_delay` `((hdr[0x20+idx]*hdr[0x32])*3)>>2`,
  `anm_play_frames` header-stop rule, `anm_play_gate` (`48B7/1AFD`, index rules, one raw RNG
  draw, mask), `AnmPlayer` step/tick state machine (pre 50 retraces/post 60 mode0,
  index8 7 passes), nibble→pixel expansion, `anm_draw_frame`, O15 window4 at (8,8),
  CLI `--render-anm NAME --frame N --out FILE.ppm`. Verified O0..O21 complete frame
  counts (18,14,29,12,13,8,31,6,3,12,5,6,11,3,9,6,7,1,1,1,1,1) against independent
  Python reference; O15 6 frames, delays 6, 50+60 pre/post = 146 retraces, frame FNVs
  EB75A3A3 3730B70F 9E1FD873 01713B2F B45117FF 9D81C397; header bytes are delay codes and
  player stop at next zero; docs `anm-format.md` frame table was off by one
  (old counts = header run+1 / trailing partial) — corrected 2026-12-22, docs/combat
  and PLAN/README counts updated, selftest pinned to complete frames. OPEN: title/boot
  wiring M1.2, exact planar draw path (`207F:0572/1E37`), RNG/mask source detail.
- **M1.2/M1.3 title/boot presentation + first-time/load prompts + load menu landed
  (`1d3178c`, palette/clear fix `c8f183d`, 2026-12-22, group 44):** new `startup.c/.h`,
  loop split new-game phases, platform palette/SDL2 rudimentary square-wave audio/ASCII
  keys. Default no-arg SDL now runs INFOCOM.CMP (format 0x02 exact 2368; nibble FNV
  c19e71d3/chunky 251046ce; 700 retraces or key) → BTTITLE/decorations/MECHSHAP
  metadata/ANIMATE/BTTLTECH + 256-draw dither (FNV C4701A84) → WWOODBT.SIF 4352 PC events
  (FNV bf4a0e9f; old ~956.1s timing corrected 2026-12-27h to 59.744s at PIT0 0x0FFF) played via SDL2 square-wave, wait key/end → key: 5126 + 4DC7 8
  draws (2A D1 C0) + 2DA8 8 (54 C0 A8) → window6 exact copyright + first-time prompt
  (Yes default; white text/yellow highlight) → No → DS:0C39 exact with leading CRCR,
  2 scrolls → window3 Load Game menu (menu 0x28, no frame, XOR bar) → O15 1 draw (AA 81
  50) → MAP1; `--new-game` direct path unchanged. **Palette correction:** 2FE8:0x130/230
  are `00D1` CGA mapping tables (no-op EGA tB764!=0), not palettes; INFOCOM/title both use
  `2FE8:0` through 1F3D:0525 (map 0→0,1→0,2→2,3→3,4→4,5→9,6→6,7→7,8→8,9→1,10..15);
  builder's initial 0x130/0x230 palette left prompt cyan/Yes invisible — fixed c8f183d.
  Title 50C8 stages w4FBC=1. MECHSHAP header format 0x00 routes 049D to 2368 (strict
  render_icn_load rejects; separate decode). RNG proof exact 256+8+8+1=273 end AA 81 50/
  cursor C45/C019. **Real Xvfb/SDL user play verified** (INFOCOM/BTTITLE/prompt/load
  question/load menu highlight+Cancel/O15/MAP1; corrected-map Training route reaches Training prompt).
  HARNESS/OPEN: attract DEMOFILE replay (redraws title/restarts music, counted), MECHSHAP
  pixel extraction (metadata only), DAC RGB fold/OPEN, exact PIT/Tandy timing, 35AD sound/
  wait, planar path (chunky exact indices), live save load (callback stub; menu stays open
  without fake load), MAP1 left-panel background at prompt was initially black before M2; prompt now uses window 7 and keeps panel/map (2026-12-27e). New
  selftest group 44; 44 OK data/no-data (26 skips no-data); gates all green.
- **M4.1 `0FDC:0629` mission engine audit (read-only, 2026-12-23):** appended to
  `combat-system.md` §25.6.12. Full `0FDC:0629` is setup+world loop+grade (jump table
  `0FDC:086F` file 0xBA2F; args0..9 flow, 0D49 spawn, 134B cursor, 19F3 rejection RNG,
  19DD stats, gate text 146B, corner/rubble/gunnery/tired/invasion/hands checks, exact RNG
  draws, state writes D30C[1]/[3]/[4]/[5], C61B/C61C, 3772/398E/3992/32AE); TRAINING.BLD
  routing after F5 01 (fail/pass tables, state[0] increment, raid trigger 0x171F/48B7(9,1)/
  D330=3F, per-mission epilogues) fully mapped; corrections to §25.6.12 stat-write/pass
  claims; suggested `mission.c/.h` API/callback plan/tests/OPEN list. No code changed.
- **M2.3/M2.4 map visual audit (read-only, 2026-12-23):** added canonical section to
  `engine/viewport.md`. Corrected `1CD3:17C6` (BLD dispatcher, not renderer); exact per-spin
  order `1314→18EF→051B→06C3`, `240B`/`24C2` cadence; `2A93` marker arrays/formulas/cull/
  toggle + `183B:27C9`; `051B` 8 party+8 story+4 fade layers, unit0 px(208,96) table
  `DS:2AE/2BE`, formation tables file 3DBC6, recompute `191B`, fresh new game no cursor
  bracket/player appears next spin; left panel windows3/4 + `4CAC/4AA6/4BC1/1FDF/3BD2`,
  layout rows (BDC row13, names col1, C-Bills row22/green value row23), FNV gates left
  `a50bcf3d`/`76b828f9`/`fa254ea7`/`af82112f`; MECHSHAP `070A` extraction 376 ids
  (0x92..0x9D = 12×24×24), facing stream `1732` table file 2B4F0 is a 4-id cycle (audit
  called it 2-frame; corrected by M2.3c), `D55E` context bases; tile anim `240B` 10 tiles 3 phases×128B at `3092:D582`
  (source OPEN), `24C2` NPC wander; direction label consumer landed 2026-12-27c; `2C50` menu map region;
  capture reality (11:55 planes + map_mcp are one frame after 2FE8:0 palette fold; verified 2026-12-27); ordered plan
  M2.3a panel (no capture needed) → M2.3b MECHSHAP/0377/overlay → M2.3c anim/240B/24C2 →
  M2.4 traversal/passability/deep-water/formation/scroll/2DA8-1DA8. OPEN list recorded.
- **M4.4b1 full `0800:2DA8` refresh + block-grid/codes landed (`743530c`, 2026-12-26, group 69):**
  `bld.h/.c` adds `Bld2da8Host` (`read_mtp`, `icn_load`, `grid_ramp`, `drive_select`),
  `BldLink.host_2da8/host_2da8_ctx`, `alt_x_table[16]`/`alt_y_table[16]`, map2da8_*/
  drive_select_*/icn_*/d1_2da8 audit fields, public `bld_invoke_0800_2da8_host`,
  `bld_invoke_0800_4621`; full `fn0800_2DA8` body: MAP filename, 28CC sequence, n==0x0B
  DESTRUCT/latch, `0800:4621` restore, MTP reads/tables, DS:170 cell ramp host call, `[014C]`
  gate, signed args, missing/truncated MTP headless break. `loop.c/.h` parallel exact 1DE9 model
  (0x3000): `loop_world_exact_prepare/reset/segment_mut`, `loop_world_invoke_2da8`,
  `loop_world_refresh_after_load`; host callbacks for MTP read/DESTRUCT+BTTLTECH ICN/DS:170 tile
  ramp/drive-select; `loop_world_block_codes` exact `1DE9:7A4..7AC`; 32B3 3×3 refresh wired into
  `menu_after_load`; 3D40 exit exact refresh; 4DC7/new-game build exact model without extra
  draws; startup_load_slot_cb promotes dither + refresh after startup GAME5 load. **Decode
  corrections:** args `[bp+6]`=cell index `DS:0x170[arg6]` (world 4; 3x3 grid 3*row+col),
  `[bp+8]`=map word sign-extended; filename always signed decimal `MAP<decimal>.MTP` (0x80 ->
  `MAP-128.MTP`). MTP read NOT skipped for n=1/0xB/>=0xE; only trailing `28CC(2)` conditional on
  n==1||n==0x0B||signed n>=0x0E. `0800:28CC` is DOS drive-select INT21h AH=0Eh, not sound
  (map7 2,1; map1/0xB/0x0E 2,1,2; restore 2,2,1,...). MTP offsets: 5 header, 0x80 NPC names,
  0x100 building names, 4x0x20 tables X/Y/altX/altY, 0x10 slot map, 0x08 tail8, 0x1000 raw
  tiles at +0x21D; ramp 0x90++ DS:170[cell] at `(header[2]<<3)+header[1]`, rows=height>>3,
  cols=width>>3, stride 8. Static caller cell table `2965:0030`/EXE 0x2B2B0 sparse 256 B
  nonzero at 0x28,4B,62,66,7D,8A,A6,B9,C2,CC,D5. GAME5 uses MAP5.MTP (32x32, 0x400 tiles);
  captured base_map tiles match MAP5; fresh dither GAME5 cursor 0x0215/0xC035 exact codes
  `98 99 9a 9c 9d 9e 3e 3e 3c` (cells/prop 576/576 vs tracked json, shadow centre 64/64, B0B
  intact). Captured ev028 codes `9d 9e 9f 3e 3c 26 3f 39 27` = cursor 0x0220/0xC041 (block
  2,4), not save cursor; reproduced. Exact 4DC7 order `104E(0xCC) -> 2DA8(4,1) ramp 8x8 ->
  1DA8/1886 -> 1314` gives fresh MAP1 codes `93 94 95 9b 9c 9d a3 a4 a5`; pinned paint page
  uses older inverted staging so prior fresh pins unchanged. Group 69 `selftest_bld_2da8_full`
  69 OK data/no-data; all 68 prior/26 BLD/fresh/HUD/action/save pins unchanged. Gates green:
  make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full-loop strict 0/10,
  ledger 0/4, live_shots 141/141, fixture/BLD tools, diff-check. Real SDL+Xvfb+xdotool temp
  workdir: fresh SPACE/overhead/exit/inspect; GAME5 load menu/startup -> 8 rows 57cr; Allocate
  natural refusal without gdb/setter; Inspect prompt/roster/detail; GAME5 overhead; tracked
  saves untouched. HARNESS/OPEN: 32B3 load refresh runs full 2DA8 on a mirror so M5.3a save/RNG
  pins preserved (ledger 8 draws, but g RNG/BldState.rng/saved D390/state preserved; original
  would advance shared RNG/rewrite D390); legacy paint page/pins retain inverted 104E/ramp
  staging; GAME5 s_world_map paint still stages MAP1 not MAP5; 207F:00D1 EGA path counted only;
  0800:2913 missing-file UI/retry headless break; non-EGA graphics paths OPEN.
- **M5.3d Show Overhead Map `0800:3D40`/`3FAE` landed (`d92a227`, 2026-12-25, group 68):**
  `bld.h/.c` adds `BldState.visibility[2048]` (`BLD_VISIBILITY_BYTES`) mapped from/to save
  body visibility block and `bld_invoke_0800_2da8()` for exit refresh; `saveload.c` round-trips
  visibility. `loop.h/.c` adds `LOOP_MENU_OVERHEAD`, `LoopMenuAudit.overhead_*`,
  `loop_visibility_reveal()`, full 3D40 input/cursor save/restore/arrows/SPACE/forced exit
  and deterministic 3FAE renderer. **Decode corrections:** center cell builds/loads
  `MAP<cellByte>.MTP` (`3B68/3BB6/3B22`, `28CC(1)`, conditional `28CC(2)`), not a label;
  `<0x90` tile branch is TINYLAND via `state:4588+tile*0x20`, `>=0x90` is MAP chunk via
  `1F51/45C2` (old docs reversed); `1F04` row stride `0x28`; `0971` clears DX before
  direction-bit assembly; forced non-SPACE exit when `D346!=0 || D310==0`; GAME5 cursor
  `0x0215/0xC035`. Exit: 3×3 `2DA8` cells only when `D346==0`, queue clear, `1DA8`,
  `1314/18EF/051B/06C3/4CAC(1)/0388/014C=0`. Group 68 `selftest_action_overhead_map` 68 OK
  data/no-data: row fresh/party, 014C set/clear, cursor save/restore/arrow clamps/SPACE/forced
  exit/key ignore, 3FAE geometry/tables/labels/hint branches, center cell descriptor/MAP load,
  24×40 fog pass, cursor formula/blink/RNG exact, screen FNV, exit 3×3 2DA8/1DA8 + D346 gate,
  twins/guards, GAME5 data; all 67 prior groups/26 BLD/fresh/HUD/action-menu pins unchanged.
  Gates green: make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK,
  full-loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools, diff-check.
  Real SDL temp workdir: fresh Show Overhead Map hidden-map/cursor/hint `Press any key to
  return to game.`, Right/forced exit pixel-identical world; GAME5 map/cursor/hint `Arrows
  to move, space to exit.`, arrows change overhead view, SPACE exit 0-pixel-diff world/panel;
  tracked saves untouched. HARNESS/OPEN: timed blink redraws collapsed (one raw `207F:0BC0`
  draw per 3FAE render iff cursor on-screen); `135D:0327` table swap/`D178&=0x7F` counted
  no-ops; DOS drive-select `28CC/207F:014C` and missing-`MAPn.MTP` retry HARNESS; TINYLAND
  cells beyond loaded range/palette-cycle timing/live capture frames OPEN; visibility block
  now mapped (no longer opaque), D118/D138 remain open.
- **M5.3c Allocate + Inspect Character action rows landed (`4a01e8d`, 2026-12-25, group 67):**
  `loop.h/.c` wires Allocate row (`4D57`) and Inspect Character (`378D`); Show Overhead Map
  (`3D40`) remained `action_unsupported` at M5.3c (landed M5.3d `d92a227`). New menu kinds `LOOP_MENU_INSPECT_PROMPT/MECH/CHAR/
  CHAR_DETAIL/MECH_DETAIL`, `LoopMenuMessage::LOOP_MENU_MSG_ALLOCATE_DANGER`, audit fields/
  counters, accessors `loop_menu_inspect_detail/character`, `loop_world_block_codes[_set]`.
  `bld.h/.c` adds `BldState.heat[8]` runtime-only ([5458]:slot+0x6E, not save body), public
  `bld_assign_1467_0002(BldState*,u16)` and `bld_party_menu_candidates()`. **4D57:** gate
  exactly 9 bytes `ES:[0x7A4..0x7AC]&0x80` with `ES=[53C8]`=1DE9 render segment (Reko ~0x079A
  is display of cmp 9h, no 0x79A range; `live-capture4/ev028_03AB_map.bin` offset 0x7A4 =
  `9d 9e 9f 3e 3c 26 3f 39 27` is cursor 0x0220/0xC041 block 2,4 per M4.4b1; GAME5 save cursor
  0x0215/0xC035 exact codes `98 99 9a 9c 9d 9e 3e 3e 3c` bit7 set => refusal). Pass tail `1467:0002(0)` ->
  `4CAC(1)` -> `0388` clear window4. Fail `1CD3:17C6` window7 clear/frame0 + DS:0ACE
  `It would be dangerous to dismount so close to a populated area.` + 086A delay + 0259 key
  wait. **378D:** window6 (14,1,25×23) clear/frame0, prompt DS:06FF rows1–3 Yes/No row4;
  character labels DS:0772/07A3 green 0A (CGA1), 2867 fields 0F; pilot/health line (0,4)
  overwrites Health: label to `<pilot><health phrase>`; armor paragraph row8 `4DDB[type]-C622`;
  traitor tell `D333 && D331==slot` DS:07FF at (0,8) 0E sets `[53EC]:374A=1` and skips armor;
  toggles MedKit (8,21)=D450, Mapper (20,21)=D33D(state[0x31]), Field Surgery Kit (19,22)=D451;
  mech roster 1CD3:0D rows D31A+1, extra row reads list[sel] initialized zero -> slot0.
  **0DAB:1AFE detail:** header DS:127E, name/tons 0E, pilot 02, rider 03/Unknown/None, 3 skill
  bars, armament bar C74A+count(==0x22), armament rows weapon name index v-1 + loc bands LA..H
  + dim08 bit7, actuators low nibble legs/high arms vs +0x69/+0x6A, 11 armor/aux bars via
  DS:131C/1332/1306, heat bar clamp0..30; 378D zeroes selected story slot heat before detail;
  BTSTATS.CMP load-once background via render_icn_load+scene_unpack; world_render_reset zeros
  block codes; panel/world repaint preserved. Group 67 `selftest_action_allocate_inspect` 67 OK
  data/no-data: accessors/guards, Allocate live-table/single-byte fail/pass mapping/4CAC/0388/
  refusal window7/keywait/state-RNG untouched; Inspect fresh char screen, armor uninjured/lost/
  partial, traitor tell+374A=1, flags, roster No/extra row/slot selection, party Yes path, mech
  roster, 1AFE detail fields/armament/actuators/armor/heat, no-bg font render, twins, invalid
  guard, GAME5 data block codes/CHAMELEON/Jason/Russ slot2; 66 prior/26 BLD/fresh/HUD pins &
  BLD case0x18/M5.3a/b checks green. Gates green: make/CMake 0 warnings, ASan/UBSan/LSan,
  combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots 141/141,
  fixture/BLD tools, diff-check. Real SDL temp workdir: fresh SPACE Inspect Character window6/
  character screen (Jason/Weapon Cudgel/Armor None/health/Skills/MedKit No Mapper No/Field
  Surgery Kit No); startup GAME5 party prompt/roster/detail with BTSTATS background (Jason/
  Inferno/Flak Suit, CHAMELEON/COMMANDO detail, actuators OK); Allocate live pass and refusal
  message staged via gdb (C load does not refresh 1DE9 0x7A4 table yet); tracked saves
  untouched. HARNESS/OPEN: 1467:0002 interactive assignment loop remains delegated
  `BLD_UI_1467_0002`; 1AFE 16-pass palette cycling/1F3D:0525/134C/1360 + heat-bar blink
  timer OPEN; 086A delays counted; out-of-range signed story/unit/roster indices and arg>=12
  detail fields guarded; real-play 1DE9 0x7A4 refresh closed M4.4b1 `743530c`.
- **M5.3b settings menu + Heal Characters wiring landed (`a8111a3`, 2026-12-25, group 66):**
  `loop.h/.c` adds `LOOP_MENU_SETTINGS`, `LOOP_MENU_SETTINGS_MOVE`, `LOOP_MENU_SETTINGS_SPEED`,
  `LOOP_MENU_SETTINGS_OUTTAKE`, `LOOP_MENU_QUIT`, `LOOP_MENU_HEAL`; `LoopSettingsKind`,
  `LoopHealResult`, audit fields/counters and `loop_menu_yesno_state`,
  `loop_settings_kind/speed_value/outtake_value/sound_value/outtake_mask`. Exact settings
  `0800:3BD0`: uses current window1 from `2C50` (no `0281`/`0004`), fresh (14,13,25×7)/party
  (14,12,25×8), clear+03F5; main DS:896 + DS:8C9 "ff"/DS:8CC "n" + DS:8CE, menu 0x21 yoff0
  width25 rows6 col0E cursor end (6,5); movement DS:8F9, menu 0x27 yoff1 rows3, selection
  [015A]-1 (extra `--` when 4), restored yoff0 cursor (10,3), results 0/1/2 -> [015A] 1/2/4,
  D34E state[0x42] forces 1; speed DS:92F, menu 0x22 yoff0 width25 rows6 col0E cursor (8,5),
  [015E] result 0..5 boot default 2, calls 4CAC(1); outtake DS:95D, menu 0x26 yoff1 width25 rows3
  col0E cursor (12,3), stores [015A]/[015E]/D35B, calls 4CAC(1); quit DS:993 then DS:9CF same
  cursor, wrapped rows13-17 incl Yes No, 1A13(0) default No, Y/y/Left=Yes, N/n/Right=No,
  Enter/Space confirm, ESC/other redraw, writes [0152]=1/0. Outtake correction: D35B =
  BldState.state[0x4F] (inside 256-byte state block; save body off 0xD47/file 0xD48), 0800:33FE
  copies to menu0x26 record+8 [53E6]:02F8; DS:AC4 words 0x0003/0x000F/0x003F; 0800:48B7 takes
  outtake path when `(raw_draw & mask)==0`. Heal: 0800:2D72 pushes 0 -> 1431:000A -> 2D9F
  1F3D:06C3 border repaint; same helper as BLD case0x18 free branch, no 1FDF. New public
  `bld_hospital_free(BldState*)` wraps exact helper (D335 cooldown/doctor C61E/nested 0x17/dice
  C623 clamp/D335=0x3F); `BLD_STATE_35B=0x4F`; `SAVEGAME_DS_OUTTAKE=0xD35B`; 4CAC(1) via
  `loop_world_panel_draw(...,1)`, 4CAC(0) via heal event sink. Group 66
  `selftest_action_settings_heal` 66 OK data/no-data: routing, exact settings strings/window/
  cursors/menu records/wrap/ESC, all options/submenus/values, movement live MAP1 repeat, speed
  4CAC(1), sound XOR both ways/audio guard, outtake D35B/masks/save-body, quit default/Yes/No/
  w0152, heal nobody/cooldown/wounded/doctor/rejection/treat2/mult/cap/RNG end/D335/twins; 65
  prior/26 BLD/fresh/HUD pins & BLD case0x18 pins unchanged. Gates green: make/CMake 0 warnings,
  ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4,
  live_shots 141/141, fixture/BLD tools, diff-check. Real SDL temp workdir: settings exact
  6-row menu, sound On/Off dynamic, movement One/Two/Four, speed Fastest..Keypress, outtake
  Show/Very Frequently/Frequently/Infrequently, quit wrapped Yes/No default No (Yes exits
  w0152 at frame139/400); heal fresh/GAME5 "Nobody is wounded." window7 with action-menu frame;
  wounded temp GAME5 copy shows Russ Hospital Surgery/Field Surgery Kit/`Jason healing.`/`Press
  a key.`. HARNESS/OPEN: combat speed [015E] stored/audited, actual `0xC*[015E]` retrace/key-wait
  delays not wired into combat presentation; outtake mask/helper exposed but EA/48B7 full
  presentation path not newly wired; heal 50-retrace counted/keywait any-key, D335/4CAC(0)
  before dismiss (original keywait precedes; final state exact, timing collapsed); 4CAC
  window select-back not reflected in menu accessor for heal (panel pixels drawn); at M5.3b
  Allocate 4D57/Inspect 378D/Overhead 3D40 remained unsupported stubs at M5.3b (Allocate/
  Inspect landed M5.3c `4a01e8d`; Overhead 3D40 landed M5.3d `d92a227`).
- **M5.3a SPACE action menu + Save/Load menus landed (`b467e49`, 2026-12-25, group 65):**
  `loop.h/.c` exact incremental `0800:2C50` action menu + `0800:32B3` Load menu + `0800:35D3`
  Save menu/messages in `loop_dispatch_key`/live loop; new public `loop_menu_reset`,
  `loop_menu_active`, `loop_menu_kind`, `loop_menu_audit`, `loop_menu_window`,
  `loop_menu_state`, `loop_menu_open_action`; `LoopMenuKind`, `LoopMenuMessage`,
  `LoopMenuAudit`. Menu suspends encounter/timer loop and blocks `phase_render` overwriting;
  close repaints world+panel via `loop_world_paint_full` or clears when no map; successful Load
  replays `saveload_apply` and refreshes live cursor/unit/render/panel. `saveload.c/.h` adds
  `saveload_load_slot_status` (`OK/NO_FILE/NO_INFOCOM/BAD_SAVE`, existing `saveload_load_slot`
  preserved), `saveload_set_load_override` (test-only), `saveload_set_save_override`,
  `saveload_save_slot_path`, `saveload_save_slot`; `world.c/.h` adds `world_write_file`
  (HARNESS resolved write under --workdir/CWD); `main.c` `--dump-fb` also saves final frame
  after loop_run exits. **Exact ASM findings:** `2C50` mutates window-1 top/height (fresh
  `(14,13,25×7)`, party `(14,12,25×8)`), menu 1 rows 7/8 `yoff=0,width=25,colour=0x0E`, draws
  frame id 1; chunks DS:051F/0543/055B/0592; cursor fresh (17,6)/party (17,7); party gate any
  story slot0..3 byte0!=FF, Allocate inserted row2. `32B3` Load window3 `(1,13,11×11)` pixels
  (8,104) 88×88, no frame, DS:05C7, menu 0x28 file 0x2BCC0 `yoff=1,width=11,rows=7,colour=0x0E`,
  cursor (6,7), bar x8..95 y=(13+1+sel)*8, Cancel row6, slot rows DS:0158='1'..'6'
  (DS:0154 "Game0"→Game1..6); missing GameN clears win3 + DS:640+GameN+DS:658 + key wait;
  invalid save DS:601 + key wait; missing INFOCOM original 2913 retry loop HARNESS keeps
  menu. `35D3` Save gate `D34E == state[0x42]` before menu; refusal window7 `(14,10,25×5)` clear
  +frame0+DS:6D2+1F3D:086A 50-retrace/drain+key wait; normal window3 clear+DS:0673, menu0x28,
  no frame, cursor (6,7), Cancel row6 no key wait; no overwrite confirmation; original opens
  INFOCOM then existing GameN write-only without truncation (new via AH=3Ch), writes version
  0x0C + 0xF44 body + cursor X/Y (2+2) with per-write checks; success no message/key wait/tail
  repaint; failure clear win3, window fg4 (2 on adapter0), DS:6AD `06 0F` +key wait+tail.
  Persistent shared menu selection quirk: menu1/menu0x28 retain last confirmed selection
  across reopen (`0B5E` record +8; e.g. after Load Five next Save opens row4); `loop_menu_reset`
  resets for tests. **Tests:** group 65 `selftest_save_load_menus` 65 OK data/no-data: fresh
  7/party 8 rows all slots, exact text rows/cursors/menu records/frame ids/bar pixels, all
  action-row mappings, Load/Save geometry/cancel/wrap/ESC ignored, missing/invalid load UI,
  missing-INFOCOM HARNESS, Save failure + map-room refusal, temp write/reload/capture identity,
  real GAME5 menu load (57cr, holdings `{0,13326,0}`, cursor 0x0215/0xC035, CHAMELEON, flags/UI,
  RNG preserved), twins, unknown-byte preservation, guards/reset; 64 prior/26 BLD/fresh/HUD
  pins unchanged. Gates green: make/CMake 0 warnings, ASan/UBSan/LSan, combat_diff 209/209,
  ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots 141/141, fixture/BLD tools,
  diff-check. Real SDL temp workdir: fresh SPACE exact 7 rows; Load Five GAME5 → world 57cr
  Jason/Rex/Russ cursor; Save temp GAME3 3913 B differs GAME5 by one byte (offset 3344 D323
  0x58→0x44 live tick) proving unknown-byte preservation; tracked saves untouched.
  HARNESS/OPEN at M5.3a: non-Load/Save action rows close-clean stubs `action_unsupported`
  (3BD0/4D57/378D/1431:000A(0)/3D40; 3BD0/1431:000A(0) landed M5.3b `a8111a3`; 4D57/378D
  landed M5.3c `4a01e8d`; 3D40 landed M5.3d `d92a227`);
  refusal delay/key drain collapsed; invalid save leaves pre-load state
  unchanged (U-SAVE-4); 1631:032F(0)/28CC(1) tail disk/flush side-effects HARNESS; existing-file
  truncation differs on longer files (`fopen wb` vs write-only no truncation); no overwrite
  confirmation original; MAP1 assumption/other-map saves and D346!=0 135D:0004 endgame room reveal redraw OPEN.
- **M3.3c full 4DC7 restart correction landed (`23dd7e4`, 2026-12-25, group 64):** pipeline
  A/B test caught the stale M3.3a claim "`0800:4DC7` does not call `2DA8(4,1)`"; actual
  `reko/segments/UNBTECH_0800.asm` `fn0800_4DC7` spans `0800:4DC7..5135`, calls `2DA8(4,1)` at
  `0800:4FF8` (8 NPC stock draws + map staging) and `051B` at `0800:5094` (unit projection),
  then flags 5094. `loop_restart_new_game` kept as pre-2DA8 helper; new
  `loop_restart_new_game_full(gs,bs)` runs pre-vector + 2DA8 tail + 051B via `loop_new_game_map`
  against loaded map/runtime (missing map/NULL bs guard); `loop_death_prompt` Yes calls full;
  `loop_world_runtime()` returns mutable pointer. Startup `loop_new_game_state` exact 273-draw
  pin preserved. New group 64 `selftest_restart_4dc7`: NULL/missing-map, MAP1 16 restart draws
  (state after pre `2A D1 C0`, after 2DA8 `54 C0 A8`), `w0150=0x55`/`D346=0`, block-grid ramp
  base 0x664 len64, pos_rec/pos_save/pos_397c/pos_40aa from independent draws/tail, 051B unit0
  4004/4036/406A, twins, startup 273 pins, death-Yes staged 2DA8/block grid; 64 OK data/no-data;
  63 prior/26 BLD/fresh pins & HUD pins unchanged. Gates: make/CMake 0 warnings, ASan/UBSan/LSan,
  combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots 141/141,
  fixture/BLD tools, diff-check. Real SDL `--new-game --encounter 0x1F --death-answer yes
  --frames 200` returns MAP1 world `C45/C019`; `--death-answer no` exits frame37. Pipeline note:
  `flint-v1.1-free` built/committed the fix (64 OK) then hit free usage limit; `general` default
  moved to `opencode/deepseek-v4.1-flash-free`; Muse Ember free remains `bulk-evidence` default.
- **M3.3b combat presentation HUD/effects landed (`771aa10`, 2026-12-25, group 63):** exact
  combat HUD windows from pinned descriptor table (EXE 0x2B9B0): window 4 char (1,1) 11×11 =
  88×88 at (8,8)..(95,95), window 3 char (1,13) 11×11 at (8,104)..(95,191), confirmed vs real
  capture (two stacked boxes; top "Jason's / CHAMELEON", bottom command menu); `183B:000A` fills
  window4 force text/window3 engage prompt, `183B:14C3` fills window4 via 0DAB:18E8/window3 menu.
  `loop_battle_view_draw` draws exact windows via text-window engine (clear+1E56:03F5+frame),
  exact 10/8-item menu with 0B5E XOR bar (record3 col0x0E), shot/crit messages, fire-FX sprite
  from exact stream; audit adds hud_fnv/window rects/hud_windows/hud_menu_items/hud_menu_sel/
  fx_sprite; bars audit-only (not drawn). New battle APIs: `battle_setup_force_text` (Attacking
  force/mechs/humans strings, quirks 0800:2A69/2A7E DS:0x51B/0x51D), `battle_setup_text`
  (BATTLE_TEXT_* DS 0x3428/0x343A/0x3452/0x050D/0x3936/0x3497/0x34B8), `battle_setup_engage`
  (183B:048A..04BE; Yes no draw; No 1 raw draw (draw&3)!=0 evaded else fight+did-not-evade;
  ref draws 0x88/0x7E), `battle_shot_text`/`battle_critical_text` (\rMissed!/\r\x06\rHit /
  \rKilled him!/\rCritical!, crit shown while 0x4586 set), `battle_weapon_name` (DS:0x2ED8
  33×0x11 incl Kick), `battle_armor_type_name/max/hud_armor_text` (DS:0x4DDB/0x4E8A/Ruined
  0x1257), `battle_hud_party_text` (pilot+'s\r+mech DS:0x121E), `battle_fire_stream` (DS:0x41D8
  7C 7D 7C FF re-arm 1F6[0x18] 1000:5FBB), `battle_unit_blit_id` (stream+0x68 acting 5E8F/0xFA
  target 601E), `battle_walk_draw_pass` (TEST [bp-4],3 Tandy-only w4FBA==1; EGA every pass),
  `battle_marker_frame` ((id&0x7E)==0x7C XOR bit0), `battle_path_glyph`/`_run`/`_marker_width`
  (DS:0x3B06, 183B:1774 width 3 slots0-3/12-15 else1). No engine RNG/state changed; screen pins
  refreshed S62/S63_PANEL_FNV 0x19FE7E9E, S62/S63_REAL_FNV 0xCC4C1847; fresh pins and prior pins
  unchanged. Group 63 `selftest_combat_hud` 63 OK data/no-data; real SDL exact windows/menu/
  Killed him!, party wipe frame37, death no exits/yes restart MAP1 world; reruns byte-identical.
  HARNESS/OPEN: background outside windows/frame shape id0/menu default selection/pilot-mech
  name source/force count mapping/FX descriptor art+placement/path glyph screen placement/walk
  stream runtime populate; interactive turns, ammo/heat text, LoS, ANM clips, 24F0/2556 enum,
  room dummy FX, arena death prompt, swap menu/C6EB, 183B:0660 raw RNG draw + invasion-edge OPEN.
- **M3.3a combat loop wiring + battle presentation bridge landed (`4964d7b`, 2026-12-25,
  group 62):** `loop.h/.c` `LoopBattleMessage` SETUP/ROUND/HIT/MISS/KILL/VICTORY/ELUDE/WIPE,
  `LoopBattlePresentFn`/`loop_set_battle_present_cb`, `loop_battle_view_draw`+
  `LoopBattleViewAudit` (frames/units_drawn/last_fnv/panel_fnv/last_message/panel_unit/bars)/
  reset, `loop_set_battle_shot_path`, `loop_stage_combat_salvage_cb`/`swap_cb`,
  `loop_combat_death_pending`/`loop_combat_aftermath_reset`/`LoopCombatDeathAudit`/
  `loop_combat_death_restart`/`loop_set_death_prompt_cb`; LoopCombatResult salvage/loot swap
  fields; `BattleState.last_shot_msg`/BATTLE_MSG_*. **Victory order:** 04F9 salvage gate/body
  (183B:117C..124C) BEFORE wrap-up/scrap and 1251 tail (094B cash→swap tail→D335=0→heal sum/
  1431:000A(0)); salvage grant consumes wreck marker so wrap-up scrap sees none. **Death/
  restart:** [014A] party-wipe finish; battle clears on party death (1631:1A9F/1AE8:1BD7/
  1CD3:139A); natural/arena drivers clear g.w014A/bs.w014a and latch 0800:0496 prompt; staged
  HARNESS keeps old gate; loop_run runs prompt after synchronous BLD/combat stack, live Yes/No
  (default Yes), Yes→0800:4DC7 + world render invalidation, No→[0152]=1. **M3.3a correction
  (M3.3c `23dd7e4`):** `0800:4DC7` DOES call `2DA8(4,1)` at `0800:4FF8` and `051B` at
  `0800:5094`; pre-vector 8 inline draws + 2DA8 8 draws, then map staging + 051B projection.
  The M3.3a "does not call 2DA8 / no map re-stage" claim was wrong; M3.3c fixed it.
  **Presentation (M3.3a HARNESS panel; corrected M3.3b `771aa10`):** battle map/units
  `(rel&0x7F)<<3` (051B/2A93 formula) + 0E4B windows (mech relX 0x0B..0x27/infantry
  0x0D..0x27/relY 0..0x1A|0x18); C620 fallback, messages/shot message record. M3.3a panel bars
  (half armor 6/full14/heat 0x1E→14/0x0F→7/empty structure 0) were audit-only HARNESS, not the
  original HUD. `PARTY WIPED` was a HARNESS string (not in UNBTECH.exe). M3.3a pins
  `S62_PANEL_FNV 0x1200A640`/`S62_REAL_FNV 0x04B9A7F9` were refreshed by M3.3b to
  `0x19FE7E9E`/`0xCC4C1847`. Group 62 `selftest_combat_presentation`: view draw/units/
  bars/twins/perturb/NULL/C620/shot message; sink order SETUP→ROUND n→outcome + no-side-effect
  twins; death Yes/No/Jason/Rex/[01A8] gate/closed/NULL default Yes/pending; salvage ordering
  gate 0xF/2 draws/marker consumed/No 0 draws/scrap-before-loot/credits/15E6 swap; data MAP1
  battle frame; **62 OK** data/no-data; 61 prior/26 BLD/fresh pins unchanged. Real SDL:
  --frames 120 title INFOCOM; --new-game MAP1; --encounter 0x1F battle map+units+panel+messages
  party wipe frame37; --death-answer no exits/yes restarts 200 frames MAP1 4DC7 cursor;
  deterministic reruns; screenshots title/world/battle/after/restart. HARNESS/OPEN M3.3b:
  interactive player turns/orders (AI drives battle), exact panel layout, per-class sprite-id
  composition (1000:5EDB 0x68/6022 0xFA), beam/missile steppers, movement-path visuals, crit
  text/4586, ammo/heat text, LoS display, combat ANM clips, 183B:000A presentation menu/
  message sequence + 24F0/2556 outcome enum, room/dummy FX chain, arena death prompt while BLD
  active, weapon-swap menu geometry/C6EB. Gates green.
- **M3.2b combat residual closure landed (`0a531c5`, 2026-12-25, group 61):**
  `bld.h/.c`: `BldState.ui_3992` ([547C]/[55F8]/[559E] shared word, in BldSnap);
  `BLD_POS_4024_X/Y`/`BLD_POS_4056_Y`, `bld_pos_4024_sync(st,to_4014)`; arena case 0x23 routes
  `0629(8)` through `BldLink.mission` when present (legacy request otherwise). `loop.h/.c`
  `loop_mission_start(st,arg)`, arg8 synchronous, `scene_setup(2)` runs
  `loop_combat_arena(2,rng)`, `combat_arena_verdict` D32D, `setup_arg`/3992 staging in
  `combat_stage_from_bld`. `battle.h/.c` `BattleState.setup_arg`, URBANMECH default
  room_story_src, ORDER_FLEE 3992 write. `story.h/.c` `story_marker_unpack`,
  `story_marker_anim_toggle`. **Arena chain:** 1CD3:1082 (file 0x191B2) push8 lcall0FDC:0629;
  0FDC:07F7=0D49(0x81,0)→183B:000A(2)→jmp0745; 0FDC:0894 forces [bp-10]=1 for arg8 so world
  inner loop never runs and epilogue 0D1D in same far call → synchronous. **D32D (183B:136D):**
  [014A]==0 no write; 3772!=0 elude; [bp-0C]!=0 no write ([bp-0C] set 183B:0D09 iff D32F!=0 &&
  406A[0]!=0 && 0x900<4004[0]<0xA07); else D32D=1 cleared if C724[0]==FF; ARENA.BLD F7 21 pays
  +500/loss. **3992:** writers 183B:056B clear/183B:06D1 flee&&arg>0/1631:06EC attacker<0xC;
  readers 183B:07D0..0812, 0FDC:0C88 (mission args2-7 gate); loop mirrors 3992+credits.
  **4014/4024:** 4024=4014+0x10, 4056=4046+0x10; sites 0FDC:0D70, 183B:0067/141A, 0800:2517/
  31C8/6006…, 11B8:1725, 1CD3:2242/2267; synced arena boundary (0D49 read, 141A restore).
  **[569A]:0x65B resolved:** DS:0x569A file 0x3F84A=0x27E8 = DS:0x54F2/DS:0x2DF8 far ptrs;
  runtime 0x2965; 0x65B=0x2F0+7*0x7D=URBANMECH (EXE file 0x2B8DB, FNV-1a32 0824F0ED).
  **Marker 0x7C:** 27C9 packs D497=(x|y)>>8/D4D7=x&0x7F/D517=y&0x7F; 2A93 unpacks; 2AF7/2B0C
  toggles bit0 when (id&0x7E)==0x7C → two-frame impact animation. **40A2 write-only:** whole-EXE
  `A2 40` scan exactly 4 hits all writer stores (0DAB:1925/2230, 0FDC:2086, 11B8:1818) → no
  consumer in shipped image. Group 61 `selftest_combat_residual`: 4024↔4014 sync/NULL, marker
  pack/unpack/toggle/ring wrap, URBANMECH identity+FNV, flee 3992 arg2 vs arg0, full arena BLD
  run F5 23→0629(8)→combat→D32D→F7 21/E5 win/loss, credits, D390 alias save/restore, twins;
  **61 OK** data/no-data; 60 prior/26 BLD/fresh pins unchanged. Real SDL `--new-game` MAP1
  (`--dump-fb` P6 192015B); title→MUSIC_WAIT without keys (key injection limitation); gdb -O0
  natural encounter 183B arg0 spawn1/9 rounds/49 shots/193 draws/active 00EF0000/cursor
  preserved; ALSA non-fatal. OPEN: D55E clip identity 1AE8:1623/1639 live capture, C620 band/
  writer unification, dummy-flag live writer, 16AB presentation/manual redraw, tail scratch-gate
  attribution, unbounded no-target/193B originals (C guards kept), AI f88978, movement/0006
  parity/full 12-pass turn order, 183B presentation, party-wipe death prompt/restart (closed
  M3.3a `4964d7b`), 32AE/3750/D346 live checks. Gates green.
- **M3.2a combat integration closure landed (`cd21f72`, 2026-12-24, group 60):**
  `bld.h` unified `BLD_REC_X/Y/ACTIVE` (`400C=4004+8`, `403E=4036+8`, `4072=406A+8`), `pos_409a`
  12→24, removed separate `pos_4072`/`arena_y_403e`; `bld.c` snapshot/`104E`/arena escape
  updated; `loop.c/.h` staging applies `183B:01F8/025E` writes and mirrors 24-slot
  `409A/D55E/40A2` both ways; `world_overlay/world_anim/saveload/mission` use unified views/24
  `409A`; `LoopNaturalResult` adds `saved_positions`, `forced_engaged`, `render_map`,
  `invasion_prompt`; `main.c` group 60 `selftest_combat_integration`. **Live-world prop-0x0F root
  cause:** not staging — `--world` HARNESS origin cursor `(0,2)` makes `((x|y)>>8)==0` so
  `207F:104E` reads `0xB0B-0x11` dither tail (`0x0F`); real new-game cursor `0C45/C019` gives
  576/576 passable and natural encounters place/run; dither ruled out. `207F:1314` over all 4096
  MAP1 cursors gives identical `0x7AD` windows for 64K segment vs `0x3000` battle copy
  (`BATTLE_MAP_RAW_MAX` sufficient for MAP1). **24-slot identity:** `1CD3:283` `[5484]:400C=4004+8`;
  `183B` one segment for 4004/400C, 4036/403E, 406A/4072; `0800:0C06`/`11B8:11C6` agree; record
  0..7, story 0..3, extended 16..23. **183B args:** arg0 saves 4024/4056→D390/D392; arg≠0 skips
  save+spawner/28DB forcing engagement (`047C`); arg2 runs 1314/1DF8 map state (presentation
  18EF/0E4B/06C3 HARNESS); `[5474]:3772` drives pre-loop prompt latch. `40A2` writers only
  (`0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`); no reader in exported Reko → OPEN.
  Group 60 `selftest_combat_integration`: 24-slot stage/mirror/twins, arena args 1/2
  (`forced_engaged`, `render_map`, `invasion_prompt`, 0 spawner draws), NULL rng, data-backed live
  MAP1 natural encounter active `00A40000`/91 spawner draws/6 rejects/**0 rounds/0 shots** on corrected city map (old 12/39 was inverted-map)/
  cursor `0C45/C019`/world 1DE9 retained; **60 OK** data/no-data; 59 prior groups/26 BLD
  pins/fresh pins unchanged. Real SDL :97 default title→prompt Yes→O15→MAP1 (638 frames, DONE);
  `--encounter 0x1F` live MAP1 first natural encounter active `00EF0000`, 193 draws/16 rejects,
  9 rounds/49 shots, party wipe, RNG `27AD85`, cursor preserved; further encounters staged/
  returned without abort; `--dump-fb` 320×200 P6. HARNESS/OPEN M3.2b (closed/revised M3.2b
  `0a531c5`): 183B presentation, arena `0629(8)` auto-wire (`scene_setup(2)`/`loop_combat_arena`),
  3992 host 14C3, 40A2 consumer, 4014/4024 overlap, D55E live staging, remaining U-C11, party
  wipe death prompt/restart. **Closed M3.2b:** arena synchronous auto-wire+D32D verdict, 3992
  shared word, 4014/4024 view sync, 40A2 write-only/no consumer, [569A]:0x65B URBANMECH, marker
  0x7C unpack/toggle. Gates green.
- **M3.1 natural encounters + spawner integration landed (`b74b749`, 2026-12-24, group 59):**
  `loop.c/.h`: `loop_encounter_gate`/`loop_encounter_roll` (exact `0800:0287..02B5`: one
  unconditional `207F:0BC0` draw then `(RNG & (s16)D330)==0 && D310!=0 && D346==0`; D335
  decremented 0800:0224 but never tested; D33D/w014A/b0057/D30C[0] not gates);
  `LoopCombatSource` STAGED/NATURAL + `loop_set_combat_source`/`loop_combat_source`,
  `LoopNaturalResult`/`loop_natural_result`/`loop_arena_result`, `loop_stage_natural_bld`/
  `loop_natural_bld`, `loop_combat_arena`; internal stage/map/story/AI/outcome/restore/141a/
  bld-return/sync; `phase_timer` skips 0800 body while BLD/quiz/prompt/mission owns flow;
  `new_game_session_in/out` sync D310/D330/D335/D346; `loop_run` NATURAL; `battle.c/.h`
  `battle_setup_scan_28db`/`battle_marker_27c9`; CLI `--encounter MASK`. **D310 correction:**
  D310 is D30C[4] invasion flag, only writer 0FDC:0629 mission grading (r2 0x8ABE) when 3772
  armed (D311=1 if C724!=FF); pristine game has no random encounters until invasion; old
  "world-map active flag/writer 0FDC:1075" wrong. **28DB decoded:** center slot
  C620==8?4:(s8)C620 via 17BB+1314+1DF8, [5614/5616] step cursor, first active slot 12..23,
  budget 0x1E, origin (26,12), 1631:0006 with [458E/4590] advances, restore 2AA3; immediate
  loop-top match returns 0, in-loop reach 1. **183B:000A arg0:** saves 4024/4056→D390/D392
  stride 0x1A, clears arrays, places story 0..3 (3A26/2A) and records 0..7 C620>=8 (3A16/1E),
  spawner arg0 only, 37FE=0x0F, active scan 12..23, 28DB replaces flag, 141A. **RNG:** 1 raw
  draw per 0800 iteration (0 suspended); natural pin seed 04 03 02 spawner 92 draws/6 rejection/
  end DB D6 35 records 10/13/15 story7 WASP/active {15,18,21,23} (matches C1a reference); GAME5+
  captured battle map seed 04 03 02 91 draws/6 rej/B6 EB 1A/rec A4/story0/active A40000/28DB0
  abort; seed 10 03 02 43 draws/3 rej/C0 40 50/rec04/story01/active 00041000/28DB1 → 3 rounds/
  3 shots/final B9 D9 6B credits 57→60 D335=0; arena HARNESS 0 spawner draws/21 rounds/271
  shots/RNG B3 07 B1; traitor D330 0xFB→0x7F/C614[2] byte0=FF; real play 9 rounds/49 shots/RNG
  27AD85 party wipe cursor 0C45/C019 preserved. Group 59 `selftest_encounter_spawn` **59 OK**
  data/no-data; 58 prior/26 BLD pins/fresh pins unchanged. Real SDL :97 title→prompt Yes→O15→
  MAP1 startup 425 frames DONE; `--encounter 0x1F` natural encounter 9 rounds/49 shots returned
  world cursor 0C45/C019; `--new-game --encounter 0x1F --frames N`; `--dump-fb FILE.ppm` 320×200
  P6 192015B. HARNESS/OPEN: 183B presentation replaced by AI executor; 28DB scroll/anim not
  modeled; arena 183B(arg1/2) HARNESS not auto-wired into mission scene setup (U-C12 arena
  setup/render OPEN). **Revised M3.2a `cd21f72`:** live-world prop 0x0F was the `--world`
  HARNESS origin cursor (0,2) dither-tail read; real cursor 0C45/C019 gives 576/576 passable and
  natural encounters place/run; unified 24-slot views + pos_409a 24; 40A2 writers only/no reader
  in exported Reko; party wipe death prompt/restart later closed M3.3a `4964d7b`. Gates green.
- **M4.4a map transition + story-progress/flag closure landed (`59275a0`, 2026-12-24, group 58):**
  new `story.c/.h`: `story_prop_11ab` + `StoryPropHost`/`StoryPropResult`, crit tables
  (`story_crit_band_start/len` DS:318A/3192, `story_nib_lo/hi_test/clear` DS:316A/3172/317A/3182,
  `story_critical_text` DS:315E); `StoryMapState` + `story_map_reset/new_game/after_load/raid/
  begin_load/file_name/icon_name` (`[53D0]:0xFC/0x64`, `[5604]:0xFC`, `[53D2]:3988`, `[0150]`,
  D346); `story_npc_hi/lo_nibble/pack/timer_tick/remap`; `story_marker_append/clear_tagged/
  clear_tagged_id`; wiring only into `battle.c` marker append, `bld.c` marker clears, `world_anim.c`
  NPC countdown/remap. **Map transition resolved:** `[53D0]` exactly 10 refs (only
  +0x30/+0x64/+0xFC); `+0xFC/+0x64` and `[5604]:0xFC` are write-only — **no reader exists in the
  EXE** (absolute/ES-relative scan zero); MAP11 selected by explicit `2DA8(0x0B,4)` (0x14778) +
  different MTP (building 0 Barracks vs Training Center, slot map 0x13… vs 0x00…, X/Y except
  slot0 zero); 2DA8 sets [0150]=55/D346=0, n==0E→21/1; first n==0B loads DESTRUCT.ICN (DS:5AE)
  w4FBC=1 latch3988=1; non-0B with latch calls 0800:4621 restoring BTTLTECH.ICN (DS:A9A) and
  clears 3988; MTP read ALWAYS runs (M4.4b1 correction; old skipped n=1/0xB/>=0xE wrong; only trailing 28CC(2) conditional). No runtime tile-property writer; [0150] one writer
  pair 0x8370/0x8376 (new-game 0x32/0) + one reader pair 0x5E04/0x5E0C; D311 one absolute writer
  ৹ 0x8ACC. **11AB corrected:** budget loop (`0x129E↔0x12A7`) with 2D6 formula, crit msg when
  DS:2E38!=0/budget!=0, overkill band mark/actuator clear; prop1F sub1/6 latch +0x78, sub2/5 +0x77
  cap2, sub3 clears record +0x1F (not 0xC79B) + E484=1, sub4 163E(+0x55,1); prop20 r1>3 →
  163E(+0x53,2), else r2<=3 → +0x76/b0056 cap2 E484, r2>3 → +0x75/b0055 cap3 E484 (old docs had
  55/56 swapped); 163E RNG&3 no span modulo marks first unprotected nonzero with 0x80. Marker
  append/clear confirmed (D517 never cleared; arena adds D497==8A; 393C/3954 alias already in
  battle.c). Flag refs D333 6 readers/2 writers, D335 2 readers/3 writers; owned roles unchanged.
  NPC 24C2: D399 countdown (slot0 clamps FF when D339!=0), zero→waypoint D398>>4, arrival
  D399=RNG&1F/clear/remap `(old<<4)|lookup[old&7]`; initial values/high-nibble meaning closed
  2026-12-27f (2DA8 8 RNG draws `b8=(dir<<4)|tail[dir]`, `b9=1`; high nibble = waypoint/Talk group).
  Group 58 `selftest_story_state` in-code+file-backed; **58 OK** data/no-data; 57 prior groups/
  26 BLD pins/fresh pins unchanged. Playtest helper compile lists updated to link `story.c`.
  Real SDL/CLI: `--world MAP1`, `--new-game` MAP1 frame, `--map MAP1 --enter 0` TRAINING HALT_FF,
  title→prompt→O15→world loop; ALSA warnings only; post-O15 framebuffer repaint presentation OPEN.
  CLOSED M4.4b1 `743530c`: full 2DA8 graphics/3×3 map block/[014C], cell table 2965:0030/EXE
  0x2B2B0. OPEN: `[53D0]:0xFC` aliasing caveat, DS:2E38 source/
  4586/E484 consumers/slot>7 OOB, per-map NPC schedules/natural live 24C2 walk frames (forced render+settled state captured 2026-12-27i), D311
  reader, D333 reader branches, MAP11 tile-data diff, D390 row meaning. Gates green.
- **M4.3c cache/endgame buildings + story transitions landed (`c79055b`, 2026-12-24, group 57):**
  only `main.c` (+534); all opcodes/F5 used already implemented; `EA` remains opt-in
  `BldCondActionCb` (`cond` = ANM index, 48B7 builds "O"+decimal(cond)+".ANM"; WINSCENE
  O10–O14, raid O9). Payload corrections: HUT `ED 05 04`→0x946 (Q1 Tech +9 @0x93E), `ED 06 04`→
  0xDBE (Q2 Medical +10 @0xC8E; 0xDBE is RENDER_TEXT Medical success page, so Q3/Q4/Tellhim/
  holodisk repair/cache directions/`F4 35=1`@0x1E5F/`F4 36=1`@0x1E62 replay, exit 0x1E67; Q1
  fail F8→0x1E68 stammer page+machine guns+exit; no F5/F9/F6/EA/E9); FROB ends payload 0xDD9
  (no 0xE00+; face puzzle is HUT); ENTRANCE F7 32→0x80, F7 36@0x237→0x2BA; INSTRUCT linear 563B;
  VIEWDISK linear 3542B ends F4 32 01@0xDCE; ENDMECH F4 3F 01@0x5 + F5 2D@0xB2 (no 1000:6354/
  show-pattern); WINSCENE EA (0A,01)@0x5/(0B,01)@0xEB/(0C,01)@0x354/(0D,01)@0x4C0/(0E,01)@0xB87,
  F7 3F→0x874 else F8→0x999; FINDIT linear 720B. TRAINING correction: F4 0D 00+F5 0C@0x1BE6
  are the leave path after F8 0x1C63, not raid (raid exits 0x1BE3); raid 0x171F/EA 09 01/
  F4 24 3F@0x1BDE; pass route 0xA9B F7 01→0xFDB F4 03 00, pass table 0xFE0, 0x1C66 F1 00 +=1.
  Flags: D30C[0x30] (FROB)→0FDC:00DB viewer (consumer OPEN), [0x31]→FROB, [0x32]→FROB/ENTRANCE,
  [0x35]→HUT, [0x36]→ENTRANCE, [0x3F]→WINSCENE, D310/D311→TRAINING. Map mutation: [53D0]:0x00FC=1
  new game/load, 0x0B when D310!=0 (0800:341B); raid calls 2DA8(0x0B,4) and writes [5604]:0xFC=
  0x0B (183B:0FC0); b0057 0→1→2 via property 0x1F subcode 5 at 1631:1347–135E (cap 2), read at
  1543:00EB/183B:2657/0DAB:3393/1AE8:0336; loader consumer of [00FC] not located at M4.3c →
  M4.4a `59275a0`: write-only, explicit 2DA8(0x0B,4)/MAP11 MTP (no reader exists). Group 57 `selftest_cache_endgame`: in-code ED/F5 2D/EA/F7 32/NULL
  vectors + 26 real-BLD scenarios (HUT5/FINDIT1/FROB9/ENTRANCE3/INSTRUCT1/VIEWDISK1/ENDMECH1/
  WINSCENE2/TRAINING3) twice + carried chain INSTRUCT→VIEWDISK→FROB×2→HUT→ENTRANCE→FINDIT→
  ENDMECH→WINSCENE; **57 OK** data/no-data; 56 prior groups/26 BLD pins/fresh pins unchanged.
  Real SDL title→prompt→O15→MAP1; 5U Citadel prompt→Enter Citadel menu; ALSA warnings only;
  CLI --bld all 8 HALT_FF; --map MAP12 --enter 0 HUT, MAP14:0 ENTRANCE, MAP7:5 FROB HALT_FF;
  cache maps not on MAP1/blank HARNESS world → SDL walking into them impractical. Gates green.
- **M4.3b service/amenity buildings interactive flows landed (`7c1e262`, 2026-12-24, group 56):**
  `bld.c/.h`: weapon price table extended to **11 entries** `2,10,100,10,20,35,40,80,250,1500,
  1500`; entry10 inferno (`menu 0x12` sel2→idx10) reads u32 `DS:0x4F6C=0x05DC`=1500 (EXE file
  0x3F11C), matching payload text; entry11+ overlaps hospital 0x4F6E OPEN; D1 test updated +
  true out-of-table case. Group-55 replay harness extended (scripted RNG via BldLink, host menu
  mirrors 1E56:0B9B into menu_sel, staging stored/story/cursor/flags, assertions menu_sel/d55e/
  stored/story[0]/pos_rec[0]/pos_save[0]/RNG draws/credits/state/units, BTECH_HUB_DEBUG trace).
  New group 56 `selftest_service_buildings`: **81 data scenarios** across 9 buildings, every
  run twice byte-identical: ARMOR 16, WEAPON 10, WEAPON2 5, CLOTHES 5, REPAIR 12, GARAGE 9,
  HOSPITAL 15, ARENA 6, THEATER 3 (all branch lists in story-system M4.3b). RNG only where
  original draws (hospital 1D6 rejection, arena 48B7/137F/1441, weapon2 heal clamp). All 55
  prior groups/26 BLD pins/fresh pins unchanged; **56 OK** data/no-data. Real SDL title→prompt
  Yes→O15→MAP1 screenshots (startup 623 frames, music 1/1); `--world MAP2` panel/O15 border/
  cursor + keys delivered (map-tile draw W2/W3 OPEN); all 9 entries from real slots: MAP2:6
  ARMOR, MAP2:5 WEAPON, MAP5:5 WEAPON2, MAP2:9 CLOTHES, MAP2:3 REPAIR, MAP2:0 GARAGE, MAP2:4
  HOSPITAL, MAP2:1 ARENA, MAP6:7 THEATER; 7 end HALT_FF, REPAIR/HOSPITAL ERR_OVERFLOW only
  under headless always-Enter auto-driver; no fatal audio (ALSA warnings). HARNESS/OPEN
  unchanged: delegated UI bodies (0FDC:13DE/15E6, 1431:000A presentation, 11B8:0002/080A/0925,
  207F:104E, 1543:0C72, mission host 0FDC:0629), arena steal/confiscated deposit flags
  host-staged; price entry11+ OPEN. Gates green.
- **M4.3a story-hub buildings + post-raid branches landed (`42e2687`, 2026-12-24, group 55):**
  `bld.h/.c`: `BldRoomHandlerCb` (E9), `BldCondActionCb` (EA), `BldState.room_handler_cb/ctx`,
  `cond_action_cb/ctx`, `cond_block`; E9 calls hook with handler byte (`0FDC:04CC`→
  `11B8:0D58(idx)`); EA consumes both bytes and calls hook `(cond,action)` iff
  `cond_block==0` (`0FDC:0494`, `[5462]:3938==0`); legacy trace/default record-only/loop guard
  unchanged. **Correction:** `D30C[0x0E]` is NOT a stored raid flag; F5 case `0x0E`
  (`1CD3:0AF2`) writes occupied unit-slot count 1..7; BARRACK2/PARTY/MAYOR/JAIL post-raid gates
  test that count after their own `F5 0E`. Findings: CITADEL state[1]!=0 "quite successful",
  ==0 "a bit of a disaster"; congrats path state[6] 1→2 no 0x16 write; first-visit only sets
  0x16=FF. BARRACKS sleep blocked when state[0]!=0&&state[1]==0, allowed state[1]!=0. JAIL F5
  0x28 D334=state[0x28]=1 iff w014A==0; "newly-acquired Stinger" line only w014A!=0 (both
  tested). MAYOR F5 0x2F clamps unit0 HP C623 (unit+0x0F) 9→5 not D30C. LOUNGE Rick event
  requires state[0x2E], sets 0x2D=0,0x2E=0,0x2F=1 device. PARTY gates 0x1C/0x1D and EA(6,1)
  Rex rescue; F5 0x1E draws via existing 104E model; no RNG in other hub scripts. Group 55
  `selftest_story_hub_buildings` 38 real-BLD scenarios + vectors, deterministic twice, **55
  OK** data/no-data; 54 prior groups/26 BLD pins/fresh pins unchanged. Real SDL title→prompt→
  O15→MAP1+loop run; `--map/--enter` all eight hubs (MAP1:1, MAP1:6, MAP11:0, MAP2:2, MAP2:7,
  MAP2:8, MAP4:6, MAP3:5); 5 HALT_FF, CITADEL/COMSTAR/LOUNGE/MAYOR loop on always-index-0
  answers; no fatal audio (ALSA warnings); no screenshot tool/WM in that run. HARNESS/OPEN:
  scripted F9/F6/number answers host, E9 hireling UI & EA 48B7 presentation host hooks
  (args/counts tested), `[5462]:3938` identity OPEN, case 0x0C runtime tables host-staged.
  Gates green.
- **M4.2b BLD runtime hardening + sound hooks landed (`54bbcbc`, 2026-12-24, group 54):**
  `loop.c/.h`: strict dispatch pause HARNESS API `loop_bld_set_dispatch_wait(int)`,
  `loop_bld_dispatch_wait/pending/case/is_outer/result`, `loop_bld_complete_dispatch(int)` (default
  OFF preserves faithful auto-resume + 26 pins; `BldState.yield_dispatch_case`); wait phase
  `loop_bld_set_wait_phase`/`loop_bld_wait_phases` + `BldLink.wait_phase`/`frames_phase0/1`
  (F2 50, FB marker 30, FB buffer 1); demo recorder `BldLink.demo_recorder` (`[56F2]:458C`),
  `key_record(ctx,key)`, `demo_keys_recorded`/`demo_h_remaps`. `audio.c/.h` `audio_set_cue_cb`,
  `audio_set_enabled`/`audio_enabled` (`[015C]`), `audio_last_cue`; `battle.c/.h`
  `BattleSoundCb`/`battle_set_sound_cb`.
  **Corrections:** `0x48↔F10` wrong: `1F3D:0287` compares AX to `0x68` ASCII `'h'` → rewrites
  to `0x48` ASCII `'H'`; `207F:0B8A` negates extended keys (`AL=0→AL=−AH`), F10 is `0xFFBC`,
  not `0x68`. `1F3D:0259`: `[3938]!=0` scripted buffer `[39F8]`/`[0A0]`; `0x48` → `1F3D:0006(0x1E)`
  then next byte; `207F:3BDC` ready → `[0152]=1` + consume real key; one retrace; `0x50`→`[0152]=1`;
  `[3938]==0` → `207F:0B8A`; if `[458C]!=0` store at `[39F8]++` repeat while stored byte `0x48`.
  `[458C]` only written 0 (`0800:51E0`); `1E56:0B5E` forces menu cursor 0 when `[3938]|[458C]`
  (host menu HARNESS). `[32AC]` read only by `1F3D:0006` (pushed to `207F:0B40`), set 0 at
  `0DAB:0B95`, 1 at `0DAB:0C7E`; phase0 waits active→inactive, phase1 inactive→active; F2
  `1F3D:086A`=`0006(0x32)`+`0800:2A2B` does not set; FB marker `0x1E`, FB buffer 1. E4
  `0FDC:0599`→`0800:19BF` guards `[015C]` (image initial 1 DS:0x15C/file 0x3A30C) then
  `1000:7C52` (`1FC5:0002`), 0 RNG; `[015C]` toggled by options (`xor byte [015C],1`,
  `0800:3CE4`). 19BF sites: 0800:4A7A=0C, E4=operand, 11B8:1739=0E, 135D=0F/10/11/0A,
  1631:1A13=12, 1AE8=0D/03/05/06/0B/01/09-or-02/04/08/07. E4 event bridge plays when sink;
  without sink legacy/one-shot/scripted calls `audio_play_cue` directly; hit cue 4 (`1AE8:1A14`)
  via `battle_set_sound_cb`. Strict pause defers F5 dispatch/post-FF outer 0x0E; complete supplies
  recorded value -> `loop_bld_post_ff_result`; cancel restores faithful path once; mission
  dispatch keeps own wait; reset on stage/unstage. Tests group 54 `selftest_bld_runtime_m42b`
  **54 OK** data/no-data; 53 prior groups/26 BLD pins unchanged; pins DE4150AE/89554320/
  96CB3402/7DF2D70B unchanged. Real SDL default title→prompt Yes→O15→MAP1+loop_run; --new-game
  MAP1 terrain/panel/sprite; --world MAP1 movement/prompt/enter BLD; --bld TRAINING pin
  EC9BC5AB/3A8BAEE2 unchanged; no audio device safe. HARNESS/OPEN: strict pause HARNESS only;
  `207F:0B40` hardware retrace host-only, probe phase defaults 0 boot not modeled; `1E56:0B5E`
  cursor reset host menu; other 19BF presentation sites not run by C model (range cues, 19FE,
  1C7A, 1CA3, 48B7(0,0), 11B8/135D/1631 UI) OPEN; leaf/PIT timing HARNESS; SDL options toggle
  of [015C] not wired (`audio_set_enabled` hook). Gates green.
- **M4.2a BLD helpers/tails/contract bodies landed (`2a8b323`, 2026-12-24, group 53):**
  `bld.c/.h`: `bld_disp_arena_137f`/`bld_disp_arena_1441` record `[54EC]` staging writes
  (`arena_stage_n/off/val`, cap24), 1441 stores `(draw&3)|0x40`; `bld_disp_152f` (save/clear/
  restore, cursor D10/7024→D00/7014, C620[0]=8, nested 0629(9), [014A]!=0 fills first empty
  story slot from STINGER template 2965:3EA file 2B66A FNV CAC424B6, i=5→6 quirk; [54F2]==2965
  inferred); STINGER `s_mech_stinger`; `bld_disp_1467_0002` (arg1 resets C620=8 + story
  +79/+7A=FF; arg0 rebuilds C620; both stage menu17 top=text_y rows=occupied+1 then
  text_y=0A); `bld_disp_1762` ammo-purchase screen (party menu 1467:0B98, scan story
  +33..+55 ids 10..20, process 18/>=1A, capacity C78F-C74B, qty 1543:0CDE, per-round price
  DS:2046+id effective DS:2060 0A 0F 19 1E 1E 3C 50 for LRM5..SRM6, 18 constant2 skips table
  read, no RNG); `bld_party_menu_model`; `bld_number_edit` prints buffer each pass + records
  1F3D:01FB erase geometry (num_rect_*/num_col_base/num_row_base/num_width, x1=(39A0+3748)<<3,
  y1=(39A4+374E)<<3, x2=((39A0+3990)<<3)-1, y2=y1+7, colour0), public `bld_number_input`;
  `BldLink.combat_setup` (`BldCombatSetupCb`) for 183B:000A; BldState mission_pending,
  battle_setup_arg/calls/rng/stage/window, party_cur_story/points, pos_3988;
  `BLD_PRINT_AMMO_TEXT`/`BldAmmoText`, `BLD_PRINT_NUM_EDIT_BUF`. `font.c` `text_menu_set_top`
  (+2). `loop.c` `bld_menu_cells_in` syncs top/rows/selection; outer epilogue runs
  `world_panel_draw(clear=arg)` for 4CAC(1). **Corrections:** 1441 value3 is **7 draws**
  (bx=4..0x34 step8 cmp0x3C file 0xE3C2) → ledger **0/5/10/7** (old 0/5/10/5 wrong); arena
  value3 total 9 draws (48B7 1 + 137F 1 + 1441 7); 137F writes value1 7B/value2 12B/value3 9B
  (1AD9/7 cells/1CD9); 1762 is ammo purchase (not position/state); 135D:0004 tail
  [4FBC]=1/[3988]=2/C620=8, nested 0008(17)/0AB6 OPEN; D118/3248 no readers in exported Reko
  (OPEN); 183B:000A argFFFF [bp-6]=1 skips 0490; 0660 only 14C3 result neither0 nor2; 0818
  only no 14C3 result + all4 story slots occupied; 0EC2 only [374C]!=0 storing draw&1; 0490
  RNG one draw &3 skip if 0; 17B9 re-verified + 0B5E initial selection wrap. Tests group 53
  `selftest_bld_helpers`; **53 OK** data/no-data; 52 prior/26 pins unchanged; pins
  DE4150AE/89554320/96CB3402/7DF2D70B unchanged. Real SDL title→prompt→O15→MAP1+panel+mech
  intact; corrected-map Training route Training Center training text/stats back to MAP1; no corruption; 0x0C
  headless `--map MAP2 --enter 7` LOUNGE.BLD 197 dispatches text FNV CF0F5249 trace B411282D;
  M4.1 arg0 not re-run SDL. HARNESS/OPEN: full 183B:000A battle driver host callback only;
  [54EC] graphics-buffer identity; 1762 party-menu formatter (closed 2026-12-27l)/damaged-weapon OOB (closed 2026-12-28b); 1467
  interactive assignment/nested 0008(17); endgame 135D room graphics chain/0AB6; D118/3248; 0x0C runtime
  4602/A461/A561 buffers, D319>15, menu-0x14 host window; 0CDE source-table identities
  39A0/39A4/3990/host rendering; strict dispatch pause (later landed M4.2b `54bbcbc`). Gates green.
- **M4.1 `0FDC:0629` mission engine + TRAINING routing landed (`e03ac64`, 2026-12-24, group 52):**
  new `mission.c/.h`: `MissionHost` callbacks (rng/key ready/read/normalize/drain/dispatch/
  move/wait_key/wait_frame/draw 1314/18EF/051B/06C3/240B/24C2/086A/clear_text/print_ds/
  window/frame/action 48B7/scene_setup 183B:000A/unit_draw 11B8:16B2/terrain_32ae/flag_3992/
  once_4594/arg_3ff8/reload/set-get_398e), `Mission` state with original locals + display
  arrays; `mission_begin/step/grade/spawn/place_cursor`, `mission_roll_19f3/19dd`,
  `mission_training_route`, `mission_mech_template/140e`, embedded tables/text. `bld.c/.h`
  `BldLink.mission` F5 case 0x01 tail yields/resumes, no hook keeps old UI request/pins.
  `loop.c/.h` `loop_mission_*` real host wiring, `loop_mission_stage/set_enabled/step`
  (enabled by `loop_run`; off default HARNESS). Verified prologue `0xB7E9`, jump table
  `0FDC:086F` file `0xBA2F`, DS:1632/163A spawn anchors, DS:1642/164E offsets, DS:165A
  `{0,1,3,5,10,14,20}`, DS:13E2 stride 4, DS:140E, 10 strings, mech records 2965 file
  `0x2B280`, C918=story[4]/C995=story[5]; RNG exact (19F3 rejection/19DD, 0D49 2 draws
  + reserve 6/19DD/%14 etc, arg1 &7, arg3 &3+3, arg6 coin, grading args5-7 coin). Routing
  payload bytes 0xA87..: fail 0xAA4, pass 0xFE0, briefings 0x219, mech 0xA3F/0xA72
  (Locust leaves state[2], Wasp=1, Chameleon=2), raid 0x171F, pass epilogue 0x1C66
  (state[0]++), fail 0x1C69; state[1]=D30D; pass clears state[3]/fail increments it.
  Corrections: stat-write claims fixed (arg1 C61C, args>4 C61B/C61C += RNG&1 when signed
  <4; pass args2-7 iff C724[0]!=FF && 3992==0; D30C[3] fail count damped 0..6 by 0D49);
  JSON opcode annotations shifted +2. Real SDL `--new-game --quiz-cracked`: corrected-map Training route
  Training Center → Yes → 8×Return quiz → arg0 mission; 74R+11D reached corner
  0C78/C07C done=1 ticks127; 59L+45U back → graded `MISSION DONE arg=0 ticks=201 pass=1`,
  BLD resumed 0x1C6B; final frame identical clean build. Pins unchanged DE4150AE/89554320/
  96CB3402/7DF2D70B; all 51 prior/26 BLD pins intact. HARNESS/OPEN: 183B:000A/48B7/16B2
  host counters, 3992/32AE/398E/3772/0090 roles staged, blocking 0259 wait non-blocking,
  0D1D alias not ported, in-mission trigger suppressed, arg9 geometry/display aliasing,
  OOB guards, post-raid Citadel BLD, IVT/458C. Group 52 `selftest_mission`; 52 OK
  data/no-data (45 skips no-data); gates green.
- **M2.4 world traversal passability/deep-water/formation/scroll landed (`1dcc5ba`, 2026-12-23,
  group 51):** `world.c/.h` `world_passable` (strict `prop < gate`), `world_tile_prop`,
  `world_cursor_tile_x/y`, `world_deep_mask/slot/water` + `WORLD_DEEP_WATER_MESSAGE`,
  `world_step_prop_index`, `world_step_blocked`, `world_formation_delta`,
  `world_direction_label`, `world_check_building_trigger_exact`, `WORLD_GATE_DEFAULT 0x55`
  (`2DA8` gate 0x55, `135D` 0x8B/0x21). `map_window.c/.h` `map_window_prop`,
  `map_window_cursor_word_step/step` (exact `207F:158C/163B/16E3/17C5`: Y before X; X page
  high byte ±1 clamp 0/0xF; Y page high nibble ±0x10 clamp 0/0xF0; page change flat-shifts
  3×3 grid, rebuilds 3 cells, re-derives 1886 shadow, writes 2DA8 queue; `104E` refactored on
  `mw_18d8`). `loop.c/.h` exact traversal `world_traverse_exact`, `[015A]` repeat
  (`loop_world_repeat_key`, breaks only on D55C, not property block; 00EC clears D55C),
  `loop_world_set_cursor/gate/repeat`, deep latch/message/segment_mut.
  **Corrections:** party trigger loop (`400C/403E/4072`, 1DCA..1E63) compares X **exact** and
  Y exact; the old X±1 window is only the story/NPC loop (`4004/4036/406A`, 201D..20CF), which
  checks gate before trigger (party does trigger → gate). Formation tables 0x464/0x47C party,
  0x45C/0x474 story, file 0x3DBC6, slot0 (0,0) → **unit0 == cursor** (old cursor+(0,−2)
  wrong); 191B masks 0xF7F/0x80/0xF07F/0xF80. Property index identity proven: x=
  form_dx+dx+0x1A, y=form_dy+dy+0x0C, row ((y&~1)>>1)*0x18 DS:48C, col sar(x-0xD,1), parity
  +1/+0x18 added to [09ED] lands cursor window cell. Deep water (`1C12`): block-edge-only mask
  bits 1/2/4/8, `DS:4A0` {0,5,3,0,7,8,6,0,1,2…} slot, `1DE9:7A4+slot == 0x0F` from `13D9`
  grid1|grid2 (not per-tile property). Direction labels `DS:160` → `DS:1AA` `"\rNorth"`..
  `"\rNorthwest"` (seg 0x36DB); print wiring landed 2026-12-27c. Pins unchanged (DE4150AE/89554320/
  96CB3402/7DF2D70B). Real SDL: 5U Citadel prompt → Citadel; corrected-map Training route Training Center prompt →
  quiz; Right moves 22359 map px, left panel 0 px identical; deep water not reachable on fresh
  MAP1 (no 0x0F block code; GAME5-era coastal grids only). 2DA8/1DA8 queue drain body
  ([53D0]+30 ramp) was later ported (M4.4b1 + 2026-12-27b page-transition sync); direction-label print landed 2026-12-27c; 2C50 SPACE stub (closed M5.3a); per-scene t0150
  writer; exact-mode prompt deferred Yes/No; D55C transient deep latch vs WorldTrigger latch;
  interactive GAME5 load not re-run (group 45 covers). Group 51; 51 OK data/no-data (43 skips);
  gates green.
- **M2.3c 1732 facing/walk streams + 240B tile animation + 24C2 NPC wander landed
  (`4e90ba0`, 2026-12-23, group 50):** new `world_anim.c/.h`; corrected 1732 semantics
  (`0xFD n` stores n at 396C+slot direction marker & returns next byte—no skip; `0xFE n`
  subtracts n from [1F6]; `0xFF` latent loop bounded in C); facing table 16 streams×8B
  (128B) file 0x2B4F0, DS:25A 0x270+8d slots0..3 / DS:27A 0x2B0+8d slots4..B; 4DC7 ptr
  0x270/0x27E8. **3092:D582 identity closed:** Reko segment immediates +0x800 high; raw
  0800:320B dx=0x2892; ANIMATE.ICN→049D nibble→0572 in place (0x780 words→0xF00B)→0A76
  to 2892:D582; phase0 0A9F on BTTLTECH A400 matches live 11:55 A400 0 diffs all planes.
  DS:4B0 tiles verified file 0x3A660; direction-label consumer pinned 0800:00B3..00E3
  printing DS:1AA strings (UI wiring landed 2026-12-27c). `world_anim_expand_0572/source_from_animate/
  tile_0a9f/apply/240b`, `world_anim_stream_init/next`, `world_anim_facing_key/
  direction_for_key/sync_party`, `world_anim_npc_24c2`; loop per-spin/arrow/ANIMATE/MTP
  staging. Pins unchanged (DE4150AE/89554320/96CB3402/7DF2D70B) as anim runs in
  phase_render. Real SDL arrows scroll (Left 249156 px changed); tile anim not observable on
  any shipped MTP (no composed prop matches animated A400 id); fresh party sprite doesn't
  walk-animate because 4DC7 leaves story byte0 FF (exact). OPEN/HARNESS: 1631:0006 host cb,
  D1F9 writer (closed 2026-12-27f: D1F9 aliases D399 b9; 051B draws only when b9==0), 240B/24C2 world-path only, 3988 guard 0 producer, CGA 28A8, party facing
  slots story-gated, 409A tail aliases (closed 2026-12-27i), 0xFF bounded, 4DC7 D55E-by-story block/0x27E8
  runtime alias. Group 50; 50 OK data/no-data (86 skips); gates green.
- **M2.3b MECHSHAP 376 sprites + 0377 blit + 051B/2A93 overlay landed (`160141e`,
  2026-12-23, group 49):** new `world_overlay.c/.h`: `mechshap_load(_sheet)/desc/reset`,
  `MechshapDesc`, `world_overlay_blit` 0377 (4-plane/bit/clip/row_trim), `marker_add`
  27C9, `world_overlay_markers` 2A93, `world_overlay_units` 051B, `formation/191B`,
  `WorldOverlayState`. `render_world_paint_overlay` overlays AC00 before 06C3 commit;
  loop load MECHSHAP/overlay runtime/`--render-world`; panel preserved. Verified 070A
  header rows/cols/data rows*cols*4 with expanded 0572 staging & 0xA0 pitch, all 17 ranges
  376 ids contiguous; MECHSHAP 16918B fmt02 sheet FNV ADBB8393; 376 ids extracted; sprite
  FNVs 0x92..9D pinned. **Corrected 2026-12-27:** 051B:068F party layer uses
  `409E[i]=409A[4+i]` + `D562[i]=D55E[4+i]`, so fresh party slot0 = `0x10 + 0x96 = 0xA6`
  (8×8 on-foot), not 409A[0]+D55E[0]=0 (Locust); the earlier id-0 note was wrong slot
  indexing. Fresh pins: map-only DE4150AE, map+overlay 89554320, +panel 96CB3402 (CLI md5
  c0067d44…), panel 7DF2D70B; overlay diff exactly 32 px inside 8×8 at (208,96),
  reconstruction byte-exact. Real SDL on-foot visible/pixel-identical; Down scrolls, Up
  restores 0 diff; credits 35→50. Group 49; 49 OK data/no-data (83 skips). OPEN: W3a closed
  2026-12-27, cull borrow, [398E]/[3C42] as desc0x92, D1F9 writer (closed 2026-12-27f: b9 alias, draw when b9==0), 409A slots>12 treated0,
  CGA 28EB, GAME5 marker pin.
- **M2.3a world left EGA panel + O15 window persistence landed (`867ac43`, 2026-12-23,
  group 48):** new `world_panel.c/.h` ports `4CAC/4AA6/4BC1/1FDF/3BD2/1F3D:031C/01FB`
  (BDC row13, party/pilot rows col1, 6×14 bars col72/80/88 outline0E/fill0A/damage4,
  C-Bills row22/green row23 width-10), O15 persistent window4 `(8,8)` 88×88; loop
  `world_paint_full`/`--render-world` include panel; startup panel draw/O15 sync/prompt
  retained during O15 (matches title_key). FNV gates matched: map_mcp `a50bcf3d`,
  game5_loaded `76b828f9`, title_key/O15 frame3 `fa254ea7`; walk1 `af82112f` matched
  (direction-label consumer landed 2026-12-27c). Full map+overlay+panel pin `96CB3402` (map-only `DE4150AE`; earlier
  map+panel-only `C2029B6C` superseded 2026-12-27), fresh left panel `7DF2D70B`; real Xvfb/SDL prompt+O15+panel/MAP1+panel/GAME5
  load verified. OPEN: pilot ids>10, CGA branch live, damage overlay capture, other window4
  writers beyond O15/direction label. 48 OK data/no-data (38 skips no-data); gates green.
- **M6.2a sound cue sequencer + `E4` hook landed (`da51c2b`, 2026-12-23, group 47):** new
  `audio.c/.h` loads `DS:0x5008` EXE file `0x3F1B8` (18 entries; starts 0,10,20,30,40,50,71,
  88,112,122,132,156,173,200,252,273,294,304; zero fill word313) + exact 1-based entry
  resolver/command walker, projects `AudioTone{divisor,hz=1193182/div,ms,op,flags}`. Exact
  commands/order/divisors (cue1 sweep 500..1490 step10→2386..800Hz; cue6 8 events 596→119Hz;
  cues15/16 120/180 events; total 10153; capped 4096 stored). `loop.c` BLD `E4` event
  calls `audio_play_cue(arg0)`; main loads table at title hand-off/--new-game/--world and
  feeds SDL square-wave backend; API for future combat `0800:19BF`. HARNESS/APPROX:
  duration=iterations×1µs nominal clamp2–2000ms / 2s normalization; ops1/3/4 CLICK events
  simplified; `DS:0x15C` guard; runtime `0x5006=(w3FF4-4)/6 min1` calibration; exact
  PIT/Tandy timing OPEN. 47 OK data/no-data (35 skips); all gates green.
- **M2.1/M2.2 block grids + phase_render MAP1 paint landed (`465cf0a`, CLI fix `b95f11f`,
  2026-12-22, group 46):** `map_window.c/.h` explicit-segment dither/104E/0BFB(0D07/0D79/
  0DF8)/1886/11BB/ramp; `render_world_paint` 1314→18EF→06C3/245C/24D7→chunky; loop
  world_render_init/paint/CLI; phase_render paints MAP1 when w014A!=0 and UI not owning g_fb;
  `WorldMap.raw_tiles` retained for 0x101D; A400 cached BTTLTECH.ICN; static EXE segment
  template. Verified 104E list vs v2 byte-exact; 1314 prop 576/576; dither C4701A84; fresh
  MAP1 frame FNV DE4150AE deterministic/cursor-sensitive; coherent 11:55 plane hashes
  reproducible (A400 65552D71/animated 15B, chunky FA1BAA06, map 3622A872, left A50BCF3D, AC
  strip 97F0EE3E, 24D7 identity); real Xvfb/SDL default title→prompt Yes→O15→visible MAP1
  terrain, Right scrolls/paints; left panel black. CLI `--render-world` fixed to seed 256-draw
  dither (PPM md5 688fcf0a…, pixel FNV de4150ae; prior b417… garbage). OPEN/HARNESS: exact
  fresh-frame differential vs coherent W3a capture; 0x9F9 index high byte/fill values; B0B
  2-D geometry; party-marker bounds/[53D0]:30+si table; left panel cols0..12; cursor/unit/
  marker sprites; tile/NPC animation; palette 0525; 0x101D overlap; A400 cache/session;
  static template from EXE. Group 46; 46 OK data/no-data (34 skips no-data); gates green.
- **M1.4 live GAME1-6 save load + capture/write subset landed (`b51a305`, 2026-12-22, group
  45):** new `saveload.c/.h`; `saveload_load_slot/path`, `saveload_apply/capture/
  capture_base/write_path`, `saveload_candidate/find_slot`; main `startup_load_slot_cb` wired
  via `startup_set_load_cb`. Maps C614 units, C724 story (range corrected C724..CB0B),
  D30C state + GameState aliases (D310/D320..23/D329/D330/D335/D33F/D340/D343..45/D346),
  D390 8×0x1A `BldPosRec` mapped fields (x,y,w4,w6,b8,b9; tails opaque), D370/D374/D37C
  credits/holdings, D450/D451 flags, D452..455 stored, D456 id, D457/D497/D4D7/D517 marker
  arrays + D557 index, cursor footer; post-load fixups d55e/chameleon 0/0x92, pos_409a/
  396c=0, stream_0216=0x270/0x2FE8, ui_*/D33E, HARNESS 051B cursor stage. Raw body retained
  → all GAME1..6 load→capture→write byte-identical with unknown bytes preserved; GAME5 pins
  57 / {0,13326,0} / 0x0215/0xC035 / CHAMELEON / D450=1 / D456=4 / D557=14 / threshold
  0x0BB8. Path search original/saves/GAME<N> → Game<N> → GAME<N> → Game<N>; INFOCOM.CMP
  required; RNG not in save/not restored (boot post-273 AA 81 50 then O15 draw); no map id
  → MAP1 assumed (all six cursors fit). Real Xvfb/SDL flow verified: INFOCOM→title→N→load
  question→Yes→Down×4→Return GAME5→O15→loop at loaded state. OPEN/HARNESS: invalid save
  original DS:0601 message+keywait then pre-load state vs C stays menu; post-load 104E/2DA8/
  1DA8 redraw; [53D8]:3920, [53E6]:02F8; D346!=0 135D branch; visibility opaque (mapped M5.3d
  `d92a227`); D118/D138;
  pos_rec/state aliasing; full Save/Load action-menu wiring M5.3 (closed M5.3a `b467e49`). Group 45; 45 OK data/no-data
  (33 skips no-data); gates green.
- **Audio policy (decided 2026-12-22, user-directed):** audio is a small part of the game
  and will be reproduced in **rudimentary SDL2 square-wave form** from original data:
  `WWOODBT.SIF` title stream (`204B:0298` PC tick path) and the already-decoded
  `DS:0x5008`/`0800:19BF` cue table + `E4` effects. SDL2 audio callback/queue with a tiny
  square-wave voice list `{freq=1193182/divisor, duration_ms}`; `--mute`/failed-device/
  headless falls back to silent; exact PC-speaker PIT/Tandy/SN76489 timing is HARNESS.
  Selftests validate SIF/cue parsing/event order without an audio device; real play checks
  audible tones/`--mute`. See [`../btech-c/PLAN.md`](../btech-c/PLAN.md) audio policy + M6.2;
  supersedes “audio silent/WONT_DO” notes.
- **C startup platform policy (decided 2026-12-22, user-confirmed):** skip 1988 boot
  hardware/disk questions (no adapter prompt — fixed EGA/VGA 320×200 16-color `w4FBA=2`;
  no floppy/HDD/disk-drive prompt or disk-swap messages; assets read directly from the
  project/data directory). **Boot/title audit verified the original order (2026-12-22):**
  `INFOCOM.CMP` static (~700 retraces/key skip, no music) → `BTTITLE.CMP` + `BTBORDER`/
  `TINYLAND`/`MECHSHAP` + `ANIMATE.ICN`/`BTTLTECH.ICN` atlas → `0800:476D` `WWOODBT.SIF`
  PC-speaker music (tone/sequence; wait key or end) → key: `2A2B` drain + `4DC7` reset →
  window 6 copyright + **`Is this your first time playing BattleTech?`** (default Yes) →
  No → **`Do you want to load an old game?`** → Yes `32B3` load menu (window 3, One..Six/
  Cancel) → `51E0` `0000(0)` → `48B7(0x0F)` **`O15.ANM` door/fist animation** in top-left
  window 4 (88×88 at (8,8), 6 frames shown, ~146 retraces) → main loop on MAP1. Thus the
  door animation is played AFTER the prompt answers (not between key and prompt as the
  user remembered); `25 13 90` seed/`3938=1` belong to the attract no-key `51F9` path.
  Platform policy skips only the 1988 hardware/disk questions. Slice 1A/1B currently jump
  to MAP1/Training; the upcoming startup slice implements title → prompt → load/O15.
- **Slice 1B Training written quiz + TRAINING opening landed (`737b084`, 2026-12-22, group
  42):** new `training.c/.h` implements `1467:08A8` quiz: gate index==0/D320==0/(3938|458C)==0
  before `1D30` BLD load, nonzero abort; BTSTATS.CMP background; window6 intro + 50-retrace
  delay/drain + key wait; 3 dedup `RNG%10` picks; window8 + `"Identify this 'Mech part:"`;
  20 answers via direct `00D5` col0/row i+4 fg15/bg0; silhouette four `031C` fg15 rects +
  `01FB` mask from `DS:28C4/28D8`; menu `0x25`; correct table `DS:28EC` `[2,4,5,7,8,10,18,
  15,0,16]`; pristine fail text + `D320=0xFF` + key wait + abort; `--quiz-cracked` models
  local `0x104DE=0xEB`. TRAINING.BLD opening through `F5 01` verified (greeting, Yes/No
  default Yes, No decline, briefing F2/FB, menu 7 default Locust, Wasp selection, Wasp
  template/story0/1 raw RNG/48B7, `D320=0xFF`, mission fail text, return); persistent
  new-game `BldState` carried into staged BLD session + synced back; `phase_render`
  heartbeat suppressed while prompt/quiz/BLD owns `g_fb`. RNG pins startup `AA 81 50` →
  quiz `D5 0A 85` → second quiz `FA 54 2A` → 48B7 `FD A8 55`; dedup seed `0F 00 00` picks
  `5,7,8` in 4 draws. HARNESS/OPEN: `28CC(1)/00D1/[4594]/0260/1FBE/4CAC(1)` presentation,
  `3938/458C` downstream demo key-buffer, D320 alias across active session details, F5 0C
  key waits no-op, ESC not routed (quits), `0FDC:0629` mission engine body later landed M4.1 `e03ac64`, world map
  W2/W3 OPEN. Group 42 `selftest_new_game_training` (42 OK data/no-data, 21 skips no-data;
  41 prior groups/26 BLD pins unchanged). Gates green (make/CMake 0 warnings, ASan+UBSan
  clean, diffs 209/209/AI/full-loop/ledger/live_shots, fixture/bld_tools).
- **Slice 1B user-play verification + retrace pacing/clear fix (`cecc79e`, 2026-12-22):**
  real Xvfb/SDL/xdotool play revealed the uncapped loop decayed `D320=0xFF` in milliseconds
  (original: one decrement per active spin; later corrected 2026-12-27g: active spin is
  11 vertical retraces via the main-loop idle counter, so 255 spins ≈ 40 s idle, not
  3.6 s). `platform.c/.h` adds
  `plat_wait_retrace` (14 ms ≈ 70 Hz, matches `1F3D:0006(1)`) called per `loop_run`
  iteration; real play then verified pristine wrong answers (row 19 ×3) → *"That was
  miserable…"* → back to map → quick re-entry during cooldown skips quiz and shows
  TRAINING.BLD *"Greetings, cadet Youngblood. We haven't prepared the training course…
  Come back later…"*; cracked pass → greeting/Yes → briefing (50-retrace wait obeyed) →
  mech menu → Wasp → mission fail text → back; No branch → decline text. Also clears `g_fb`
  to black placeholder on prompt answers/quiz fail/BLD return so stale UI does not overlap
  (original repaints map each retrace; W2/W3 OPEN). No selftest count change; all gates
  re-run green.
- **Boot/title → first-time prompt → save-load audit (read-only, 2026-12-22):** recorded in
  `docs/engine/main-loop.md`; byte anchors `0D27` file base 0x8670, `0800` offset+0x3400,
  `204B` 0x1B8B0; `WWOODBT.SIF` 4352 B PC-speaker music sequence via `204B:0306/02E4`
  (old duration ~956 s PC / ~1195 s Tandy corrected 2026-12-27h: PC 59.744 s via PIT0 0x0FFF 4 ticks/byte; Tandy 4 bytes/20 ticks ≈74.67 s; Tandy audio HARNESS); `O15.ANM` fixed caller `0800:0023`,
  window 4 (1,1,11,11) 88×88 at (8,8), header stop at frame 6 (0..5), ~146 retraces, no key
  poll; prompt window 6 (14,1,25,23) copyright strings + `DS:0C0D` first-time + `DS:0C39`
  load question (default Yes; Y/N/Enter/Space/Left/Right); load menu `0800:32B3` window 3
  (1,0x0D,0x0B,0x0B), strings `DS:05C7` One..Six/Cancel, menu `0x28`, Cancel→`35AD`,
  checks `INFOCOM.CMP` + version `0x0C` (else `DS:0601`), reads `0xF44`→`3092:C614` + 2
  cursor words. Corrections: O15 not static orphan; `WWOODBT.SIF` is music sequence not
  title animation; `ANIMATE.ICN` is map-tile animation source; normal `3938=0` (`5126`),
  attract `3938=1` (`51F9`); prompt precedes O15 on key path. OPEN: exact line-wrap table,
  `[5402]:458C` nonzero writer, tune identity, live save load (C only has container
  parse/write). **Follow-up prompt/load-menu layout audit (2026-12-22):** resolved exact
  window6 line wrapping (18 rows; `Yes/No` at relative row18/screen row19; No path scrolls
  twice), exact `DS:0C39` with leading `\r\r` and 94 chars, load menu window3
  `(1,0x0D,0x0B,0x0B)` no `0004(0)` frame, `DS:05C7` rows One..Cancel at rows13..20,
  menu `0x28` record `y_off1/width11/rows7/sel0/colour0E`, XOR bar x8..95/y112+8*sel,
  keys/wrap/writeback/Cancel(6)→35AD; `2FE8:0` real file 0x2B280 bytes
  `00 00 02 03 04 09 06 07 08 01 0A 0B 0C 0D 0E 0F` + `1F3D:0525` EGA attr mapping (+8
  for >7) — **DAC RGB still OPEN** (BIOS/default, needs live capture). Docs
  main-loop/memory-map/WIP updated; C checks checklist recorded (03F5/1A13/0B5E).
- **W3a capture feasibility audit (read-only, 2026-12-19):** appended `engine/viewport.md`.
  No existing artifact is a complete W3a capture; partial sets disjoint/different states:
  outputs only = 11:55 `viewport-live/map_plane{0..3}.bin` (coherent 4×64K; FNV f9e43459/
  3958c23a/b224948f/81ddc098; AC00 strip==A000 strip 21600/21600; A400 65552d71/chunky
  A000 fa1baa06/map 3622a872/left a50bcf3d/AC strip 97f0ee3e all reproducible; AC strip =
  per y,p AC00[p][y*40+13:y*40+40]; no 1DE9/cursor/party/adapter; prop only 155/156 body
  match at X odd/Y odd, ~156/576 visible; map_mcp palette verified 2026-12-27 via 2FE8:0 fold). Inputs only =
  live-capture4/base_* + tracked `ai_round_game5_v2.json` (1DE9 0..0x2FFF, cursor 0x0215/
  0xC033, dither, grids, party; no VRAM); v2 segment+EXE 1DE9:0x3000.. (file 0x22AC0) +
  cursor reproduces 1314 prop 576/576, blocks 9/9, 0x2CD..2D2 6/6; cross-pair v2 vs
  11:55 AC00 fails 24 803 plane bytes. Do not pair 11:39 planes (5723/21600 equal, 15877
  differ), live-snapshot.txt (11:24, hash def unrecorded, counts mismatch), mode13_*/
  (staging 1DE9:244B..A14B misses cursor; fb differs 62 843/64 000), renders/* (`ac00.bin`
  is 1DE9:0xAC00 phys 0x28A90, not composition seg 0xAC00 phys 0xAC000; 6818/8192 zero,
  matches no plane; render_capture.py/render_diff.py AC00 gate is on wrong buffer;
  a000.bin is mode-13h chain-4 top 32768, not 4 planes; no full segment). No 64K 1DE9
  anywhere under /mnt/data/opencode. Minimal W3a: one paused same-frame dump 1DE9 64K +
  2A0F 64K + four GC[4] VRAM planes (IO 0x3CE/0x3CF) + regs/mode/palette/screenshot/meta
  (cursor, tB764, w4FBA/FBC, w014A 0x386CA, w5800, w3988, map/route/party, emulator sha).
  render_capture.py cannot do it; headless Spice86 feasible but binary stale (2026-11-07
  dll vs newer MCP source) and audit did not run it. Proposed fixture `/mnt/data/opencode/
  w3a-world-map1/` (seg_1de9/seg_2a0f/plane0..3 64K/meta/explain) or tracked JSON; verify_
  fixture structural checks + C future-group `selftest_world_capture` G1 1314 (v2 satisfiable),
  G2 18EF vs captured AC00 except pinned explain cells, G3 commit 21600/21600, G4 chunky
  FNV per capture, future G5 grids from B0B+dither. OPEN 0DF8 ring, 9F9 past FF, B0B geom,
  101D overlap, marker-overlay geometry 0800:051B, renders ac00 identity. Owner decisions
  fresh MAP1 vs GAME5, 64K vs 0x3000, stage dither vs boot replay, tracked vs local,
  cursor parity. No code changed; docs viewport/WIP/wiki/memory synced.
- **L-AI-3b2 salvage + weapons flag/swap subset landed (`6aac865` cherry-pick `bbcb104`,
  2026-12-22, group 40):** battle.c/.h/main.c (+1498/-9). APIs: `battle_salvage_gate`
  (4-bit mask MARKERS/RECORD/STORY/WINDOW = 183B:117C..124C exact gate; bit7 window from
  map raw 0x7A4..0x7AC else staged block_window[9]); `battle_salvage_wrecks(BattleState*,
  u8 rng[3], BattleSalvageCb, void*, BattleSalvageResult*)` exact 0DAB:04F9 actor signed-max
  +9 strict > from 0; per qualified record Yes/No, exactly 2 raw draws/attempt
  k=(d1&3)+12*(d2&1), 16-word marker wrap-scan/clear/count, src=k>=12?k-8:k, refusal gate
  (story[src][0x75]==3||[0x76]==2||[0x1F]==0)&&maxTech<4, grant copy story[dst][1..0x7C],
  byte0=wreck_type[src], [0x79]=record i, rec[0xC]=dst, units[dst].d55e=(byte0==0x4C)?0:0x92,
  [0x76]=[0x75]=1, [0x20]/[0x1F] if 0; no credits. Result fields gate/actor/max_tech/records/
  yes/attempts/draws/refusals/grants/no_destination/marker_cleared/guards/grant_list/rng_end.
  `BattleLootResult` extended `weapons_flag` + `c6eb_bytes[8]` (cash gate/count/draws/sum
  unchanged); `battle_loot_apply_swaps` 094B tail (C625 records[1][0]!=FF -> 15E6; ==FF
  interactive compare); `battle_weapon_swap_15e6` occupied list <=1 direct C61F=arg else
  menu chain/duplicate/cancel; new `BATTLE_DRAW_SALVAGE`. HARNESS: callbacks/text/menu;
  no-marker 16-word guard; story_hi[4][0x7D] staging slots 8..11 (0xCB0C visibility OPEN).
  **Corrections:** literal C6EB+0x11*slot slots4..11 = story[0][0x0B,0x1C,0x2D,0x3E,0x4F,0x60,
  0x71] then story[1]+0x05 (NOT story[slot-4]+0xB; GAME5 20 00 FF 22 22 02 FF 4E pinned);
  C6EB compare bytes at file 0x9851 not 0x9852; 15E6 multi-unit path does NOT update C61F
  (only <=1 direct path); save body game-state segment runtime 2A0F (selector static 2892
  + load 17D), not 3092. OPEN: C743/C744/C799/C79A/C79D meanings, C6EB flag semantics, bit7
  window meaning/writer, story 8..11 identity, menu geometry, C625/C620 aliases. New
  selftest_battle_salvage group 40 (v45; 40 OK data+no-data; 39 prior groups/26 BLD pins
  unchanged): gate conds/combined/bit7/signed C620; actor ties/negative/default/strict; No
  no-draws/writes; 2-draw formula/clear; refusal retry/maxTech>=4/exit/C743; no-destination
  both branches; story_hi; twin/RNG end; 094B pins unchanged flag off/on; literal C6EB walk;
  GAME5 vector; C625 both paths; 15E6 direct/chain/duplicate/cancel; independent literal
  reference walk. Gates clean make+CMake 0 warnings/40 OK data+no-data/ASan+UBSan clean/
  combat_diff 209/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/
  bld_tools green. Docs combat-system 20.3f/WIP/README/PLAN/AGENTS/wiki synced.
- **L-AI-3b1 death prompt + `0800:4DC7` restart state subset landed (`78a8bd9` cherry-pick
  `41e85fc`, 2026-12-21):** loop.c/.h, state.h, bld.h, main.c (+528/-8). APIs: `LoopDeathPromptCb`
  (`party_wipe`, name, user; nonzero=Yes), `LoopDeathPromptResult` SKIP/CONTINUE/EXIT,
  `loop_death_prompt(GameState*,BldState*,cb,user)` exact gate `014A==0 || 01A8!=0`,
  `C614[0]==FF ? "Jason":"Rex"`, death text/prompt, Yes->restart, No->w0152=1, continue iff
  w0152==0; `loop_restart_new_game(GameState*,BldState*)` exact 4DC7 vector + exactly 8 raw
  draws from shared roller (`rng_draw_from` exposed; `rng_draw` wraps &g). `[01A8]` is
  existing `menu_sel[0x11]` (`BLD_MENU_SEL_01A8`); `D562=D55E+4` -> d55e[4]; new BldState
  fields d517[64], d557, cache_45de[33], d138[6], pos_396c/3978/409a/40a6[12],
  ui_53d0_64/fc, ui_53b0_398e, ui_53ec_374a and GameState.b4621. Restart maps D452..455 to
  room.stored, story/units/state[0..0x63], credits/holdings/cursor/thresholds, slot arrays;
  0152 untouched. loop_run deliberately unchanged (inline gate would alter BLD/world pins).
  HARNESS: callback UI + presentation calls; OPEN: mirror segment identity, 12-slot vs
  24-slot mirrors, 45DE/D138/[53D0]/[53B0]/[53EC]/[4621]/D557-hi roles, second 0152 writer.
  New selftest group 38 selftest_loop_restart (38 OK data+no-data; 37 prior groups/26 BLD
  pins unchanged): gate truth table, Jason/Rex, Yes/No, NULL=Yes, sentinel-filled vector,
  8 draws from actual roller/end state, explicit-GameState by-value isolation, twin
  determinism, 0152 untouched. Gates clean make 0 warnings/38 OK data+no-data/ASan+UBSan
  clean/combat_diff 209/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/
  fixture/bld_tools green. Docs combat-system §20.3f/main-loop/WIP/README/PLAN/AGENTS/wiki
  synced. Next: L-AI-3b2 04F9+swap, C1b/28DB integration, loop wiring decision.
- **L-AI-3b post-combat audit (read-only, 2026-12-19):** canonical `combat-system.md` §20.3f.
  Death prompt `0800:0467..051B` inline: gate `[014A]==0 || [01A8]!=0`; `[014A]==0` prints
  `C614[0]==FF ? DS:F1 "Jason" : DS:F7 "Rex"` + DS:FB death text; always prints DS:12F
  prompt; `0800:1A13(1)` Yes -> `4DC7`, No -> `[0152]=1`; loop exits iff `[0152]!=0`.
  `0800:4DC7` restart writes verified vector: `D452..455=FF`; story slots 0..7 byte0=FF;
  unit records 1..7 byte0=FF; C618[0..5]=0; D30C..D36F=0; 33 bytes 45DE=0; `C614[0]=0`,
  `C620[0]=8`, credits 0x14, holdings 0, D456=1, D138 blocks OR 0x1F, C615=8, C623=0x50,
  C616=9, C617=7, C61F/C624/C622/4621=0, D562=0x96, D55E[10..17]=FE, **8 raw RNG draws**
  (i=0..3,k in {0,0xC}; if draw&1 D55E[i+k]=0x92), D33F=0x32/D340=0, D450/451/557=0,
  64x3 marker arrays zero, 40A6/409A/3978/396C split 0..3 vs 4..11, cursor 0xC45/0xC019,
  [53D0]:64=0/:FC=1, 398E/374A=0, 01A8=0, 014A=1; 0152 untouched; UI calls HARNESS.
  `183B:117C..124C` 04F9 gate 4 conditions; `0DAB:04F9` actor max s8 C61D(+9) records0..7,
  per qualified record Yes/No, attempt loop 2 raw draws marker `(d1&3)+12*(d2&1)`, scan 16
  word markers wrap, clear, src=k>=12?k-8:k, refusal gate `(C799==3||C79A==2||C743==0)&&
  maxTech<4`, grant copies story[src][1..7C], byte0=323E[src], C79D/C620/D55E/C79A/C799/
  C743/C744 writes; 2 draws/attempt, no credits. Swap: C61F=rec0+0xB, C6A7=rec8+0xB,
  C6EB=rec12+0xB, 395C=393C+0x20; 094B weapons flag checks `C6EB+0x11*slot` (slot4..11 ->
  records16..23 = story0..7 +0xB; GAME5 20 00 FF 22 22 02 FF 4E) address quirk semantics
  OPEN; C625!=FF -> 15E6(C6A7[slot]); C625==FF interactive C61F=C6A7[slot] with Yes.
  Traitor turn text writes/open. Recommended: L-AI-3b1 death prompt+restart subset (landed
  above 41e85fc/group 38), L-AI-3b2 04F9+swap (landed above bbcb104/group 40; literal
  C6EB mapping/15E6 corrections above). No code changed by audit; docs/WIP/wiki/
  memory synced.
- **C1a enemy spawner `0DAB:0D3D` stage/placement subset landed (`5dc860b` cherry-pick
  `a12fb6d`, 2026-12-21, group 39):** new spawner.c/.h, battle.h/c (+ story[8][0x7D] and
  unit_40a2[16] mirrors), main.c, Makefile/CMakeLists. API `battle_spawn_enemies` +
  `BattleSpawnResult` (draws/rejections/rng_end/masks/x/y/selector/cap_hit/candidates);
  static `battle_spawn_templates[3][0x7D]` LOCUST/WASP/STINGER FNV 74BF06D6/1059981C/CAC424B6,
  equip table 22B, t0150=0x55, cap 0x10000. Implements stages exact per ASM incl shared
  17-col infantry scan, mech 11F5 extra x++/counter++, 9-col x+=3 advance, second-cell
  (x^A44B)&1 check, packed transforms, failures/party guard; Stage 0 calls 1314 when
  raw_len>=0x9ED + 1DF8 always. Pin confirmed with independent literal reference walk:
  seed 04 03 02/cursor 0x0215/0xC035/party 0..3/synthetic prop 0x20 -> 92 draws, 6
  rejections, end RNG DB D6 35, records10/13/15 values, story7 WASP, D55E[15]=0x92,
  active{15,18,21,23} positions. **Audit correction:** emptying party story 3 (guard of
  story slot 7) yields 91 draws; party story 0 empty still 92 draws (story4 gate even).
  HARNESS: cap deterministic remaining failure writes; props mirror fallback. OPEN: 40A2
  consumer/C620 band/D55E/pathological termination/sprite link/slots4..11, 28DB trace,
  C1b integration into 183B/loop (later landed M3.1 `b74b749`). New selftest_combat_spawner group 39 (39 OK data+no-data;
  38 prior groups/26 BLD pins unchanged). Gates clean make/CMake 0 warnings/39 OK/ASan+UBSan
  clean/combat_diff 209/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/
  bld_tools green. Docs combat-system §20.3e/WIP/README/PLAN/AGENTS/wiki synced.
- **C1 enemy spawner audit (read-only, 2026-12-19):** canonical `combat-system.md` §20.3e +
  §20.1 corrected. `0DAB:0D3D` file 0x9BED len0x725, only caller 183B:02E4 normal encounter
  arg0; stage order: 1314/1DF8, 4 position draws `(RNG&7)+0xA` + sign draw each, clear
  combat slots 12..23 only, records8..15 (8 gate draws; populated: wsum=7x(RNG&3) ->
  DS:2CF4[wsum] weapon, C615=2D6, C623=10*C615, C616=2D6, C618[0..6]=RNG&3, C621=RNG&3,
  C622=2D6+2D6; 2D6 rejection (RNG&7)>5 via 0800:19DD), story4..7 (4 gate draws + selector
  %3 -> far [DS:2DF8+4sel] copy 0x7D, D55E[8+i]=sel?92:0, guard party story i-4 byte0!=FF),
  shared-scan placement (prop 1DE9:7AD[idx] >0xF && <t0150=0x55; idx parity rules; packed
  X/Y transforms +/-0x80/0xF80; inf slots16..23 one cell, mech slots12..15 2-cell check;
  counter 17-col inf vs 9-col mech advance quirks; original scan unbounded -> C HARNESS cap).
  Static correction: `[DS:0x5436]:0x2DF8` is static EXE 3 far ptrs 27E8:02F0/036D/03EA ->
  runtime 2965 LOCUST/WASP/STINGER file 0x2B570/0x2B5ED/0x2B66A (not runtime-allocated);
  COMMANDO 0x2B6E7; equip table DS:2CF4 file 0x3CEA4 22B; t0150 file 0x3A300; RNG seed
  DS:4FC0 file 0x3F170 04 03 02. Fixture anchors added: SPAWNER_0DAB_0D3D,
  MECH_TEMPLATES_27E8, DS_2DF8_enemy_template_ptrs, DS_2CF4_equip_index,
  DS_0150_terrain_gate, RNG_SEED_4FC0 (verify_fixture OK). Derived pin seed 04 03 02 /
  cursor 0x0215/0xC035 / party occupied / synthetic map 0x20: origin (12,22), 92 draws,
  end RNG DB D6 35, populated records 10,13,15 + story7 WASP, active {15,18,21,23} with
  positions ... (confirmed by C1a reference walk; party story 3 empty -> 91, story 0 empty
  -> still 92 — earlier text said story 0). Writes only C614[8..15], C724[4..7],
  D55E[8..15], 406A/4004/4036[12..23], 4014/4046[12..23], 40A2[8..15] (consumer OPEN).
  OPEN 40A2, C620 band, D55E, pathological termination, sprite link, slots4..11 alive.
  Recommended C1a `battle_spawn_enemies` + static data + exact placement/staged map (landed
  above a12fb6d/group 39); C1b integration/28DB later landed M3.1 `b74b749`. No code changed by audit; docs/WIP/wiki/memory synced.
- **Next-slice audit: `phase_combat` autonomous executor + C6 save (read-only, 2026-12-19):**
  **Verified original encounter flow:** `0800:0287..02B5` draws one RNG word masked by `D330`
  requires `D310!=0 && D346==0`, then calls `183B:000A(0)` synchronously BEFORE economy body
  `0800:02FE..0448`; `183B:000A` saves `A44B/A44D`, clears 40B4 rows to 02, 32C6/3506 queues
  to FF, arrays/positions, places party/enemy via `DS:3A16/3A1E/3A26/3A2A` (formation tables)
  through `0800:191B`, calls enemy spawner `0DAB:0D3D`, then round loop `1631:03AB` -> `193B`
  -> `call far 1AE8:000C` -> `[014A]/D333/374A` checks -> `183B:0CDB..0ED2` rout -> wrap-up
  `0DAB:0002`; `183B:0CA1` traitor cleanup writes `D330=0x7F` only on its traitor gate (no
  ordinary victory D330 write; L-AI-3 audit above). Address correction: combat handler is
  `1000:458C` (file 0x1458C), not `0800:458C`. Current C `phase_combat` (loop.c 1237-1282)
  uses legacy `battle_run_round` scripted HOLD orders; no AI plan/positions/map/props/credits/
  result writeback/rout/D330=0x7F/heat load; `s_combat_story/orders` are harness globals; no
  party-wipe game-over. Slice **L-AI-1** (landed `42681e1`, see above): `LoopCombatPlan` default SCRIPTED/optional
  AI; stage positions via formation tables; `b.credits = g.credits` and credit writeback after wrap-up; AI loop
  `battle_run_round_ai` + `battle_post_round_rout` + `combat_active`/sides; keep v6 scripted
  path; move `phase_combat` before `phase_economy` (match 0800:0287 order); selftest v41 weak
  enemy gives 1 round/7 shots/RNG f88978, twin identical, seed 9 gives 2 rounds/9 shots/fafa06
  (probe; setup unrecorded; audit values did not reproduce, derived deterministic pins
  documented above). Follow-ups L-AI-3 state subset landed `6f74ce4` above; remaining
  L-AI-3b prompt/restart/04F9/swap (prompt/restart/04F9/swap later wired M3.3a `4964d7b`),
  C1 spawner 0DAB:0D3D (L-AI-2 map staging landed
  `558a5ad` above).
  **C6 save container fully decoded:** 0xF49 = 1 byte 0x0C + 0xF44 body `[0x3092]:C614..D557`
  + 2-byte `A44B` cursor X + 2-byte `A44D` cursor Y (LE); no checksum/compression/overlay
  (`0800:32B3` load requires version 0x0C, `0800:35D3` save); body anchors verified (C724 story
  slots file 0x111, CB0C visibility file 0x4F9, D30C BLD state file 0xCF9, D330 file 0xD1D,
  D346 file 0xD33, D370 credits file 0xD5D, D374/D378/D37C file 0xD61/65/69, D390 file
  0xD7D, D450 file 0xE3D, D452 file 0xE3F, D456 file 0xE43, marker arrays 0xE44/84/C4/F04,
  D557 low byte 0xF44); GAME5 credits 57, holdings {0,13326,0}, cursor 0x0215/0xC035. Docs
  memory-map §SAVE GAME LAYOUT + file-formats corrected (old base C164/wrong rows superseded;
  Godot SaveManager 4096/cursor-BE broken). C6a (landed `8216daa`): new savegame.c/.h container parse/
  write + accessors + synthetic vector + file-backed all six saves round-trip; fixture GAME5
  sha 973ac8eb…; OPEN full field map D40C..D44F/D50x..D557, load→save-without-play identity,
  `[0x3092]` vs live game-state segment relocation, D390 row layout. Wiki/memory synced.
- **Provenance correction (2026-12-19, author note):** `UNBTECH.exe` is **not an original
  shipped artifact** — it is a locally created unpacked working copy the author made with
  `exepack.exe -d` from shipped EXE-PACKED `BTECH.EXE` for manual initial Ghidra/r2/Reko
  inspection (the packed original gave strange tool results at the time). Original shipped
  packaged copy: `BTECH.EXE` (152,429 B, SHA-256 `15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a` — same build plus known quiz crack);
  derived working copy: `UNBTECH.exe` (260,528 B, SHA-256
  `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`; deterministic via
  `exepack.exe -d BTECH.EXE out.exe`). Pristine shipped original packed `BTECH.EXE`:
  152,429 B, SHA-256 `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103`
  (unpacked `544484085eb73bd8a1554c45ab0490014c6c0727ecd6221feffc6884528853e4`). The fixture manifest still pins the derived working
  copy identity and byte offsets (all offsets/Reko labels refer to it); metadata now marks
  provenance. Updated `fixtures/unbtech_exe.json`, `fixtures/README.md`, `docs/SOURCES.md`,
  `docs/context.md`, `docs/techniques.md`, `docs/engine/fingerprint-mines-of-titan.md`,
  `docs/tools/analysis-tools.md`, `docs/tools/spice86-mcp.md`, `docs/formats/memory-map.md`,
  `docs/secrets-and-easter-eggs.md`, `README.md`, `AGENTS.md`, wiki + memory; fixture gate
  re-run OK. No `$VERIFY.EXE` delta conclusion changes: its manifest lists the shipped
  packed `BTECH.EXE` (still the only non-1980s/1988-dated listed asset, prime suspect for the
  +119 aggregate difference); `game/BTECH.EXE` is the locally created unpacked copy, not an
  original artifact. **RESOLVED 2026-12-19:** pristine 1988 floppy archive found
  (Archive.org `battletech-the-crescent-hawks-inception-1988-infocom-ms-dos`, zip md5
  d1b7d0a56276c5a3406cc25c8303d6c3, local sha256 06c96ffc…ee897): its `$VERIFY.EXE` is
  byte-identical, `verify_disk_qa.py` on extracted set prints GOOD (sum 0x0440E075), all
  78 distinct listed files match ours byte-for-byte except `BTECH.EXE`. Entire +119 delta is
  ONE byte: packed 0xD2DE / unpacked 0x104DE pristine 0x74 (`JZ +5`) vs ours 0xEB
  (`JMP +5`) = 235-116=119 — the known training-quiz-bypass crack (combat-system §25.6.12).
  Clean packed sha 615c7535…, clean unpacked sha 54448408…; project packed/working sha
  15a17126…/e2900776…. Fixture anchors/tables unaffected (none covers 0x104DE); manifest
  provenance note + SOURCES/context/fixtures README/AGENTS/README/secrets/combat-system/wiki/
  memory updated. Pristine archive retained outside git at
  `/mnt/data/originals/BattleTech-1988-MS-DOS-IA/` (zip 336203 B md5 d1b7d0a5… / sha256
  06c96ffc…; extracted 79 files; clean unpacked BTECH sha 54448408…; verify report GOOD;
  diff_vs_project.txt; SHA256SUMS; README.md). No open discrepancy remains.
- **Secrets chapter + `$VERIFY.EXE` first run (2026-12-19):** new canonical
  [`secrets-and-easter-eggs.md`](secrets-and-easter-eggs.md) inventories in-game secrets/gags
  (Phoenix Hawk LAM, Star League cache + orphan `D30C[0x35]`, double agents, Tellhim/Frob/tetanus
  knife/mayor mop/`boogie.` EXE string 0x3E67F, unused O17–O21/STARLEAG) and author artifacts.
  `$VERIFY.EXE` (16,281 B, sha256 b410e713…, 1988-10-25) had only been statically noted before
  (commit 777ffa8), never run. Now run in DOSBox-X + statically decoded: 2 disk passes of 44+47
  entries = 91 checks over 78 distinct names (12 shared names + INFOCOM.CMP twice in disk 2),
  only `%d%%` progress lines, ONE global 32-bit unsigned byte-sum compared with `0x0440E075` at
  file 0x5ae, final GOOD/NO GOOD; sentinel probe BTECH.EXE/INFOCOM.CMP triggers disk prompt.
  Result on `BATTLETECH_CHI` asset set: all names present, byte-sum 0x0440E0EC, delta +119
  (`GOOD` after synthetic -119 on scratch O3.ANM byte 51: 253→134). Cannot localise; suspect
  BTECH.EXE only non-1980s/1988 timestamp (1998-02-20, 152,429 B packed; `game/BTECH.EXE` is
  actually UNBTECH.exe 260,528 B) — 🟡 inferred/OPEN pending pristine 1988 disk copy; do not
  patch assets to fit. Host replica `tools/analysis/verify_disk_qa.py` parses tables from
  `$VERIFY.EXE` (or embedded manifest), reports missing/delta/GOOD with exit 0/1. Corrected
  staging-triggers' wrong "GOOD/NO GOOD per file" wording; wiki+megamemory synced.
- **BLD runtime F1 implemented (`bce6461` cherry-pick `c5e6c77`):** `loop_bld_state_mut()`
  (mutable staged BldState accessor; loop-owned callbacks/resumable fields remain loop-owned),
  `loop_bld_set_number_cb(cb,ctx)` (1543:0CDE numeric source for 0x07/0x08; fresh stage NULL
  headless 0, survives interactive toggle); `bld_loop_menu_cb`/`bld_loop_yesno_cb` now drive
  synchronous verified text_menu/text_yesno engines from the staged key queue when interactive
  ON and no pause answer ready, updating same audit fields/counters; empty queue returns
  current menu selection/default Yes and never blocks; top-level F9/F6 pause path + interactive
  OFF defaults unchanged (HARNESS sync model of blocking 0B5E/1A13). `phase_bld` mirrors
  GameState.w4FBC<->BldState.w4fbc (0x2D observable); scripted FB double-handling fixed (skip
  bridge pause when link->scripted && link->key_buffer_read). Selftest `selftest_bld_loop_runtime`
  (group 25): mutable staging/number_cb lifecycle; synthetic F5 chain 0D menu0x17->slot5, 07
  buy5 (holding state[0x68+4]=5, credits 100->95), 20 yesno N declines (default-Yes repairs
  in empty-queue control, credits70/armor25), 19 flag, F2 50 ticks, post-FF 0E recount=2,
  exact event counts (PRINT26/WINDOW_FG3/WAIT1/FE1/FC1/FD2/FA0/DISPATCH4/HALT1/UI1), menu/yesno
  audit pins; w4FBC mirror; scripted FB; real WEAPON.BLD Enter/Enter replay: terminal HALT_FF,
  trace `OP 00E0 F9 menu=1E idx=0 ->00E8`, `OP 026B F9 menu=0F idx=0 ->16D5`, FE1 FC4 FD2 FA1
  PRINT2 WINDOW_FG1 DISPATCH1 HALT1 UI0, **WAIT0** (bytes show menu0x0F target 0x16D5 is EXIT
  so F2/FB at 0x16D3/D4 not executed; brief expectation WAIT2 was wrong), post-FF1,
  state[0x0E]=0; legacy pin 0x18ff79ad/0xf860e723 preserved. OPEN originally menu17 static
  rows sync — **resolved F2 `7c51815`**. Gates clean/25 OK/209/ai/full-loop strict/ledger/
  live_shots(4 notes,7 controls)/fixture/bld_tools all green.
- **Combat outer post-shot 0D39/0D6E + E48E room branch implemented (`9e00983` cherry-pick `dc9f9a2`):**
  `battle_present_post_shot` (1AE8:0D09..0D76): flag_3986!=0→clear flag_4586, then if 2E3A!=0
  (combat_graphics) and not(target 0x0D && room_active) raw 48B7 draw; then flag_4586!=0 &&
  (s8)c620 == mapped target idx (Path A target-4|−4 if >=0xC; Path B target|−8 if >=0xC) &&
  combat_graphics → raw 48B7(5) draw; each entry 1 raw draw via BATTLE_DRAW_PRESENT_48B7, at most
  one unless 3986 clear. `battle_present_room_dummy` (1AE8:1C82..1D58): guard dummy_flag!=0,
  room_active!=0, target==0x0D; calls 17BB/1314/1ECE/18EF/0E4B(1D0C once)/06C3; 0x7D copies to
  room_story_slot6/7 from staged room_story_src ([569A]:0x65B later resolved M3.2b `3a23991` = URBANMECH); writes slots14/15
  display_409a=0, d55e=0, facing 4/0, weapon_map 4/0, alive=1, x=0x097D, y=0x8030/0x8070;
  room_stream both 0x02A0/0x27E8; room_active=0, d32f=1, room_window=4; zero RNG. New BattleState
  fields dummy_flag/d32f/room_window/room_stream[2][2]/room_story_src/room_story_slot6/7; executor
  wires room branch after battle_present_shot and post-shot 48B7 after actor 396C clear. Selftests
  v37_post_shot_48b7 + v38_room_dummy inside selftest_battle; 24 OK groups/26 pins; gates all
  green. OPEN: 0BA4 setter of flag_3986 not modeled (0D39 can't fire naturally yet), [569A]:0x65B (later resolved M3.2b)
  identity, C620 alias b->c620 vs infantry_records[0][0xC], staged dummy_flag writer (0CAF),
  40A8/A9 slot inference.
- **T3 overlay implemented (`0954a4b` cherry-pick `067ad12`):** immutable
  `tools/playtest/corpus/shots-v1.normalize.json` (5553 B sha256 7a6e711d…, pins corpus
  `e76efffb…`) with 13 record entries (9 SRM2 canonical_weapon_idx 29, live_srm2_hit_r1
  stale_dmg_flag 1/8→2/2, 2 torso total_check interval_only, dr2b_s1 hitloc_row_invalid +
  derived row [3], dr2b_s3 ambiguous [1,2], 2 QLESS rng_before_kind previous_trip);
  `live_shots_diff.py` applies/validates overlay (missing_file/pin_mismatch/unknown_id/
  duplicate_id/canonical_idx_range guards) and adds overlay_widx negative control (29→28
  rejected); overlay registered required in `fixtures/unbtech_exe.json` with
  `pins_runtime_fixture: combat_corpus_shots_v1`; `verify_fixture.py` checks overlay source
  corpus sha. Corpus unchanged. Result: 141/141 accounted (120 routed/18 partial/3
  unroutable/0 hard mismatches), **4 known-open notes (2 dr2b + 2 QLESS)**, 7 negative
  controls. Remaining witness notes: torso totals 4 kept interval-only (+6 draw interval),
  hit_r1 no total; dr2b/Qless OPEN.
- **T3 / live-shot known-open audit (read-only, 2026-12-19):** baseline `live_shots_diff` 141/141
  accounted, 120 routed/18 partial/3 unroutable/0 hard mismatches/13 known-open notes/6 controls.
  Corpus shots-v1.json immutable (209 records, 108110 B, sha256 e76efffb37cb5a8c6c3c761253a78f91944308e022fb5442fe6241d147c63f5d).
  13 notes: 9 SRM2 records with stale weapon_idx=28 (canonical 29/0x1D; verified via combat.c
  table/docs/dr7 live witness + cluster table impossibility of flag8 totals 2/4); `live_srm2_hit_r1`
  also stale dmg/flag 1/8 vs canonical 2/2; 2 torso records total 4 inconsistent with C interval
  start (rng_after forward+6; keep total as witness/interval-only); 2 dr2b hitloc_row (s1 row4
  invalid; static inversion row3 unique but contradicts raw capture/trip field; s3 rows {1,2}
  ambiguous); 2 QLESS rng_before previous-trip (s29 3 candidate sum4 offsets; s18 2 candidate
  sum5 offsets; not derivable without fitting; two other QLESS records routed coincidentally).
  Rewriting corpus would break live_shots_diff 3 hard mismatches unless hiding witnessed fields;
  immutable overlay recommended (S1): shots-v1.normalize.json pinned to corpus sha with canonical
  weapon idx 29, stale-field markers, interval-only total check, dr2b/Qless provenance; tool
  consumes overlay, fixture registers it, negative control; expected 0 hard mismatches, 4 notes
  (2 dr2b+2 QLESS), 7 controls. 111 non-kick hitloc records lack defender slot/396C/45B6/dir/2D6
  position fields (68 unique row candidates, 21 ambiguous, 14 none, 2-4 candidate 4/4; 9 exact-routed
  records no row explains) → needs new capture fields or frame decode, OPEN. `replay_corpus.py check`
  unavailable (no Unicorn venv); `replay_corpus.py build` would overwrite live records (do not run).
- **BLD world entry F3b landed (`a34459f` cherry-pick `c0e1faa`):** new world.c/.h MTP parser
  (verified fn0800_2EF0 offsets: 0x00 3 header OPEN all zero/0x03 w/0x04 h/0x05 0x80 NPC
  names→246C:A461/0x85 0x100 building names 16B fields→246C:A561/0x185 X→3092:4564 [0x53CA]/
  0x1A5 Y→3092:4596 [0x53CC]/0x1C5+0x1E5 alt cursor→3092:39B4/39D4/0x205 slot map→3092:4602
  [0x5460]/0x215 tail8→3092:3768/0x21D tiles `(raw&0x7F)>>1`; MAP15 768B star map rejected;
  MAP1 64x64 X 0x0C2E/0x0C45..., Y 0xC072/0xC014...; MAP2/MAP5 slot maps verified),
  26-name BLD table verified entry-by-entry EXE file 0x3F072 segs 0x36DB strings
  0x3E93A..0x3EA63; slot resolve slot_map when slot!=0x12&&slot<0x16 else direct (over-read
  slots 16/17/19/20/21 guarded -1); world_check_building_trigger scans 0..0xB Y exact X
  exact/±1 around tentative unit pos first wins (original no active gate); WorldTrigger
  latch [0x5386]:D55C; WorldUnit gate 0x406A; loop_enter_bld_slot/name + LoopBldEnterStatus/
  loop_bld_enter_str; CLI --bld NAME and --map MAP1 [--enter SLOT]. TRAINING via loader:
  HALT_FF text FNV ec9bc5ab trace FNV 3a8baee2 events 8 4 6 2 0 4 2 1 0 0 0 0 0; new
  selftest_bld_world → 26 OK groups (data; no-data green 21 skips), 26 BLD pins unchanged.
  Gates clean/26 OK/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/
  bld_tools all green. OPEN full world movement/key dispatch/formation/passability/save
  loading/interior art wiring, MTP header semantics, slot over-read, 0x4602 copy mechanism,
  pending move delta around ±1 window. Corrected map-bld-triggers audit prose: blocks 0/1
  are live X/Y, blocks 2/3 are alt cursor tables. Docs/wiki/memory synced.
- **BLD runtime F3a landed (`5f1cad7` cherry-pick `fc5e45a`):** B5 snapshot fixed/replaced with
  `BldSnap` struct of only u8 arrays (alignment 1, no padding, memset, exact sizeof compared;
  old 408-vs-407 uninit UB gone), extended with all requested fields (room.story/stored/cur_story/
  room_active, menu_sel[41], menu17_top/rows, menu14_rows, text_x/y, stock_count, draw_col,
  pos_rec/save/src, d457/d497/d4d7/d55e, arena_*, map4602/npc_name/bldg_name, adapter/w4fbc/w014a,
  unit_id_counter); `loop_seen` bypass now also `menu_cb||yesno_cb||number_cb`; 26 pins unchanged.
  B7 `loop_stage_bld` starts interactive OFF (pre-stage arming discarded; re-enable after stage).
  B8 `LoopBldEventHook` + `loop_bld_set_event_hook` at end of bld_event_bridge (observer, borrowed
  ev, no reentry; reset stage/unstage; WEAPON 14-event/213-byte string order pin). B9 auto-resume
  documented; `loop_bld_post_ff_result()` records outer 0x0E AX (audit only; selftest default 0 and
  custom 7 terminal/dispatched once); strict-pause API later implemented M4.2b `54bbcbc`. B11 waits and phase-gate comments
  added. Selftests extended inside existing groups (25 OK both data and no-data; ASan+UBSan clean).
  Gates clean/25 OK/209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools
  all green. OPEN strict dispatch pause (later landed M4.2b `54bbcbc`); menu_sel reverse sync landed `cb0b264`; F3b
  world→BLD loader landed `c0e1faa`.
- **BLD runtime F2 implemented (`310e7c5` cherry-pick `7c51815`):** `text_menu_set_rows` (font)
  writes menu record +6; `loop_bld_feed_event(const BldEvent*)` HARNESS event-level hook into
  staged session's render bridge (no interpreter state change). B10: `BLD_EV_TEXT`/`PRINT`
  render via length-bounded `text_03f5_len` with event's exact `str_len`; 32KB `s_bld_textbuf`
  removed; embedded NUL inside range still terminates as original. Menu 0x17 row sync:
  `menu17_rows` seeded from static menu record (7) on stage, synced into shared TextWindowTable
  before every `1E56:0B5E` (pause+nested), confirmed row written back to `BldState.menu_sel[id]`
  for cases 0x09/0x0B/0x0D (ARMOR uses chosen row); reverse sync menu_sel→table landed `cb0b264`. Real replay
  pins in selftest group 25 (all 25 OK, 15 no-data skips): THEATER F6 'N' text/trace
  `fa67682e`/`1b5fc80b` (FE1 FD1 FC1 FA1 HALT1, yesno answer 0); ENDMECH 0x2D through loop
  `4ddd81bd`/`fec9cf7c` (FE2 FD3 FC5 FA2 WAIT10 F5 1 HALT1 UI1, `g.w4FBC` 0→1, ps->w4fbc=1);
  ARMOR `c8e233e9`/`73e68ea3` (credits100→50 D317=1); COMSTAR `f9085a7d`/`79082925`
  (credits1000→995 holdings[0]=5); FROB `80f72c3a`/`ae5e72c5` (credits10000→3000 D30C[0x30]=1);
  WEAPON legacy pin `0x18ff79ad`/`0xf860e723` unchanged. Gates clean/25 OK/209/ai/full-loop
  strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools all green.
- **BLD runtime F3 audit (read-only, 2026-12-19):** baseline 25 OK groups. **B5 high bug:**
  `BLD_SNAP_N`=408 (272+24*17) but `snap_take` writes only 407 bytes (state256+units136+credits4+
  cursor_x2+cursor_y2+margin_l/r2+training1+milestone1+rng3), so 408th byte is uninitialized
  stack in `memcmp` (UB); snapshot taken before F9/F6 answer and omits many control-flow fields
  (`room.story/stored/cur_story/room_active`, `menu_sel[]`, `menu17_top/rows`, `menu14_rows`,
  `text_x/y`, `stock_count`, `draw_col`, `pos_rec/save/src`, `d457/d497/d4d7/d55e`, `arena_*`,
  `map4602/npc_name/bldg_name`, `adapter/w4fbc/w014a`, `unit_id_counter`); `loop_seen` bypasses
  HALT only when `link && rng_next`; experiment alternating host `menu_cb` 0/1 false-HALTs on
  2nd visit after one menu call (adding `menu_cb||yesno_cb||number_cb` bypass runs 10 visits).
  Changing BLD_SNAP_N to 407 (or extending snapshot with menu_sel, room.story/stored, text_x/y,
  stock_count, draw_col) leaves 25 OK. F3a fix: set 407/fill; bypass HALT when host answer
  sources/linked RNG; extend snapshot or link `snapshot_extra`; selftest deterministic self-loop
  HALT vs alternating staged answers continue vs mutating room.story prevents HALT. **B7:**
  `loop_stage_bld` resets link/state/bridge/queue/pause but not `s_bld_interactive` (unstage
  clears it); recommend fresh session interactive OFF reset in stage before callbacks, caller
  re-enables (alternative persistent mode not cleared on unstage; OPEN decision). **B8:** no
  host event hook (`event_ctx` NULL; only aggregate counts observable); propose synchronous
  `LoopBldEventHook hook(void *ctx,const BldEvent *ev)` + `loop_bld_set_event_hook` called at
  end of `bld_event_bridge`, reset on stage/unstage, borrowed `ev->str`, no reentry; test WEAPON
  order/string/clear. **B9:** original F5 ignores AX (0FDC.asm 355-363); C nonzero wait is
  harness extension auto-resumed next frame; post-FF `s_bld_done=1` set before `dispatch_cb(0x0E)`
  and return discarded; keep default auto-resume (faithful) or opt-in strict pause
  (`loop_bld_set_dispatch_wait`, `loop_bld_dispatch_case`, `loop_bld_complete_dispatch`); record
  post-FF return. **B11:** `1F3D:0006(n)` loops n×`207F:0B40` = one full display frame each;
  `[32AC]` selects retrace entry phase only (set 0 at 0DAB:0B95, 1 at 0DAB:0C7E; F2 1F3D:086A
  does not set); C wait_frames at audit had no phase, loop installed no `wait_frames`
  (count-only via rng link); M4.2b `54bbcbc` later added `BldLink.wait_phase` + phase APIs
  (phase 0 active→inactive, phase 1 inactive→active); hardware `207F:0B40` remains host-only. **Phase gate:** original `0800` Phase 6 gate `w014A==0 || w01A8!=0` must
  NOT be added to `phase_bld` (models synchronous `0FDC:01C0` interpreter entered while
  `w014A` may be 1; case 0x25 clears `w014A` inside script; tests pin both); add comment;
  w01A8 deferred outer UI phase. **F3b production loader:** `DS:0x4EC2` EXE file `0x3F072` =
  26-entry far-pointer table of BLD names (segment link 0x36DB/runtime 0x3858; strings DS:0x478A..
  0x48B2 file 0x3E93A..0x3EA62: TRAINING,CITADEL,COMSTAR,WEAPON,ARMOR,REPAIR,BARRACKS,LOUNGE,
  GARAGE,HOSPITAL,ARENA,PARTY,CLOTHES,JAIL,MAYOR,WEAPON2,THEATER,FROB,VIEWDISK,BARRACK2,ENTRANCE,
  HUT,ENDMECH,INSTRUCT,FINDIT,WINSCENE; entry26+ garbage unchecked); entry chain 0800:1C12
  position check (Y exact; M2.4 split: party X exact / story±1; D55C latch) → 1A13(1) → 0FDC:0008 slot map → 1D30 table →
  1F3D:063B open → BLD; MTP layout 0x21D (see map-bld-triggers) verified; block4=[0x4602] on
  MAP1/MAP5; tile `(raw&0x7F)>>1` (Godot MapLoader masks before shift bug). Missing C: MTP
  parser, unit positions/formation, tile map/passability, save-state loading, world key dispatch,
  full scancode map, interior art/ANM wiring; text-level entry feasible. F3b: world.c MTP+name
  table+fixture, loop_enter_bld_slot, world entry/CLI/keys, tests MAP1 Citadel/ComStar + scripted
  TRAINING. OPEN decisions: HALT policy, interactive lifetime, hook vs ring, strict dispatch,
  `[32AC]` phase, w01A8 phase, unit formation source, save loading, MTP quirk, 0x4602 copy
  mechanism, BLD blocking timer/economy/combat concurrency.
- **BLD runtime-integration audit (read-only, 2026-12-19):** baseline 24 OK groups. Existing
  wiring: loop_stage_bld/phase_bld/bld_event_bridge render TEXT/WINDOW/CLEAR/CURSOR/FRAME/
  WINDOW_FG/DRAW_TEXT; interactive F9/F6 yield pause; dispatcher/link APIs exist. Missing/risks:
  (B1 high) nested menu/yesno callbacks from F5 cases run synchronously inside bld_exec and
  currently return defaults because menu_ready/yesno_ready are only staged by pause path;
  (B2 high) no loop number_cb API → stock qty always 0 [resolved 2026-12-27j group 76 blocking stock picker/0CDE]; (B3) loop_bld_state() const + staged
  session reset → no harness staging of credits/units/story/menu; (B4) only w014a/adapter
  mirrored (w4fbc/cursor/credits/state/units/room not); (B5) HALT_LOOP snapshot omits key
  queue/menu answers and bypasses only with linked rng; (B6) scripted FB key handled twice
  when link.scripted+key_buffer_read (bridge still pauses if key_read NULL); (B7) interactive
  lifetime survives restage while link/dispatcher cleared; (B8) no host event hook; (B9)
  BLD_YIELD_DISPATCH auto-resumed and post-FF 0x0E return ignored; (B10) PRINT bridge uses
  NUL text_03f5 not text_03f5_len (latent embedded-NUL issue); (B11) waits synchronous/no
  multi-phase state. F1 proposed: loop_bld_state_mut, loop_bld_set_number_cb, synchronous
  nested menu/yesno completion from staged key queue when interactive ON and no pause answer
  ready (preserve pause path/interactive OFF), w4FBC mirror, scripted FB skip; tests synthetic
  F5 chain + real WEAPON.BLD replay with Enter/Enter (expected events/trace/pin). OPEN decisions:
  nested-callback model (sync queue chosen), state architecture (copy vs alias), numeric editor
  host callback vs port 1543:0CDE (internal editor landed `cb0b264`), interactive lifetime, auto-dispatch convenience (keep
  explicit), phase gate w014A==0||w01A8!=0, production BLD resource loader/building trigger.
- **Arena case 0x23 implemented (`23d25ef` cherry-pick `8da6daf`):** `1CD3:1062` state split +
  UI delegation; all 47 `1CD3:0004` cases 0x01..0x2F now have implemented bodies. New BldState
  host-staged fields `arena_render_10` ([54EA]:0010), `arena_y_4036`/`arena_y_403e`,
  `arena_sel_406a`, `arena_grid[3][3]`; append-only BldUiId `11B8_137F`, `11B8_1441`,
  `207F_104E`, `0800_2DA8`, `207F_1DA8`, `1543_0C72`. Verified corrections: 11B8:137F stores
  (draw&3) at [54EA]:0010 (NOT D31C); 1441 RNG 0/5/10/7 keyed on it (M4.2a correction); story matrix first-empty
  slot sets story[i][0]=stored[0] (D452[0]); grid 2965:0xA8 row1col2=0x02 (file 0x2B33A).
  P1: D55E[0]=story[0][0x7B]!=0?0x92:0; C620[0]=0; C79D[0]=0; 48B7 entry 1 raw RNG (no 3938
  gate unlike 0x01)+UI; cursor 0x0A2B/0x8057; stream 0x02A0/0x27E8; UI 1732; UI 11B8:137F
  with 1 raw RNG&3→arena_render_10; UI 0FDC:0629(8) (later landed M4.1 `e03ac64` arg8; host counters HARNESS); marker
  clear i<0x40 (D457&0x7E)==0x7C && D497==0x8A. P2: w014a==0→D334=1; D32F(state[0x23])==0
  normal→UI 11B8:1441 (draws 0/5/10/7 landed `cb0b264`)+bld_room_restore+cursor A39/805D; D32F!=0 escape→
  cursor 970+arena_y_4036/403E via arena_sel_406a; units[i*0x11]=unit_backup[i] i1..7 (slot0
  untouched); story matrix (flag=all stored FF; first !flag & stored[i]==FF: flag=1,
  story[1..3][0]=stored[1..3], story[i]=backup, story[i][0]=stored[0]; if !flag after:
  story0=backup, story[i][0]=stored[i]); UI 207F:104E(0x89), 3x3 nonzero grid→UI 0800:2DA8(v,
  3r+c) (8 RNG/call state subset landed `cb0b264`; graphics/live tables OPEN), UI 207F:1DA8,
  UI 1543:0C72(0), stored/79/7A=FF, C620=8; both paths E48E=0. Modelled draws 48B7 1 raw +
  137F 1 raw + 1441 0/5/10/7 (landed `cb0b264`); OPEN delegated 0629(8) 12/13+183B:000A(2) (0629 later landed M4.1 `e03ac64`),
  104E tail only (prefix landed `1b08411`), 2DA8 graphics/state outside subset (later closed M4.4b1 `743530c`; outer cleanup landed `7234fbc`). New selftest group
  `selftest_bld_arena` → **24 OK groups**; gates all green. Remaining OPEN: delegated UI/RNG
  bodies + live arena fixture; E4 sound hooks/FB demo-recorder/'h'→'H' (+0x48 marker)/wait phase word
  later landed M4.2b `54bbcbc` (remaining 19BF presentation sites HARNESS/OPEN).
- **Heavy2 cases 0x0C/0x1E/0x2D implemented (`42d671a` cherry-pick `d9b48da`):** `0x0C`
  (`1CD3:0AEA`→`0FDC:17B9`, full flow verified against bytes): new BldState fields
  `map4602[16]`, `npc_name[8][16]`, `bldg_name[16][16]`, `menu14_rows`; new print sources
  NOBODY_INTERESTED/LOOK_AROUND/NPC_NAME/DONE/HI_JASON/ACTIVITY/AFTER_HERE/BLDG_NAME/PERIOD/BUMP
  with all 24 string/table bytes verified vs EXE (fixed 16DE/170E/1728/172D/1761/178F, 8 bump
  4E5E, 16 activity 4E32); flow: i=map4602[0..7]==D319 else 8; CLEAR; flags/count over
  D399!=0 & g=(D398>>4)&7==i with last_g=last active slot; count==0→PRINT 16DE+keywait; PRINT
  170E + flagged npc_name+newline + 1728; menu14_rows=count+1, menu_cb(0x14), menu_sel[0x14];
  sel==count→return no clear/D33A; special D339&&last_g==7&&sel==0&&flags[0]→D33A=1,D399[0]=0
  return no clear; else D33A=0, CLEAR; D310!=0→one raw bld_rng_draw&7 + bump[4E5E[row*4]] +
  keywait; else PRINT 172D + activity[4E32[(s16)(s8)D319]] + 1761 + selected bldg_name[D398[j]&7]
  + 178F + keywait. `0x1E`: originally UI request BLD_UI_11B8_104E arg0 only; prefix+generation
  landed `1b08411` (tail BLD_UI_183B_000A/0xFFFF later implemented M4.2a `2a8b323` via conditional rules/host callback). `0x2D`: BldState.w4fbc field, set 0
  then 1 around UI request BLD_UI_1CD3_2D arg0 (renderer/sound/wait chain OPEN/delegated);
  no RNG/story/unit writes. New selftest group `selftest_bld_heavy2` → **23 OK groups**;
  gates all green. OPEN: runtime map4602/MTP name buffers, D319>15 activity, menu0x14 host
  window, 11B8:104E body, 2D chain body/keywait; remaining 0x23 arena.
- **Heavy cases 0x29/0x01 + 0FDC:1B41 implemented (`c100073` cherry-pick `6a18183`):**
  `0x29` (`1CD3:140D` file 0x1953D): D31A raw byte!=0 then cbw bound n; loop i=0..n arg=0x0D,
  i>0 arg-=RNG&1 raw draw (draws=n), call 0FDC:15E6 state semantics (≤1 occupied writes C61F;
  2+ interactive CLEAR/Give/weapon/to:
 + pilot/text_x=0A/weapon/newline + Drop it + menu_cb(4)
  chain swap; duplicate DS:16C2 at (0x14,0) fg0F + delay + keywait; carried old weapon repeats
  while nonzero; pass guard 16 OPEN); D31A==0 branch CLEAR+4D8A+weapon DS:2ED8+0x11*C61F
  (33 names verified)+4DA4+yesno(1) (Yes→C61F=0x0D); heal loop occupied slots one raw RNG,
  cap=(s16)((s8)C615*((draw&1)+6)), hp=(s16)(s8)C623, hp>cap→C623=(u8)cap (downward
  8-bit-truncating clamp). `0x01` (`1CD3:0027` file 0x18157): D55E[0]=0/0x92 by state[2] D30E;
  static templates 2965 0x2F0/0x36D/0x4E4 = files 0x2B570 LOCUST (FNV 0x74bf06d6)/0x2B5ED
  WASP (0x1059981c)/0x2B764 CHAMELEON (0x0f31c3b9), D30E 0→LOCUST,1→WASP,2→CHAMELEON,>=3→WASP;
  story[0] 0x7D; C620[0]=0 (units[0xC]); C79D[0]=0; if !(link&&link->scripted) draw 1 raw RNG
  + UI 0800:48B7; cursor_y=0xC04F, cursor_x=0xC3C; stream_01f6=0x280/stream_01f8=0x27E8;
  while cursor_x<0xC40 { UI 0800:1732; 6 inner passes (if (s16)render_3ff4>8 wait 3 frames);
  cursor_x++; } → 24 passes; final UI 0800:1732; UI 0FDC:0629((s8)state[0]) scene request.
  `0FDC:1B41` public `bld_room_restore`: E48E!=0→story[0]=story_backup return; else slot=cur_story
  (guard 0..3 OPEN), story[slot]=story[0], if story[0][0]==FF stored[slot]=FF, story[slot][0]=FF,
  if slot!=0 story[0]=story_backup, restore story[i][0x79]/[0x7A]=saved_primary/secondary,
  slots1..7 unit[slot]+0xC=8 and unit[slot-1]+0xC=8 (all 8 +0xC=8), unit[slot].byte0=unit_backup[slot];
  no RNG/UI. New append-only BldPrintSource COMBAT_DROP_INTRO/WEAPON_NAME/COMBAT_LASER_Q/EQUIP_*/
  EQUIP_ALREADY; BldUiId 0800_48B7/0800_1732/0FDC_0629; BldState stream_01f6/stream_01f8/
  render_3ff4/render_passes. New selftest group `selftest_bld_heavy1` → **22 OK groups**; gates
  all green. OPEN: 1732 stream/409A, 48B7/0629 bodies (later landed M2.3c/M4.1), render pixels (pass counter only), 15E6
  menu record/wrap/list guard, 1B41 cur_story>3, arena/mission/combat 0C/1E/23/2D.
- **Case 0x0C detailed audit (read-only, 2026-12-19):** 0FDC:17B9 file 0xC979 (true 0FDC base
  0xB1C0), no args, stack 0x12, only caller 1CD3:0AEA (file 0x18C1A). Control flow confirmed:
  i=first 0..7 with 2A0F:4602[i]==D319 (MTP offset 0x205 table; i=8 if none; duplicates first);
  CLEAR 0388; flags[8],count over D399[j]!=0 and g=(D398[j]>>4)&7==i; count==0→PRINT DS:16DE
  "Nobody here seems interested in talking to you." + keywait; PRINT DS:170E "You look around
  and see:
"; flagged j PRINT 1C6C:(A461+j*0x10) NPC names (MTP 0x05..0x85, 8×16 NUL) + newline
  4FA0; PRINT DS:1728 "Done"; descriptor [54A0]:01D6 = menu0x14 record +6 rows = count+1 (static
  record file 0x2BB80 +2=1,+4=0x19,+6=3,+8=0,+A=0F,+C=0E); menu_cb(0x14)/0B5E (selection +8
  persisted; sel not reset); sel==count→return (no clear/D33A write); special D339(state[0x2D])
  !=0 && [bp-0E]==7 && sel==0 && flags[0]→D33A=1,D399[0]=0,return (no clear); note [bp-0E]
  is group of LAST active slot, not matched i; D33A=0 on non-special; CLEAR; D310!=0→one raw RNG
  draw (19B2, &7, no rejection) + PRINT [54A4]:4E5E[(RNG&7)*4] + keywait (8 bump strings
  Go away.../Wait your turn.../Back offa me.../Excuse me.../I don't have time.../What's the big
  idea.../Whatcha lookin' for.../Know what you need?...; table file 0x3F00E); else PRINT DS:172D
  "Hi, Jason, how are you?  I just stopped in here to " + [54A2]:4E32[(s16)(s8)D319*4] (16
  activity lines file 0x3EFE2; D319 0..15; OOB OPEN) + DS:1761 "  After I'm done here, I'm going
  over to the " + selected j (--sel<0) k=D398[j]&7 PRINT 1C6C:(A561+k*0x10) building names
  (MTP 0x85..0x185, 16×16) + DS:178F "." + keywait. State offsets D310=state[4], D319=state[0x0D],
  D339=state[0x2D], D33A=state[0x2E]; D398/D399 = BldPosRec.b8/.b9. Proposed C fields: map4602[16]
  staging, npc_name[8][16]/bldg_name[16][16] staging, menu14_rows or general menu rows, append-only
  BldPrintSource strings/dynamic names/activity/bump, menu_cb(0x14). OPEN: runtime 4602 contents
  (MTP per-map), A461/A561 runtime MTP buffers, +0x17D relocation mechanism, D319>15 OOB,
  selected window host staging.
- **Heavy remaining cases audit (read-only, 2026-12-19):** module bases verified: 11B8 file
  base `0xCF80` (104E→0xDFCE, 137F→0xE2FF, 1441→0xE3C1); 0FDC 0xB1C0; Reko prints segment
  immediates as link+0x800 (`2FE8` display is really link 0x27E8→runtime 2965; templates in
  `0x01`/`0x1E` are STATIC EXE records, not runtime-zero). `0x01`: D30E 0→LOCUST 0x2B570,
  1→WASP 0x2B5ED, 2→CHAMELEON 0x2B764, >=3→WASP; story copy 0x7D, D55E/C620/C79D, UI 48B7
  if 3938==0 (1 RNG), cursor A44D=0xC04F/A44B=0xC3C, stream 0x280/2965, 24 render passes,
  1732/409A, scene 0629(D30C[0]). `0x23` (arena): P1 prefix/UI 48B7(1 RNG)+137F(1 RNG)+0629(8)
  (12/13+variable 183B:000A RNG), marker clear, D334 gate, D32F normal (1441 RNG 0/5/10/7 +
  1B41 restore + cursor A39/805D) / escape (D452/3780/3FE9 restore, 104E(0x89), 3x3 2965:0xA8
  markers via 2DA8 8 RNG/call, 1DA8, 1543:0C72(0), D452/79/7A clear, C620=8), E48E=0.
  `0FDC:1B41` fully decoded: E48E!=0→story0=3780; else slot=cur_story, story[slot]=story0,
  if byte0==FF stored[slot]=FF, story[slot][0]=FF, if slot!=0 story0=3780, restore 430E/3FFA to
  story +0x79/+0x7A, slots1..7 C620/C60F=8 all 8 +0xC=8, C614[slot]=3FE9[slot]; no RNG/UI.
  `0x29`: D31A!=0→i<=D31A UI 15E6(arg 0x0D/[0x0D-(RNG&1)]) draws=D31A; else CLEAR+4D8A+
  weapon 2ED8+0x11*C61F+4DA4+yesno(1) yes→C61F=0x0D; heal loop occupied slots: RNG draw,
  cap=(s16)(s8)C615*((RNG&1)+6), hp=(s16)(s8)C623, if hp>cap C623=(u8)cap (downward clamp,
  truncating; correction: not "recruitment/12-13 HP/heal"). `0x0C` 0FDC:17B9 real UI flow:
  runtime 4602 group filter, D398/D399 flags, menu 0x14, D339/group7/sel0 special D33A/D399[0],
  D310!=0 one RNG draw + 4E5E print + keywait, else 172D+4E32[D319*4]+1761 + selected
  246C:(A561+k*16)+178F/keywait (runtime 4602 contents OPEN). `0x1E` 11B8:104E COMMANDO
  template 2965:0x467, D456→C625/++, first D452==FF slot, RNG 3+9N (N=(RNG&3)+0xA)+variable
  183B:000A(0xFFFF). `0x2D` renderer-only: 4FBC 0→1, ENDMECH.CMP/STARLEAG.ICN/palette/blit/
  0086/086A/0259/1FBE/4CAC(1)/0388; 0 RNG/no story-unit writes. P1 now: 29/01/23 state+
  1B41+0C; P2 delegates 1E/2D; P3 needs live arena fixture (0629(8) later landed M4.1 `e03ac64`; 183B:000A(2) RNG HARNESS).
- **Hospital case 0x18 + 1431:000A implemented (`54c3685` cherry-pick `b5ddf57`):** BLD_STATE_325/326/335
  = state offsets 0x19/0x1A/0x29; BLD_UI_0800_4CAC appended; BLD_PRINT_HOSP_* and PRESS_KEY
  appended. Verified corrections: fee read `mov ax,[bx+4F6E]; cwd` signed word (same 0..7);
  cooldown branch does NOT call 0x17 and never writes D325; level text 1 First Aid / 2 Adv.
  First Aid / 3 Adv. First Aid / 4 Field Surgery / 5+ Hospital Surgery; treatment text 1
  MedKit / 2 Field Surgery Kit / 3,4 Hospital Facilities ("torn cloth strips" unreferenced);
  dice index 4*loc0C+loc8; doctor scan slots0..7 strict signed max C61E(+0xA); free-path pilot
  DS:1CA[unit[loc6].byte0]; 0800:19F3 1D6 rejection only RNG via bld_rng_draw; +0x19 carry
  unreachable fee<=750. 0x18: level=(s8)state[0x1A]; 0→1431:000A(0) no UI1FDF; else
  price=(s32)(s16)4F6E[level]; fail→newline+Come back+delay/drain+keywait+credits+=0x19+UI1FDF;
  success→credits-=price, 1431:000A(level), UI1FDF. 1431:000A: D335 cooldown window7+25A4/25CF+
  delay+keywait; doctor max; nested 0x17; no-wounded paid silent/free 2591+drain+keywait;
  window1/frame1/clear, treat loc8 overrides, tables quirks, fg 0A/1; per occupied cur!=cap
  newline+pilot+2587 dice=2601[4*skill+treat] mult/rolls 1D6 rejection, C623=min(cur+mult*sum,
  10*C615); tail fg0F delay+drain+Press key+keywait+UI 0800:4CAC(0)+D335=0x3F.
  New `selftest_bld_hospital` → **21 OK groups**; gates all green. OPEN: fee>7, dice index>=32,
  0800:4CAC body, host rendering/timing, +25 purpose, 25DE entry0 garbage; remaining 01/0C/1E/23/29/2D.
- **Room push/pop implemented (`ce56c9c` cherry-pick `a6cb2f2`):** cases `0x21`/`0x22`
  (1CD3:1052/105A→0FDC:1C9B file 0xCE5B / 0FDC:1A26 file 0xCBE6; true 0FDC base 0xB1C0).
  `BldRoomState` adds story_backup[0x7D] (3780), saved_primary[4] (430E), saved_secondary[4]
  (3FFA), unit_backup[8] (3FE9), cur_story u16 (0068), room_active u16 (E48E); reset zeros
  all. 0x21: story_backup=story[0], story[0]=static LOCUST template file 0x2B570 (125 B
  FNV 0x74bf06d6, name "LOCUST         ", +0x79=0/+0x7A=FF/+0x7B=0), slot1..7 unit[slot]+0xC=3
  and unit[slot-1]+0xC=3 (all 8 slots), unit_backup[slot]=byte0, byte0=0xFF (slot0 byte0
  untouched), room_active=1; no events/RNG. 0x22: saved +0x79/+0x7A slots0..3; CLEAR; PRINT
  DS:17A5 "Which 'Mech will you take into combat?
" (39 B); 1467:0B98 party menu model
  (candidates stored[i]!=FF if state[0x18] D324!=0 else story[i][0]!=FF; cur_story=list[0];
  per candidate PRINT story bytes to NUL + NEWLINE; menu17_rows=count, menu_sel[0x17]=0,
  menu_cb(0x17), cur_story=list[sel], menu17_top=1); backup story[0]→3780, copy
  story[cur_story]→story[0], story[0][0]=stored[cur_story]; same unit tail; C79D=0, C79E=FF;
  room_active=0. Verified correction: 1467:0B98 also prints pilot name/"'s "/D324!=0 stored
  formatter (closed 2026-12-27l; story-string-only was the earlier 2026-12-19 open state); out-of-range sel/cur_story guarded
  (original 8 slots unchecked); 0x23/0FDC:1B41 restore OPEN. BldPrintSource appended
  ROOM_PROMPT/ROOM_MECH; new `selftest_bld_room_pushpop` → **20 OK groups**; gates all green.
- **Slice D2 implemented (`5d66fd3` cherry-pick `32fb18a`):** cases `07` buy stock (credits==0 guard;
  clear/print/menu 7 with 0B5E wrap rows=3 + menu_sel[7]; quantity from new `BldNumberCb`
  (1543:0CDE callback; since `cb0b264` NULL runs internal editor when link has keys; 0 when no source); u32 clamp to credits; nothing/invested flows; holding
  state[0x68+4sel] += qty, credits -= qty; draw_col/text_y row 0x17 draws; 35 appended verified
  BldPrintSource strings), `08` sell stock (same shared body after E482 stock_count==0 guard;
  holding==0 guard; clamp to holding; holding -= qty, credits += qty), `20` personal armour
  repair (sel=state[0x0E] signed; type=C621(+0xD); idx=type-1; cur=C622(+0xE) signed;
  max=(s8)4DDC[idx]=4DDB[type]; max==cur→4C1C+keywait; diff/cost from 4F3E[idx] signed 16;
  nested bld_dispatch_state(0x0A); yesno_cb (0800:1A13(1), NULL=Yes; No returns unchanged);
  per-point loop while diff!=0 and credits>=cost (u32): diff--, credits-=c, C622++, UI 1FDF;
  tails 4CEE+4D14/4D4F or 4D67 + keywait via BldLink key source). New BldState number_cb/number_ctx
  + draw_col ([56B4]:39A0 staging, identity OPEN); key waits consume BldLink key source no-hang
  default. Out-of-range slot/type guarded OPEN; negative diff edge bounded. New selftest group
  `selftest_bld_dispatch_d2` → **19 OK groups**; gates clean/209/ai/full-loop strict/ledger/live_shots/
  fixture/bld_tools all green; RNG-neutral.
- **Slice D1 implemented (`310d950` cherry-pick `4eba3c9`):** cases `05` (training: D314/level,
  DS:491A/4EA2/4EB6/4948/4999/4F7E prints, level==4→D315=0, signed16 price formula with unsigned
  32-bit credits compare; success D315=1/C618++/credits-/UI 1FDF; fail D315=0), `06` (stock display:
  fg 1/2, credits DRAW_TEXT row1, E482=0/stock_count, u32 holdings state[0x68+4i], window fg 0F,
  stock names+CR, holding DRAW_TEXT at text_y, none→49D3), `09` (armour buy: menu_sel 0x0E/0x0D,
  D317=0, u32 4F26[idx*4], unsigned credits check, deduct, D317=1, UI 1FDF, UI 0FDC:13DE idx/4DDB[idx]),
  `0B` (weapon buy: menu_sel 0x10 + D318 6→0x11+6 / 9→0x12+9, idx=sel-1, u32 4F44[idx*4],
  credits check, UI 1FDF+0FDC:15E6(idx+1)), `0D` (unit picker: case 0x0E count, menu17_top=text_y,
  rows=count+1, sel17=0, pilot+newline prints, menu_cb(0x17), D31A=list[sel], zero-filled unused
  rows→0). BldPrintSource appended 9 verified sources (TRAIN_INTRO/LEVEL/SKILL/MAXED/POOR/COMEBACK,
  STOCK_NAME/NONE, NEWLINE); BldUiId appended 0FDC_13DE/15E6 with arg2 convention; new BldState
  menu_sel[0x29], menu17_top/rows, text_x/y, stock_count; bld_disp_print mirrors CR linefeed
  (x=0,y++) skipping 03F5 operand bytes (operator/width/scroll OPEN). Out-of-table indices guarded
  OPEN (no entries invented). New selftest group `selftest_bld_dispatch_d` → **18 OK groups**; gates
  clean/209/ai/full-loop strict/ledger/live_shots/fixture/bld_tools all green.
- **Slice C implemented (`c420e3a` cherry-pick `9fdb216`):** `bld_dispatch_state` adds state
  cases `0x03` (story0=FF, C620=8, cursor_x=0xC2E, cursor_y=0xC076; if state[4]==0 clear
  D4D7/D497/D457 when (D457&0x7E)==0x7C), `0x0F/0x15` (credits>=500 unsigned, deduct 500,
  signed slot=D31A*0x11, unit +9/+0xA++ and +0x10 OR 1/2, D31A=1 + UI 1631:1FDF else D31A=0),
  `0x17` (D325=0; occupied slots (s16)C623 != (s16)(10*(s8)C615) -> 1), `0x1B` (d55e[4]=0/0x92
  by story[i][0]!=0x4C + UI 1467:0002 arg0), `0x2A` (8x pos_save_x/y + pos_rec[i] x/y/b9/b8=77,
  single cursor_y++), `0x2B` (entry0 restore from pos_src staging -> pos_save/pos_rec, b8=70,
  b9=FF, w4/w6), `0x2E` (story[i][0]=stored[i] + 0x1B tail); UI requests `0x12/13/14/27/28/2C`
  emit `BLD_EV_UI` (`BldUiId`: 11B8_0002/080A/0925/1762/152F, 1467_0002 arg 0/1, 1631_1FDF;
  helper bodies OPEN/no RNG; 0x28 sets state[0x28] D334=1 iff staged w014a==0). New BldState
  fields d457/d497/d4d7[0x40], d55e[4], BldPosRec pos_rec[8], pos_save_x/y[8], pos_src_{x,y,w4,w6}
  + bld_pos_src_set(); loop records loop_bld_last_ui_id/arg; reset zeros fields. No RNG draws.
  New selftest group `selftest_bld_dispatch_c` -> **17 OK groups**; gates all green.
- **Remaining `1CD3:0004` cases audit (read-only, 2026-12-19):** all 31 remaining cases decoded
  from ASM with targets/file offsets (jump table `1CD3:1762`/file `0x19892`, base `0x18130`).
  Direct RNG only in case `0x29` (`1CD3:143C`/`14D2`); transitive RNG via `01`/`0C`/`1E`/`23`/
  `28` helpers (0800:48B7, 0FDC:0629/17B9, 11B8:104E/137F/1441/152F); all others RNG-free.
  Slice C proposal (lower risk): pure-state `03/0F/15/17/2A/2B` + mode/UI request events
  `12/13/14/27/1B/2E/2C` (and `28` flag with helper RNG delegated), room push/pop `21/22`
  (state/template copies) — needs new fields `d55e[4]`, marker arrays D457/D497/D4D7[64],
  position records D390/D4024/4056, `BldUiCb`/UI event ids; slice D proposal `05/06/09/0B/18/20`
  (shop/numeric helpers 1543:0CDE/1431:000A/1631:1FDF/13DE/15E6). Verified corrections:
  case `0x05` prints skill-level strings from `C618[D314]` (legacy "shop item type" label
  inconsistent; D314 writer OPEN); `0x09` price table entry 0 is a far-pointer value (index
  mapping OPEN); `0x0C` `0FDC:17B9` full contract later verified/landed M4.2a `2a8b323`; `0x2A/2B`
  source table identities OPEN; `1467:0002` semantics later landed M4.2a `2a8b323`; `01/23/2D/29` deferred.
- **BLD audit (read-only):** all 47 `1CD3:0004` cases classified (pure state/text/shop/party/
  room/renderer/combat); slices B-F proposed (text/decimals; shop+numeric editor 1543:0CDE;
  unit/party heal helpers 13DE/15E6/1431; building/room state 17B9/1B9B/1A26/position saves/
  1467; renderer/room/0629). F2 = 50 vertical-retrace frames (`1F3D:086A` → `0006(0x32)` →
  `0800:2A2B` drains pending keys); FB = `1F3D:0259` key + tick waits; implemented in `BldLink`
  (`a4b4f57`, below). Shared RNG: original BLD E8 uses same `207F:0BC0` state at 3858:4FC0 as
  battle/map/economy; new-game title path `0800:522C` re-seeds `25 13 90` (`0x1325/0x0090`);
  implemented via opt-in `BldLink` keeping 26 pins unchanged. E4 sound remains
  deferred until the rudimentary SDL2 square-wave audio slice (policy decided 2026-12-22:
  title `WWOODBT.SIF` PC-speaker stream + decoded `DS:0x5008` cue table/`E4` played via
  SDL2 audio callback, event-list selftests, silent-safe headless; exact PIT/Tandy timing
  HARNESS — see [`../btech-c/PLAN.md`](../btech-c/PLAN.md) M6.2).
- **Post-shot 48B7 draw landed (`af2a38d` cherry-pick `d1acfad`):** `battle_present_anm_index()`
  decodes `[BP-0x24]` (widx `0x0F..0x12`: party firer `<0xC` → 4, or 7 if `D55E[firer]!=0`;
  enemy firer → 3 only when target slot 0 and `D55E[firer]!=0`; widx `0x0A/0x0B` → 1 for
  target `<4` or `0xC..0xF`). `battle_present_shot` now takes attacker/widx/hit/rng and emits
  `BATTLE_DRAW_PRESENT_48B7` (raw `0BC0`) under hit ∧ widx>=7 ∧ `visible[target]` (42F6 cache)
  ∧ anm_index!=0; new ledger site `present_48b7`, selftest `v35_present_48b7`. Round2 C
  per-shot now == live `[9,12,13]`; `round_ledger.py` requires exact per-shot match (known-open
  allowance removed, 4 negative controls incl. old `[8,13,13]` rejected). **0 known-open**;
  all other rounds/rout/wrap and full-loop strict unchanged. Remaining opens: `0D32/0D6E`
  outer `1AE8:000C` 48B7 calls stay call-conditional (not drawn; gates do not fire in live4),
  stale-vs-fresh `42F6` cache interleaving, `D55E` not staged (clip identity only, not count).
- **Combat audit (read-only):** A8 `1000:5847` = `1465:12C7` file 0x17547 is NOT zero-draw:
  one transitive RNG path `1465:1AD6 -> 017D:48B7` (`play_anm`, file 0x7D00 `017D:4900`
  unconditional 1 raw 0BC0 draw); guard at 1ACA: hit ∧ widx>=7 ∧ target visible 42F6!=0 ∧
  [BP-0x24]!=0; [BP-0x24]=1 (widx 0A/0B & target mech), 3/4/7 (widx 0F..12 actor/target/D55E
  conditions). Post-fire 0D39/0D6E each 1 raw draw at most one per shot (full block 0..2
  draws). `1E52` tail is in `1E46`, not 12C7. E48E branch `1AE8:1D0C` is `call 0E4B` in
  room/dummy block 1C9A..1D58, 0 RNG, state/UI writes + clears E48E; only target 0x0D,
  E48E!=0, dummy flag; low priority. `240B`/`06C3`/`324C`/`327C`/`17BB`/`1ECE`/`1314`/`18EF`
  are presentation-only (no RNG/no gated state); `09ED` write is modeled/gated exact;
  `0FAE:0C63` trailing C614 loop 0EA5-0F1F decoded: for empty C614 records clear unit x/y
  to FFFF except i=0, D55E=0xFE for unit>=0x10, i=0 sets D55E[4]=0x96. Remaining opens:
  which 1AE8 48B7 site fired live (1AD6 now implemented; 0D39/0D6E call-conditional not drawn;
  stale-vs-fresh 42F6 cache open), tail scratch gate, room-mode block, degenerate 193B/no-target,
  111 hitloc records lacking defender staging, corpus metadata.
- **BLD F2/FB wait semantics + opt-in shared RNG `BldLink` landed (`be79d6c` cherry-pick
  `a4b4f57`):** verified E8 body 0FDC:04E2 calls `207F:0BC0` exactly once (shared state
  runtime 3858:4FC0, image default 04 03 02 file 0x3F170); new-game seed file 0x862C
  attract/demo `0800:522C..5238` writes `[4FC0]=0x1325/[4FC2]=0x0090` → `25 13 90` (normal
  new game uses 04 03 02; corrected 2026-12-22). `BldLink` (caller-owned
  `BldState.link`, bld.h): optional callbacks `rng_next`/`wait_frames`/`key_ready`/`key_read`/
  `key_buffer_read`/`key_pending` + `scripted` flag + counters `rng_draws`, `frames_waited`,
  `keys_read`, `buffer_keys_read`, `keys_drained`, `key_timeouts`, `drain_overflows`, `last_key`;
  NULL link = legacy exact pins. `bld_rng_seed_new_game()` (legacy name) writes demo seed
  25 13 90; `loop_bld_set_link`,
  `loop_bld_link_game_rng(on)` (draws from shared `g.rng_s0..2` via `rng_draw`),
  `loop_bld_wait_ticks`; `loop_seen` bypasses HALT_LOOP when linked RNG is attached (external
  state not snapshotted; step cap still guards). F2 link: 50 frames counted/callback + 0800:2A2B
  drains pending keys (scripted `[3938]` skips; cap 4096 + overflow count). FB link: scripted
  0x48 marker → 0x1E retraces then next byte, pending key discard → `[0152]=1`, 1 retrace,
  0x50 → `[0152]=1`; interactive `key_read` returns <0 as no-key timeout; legacy FB pause skipped
  when link has key_read. New selftest group `selftest_bld_link` (19 checks) → **15 OK groups**.
  Remaining OPEN (at audit): `[56F2]:458C` demo key-recorder branch of FB and `0x48` mapping
  (later M4.2b `54bbcbc`: mapping is `'h'→'H'` not F10; recorder link + phase APIs landed);
  wait_frames counted full frames only (`[32AC]` phase omitted; later M4.2b landed phase);
  counters caller-owned cumulative
  (bld_state_reset clears link, never seeds shared RNG).
- **0FAE:0C63 trailing C614 loop ported (`9185b80` cherry-pick `44c06cb`):** verified runtime
  label link segment 0E31, function file 0x12373, trailing loop 0EA5 file 0x125B5 bytes match
  listing; loop i=0..15, processes only C614 record byte0==0xFF (record ES:[i*0x11+0xC614]),
  unit=i+4 (+4 if >=0xC => i0..7→4..11, i8..15→16..23), i!=0 x/y (0x4036/0x4004)=0xFFFF
  (order y then x, same value), unit>=0x10 D55E=0xFE, i==0 D55E[4]=0x96; C614 read-only.
  New `battle_clear_empty_c614` appended to `battle_dissipate_heat`; selftest
  `v36_empty_c614`; live4 exercises empty records (r1 records 3-10,14; later 11,15) but
  cannot discriminate writes (dead units already x/y FFFF, D55E not checkpointed) — no
  regression; full-loop strict/ledger/combat/ai unchanged. Remaining opens unaffected.

## Open items (deduplicated — canonical details live in the linked docs)

### btech-c Ring 5c ([`btech-c/README.md`](../btech-c/README.md), [`btech-c/PLAN.md`](../btech-c/PLAN.md))
- **AI targeting C2** — producer ported 2026-12-17 (Ring 5d-a): `battle_ai_select_target`
  (slot-class paired scan + `0BB5` octile distance), `battle_ai_pick_weapon` (`10A2` stage
  scan/gate), `battle_ai_plan_unit/all` (`03AB` order_queue entry0 mode+packed coords,
  target_table stages 0..9/11, stage 10 FF, heat cap >=0x1E, infantry stage0 only), plus
  `BattleState.order_queue[24][12][4]`, `BattleUnit.ammo_stage[12]`, `v16_ai_plan`; spec
  §3.3. **Wired (2026-12-18):** producer + autonomous round executor (`battle_ai_plan_all_ex`,
  `battle_run_round_ai`, `battle_run_round_manual`, `battle_run_round_exec` sharing
  `battle_run_round_exec_core`); `03AB` destination/melee `097C`/D333/D331 done in v21–v23.
  **Open residual (updated 2026-12-19):** D55E staging/clip identity (needs live capture),
  marker id 0x7C identity + D497/D517 semantics, tail scratch-gate attribution, C620 alias
  writer semantics, room `[569A]:0x65B` (later resolved M3.2b `3a23991` = URBANMECH), staged dummy_flag writer (`0CAF`), 16AB presentation,
  manual redraw, residual no-target wrap/193B guards (original unbounded; keep C guards), live
  hitloc row/link staging absent. Closed: outer `0D39`/`0D6E` modeled v37 + 3986
  setter/clear `2a577ca`, 42F6 pre-refresh snapshot v35, 1E46 marker ring v40, 1AD6 ANM
  `d1acfad`, 0C63 C614 cleanup v36, E48E room branch v38, 0E4B cache v32/v33, rout draw v31.
- **A6 kill cleanup** — ported (`battle_kill_cleanup`, `v14_kill_cleanup`, spec
  [`combat-system.md`](combat-system.md) §7.14.6). Room/dummy E48E branch modeled v38
  (`battle_present_room_dummy`; 0E4B helper v32/v33; `[569A]:0x65B` source later resolved M3.2b `3a23991` = URBANMECH).
  Old `0000:EB34` description is a different routine; separate `0000:EAEE`/`1467:0D7E`
  path clears per-unit path-step array (NOT fog).
- **Per-round sequencing** — 12-pass × 24-unit × 12-stage engine ported (`battle_run_round_staged`,
  `v15_sequence`; legacy `battle_run_round` maps each order to stage 0; target-table cleanup part
  of `0FAE:0C63` added). `BP-120`/`round_count` semantics resolved: accepted non-zero movement
  count per slot (0..12), not pass index. **Port status (2026-12-18):** autonomous executor core
  `battle_run_round_exec_core` implements the movement loop (`100E-11D3`, simplified occupancy
  blocker — terrain/tile-cost/16AB-adjacency/`0006` parity residual), the attack stage loop
  (`0DDD-0F03`), full `10A2` picker (v23), order-queue consume and heat once. **Open residual:**
  epilogue `17BB` presentation/detail calls and the approximations listed in
  `combat-system.md` §3.9.
- **Crit presentation side effects** — closed 2026-12-28a: `battle_crit_handler` sets `0x4586` under the `DS:2E38` `combat_messages` gate; `183B:24F0` prompt/default wiring remains OPEN.
- **Struct offsets partly unverified** — code operands verified for ammo `+0x27..+0x32` /
  enemy `C363` alias (v27) and `C756`=story `+0x32` Jump MP; record-layout conflict vs
  actuator/crit bands, heat sinks, and walk/jump fields remain open; see
  [`formats/memory-map.md`](formats/memory-map.md#mech-data-format-125-bytes-each-stride-07d).
- **A4 halve** — static audit: scratch-only, no reachable halved story write (high confidence);
  listing gap `07EB-084A` and optional live watchpoint sweep still unprobed.
- **Optional live confirmations** — `32AE`/`3750` infantry branch and `D346!=0` star-map branch have no live nonzero sample; gap-11 live damage delta; `45CE`/`4554` presentation state.

### Historical Godot / Track 1 (archived [`archive/godot-track/roadmap.md`](archive/godot-track/roadmap.md); active plan [`../btech-c/PLAN.md`](../btech-c/PLAN.md))
- **T3 end-to-end differential (audited 2026-12-18):** current coverage = 209-record corpus
  (68 rule-level + 141 live shots; `combat_diff.py` 209/209) + one live AI plan+round fixture
  (`ai_round_game5_v2`, `ai_diff.py`, 0 known-open notes). **Full-loop raw capture live4**
  (`/mnt/data/opencode/full-loop-live4`, 4 rounds + wrap-up; untracked) now exists.
  **Tracked fixture/comparator** `fixtures/runtime/full_loop_game5_v1.json` +
  `tools/playtest/full_loop_diff.py`: **FULL LOOP DIFF OK (strict)** — plan + 4 rounds +
  wrap exact, 0 known-open notes, 10 negative controls (v33 gates 32AE/3750/45CE/4554/map_base
  every checkpoint). v31 model fixes: `battle_post_round_rout`
  (`183B:0D6D..0ED2` one draw when no enemy mech active and `[374C]!=0`, `&1`; enemy-mech
  branch clears `[374C]`) and actor-only `396C=FF` clear (`1AE8:1E28-1E34`); enemy planning
  clears `[374C]` (`183B:082F`). Gaps: (a) the 141 live-shot records are now routed via
  `live_shots_diff.py` (120 routed/18 partial/3 unroutable/0 hard mismatches; after
  067ad12 overlay: 4 known-open notes, 7 negative controls); (b) `0800:0E4B` cache helper/wiring implemented
  v32/v33 (`6f3f41c`/`abe31b5`) and 32AE/3750/45CE/4554/map_base gated strictly every
  checkpoint; 240B/06C3/324C/327C presentation-only; 1AE8:1D0C E48E branch modeled v38;
  (c) `BattleDrawLedger` + `round_ledger.py` implemented for 1AE8 inline sites (round totals
  exact; round2 exact `[9,12,13]` with `present_48b7` modeled at `1AE8:1AD6`, 0 known-open,
  4 negative controls; live per-site addresses not separable); (d) A8 `1000:521D→5847` =
  `1465:12C7` conditional 1 raw draw `1AD6→48B7` now implemented (`d1acfad`); outer
  `0D39`/`0D6E` modeled by `battle_present_post_shot` v37 (3986 setter/clear `2a577ca`);
  (e) 0C63 trailing C614
  loop implemented v36 (`44c06cb`, `battle_clear_empty_c614` + `v36_empty_c614`);
  presentation 240B/06C3/324C/327C audited presentation-only; (f) BLD F2/FB wait + shared RNG
  `BldLink` implemented (`a4b4f57`, 15 OK groups; eventually all 47 dispatch cases have bodies);
  runtime F1/F2/F3a (`c5e6c77`/`7c51815`/`fc5e45a`) + world entry F3b (`c0e1faa`) landed;
  26 OK groups. BLD dispatch slices A-E complete; runtime F3b open items in WIP below.
- B5 viewport struct / `w4FBC` push–pop — **resolved 2026-12-17**: no viewport struct,
  set-clip or push-pop exists; scatter-global render state in `1DE9` (Reko `246C`) +
  per-call blitter rect `B78A..B79C`; `w4FBC` read only in `1F3D:049D`'s CGA decode tail
  (effective only on `w4FBA==0`; inert EGA/VGA; see [`engine/viewport.md`](engine/viewport.md)).
  Remaining: exact combat panel layout (stats U1 closed; `w3988`/`w37FE` resolved).
- B7 save round-trip verification (shipped saves 3913 B, round-trip + save↔DS map still open); B9 sound/music format; B11 design-intent archaeology.
- **Viewport/engine open**: exact combat panel layout mostly mapped (stats/status closed;
  window/menu UI engine verified; `1774`/`193B`/`28DB`/`2B87` and `1465/0FAE` message gates
  verified 2026-12-17; `40B4` is per-unit path-step array, NOT fog); remaining opens are
  live-only message placements, and complete shared-function map (pass 4 CRT/stdio/heap/input/sound/timing; pass 8 UI).
  (Resolved 2026-12-17:
  adapter matrix keys 1/3/4 → modes 0x04/0x0D/0x13; key2 Tandy = BIOS mode 0x09,
  unsupported by Spice86; `1C83` count = 13 side calls/18EF, 182 tile calls total;
  `275C` 8×8 cell stamper all 4 adapter modes; `A400`/`A800` writers; `w37FE` text colour;
  `w3988` tile/location load state; object layer producer 183B:27C9.)
- Economy: see [`economy.md`](economy.md) §Open questions — threshold writer (`50 → 3000`),
  `D378` dip, growth timestamp, historical −6/+6 per-keystroke isolation, finance block `D55D`,
  `D390` source tables / rows 3–7 / refresh, `fn0DAB_094B` credit-add, save↔DS mapping. (ComStar
  buy/sell matrix and the stock-holdings change tick are decoded — see `economy.md`.)
- `replay_corpus.py check` needs the Unicorn venv (build, `--selftest` 10 OK, `combat_diff.py`
  209/209 re-checked 2026-12-17 on `e22cd23`).

### Story / manual gaps (detail in [`story/story-system.md`](story/story-system.md) §17.11 and [`combat-system.md`](combat-system.md) §25.6)
- **S3** micro: `C724=='L'` writer proof, `C61B/C61C` consumers + strided alias, `458C` purpose,
  HOSPITAL `SET 05=FA` collision; `0xD310` alias resolved M3.1 `b74b749` (`D30C[4]` invasion
  flag, only writer `0FDC:0629` grading); `0x1BEE` text is reachable on TRAINING entry while
  `D320!=0` (corrected 2026-12-22).
- **S4** exact cap-gate branch mapping (needs `_ip`-base resolution).
- **S5** cap=2 source, loadout-effect proof, "stack small lasers" vs flavor.
- **S6** ammo-price segment anomaly, cap=2 source, garage fees (S7).
- **S7** fee/park reachability (F6-Yes silences / post-FF blocks), rampage/Kurita text sites,
  theft requirements + menu-31 mapping.
- **S8** `D346` identity; FROB ends 0xDD9 with no `0xE00+` content (resolved M4.3c `c79055b`; face puzzle is HUT); `D30C[0x0E]` writer resolved M4.3a `42e2687` (F5 case 0x0E occupied unit-slot count 1..7, not stored raid flag).
- **S9** phase-flag writer resolved M4.3a `42e2687`: `D30C[0x0E]` = F5 case 0x0E occupied unit-slot count; viewer proof uses unit-slot occupancy (see story-system M4.3a).
- **S10** resolved M4.3c `c79055b`: raw/payload off-by-two; payload 0xDBE is Medical success RENDER_TEXT page, gauntlet passable (Q3/Q4/holodisk repair/cache directions/F4 35=1/F4 36=1 replay).
- **S11** live walk-to-hut confirmation.
- **S12** BLD `0x18/0x19` identity, 7-check polarity + table bytes.
- **S13** live: rental pool/UrbanMech, flee-award, salvage suppression, `D343` cascade, own-loss deposit.
- **P1** salvage: bar↔Tech identity, `C743/C744/C620`-band/`3954` semantics, `maxC61D>4` overrun,
  scrap ×slot intent, `AAA6` writes + runtime differential.
- **P2** wounds: +25cr fail refund, idx-32 text over-read, BLD marker→digit decode,
  MedKit/FieldSurgery mechanical role, rebuild case mapping.

### Combat micro-items ([`combat-system.md`](combat-system.md))
- **C8** open micro: `469F/5344` fork semantics, `3772/[bp+6]` enums, rows 12–23 / `0x380A`/`0x3890`.
- **C11/C11b** live: per-mech `0x1F6` stream bytes, leaf PIT details, O15/O6/O8/O10/O12–14 content,
  mode semantics, `[bp-24]` source, `2556` enum, `4586` lifecycle, `4602` remap.
- **U1** actuator outcome enum (`10`/`0x14..0x17` vs `ds:0x1269`).
- **E1** Spectator copy path live trace; **E4** rout-restore live confirmation
  ([`t3-differential.md`](t3-differential.md)).

---

## Settled facts (do not redo; canonical docs win)
- Deep-water block rule = 8×8-block grids OR at `ES:0x424`/`ES:0x664`, checked at block edge
  (`ES:0x7A4`), not per-tile property — [`world-map.md`](world-map.md) §7b.
- Mech 125-byte layout: current armor `+0x11..0x1B`, structure `+0x1C..0x23`, max armor
  `+0x56..+0x60`, max structure `+0x61..+0x68`, crit bands `+0x33..+0x55` —
  [`formats/memory-map.md`](formats/memory-map.md).
- Heat: thresholds 8/13/17/24, cap 30 (upper clamp quirk), `wLoc06` formula + surge/relief —
  [`combat-system.md`](combat-system.md) §24.
- Crit handler `0FAE:11AB` message is `"\rCritical!"`, `0x4586` is a notification flag (not ammo
  explosion) — [`combat-system.md`](combat-system.md) §7.14.1.
- Per-round sequencing (`1465:000C` outer 12 passes × 24 units × 12 stages) implemented in `btech-c`
  `battle_run_round_staged` (`target_table` 0x3800 `0x80` consume, stage 0xB kick/skip, `combat_active`
  0x14A guard, heat once); legacy `battle_run_round` wrapper stage-0 only — [`combat-system.md`](combat-system.md) §25.1.
- A6 kill cleanup (`0EC0:0A35`) implemented in `btech-c` `battle_kill_cleanup`: status/marker, 0x3800
  target-table scan, story byte0 save/clear, flags, party owned-unit unlink/pos, anim type —
  [`combat-system.md`](combat-system.md) §7.14.6.
- A7 wrap-up (`0728:0002`/`0DAB:0002`) is implemented in `btech-c` `battle_wrap_up`: armor pool
  from marked enemy wrecks (`393C`), descending loc min-need repair, structure only if max Tech
  >=4, Tech>=2 `0xA2→0x22` probe repair, Tech>=3 high-bit salvage bounded by enemy item counts,
  scrap credits `(holder * Σ((RNG&0x7F)+90))`; quirks (count not gating Tech2, holder 0 skips
  scrap) replicated — [`combat-system.md`](combat-system.md) §25.6.13.
- BLD decrypted text is literal ASCII (no post-decrypt mapping); real typos only `craftmanship`,
  `proprieter` — [`formats/file-formats.md`](formats/file-formats.md). **Loader/base correction
  (2026-12-18):** raw `.BLD` = 2-byte LE payload length + encrypted payload from raw offset 2;
  payload loads at `3092:00A0` (decrypt 0x2328 at loaded 0xA0 = raw offset 2), interpreter base
  `3092:00A0`; no plaintext 8-byte header/signature/content-type (raw `ee c6 eb ea` is ciphertext
  of `FE 06 FD FA`). Old raw-offset-0xA0 model skipped first 0x9E payload bytes.
- Full-loop v31: post-round remainder-rout RNG draw `183B:0D6D..0ED2` (`battle_post_round_rout`,
  one draw `&1` when no enemy mech active and `[374C]!=0`; odd = enemy humans flee -> wrap),
  actor-only `396C=FF` clear `1AE8:1E28-1E34`; full-loop fixture strict exact (0 known-open).
- `32AE` (legacy C `heat_vis`) = `0800:0E4B` render-derived terrain/cover modifier; `3750`
  (legacy C `heat_range`) = raw map tile property `map[0x7AD+cell]`; NOT heat. `45CE`/`4554` are
  mech row-above tile and Y-parity render caches. Dead/offscreen slots stale-retain.
- Stats/status (2026-12-17): View A 3D40/3FAE = 24×40 overhead map stamp + 3×3 map-cell blocks (no BTSTATS); View B 1467/1AFE = BTSTATS background + exact fields/bars; `174C(x,y,armor,aux)` bottom aux (colour4) + upper armor (colour2); `1858` lights from fill onward; View A sets `[014C]` (not w014A).
- Window/menu UI (1E56, 2026-12-17): descriptor table `[56DE]=0x29D8` live; 16B window recs id*16 (x,y,w,h,fg,bg,cursorX,cursorY); menu recs `0x90+id*16` (Yoff,width,rows,sel,colour); `0281` load, `0388` clear/cursor reset, `0004` 9-patch via [4FA4]+`01E7` shape-run/`275C` corners, `03F5` controls (02/06 next bg/fg, 09 next cursorX, 13 column pad, bit7 mask+stop), `07CB` scroll via 245C, `0AE5/0A3B` heap 8×8 cells, `0B5E` highlight menu (Enter/Space confirm, ESC ignored), `0D1D` aliases (W/A/D/X/Q/E/Z/C/numpad; S unmapped), `1543:0CDE` numeric editor. SPACE menu: 7 rows fresh (Load present), party slot 0–3 non-FF → **8 rows inserting Allocate** (Load still present; live descriptor proof `0C/08/08`).
- Engine map (2026-12-17): `207F:2FDC` = alloca/`__chkstk`; `33D0/3580/366A` = MS C stdio; `38FD/3874/38E2` = heap; `3EC4` = 32-bit shift; `3BDC` = kbhit; `1F3D:0525` = palette loader (not anim); `135D` = 13 funcs, no DISP/LOAD/INIT/CLEAR table; `1F3D:0FEE` absent (`207F:0FEE` DAC palette); no EMS/XMS/INT33; input = `207F:0B8A` negate → `1F3D:0259` buffer/ticks → `0800:218F` dispatch; sound = `1FC5:0002` sequencer + `204B` IRQ0 PWM; TITAN-shared 25 funcs = MS C runtime + Westwood planar/text. Canonical docs: `engine/README.md`, `engine/fingerprint-mines-of-titan.md`, `formats/memory-map.md`.
- Viewport/VRAM (2026-12-17 live proof): 4 VGA bit-planes share every aperture offset; pages
  `A000` visible / `A400` 256×16×16 tile atlas / `A800` staged image / `AC00` 4-plane map
  composition; `B800` CGA-only; plane-select recombination matches screenshot 64000/64000;
  on the world map `w014A=1`, `AC00` cols 13..39 == `A000` cols 13..39 all 4 planes
  (21600/21600 bytes). `w014A` = world-render gate (nonzero renders map; zero runs BLD/text),
  not a suspend flag ([`engine/main-loop.md`](engine/main-loop.md)).
  Screen 320×200, 40 B/row; map cols 13..39 (27 B=216 px), left panel cols 0..12 (104 px;
  `0x50` not a panel width). No viewport struct/push-pop; `w4FBA`=`0x3858:0x4FBA` (boot
  adapter only), `w4FBC` read only in `1F3D:049D`. `tB764` render mode (live EGA=2);
  `24D7` mode 2 GC `0x0105` = write mode 1 4-plane latch copy; `18EF` GC `0x0205` mode 2 +
  `GC[8]=0`; text `03F5→00D5→2251` direct to A000; asset `049D→0260→A800→0086→245C→A000`.
  Full model: [`engine/viewport.md`](engine/viewport.md).
- Economy: new-game credit init = 20 (35 at map entry, cap 50); no daily reset gate; ComStar uses
  shop cases, **not** `0x2A/0x2B` (`0x2A` = THEATER.BLD only, `0x2B` = TRAINING.BLD only).
  **REPAIR/Mechit-Lube ammo purchase (2026-12-27k, group 77):** F5 0x2C `11B8:1762` is the
  second 1543:0CDE caller; blocking path stages party menu 0x17, per-weapon numeric prompt,
  carry/max/money/no-ammo/damaged key waits; per-round prices `0A 0F 19 1E 1E 3C 50` (raw 0x18
  constant 2), UI 1FDF per round + final; legacy sync unchanged.
  **Interactive C99 ComStar (2026-12-27j, group 76):** stock picker menu7 + 1543:0CDE numeric
  editor are blocking/resumable (`BLD_STOCK_WAIT_MENU7/NUMBER`, `LOOP_BLD_PAUSE_STOCK_MENU/
  NUMBER`), shared menu7 defaults/persistence, live window text/draw geometry sync,
  `1631:1FDF` left-panel credit refresh, `world_bld_return` credit/holding sync; legacy 26
  BLD pins unchanged — [`economy.md`](economy.md) C99 reconstruction section.
  ComStar buys/sells all 3 stocks at 1 cr/unit with clamps/gates; **stock-holdings change tick**
  runs on D323 wrap only pre-invasion (`bD310==0`, `wealth>=threshold`): `cx=RNG&mask[i]` (masks
  255/7/1), `cx?h*100/divisor:h*divisor/110` (divisors 96/90/48), BakPhar `>>2` guard; observed
  ×100/90 on GAME5 load ticks. `D390` rows are seeded scratch, not a share quote —
  [`economy.md`](economy.md).
- M4.4b1 full 2DA8: `Bld2da8Host`/`bld_invoke_0800_2da8_host`/`bld_invoke_0800_4621`, exact
  1DE9 model (`loop_world_exact_*`, block codes 1DE9:7A4..7AC), 32B3 load/3D40 exit/4D57 gate
  refresh; MTP read always runs, only trailing 28CC(2) conditional; 28CC = DOS drive-select
  INT21h AH=0Eh; cell table 2965:0030/EXE 0x2B2B0; MTP offsets/ramp; GAME5 MAP5 32x32 cursor
  0x0215/0xC035 codes 98 99 9a 9c 9d 9e 3e 3e 3c; ev028 9d..27 = cursor 0x0220/0xC041; fresh
  MAP1 exact codes 93 94 95 9b 9c 9d a3 a4 a5 vs legacy pins; 32B3 mirror preserves save RNG/
  D390; GAME5 runtime WorldMap MAP5 sync closed 2026-12-27b; EGA 00D1 counted/missing-file retry headless/non-EGA OPEN
  — [`formats/memory-map.md`](formats/memory-map.md) M4.4b1.
- M5.3d Show Overhead Map: `3D40`/`3FAE` wired (`LOOP_MENU_OVERHEAD`, visibility[2048] mapped
  in save, `bld_invoke_0800_2da8`); center `MAP<cellByte>.MTP` load (`3B68/3BB6/3B22`, 28CC),
  `<0x90` TINYLAND state:4588+tile*0x20, `>=0x90` 45C2/1F51, `1F04` stride 0x28, 0971 DX
  clear, forced exit D346!=0||D310==0, GAME5 cursor 0215/C035; hint 09F7/0A16; cursor 2×2
  RNG draw iff on-screen; exit 3×3 2DA8 only D346==0 + 1DA8; 68 OK; remaining blink collapse/
  endgame 135D room reveal no-ops (ENTRANCE arg14/D342)/missing MAP retry/TINYLAND range OPEN — [`formats/memory-map.md`](formats/memory-map.md)
  M5.3d.
- M5.3c Allocate/Inspect: `4D57` 9-byte ES:1DE9:[0x7A4..0x7AC]&0x80 gate (GAME5 live bytes
  9d 9e 9f 3e 3c 26 3f 39 27 refusal); pass `1467:0002(0)`+4CAC(1)+0388; fail window7+DS:ACE
  +086A+0259. `378D` window6 prompt DS:6FF + char screen (armor 4DDB-C622, traitor DS:7FF
  D333&&D331==slot sets 374A=1, MedKit/Mapper/Field Surgery Kit flags, mech roster) +
  0DAB:1AFE detail (header DS:127E, name/tons/pilot/rider, bars, armament/actuators, 11 armor
  bars, heat clamp) with BTSTATS.CMP background/load-once and pre-detail heat zero; new
  `bld_assign_1467_0002`, `bld_party_menu_candidates`, `BldState.heat[8]`, `loop_world_block_
  codes[_set]`, inspect menu kinds/accessors; group 67 67 OK; remaining 1467:0002 interactive
  loop/1AFE palette cycling/heat blink OPEN; 0x7A4 load refresh closed M4.4b1 `743530c` —
  [`formats/memory-map.md`](formats/memory-map.md) M5.3c.
- M5.3b settings/heal: `0800:3BD0` uses window1; main DS:896/menu0x21 yoff0 w25 r6 col0E
  cursor(6,5); movement DS:8F9/menu0x27 yoff1 r3 sel [015A]-1 -> [015A]1/2/4, D34E forces1;
  speed DS:92F/menu0x22 -> [015E]0..5 default2 +4CAC(1); outtake DS:95D/menu0x26 -> D35B=
  state[0x4F] + DS:AC4 masks 3/F/3F `(raw&mask)==0`; quit DS:993/9CF default No Y/y/Left=Yes
  N/n/Right=No Enter/Space -> [0152]; heal `2D72` -> `1431:000A(0)` via new
  `bld_hospital_free`, 4CAC(1)/4CAC(0) panel/heal sink; Allocate/Inspect/Overhead remained
  stubs at M5.3b (closed M5.3c `4a01e8d`/M5.3d `d92a227`); group 66 66 OK; HARNESS timing/delay/combat-speed/outtake-presentation OPEN —
  [`formats/memory-map.md`](formats/memory-map.md) M5.3b.
- M5.3a Save/Load menus: `0800:2C50` SPACE action menu (7 fresh/8 party rows, window1 top/height
  13/12, menu1, frame1, cursor (17,6)/(17,7), Allocate row2) + `32B3` Load (window3 (1,13,11×11)
  no frame, DS:05C7, menu0x28 0x2BCC0, Cancel row6, slot DS:0158 Game1..6) + `35D3` Save (gate
  D34E==state[0x42]; refusal window7 DS:6D2; normal window3 DS:0673 no frame; no overwrite
  confirm; success silent, fail DS:6AD fg4) wired in loop.c/.h; new loop_menu_* APIs,
  saveload_load_slot_status/saveload_save_slot(_path)/overrides, world_write_file; shared menu
  selection persists across reopen; group 65 65 OK; tracked saves untouched; remaining
  non-Load/Save stubs (3BD0/heal landed M5.3b `a8111a3`; 4D57/378D landed M5.3c `4a01e8d`;
  3D40 landed M5.3d `d92a227`)/refusal delay/U-SAVE-4/truncation/other-map OPEN —
  [`formats/memory-map.md`](formats/memory-map.md) M5.3a/M5.3b/M5.3c.
- M3.3c restart correction: `0800:4DC7` (`0800:4DC7..5135`) calls `2DA8(4,1)` at `0800:4FF8`
  and `051B` at `0800:5094`; full restart = pre-vector + 8 inline draws + 2DA8 8 draws/map
  staging + 051B projection; `loop_restart_new_game_full`/`loop_death_prompt` Yes wired;
  startup 273-draw pin unchanged; 64 OK; earlier "does not call 2DA8" claim corrected —
  [`combat-system.md`](combat-system.md) M3.3c.
- M3.3b combat HUD/effects: exact HUD windows 4/3 88×88 at (8,8)/(8,104) from descriptor table
  0x2B9B0; exact force/engage/shot/crit/weapon/armor/party text APIs; engage Yes 0 draws/No 1 raw
  draw `(draw&3)!=0` evaded; fire stream DS:0x41D8 `7C 7D 7C FF`; blit base 0x68 acting/0xFA
  target; walk 4th-pass gate Tandy-only (`w4FBA==1`), EGA every pass; marker mask
  `(id&0x7E)==0x7C` toggles only 0x7C/0x7D (0x7E/0x7F wrong); path glyph DS:0x3B06 width3 slots
  0-3/12-15 else1; `PARTY WIPED` not in UNBTECH.exe (M3.3a HARNESS string); screen pins
  S62/S63_PANEL_FNV 0x19FE7E9E, S62/S63_REAL_FNV 0xCC4C1847; 63 OK; remaining OPEN in
  [`combat-system.md`](combat-system.md) M3.3b.
- M3.3a combat presentation: victory order 04F9 salvage before wrap-up/scrap/1251 tail (grant
  consumes wreck → no scrap); party-wipe [014A] cleared by battle, latch 0800:0496, loop_run
  prompt default Yes→4DC7 full sequence pre-2DA8 vector+8 draws+2DA8(4,1) 8 draws/map stage+051B
  projection (M3.3c `23dd7e4`; earlier "no 2DA8" claim corrected), No→[0152]=1;
  battle view map+units `(rel&0x7F)<<3` + messages (M3.3a HARNESS panel bars audit-only; pins
  `0x1200A640`/`0x04B9A7F9` superseded by M3.3b `0x19FE7E9E`/`0xCC4C1847`); [569A]:0x65B noted
  elsewhere — [`combat-system.md`](combat-system.md) M3.3a/M3.3b.
- M3.2b combat residual: `[569A]:0x65B` = runtime `0x2965:0x65B` = URBANMECH template (DS:0x569A
  file 0x3F84A=0x27E8 = DS:0x54F2/0x2DF8; EXE file 0x2B8DB FNV 0824F0ED); marker 0x7C packs
  D497=(x|y)>>8/D4D7=x&0x7F/D517=y&0x7F, bit0 toggle `(id&0x7E)==0x7C` two-frame impact;
  `40A2` write-only (4 whole-EXE `A2 40` hits all writer stores, no consumer); `3992` shared
  word/readers; `4014/4024` view sync; arena `0629(8)` auto-wire synchronous via `BldLink.mission`
  + D32D verdict (`183B:136D`) — [`combat-system.md`](combat-system.md) M3.2b.
- M3.2a integration: live-world prop-0x0F was `--world` HARNESS origin cursor `(0,2)` reading
  dither tail; real cursor `0C45/C019` gives 576/576 passable natural encounters; unified record
  views `400C=4004+8`/`403E=4036+8`/`4072=406A+8`, `pos_409a` 24, 24-slot D55E/40A2 mirrors;
  `183B` arg0 save+spawner vs arg≠0 forced engagement/arg2 map state; `40A2` writers only/no
  reader in exported Reko — [`combat-system.md`](combat-system.md) M3.2a.
- M3.1 encounters: gate `(RNG & (s16)D330)==0 && D310!=0 && D346==0` with unconditional
  `207F:0BC0` draw each 0800 iteration; `D310` = `D30C[4]` invasion flag (only writer
  `0FDC:0629` mission grading when `3772` armed), pristine 0 = no random encounters; D335
  decremented but untested; 28DB immediate loop-top match returns 0; natural spawner pin 92
  draws/records 10/13/15/active `{15,18,21,23}`; GAME5 map seed 10 03 02 battle 3 rounds/
  credits 57→60; arena/183B presentation HARNESS — [`combat-system.md`](combat-system.md) M3.1.
- M4.4a story state: `[53D0]:0xFC/+0x64` & `[5604]:0xFC` write-only (no reader); MAP11 via explicit
  `2DA8(0x0B,4)` + different MTP; `2DA8` DESTRUCT.ICN(w4FBC=1/latch3988)/restore BTTLTECH 4621;
  **no runtime tile-property writer**; `1631:11AB` budget loop & prop20 b0055(r2>3 cap3)/
  b0056(r2<=3 cap2) swapped-corrected, sub3 clears +0x1F/E484, sub4 163E(+0x55,1); marker D517
  never cleared; NPC D398 high n/w waypoint index, remap `(old<<4)|lookup[old&7]` —
  [`story/story-system.md`](story/story-system.md) M4.4a.
- M4.3c cache/endgame: HUT gauntlet passable (ED Q1 Tech +9→0x946, Q2 Medical +10→0xDBE
  RENDER_TEXT success; F4 35=1/F4 36=1 at 0x1E5F/0x1E62); FROB ends 0xDD9 (no E00+); ENTRANCE
  F7 36@0x237; TRAINING leave path F4 0D 00+F5 0C@0x1BE6 (not raid); map mutation `[53D0]:0x00FC`
  =1/0x0B, raid writes `[5604]:0xFC=0x0B`, `b0057` 0→1→2; loader consumer closed M4.4a
  `59275a0` (write-only byte, explicit `2DA8(0x0B,4)`/MAP11 MTP) —
  [`story/story-system.md`](story/story-system.md) M4.3c.
- M4.3b services: weapon price table 11 entries ending `...,250,1500,1500`; entry10 inferno at
  `DS:0x4F6C`=1500; 81 real-BLD scenarios across ARMOR/WEAPON/WEAPON2/CLOTHES/REPAIR/GARAGE/
  HOSPITAL/ARENA/THEATER (group 56) — [`story/story-system.md`](story/story-system.md) M4.3b.
- M4.3a story hub: `D30C[0x0E]` = F5 case 0x0E occupied unit-slot count 1..7 (not raid flag);
  E9/EA hooks `BldRoomHandlerCb`/`BldCondActionCb` (`0FDC:04CC/0494`, EA gate `[5462]:3938==0`);
  hub branch corrections (CITADEL state[1]/state[6]/0x16, BARRACKS anxiety gate, JAIL D334/
  w014A Stinger, MAYOR HP clamp, LOUNGE 0x2E→0x2F, PARTY 0x1C/0x1D + EA(6,1)) —
  [`story/story-system.md`](story/story-system.md) M4.3a.
- M4.2b runtime: strict dispatch pause is opt-in HARNESS (`loop_bld_set_dispatch_wait` etc.;
  default auto-resume); `1F3D:0287` remaps `'h'(0x68)→'H'(0x48)`, **not F10** (F10 extended
  `0xFFBC`); `[56F2]:458C` recorder + `[32AC]` wait phase 0/1 landed; E4/19BF sound hooks guard
  `[015C]` (initial 1, options xor toggle) and 0 RNG — [`formats/bld-bytecode.md`](formats/bld-bytecode.md) M4.2b.
- M4.2a BLD helpers: `11B8:1441` ledger **0/5/10/7** (value3 7 draws, old 0/5/10/5 wrong);
  `11B8:1762` = ammo-purchase screen; `1467:0002` arg1 resets C620/story +79/+7A, arg0
  rebuilds, menu17 staged; `183B:000A` argFFFF skips 0490 / 0660/0818/0EC2 conditional;
  `17B9` contract + 0B5E initial wrap; `0CDE` geometry; `4CAC(1)` + `135D:0004` tail landed;
  `text_menu_set_top` +2 sync — [`formats/bld-bytecode.md`](formats/bld-bytecode.md) M4.2a.
- M4.1 mission (`0FDC:0629`): `mission.c/.h` exact args 0..9 jump table, `0D49` spawn,
  `134B` cursor, `19F3/19DD`, grading and epilogue; TRAINING.BLD routing after `F5 01`
  verified; pass state[1]/D30D, state[0]++ only pass epilogue, Locust leaves state[2],
  Wasp=1, Chameleon=2; stat-write corrections — [`combat-system.md`](combat-system.md) §25.6.12.
- Traversal (M2.4): passability `1631:0006` strict `prop < t0150` (gate `0x55`/`0x8B`/`0x21`);
  party trigger loop X/Y exact, story/NPC loop X±1/Y exact, unit0 == cursor (formation slot0
  `(0,0)`); cursor wrap `207F` Y before X, X page high byte ±1 clamp 0/0xF, Y page high nibble
  ±0x10 clamp 0/0xF0; deep water is 8×8-block `0x0F` at block edges only; `[015A]` default-1
  repeat breaks on D55C only — [`world-map.md`](world-map.md) §7b,
  [`engine/input-navigation.md`](engine/input-navigation.md).
- RNG = 3-byte rotate-through-carry, not an LFSR — [`combat-system.md`](combat-system.md) §16.
- Start-map building entrances (Citadel `(34,10)`, ComStar `(51,10)`) live in
  [`world-map.md`](world-map.md) §3.

- Fresh-start visual correction (2026-12-27, 70 OK): 051B party layer `409E[0]+D562[0]`
  = `409A[4]+D55E[4]` = `0x10+0x96=0xA6` 8×8 on-foot (not Locust 0); exact paint staging
  `104E→2DA8 ramp→1886→1314` + `world_refresh_block_window` (32B3/3D40 3×3), `ov_exit`
  paint-seg mirror, `loop_world_set_cursor` formation sync; SDL keeps/installs `2FE8:0`
  attribute palette fold (1→0,5→9,9→1). Fresh pins map-only `DE4150AE`, overlay `89554320`,
  full `96CB3402`, panel `7DF2D70B`; live 11:55 planes raw `FA1BAA06`/map `3622A872`/left
  `A50BCF3D` and `map_mcp.png` mapped `3C775705`/map `20C3C435` match 64000/64000. Corrected
  city passability blocks old straight 23L+89D at prop 0x79; Training route is BFS 167 + Right
  (group 70/group 51/training); v60 real-map battle view pin `CC4C1847`; M3.2a fresh forced
  encounter no engage on city map. Follow-up 2026-12-27b (71 OK): 0800:218F queue drain +
  `world_map_apply_raw` keep runtime WorldMap trigger/name/tile tables synced across map
  pages (C4→C3→MAP5; GAME5 refresh promotes MAP5); exact codes sync; direct harness paint-only
  jumps remain render-only; diagonal split-drain order is covered (MAP2→MAP3). OPEN: prompt
  text clear; animation phase per capture — [`engine/viewport.md`](engine/viewport.md)
  Fresh-start + page-transition sections, [`formats/memory-map.md`](formats/memory-map.md)
  §Fresh.
## Environment / ops
- Canonical tree: this repo. Companion trees were consolidated away 2026-10-13; remaining siblings
  (`ELIMAN`, `GAMETOOLS`, `Jhora`, `BATTLETECH_CHI`) are unrelated. Full rules + build/run commands
  and Spice86 pins: [`AGENTS.md`](../AGENTS.md). Docs map: [`INDEX.md`](INDEX.md).
- Canonical data in-repo: `game/` + `original/`; O21.ANM restored (genuine 3328-byte file).

## Archive
- Older sessions and superseded status/focus/story-gap/blocker sections:
  [`archive/WIP-2026-12.md`](archive/WIP-2026-12.md) (verbatim, through 2026-12-16).
