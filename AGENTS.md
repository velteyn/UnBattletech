# Agent Instructions — BattleTech CHI Rebuild

> **Current status / next actions:** [`README.md`](README.md) §2 (state) and [`docs/WIP.md`](docs/WIP.md) (live open items). This file owns operational rules, build/run commands, and tool references.
>
> **Spice86 pin:** the emulator stack builds directly against the local Spice86 checkout (`/home/velteyn/projects/Spice86`, upstream `master`; checkout HEAD `b3ab5911`, 2026-11-19 — earlier verified `e1193c29`). Keep the checkout pristine; integration details, logging/MCP changes and the A:/B: mount are in the **Spice86** section below.

## ▶ Working tree & provenance

**Canonical working tree: this repo (`Reversing/AIATTEMPT`).** Companion trees were consolidated
away 2026-10-13 (`UNBATTLETECH`, `UNBATTLETECHPROVA`, `GHIDRAMCP`, `BTECH_IDA` deleted after
harvesting uniques into `game/` + `original/` + `tools/bld/` + `docs/archive/`); remaining
siblings (`ELIMAN`, `GAMETOOLS`, `Jhora`, `BATTLETECH_CHI`) are unrelated — leave alone.

**Imported from the obsolete clone (2026-09-29):** `tools/pack/exepack.exe` (original EXE
packer/unpacker) and `reko/gencode/prototype-overrides/{MyOverrideSupplier,GeneratedOverridesManual}.cs`
(the "register one function at a time" prototype; excluded from compilation via `reko/**/*.cs`).

## ⚠️ Fixture-first Golden Rule (binding — evidence before interpretation)

**The executable bytes and witnessed runtime artifacts are the only ground truth.** Documents,
wiki pages and megamemory are caches of interpretations, never evidence. This exists because old
docs repeatedly carried plausible-but-wrong labels/models (mixing file/runtime/Reko address
spaces, calling `40B4` fog and `32C6`/`2D1A` terrain, inventing functions that do not exist).

- **Frozen fixture:** [`fixtures/unbtech_exe.json`](fixtures/unbtech_exe.json) pins
  `UNBTECH.exe` (size `260528`, SHA-256
  `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`) — a **locally created
  unpacked working copy** derived with `exepack.exe -d` from the project's packaged `BTECH.EXE`
  (152429 B, SHA-256 `15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a`) for
  manual analysis because the packed version gave strange tool results at the time; **not an
  original shipped artifact**. The project packaged copy (and unpacked working copy) carries
  the known one-byte training-quiz-bypass patch at packed `0xD2DE`/unpacked `0x104DE`
  (`0xEB` vs pristine `0x74`); pristine 1988 floppy original packed `BTECH.EXE` is 152429 B,
  SHA-256 `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103` (unpacked SHA-256
  `544484085eb73bd8a1554c45ab0490014c6c0727ecd6221feffc6884528853e4`) — plus byte-anchored
  function slices, DS data-table fixtures, and golden runtime fixtures (tracked combat corpus
  + optional local live captures). See [`fixtures/README.md`](fixtures/README.md).
- **Gate:** run `python3 tools/verify_fixture.py` whenever touching fixtures/addresses or before
  accepting a reconstruction slice. Every mandatory slice/hash/table/corpus must be `OK`.
- **Claim rule:** every behavioural claim cites a byte anchor (`file_offset` + bytes/hash), a
  witnessed runtime fixture/bench, or a green differential artifact. File offset is primary
  truth; runtime/Reko/`ghidra_guess_*` labels are derived aliases. Per-module bias exceptions
  exist (`file - 0x1C30` is not universal; `Reko_linear + 0x1D00` is not uniform) — locate by
  byte signature.
- **No fitting:** if a claim is only a plausible pattern or inference, mark it 🟡 inferred / ❓
  open in the canonical doc. Do not promote it to verified or implement on it until a fixture or
  live witness exists. **Never fit; decode or measure.**
- **When a new anchor/table/behavior is verified:** add the byte slice/table or golden artifact
  to the manifest (or cite the existing fixture/bench), run the gate, then follow the
  Documentation Priority Rule below. Memory/wiki/prose must not be the source of a "fact" that
  has not been re-checked against the binary/trace.

## ⚠️ Documentation Priority Rule (binding — every discovery)

**Documentation correctness has priority over implementation.** This applies to **every** new
verified fact (not only contradictions) and to **every** open/closed status change.

When a discovery is made (live read, static decode, experiment, or correction):

1. **Canonical doc first** — write the exact result (formula, offsets, bytes, strings, conditions,
   what is inferred vs verified vs open) in the canonical owner doc listed in
   [`docs/INDEX.md`](docs/INDEX.md) `Canonical ownership` (e.g. `docs/economy.md` for economy,
   `docs/combat-system.md` for combat, `docs/formats/memory-map.md` for addresses). Other docs
   link to it instead of duplicating detail.
2. **Fix every occurrence before implementation** — `grep -rn` across `docs/`, `README.md`,
   `AGENTS.md`, `btech-c/*.md` and the wiki clone for the old claim and old summary. Correct them
   or turn them into pointers. Include stale **"Open questions"/"Remaining"/"Still open" lists and
   status tables**: a closed item must not survive as open anywhere, and a settled mechanism must
   not be reduced to a vague one-liner.
3. **Update the live ledger** — `docs/WIP.md` open items + Settled facts, deduplicated and linking
   canonical detail. Commit doc fixes as separate commits with message prefix `docs:`.
4. **Update the GitHub wiki and push** — `git clone https://github.com/velteyn/UnBattletech.wiki.git`
   (HTTPS works on this host; SSH host-key verification fails). Update relevant pages (`Home.md`,
   `Open-Questions.md`, `Combat-System.md`, `Main-Loop.md`, `Rebuild-Progress.md`, …), grep the
   wiki clone for the old claim, commit and push.
5. **Update the knowledge graph (megamemory)** — search first (`megamemory:understand`); update the
   existing concept or create one with the specific formula/offsets/strings, file refs, why and
   edges. Confirm with `megamemory:list_roots`. Do this in the same turn as the discovery — do not
   defer memory/wiki sync to session end.
6. **Verify** — re-grep repo + wiki clone for the old claim, run `git diff --check`, run
   `python3 tools/verify_fixture.py` if bytes/addresses/tables changed, and read back the
   updated concept. Only then report the discovery.

**Definition of done for a discovery:** canonical doc updated · duplicates/pointers fixed ·
WIP/status/open lists accurate · wiki committed+pushed · megamemory readback verified ·
`docs:` commit(s) on main. If any surface still carries the old summary, the discovery is not done.

Do not implement new features if they are based on incorrect documentation assumptions — fix the
docs first, then reassess the implementation plan.

## Build & Run

> **Log disk space**: Each emulator run appends to `/tmp/emu.log` (Spice86 full JSON
> trace). That file can grow **many GB** in minutes. Either truncate it between runs
> (`: > /tmp/emu.log`) or redirect to `/dev/null` if you don't need the trace.

```bash
# Build C# (fast, catches compile errors)
cd BattleTechCHI && dotnet build

# Build + Run Godot editor (headless via xvfb)
cd BattleTechCHI && bash run.sh

# Build only (via script)
cd BattleTechCHI && bash build.sh

# Build Spice86-based emulator (UNBATTLETECH)
dotnet build UNBATTLETECH.csproj

# Run emulator (headless, with MCP on port 8086)
# Always kill stale ports first — port 20000 (HTTP API) holds over from prior runs
fuser -k 20000/tcp 8086/tcp 2>/dev/null
: > /tmp/emu.log  # truncate before run to save disk space
dotnet exec bin/Debug/net10.0/UNBATTLETECH.dll \
  --Exe "/home/velteyn/projects/Reversing/BATTLETECH_CHI/UNBTECH.exe" \
  --CDrive "/home/velteyn/projects/Reversing/BATTLETECH_CHI/" \
  --HeadlessMode Minimal --McpHttpPort 8086 --NoGui

# Quick start (with MCP):
: > /tmp/emu.log && nohup dotnet exec bin/Debug/net10.0/UNBATTLETECH.dll \
  --Exe "/home/velteyn/projects/Reversing/BATTLETECH_CHI/UNBTECH.exe" \
  --CDrive "/home/velteyn/projects/Reversing/BATTLETECH_CHI/" \
  --HeadlessMode Minimal --McpHttpPort 8086 --NoGui > /tmp/emu.out 2>&1 &

# Test MCP (GET returns SSE `endpoint` event, POST accepts JSON-RPC):
curl -s -m 5 -H "Accept: text/event-stream" http://localhost:8086/mcp/
```

## Godot Binary

Installed at `~/.local/bin/godot`. The Mono (C#) version requires a display
server — use `xvfb-run` on headless systems.

Project uses Godot 4.4 (.NET SDK 4.4.0, net8.0).

## Architecture

- **Core/** — GameLoop, StateManager, InputHandler, SaveManager
- **Data/** — GameEnums, GameState, DataModels, WeaponData, CipherDecoder
- **Maps/** — MapLoader, RleDecompressor, TileManager, WorldMapData, WorldMapView, LocalMapView
- **BLD/** — BldLoader, BldInterpreter, Fn1CD3Dispatcher
- **UI/** — EgaPalette, BorderPanel, StartupSequence, ShopScreen
- **Runner/** — Standalone test console app (not part of Godot build)

## Phase 4 Combat System (Implemented)

Combat lives in `BattleTechCHI/Scripts/Combat/` — 5 files, fully reworked from stubs:

### Files
- **CombatTypes.cs**: `MechState` (class with full 11-location armour/structure arrays, 10 ammo bins, heat, crits), `HitLocation` enum (11 body parts), `AmmoBin` struct, `ActionCode`/`CombatPhase`/`Direction8` enums
- **CombatState.cs**: Twin 12×24 fog grids, 24 unit slots, phase tracking, kill chain state. Methods: `InitFogGrids()`, `ClearFogForUnit()`, `ResetFogForUnit()`, `KillUnit()`, `AnyEnemiesAlive()`
- **CombatManager.cs**: Main loop — 12-phase state machine (Init→UnitLoop→Movement→Targeting→ToHit→Fire→PostFire→HeatDissipation→Complete). Maps to `ghidra_guess_1000_458C_1458C`. Features:
  - Movement: approach toward target if out of weapon range, 1 tile/tick, collision + bounds check, fog clearing on move
  - To-hit: full 2D6 formula (pilot skill byte subtracted via weapon skill class/unit record, attacker move mode, target movement, heat thresholds, story penalty, target terrain/cover modifier 0x32AE)
  - Damage: hit location table, armour→structure flow, critical hits, ammo decrement, kill chain
  - Cluster weapons: LRM/SRM per-missile damage via cluster hits table
  - Combat end: story state update, encounter rate reduction, world map restore
- **CombatResolver.cs**: RNG (3-byte rotate-through-carry roller), LoS (Bresenham ray-cast), to-hit computation, heat dissipation (pool→penalty→clear), hit location (2D6 into 11-wide rows; kick-only `RNG & 0x08` override), criticals (2D6≥8), ammo explosion, kill chain
- **AiController.cs**: AI targeting from story state properties (offsets 0x33-0x55), action code by distance (short≤3/medium≤6/long≤10), weapon selection by best range+damage with ammo check

### Key Combat Flows
1. **Entry**: BLD `SHOP_DISPATCH 0x2D` → `Fn1CD3Dispatcher.CombatEncounter()` → `GameMode.Combat` → `GameLoop.StartCombatEncounter()` → `CombatManager.StartCombat()`
2. **Round**: UnitLoop(0..23) → Movement → LoS check → ToHit(2D6) → Fire(damage) → next unit → HeatDissipation → stageCounter++ → next round
3. **End**: All enemies dead → victory → story state update → world map; stageCounter>20 → draw

## Fn1CD3Dispatcher Case Mapping (ALL 47 CASES IMPLEMENTED, verified vs decompiled C)

| Case | Name | Description |
|------|------|-------------|
| 0x01 | ENTER_BUILDING | 1CD3:0027: D55E[0]=0/0x92 by D30E; static templates 2965:02F0/036D/04E4 (file 0x2B570 LOCUST/0x2B5ED WASP/0x2B764 CHAMELEON; D30E 0→LOCUST,1→WASP,2→CHAMELEON,>=3→WASP) → story[0] 0x7D; C620[0]=0,C79D[0]=0; if BldLink.scripted==0 1 raw RNG + UI 0800:48B7; cursor_y=0xC04F,cursor_x=0xC3C; stream_01f6=0x280/stream_01f8=0x27E8; while cursor_x<0xC40: UI 1732+6 inner passes (render_3ff4>8 wait 3), cursor_x++ (24 total); final UI 1732 + UI 0629((s8)D30C[0]). C heavy1 |
| 0x02 | SHOW_GREETING | 1CD3:0187: story byte0 `'L'`→"Locust, the results are hardly surprising. "; `'W'`→"Wasp"+", the results are all the more impressive. "; else→"Chameleon"+tail via `03F5`; C slice B PRINT events |
| 0x03 | EXIT_BUILDING | 1CD3:01C2: story0 byte0=FF, C620=8, cursor_x=0xC2E, cursor_y=0xC076; if D310==0 clear marker arrays where (D457&0x7E)==0x7C (C slice C) |
| 0x04 | SHOW_SHOP_ITEMS | 1CD3:0231: loop i=0..2 reads contiguous `C614+4+i` (`C618+i`) signed byte; `b*0x7D+0x4B` decimal via `207F:3BB6` then direct `1F3D:00D5` at col `0x27-len`, row i+5, fg 0x0A/bg 0; reads only (C slice B DRAW_TEXT) |
| 0x05 | BUY_ITEM_SINGLE (training) | 1CD3:02A5: level=C618[D314] signed; prints 491A/4EA2[level]/4EB6[D314]; level==4→4948,D315=0; price=(s16)(level*0x7D+0x4B) unsigned check; success D315=1,C618[D314]++,credits-=price,UI 1FDF; fail 4999+4F7E,D315=0 (C slice D1) |
| 0x06 | SHOW_PLAYER_ITEMS (stock) | 1CD3:037A: credits draw row1 fg 1/2; E482=0; u32 holdings D374+4i (state[0x68+4i]) nonzero→fg 0F, stock name 4E7E[i], draw at text_y; E482++; none→49D3 (C slice D1) |
| 0x07 | BUY_ITEM_BULK (stock) | 1CD3:0725: zero-credit guard; CLEAR; shared menu7 rows3 wrap; blocking 1543:0CDE numeric editor (raw keys; legacy menu_cb/number_cb when not blocking; 2026-12-27j group 76) clamp credits (u32); holding state[0x68+4sel]+=qty, credits-=qty; live window draw_col/text_y draws/prints, UI 1FDF panel refresh (C slice D2) |
| 0x08 | SELL_ITEM_BULK (stock) | 1CD3:04AD/shared 04BF: E482(stock_count)==0 guard; menu(7); holding0 guard; qty clamp to holding; holding-=qty, credits+=qty; prints/UI 1FDF (C slice D2) |
| 0x09 | REPAIR_ARMOR (armour buy) | 1CD3:09C7: idx=menu_sel[0x0E] (0178) or menu_sel[0x0D] (0168) if D316!=0; NO decrement (doc corrected); D317=0; price=u32 4F26[idx*4] (entry0 far pointer OPEN); credits check→deduct,D317=1,UI 1FDF,UI 0FDC:13DE(idx,(s8)4DDB[idx]); else silent (C slice D1; 13DE body OPEN) |
| 0x0A | SHOW_CREDITS | 1CD3:096F: signed 32-bit `tD370:tD372` via `207F:3BD2`; window fg word `2A0F:37FE`=2 or 1 if adapter 0; print digits + `DS:4C18` `06 0F 2E` via `03F5` (C slice B WINDOW_FG+PRINT) |
| 0x0B | BUY_WITH_UNIT_SEL (weapon buy) | 1CD3:0A4B: sel=menu_sel[0x10] (0198); D318==6→menu_sel[0x11]+6 (01A8); ==9→menu_sel[0x12]+9 (01B8); idx=sel-1; price u32 4F44[idx*4] (11 entries: 2,10,100,10,20,35,40,80,250,1500,1500; entry10 inferno DS:0x4F6C=0x05DC/file 0x3F11C; entry11+ overlaps 0x4F6E OPEN); credits check→deduct,D317=1,UI 1FDF,UI 0FDC:15E6(idx+1); else silent (C slice D1) |
| 0x0C | CLOSE_ACTION (building talk) | 1CD3:0AEA→0FDC:17B9: map4602[0..7]==D319 group filter, D398/D399 flags (last_g=last active slot), count==0 16DE+FB wait; 170E+flagged npc_name+newline+1728; menu14_rows=count+1/menu 0x14/menu_sel[0x14]; sel==count return; special D339&&last_g==7&&sel==0&&flags[0]→D33A=1,D399[0]=0; D33A=0; CLEAR; D310!=0 one raw RNG&7+4E5E bump+FB wait; else 172D+4E32[(s16)(s8)D319]+1761+selected bldg_name[D398&7]+178F+FB wait. Interactive wait-hold path blocks/resumes (`blocking_ui`, talk_wait KEY/MENU14, `bld_talk_continue`) while legacy sync path stays pinned. Group 74 original-frame parity. C heavy2 |
| 0x0D | EQUIPMENT_MENU (unit picker) | 1CD3:0B26: call case 0x0E; menu17_top=text_y (374E), rows=D31A+1, sel[0x17]=0; occupied slots 0..7 print pilot name+newline 4FA0 into list; menu_cb(0x17); D31A=list[sel] (C slice D1) |
| 0x0E | COUNT_UNIT_SLOTS | Count active units → bD31A |
| 0x0F | EQUIP_SLOT5 | 1CD3:0BFC: credits>=500→-500, unit +9++/C61D, unit +0x10 OR 1/C624, D31A=1, UI 1631:1FDF; else D31A=0 (C slice C) |
| 0x10 | CHECK_EQUIP_SLOT5 | Reads UnitSlots[bD31A].DerivedAttr & 0x01 → bD31B |
| 0x11 | COUNT_STORY_SLOTS | Count occupied story slots → bD31C |
| 0x12 | DISPATCH_11B8_0002 | 1CD3:0CD8: UI request `11B8:0002` (C BLD_EV_UI BLD_UI_11B8_0002; no state/RNG) |
| 0x13 | DISPATCH_11B8_080A | 1CD3:0CE8: UI request `11B8:080A` (C slice C) |
| 0x14 | DISPATCH_11B8_0925 | 1CD3:0CF0: UI request `11B8:0925` (C slice C) |
| 0x15 | EQUIP_SLOT6 | 1CD3:0C5C: same guard/deduct, unit +0xA++/C61E, unit +0x10 OR 2/C624, D31A=1, UI 1631:1FDF; else D31A=0 (C slice C) |
| 0x16 | CHECK_EQUIP_SLOT6 | Reads UnitSlots[bD31A].DerivedAttr & 0x02 → bD31B |
| 0x17 | HOSPITAL_SCAN | 1CD3:0CF8: D325=0; 8 slots occupied (C614!=FF): if (s16)C623 != (s16)(10*(s8)C615) D325=1 (C slice C). Entry half of hospital heal (0x18) |
| 0x18 | HOSPITAL_HEAL | 1CD3:0D44: level=(s8)state[0x1A] D326; 0→1431:000A(0) free no 1FDF; else price=(s32)(s16)4F6E[level] (0,50,100,150,200,400,600,750) unsigned credits; fail→4FA0+4F7E+delay+keywait+credits+=0x19(carry)+UI1FDF; success→credits-=price, 1431:000A(level), UI1FDF. 1431:000A: D335!=0 cooldown window7+25A4/25CF+delay+keywait; doctor max C61E(+0xA) slots0..7; nested 0x17; no-wounded paid silent/free 2591; loc8/treat/level text tables; fg 0A/1; per occupied cur!=cap newline+pilot+2587 dice=2601[4*skill+treat] mult/rolls 1D6(0800:19F3 rejection RNG) C623=min(cur+mult*sum,10*C615); tail fg0F delay+drain+Press key+keywait+UI0800:4CAC+D335=3F (C hospital 0x18/1431; BLD_STATE_325/326/335, BLD_UI_0800_4CAC) |
| 0x19 | FLAG_D450 | TrainingComplete = true, StateArray[0x50] = 1 |
| 0x1A | FLAG_D451 | Milestone = true, StateArray[0x51] = 1 |
| 0x1B | GOTO_2E_SHARED | 1CD3:0E54: for i<4 d55e[i]=0/0x92 by story[i][0]!=0x4C; UI 1467:0002 arg 0 (C slice C) |
| 0x1C | CLEAR_ALL_SLOTS | Clear 8 story slots (StatusByte = 0xFF) |
| 0x1D | COUNT_UPPERCASE | Count story slots with StatusByte < 0x80 → bD31C |
| 0x1E | DISPATCH_11B8_104E | 1CD3:0ED2→11B8:104E: emits UI request BLD_UI_11B8_104E arg 0; verified prefix+generation (COMMANDO template 2965:0x467, D456→C625/++, first D452==FF slot else 4, story/unit/D55E staging, 24-slot clear, RNG 3 base + per-unit 6&1 + 19DD + 1%8 with bound=(RNG&3)+0xA, tail 183B:000A(0xFFFF) later implemented M4.2a 2a8b323 conditional rules/host callback; roster W1 capacity/active split landed 2722d41 (cap 16/8/24 vs active 8/4/4; D452[4]=D456 alias); prefix+generation implemented 1b08411; C heavy2 |
| 0x1F | READ_SLOT_FLAG | Reads UnitSlots[bD31A].LinkedStorySlot → bD32B |
| 0x20 | COMPLEX_EQUIP (armour repair) | 1CD3:0EF3: sel=D31A, type=C621(+0xD)-1, cur=C622(+0xE), max=4DDC[idx] (=4DDB[type]); max==cur→4C1C+keywait; diff/cost from 4F3E, nested 0x0A, yesno(1) default Yes; per-point loop credits>=c (u32), C622++, UI 1FDF; tails 4CEE+4D14/4D4F or 4D67 + keywait (C slice D2) |
| 0x21 | DISPATCH_0FDC_1C9B (room push) | 1CD3:1052→0FDC:1C9B: story_backup(3780)=story[0], story[0]=static LOCUST template file 0x2B570; slots1..7 +0xC=3 all 8, unit_backup[3FE9+slot]=byte0, byte0=FF (slot0 untouched); room_active(E48E)=1; no RNG (C room push) |
| 0x22 | DISPATCH_0FDC_1A26 (room pop) | 1CD3:105A→0FDC:1A26: saved_primary/secondary[4]=story[i][0x79]/[0x7A]; CLEAR+PRINT DS:17A5; 1467:0B98 party menu (D324 selects stored vs story filter; menu 0x17; cur_story=list[sel]); backup story0→3780, story0=story[cur], story0[0]=stored[cur]; same unit tail; C79D=0,C79E=FF; room_active=0; no RNG (C room pop; 0B98 pilot + "'s " + mech print with D324 stored-char reconstruction closed 2026-12-27l) |
| 0x23 | ARENA/ROOM combat setup (was mislabeled NEW_GAME_INIT — table base file `0x19892`) | 1CD3:1062: P1 D55E[0]=story0[0x7B]!=0?92:0, C620[0]=0,C79D[0]=0, UI 48B7 (1 raw RNG), cursor 0A2B/8057, stream 0x2A0/0x27E8, UI 1732, UI 11B8:137F (1 raw RNG &3→arena_render_10 [54EA]:0010), UI 0FDC:0629(8), marker clear (D457&7E)==7C && D497==8A; D334=1 if w014A==0; D32F==0 normal→UI 11B8:1441 (draws 0/5/10/7 via bld_rng_draw, sprite ids OPEN), bld_room_restore, cursor A39/805D; D32F!=0 escape→cursor 970 + arena_y_4036/403E via 406A, unit_backup[1..7], story matrix (story[1..3][0]=stored[1..3], story[i]=backup, story[i][0]=stored[0]; no-empty story0=backup+story[i][0]=stored[i]), UI 207F:104E(0x89), 3x3 grid→0800:2DA8(v,3r+c) state subset (v==0x0E→w0150 0x21/D346=1, [014C]==0 8 draws pos_rec/pos_save/397C/40AA; graphics/tables OPEN), UI 207F:1DA8, UI 1543:0C72(0), stored/79/7A=FF, C620=8; E48E=0. C arena 0x23 [8da6daf] + UI small [cb0b264] |
| 0x24 | READ_UNIT_SLOT (pilot name) | 1CD3:13B2: signed `D331` (`state[0x25]`)×0x11 → C614 record byte0 pilot id → `DS:0x1CA` far-pointer table (ids 0..10 Jason/Rex/Edward/Russ/Rick/Zeke/Possum/Marco/Rusty/Hunter/Hawk) printed via `03F5`; 11..51/out-of-range OPEN |
| 0x25 | CLEAR_UNIT_SLOT | Clear first unit slot |
| 0x26 | READ_D456 (pilot name) | 1CD3:13C6: read `D456` (`BldState.unit_id_counter`, init 1 per 0800:9354), same `DS:0x1CA` table printed via `03F5`; 11..51/out-of-range OPEN |
| 0x27 | TRIGGER_ACTION | 1CD3:13E6: `1467:0002(1)`; M4.2a exact: arg1 resets C620=8 + story +79/+7A=FF; arg0 rebuilds C620; menu17 top=text_y rows=occupied+1 then text_y=0A |
| 0x28 | DISPATCH_11B8_152F | 1CD3:13EC: `11B8:152F`; M4.2a exact save/clear/restore, cursor D00/7014, C620[0]=8, nested 0629(9), [014A]!=0 fills first empty story slot with STINGER 2965:3EA; if w014A==0 D334=1 |
| 0x29 | COMBAT_HEAL (equip/HP clamp) | 1CD3:140D: D31A (byte zero-test then cbw)!=0→loop i=0..n call 0FDC:15E6(arg 0x0D or 0x0D-(RNG&1) for i>0; draws=n), 15E6 ≤1 occupied sets C61F else menu_cb(4) chain swap + duplicate 16C2/delay/keywait; else CLEAR+PRINT 4D8A+weapon 2ED8+0x11*C61F+4DA4+yesno(1) (Yes→C61F=0x0D); heal loop occupied: one raw RNG draw, cap=(s16)(s8)C615*((draw&1)+6), hp=(s16)(s8)C623, if hp>cap C623=(u8)cap (downward 8-bit-truncating clamp). C heavy1 |
| 0x2A | SAVE_POSITIONS | 1CD3:1515: 8× save cursor_x/y to pos_save_x/y (4024/4056) + pos_rec[i] (D390/D392), b9=i, b8=0x77; single cursor_y++ after loop (C slice C; fires only in THEATER.BLD, see economy.md) |
| 0x2B | RESTORE_POSITIONS | 1CD3:157E entry0: x/y/w4/w6 from [56CA]/[56CC] tables -> pos_save_x/y[0]+pos_rec[0], b8=0x70, b9=0xFF; no RNG; source identities OPEN (C slice C; TRAINING.BLD only) |
| 0x2C | DISPATCH_11B8_1762 | 1CD3:0CE0: `11B8:1762` ammo-purchase screen (M4.2a): party menu 1467:0B98 (menu17 candidate lines), story +33..+55 ids 10..20, process 18/>=1A, capacity C78F-C74B, qty 1543:0CDE, price DS:2046+id (effective 2060 table), full/carry/money/no-ammo/damaged key waits, UI 1FDF per round, no RNG; blocking interactive continuation 2026-12-27k group 77 (`BLD_AMMO_WAIT_MENU17/NUMBER/KEY`) |
| 0x2D | COMBAT_ENCOUNTER (renderer transition) | 1CD3:15DD: writes w4fbc (4FBC) 0 then 1 around UI request BLD_UI_1CD3_2D arg 0 (chain ENDMECH.CMP/STARLEAG.ICN/palette/blit/0086/086A/0259/1FBE/4CAC(1)/0388 OPEN/delegated); 0 RNG; no story/unit writes. C heavy2 |
| 0x2E | RESTORE_SLOTS | 1CD3:0E2C: story[i][0]=stored[i] for i<4 then 0x1B tail (d55e reset/0x92 + UI 1467:0002 arg 0; C slice C) |
| 0x2F | DECREMENT_STATE | StateArray[0x23] -= 4 if > 5 |

All 47 cases have real (non-stub) implementations as of 2026-06-14.
Previously 21 cases were log-only stubs — now they emit events, read actual
state, or perform their documented operations. Six static events on
`Fn1CD3Dispatcher` (`BuildingEntered`, `CreditsDisplayed`,
`RenderingRequested`, `ActionTriggered`, `SaveRequested`,
`RestoreRequested`) let GameLoop react to dispatcher actions.

**Case 0x21 (DISPATCH_0FDC_1C9B)**: Push-state room interaction. Backs up
`StorySlots[0]` (125 bytes) into `RoomStateBackup`, clears unit slots 1-7,
sets `RoomActive = true`. Emits `RenderingRequested("0FDC_1C9B")`. The BLD
interpreter continues running after dispatch (no mode change).

**Case 0x22 (DISPATCH_0FDC_1A26)**: Pop-state room interaction. Restores
`StorySlots[0]` from `RoomStateBackup`, clears unit slots 1-7, sets
`RoomActive = false`. Emits `RenderingRequested("0FDC_1A26")`.

Both cases mapped from original `fn0FDC_1C9B` / `fn0FDC_1A26` (Reko decomp,
UNBTECH_0FDC.asm:3190 and 2961). GameState.RoomActive tracks `wE48E`,
`GameState.RoomStateBackup[0x7D]` maps to `[0x54AA]+0x3780` backup area.

**Critical**: Cases 0x0A-0x2F were previously misassigned by 2+ positions
(starting at 0x0A = RepairMech when it should be ShowCredits). Fixed in
session 2026-06-08.

## BLD Format Notes

### File Layout (corrected 2026-12-18)

```
raw 0x00-0x01: LE u16 payload length (== filesize - 2 for all 26 shipped files)
raw 0x02..   : encrypted payload; fn1F3D_063B reads the length then copies that
               many bytes from raw offset 2 to 3092:00A0; fn0FDC_1D30 decrypts
               0x2328 bytes at loaded segment offset 0xA0 via
               ((b+0x29)&0xFF)^0xE9; fn0FDC_01C0 starts at 3092:00A0.
```

There is **no plaintext header/signature/content-type field**. Raw bytes 2-5
`ee c6 eb ea` are ciphertext of decrypted `FE 06 FD FA` (window-6 load, clear,
frame 0); raw `c0 ec` / `c0 f5` at 6-7 decrypt to `00 FC` / `00 F7` (render-text
vs state-check scripts). Memory-relative interpreter base is `0xA0` in segment
`3092`, but that is **loaded payload start = raw file offset 2**. Older notes
conflated segment offset `0xA0` with raw file offset `0xA0`; raw `file[0xA0]` is
payload offset `0x9E` (mid-stream, e.g. BARRACKS mid-sentence) and must not be
used as base. `btech-c` stages payload at `BLD_BASE=0xA0` via `bld_load_raw`.
The JSON/coverage/story tools in `tools/bld/` were corrected 2026-12-18 to
decrypt raw[2:] / parse from payload offset 0 (26/26 byte-identical JSON
round-trip; `python3 tools/bld/verify_bld_tools.py`). See
docs/formats/bld-bytecode.md.

**BLD entry scene clip / prompt (verified 2026-12-27e):** `0FDC:008E..00AC` checks the 26-byte
`DS:0x141A[bld_index]` table (file `0x3B5CA`, fixture `DS_141A_bld_scene_anm`; values
`0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0`) and calls
`0800:48B7(scene,1)` before `0FDC:01C0` (one raw RNG draw; O17 Citadel/REPAIR-GARAGE O18/
PARTY O19/ARENA O20/WEAPON-ARMOR-WEAPON2 O21 drawn at window4 `(8,8)` over retained world
panel). World prompt `0800:1C12:1E02` calls `1CD3:17C6` = window7 `(14,10,25x5)` select +
clear + frame0 (not full-screen). `135D:0004` is only the ENTRANCE arg0x14/D342 endgame
Star League cache room reveal, not general building interior. Details:
`docs/engine/viewport.md` "Building entry — scene clip, prompt and BLD window text";
fixture `citadel_scene_visual_v1`; selftest group 73.

**Opcode semantics corrected 2026-12-18:** `E4`=PLAY_SOUND (`0800:19BF`), `F0`=set text cursor X/Y (`3748/374E`, not margins), `F2`=delay/wait, `F5`=synchronous `1CD3:0004` call, `FA`=9-patch window frame (`1E56:0004`, not sprite), `FB`=key wait, `FC`=inline `1E56:03F5(base+ip)` + `strlen+1` advance, `FD`=clear window `0388`, `FE`=select window `0281(id)`, `FF`=exit only. C `bld_run` text/trace/FNV accumulation/yield stream is a legacy HARNESS model (kept for 26 pins/equivalence); verified render path uses `BldEvent`/`BldEventSink` + static `TextWindowTable`/loop bridge (FRAME draws 9-patch pixels + records id; WAIT/sound/FF audit counters, F5 callback runs dispatcher); interactive F9 menu `1E56:0B5E` and F6 Yes/No `0800:1A13` key engines + staged loop input are implemented (`198262e`; interactive mode default OFF keeps legacy pins); FA 9-patch frames `1E56:0004/01E7` + BTBORDER cell page implemented (`7e412fc`, original 22F8 signed-repeat RLE FNV `0x06efbe26`); F5 dispatch slice A (pure-state `1CD3:0004` cases + `BldDispatchCb`/`BLD_YIELD_DISPATCH`/`BldRoomState`) + post-FF outer `0x0E` implemented (`78bb47b`); F2 50-frame/key-drain + FB key semantics + opt-in shared RNG `BldLink`/new-game seed `25 13 90` implemented (`a4b4f57`); F5 dispatch slice B text/display cases `02/04/0A/24/26` + PRINT/WINDOW_FG/DRAW_TEXT events + `font_draw_00d5` + signed formatters implemented (`df69133`); slice C state/UI cases `03/0F/15/17/1B/2A/2B/2E` + `12/13/14/27/28/2C` `BLD_EV_UI` requests implemented (`9fdb216`); slice D1 shop/training cases `05/06/09/0B/0D` + verified strings/menu_sel/text cursor staging + UI 0FDC:13DE/15E6 implemented (`4eba3c9`); slice D2 stock trading `07/08` + armour repair `20` (number_cb/yesno_cb/draw_col, 35 appended string sources, state[0x68+4i] holdings, nested 0x0A) implemented (`32fb18a`); room push/pop `21/22` (BldRoomState story_backup/saved_primary/secondary/unit_backup/cur_story/room_active, static LOCUST template 0x2B570, 1467:0B98 party menu model) implemented (`a6cb2f2`); hospital `18` + 1431:000A (fees, 25cr fail quirk, doctor max C61E, 2601 dice + 1D6 rejection via bld_rng_draw, C623 cap, D335 cooldown, BLD_UI_0800_4CAC) implemented (`b5ddf57`); heavy cases `01` enter-building + `29` equip/HP clamp + public `bld_room_restore` (0FDC:1B41) implemented (`6a18183`); heavy2 `0C` building talk (map4602/npc_name/bldg_name/menu14_rows staging, 8 bump+16 activity strings, one conditional raw RNG), `1E` UI request BLD_UI_11B8_104E (body OPEN), `2D` w4fbc 0→1 + BLD_UI_1CD3_2D implemented (`d9b48da`); arena `23` prefix + D32F split + story matrix + 0FDC:1B41/UI delegation with 48B7/137F single raw RNGs implemented (`8da6daf`) — all 47 cases 0x01..0x2F now have implemented bodies; BLD runtime F1 (`c5e6c77`: `loop_bld_state_mut`, `loop_bld_set_number_cb`, synchronous nested menu/yesno key-queue callbacks, w4FBC mirror, scripted FB skip) + real WEAPON.BLD replay implemented (25 OK groups then; 26 after F3b); BLD runtime F2 (`7c51815`: length-bounded `text_03f5_len` PRINT bridge, `text_menu_set_rows` menu17 row sync + `menu_sel` writeback, `loop_bld_feed_event`, real THEATER/ENDMECH/ARMOR/COMSTAR/FROB pins, WEAPON legacy pin unchanged) landed; M4.3a `42e2687` added E9/EA opt-in host hooks `BldRoomHandlerCb`/`BldCondActionCb` (`0FDC:04CC/0494`, EA `[5462]:3938==0` gate); M4.3b `7c1e262` added weapon price entry10 inferno (1500 at DS:0x4F6C) + 81 real-BLD scenarios across nine service buildings (group 56); M4.3c `c79055b` added 26 real-BLD cache/endgame scenarios HUT/FINDIT/FROB/ENTRANCE/INSTRUCT/VIEWDISK/ENDMECH/WINSCENE + carried flag chain + HUT gauntlet passable/TRAINING leave-vs-raid corrections (group 57); M3.1 `b74b749` added natural encounter gate/spawner integration + `D310`=`D30C[4]` invasion-flag correction (group 59); M3.2a `cd21f72` fixed live-world prop-0x0F root cause (`--world` cursor (0,2), real cursor 576/576 passable), unified 24-slot record views/409A/D55E/40A2 staging, 183B arg semantics, group 60; M3.2b `0a531c5` arena 0629(8) auto-wire/D32D, 3992/4014-4024, 40A2 write-only, [569A]:0x65B=URBANMECH, marker 0x7C, group 61; M3.3a `4964d7b` loop death prompt/restart wiring+04F9 salvage order+battle map/units/messages bridge, group 62; M3.3b `771aa10` exact combat HUD windows 4/3 88×88 + force/engage/shot/crit texts + fire stream/blit/marker/path APIs, pins `S62/S63_PANEL_FNV 0x19FE7E9E`/`S62/S63_REAL_FNV 0xCC4C1847`, group 63; M3.3c `23dd7e4` corrected full 4DC7 restart (`2DA8(4,1)` at `0800:4FF8` + `051B` at `0800:5094`, 16 draws; `loop_restart_new_game_full`/death-Yes), group 64; M5.3a `b467e49` wired SPACE action menu + Load/Save menus (`2C50/32B3/35D3`, loop_menu_* APIs, saveload slot status/save_slot, world_write_file), group 65; M5.3b `a8111a3` wired settings `3BD0` (movement [015A]/speed [015E]/sound [015C]/outtake D35B/quit) + Heal `2D72`→`1431:000A(0)` via `bld_hospital_free`, group 66; M5.3c `4a01e8d` wired Allocate `4D57` (1DE9:[7A4..7AC]&80 gate) + Inspect `378D`/detail `0DAB:1AFE` (BTSTATS background), group 67; M5.3d `d92a227` wired Show Overhead Map `3D40`/`3FAE` + visibility[2048] save mapping + `bld_invoke_0800_2da8`, group 68; M4.4b1 `743530c` full `0800:2DA8` body + exact 1DE9 model/block-grid/7A4 codes (MTP reads all n, 28CC=drive-select, cell table 2965:0030, GAME5 MAP5 codes), group 69; M4.4a `59275a0` added story.c/.h map transition/progress/flag closure (group 58): `[53D0]:0xFC`/`[5604]:0xFC` write-only, explicit `2DA8(0x0B,4)`/MAP11 MTP, `1631:11AB` budget-loop + prop20 b0055/b0056 counter swap correction, marker D517 never cleared, no runtime tile-property writer; remaining OPEN delegated UI bodies/variable RNG (0629(8)/0D49 landed M4.1 e03ac64; 11B8:104E tail/137F/1441/152F/1762/1467:0002/17B9/0CDE geometry/4CAC(1)/135D tail landed M4.2a 2a8b323; live arena fixture/graphics-buffer identity HARNESS; 2DA8 graphics OPEN), E4 sound hooks / FB [458C] demo recorder + 'h'→'H' (not F10) / wait phase 32AC / strict dispatch pause landed M4.2b 54bbcbc (HARNESS: strict pause opt-in, hardware retrace), BLD runtime F3a (`fc5e45a`: `BldSnap` exact-size extended snapshot + host-answer HALT bypass, fresh-stage interactive OFF, `LoopBldEventHook`/`loop_bld_set_event_hook`, `loop_bld_post_ff_result`, phase-gate/waits comments; strict dispatch pause OPEN), BLD world entry F3b (`c0e1faa`: `world.c/.h` MTP parser verified offsets, 26-name BLD table EXE 0x3F072, building trigger Y exact (M2.4 split: party X exact, story/NPC X±1), D55C latch, slot resolver, `loop_enter_bld_slot/name`, CLI `--bld`/`--map --enter`, TRAINING pin; new selftest group → 26 OK groups). BLD world/loop F4 (`46d0488`: `world.c/.h` session APIs, key dispatch, building trigger/YesNo prompt/entry, BLD key routing, terminal restore, CLI `--world MAP1`, Citadel text/trace FNV 6E147638/D8E087D7, Training 067A63DD/BC4B4FC0; `selftest_bld_world_loop` → 27 OK groups; one-unit step/prompt geometry HARNESS; world tile rendering/interior art OPEN). C6a save container (`8216daa`: `savegame.c/.h` 3913 B parse/write + anchors, synthetic + original/saves/GAME1..6 byte-exact round-trip, GAME5 credits 57/holdings {0,13326,0}/cursor 0x0215/0xC035/story0 CHAMELEON; `selftest_savegame` → 28 OK groups; full body map/load→save live identity OPEN). BLD UI small slice (`cb0b264`: public `text_menu_set_selection` + `bld_menu_cells_in` menu17 rows+selection sync (+2 top OPEN), `11B8:1441` draw ledger 0/5/10/7 via `bld_rng_draw`, `0800:2DA8` state subset (w0150 0x55/0x21 when signed first arg v==0x0E, D346 0/1, [014C]==0 8 draws pos_rec/pos_save/397C/40AA, host tables OPEN, snapshot extended), `1543:0CDE` internal `bld_number_edit` fallback with BldLink keys/WINDOW_FG 2/1→0F (erase geometry OPEN); `selftest_bld_ui_small` → 29 OK groups, 26 pins unchanged, arena value3 draw pin 2→7) landed. BLD outer 0FDC:0008 cleanup (`7234fbc`: deferred post-FF epilogue windows 4/clear/3 + 0800:4CAC(1) request; conditional slot 0x14 && D342 -> D118[i][0]=0 + 135D:0004 state subset story_saved_3248/story FF/units+0xC=0/cursor 0xC06/0xC07E; entry index staging, outer ledger/runs, BldSnap extended; `selftest_bld_outer` -> 31 OK; 135D graphics rest/4CAC body/D118/3248 identities OPEN) landed. L-AI-1 `phase_combat` optional AI plan (`42681e1`: LoopCombatPlan default SCRIPTED/optional AI, formation deltas DS:3A16/1E/26/2A file 0x3DBC6 fixture DS_3A16_formation_deltas, explicit positions/records staging, battle_run_round_ai + battle_post_round_rout, credits D370 sync, combat before economy; `selftest_loop_combat_ai` → 30 OK groups; derived 6/6/RNG 472F07/694cr, seed9 5/5/D7E421/641; audit probe 1/7/f88978 unreproduced OPEN; BLD roster W1 capacity/active split landed (2722d41: BLD_UNIT_CAP16/BLD_STORY_CAP8/BLD_D55E_CAP24 vs BLD_ACTIVE_UNITS8/STORY4/D55E4; stored/saved/unit_backup/3248 active-only; BldSnap field-wise; `selftest_bld_roster_w1` → 33 OK; 26 pins unchanged). 11B8:104E prefix+party generation landed (1b08411: bld_disp_104e cursor 0x0A69/0x805E, record1/D456++, COMMANDO template 0x2B6E7, first D452==FF else slot4 alias D456=0x43, D55E/positions/24-slot arrays, RNG 3 base + per-unit 6&1 + 19DD 2D6 + %8, append-only BLD_UI_183B_000A arg 0xFFFF emitted with no tail draws/state, BLD_UI_11B8_104E retained; `selftest_bld_104e` → 34 OK data+no-data; heavy2 1E updated; tail 183B:000A(0xFFFF) live-only OPEN). World render W1a landed (ffc9157: render_expand_0260 exact 0x1F40 nibble->4 planes 0..0x1F3F, tiles FA..FF untouched; render_icn_load 063B prefix + 049D fmt1/2 via decode_row_major_22f8/decode_col_major_2368; render_a400_from_icn; legacy decode_col_major not exact vs 2368 BTTITLE.CMP 0x5e04241e vs 0x0ab25950; live BTTLTECH vs A400 diff 0/9/4/2 animated tiles 105/111/113; decode FNVs c3537ad1/8c561185/b83e5cdc; A400 live hash 0x65552d71 verified FNV-1a 4 planes×0x2000; `selftest_world_icn` → 37 OK; W2/W3 OPEN). L-AI-3b1 landed (41e85fc: `loop_death_prompt` gate `014A==0||menu_sel[0x11]!=0` + Jason/Rex/Yes/No, `loop_restart_new_game` exact 0800:4DC7 vector + 8 raw draws, `rng_draw_from`; `selftest_loop_restart` → 38 OK; loop_run wiring/HARNESS UI OPEN). C1a enemy spawner library landed (a12fb6d: spawner.c/.h `battle_spawn_enemies` 0DAB:0D3D stages 1-6/RNG/placement with static LOCUST/WASP/STINGER + equip table + t0150, story[8][0x7D]/unit_40a2 mirrors, cap 0x10000, pin confirmed independent reference walk; `selftest_combat_spawner` → 39 OK; C1b integration/28DB OPEN). L-AI-3b2 landed (bbcb104: battle_salvage_gate + battle_salvage_wrecks 04F9 grant 2 draws/attempt/refusal/actor; BattleLootResult weapons_flag + battle_loot_apply_swaps/battle_weapon_swap_15e6; literal C6EB walk story[0][0x0B..0x71]+story[1][0x05] and 15E6 multi-unit does not update C61F; `selftest_battle_salvage` → 40 OK; UI/loop wiring OPEN). World render W0/W1 landed (aa362d1: map_window.c/.h 64K core 13d9/1314/1df8 + battle wrappers, render_world_compose/commit/planar_to_chunky exact 18EF 182-call walk with tile=prop not prop>>3 and latch 4-plane copy, 24D7 27B/row×200; `selftest_world_compose` → 36 OK; phase_render still heartbeat; W1a then landed `ffc9157`; W2 CLI/hook, W3 capture remain OPEN). L-AI-3a post-combat state subset landed (6f74ce4: OUTCOME_PARTY_WIPE, BattleLootResult/battle_pocket_loot 0DAB:094B N-draw/floor2, battle_heal_sum/heal cb, battle_traitor_cleanup, LoopCombatTraitor/setup cb/LoopCombatResult/loop_combat_story_out; victory tail D335=0/loot/heal, party wipe skips wrap/tail, traitor gate before rout; `selftest_loop_combat_post` v43 → 35 OK; death prompt/restart and 04F9/swap subsets landed above; C1a spawner library landed above/C1b open). L-AI-2 map/props staging landed (558a5ad: BattleTileMap col/row_off 1DF8, LoopCombatMap host-staged 1DE9 segment/window/gate, cursor copy, formation mapping fixed 3A26/2A→units0..3 & 3A16/1E→C614 records0..7 slots4..11, enemy cursor HARNESS until C1, `selftest_loop_combat_map` v42 → 32 OK; blocked map 64 rounds/0 shots/RNG 08C61C/500cr twin, GAME5 save staging, L-AI-1 pins unchanged; gate provenance/C units4..11/0x55D2 identities/C1 spawner/L-AI-3 OPEN) landed. Combat audit slice (`2a577ca`: 3986 0BA4/0C71 setter + 0D76 clear, 42F6 pre-refresh gate snapshot, 1E46 marker ring, SRM2 0x1C→0x1D skew pin) landed; D55E staging/no-target original unbounded/193B guard/room 0x65B remain OPEN. Static descriptor table at EXE file `0x2B9B0` len `0x368` (windows id0..8, menus at 0x90+id*16, shapes 0x320..0x367, sentinel `0x00FF`; fixture anchor `TABLE_WINDOW_DESCRIPTORS`); see `docs/engine/viewport.md` Window/menu UI engine. Fresh-start correction 2026-12-27 (70 OK): `051B:068F` party layer `409E[i]+D562[i]`=409A[4+i]+D55E[4+i] → fresh 0xA6 8×8 on-foot (not Locust 0); exact map staging 104E→2DA8 ramp→1886→1314 + exact block refresh; SDL keeps 2FE8:0 palette fold; live fresh frame matches 11:55 planes raw FA1BAA06/3622A872/A50BCF3D and map_mcp.png mapped 3C775705/20C3C435 64000/64000; pins DE4150AE/89554320/96CB3402/panel 7DF2D70B; old straight 23L+89D blocked at prop 0x79 (route 167-step BFS + Right); HUD real-map pin CC4C1847; see docs/engine/viewport.md Fresh-start visual correction. Page-transition follow-up 2026-12-27b (71 OK): exact 0800:218F per-axis order (map_window_scroll_step vertical drain then horizontal drain, 1314/1DF8) calls full 2DA8 + shared RNG; world_map_apply_raw syncs WorldMap tables/tiles (tile_cap growth), loop_2da8_grid_ramp updates exact+paint pages, exact codes mirror every moved step, GAME5 refresh promotes MAP5; diagonal MAP2→MAP3 split-drain covered; new group 71 selftest_world_page_tables; OPEN direct paint-only jumps/full save matrix. Direction-label consumer 2026-12-27c (71 OK): world_dispatch_key normalizes canonical+0D1D and dispatches all 8 DS:0x160 directions (arrows + PgUp/Home/End/PgDn + W/A/S/D/numpad aliases); when D55C clear prints DS:0x1AA label into window4 fg0F via world_panel_print_direction (1E56:03F5 CR/flush/07CB scroll, persistent win4_cx/cy); walk1 AF82112F matched (zero data skips), input-navigation docs updated; real Xvfb/SDL Right paints window4 label. Emulated-original world visual parity 2026-12-27d (72 OK): live Spice86 EGA 4-plane dump vs C fresh/Right/Right+PgDn across 3 animation phases = 9/9 full frames byte-identical 64000/64000; new group 72 selftest_world_visual_parity; required fixture world_visual_parity_v1 (fixtures/runtime/world_visual_parity_v1.json); local artifacts /mnt/data/opencode/world-visual-verify/.

### Byte Ranges (AFTER decryption; offsets from payload start = loaded 0xA0 / raw file offset 2)

| Range (offset from base) | Type | Description |
|-------|------|-------------|
| 0x00-0x7F | Literal text (decrypted ASCII) | Rendered as-is (`0x6B`=`'k'`, `0x59`=`'Y'`); `0x00` skip, `0x0D` CR. NO table applies post-decrypt (see `docs/formats/file-formats.md` § Text decoding). |
| 0x80-0xE3 | Structural markers | **Skipped** by the interpreter (narrative modes, separators, price codes, sentence/para markers). The old `CipherDecoder.IsMapped()` letter-mapping for `0x81-0x87`/`0x90-0x96` is dead/wrong in this domain — every occurrence in the decrypted payload is an opcode operand or jump-table byte, never text. |
| 0xE4-0xFF | Opcodes | See `BldOpcode` enum |

**Narrative markers** (subset of 0x80-0xE3, handled before decoder):
- `0x9E`=ThirdPerson, `0x9C`=CharacterSpeech, `0x9B`=PlayerThought, `0x9F`=PlayerAction, `0xA5`=Continuation

**Separators** (skipped): `0xC0`, `0xBA`, `0xBB`

**0x81-0x96 in the RAW domain**: raw bytes `0x81`–`0x87`/`0x90`–`0x96` decrypt to capitals (`0x81`→`'C'`, `0x82`→`'B'`, `0x83`→`'E'`, `0x84`→`'D'`, `0x85`→`'G'`, `0x86`→`'F'`, `0x87`→`'Y'`, `0x90`→`'P'`, `0x91`→`'S'`, `0x92`→`'R'`, `0x93`→`'U'`, `0x94`→`'T'`, `0x95`→`'W'`, `0x96`→`'V'`) — i.e. the old table is the decrypt tabulated. After decrypt these arrive as plain ASCII capitals; **decrypted** bytes in `0x81`–`0x96` are NOT letters (corpus: only opcode operands / jump-table bytes). `Godot CipherDecoder` / the JSON converter apply the raw table post-decrypt (double-map) — known bug, do not port that behavior into C.

**Nearly typo-free game text**: `equipment`, `quite`, `request`, `question` are spelled correctly (decrypted bytes verified across ARMOR/COMSTAR/HUT/JAIL/PARTY/WEAPON). The old `eouipment`/`ouite`/`reouest` spellings in `docs/story/STORY_TEXT.txt` and JSON `decoded` fields were **stale tool garble**, fixed by the 2026-12-18 tool loader/domain correction; not 1988 typos. Two REAL typos verified 2026-12-15: `craftmanship` (ARMOR), `proprieter` ×7 (WEAPON, CLOTHES). Survey verdicts live in `docs/formats/file-formats.md` § Text decoding.

### Key Opcodes

| Opcode | Name | Operands | Description |
|--------|------|----------|-------------|
| `0xF5` | SHOP_DISPATCH | 1 byte case# | Dispatches building interaction (0x01-0x2F) via Fn1CD3Dispatcher |
| `0xF9` | JUMP_INDEXED | 1 byte menuId | Calls `fn1E56_0B5E(menuId)` → returns selection index; reads WORD at `base + _ip + index*2` as new IP (absolute). Jump table entries are WORDs right after operand byte |
| `0xF8` | JUMP_FORWARD | 1 WORD target | Reads WORD operand as absolute jump target (`_ip = word`) — confirmed absolute from Reko |
| `0xF3` | SHOP_INTERACTION | 1 byte stateIdx | Reads `StateArray[stateIdx]`, sign-extends to `sbyte`, multiplies by 2, reads WORD at `base + _ip + val*2` as new IP. Computed jump keyed on game state |
| `0xEA` | COND_STATE_ACTION | 2 bytes (cond+action) | If global block flag == 0, calls `fn0800_48B7(cond, action)` |
| `0xE9` | CALL_ROOM_HANDLER | 1 byte handlerIdx | Calls `fn11B8_0D58(handlerIdx)` → creates hireling in empty slot |
| `0xEC` | CHECK_FLAG_EC | 1 WORD target | Jumps there if TrainingComplete |
| `0xEB` | CHECK_FLAG_EB | 1 WORD target | Jumps there if Milestone |

### BLD files location

Located at `original/bld/` relative to repository root. Loaded via
`GetBldPath()` in `GameLoop.cs` which resolves from `res://` project dir.

**26 BLD files** in the game:

| File | Purpose | Location |
|------|---------|----------|
| TRAINING.BLD | Tutorial intro | (26,5) map 1 |
| CITADEL.BLD | Story hub (after training) | (26,5) map 1 |
| ENDMECH.BLD | Phoenix Hawk LAM discovery | (26,5) map 1 |
| WINSCENE.BLD | Endgame victory sequence | (26,5) map 1 |
| INSTRUCT.BLD | Father's note / code key system | (27,5) map 1 |
| ENTRANCE.BLD | Star League cache entrance | (33,49) map 7 |
| BARRACKS.BLD | Barracks | (28,11) map 2 |
| BARRACK2.BLD | Barracks 2 | (29,11) map 2 |
| COMSTAR.BLD | ComStar station (present in multiple cities) | (51,10) start map — road east (y=12) then north |
| GARAGE.BLD | Starport parking garage (impound; mechs not allowed in Starport; fees + theft-flag exclusion — NOT the Mechit-Lube, that's REPAIR.BLD) | (29,12) map 2 |
| HOSPITAL.BLD | Hospital | (28,12) map 2 |
| WEAPON.BLD | Weapon shop | (29,10) map 2 |
| WEAPON2.BLD | Weapon shop 2 (robbery) | (30,10) map 2 |
| ARMOR.BLD | Armor shop | (28,9) map 2 |
| CLOTHES.BLD | Clothes shop | (27,10) map 2 |
| LOUNGE.BLD | Lounge | (30,11) map 2 |
| THEATER.BLD | Theater | (27,12) map 2 |
| VIEWDISK.BLD | Jeremiah's holodisk message (damaged-disk fiction; garble @088E is diegetic) | Cache interior (MAP14); early view via BARRACK2 wreckage path (`D30C[0x0E]` = occupied unit-slot count written by F5 case 0x0E `1CD3:0AF2`, not a stored raid flag — M4.3a `42e2687`) |
| JAIL.BLD | Jail | (5,54) map 3 |
| MAYOR.BLD | Mayor | (5,55) map 3 |
| FINDIT.BLD | Cache island | (55,8) map 4 |
| FROB.BLD | Hotel/Frob | (32,18) map 5 |
| HUT.BLD | Hut | (10,10) map 6 |
| PARTY.BLD | Party | (28,10) map 2 |
| ARENA.BLD | Arena | (30,8) map 2 |
| REPAIR.BLD | Repair shop | (28,13) map 2 |

**State-aware BLD selection**: Tile (26,5) map 1 hosts 4 BLDs (TRAINING,
CITADEL, ENDMECH, WINSCENE). `SelectBldForTile()` in GameLoop.cs picks:
1. `Milestone && StateArray[0x53]==1` → WINSCENE
2. `TrainingComplete && StateArray[0x52]==1` → ENDMECH
3. `TrainingComplete` → CITADEL
4. default → TRAINING

Flags `StateArray[0x52]` / `[0x53]` are set by story BLD scripts during
gameplay (cache found, mech obtained). Tune during playtesting.

## Phase 5 — ANM Animation System (Godot side; canonical format in `docs/formats/anm-format.md`)

ANM files (`O0.ANM`–`O21.ANM`, 22 files) are 88×88 pixel EGA animations used as a generic
left-panel resource. Canonical header/RLE details, verified frame counts and the `play_anm`
trigger map are in [`docs/formats/anm-format.md`](docs/formats/anm-format.md); the Godot
`BldAnmMap` building→ANM table was an unverified guess and is removed.

### Key Files

| File | Description |
|------|-------------|
| `Scripts/UI/AnmPlayer.cs` | Animation player: loads `_sheet.png` from `Assets/Animations/`, splits into 88×88 frames, timer-based playback at configurable FPS |
| `Scripts/UI/ViewportManager.cs` | Layout framework: manages dynamic viewport regions per GameMode, draws borders between regions, reparents content nodes on layout switch |
| `Scripts/UI/ViewportRegion.cs` | `Control` wrapper for a named screen region with clipping and background |
| `Scripts/UI/ViewportLayout.cs` | Enum: `WorldMap`, `LocalTiles`, `TextScreen`, `BuildingName`, `Combat` |
| `Scripts/UI/BorderPanel.cs` (refactored) | Stripped of layout elements — now only contains AnmPlayer + labels, assigned to `ViewportManager`'s LeftPanel region |
| `Scripts/Core/GameLoop.cs` (modified) | Creates `ViewportManager`, assigns views to regions, calls `SetLayout()` in `_OnGameModeChanged()` |
| `Scripts/Maps/RleDecompressor.cs` (modified) | `DecompressAnimation()` — XOR-delta RLE decompressor, buffer 0x0F20 (3872 bytes) → nibble-to-pixel → 88×88. Fixed from stub Format01 |

> The Godot-side mapping is intentionally not restated here — ANMs are generic clips, not a
> fixed building→animation map (see [`docs/formats/anm-format.md`](docs/formats/anm-format.md)).

### Viewport System — Original Architecture vs Rebuild

**Original game** (`UNBTECH.exe`):
- **w4FBA** (at `0x3858:0x4FBA`; selector table `DS:0x53A0` holds `0x3858`): boot-time graphics-adapter index (0=CGA/64K EGA, 1=Tandy, 2=256K EGA/VGA, 3=MCGA) from adapter-prompt keys 1-4 (raw ASCII stored with 0x31–0x34 check, normalized in place via `-= 0x31` in `0D27`, plus a 1→0 write pair around the title display). Written ONLY in the `0D27` boot chain (3 sites, exhaustive write-grep) — never during gameplay, constant `2` on EGA boots. Screen/mode changes are tB764/direct painter calls, NOT w4FBA. See docs/engine/viewport.md.
- **w4FBC** (at `0x3858:0x4FBC`): transition flag 0/1; exhaustive grep finds it **read only** in `fn1F3D_049D` (`w4FBA==0` CGA decode width `0x50` vs `0x04`, optional `01D7`). Live EGA `w4FBC=1` still shows a 104-px left panel, so it is not a global panel-width switch; exact meaning open.
- **tB764** (render seg `0x1DE9` = Reko `246C`, offset 0xB764): render-mode word set only by `fn207F_2CE1` (`0DAB:0C8F` copies w4FBA; live EGA=2). `0`=CGA 2-bpp B800; `1`=Tandy/4-plane path; `2`=EGA/VGA 320×200 4-plane (A000 visible, A400 16×16 tile atlas, A800 staged image, AC00 map composition); `3`=320-byte-row linear copy path (not proven mode X).
- **3-pass rendering**: Pass 1 = map composition (`fn207F_18EF`, 13 tile rows × 13 full 16×16 tiles + half-width side byte, 8-px partial rows by Y parity, from atlas A400 into 4-plane `AC00`), Pass 2 = commit/border (`fn1F3D_06C3`; adapter2 `fn207F_245C(0,AC00,0,A000,0x0D,0,0x1B,200)` copies cols 13..39 → A000), Pass 3 = text overlay (`fn1E56_03F5` → `1F3D:00D5` → `2251`, direct to A000, bypasses AC00). No canonical viewport struct/push-pop. C world-render slice audits 2026-12-19 in `docs/engine/viewport.md`: `18EF` composer/A400 atlas/0260/planar→chunky missing, `phase_render` heartbeat; static 1DE9 tables anchored file `0x21B5D/0x21BDD/0x21BFD` + tile-type map `TABLE_1DE9_B0B_TILE_TYPES` file `0x205CB` len768; world A400 atlas = BTTLTECH.ICN via 0800:4621/063B/049D/0260 (W1a C implemented ffc9157: render_icn_load/render_expand_0260/render_a400_from_icn + exact decode_col_major_2368; live diff 0/9/4/2 animated tiles 105/111/113; live A400 hash 0x65552d71 = FNV-1a 4 planes×0x2000); no MTP→grid mapping; 0x424 shadow is bit7-cleared 0x664 via 1886/11BB; 104E/0BFB cells depend on RNG-filled 256 B dither table 1DE9:9FB..AFA (0800:50C8) so byte-exact fresh MAP1 frame requires capture-first W3a fixture; left panel/cursor capture OPEN.
- **VRAM model (2026-12-17 live proof):** physical `A0000-AFFFF` = 4 bit-planes sharing every offset (read plane via GC[4] Read Map Select). Pages: `A000` visible, `A400` tile atlas, `A800` staged image, `AC00` composition; `B800` CGA-only. Live plane-select dump matches screenshot 64000/64000. Geometry: map cols 13..39 (27 B = 216 px), left panel cols 0..12 = 104 px (not 80 px; `0x50` is only the CGA `0163` decode width).
- **Border dispatch** (`fn1F3D_06C3`): adapter 2 → `245C` AC00→A000 right-region commit; adapter 3 → `1D3A` narrow border; else → `1CB8` CGA border to B800.
- **No dynamic full-layout switching** — the 3-pass pipeline structure is constant. `w014A` (UI seg `0x3858`) is the main-loop **world-render gate**: nonzero runs Phase 5 (`1314`/`18EF`/`051B`/`06C3`); zero runs BLD/text phase (`==0 || w01A8!=0`). Live world map has `w014A=1` with AC00 cols13..39 == A000 cols13..39 for all 4 planes (21600/21600 byte-identical; full screen matches screenshot 64000/64000). New-game init sets 1 (`0800:5094`); interior/removal paths clear 0 (`1CD3:139A`, `1AE8:1BD7`, `1631:1A9F`). Old "w014A=1 suspends refresh / 2 suspends all" is contradicted by live state/code; frozen frames are usually the BIOS key-wait.

**Current rebuild** (`ViewportManager.cs`):
- Uses a pragmatic `SetLayout()` approach that maps our Godot `GameMode` enum to layout presets, approximating the visual result of the original's w4FBA/w4FBC system.
- Key files:
  | File | Purpose |
  |------|---------|
  | `ViewportLayout.cs` | `enum ViewportLayout` (5 values: WorldMap, LocalTiles, TextScreen, BuildingName, Combat) |
  | `ViewportRegion.cs` | `partial class ViewportRegion : Control` — named container with `SetRegionRect()`, clipping, background |
  | `ViewportManager.cs` | `partial class ViewportManager : Node2D` — owns regions, switches layouts, draws EGA-style borders, tracks content-to-region assignments |
- Layouts: WorldMap/LocalTiles/TextScreen/Combat use 3-region layout (LeftPanel 80×200 + Viewport 240×192 + BottomBar 320×8). BuildingName uses narrow layout (LeftPanel 16×200 + Viewport 304×192 + BottomBar).
- Narrow-panel flag (`SetLayout(layout, narrow)`): when true, LeftPanel shrinks to 16px (decorative strip only), Viewport expands to 304px. Content in LeftPanel is hidden when narrow.
- Content nodes are assigned to regions and reparented on layout switch.
- Borders use actual BTBORDER.CMP tiles (properly extracted as 29-tile spritesheet). Left-edge decorative column (tiles 0-17, 18 tiles × 16px vertically), vertical separator at x=76 (tile 6 solid Light Gray), horizontal separator at y=188 (tile 6). Falls back to ColorRect lines if TileManager unavailable.

- Node tree after `_Ready` (wide layout):
  ```
  GameLoop (Node)
  ├── ViewportManager (Node2D)
  │   ├── Region_LeftPanel (Control, 0,0 80×200, clip, bg dark blue)
  │   │   ├── BorderPanel (Node2D, AnmPlayer + labels)
  │   ├── Region_Viewport (Control, 80,0 240×192, clip, bg black)
  │   │   ├── WorldMapView / LocalMapView / CombatView (TileMap)
  │   ├── Region_BottomBar (Control, 0,192 320×8, bg dark gray)
  │   └── Border tiles (BTBORDER TextureRects, ZIndex 50-100)
  ├── DialogueBox, CombatHUD, ShopScreen, StatsScreen (overlays)
  ```

Narrow layout (BuildingName): LeftPanel=16×200, Viewport=16,0 304×192, BottomBar=0,192 320×8. BorderPanel/CombatHUD hidden.
### Known Mapping Gaps

- Canonical ANM trigger coverage and remaining live-only items: [`docs/formats/anm-format.md`](docs/formats/anm-format.md).
- Cursor-hover **building-name** display IS wired (`GameLoop.DispatchCursorMove()` → `PositionInteractionTable`). Cursor-hover **ANM playback** is NOT — `DispatchCursorMove()` looks up `AnimationDispatchTable` but the match body is a no-op stub (`GameLoop.cs:574-580`); ANM currently only plays on building entry.

### Stats Screen — Full-Screen Overlay (NOT a viewport layout)

The stats/inventory screen is a **full-screen modal overlay**, like the protection screen:
- Sets `w014A = 1` to suspend normal game rendering
- The **world-map overview** (`fn0800_3D40` → `0800:3FAE`) draws map-tile strips + per-unit
  cells via `fn0800_2DA8` in a **3-column** layout (dims from `DS:0x0A38/0x0A46/0x0A54/0x0A62`),
  plus a 24×40 fog-gated tile pass — it does **not** load `BTSTATS.CMP`
  (no `5 columns × 48 rows of 3×3 subtiles` grid exists; the 3×3 is the exit-path refresh in
  `fn0800_3D40`, the 5-wide/`0x30`-step loops are map-tile strips)
- The **detail view** (`fn0DAB_1467` → `fn0DAB_1AFE`) loads `BTSTATS.CMP` as 320×200 background
  (`1F3D:063B` → `3092:00A0`, once-flag `es:[4594]`, blit via `1F3D:049D` to `246C:244B`)
  and renders Type / Tons / Pilot / Rider / Armament+Loc table / actuator conditions /
  11 location bars / heat bar (see `docs/engine/viewport.md` "Stats / status screen")
- Combat **Scan Unit** reaches the detail view via `fn183B_2591` → `fn0DAB_1467`
  (not via `fn0800_3D40`, whose only caller is the world-map SPACE menu)
- Runs its own input loop (arrow keys for unit selection, SPACE to exit)
- On exit: `w014A = 0`, redraws viewport + borders + cursor

**Rebuild implementation**: `StatsScreen.cs` — full-screen `Control` overlay (like `ShopScreen`), NOT a `ViewportLayout`. Triggered by Fn1CD3Dispatcher case 0x0D event or F5 debug key.

### Next ANM Integration Steps

1. ~~**Runtime ANM decompression**~~ DONE
2. ~~**Animation dispatch**~~ DONE
3. ~~**Combat mech panel**: Animate combat left-panel display with ANM frames per mech state (idle/move/fire/damage).~~ **IMPLEMENTED (but INVENTED UI)** — `MechPortrait.cs` uses MECHSHAP 24×24 Locust/Commando sprites scaled to 48×48, builds runtime spritesheet, cycles frames on timer. State mapping: Idle (4fps), Moving (8fps), Firing (yellow overlay 300ms), TakingDamage (red overlay 400ms). Integrated into CombatHUD at top of 80px panel, labels shifted down. **⚠️ 2026-09-29 (C11): the original has NO 80 px mech portrait — MECHSHAP is the on-map unit sprite sheet (`1000:1983` blits it at map tiles); the real per-mech animation is the 4-id facing/walk stream (`1732` table 16×8 B at file `0x2B4F0`, slot0 dir0 `0..3`) + wreck. `MechPortrait.cs` is an invented panel UI, not a port (see `docs/combat-system.md` §28.1).**
4. ~~**Map cursor animation**~~ DONE — frame-based spritesheet with RegionRect cycling replaces old Modulate-toggle blink

## Radare2 (r2) Tooling

r2 **6.0.7** installed at `/usr/bin/r2`. Project analysis binary is `UNBTECH.exe` (MS-DOS MZ, 16-bit x86 real mode) — the locally unpacked working copy derived from shipped `BTECH.EXE` (not an original artifact; see `docs/SOURCES.md`).

### Not an r2 project file

`UNBTECH.exe.bndb` (3MB **SQLite**, tables `snapshot_relations`/`global`) is a **Binary Ninja**
database — it is **not** an r2 project and r2 cannot load it. Open `UNBTECH.exe` directly in r2.

### Key Commands

```bash
# Open the EXE (r2 analyses it itself; there is no r2 project file)
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "aaa; s <ADDR>; pd 20" UNBTECH.exe

# Byte-pattern search + disabled relocs
r2 -e bin.relocs.apply=true -q -c "/x 26803e50d400" UNBTECH.exe

# List segments/sections
r2 -q -c "iS" UNBTECH.exe

# Print binary info
r2 -q -c "i" UNBTECH.exe

# List supported arch plugins (MS-DOS uses x86 16-bit)
r2 -q -c "La" UNBTECH.exe
```

### MS-DOS 16-bit Analysis

```bash
# Open with 16-bit x86 arch
r2 -q -c "e asm.arch=x86; e asm.bits=16; aaa; s 0x1CC72; pd 20" UNBTECH.exe

# Seek to segment:offset (linear address = segment*16 + offset)
r2 -q -c "e asm.arch=x86; e asm.bits=16; s 0x0FDC*0x10+0x01C0; pd 50" UNBTECH.exe

# List functions (after analysis)
r2 -q -c "e asm.arch=x86; e asm.bits=16; aaa; afl" UNBTECH.exe
```

### Pseudo-code & function analysis (high value — use these first)

`aaa` (full analysis) + `afl` (function list) + `pdc` (pseudo-code) are the fastest way to *understand*
a routine without hand-decoding assembly; `pdc` prints a C-like body with the call arguments — this is
how the ANM scene handler and player were cracked (C11b).

```bash
# Full analysis, list functions, then pseudo-code of one
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "aaa" -c "afl" UNBTECH.exe
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "aaa; s 0x48b7; pdc" UNBTECH.exe      # by address
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "aaa; s sym.fcn.00007dc8; pdc" UNBTECH.exe

# Seek to a function/address, or a far call target: segment*0x10 + offset
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "s sym.fcn.000048b7; pdc" UNBTECH.exe
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "s 0x0FDC*0x10+0x01C0; pd 50" UNBTECH.exe

# Xrefs to/from a function (who calls it)
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "aaa; s 0x48b7; axt" UNBTECH.exe
```

**`pdc` gotchas:** it needs an analysed function; `af @ <addr>` creates one at `<addr>` (which may be
mid-function). For a reliable body, `aaa` first and seek to the true entry, or find the enclosing
function from `afl`. pdc drops `es:`/segment accuracy in places — always confirm addresses/memory
operands against `pd`/`px` before trusting.

### Address mapping (r2 ↔ Reko ↔ file) — read before trusting any address

The same code appears under **three** numbering schemes; conflating them wastes hours:

| Scheme | Example | Relation |
|--------|---------|----------|
| **r2 / physical** | `0x48B7` (`lcall 0:0x48B7`) | ground truth; `phys = seg*0x10 + off` |
| **Reko / `.cs` codegen** | `1000:52B9`, `0170:48B7` | **`Reko linear = phys + 0x1700`** for the game-code modules |
| **DS-relative data** | `DS:0x2ED8` | **`file offset = DS_offset + 0x3A1B0`** |

Concrete: `r2 0x13BB9` = Reko `1000:52B9` = the combat `play_anm(0x10)` call; `r2 0x1AC12` = Reko
`1000:C312` = the ANM decoder; `DS:0x141A` table = file `0x3B5CA`. Because the game aliases segments,
one routine is emitted under many `ghidra_guess_*`/`unknown_*` names — **resolve by physical address
and confirm the bytes with `pd`/`px`**, don't trust a symbol name.

> **Load-bias warning — exact formulas (pinned 2026-11-08):** there is **one** load bias.
> Let `link_phys = segment*16 + offset` for a `segment:offset` **as encoded in the EXE**.
> Then:
> - **runtime** (what the CPU actually uses, what gencode/Reko-runtime labels and r2 live
>   addresses show): `runtime segment = link segment + 0x17D`, so
>   `runtime_phys = link_phys + 0x17D0`.
> - **file**: `file = link_phys + 0x3400 = runtime_phys + 0x1C30`
>   (`0x3400 − 0x17D0 = 0x1C30`).
> - **DS data**: `file = DS*16 + off + 0x1C30` for the runtime DS (`0x3858`), or
>   `+0x3400` if the DS value is a link value.
> - **Reko pseudo-segments** (`1000:*`, `0170:*`, …): `file = Reko_linear + 0x1D00`,
>   equivalently `Reko_linear = r2/link_phys + 0x1700`. This is uniform for every Reko
>   module measured (`1000:52B9`→`0x16FB9`, `1000:C312`→`0x1E012`, `0170:1732`→`0x4B32`
>   — all exactly `+0x1D00`; earlier "no bias" note was an arithmetic slip). Reko
>   *runtime*-style labels (`1E56:0B5E`) instead use the runtime `+0x1C30` rule.
>
> **Per-module Reko pseudo-segment file bases (measured 2026-12-19, slice-B audit):**
> the uniform formulas above do not hold for every Reko module label; always confirm
> with bytes. Measured `file = base + reko_offset`: `1CD3` base `0x18130`
> (`1CD3:0004` → file `0x18134`, jump table `1CD3:1762` → file `0x19892`, verified
> `55 8b ec b8 34 00 9a dc 2f 7f 18`), `1AE8` base `0x16280`
> (`1AE8:1AD6` call `0800:48B7` → file `0x17D56`), `0FAE` base `0x11710`
> (`0FAE:0C63` entry → file `0x12373`), `0FDC` base **`0xB1C0`**
> (`0FDC:0000` bytes `02 3d 17 5e 8b e5 5d cb`, `0FDC:0008` → file `0xB1C8`;
> file `0x4E13` is a different function with the same prologue — corrected 2026-12-19;
> `0FDC:01C0` is NOT at `0xFDC0+0x1C0+0x3400`).
> `11B8` base **`0xCF80`** (11B8:104E→0xDFCE, 137F→0xE2FF, 1441→0xE3C1).
> Data tables: `DS:0x48B3` greeting → file `0x3EA63`, `DS:0x4C18` credits suffix →
> file `0x3EDC8`, pilot table `DS:0x1CA` → file `0x3A37A` (all `DS+0x3A1B0`).
>
> Verified anchors: RNG `19FC:0BC0` → file `0x1C7B0`; key-wait wrapper `173D:0259`
> (= runtime `18BA:0259`) → file `0x1AA29`. **Robust method when a label still disagrees:
> locate the function by byte signature** (`python3 -c "d=open('UNBTECH.exe','rb').read();
> print(hex(d.find(bytes.fromhex('...'))))"`) and trust the bytes.

### Finding a routine by signature (when strings/xrefs fail)

```bash
# Byte-pattern search (e.g. `mov dx,0xF20` = the ANM decoder)
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "/x ba200f" UNBTECH.exe
# `xor es:[di],al` = 26 30 05   |   `mov byte es:[0x12],0x4f` ('O') = 26 c6 06 12 00 4f

# Enumerate far-call sites to an offset (lcall <off> — offset is little-endian):
r2 -q -e asm.arch=x86 -e asm.bits=16 -c "/x 9ab748" UNBTECH.exe   # every `lcall *:0x48B7`
```

### Linear Address Calculation

MS-DOS real-mode `SEGMENT:OFFSET` → linear = `SEGMENT * 0x10 + OFFSET`.

| Segment | Offset | Linear | Description |
|---------|--------|--------|-------------|
| `0FDC` | `01C0` | `0xFDC0` | BLD bytecode interpreter |
| `1CD3` | `0004` | `0x1CD34` | fn1CD3_0004 case dispatch |
| `1E56` | `03F5` | `0x1E595` | Text renderer |
| `0800` | `0000` | `0x8000` | Main game loop |

### r2 Usage for Segment Dump / String Search

```bash
# Search strings in binary
r2 -q -c "/ some_pattern" UNBTECH.exe

# Dump raw bytes at range
r2 -q -c "s 0x8000; p8 256" UNBTECH.exe

# Analyze and print cross-references (use project file for pre-analyzed data)
r2 -q -c "e asm.arch=x86; e asm.bits=16; aaa; ax" UNBTECH.exe
```

### r2 Plugins

Installed at `/usr/lib/x86_64-linux-gnu/radare2/6.0.7/`. User plugins at `~/.local/share/radare2/plugins/`.

**r2ghidra** (Ghidra decompiler inside r2): installed 2026-12-10 as `core_ghidra.so`,
built against r2 **6.1.6** — run it as `/usr/local/bin/r2` (`/usr/bin/r2` 6.0.7
refuses the plugin on ABI mismatch). `pdg` after `af`; addresses are file/link
space (`fcn.000193b0` = link_phys — no translation needed). Upstream lags the
installed r2 API: 2-line compat patch required in the r2pm cache
(`sdb_const_getf`→`snprintf`+`sdb_const_get`,
`r_type_func_key`→`r_str_newf("func.%s.args")`); r2pm resets the tree on `-ci`,
so patch after checkout and `make` manually. See `docs/tools/reko-vs-ghidra.md`
for the bake-off verdict.

## Spice86 (x86 Emulator + Code Generator)

Spice86 is an open-source x86 emulator that emulates the original game and generates C# code from execution traces.

### Current Integration (2026-09-27)

AIATTEMPT (`UNBATTLETECH.csproj` / `BattleTechMcpTools.csproj`) builds **directly against the Spice86 source tree** at `../../Spice86` (= `/home/velteyn/projects/Spice86`; not a NuGet package). Keep that checkout on upstream `master` — checkout HEAD **`b3ab5911`** (2026-11-19; earlier verified `e1193c29`, 2026-11-05).

- **Logging**: upstream removed `Spice86.Shared.Interfaces.ILoggerService` in favour of `Microsoft.Extensions.Logging.ILogger` (PR #2309). `IOverrideSupplier.GenerateFunctionInformations` now takes `ILogger`; `BattleTechMcpTools` was ported accordingly.
- **MCP packages**: `ModelContextProtocol.Core` / `.AspNetCore` are pinned to `2.2.0` to match `Spice86.Core`.
- **A:/B: drive mount**: done in `BattleTechOverrideSupplier.MountGameDataOnFloppyDrives()` via the public `Dos.MountFolderAsFloppy()` API — Spice86 itself is left untouched (previously a residual change in `DosDriveManager.cs`).
- **Customization policy (2026-10-14): keep the Spice86 checkout pristine on upstream `master`.**
  New capabilities go in `BattleTechMcpTools/` (`IMcpToolSupplier` — our repo, zero upstream impact).
  Touch Spice86 core only for missing *core* capabilities, and then as upstreamable PRs (precedent:
  PR #2246). Rationale: fast-forward pulls, no merge debt. Verified sufficient as-is for watchpoints:
  `add_breakpoint` (`MEMORY_WRITE`/`MEMORY_READ`/`CPU_EXECUTION_ADDRESS`) pauses on trip — pair with
  `/api/status` + `bt_read_registers` for writer context; no source change needed.
- **MCP transport fix**: **MERGED upstream as PR #2246** (`cf595c3d`, 2026-09-28): `UseUrls()` bind, `StartAsync()` keep-alive, custom `GET /mcp/` SSE `endpoint` in `McpHttpHost.cs`. The local `spice86-mcp-fix` branch is now redundant.
- **Code generator / debugger**: the current Spice86 can emit the CFG→C# override via the **GDB debugger's `dumpall`** command + `-r <dir>` (see [`docs/engine/segments-19ef-1000.md`](docs/engine/segments-19ef-1000.md)).
- **Generated code / dumps**: the `spice86/` tree (dumps/logs/breakpoints) was removed as stale (2026-09-28). Its **generated C#** (23 files) was the only decompilation of the combat/movement segments and has been **recovered to [`reko/gencode/`](reko/gencode/)** (see [`docs/engine/segments-19ef-1000.md`](docs/engine/segments-19ef-1000.md)). It targets the *old* Spice86 API, so it is **excluded from compilation** (`<Compile Remove="reko/**/*.cs" />`). A clean regeneration is possible via the current Spice86 (GDB `dumpall` + `-r <dir>`).

### Key Files

- **Function naming pattern**: `ghidra_guess_SEGMENT_OFFSET_LINEAR` or `unknown_SEGMENT_OFFSET_LINEAR`
- **Segment layout**: Segments 0x0000–0xF100 mapped across 24 generated code files
- **cs variables**: Each segment mapped as `csN = entrySegment + SEGMENT` (e.g., `cs12 = 0x19EF` for combat code)
- **Function registration**: Via `DefineFunction(csN, offset, handler, false)` in override classes

### Typical Workflow

```
Run Spice86 emulation → execution trace → code generator → GeneratedCode/*.cs
                                                            ↓
                                          Manual overrides in GeneratedOverridesManual.cs
                                                            ↓
                                          Analysis + cross-reference with Reko + r2
```

## GDB (GNU Debugger)

GDB **17.1** installed at `/usr/bin/gdb`. While `UNBTECH.exe` is an MS-DOS MZ binary (not debuggable natively), GDB is used for:

- **Analyzing Reko-generated C code**: Step through decompiled C source in `reko/segments/` for behavior understanding
- **Debugging the Godot C# rebuild**: Attach to the .NET runtime for Godot game debugging (use `dotnet` attach or `gdbfront`)

### Key Commands

```bash
# Debug Reko C output (compile first with -g)
gdb ./reko_test_binary

# Set breakpoint on a specific function
b fn0FDC_01C0

# Examine memory/registers in the decompiled context
x/32bx $address

# Disassemble around current PC
layout asm
```

## Reko Decompiler

Full decompilation at `reko/` using Reko v0.12.2.0 (Microsoft C 5.0 detected).

### Reko Directory Layout

| Path | Description |
|------|-------------|
| `reko/UNBTECH.exe.c` | Main decompiled C output |
| `reko/UNBTECH.exe.h` | 695KB header with all struct/union equivalence classes |
| `reko/UNBTECH_pseudocode.txt` | 34K-line annotated discoveries & pseudocode |
| `reko/UNBTECH_all.asm` | Combined 59K-line disassembly |
| `reko/segments/` | Per-segment C, .dis, and .asm files |
| `reko/segments/UNBTECH.h` | Per-segment struct definitions |

### Key Structures

- **Eq_57354**: Story state array container with `aC744[]` of `Eq_107947` elements
- **Eq_107947**: Per-story-slot struct (125 bytes, stride 0x7D)
- **Globals file maps**: Segment pointers like `g_ptrFFFA0000`, `g_w046E`

## Dosbox-X (Debug)

Dosbox-X is installed at `/usr/bin/dosbox`. The old `dosbox_test/` configs were removed
(2026-09-28); use the Spice86 emulator + MCP tooling as the primary runtime. To run the
original manually, point dosbox at the unpacked `UNBTECH.exe` in this repo.

## Python Analysis Tools (`tools/`)

### `tools/analysis/` — Binary & Memory Dump Analysis

These scripts work on raw binary data (not r2-pipe):

| Script | Purpose |
|--------|---------|
| `analyze_header.py` | MZ EXE header parsing |
| `extract_strings.py` | String extraction from binary |
| `find_strings.py` | String search patterns |
| `find_refs.py` | Reference hunting in memory dumps |
| `search_refs.py` | Cross-reference search |
| `analyze_refs.py` / `analyze_refs_v2.py` | Reference analysis from Spice86 dumps |
| `debug_refs.py` | Debug reference lookups |
| `dump_locations.py` | Dump position data from Spice86 traces |
| `dump_msgs.py` | Dump message data from Spice86 traces |
| `check_dims.py` | Dimension verification utility |

### `tools/bld/` — BLD Script Tools

| Script | Purpose |
|--------|---------|
| `decode_bld_interp.py` | BLD bytecode interpreter + text extract. **Stale for opcodes/control-flow** (walks raw file from offset 8, no decrypt) — use `opcode_coverage.py` for opcode coverage (see `docs/formats/bld-opcode-coverage.md`) |
| `decode_bld.py` | BLD cipher decoder |
| `bld_json_converter.py` | Round-trip BLD ↔ JSON converter (fixed 2026-12-18): raw 2-byte payload prefix + payload raw[2:] decrypt/parse from payload offset 0, no rawmeta; truthful container metadata (`raw_size`/`payload_len`/`prefix_hex`, `has_plaintext_header:false`); inline F3/F9 table blocks; 26/26 byte-identical round-trip, verified by `tools/bld/verify_bld_tools.py` |
| `extract_bld_text.py` | Extract cipher-decoded text from BLD files |
| `extract_story.py` | Extract full narrative → `STORY_TEXT.txt` (payload raw[2:] decrypt + literal ASCII extraction; regenerated 2026-12-18) |
| `ascii_viewer.py` | ASCII viewer for BLD content |

## Spice86 MCP — BattleTech Runtime Introspection Tools

The emulator exposes **23 `bt_*` MCP tools** (port **8086**) for live game-state
introspection and keyboard control. Full reference — tool catalogue, DS-relative
address table, keyboard-injection recipe, boot/navigation workflow and known
issues — lives in [`docs/tools/spice86-mcp.md`](docs/tools/spice86-mcp.md).

**Wire it as an opencode MCP server for direct tool calls** (already in this repo's `opencode.json`):

```jsonc
{ "mcp": { "spice86-battletech": { "type": "remote", "url": "http://localhost:8086/mcp", "enabled": true } } }
```

Then the `bt_*` tools (`bt_read_memory`, `bt_read_registers`, `search_memory`, `bt_read_ds`, …) are
first-class. Boot the emulator first (see commands above); the MCP is only live while it runs. If the
tools aren't in the current session, start opencode after the emulator, or use the raw HTTP API
(`GET :20000/api/memory/{addr}/range/{len}`, MCP JSON-RPC over `POST :8086/mcp/`). **Verified runtime
bases (2026-09-29): load segment `L=0x017D`, main `DS=0x3858`, `physical = L*0x10 + (file − 0x3400)`.**


## RetDec (Retargetable Decompiler)

RetDec **v5.0** (`53e55b4`) installed at `/home/velteyn/projects/retdec` (`bin/retdec-decompiler`,
`bin/retdec-fileinfo`, …). Feature set: static analysis with file detail, compiler/packer
detection, instruction decoding, statically-linked-library signature removal, DWARF/PDB use,
instruction-idiom reconstruction, C++ RTTI/vtable + symbol demangling (GCC/MSVC/Borland),
function/type reconstruction, C **and** Python-like output, call-graph / CFG `.dot` emission.

**Tested against this project (2026-10-14, do not re-try blindly):**
- `retdec-fileinfo UNBTECH.exe` → `File format of the input file is not supported`
  (supported: PE, ELF, COFF, Mach-O, Intel HEX, Raw Data). **DOS MZ is unsupported.**
- Raw-mode fallback (`-m raw -a x86 -e little -b 16`, load module after `0x3400` header strip)
  → `Input file is in unknown format!` + `[capstone2llvmir] unhandled reg`, exit 2, no output.
- Verdict: **not usable on `UNBTECH.exe`** — Ghidra (via REA) / Reko / r2 remain the 16-bit
  stack. RetDec's value here is limited to 32-bit/modern artifacts (e.g. `fileinfo` packer
  detection, CG/CFG dumps of PE/ELF helpers).

## Tool Complement Summary

| Tool | Purpose | When to Use |
|------|---------|-------------|
| **r2** | Interactive disassembly, binary investigation, string search, byte-level analysis | Reverse engineer specific bytecode, check opcodes, dump segments |
| **Reko** | Structural decompilation, C pseudocode, struct/union definitions | Understand high-level logic, data structures, control flow |
| **Spice86** | Execution trace, memory dump, C# code generation | Verify runtime behavior, get exact register/memory state |
| **Spice86 MCP (BattleTech)** | Runtime game state introspection + keyboard control via 23 `bt_*` tools | Automated testing against Godot rebuild, scripting playthroughs, combat validation, live game state queries |
| **GDB** | Debugging C# rebuild (Godot) or test binaries | Runtime debugging of the Godot rewrite |
| **Dosbox-X** | Run original game, verify behavior | Playtest original for reference |
| **Python tools** | Batch analysis, format conversion, story extraction | Bulk processing, text export, format conversion |
| **RetDec** | Fileinfo/packer detection, 32-bit decompilation (C + Python-like), CG/CFG | Modern PE/ELF artifacts only — **not** for `UNBTECH.exe` (DOS MZ unsupported, raw-16 fails) |

## Local Ollama Instance

A local Ollama server may be available on `127.0.0.1:11434` (CPU-only, no GPU). Models:
- `gemma3:1b` (815 MB) — small general-purpose model
- `qwen3:0.6b` (522 MB) — thinking model
- `qwen2.5vl:3b` (3.2 GB) — vision model for image/screenshot analysis

The server auto-unloads models after 30 minutes of inactivity. Use it when a local,
no-credit inference or vision model would help; if it is not running or not needed,
proceed without it.
