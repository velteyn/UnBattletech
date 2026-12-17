# Work In Progress — open gaps & next actions

> **Living document.** Update on every work session so nothing is lost across network/session

**Session 2026-12-17 (viewport + Westwood inner-engine uncover pass 1 — live plane proof + doc corrections):** Three audits (engine docs gap register, static viewport code map, live harness/experiment plan) plus primary live/static verification. Canonical result in [`engine/viewport.md`](engine/viewport.md) "Verified rendering model (2026-12-17)". Key verified changes: (1) **VRAM model**: physical `A0000-AFFFF` is 4 bit-planes sharing every offset (select plane via GC[4] Read Map Select); four 8KB/plane pages `A000` visible, `A400` 256×16×16 4bpp tile atlas, `A800` staged image page, `AC00` 4-plane map composition; `B800` CGA-only. Live plane-select dump + recombination matches MCP 320×200 screenshot **64000/64000** exactly; old "AC00 1-bpp plane / planes 1-3 zero at +0x2000" was an artifact of reading only the selected plane. (2) **Geometry**: 320×200, 40 B/row; map region cols 13..39 = 27 B = 216 px (`18EF DI=0x0D`; commit `06C3 → 245C(0,AC00,0,A000,0x0D,0,0x1B,200)`), left panel cols 0..12 = **104 px** (not 80; `0x50` is only the CGA `0163` decode width). (3) **Runtime segments/pointers**: UI/viewport `0x3858` (`w4FBA` at `0x4FBA`), render/config `0x1DE9` (Reko `246C`; font `A661`, staging `244B`, `tB764`, blitter ctx `B78A..B79C`), game state `0x2A0F`; selector table `DS:0x53A0` holds current segments (`53A0=3858, 53A2=1DE9, 53A4/53A6=2A0F, 53A8=3858`; boot `5408=3858`, `540A/540C=2A0F`, `53E8=3858`). `w4FBA` is **not** `0x569E:0x00FD` (live 0x569E:0x00FD=0; `[0x569E]`=0x2A0F). (4) **No canonical viewport struct / set-clip / push-pop**: `246C` is scattered renderer globals; only per-call blitter rect `B78A..B79C`. `fn207F_1B80` does not exist. `w4FBC` is **read only** in `1F3D:049D` (`w4FBA==0` CGA `0163` width 0x50 vs 0x04, optional `01D7`); live EGA `w4FBC=1` still has 104-px panel. (5) **Render modes**: `tB764` set only by `2CE1` (`0DAB:0C8F` copies `w4FBA`; live EGA `tB764=2`): `0`=CGA 2bpp B800; `1`=Tandy/4-plane; `2`=EGA/VGA 320×200 4-plane (`0x28×0xC8` clamp, GC `0x0105` = **write mode 1** 4-plane latch copy — old "write mode 2" label wrong); `3`=320-byte linear copy (not proven mode X). `18EF` composition sets GC `0x0205` write mode 2 + bit mask 0 (`GC[8]=0`), painters `1B71/1BDF/1C83` read atlas `A400` and copy latches into `AC00`; `0260` expands nibble staging `244B` → `A800`; `0086` blits `A800→A000`; text `1E56:03F5→1F3D:00D5→2251` writes direct to `A000`. (6) **Fingerprint**: FASA is only a trademark string; shared Westwood core = planar graphics/text primitives (not mode-13h-only); runtime mapping `runtime_phys = file - 0x1C30`. **a4FD4** shift table corrected to `[2,1,3]` (3 words; mode 3 skips); `a4FC4` is X alignment mask (`test x,...`), `a4FCC` end-X mask. Docs corrected across viewport/memory-map/main-loop/story/combat/bld/fingerprint/README/AGENTS/UNVERIFIED; wiki + megamemory synced. Live follow-up on the world-map screen: closed the menu, verified `w014A=1`, and all 4 planes × 200 rows × 27 bytes of `AC00` cols 13..39 == `A000` cols 13..39 (**21600/21600 byte-identical**; screenshot 64000/64000). **`w014A` semantics corrected:** in `0800` main loop Phase 5 world render runs when `w014A != 0`, Phase 6 BLD/text when `w014A == 0 || w01A8 != 0`; all `0800` tests are zero/nonzero (no value-2 branch); new-game init sets 1 (`0800:5094`), interior/removal paths clear 0 (`1CD3:139A`, `1AE8:1BD7`, `1631:1A9F`). Old "`w014A=1` suspends refresh / `w014A=2` suspends all" is contradicted live + statically. Live adapter matrix run (fresh Spice86 boots): key 1 → `w4FBA=tB764=0` + BIOS mode 0x04 (CGA 320×200×4); key 3 → `2/2` + mode 0x0D (EGA 320×200×16, title captured); key 4 → `3/3` + mode 0x13 (VGA 320×200×256); key 2 (Tandy) requests BIOS video mode 0x09; Spice86 aborts with `Unknown mode (modeId 9)` so Tandy cannot be run in this emulator (path confirmed, no capture). Artifacts `/mnt/data/opencode/viewport-live/adapter_matrix.{py,json}`, `adapter_*_space3.png`. **MCGA/mode-13h path verified live on world map:** `18EF` non-VGA branch composes 4-bpp nibble staging into render-seg `1DE9:244B` (`ES=DS`, `DI=247F`, A452=8/A454=994/A456=494; source [0270]); `06C3` adapter3 → `207F:1D3A` expands 108 B/row starting `244B+0x34` into A000 mode-13h at x=104 (216 px, `and ax,0x0FF0` bytes [L&F0,L&0F,...], row stride 160 source), left 104 px untouched; DAC 0x20..0xF0 duplicate 0x02..0x0F (0x10 black) and `round(v*255/63)` matches MCP screenshot **64000/64000** (artifacts `mode13_{fb,staging}.bin`, `mode13_palette.json`, `mode13_shot2.png`).

**Pass 2 (static + live):** `w37FE` resolved as primary text colour word (game state `0x2A0F:37FE` live 0x0F; companion `0x377E`; passed to `00D5`→`2127`; old "text mode flag/encounter count" wrong). `w3988` resolved as tile/location graphics load state (`0x2A0F:3988` live 0; nonzero skips `0800:240B` animation swap; writes 1 map setup, 2/3 location/room loads, 0/FFFF clears). A400 filled by `0260` from decoded `3092:4614` (`0800:2E89`, `135D:0129/06A6`) + animated tiles via `0800:240B`→`0A9F` (`3092:D582+(w5800<<7)`); A800 filled by `0260` in title/stats/rooms. 64-entry object layer mapped: `0x2A0F` arrays `D457` tile id, `D497` flags, `D4D7`/`D517` coords, counter `D557`; appended by `183B:27C9(tile,wordA,wordB)` (combat uses 0x7E; story/1631 too), cleared at new-game `0800:4F8F` and room transitions `1CD3:01FC/10EF`; `2A93` drains via table `[539E]+39FA`, anim toggle 0x7C–0x7F, paints `0377`→AC00 (adapter2) or `28EB`→staging; live map table all zero.

 **Pass 3:** `275C` fully decoded as 8×8 cell/pattern stamper `(srcOff,srcSeg,cellX,cellY)`: mode0 B800 2bpp banked, mode2 A000 4-plane (GC5=0/GC8=FF, sequencer map mask 1/2/4/8, 40B row), mode3 A000 mode13h nibble expand (`di=cellY*0xA00+cellX*8`, 0x0FF0 bytes), default Tandy B800; used by `1E56:0004` window-frame cells and `0800:4334` stats.

 **Pass 3b:** second `0163` caller resolved statically: `0800:1B3D` in `fn0800_1AFD` (called 0800:48B7 / 11B8:16B2), CGA branch after `23EC` ANM decode; args decoded frame -> `246C:336B`, DL=0x16, CX=0x790 (not map-entry border assembly).

Open next: `1C83` count resolved static (13 side calls/18EF; 182 total tile calls: 156 1AF4 + 12 side + 13 partial +1 partial side; 216x200 = 8+13x16 by 8+12x16; cursor parity picks side/top-bottom half row), `0377/28EB/2A93` object painter semantics and table population, `275C` full sub-modes, `w4FBC` gameplay meaning, `w3988`/`w37FE`, exact stats/combat layouts, full shared-function/engine spec (subsystems A–H).

**Session 2026-12-17 (Ring 5c per-round 12-pass sequencing engine ported):** `battle_run_round_staged` now implements `1465:000C` outer 12 passes × 24 units × stage scan 0..0xB over `BattleState.target_table[24][12]` (`0x3800`): plan filled at call start, cells consume with bit `0x80`, dead/invalid target cell set `0xFF` and scan continues same pass, one action per unit/pass, stage 0xB mech kick/skip (actuators +0x24/+0x25 bit3 both -> weapon 0x20 else cell 0xFF), guard `combat_active` (`0x14A`) checks per pass and skips heat epilogue when 0, heat dissipation once after all 12 passes; legacy `battle_run_round` builds a stage-0-only plan (preserves all existing single-shot/move vectors); `v15_sequence` tests 2-stage cross-pass firing, dead-target continuation, stage-11 kick/skip, guard, and all-12-stage consumption. Also `0FAE:0C63` part 1 target-table cleanup implemented in `battle_dissipate_heat` (`cell&=0x7F`; dead target->0xFF). Subagent audit resolved `BP-120`/`round_count` = per-slot accepted non-zero movement count (0..12; incremented at 113F; `[slot+0x78]` movement-table index), not outer pass index. Open: `0x3800` producer/AI C2, first movement/fog unit loop (100E-11D3), tile-update loop (0F03-0FF3 order rows 0x32C6), `17BB` epilogue, 10A2 weapon picker full semantics. Gates: build clean, selftest 10 OK, combat_diff 209/209.

**Session 2026-12-17 (Ring 5c A6 kill cleanup ported):** `battle_kill_cleanup` implements `0EC0:0A35` (full listing 0EC0:0A35-0C71; docs §7.14.6): status `alive=0`, marker `393C=1`, `0x3800` target table 24×12 scan (cells == slot -> 0xFF), `idx=slot` (or slot-8 if >=12) -> save `story_byte0` to `wreck_type[16]` (0x323E), story byte0/occupied=0xFF, flags 4586/3986=0; party idx<4 primary/secondary story+0x79/+0x7A unit slots -> aC614[unit][0x0C]=8, owned_status[8]=1, owned_x/y copies (secondary x+1, low-byte bit7 -> +0x80); death_anim_type (0x37FE)=0x0F; then text (omitted); `battle_mark_kill_if_stripped` now routes through it; adds `target_table[24][12]`, `wreck_type[16]`, `owned_status/x/y[8]`, flags to BattleState, story_byte0/79/7A to BattleUnit; selftest `v14_kill_cleanup`. Note: old 'fog→0' attribution was wrong — fog clear is separate `0000:EAEE`/`0DE4:0D7E` path; room/dummy E48E branches + `0EC0:0C72` body remain open. Gates: build clean, selftest 10 OK, combat_diff 209/209.

**Session 2026-12-17 (Ring 5c A7 wrap-up ported):** `battle_wrap_up` now implements `0728:0002`/`0DAB:0002` (full body in `reko/segments/UNBTECH_0DAB.asm`; 6-section doc §25.6.13): C614 records 0–7 max-Tech scan (signed `+0x09`), armor pool from enemy slots 12–15 marked `[0x393C]`, descending loc `0x1B..0x11` min-need repair, structure pool/repair only if max Tech >=4 (`0x23..0x1C`), Tech>=2 party `0xA2→0x22` via `183B:273D` probe (story+0x7B==0xC8 or structure nonzero), Tech>=3 high-bit clear bounded by enemy crit-item counts `0x10..0x20`, scrap `(holder * Σ((RNG&0x7F)+90))` added to credits `D370:D372` (holder index 0 skips; count not a Tech2 gate). C: `BattleUnit.occupied/marker_393c/story_7b`, `BattleState.credits`, kill marker subset in `battle_mark_kill_if_stripped`, `battle_wrap_up(...,rng)`, selftest `v13_wrap_up`; loop v6 test updated (no-wreck battle keeps damage). Gates: build clean, selftest 10 OK, combat_diff 209/209. A6 full kill cleanup remains open.

**Session 2026-12-17 (heat wLoc06 formula + TN/tail scratch resolved; audits for A7/round sequencing):** (a) **wLoc06** decoded (`0FAE:0D01-0D88`): `w = (s8)terrain+1` (raw byte, 0x32C6/0x3506 stride 0x30); if `w==3 && round_count>3` replace by `(s8)round_count` (ptrArg04 per-slot pass counter 0..12); `+5*crit_aux[0]` (+0x75) `− actuators[2]` (+0x26) `− count(crit_slots==0x22 raw, +0x33..+0x55)`; `+ (s16)(s8)heat_pool`; low byte added to penalty (`heat`). `battle_dissipate_heat` now computes this formula directly; removed `heat_extra`; added `BattleUnit.round_count` (staged; semantics open) + tests in `v12_heat` (terrain/round_count replacement, 0x22 vs 0xA2, signed pool, relief/clamp/quirk). (b) **TN/tail scratch resolved**: TN target term = `(s8)target heat_vis >>3` for mech targets 0-3/12-15, `>>1` for non-mech slots (1465:091D/0771; replaces `tn_scratch`); tail gate = target `heat_vis !=0` && weapon `{0x0B,0x10,0x11,0x12}` && target `heat_range` in `0x10..0x3F` (1465:0A64/0839), consumes one 2D6 (roll 5..9 no-op); removed `BattleTailGate`/`tn_scratch` from `battle_fire_shot`; tests updated (`v4` target fields + range bounds, `v5` miss twin target infantry `heat_vis=20` → TN 18). (c) Bulk-evidence audits recorded: **A7 wrap-up** (`0728:0002`, pool repair with Tech gates / `0x393C`/`0x3954`; current C scaffold diverges), **per-round sequencing** (outer 12 passes × per-unit 12 stages, `[0x14A]` guard, heat once after passes; C model is per-round single sweep), **A4 halve** scratch-only. Gates: build clean, selftest 10 OK, `combat_diff` 209/209.

**Session 2026-12-17 (Ring 5c: heat dissipation + A4 halve audit):** (a) **Heat ported** from `fn1631_0C63`/`0FAE:0C63` (subagent decode + listing/pseudocode verification): weapon heat `+0x0D & 0x0F` is added to pools for mech slots 0-3/12-15 only (every shot, before hitloc/cluster/to-hit); end-of-round dissipation loops story slots 0-3/4-7: `penalty += pool + (u8)wLoc06`, pool cleared, `0xD576` surge `+6` + decrement, `-4` if `heat_vis != 0 && heat_range < 0x10`, lower clamp 0, upper clamp `0x1E` (original quirk: upper clamp indexes outer party slot g only, not second-group enemy unit); `wLoc06` itself (terrain table + stack `ptrArg04` + `5*record[+0x75] - record[+0x26] - count(0x22 crit bytes)`) remains unmodeled in `heat_extra` staged input; `heat_vis`/`heat_range` staged. `BattleUnit`: `heat` = penalty byte, new `heat_pool/heat_surge/heat_extra/heat_vis/heat_range`; selftest `v12_heat`. Gates: build clean, selftest 10 OK, `combat_diff` 209/209. (b) **A4 halve audit (static, subagent)**: `1465:085B-08FE`/`08xx` halve/absorb fork mutates only the 16×0x11 pilot/infantry records at `0xC614+0x11*idx+0x0E/+0x0F` (highest byte `0xC723 < 0xC724`) and exits to `0CD3`; it never reaches the story writes `1465:0BC2`/`0C59`, which always use the full `[BP-124]` pool. Conclusion: **scratch-only, no reachable halved story write** (high confidence); listing gap `07EB-084A` and optional live watchpoint sweep remain unprobed.

**Session 2026-12-17 (Ring 5c: MaxStructure + crit/structure handler 0FAE:11AB; docs offsets):** bulk-evidence audits (4 subagents) + live/static verification. (1) **MaxStructure loaded**: live GAME5 slots and wrap-up `0728:013E`/`020A` read max at record `0x45+loc` → `MaxArmour +0x56..+0x60`, `MaxStructure +0x61..+0x68` (slots confirmed: COMMANDO current struct `04 03 03 03 08 04 06 06` vs max `04 06 06 03 08 04 06 06`). `battle_setup_story` loads `max_structure` from `+0x61`; victory wrap-up restores structure from it (scaffold; original 0728 pool distribution A7 still open). Corrected stale `+0x58/+0x63` and §11 `+0x0F/+0x10/+0x1B/+0x63/+0x6E` tables in memory-map/file-formats; ammo/heat/walk offsets remain marked unverified (audit found code uses ammo `+0x27/+0x6B` vs docs `+0x29/+0x6F` or `+0x28/+0x7A`). (2) **Crit handler 0FAE:11AB** (file `0x128BB`) fully decoded (gencode listing + EXE tables): entry (unit,loc) on structure band after damage; overkill if record[loc]==0; 2D6 → budget 1 (roll>=8: `((roll-8)>>1)+1`); `DS:2E38` path prints `"\rCritical!"` (DS:0x315E, not ammo explosion) via font4 and sets `0x4586=1`; overkill sets budget 0, marks every nonzero byte of the location crit band (start/len tables DS:0x318A/0x3192 = `0x33/0x3A/0x4F/0x55/0x53/0x41/0x48/0x51` × `7/7/2/1/2/7/7/2`) with `|0x80`, and clears actuator nibbles (+0x24 high/low for loc 1C/1E; +0x25 for 21/23); non-overkill jump table CS:0x15E2 runs equipment-mark/action effects (163E marks one unprotected band byte with one raw RNG&3 draw; 15FA counts unprotected; tables 0x316A/3172/317A/3182; loc 1F/20 counters/aux +0x75..78 and destruction flag E484). Ported into `battle.c` (`battle_crit_handler`, crit_slots/actuators/crit_aux loaded from story +0x33/+0x24/+0x75) with selftest `v11_crit`; presentation text/flag side effects omitted. Gates: build clean, selftest 10 OK, combat_diff 209/209. (3) Open after this slice: halve A4 (needs decisive sweep; all live story writes full), AI C2 (static spec in docs §3/§3.1), per-round sequencing (outer 0xB/subphase 0xB docs §25; guard/outer meaning open), wrap-up A7 pool/min-need distribution, tail scratch/`tn_scratch` sources, heat dissipation model (docs §24; `battle_dissipate_heat` no-op).

**Session 2026-12-17 (deep-water trigger VERIFIED live — corrects earlier entry):** user recalled "you cannot go deep in water". The EXE-only string `The water is too deep that way.` (file `0x3a5c0`, DS:0x410) is printed by the world-map arrow-key handler routine static `0x1C12` (file `0x5012`; live runtime `0x0824:0x1C12`, linear `0x9E52`). **Mechanism (live breakpoint `0x0824:0x1C99`, verified):** on a move it builds a direction mask only when the cursor's raw low nibble is on an 8-tile block edge (`dx>0 && X&0xF==0xF`, `dx<0 && X&0xF==0`, `dy>0 && Y&0xF==0xF`, `dy<0 && Y&0xF==0`), maps the mask through `DS:0x4A0` (`00 05 03 00 07 08 06 00 01 02…` → slot 1..8), and checks `ES:[0x7A4+slot] == 0x0F` (`ES=word[DS:0x53C8]=0x2490`). The 9-byte table `ES:0x7A4..0x7AC` is the 3×3 neighbourhood (NW,N,NE / W,C,E / SW,S,SE) of **8×8-tile block codes**, filled after each move by `lcall 0x187F:0x1314` (static `0x19B04`, file `0x1CF04`; live `0x20A3:0x1314`, linear `0x21D44`), which calls `0x19BC9` for each `raw>>4` block and returns `grid1[by*8+bx] | grid2[by*8+bx]` from the two 64-byte 8×8 block grids at `ES:0x424` and `ES:0x664`. If the selected neighbour byte is `0x0F`: sets `bD55C=1` (ES=`0x30B6`), prints `0x410` via `0x14D3:0x17EA`, returns non-zero so the handler skips the cursor-move call. **Live:** at cursor words `0x034F` / `0xC044` (tile `(39,34)`, block `(4,4)`) pressing Right hit `0x0824:0x1C99` with `BX=5` (E), `ES:[0x7A9]=0x0F` (table `1f 19 07 19 06 0f 06 0f 0f` = grid OR rows 3–5 × cols 3–5), took `0x0824:0x1CA1`, displayed the dialog **"The water is too deep that way."**, and the cursor did not move. Manual patch of `[0x7A9]=0x0F` reproduced `bD55C=1` + dialog. **Correction to the earlier 2026-12-17 entry above this session:** the per-tile property table (`0x2B13:0x7AD`) and the `0x0F/0x48/0xA2` tile IDs are NOT the deep-water trigger; the check is at 8×8-block granularity against the OR of the block grids (`0x424`/`0x664`). The starting area's block grids contain no `0x0F` block (values `0x90–0x9f`/`0x3e`/`0x3c`/`0x3f`), which is why stepping on tile `(12,34)` did not trigger; the coastal/sea grids (reloaded per map page/scroll fields) do contain a run of `0x0F` blocks (e.g. block `(5,4)` east of `(4,4)`). Ordinary water tile `0x00` remains passable/slow (training text line 73); south-edge wrap as observed. State restored: `bD310=1`, breakpoints cleared; GAME5 on the coast near tile `(39,34)` (cursor words `0x034F`/`0xC044`).

---

**Session 2026-12-17 pass 4 (engine-map audit + verification):** Verified the non-game engine map across all Reko segments. **MS C runtime corrections:** `207F:2FDC` = alloca/`__chkstk` stack probe (not segment save); `33D0` = stdio file open (INT21 3D) + `3580` fread (3F/^Z) + `366A` fgets-like + heap `38FD/3874/38E2/3A5E/3ACC`; `3EC4` = 32-bit right shift DX:AX>>CL; `3BDC` = kbhit (INT21 AH=0Bh); startup `207F:2D82–2E3B`, argv parser `207F:3000` (not text tokenizer). **Input:** `207F:0B8A` INT16 read negates extended keys; `1F3D:0259` buffers at `[56F4]:39F8`, remaps 0x68→0x48, waits ticks via `1F3D:0006` (0x1E after 0x48 else 1), calls `3BDC`; does not dispatch movement handlers (that is `0800:218F`). **Sound:** sequencer `1FC5:0002` reads DS:0x5008 bound by DS:0x5006; speaker helpers `207F:001C…00A9`; IRQ0/INT8 PWM player `204B`; wrapper `0800:19BF` gated `[015C]`. **Timing/palette:** `1F3D:0006`→`207F:0B40` retrace wait (3DA bit3); `1F3D:0525` is per-adapter 16-colour palette loader (Tandy `2B45` / EGA 16× `022A` / MCGA `207F:0FEE` INT10 AX=1010h), not an animation tick; stats-section palette calls at `0DAB:2297/2306` pass `DS:0x1348`/`0x1358` tables. **Corrections:** `1F3D:0FEE` does not exist (it is `207F:0FEE`; `19EF:0FEE` is a gencode alias); `135D` has 13 ordinary functions and **no** DISP/LOAD/INIT/CLEAR `+0x10/+0x20/+0x30` dispatch; `fn1F6F`/segment 1F6F has no code in Reko (coordinate primitives = `207F:0971` direction, `1314/1DF8` cursor↔tile); no EMS/XMS/INT33 code exists (A400 is not EMS). Shared-function map: the 25 TITAN-shared functions mix MS C runtime (alloca/stdio/heap/32-bit shift/kbhit/retrace) and Westwood planar/text code (`0313`, format-02 RLE `2368`, `1E56` window/text); full loader/input not shared. Docs synced: main-loop, segments-19ef-1000, memory-map, viewport, fingerprint, input-navigation, combat-system, engine README; wiki + megamemory updated.

**Session 2026-12-17 pass 5 (object-layer audit + verification):** Verified `183B:27C9(id,wordA,wordB)`: writes D457=id, D4D7=wordA&0x7F (X low7), D517=wordB&0x7F (Y low7), D497=high byte of (wordA|wordB) (2A93: low nibble=X bits8–11, high nibble=Y bits12–15), at D557 word index; D557 low byte wraps 0x40→0 (AH=0); D517 written at old index. All 9 call sites: 183B:0989/0BCA/0C01=0x7E, 183B:0B11=0x80/0x81 (D55E<1), 1631:1A50=0x7E, 1AE8:0B18=0x7F, 1AE8:1B7F=0x7E, 1AE8:1C6E=0x80/0x81 dynamic (NOT 1AE8:3268), 1AE8:1EA7=0x7C; contexts = removal/death/hit markers; 0x7C↔7D/7E↔7F animation pairs (doc Fire/Impact/Wreck names inferred). `2A93` culling math exact (`relX=X-A44B+0x1A`, `relY=Y-A44D+0x0C`, windows 0x8D–0xA7/0xF080–0x0F98 + high-nibble tests), paints via descriptor table `[539E]+39FA + id*4` (far pointer; reader live 0x539E=0x2A0F; writer 1F3D:070A stores [56FC]+39FA, allocates via 05BC→heap INT21 48h; not asset segment). 0377 header: skip byte0, word1 low+1 rows, high columns; 7C/7D header 00 0D 02 00=14×2 cols (16px), 7E/7F 00 07 01 00=8×1 col (8px). Clears: 1CD3 case0x03 `(D457&0x7E)==0x7C`, case0x23 +D497==0x8A; new-game 0800:4F8F clears D497/D4D7/D517 + D557=0 but NOT D457. 051B clears 406A[0..B], paints 8+8+4 unit descriptors, repositions 8 units/4 mechs from D724, optional 4 fade entries [398E]≠0. Docs world-map/combat/memory-map/viewport fixed (D4D7=X, D517=Y, D497 packed high bits; 2A93 is marker overlay not base map).

## Open items (deduplicated — canonical details live in the linked docs)

### btech-c Ring 5c ([`btech-c/README.md`](../btech-c/README.md), [`btech-c/PLAN.md`](../btech-c/PLAN.md))
- **AI targeting C2** — static spec in [`combat-system.md`](combat-system.md) §3.
- **A6 kill cleanup** — ported (`battle_kill_cleanup`, `v14_kill_cleanup`, spec
  [`combat-system.md`](combat-system.md) §7.14.6). Micro-open: room/dummy `E48E` branch
  (`C995`/`0x4084`, helper `0EC0:0C72` body unrecovered); old `0000:EB34` description is a
  different routine, and fog clear is the separate `0000:EAEE`/`0DE4:0D7E` path.
- **Per-round sequencing** — 12-pass × 24-unit × 12-stage engine ported (`battle_run_round_staged`,
  `v15_sequence`; legacy `battle_run_round` maps each order to stage 0; target-table cleanup part
  of `0FAE:0C63` added). `BP-120`/`round_count` semantics resolved: accepted non-zero movement
  count per slot (0..12), not pass index. Micro-open: `0x3800` producer / AI targeting C2, first
  movement/fog unit loop (`100E-11D3`), tile-update loop (`0F03-0FF3`), epilogue `17BB`, full
  `10A2` weapon picker.
- **Crit presentation side effects** — `"\rCritical!"` / `0x4586` notification flag omitted in C.
- **Struct offsets unverified** — ammo (`+0x27/+0x6B` in code vs docs `+0x29/+0x6F`/`+0x28/+0x7A`),
  heat sinks, walk/jump MP; see [`formats/memory-map.md`](formats/memory-map.md#mech-data-format-125-bytes-each-stride-07d).
- **A4 halve** — static audit: scratch-only, no reachable halved story write (high confidence);
  listing gap `07EB-084A` and optional live watchpoint sweep still unprobed.
- **Optional live confirmations** — tail/heat scratch values; gap-11 live damage delta.

### Rebuild / Track 1 ([`rebuild/roadmap.md`](rebuild/roadmap.md), [`economy.md`](economy.md))
- T3 end-to-end differential validation (the keystone); B2 differential test vs emulator missing.
- B5 viewport struct / `w4FBC` push–pop — **resolved 2026-12-17**: no viewport struct,
  set-clip or push-pop exists; scatter-global render state in `1DE9` (Reko `246C`) +
  per-call blitter rect `B78A..B79C`; `w4FBC` read only in `1F3D:049D`'s CGA decode tail
  (see [`engine/viewport.md`](engine/viewport.md)). Remaining: `w4FBC` exact gameplay meaning
  and stats/combat exact layouts (`w3988`/`w37FE` resolved 2026-12-17).
- B7 save round-trip verification; B9 sound/music format; B11 design-intent archaeology.
- **Viewport/engine open**: complete `183B:27C9` call-site/arg semantics and per-scene
  contents of descriptor table `[539E]+39FA`; exact stats/combat screen layouts; complete
  subsystem A–H engine spec and remaining shared-function map (pass 4 mapped CRT/stdio/heap/
  input/sound/timing, see session note above). (Resolved 2026-12-17:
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
  HOSPITAL `SET 05=FA` collision, `0xD310` alias audit, dead `0x1BEE` text.
- **S4** exact cap-gate branch mapping (needs `_ip`-base resolution).
- **S5** cap=2 source, loadout-effect proof, "stack small lasers" vs flavor.
- **S6** ammo-price segment anomaly, cap=2 source, garage fees (S7).
- **S7** fee/park reachability (F6-Yes silences / post-FF blocks), rampage/Kurita text sites,
  theft requirements + menu-31 mapping.
- **S8** `D346` identity, `D30C[0x0E]` disk-flag writer, FROB `0xE00+` puzzle remainder.
- **S9** phase-flag writer (none found; blocks S11 viewer proof).
- **S10** Q2-match target `FB FF` — off-by-two bug vs model error.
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
  `proprieter` — [`formats/file-formats.md`](formats/file-formats.md).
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
  ComStar buys/sells all 3 stocks at 1 cr/unit with clamps/gates; **stock-holdings change tick**
  runs on D323 wrap only pre-entry (`bD310==0`, `wealth>=threshold`): `cx=RNG&mask[i]` (masks
  255/7/1), `cx?h*100/divisor:h*divisor/110` (divisors 96/90/48), BakPhar `>>2` guard; observed
  ×100/90 on GAME5 load ticks. `D390` rows are seeded scratch, not a share quote —
  [`economy.md`](economy.md).
- RNG = 3-byte rotate-through-carry, not an LFSR — [`combat-system.md`](combat-system.md) §16.
- Start-map building entrances (Citadel `(34,10)`, ComStar `(51,10)`) live in
  [`world-map.md`](world-map.md) §3.

## Environment / ops
- Canonical tree: this repo. Companion trees were consolidated away 2026-10-13; remaining siblings
  (`ELIMAN`, `GAMETOOLS`, `Jhora`, `BATTLETECH_CHI`) are unrelated. Full rules + build/run commands
  and Spice86 pins: [`AGENTS.md`](../AGENTS.md). Docs map: [`INDEX.md`](INDEX.md).
- Canonical data in-repo: `game/` + `original/`; O21.ANM restored (genuine 3328-byte file).

## Archive
- Older sessions and superseded status/focus/story-gap/blocker sections:
  [`archive/WIP-2026-12.md`](archive/WIP-2026-12.md) (verbatim, through 2026-12-16).
