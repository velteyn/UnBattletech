# Story System — Reverse-Engineering Specification

> Canonical story-system reference (state model, BLD script arc, NPC movement).
> Consolidated from the former `TECHNICAL_ANALYSIS.md` (§17 + §17.13).
> For the narrative summary see `docs/story/story-arc.md`; full prose in `STORY_TEXT.txt`.

## 17. STORY ARC & PROGRESSION SYSTEM

The game uses a **three-layer state system** to drive the narrative. These layers work independently but interact through BLD scripts.

### 17.1 Three-Layer State Architecture

**Layer 1: Generic State Array at `D30C` (256 bytes)**
- Modified by BLD opcodes: `0xF1` (ADD_TO_STATE) and `0xF4` (SET_STATE_VALUE)
- Checked by opcodes: `0xF7` (STATE_COND_CHECK) and `0xF3` (SHOP_INTERACTION)
- Handles day-to-day state: shop inventories, visited flags, quest progress, party status
- Persists across BLD script invocations — changes in one building affect conditionals in another

**Layer 2: Story Properties (`fn1631_11AB`, segment `1631:11AB`)**
- Properties `0x1F` and `0x20` drive major story milestones
- Called from `fn1AE8_000C` (combat narrative handler) during encounter resolution
- Stores state in the per-story-slot structure `Eq_107947` (0x7D bytes each, array `aC744[]`)
- Key fields: `b0057` (citadel attack state 0→1→2), `b0055`/`b0056` (multi-step counters)

**Layer 3: BLD Flag System**
- Flag `bD450` (at `0xD450`): training complete marker. Set by `fn1CD3_0004` case `0x19` (FLAG_D450)
- Flag `bD451` (at `0xD451`): milestone marker. Set by `fn1CD3_0004` case `0x1A` (FLAG_D451)
- Checked by opcodes `0xEB` (CHECK_FLAG_EB → checks `bD451`) and `0xEC` (CHECK_FLAG_EC → checks `bD450`)

### 17.2 BLD Script Interpreter Architecture

The .BLD file system is a **four-layer interpreter**:

```
Layer 1: fn0FDC_0008 (0FDC:0008)
  Entry point. Loads BLD data by index, calls fn0FDC_1D30 to prepare buffer; if
  DS:0x141A[bld_index] != 0 calls 0800:48B7(scene,1) first (O17 Citadel etc.).

Layer 2: fn0FDC_01C0 (0FDC:01C0)
  Bytecode interpreter. Handles opcodes 0xE4-0xFF (see §17.3).
  Bytes 0x00-0x7F are literal (decrypted) text bytes — skipped by the
  interpreter loop, rendered later by fn1E56_03F5 on opcode 0xFC.
  Bytes 0x80-0xC3 enter switch but match no cases (structural markers/no-ops).

Layer 3: fn1CD3_0004 (1CD3:0004)
  Room/building interaction dispatcher. 47-case switch (cases 0x01-0x2F).
  Handles: building entry/exit, shop buy/sell, combat, healing, flags, party.

Layer 4: fn1E56_03F5 (1E56:03F5)
  Text renderer. Formats literal (decrypted) text with word-wrapping, margins.
  Control codes: 0x0D newline/flush; 0x02/0x06 flush then next byte→bg/fg;
  0x09 flush then next byte→cursorX; 0x13 pad-to-column; 0x20 word wrap; bit7 mask+stop.
```

### 17.3 BLD Opcode Dispatch (fn0FDC_01C0)

Opcodes 0xE4-0xFF are handled in a switch at `UNBTECH_0FDC.c:197-535`:

| Opcode | Reko Case | Name | Operand | Description |
|--------|-----------|------|---------|-------------|
| `0xE4` | `~0x1B` | PLAY_SOUND | 1 byte | Read byte, call `fn0800_19BF(id)` (sound sequencer; not char) |
| `0xE5` | `~0x1A` | ADD_CREDITS | 2 bytes LE | Add signed value to `tD370` (C-Bills) |
| `0xE6` | `~0x19` | SET_CURSOR_XY | 4 bytes LE | Set cursor X (`A44B`) and Y (`A44D`) |
| `0xE7` | `65511` | CMP_CURSOR_X | 4 bytes (2×LE) | Compare value with `A44B`; equal → jump target else +4 |
| `0xE8` | `~0x17` | RNG_CHECK | 3 bytes (mask + LE target) | If `(RNG() & mask) != 0` jump target else +4 |
| `0xE9` | `~0x16` | CALL_ROOM_HANDLER | 1 byte | `0FDC:04CC` call `fn11B8_0D58(operand)`; M4.3a adds opt-in `BldRoomHandlerCb` host hook |
| `0xEA` | `~0x15` | COND_STATE_ACTION | 2 bytes (cond+action) | `0FDC:0494`: both bytes consumed; call `0800:48B7(cond,action)` iff `[5462]:3938==0`; M4.3a adds `BldCondActionCb` (`cond_block` gate) |
| `0xEB` | `65515` | CHECK_FLAG_EB | 2 bytes LE | If `D451 != 0` jump target, else +3 |
| `0xEC` | `65516` | CHECK_FLAG_EC | 2 bytes LE | If `D450 != 0` jump target, else +3 |
| `0xED` | `~0x12` | UNIT_CHECK_LOOP | 4 bytes (idx, thresh, LE target) | Loop 8 unit slots (stride `0x11`); match if `C618[slot·0x11+idx] ≥ thresh` (record `+4+idx`: 5→Tech, 6→Medical). Match → jump target, else continue. Thresholds ≥244 = NOP. See `formats/bld-bytecode.md` + §17.11j |
| `0xEE` | `~0x11` | SPEND_CREDITS | 2 bytes LE | Deduct from `tD370` (with zero-floor) |
| `0xEF` | `~0x10` | CHECK_CREDITS | 2 value + 2 LE target | 32-bit check `tD372:tD370`; affordable → jump, else skip target |
| `0xF0` | `~0x0F` | SET_TEXT_CURSOR | 2 bytes | Signed bytes → text cursor X (`3748`), Y (`374E`); not margins |
| `0xF1` | `~0x0E` | ADD_TO_STATE | 2 bytes | `D30C[index] += value` |
| `0xF2` | `~0x0D` | WAIT_DELAY | 0 bytes | Call `fn1F3D_086A` (50 display retraces `0006(0x32)` + `0800:2A2B` key drain; no text render/flush; C `BldLink` opt-in) |
| `0xF3` | `~0x0C` | SHOP_INTERACTION | 1 byte | Index into `D30C` state array, indirect dispatch |
| `0xF4` | `~0x0B` | SET_STATE_VALUE | 2 bytes | `D30C[index] = value` |
| `0xF5` | `~0x0A` | SHOP_DISPATCH | 1 byte | Synchronous `fn1CD3_0004(case)` call |
| `0xF6` | `~0x09` | CHECK_CONDITION | 2 bytes LE target | Yes/No prompt `fn0800_1A13(1)`; jump target on Yes else +3 |
| `0xF7` | `~0x08` | STATE_COND_CHECK | 1 idx + 2 bytes LE target | If `state[idx] != 0` jump target else +4 |
| `0xF8` | `~0x07` | JUMP_FORWARD | 2 bytes LE | Absolute jump target |
| `0xF9` | `~0x06` | JUMP_INDEXED | 1 byte | Read 1 byte menuId, calls `fn1E56_0B5E(menuId)` → returns index, reads WORD at `base + _ip + index*2` as new IP (absolute jump table) |
| `0xFA` | `~0x05` | WINDOW_FRAME | 1 byte | Call `fn1E56_0004(id)` 9-patch frame (not sprite) |
| `0xFB` | `~0x04` | WAIT_KEY | 0 bytes | Call `fn1F3D_0259` key read/display sync; no text flush |
| `0xFC` | `~0x03` | RENDER_INLINE_TEXT | NUL string | Call `fn1E56_03F5(base+ip)` then advance `ip += strlen+1` |
| `0xFD` | `~0x02` | CLEAR_WINDOW | 0 bytes | Call `fn1E56_0388` clear window/reset cursor |
| `0xFE` | `~0x01` | SELECT_WINDOW | 1 byte | Call `fn1E56_0281(id)` load descriptor/save previous |
| `0xFF` | `~0x00` | EXIT | 0 bytes | Set exit flag only; outer 0FDC:0008 calls 1CD3:0004(0x0E), then outer cleanup (`7234fbc`: window4 select/clear + window3 select + `0800:4CAC(1)`; conditional slot 0x14/D342 `135D:0004` endgame room reveal, 0AB6/D118/3248 tail OPEN); no text flush |

### 17.4 fn1CD3_0004 Case Dispatch (47 Cases, 0x01-0x2F)

**File:** `UNBTECH.reko/UNBTECH_1CD3.c` (segment `1CD3:0004`)

Called from BLD opcode `0xF5` and various game functions. All 47 cases present.

| Case | Name | Description |
|------|------|-------------|
| `0x01` | ENTER_BUILDING | 1CD3:0027: D55E[0]=0/92; static template 2965 02F0 LOCUST/036D WASP/04E4 CHAMELEON by D30E (0/1/2/>=3→WASP) into story[0]; C620/C79D=0; if scripted==0 1 RNG+UI 48B7; cursor_y=C04F/cursor_x=C3C, stream_280/27E8; 24 render passes; final UI 1732 + UI 0629(D30C[0]) (C heavy1) |
| `0x02` | SHOW_GREETING | 1CD3:0187: story slot 0 byte 0 `'L'`→Locust string; `'W'`→Wasp+tail; else→Chameleon+tail, via `03F5` (C slice B PRINT events) |
| `0x03` | EXIT_BUILDING | 1CD3:01C2: story0 byte0=FF, C620=8, cursor_x=0xC2E, cursor_y=0xC076; if D310==0 clear D4D7/D497/D457 entries with (D457&0x7E)==0x7C (C slice C) |
| `0x04` | SHOW_SHOP_ITEMS | Loop i=0..2 over contiguous `C618+i` (`C614+4+i`); signed value `b*0x7D+0x4B`; decimal `3BB6`, direct `00D5` at col `0x27-len`, row i+5, fg 0x0A/bg 0 (C slice B DRAW_TEXT) |
| `0x05` | BUY_ITEM_SINGLE (training) | 1CD3:02A5: level=C618[D314] signed, prints 491A/4EA2[level]/4EB6[D314]; level==4→4948,D315=0; price=(s16)(level*0x7D+0x4B) unsigned check; success D315=1,C618[D314]++,credits-=price,UI 1FDF; fail 4999+4F7E,D315=0 (C slice D1) |
| `0x06` | SHOW_PLAYER_ITEMS (stock) | 1CD3:037A: credits draw row1 fg 1/2; E482=0; holdings D374+4i nonzero → window fg 0F, print stock name 4E7E[i], draw holding at text_y; E482++; none→49D3 (C slice D1) |
| `0x07` | BUY_ITEM_BULK (stock) | 1CD3:0725: zero-credit guard; shared menu7 picker; blocking 1543:0CDE numeric editor (raw keys; legacy `menu_cb`/`number_cb` fallback when not blocking) qty clamped to credits; `state[0x68+4sel] += qty`, credits-=qty; draws/prints/UI 1FDF; C blocking loop path + group 76 (C slice D2) |
| `0x08` | SELL_ITEM_BULK (stock) | 1CD3:04AD/shared 04BF: E482==0 guard; menu7; holding 0 guard; blocking 0CDE qty clamp to holding; `state[0x68+4sel] -= qty`, credits+=qty; prints/UI 1FDF; C blocking loop path + group 76 (C slice D2) |
| `0x09` | REPAIR_ARMOR (armour buy) | 1CD3:09C7: idx=menu_sel[0x0E] or [0x0D] if D316; no dec; price u32 4F26[idx*4]; credits check→deduct,D317=1,UI 1FDF,UI 13DE(idx,4DDB[idx]); else silent (C slice D1) |
| `0x0A` | SHOW_CREDITS | Signed 32-bit `tD370/tD372` via `3BD2`; window fg 2 (1 if adapter 0), then digits + `DS:4C18` bytes `06 0F 2E` via `03F5` (C slice B) |
| `0x0B` | BUY_WITH_UNIT_SEL (weapon buy) | 1CD3:0A4B: sel=menu_sel[0x10], +6 if D318==6 (menu_sel[0x11]), +9 if D318==9 (menu_sel[0x12]); idx=sel-1; price u32 4F44[idx*4] (11 entries: 2,10,100,10,20,35,40,80,250,1500,1500; entry10 inferno DS:0x4F6C=0x05DC file 0x3F11C; entry11+ overlaps 4F6E OPEN); credits check→deduct,D317=1,UI 1FDF,UI 15E6(idx+1); else silent (C slice D1) |
| `0x0C` | CLOSE_ACTION (building talk) | 1CD3:0AEA→0FDC:17B9: map4602/D319 filter, D398/D399 flags (last_g=last active slot), count==0→16DE+FB wait; 170E+names+1728, menu 0x14 rows count+1, wrapped selection; sel==count Done returns with caller selection retained; special D339/last_g7/sel0/flags0→D33A/D399[0]; else D33A=0, CLEAR, D310!=0 one raw RNG&7+4E5E bump+keywait; else 172D+4E32 activity+1761+selected bldg_name+k period+keywait. Interactive wait-hold path blocks on nested key/menu (group 74 frame parity); legacy sync unchanged (C heavy2) |
| `0x0D` | EQUIPMENT_MENU (unit picker) | 1CD3:0B26: call case 0x0E; menu17_top=text_y, rows=D31A+1, sel[0x17]=0; occupied slots 0..7 print pilot name+newline into list; menu_cb(0x17); D31A=list[sel] (C slice D1) |
| `0x0E` | COUNT_UNIT_SLOTS | `1CD3:0AF2`: count occupied unit slots 1..7; writes count to `D30C[0x0E]` (`state[0x0E]`) and `bD31A` |
| `0x0F` | EQUIP_SLOT5 | 1CD3:0BFC: credits>=500 → -500, signed slot=D31A*0x11, unit +9++ (C61D), unit +0x10 OR 1 (C624), D31A=1, UI 1631:1FDF; else D31A=0 |
| `0x10` | CHECK_EQUIP_SLOT5 | Query: `bD31B = bC623[bD31A] & 0x01` (slot 5 flag) |
| `0x11` | COUNT_STORY_SLOTS | Count occupied story/mech slots (4 slots `bC724[]`, stride 0x7D). Result in `bD31C` |
| `0x12` | DISPATCH_11B8_0002 | Render via `fn11B8_0002` (viewport/tile display) |
| `0x13` | DISPATCH_11B8_080A | Render overlay via `fn11B8_080A` (building name/text) |
| `0x14` | DISPATCH_11B8_0925 | Render text overlay via `fn11B8_0925` |
| `0x15` | EQUIP_SLOT6 | 1CD3:0C5C: same guard/deduct, unit +0xA++ (C61E), unit +0x10 OR 2 (C624), D31A=1, UI 1631:1FDF; else D31A=0 |
| `0x16` | CHECK_EQUIP_SLOT6 | Query: `bD31B = bC623[bD31A] & 0x02` (slot 6 flag) |
| `0x17` | HOSPITAL_SCAN | 1CD3:0CF8: D325=0; for 8 slots occupied (C614!=FF): if (s16)C623 != (s16)(10*(s8)C615) D325=1 |
| `0x18` | HOSPITAL_HEAL | 1CD3:0D44: D326 0 free; 1..7 fee 4F6E signed; fail 4FA0/4F7E+delay+keywait+credits+=0x19 + UI1FDF; success deduct + 1431:000A (D335 cooldown, doctor max C61E, nested 17, loc8/tables, 2601 dice+1D6 rejection RNG, C623 cap, D335=3F) + UI1FDF (C hospital 0x18) |
| `0x19` | FLAG_D450 | **Set `bD450 = 1`** — training complete marker |
| `0x1A` | FLAG_D451 | **Set `bD451 = 1`** — milestone marker |
| `0x1B` | GOTO_2E_SHARED | Shared path with case 0x2E |
| `0x1C` | CLEAR_ALL_SLOTS | Clear 4 story/mech slots: save `bC724[n]` to temp, set to 0xFF, reset `bC620[n]=8` |
| `0x1D` | COUNT_UPPERCASE | Count story slots with IDs in 'A'-'Z' range (0x41-0x5A). Result in `bD31C` |
| `0x1E` | DISPATCH_11B8_104E | 1CD3:0ED2→11B8:104E: emits UI request BLD_UI_11B8_104E arg0; verified prefix+generation body (cursor 0x0A69/0x805E, record1 D456++, COMMANDO template 2965:467, first D452==FF else slot4, D452/D55E writes, 24-slot clear, RNG 3 base + per-unit 6&1 + 19DD + 1%8, tail 183B:000A(0xFFFF) later implemented M4.2a `2a8b323` conditional rules/host callback; full driver HARNESS); roster W1 capacity/active split landed `2722d41` (cap 16/8/24, active 8/4/4); prefix+generation implemented `1b08411` (tail `183B:000A(0xFFFF)` later implemented M4.2a `2a8b323`, no fitted draws) |
| `0x1F` | READ_SLOT_FLAG | Copy `bC620[1][bD31A]` → `bD32B` |
| `0x20` | COMPLEX_EQUIP (armour repair) | 1CD3:0EF3: sel=D31A, type=C621-1, cur=C622, max=4DDC[idx]; max==cur→4C1C+keywait; diff/cost from 4F3E, nested 0x0A, yesno(1); per-point repair loop credits>=c; tails done/patched/good-new+keywait (C slice D2) |
| `0x21` | DISPATCH_0FDC_1C9B (room push) | 0FDC:1C9B: backup story[0]→3780, story[0]=LOCUST template file 0x2B570; slots1..7 +0xC=3 all 8, unit_backup[3FE9] byte0, byte0=FF (slot0 untouched); E48E=1 (C room push, no RNG) |
| `0x22` | DISPATCH_0FDC_1A26 (room pop) | 0FDC:1A26: save +0x79/+0x7A slots0..3; CLEAR; PRINT 17A5; 1467:0B98 party menu (candidates D324-filtered, menu 0x17, cur_story list[sel]); backup story0, story0=story[cur], byte0=stored[cur]; unit tail; C79D=0,C79E=FF; E48E=0 (C room pop; 0B98 pilot + "'s " + mech formatter implemented 2026-12-27l, including D324 stored-char reconstruction) |
| `0x23` | ARENA/ROOM combat setup | 1CD3:1062: P1 prefix (D55E/C620/C79D, 48B7 1 RNG, cursor 0A2B/8057, stream 0x2A0/0x27E8, 1732, 137F 1 RNG&3, 0629(8), marker clear); D334 gate; D32F==0 normal→1441 draws 0/5/10/7 + bld_room_restore + cursor A39/805D; D32F!=0 escape→unit backup/story matrix/104E(0x89)/3x3 grid→2DA8 state subset (v==0x0E→0x21/D346=1, [014C]==0 8 draws pos_rec/pos_save/397C/40AA)/1DA8/0C72/stored-79-7A=FF/C620=8; E48E=0 (C arena 0x23 `cb0b264`; outer cleanup landed `7234fbc`; 0629(8)/0D49 landed M4.1 `e03ac64`; 104E tail landed M4.2a `2a8b323` (conditional rules/host callback; live arena fixture HARNESS)) |
| `0x24` | READ_UNIT_SLOT (pilot name) | `D331` (`state[0x25]`)×0x11 signed → unit record byte0 pilot id → `DS:0x1CA` table (0..10 names) via `03F5`; 11..51/out-of-range OPEN |
| `0x25` | CLEAR_UNIT_SLOT | Clear `w014A=0`, set `bC614[0]=0xFF` (empty first slot) |
| `0x26` | READ_D456 (pilot name) | Read `D456` (`BldState.unit_id_counter`), same `DS:0x1CA` pilot-name table via `03F5`; 11..51/out-of-range OPEN |
| `0x27` | TRIGGER_ACTION | 1CD3:13E6: `1467:0002` arg1 (M4.2a exact): resets `C620=8`, story `+0x79/+0x7A=FF`; arg0 rebuilds `C620`; both stage menu 0x17 top=`text_y`, rows=occupied+1, then `text_y=0x0A` |
| `0x28` | DISPATCH_11B8_152F | Call `fn11B8_152F`, optionally set `bD334=1` |
| `0x29` | COMBAT_HEAL (equip/HP clamp) | 1CD3:140D: D31A!=0→loop i=0..n 15E6 swap (draws=n); else CLEAR+4D8A+weapon+4DA4+yesno(1) Yes→C61F=0x0D; heal loop occupied one raw RNG, cap=(s16)(s8)C615*((draw&1)+6), if hp>cap C623=(u8)cap (downward 8-bit clamp; C heavy1) |
| `0x2A` | SAVE_POSITIONS | 1CD3:1515: 8× saves cursor_x/y to pos_save_x/y (4024/4056) and pos_rec[i].x/y (D390/D392), b9=i, b8=0x77; single cursor_y++ after loop. C slice C |
| `0x2B` | RESTORE_POSITIONS | 1CD3:157E entry0: x/y/w4/w6 from [56CA]/[56CC] source words -> pos_save_x/y[0]+pos_rec[0], b8=0x70, b9=0xFF; source table identities OPEN. C slice C |
| `0x2C` | DISPATCH_11B8_1762 | Ammo-purchase screen via `fn11B8_1762` (M4.2a): clears/prints "Buy ammo for:", 1467:0B98 party menu (candidate story names + menu 0x17), story `+0x33..+0x55` ids `0x10..0x20`, process `0x18`/`>=0x1A`, capacity `C78F-C74B`, qty `1543:0CDE`, per-round price `DS:0x2046+id` (effective `0x2060`: `0A 0F 19 1E 1E 3C 50`), full/over-capacity/out-of-money/damaged key waits, UI 1FDF per round; no RNG. Blocking interactive path 2026-12-27k (group 77): menu17/quantity/key-wait stages resumed by loop; legacy sync path unchanged. Damaged bit-7 raws 0x90..0xA0 skip name/price via signed 19B2 `jl`; explicit C <=0x20 bounds guard/test 2026-12-28b. |
| `0x2D` | COMBAT_ENCOUNTER (renderer transition) | 1CD3:15DD: w4fbc 0 then 1 around UI request BLD_UI_1CD3_2D arg0 (renderer/sound/wait chain OPEN); 0 RNG/no story-unit writes (C heavy2) |
| `0x2E` | RESTORE_SLOTS | Restore 4 story slots from temporary backup, update `bD55E`, call `fn1467_0002` |
| `0x2F` | DECREMENT_STATE | If `bC623 > 5`, decrement by 4 |

### 17.5 fn1631_11AB Story Property Handler (segment `1631:11AB`)

**File:** `UNBTECH.reko/UNBTECH_1631.c:1019-1317`

Called with `wArg04` (story slot index) and `wArg06` (property ID, 0x1C-0x23).

**Property byte = the struct byte at offset `wArg06`** (`struct[slot] + prop`); bit 7 (`0x80`) is set
when the property is first armed. Re-verified against the decompilation 2026-09-28 (roadmap B4).

**Property → field map** (the "t0024"/"t0025" fields are the per-slot skill/inventory arrays at struct
offsets `0x24`/`0x25`; the sub-base selects the item/skill sub-array):

| Prop | Field | Sub-base | Note |
|------|-------|----------|------|
| `0x1C` | `0x24` (`t0024`) | `0x33` | nibble mgmt (`& 0xF0`) |
| `0x1D` | — | `0x3A` | |
| `0x1E` | `0x24` (`t0024`) | `0x4F` | nibble mgmt (`& 0x0F`) |
| `0x1F` | — | — | **story flags** (see below) |
| `0x20` | — | — | **multi-step counters** (see below) |
| `0x21` | `0x25` (`t0025`) | `0x41` | nibble mgmt (`& 0xF0`) |
| `0x22` | — | `0x48` | |
| `0x23` | `0x25` (`t0025`) | `0x51` | nibble mgmt (`& 0x0F`) |

**Common budget/crit loop (M4.4a `ecf56a3`):**
- 2D6 roll: budget = 1, or `((roll - 8) >> 1) + 1` when roll ≥ 8. The handler is a
  **budget-spending loop** (`0x129E↔0x12A7`) that re-dispatches while budget ≠ 0 — not a
  single subcode pass per call.
- If `DS:2E38 != 0 && budget != 0`: prints `DS:0x315E` *"\rCritical!"* and sets
  `[55B4]:4586=1`.
- Entry byte `story[prop] == 0` → overkill: budget=0, marks the crit-band bytes
  (`DS:0x318A` start `{33,3A,4F,55,53,41,48,51}`, `DS:0x3192` len
  `{7,7,2,1,2,7,7,2}`) with bit7, and clears actuator nibbles at `+0x24/+0x25`
  (`DS:0x316A/3172/317A/3182` lo/hi test/clear tables).

**Property 0x1F (Citadel Attack):**
- Subcode from `fn0800_19F3` (RNG-based):
  - `1` / `6`: checks `b0058` (record `+0x78`); if nonzero → set `0xFF` (latch/one-shot marker)
  - `2` / `5`: increments `b0057` (record `+0x77`) up to cap 2 (citadel attack state)
  - `3`: **clears record byte `+0x1F`** (not `0xC79B`) and sets `wE484 = 1`
  - `4`: `fn1631_163E(+0x55, 1)` — marks one byte in the band around `+0x55`

**Property 0x20 (Multi-Step Counter):**
- Calls `fn0800_19F3` twice (r1, r2):
  - `r1 > 3` → `fn1631_163E(+0x53, 2)` (counter/sequence operation)
  - else `r2 ≤ 3` → increments **`b0056`** (record `+0x76`) up to cap 2; at cap clears
    `b0000` and sets `wE484 = 1`
  - else (`r2 > 3`) → increments **`b0055`** (record `+0x75`) up to cap 3; at cap clears
    `b0000` and sets `wE484 = 1`
- **`1631:163E`** starts at `RNG & 3` **without reducing modulo the span** (can read past the
  band inside the record), marks the first unprotected nonzero byte with `0x80`, returns 0/1.
- Earlier §17.5 labels had `b0055`/`b0056` swapped, sub 3 clearing `0xC79B`, sub 4 "counter"
  without `+0x55`, and omitted the budget loop/formula — corrected M4.4a.

### 17.6 Complete Story Arc: Phase by Phase

#### Phase 1: New Game Init
- **Call**: `fn0800_4DC7` (direct code path — **not** `fn1CD3_0004` case `0x23`;
  the old attribution was wrong: case `0x23` is arena/room combat setup,
  `1CD3:1062`. No F5 case performs new-game init.)
- **Code**: `0800:4DC7` (file `0x81C7`; **not** `1CD3`; corrected 2026-12-22)
- Clears state: `D452..D455=FF`; story slots 0..7 byte0=FF; unit records 1..7 byte0=FF;
  `C614[0]=0`, `C620[0]=8`, `D30C..D36F=0`, credits 20, holdings 0, `D456=1`; exact
  vector in `docs/combat-system.md` §20.3f. It does **not** load story/mech templates or
  populate story slots; unit0 (`C614[0]=0`) is active and 051B projects it into the world.
- **Cursor:** `A44B=0x0C45`, `A44D=0xC019` → MAP1 tile `(34,12)`, directly in front of
  (one tile south of) the **Citadel** entrance slot 1 `(34,10)` — the House Steiner
  citadel where `CITADEL.BLD` offers `Request to see Katrina` (the remembered "palace");
  5 Up word-steps trigger `Will you enter the Citadel?`. The **Training Center** is a
  separate building, slot 0 at `(23,57)`. **Visual (corrected 2026-12-27):** fresh party
  slot 0 uses `409E[0]+D562[0] = 409A[4]+D55E[4] = 0x10+0x96 = 0xA6` (8×8 on-foot figure,
  drawn at (208,96)); the map is the exact city/palace frame from `104E→2DA8(4,1)→1886→1314`
  and SDL presents it through the resident `2FE8:0` palette fold (`DE4150AE/89554320/96CB3402`,
  maps 64000/64000 to live 11:55 planes/`map_mcp.png`). (Corrected: old `0x0C3C/0xC04F` values are
  `1CD3:0027` building-entry staging, not new-game init.)
- `b0057 = 0` (training mode) is the documented cold-boot BSS premise; `4DC7` itself
  writes only byte0=FF of each story slot, so it does not initialize `b0057` on a restart.
- `bD330 = 0` (mask value only — training has no random encounters because the
  main-loop encounter roll never runs there (own loop, `D323` frozen) and pristine
  `bD310` = `D30C[4]` invasion flag is 0, NOT because of the mask: `RNG & 0 == 0`
  always matches, so a zero mask would mean an encounter every frame — live-confirmed
  2026-12-15; M3.1 `5ff15cd` verified the exact gate draw-unconditional →
  `RNG & (s16)D330 == 0 && D310 != 0 && D346 == 0`)

#### Phase 2: Training (TRAINING.BLD / MAP1)
- Player starts on the MAP1 exterior and walks to the Training Center entrance tile
  (slot 0 at `(23,57)`, X `0x0C2E`, Y `0xC072`); with the corrected city map the old
  straight 23L+89D line blocks at prop 0x79, so reach it by the verified detour route
  (ends 0C2D/C072, one Right triggers slot 0). On the step into the walkable trigger
  tile: `[D55C]=1`, prompt `Will you enter the Training Center?` Yes/No (`Y/Enter` or
  `N`); **Yes** calls `fn0FDC_0008(0)` (TRAINING.BLD). It is never auto-entered and
  SPACE does not enter the building by itself. C slice 1A (`2bb1041`) implements this
  exact MAP1 new-game state/cursor/dither/runtime seeding; slice 1B (`737b084`) adds the
  quiz and TRAINING opening (O15.ANM title presentation, startup prompts, world-map
  viewport still OPEN).
- Entering TRAINING with `index 0`, `D320==0` and `(3938|458C)==0` first runs the written
  anatomy quiz `1467:08A8` (3 dedup'd `RNG%10` questions, menu `0x25`); in this cracked
  working EXE (`0x104DE=0xEB`) any answer passes, while the C default models the pristine
  original (`--quiz-cracked` selects the patched semantics); pristine wrong answers set
  `D320=0xFF` (255 active-spin cooldown; idle active spin = 11 vertical retraces ≈ 40 s,
corrected 2026-12-27g from the old 3.6 s/255-retrace figure) and abort entry; re-entry during the
  cooldown shows *"We haven't prepared the training course…"*. Then `TRAINING.BLD` starts
  at `_ip=0` with window 6 greeting.
- 8 training missions via dialogue choices and combat encounters:
  1. Familiarization — basic movement
  2. Rubble pickup — object interaction
  3. Weapons practice — target shooting
  4. Reactionary combat — enemy response
  5. Remote-controlled Locust duel
  6. Multi-Mech engagement
  7. Assessment — instructor evaluation
  8. **Final exam** — full combat scenario
- Each completion modifies state array at `D30C` via opcodes `0xF1`/`0xF4`
- **Training completion**: BLD script calls `0xF5` with dispatch → `fn1CD3_0004` case `0x19` (FLAG_D450) → sets `bD450 = 1`
- Rick Atlas event in LOUNGE.BLD gives Jason the mysterious device

#### Phase 3: Citadel Attack (triggered from TRAINING.BLD)
- After `bD450 = 1`, the TRAINING.BLD script transitions from training to attack narrative
- At TRAINING.BLD offset ~6018: opcode `0xF5` with operand `0xC3` (195) dispatches to `fn1CD3_0004(195)`
- The "kill-you line" at segment `3EDB:32F0`: *"They're trying to actually kill you! This is no training mission!"*
- During the encounter: `fn1AE8_000C` (combat narrative) calls `fn1631_11AB` with **property 0x1F**
- `b0057` incremented from 0→1→2 through successive property 0x1F subcode 2/5 calls
- **Side effects**:
  - **Map-number / MAP11 transition (M4.3c `aa0e07d`; closed M4.4a `ecf56a3`):** map-number
    byte `[53D0]:0x00FC` is 1 at new game (`0800:5094`) and on load (`0800:3383`), becomes
    `0x0B` when `D310 != 0` (`0800:341B`); raid calls **explicit `2DA8(0x0B,4)`** and writes
    `[5604]:0xFC=0x0B` (`183B:0FC0`). **Exhaustive scan: `[53D0]:0xFC/+0x64` and `[5604]:0xFC`
    are write-only — no reader exists in the EXE** (10 `[53D0]` refs use only +0x30/+0x64/+0xFC;
    3 `[5604]` refs). MAP1→MAP11 is the explicit `2DA8` argument plus the **different MAP11
    MTP** (building 0 "Barracks" vs "Training Center", slot map `0x13…` vs `0x00…`, X/Y except
    slot0 zero). No runtime tile-property table writer exists. `2DA8` sets `[0150]=0x55,D346=0`
    (`n==0x0E`→0x21/1); first `n==0x0B` loads `DESTRUCT.ICN` (`DS:0x5AE`), `w4FBC=1`, latch
    `3988=1`; any non-0x0B with latch calls `0800:4621` restoring `BTTLTECH.ICN` (`DS:0xA9A`)
    and clears 3988; **M4.4b1 correction:** MTP read always runs for every n (old "skipped n=1,0xB,≥0xE" wrong); only trailing `28CC(2)` is conditional on n==1||n==0xB||signed n>=0xE. Full `2DA8` graphics body/3×3 map-number block/`[014C]` gate landed M4.4b1 `743530c`.
  - `bD330` set to `0x1F` (encounter probability 1/32 per frame — world becomes dangerous)
  - `bD310` = `D30C[4]` invasion flag set by `0FDC:0629` grading when `[3772]` armed;
    gates the world encounter roll and allowance/economy (enabled at invasion)
  - Story state penalty `+2` to-hit modifier activated in combat (checked at `C79B`)

#### Phase 4: Post-Attack Free-Roam (World Map)
- Player now on the world map (MAP15, 32×24 tile grid)
- Encounter check runs **every frame**: `RNG & 0x1F == 0` → `fn183B_000A`
- Walking triggers random encounters irrespective of terrain (flat 1/32 probability)
- City tiles on map are gated by plot: most are locked during training, unlocked after attack
- SPACE at a city tile → action menu at segment `0D27:0044`:
  - Option 1: Enter building → `fn0FDC_0008(bld_index)`
  - Option 2: Leave city
  - Option 3: Fight → combat encounter (`w4FBA` is boot-constant adapter index, NOT set here — actual fight trigger flag unverified, see `world-map.md` action menu)
  - Option 4: Rest

#### Phase 5: Building/Script Trigger Map

**Decoded (2026-09-28) — see [`../formats/map-bld-triggers.md`](../formats/map-bld-triggers.md).**
Each local-map building is tied to a BLD file. The chain is:

1. **Building positions**: word tables `[0x53CA]:0x4564` = X and `[0x53CC]:17814` = Y (live: segment
   `0x2A0F`), packed as the map cursor — `tile = (word & 0x7F) >> 1`.
2. **Slot → building index**: standing on a building's tile triggers the Yes/No prompt
   `fn0800_1A13(1)` ("Will you enter the <name>?"); on **Yes** `fn0FDC_0008(slot)` maps the slot via
   the 16-byte table at **`[0x5460]:0x4602`** (= segment `0x2A0F`) to a **building index**.
3. **Index → BLD**: the MTP header's per-map **building-name list** names the BLD.

*(The earlier note that this was keyed off the tile-property table `0x32C6` was wrong — `0x32C6` is
terrain/passability; the trigger uses the building-position tables above.)*

| Map | BLD File | Trigger | Story Purpose |
|-----|----------|---------|---------------|
| MAP1/11 | TRAINING | Default start + post-attack | Training missions + citadel attack |
| MAP1/11 | CITADEL | `b0057 ≥ 1` | Post-attack citadel exploration |
| MAP2 | BARRACKS | At barracks tile | Recruit NPCs, interact with cadets |
| MAP2 | BARRACK2 | At secondary barracks | Additional soldier interactions |
| MAP2 | LOUNGE | At lounge tile | Rick gives device, mentions Starport |
| start map (+ other cities) | COMSTAR | Entrance tile `(51,10)` on start map — road east (y=12), then north | Banking, stock market (DefHes, NasDiv, BakPhar) |
| MAP2 | PARTY | At party house | Rex rescues Jason, gives Jeremiah's box |
| MAP2 | MAYOR | At mayor's house | Read newspaper, view holodisk, escape mayor |
| MAP2 | JAIL | At jail, if state[?] ≥ threshold | Rescue agent, acquire Stinger from impound |
| MAP2 | WEAPON/WEAPON2 | At weapon shop | Buy infantry weapons (Kuritan collaborator) |
| MAP2 | ARMOR | At armor shop | Buy armor (FlakVest, FlakSuit, etc.) |
| MAP2 | CLOTHES | At clothes shop | Buy civilian clothes |
| MAP2 | HOSPITAL | At hospital | Healing services |
| MAP2 | GARAGE | At garage | Vehicle services |
| MAP2 | REPAIR | At repair center | Recruit tech, modify Mechs |
| MAP2 | ARENA | At arena | Mech combat arena |
| MAP2 | ENTRANCE | At city entrance | Story transition point |
| MAP2 | THEATER | At theater | Entertainment/plot |
| MAP3-10 | FINDIT | At specific world map tile | Search for cache clues |
| MAP14 (Cave) | HUT | At Tellhim's hut location | Face holographic tests, repair holodisk |
| MAP14 (Cave) | FROB | At puzzle entrance | Tellhim's gauntlet: answer questions about Jeremiah |
| MAP14 (Cave) | INSTRUCT | At cache entrance | Jeremiah's color-coded lock instructions |
| MAP14 (Cave) | VIEWDISK | At cache interior | Play Jeremiah's holodisk message |
| Endgame | WINSCENE | At cache completion | Hyperpulse Generator → Katrina → Crescent Hawks |
| Endgame | ENDMECH | At ending | Endgame image and credits |

#### Phase 6: Story Property 0x20 Multi-Step Counter
- After citadel attack, property `0x20` triggers during encounters to track multi-step progress:
  - `r1 > 3` → `1631:163E(+0x53, 2)` (counter/sequence operation)
  - else `r2 ≤ 3` → `b0056` incremented (cap 2); `r2 > 3` → `b0055` incremented (cap 3)
- When the active counter reaches cap: `b0000` cleared, `wE484 = 1` signals story action complete
- This gates which conditional branches unlock in BLD scripts:
  - BLD scripts check state array values via opcode `0xF7` (STATE_COND_CHECK)
  - Server room access, jailbreak readiness, cache location clues

#### Phase 7: Endgame
- Cache entry requires: holodisk repaired (HUT.BLD) + password learned (HUT sets `D30C[0x36]`, tested once at ENTRANCE.BLD stream `0x239`: `F7 36 → 0x02BA` success render) + three code flags `D30C[0x30/0x31/0x32]` (FROB quiz + VIEWDISK `F4 32 01`) + cache location known (FINDIT.BLD). Verified at the decrypted-byte level 2026-10-13 (the old wording credited the password to FROB — the door-tested flag is HUT's `0x36`; FROB owns the `0x30/0x31` quiz flags). `D30C[0x35]` (set alongside `0x36` in HUT) has **no `F7 35` consumer in any BLD** — orphan flag, purpose open.
- INSTRUCT.BLD at cave entrance: color-coded lock puzzle (Jeremiah's note) — pure dialogue (`F2/FB/FD/FF` only), no checks; the R/B/Y/no-reuse rules are narrative, the mechanism is the flags above.
- Inside cache: VIEWDISK.BLD shows Jeremiah's holodisk message
- WINSCENE.BLD (type `c0 da`): activates Hyperpulse Generator → signals Katrina Steiner
- DropShip arrives, Katrina offers commission as Lyran Lieutenant
- Jason declines to search for his father
- The Crescent Hawks are formed as an independent unit
- ENDMECH.CMP renders the endgame image: *"Press any key to end the game"*

- Inside cache: VIEWDISK.BLD shows Jeremiah's holodisk message
#### Cache interior & Map Room (S12 — closed 2026-11-05, static; BLD + EXE strings + Reko)

All cache-interior mechanics live in segment-`135D` position handlers (called
from `fn0800_1C12`), driven by EXE strings at file `0x3C2FD–0x3C60A`
(`DS:0x2068–0x2457`, base file `0x3A1B0`) — no BLD opcodes involved (INSTRUCT
is pure text; the "7 touch-panels" are floor tiles, and the planet names
appear **nowhere** in the binary — the check is tile indices, the manual's
page 14 is the key, i.e. the copy protection is structural):

- **Terminals (33 = 11 doors × 3 colors)** — `fn135D_03AA` (from `0800:1C12`):
  scans 33 slot entries, position-matches cursor against tables `[0x21F0]`
  (x) / `[0x21CE]+3` (y); per-terminal color+number prompt assembled as
  `0x2187` (*"Security Terminal."*) + far-ptr color name (`[0x2234]` table:
  RED/BLUE/YELLOW) + `0x21B2`/`number`/`0x21B9`
  (*"Do you want to imprint [color] code [N] on your code key?"*); Yes
  (`0800:1A13`) imprints into the key-card triple `D347/D348/D349`
  (one per color — matches INSTRUCT's one-code-per-color rule); used
  terminals refuse with `0x215D` (*"You've already used this terminal's
  code."*, flag `[0x45DE]`).
- **Power** — `fn135D_02D2`: the `(0x4E, 0x0C–0x11)` switch sets `D34C=1`
  (*"You have turned on the power to the Hyperpulse Generator."* `0x2113`).
- **Doors** — `fn135D_0AB6`: 12 position entries (WT says eleven — door index
  `0x0B` is skipped in-code; discrepancy noted, not resolved), tables
  `[0x2486]`(y)/`[0x247A]`(x)/`[0x2492/9E/AA]`(−1 triples); compares the
  key-card `D347/D348/D349` per color, printing `Incorrect RED/BLUE/YELLOW`
  (`0x242C/0x2441/0x2457`) for each wrong one, else the door opens.
- **Map-room descent** — `fn135D_055A` at `(0x48,0x38)`: `0x22E8`
  (*"You peer down the hole…"*) + `0x2328` (*"You climb down the ladder…"*)
  (or `0x22C7` *"You already have the WHITE code."* if `D34A==1`), cursor
  teleport, ICN/MTP swap (`1F3D:063B/049Dh`, `w4FBC=1` narrow), floor-tile
  save (`0x101D→0x4614`, `0x300` entries), `D34E=1`, panel-state init
  (`[0x664]`, 12 bytes `0x90–0x9B`); ladder-up restore in `fn135D_079C`
  (`0x2367`, `D34E=0`). `(0x7C,0x04)` loads BLD `0x18` + `D34D=1`.
- **Touch-panels** — `fn135D_0913` (from `0800:1CF1`): bumping a floor tile
  flips its low bit (`inc; xor 1; dec`) + blip (`0800:19BF(0x0F)`).
- **7-check** — `fn135D_0980` (from `0800:1D07`) over the 7-WORD table
  `[0x241E]`: success → `0x23B2` (*"Password accepted. WHITE code
  installed. You can trigger the HyperPulse Generator now."*) + **`D34A=1`
  (the WHITE code)**; fail → `0x2409` (*"Incorrect password."*) + tile-reset
  loop. **Polarity reading flagged VERIFY-live**: as-read, loop 1 fails on
  any SET bit among the 7 (i.e. all-7-clear passes), which contradicts WT's
  "turn on the seven" — table contents + floor init bits unknown statically;
  recipe: set panels per manual, dump floor bits + outcome.
- **West-wall computer** — `fn135D_04AB`: `D34C==0` → `0x2240` (*"power…
  turned off"*); `D34A!=1` → `0x2275` (*"Incorrect WHITE code."*);
  `D34D==0` → `0x228B` (*"want to radio Katrina, but you haven't found the
  cache"*); else loads **BLD `0x19`** (transmitter chain → Katrina →
  WINSCENE) + flags. BLD `0x18`/`0x19` file identities OPEN (live: watch
  which BLD loads at the map-room/west-computer).
- WINSCENE.BLD (type `c0 da`): activates Hyperpulse Generator → signals Katrina Steiner
- DropShip arrives, Katrina offers commission as Lyran Lieutenant
- Jason declines to search for his father
- The Crescent Hawks are formed as an independent unit
- ENDMECH.CMP renders the endgame image: *"Press any key to end the game"*

### 17.7 Story State Data Structure (Eq_107947)

Per-story-slot structure at `aC744[]` (stride 0x7D = 125 bytes), segment pointed by `DS:0x558E`:

| Offset | Field | Purpose |
|--------|-------|---------|
| `0x00` | `b0000` | Generic per-story status byte (cleared by property 0x20 completion) |
| `0x04`-`0x05` | `b0004`/`b0005` | Nibble-packed flag fields for inventory/equipment |
| `0x06` | `b0006` | Timing/counter nibble |
| `0x24` | Skill property byte | Skill tracking (popcount of low 3 bits → 0-3) |
| `0x25` | Skill property byte | Skill tracking (popcount of low 3 bits → 0-3) |
| `0x33`-`0x55` | Target preference table | Encoded AI target preferences |
| `0x55` | `b0055` | Property 0x20 counter for `r2 > 3` path (record `+0x75`, capped at 3) |
| `0x56` | `b0056` | Property 0x20 counter for `r2 ≤ 3` path (record `+0x76`, capped at 2) |
| `0x57` | `b0057` | Story state byte: 0=Training, 1=Citadel Attacked, 2=Post-Attack |
| `0x58` | `b0058` | One-shot latch/marker for property 0x1F |

### 17.8 How the Map-Event System Drives the Story

The game is NOT driven by a linear script or trigger table. The story is **emergent** from:

1. **World map state controls availability**: `bD330` (encounter probability), `bD310` (`D30C[4]` invasion flag; old "world map active" label corrected M3.1 `5ff15cd`), `bD346` (star map mode) gate the encounter roll
2. **Citadel attack state gates the world**: `b0057 = 0` means training mode (locked city tiles, no encounters); `b0057 ≥ 1` opens the world
3. **BLD scripts contain their own logic**: Each building's script has conditionals (`0xEB`/`0xEC`/`0xF7`) that check flags and state array values, producing different dialogue/outcomes based on story progress
4. **State array persists across visits**: Modifications through `0xF1`/`0xF4` in one building affect condition checks in another — creating the illusion of a persistent world
5. **Combat encounters advance plot**: `fn1AE8_000C` during combat calls `fn1631_11AB` for story property updates, tying narrative progression to combat resolution

### 17.9 The citadel attack chain in detail (TRAINING.BLD offset ~5900-6200)

At the point of attack in TRAINING.BLD:
```
[... training complete ...]
→ Third-person narrative: "Kuritan Mechs have made a lightning raid on Pacifica"
→ "They have destroyed the citadel"
→ opcode 0xF5 operand 0xC3: dispatches combat encounter (the Jenner attack)
→ "One of the Kuritan Jenner tries to crush you in your Mech's cockpit"
→ "but you barely escape before the deadly blow can cut you down"
→ Third-person: "You manage to hide in the trees"
→ "Some of the remnant of the Lyran Guard engage the Mechs"
→ Third-person: "Your comrades are wiped out"
→ opcode 0xF5: SHOP_DISPATCH to case handler → triggers property 0x1F → b0057++
→ Encounter probability enabled globally
```

> **Animation note (C11b):** the *"Jenner tries to crush you in your cockpit"* beat is shown as an
> **`O*.ANM` animation** (a mech **stomping** a downed pilot) in the left panel. It plays through the
> BLD/location-graphics ANM path (`fn135D`), which is why it appears when the training-center encounter
> ends (the player escaping the wreck) and why the combat code has no direct xref. ANMs are a **generic
> animation resource** reused across story and combat contexts — this is just one example. See
> [`../combat-system.md`](../combat-system.md) §28.1.

### 17.10 Mech/Unit Inventory System

The game uses a **two-tier architecture** for tracking the player's owned units (Mechs and infantry): story slots represent characters, and unit slots represent the actual combat units those characters pilot/operate.

#### Architecture Overview

```
Story Slots (aC724, 4×125 bytes)         Unit Slots (aC614, 8×17 bytes)
┌──────────────────────┐                ┌──────────────────────┐
│ Slot 0: Jason        │───b0079───────►│ Slot 0: Primary Mech │
│       b0079 = prim.  │                │  b0000 = type ID     │
│       b007A = sec.   │───b007A───────►│ Slot 4: Secondary    │
├──────────────────────┤                ├──────────────────────┤
│ Slot 1: Rex          │───b0079───────►│ Slot 1: Primary Mech │
│       b0079 = prim.  │                │  b0000 = type ID     │
│       b007A = sec.   │───b007A───────►│ Slot 5: Secondary    │
├──────────────────────┤                ├──────────────────────┤
│ Slot 2: Character 2  │───b0079───────►│ Slot 2: Primary Mech │
│       b0079 = prim.  │                │                       │
│       b007A = sec.   │───b007A───────►│ Slot 6: Secondary    │
├──────────────────────┤                ├──────────────────────┤
│ Slot 3: Character 3  │───b0079───────►│ Slot 3: Primary Mech │
│       b0079 = prim.  │                │                       │
│       b007A = sec.   │───b007A───────►│ Slot 7: Secondary    │
└──────────────────────┘                └──────────────────────┘

Mech Data (125 bytes each, in story slot array at segment 0x3092)
┌────────────────────────────────────────────────────┐
│ Story slots 0-3 (player) → combat units 0-3        │
│  Ammo at C74B + id×125 (= C724 + id×125 + 0x27)    │
├────────────────────────────────────────────────────┤
│ Story slots 4-7 (enemy templates) → combat 12-15    │
│  Ammo at C363 + id×125 (= C724 + (id-8)×125 + 0x27)│
├────────────────────────────────────────────────────┤
│ Enemies 4-11 use burst counter at C5D4 + id×17      │
│ (not full mech structs)                              │
└────────────────────────────────────────────────────┘
```

#### Data Structures

**Story Slot (`aC724[]`, 4 entries, stride 125/0x7D)**

Segment structure reference: `Eq_49571` (UNBTECH.h:54256), `Eq_107547` (UNBTECH.h:685747)

| Offset | Field | Purpose |
|--------|-------|---------|
| `+0x00` | `b0000` | Occupancy (`0xFF` = empty, no character in slot) |
| `+0x1F` | `b001F` | Story state / property gate |
| `+0x20` | `b0020` | Story state / property gate |
| `+0x24` | `b0024` | Actuator byte (kick TN popcount helper `0FAE:1B44`; not pilot weapon skill — pilot skill subtraction uses C614 unit record byte `[4+weapon skill class]`) |
| `+0x25` | `b0025` | Actuator byte (same; kick popcount helper) |
| `+0x69` | `b0069` | Upper nibble comparison target for `b0024` |
| `+0x6A` | `b006A` | Upper nibble comparison target for `b0025` |
| `+0x75` | `b0075` | Encounter/combat state for character |
| `+0x76` | `b0076` | Encounter/combat state for character |
| **`+0x79`** | **`b0079`** | **Primary unit slot index** (`0xFF` = unassigned) |
| **`+0x7A`** | **`b007A`** | **Secondary unit slot index** (`0xFF` = unassigned) |

Fields `+0x79` and `+0x7A` link the story character to the unit slots they own. Each character can own up to **two** units — a primary (used in combat lance) and a secondary (garage/backup).

**Unit Slot (`aC614[]`, 8 entries, stride 17/0x11)**

Segment structure reference: `Eq_107577` (UNBTECH.h:685781), `Eq_106563` (UNBTECH.h:684673)

| Offset | Field | Purpose |
|--------|-------|---------|
| **`+0x00`** | **`b0000`** | **Unit type ID** (`0xFF` = empty slot). Determines mech/infantry template |
| `+0x01` | `b0001` | Generated attribute (from `fn0800_19DD`) |
| `+0x08` | `b0008` | Derived attribute (`= b0001 * 10`, modified if slot ≥ 4) |
| `+0x09` | `b0009` | Another generated attribute |
| **`+0x0C`** | **`b000C`** | **Linked story slot index** (`0x08` = unassigned). Back-reference to owner |
| `+0x0D` | `b000D` | Supplementary attribute |
| `+0x0E` | `b000E` | Supplementary attribute |
| `+0x0F` | `b000F` | Supplementary attribute |

The unit type ID at `+0x00` determines which mech/infantry template is used. Templates are defined at segment `0x54C8` in arrays `a01CC[]` and `a01CA[]` (name strings at `es_238->a01CC[0].w0000[ax_233]` and type strings at `es_238->a01CA[0].u5[ax_233]`).

#### Unit Slot Organization

Unit slots 0-3 serve as the **primary lance** (one per character). Slots 4-7 serve as **secondary/garage** slots (one backup per character). The layout is:

| Character (Story Slot) | Primary Unit Slot | Secondary Unit Slot |
|------------------------|------------------|-------------------|
| 0 (Jason) | 0 | 4 |
| 1 (Rex) | 1 | 5 |
| 2 | 2 | 6 |
| 3 | 3 | 7 |

This is not enforced by the code — the `b0079`/`b007A` fields can point to any slot — but this is the natural assignment when units are created.

#### Mech Data Pools

The actual mech state (armor, structure, ammo, components) is stored as **125-byte structs** within the story slot array `aC724[]` (runtime segment `0x2A0F`; selector static `0x2892` + `0x17D`; old `0x3092` label corrected). The ammo field is at offset `+0x27` within each 125-byte slot:

| Combat unit | Address formula | Story slot | Ammo at | Contents |
|-------------|-----------------|------------|---------|----------|
| 0-3 | `C74B + id × 125` | slots 0-3 | `C724 + id×125 + 0x27` | Player lance mechs |
| 4-11 | `C5D4 + id × 17` | (separate) | `C5D4 + id×17 + skill` | Player infantry (burst counter, 17B stride) |
| 12-15 | `C363 + id × 125` | slots 4-7 | `C724 + (id-8)×125 + 0x27` | Enemy mech templates |

The **same story slot array** (`aC724[0..7]`) holds both player and enemy mech data. Combat units 0-3 access story slots 0-3 directly via `C74B`. Combat units 12-15 access story slots 4-7 via `C363`, using a shifted base to compensate for the index remapping (`C363 = C724 - 8×125 + 0x27`). There are no separate "pools" — it's one contiguous array with two access patterns.

The mech data format (per `InceptionTools/Data/SaveGame.cs`): Name(15), Tonnage, CurrentArmour[11], CurrentStructure[8], CurrentActuators[4], EngineHeatSinks, CurrentAmmo[10], WalkMove, JumpMove, CritSlotData[47], MaxArmour[11], MaxStructure[8], MaxActuators[4], MaxAmmo[10], Unknown[4].

#### Combat Slot Mapping

The combat system uses a **different 24-slot array** that is populated from the story/unit system:

| Combat Slot | Class | Source / record |
|-------------|-------|-----------------|
| 0-3 | Player mechs | story slots 0-3 (`aC724[0..3]`), ammo at `C74B` |
| 4-11 | Player infantry | player infantry records 0-7 |
| 12-15 | Enemy mechs | story slots 4-7 (`aC724[4..7]`), ammo at `C363` |
| 16-23 | Enemy infantry | enemy infantry records 8-15 |

Reconciled from the actor fork boundaries (`1000:4744/47E5/5028/5416/5422`) and the live slot-5
trace — canonical in [`combat-system.md`](../combat-system.md) §23.4. Ammo decrement:
- Player mechs (slots 0-3, story 0-3): `DEC [0x2A02:C74B + unit_id × 125 + stage_counter]`
- Enemy mechs (slots 12-15, story 4-7): `DEC [0x2A02:C363 + unit_id × 125 + stage_counter]`
- Player infantry (slots 4-11): burst counter `INC [0x2A02:C5D4 + unit_id × 17 + skill]` capped at 4
  (enemy infantry 16-23 do not run the burst block).

#### Unit Creation and Assignment (`fn11B8_0D58`)

When a new unit is created (via BLD opcode `0xE9` CALL_ROOM_HANDLER → `fn11B8_0D58`):

1. Iterates unit slots 0-7 looking for an empty slot (`aC614[slot].b0000 == 0xFF`)
2. Assigns a new unit ID from incrementing counter `bD456`
3. Generates random attributes via `fn0800_19DD` (3 calls for b0001, b0005, b0007)
4. Derived attribute at offset +0x08 = `b0001 * 10` (halved if slot is 4+, i.e. secondary)
5. Initializes inventory bytes (`aC618[slot][0..6]`) with random bit values
6. Sets the linked-story-slot field (`aC614[slot].b000C`) to `0x08` (unassigned initially)
7. **Finds the first occupied story slot that has no unit assignment** (`aC724[story].b0079 == 0xFF`) and links them: `aC724[story].b0079 = unit_slot` and `aC614[unit].b000C = story_slot`

This means new units are automatically assigned to the first character without a primary unit.

#### REBUILD Mode (`fn1467_0002` with `wArg04 == 0`)

Called from `fn1CD3_0004` case `0x2E` (RESET_ROOM). Re-establishes all story→unit links:
1. For each occupied story slot, reads `b0079` and `b007A`
2. Sets the unit slot's `b000C` to point back to the story slot index
3. This ensures consistency after save/load or state transitions

When `wArg04 != 0` (CLEAR mode, case `0x27` TRIGGER_ACTION):
1. Sets all unit slot `b000C` fields to `0x08` (unassigned)
2. Sets all story slot `b0079` and `b007A` fields to `0xFF` (unassigned)
3. Effectively wipes all character→mech assignments for a fresh rebuild

#### Garage/Swap UI (`fn0FDC_15E6`)

This is the **mech bay/repair center UI** where the player can swap which mech is in which slot:

1. Collects all non-empty unit slots into a selection list (up to 8)
2. If 0 or 1 unit available: auto-selects (no UI needed)
3. If 2+ units: renders a scrollable list with unit names from `a01CC[]` template table
4. Player selects which unit slot to swap with the "incoming" type (passed as `wArg04`)
5. On selection: **exchanges unit type IDs** between the selected slot and the incoming type
6. If the selected unit was linked to a character (`b000C != 0x08`), clears old links
7. If incoming type was already owned by a character, updates the story slot's `b007A` (secondary) field
8. Returns the selected unit slot index

The `wArg04` parameter acts as both a filter and a swap source:
- If non-zero, `bC61F` is set to its value (filtering which type of unit to display)
- On swap, the selected unit's old type becomes the new "incoming" for continued swapping
- When the user exits (no swap made), the UI concludes and returns the current selection

#### Save File Layout

Canonical byte layout is [`formats/memory-map.md`](../formats/memory-map.md) §16. Save file stores:
- **8 infantry characters** (17 bytes each, offsets 0x01-0x88): party members 01-08
- **8 enemy infantry characters** (17 bytes each, offsets 0x89-0x110)
- **4 lance mechs** (125 bytes each, offsets 0x111-0x304): Lance01-Lance04
- **4 enemy mechs** (125 bytes each, offsets 0x305-0x4F8): EnemyMech01-EnemyMech04
- **Map visibility** (2048 bytes, offset 0x4F9)
- **Finance** (offset 0xD5D): C-Bills + 3 stock values
- **Flags** (offset 0xCF9): CitadelMissionFlag, etc.
- **Position** (offset 0xF45): PartyMapPositionX/Y

The 4 lance mechs (save offsets 0x111-0x304) load into story slots 0-3 (player characters). The 4 enemy mechs (save offsets 0x305-0x4F8) load into story slots 4-7 (enemy templates). Both are in the same `aC724[]` array at runtime segment `0x2A0F` (selector static `0x2892` + load `0x17D`; old `0x3092` label corrected 2026-12-22), stride 125. During combat, player mechs use story slots 0-3 via `C74B`, and enemy mechs use story slots 4-7 via `C363`. The save format does not persist secondary/garage mechs (unit slots 4-7 in `aC614[]`), suggesting those are transient and need to be re-acquired.

#### Key Design Insights

1. **Characters own mechs, not the reverse**: The story slot points to unit slots. A character can have 0, 1, or 2 units.
2. **Max player garage**: 8 unit slots total (4 characters × 2 each). No larger pool exists.
3. **Secondary mechs are a swap buffer**: The `fn0FDC_15E6` garage UI swaps type IDs between slots. Secondary slots (4-7) are essentially a holding area for mechs not currently in the primary lance.
4. **Single story slot array holds all mech data**: `aC724[0..7]` (runtime segment `0x2A0F`, stride 125) stores both player (slots 0-3) and enemy template (slots 4-7) mech structs. Combat maps: units 0-3 → story slots 0-3 via `C74B`, units 12-15 → story slots 4-7 via `C363`. Enemy infantry (combat units 4-11) use a burst counter at `C5D4 + id×17` instead of full mech data.
5. **No mech bay building in code**: The REPAIR.BLD and GARAGE.BLD scripts call through to `fn0FDC_15E6` for mech swapping. There is no separate "mech storage" screen — the mech bay IS the unit slot selection UI.

### 17.11 Shop and Inventory System

The shop/purchase system routes through `fn1CD3_0004` dispatch cases 0x04-0x0C, called from BLD opcode 0xF5 (SHOP_DISPATCH).

#### Data Structures

```
struct Eq_80552 at segment 0x569E:
  C618[0..2]: 3 item type numbers currently displayed in shop window
  D314 (bD314): Selection cursor (0-2), selects which C618 slot
  D315 (bD315): Purchase success flag
  D316 (bD316): Discount/insurance flag for hospital
  D317 (bD317): Repair success flag
  D318 (bD318): Bulk quantity threshold (6 or 9, used in case 0x0B)
  D31A (bD31A): State variable (story slot index for unit operations)
  D370 (tD370): Credits low word (uint16)
  D372 (tD372): Credits high word (uint16)
  D374[]: Per-item-type player quantity array (uint32 stride 4)
  D376[]: Per-item-type player data array (uint16 stride 2)
```

**Per-unit equip slots (System B):** `C61D[slot]` = equip slot 5 (case 0x0F, 500 cr); `C61E[slot]` =
equip slot 6 (case 0x15, 500 cr); flag bits at `C624[slot]` (bit 0 = slot 5 populated, bit 1 = slot 6
populated). These are purchased upgrades tracking which equipment slots a unit has — **not** connected
to ammo bins or `aD374`.

#### Purchase Cases

**Case 0x05 — Single item buy (formula pricing)**
```
item_type = C618[bD314]
price = item_type * 125 + 75
if (tD372 >= 0 && (tD372 > 0 || price <= tD370)) {  // 32-bit credit check
    bD315 = 1
    C618[bD314] += 1        // increment "shop stock counter"? Or item type id slot?
    tD370 -= price
}
```
Line 384: `C618[bD314] += 1` — this increments the value in C618. If C618 stores item type numbers, incrementing would change the item type to the next one. This is unusual — might be a purchase count, or C618 might encode (type_id << N) | count.

**Case 0x07 — Bulk buy at 1 credit/unit**
```
quantity = fn1543_0CDE()  // digit input → uint32
if (quantity > tD370) quantity = tD370  // cap to credits (live-confirmed 2026-12-14: asked 99 @50cr → filled 50)
aD374[sel] += quantity    // player receives items
tD370 -= quantity          // player pays quantity credits
```

**Case 0x08 — Bulk sell at 1 credit/unit**
```
quantity = fn1543_0CDE()  // digit input → uint32
if (quantity > aD374[sel]) quantity = aD374[sel]  // cap to owned
aD374[sel] -= quantity     // player loses items
tD370 += quantity           // player receives quantity credits
```
(Live matrix 2026-12-14: buy 5/sell 5 DefHes + buy 1/sell 1 NasDiv all exact @1cr; zero-holding
selection errors pre-quantity — *"You can't sell any stock you don't own!"* — matching the
broke-buy pre-picker gate; oversell-clamp itself decoded-not-live-tested. See `docs/economy.md`.)

#### fn1543_0CDE — Numeric Input Function

At segment `1543:0CDE` (file `0x1150E`; verified 2026-12-19). Caller prints the prompt;
the editor resets scratch buffer `[5574]:0x12` to `"0"` and loops (fg 2, or 1 on adapter 0,
restored 0x0F):
- Digits `'0'..'9'`: accepted only while strlen < 7; leading zeros collapse (buffer
  left-shifted before append), otherwise ignored.
- Backspace (`0x08`): truncates last byte when len≠0.
- Escape (`0x1B`): resets buffer to `"0"`.
- Enter (`0x0D`): accepts/exits.
- Other keys ignored (extended negative codes not handled).
- On exit parses buffer to 32-bit `DX:AX` via truncated `v = v*10 + (c−'0')` (`207F:3E2E`);
  empty buffer → 0; max 7 digits = 9,999,999. Erase band uses `1F3D:01FB` with runtime
  geometry pointers (pixel-exact geometry OPEN; see `engine/viewport.md`).

**C implementation:** `bld_number_edit` (`cb0b264`) in `btech-c/src/bld.c` backs legacy
non-blocking cases 0x07/0x08 (`BldLink` keys; dry/no source returns 0; `BldNumberCb` remains
host override). **Blocking interactive ComStar (2026-12-27j, group 76):** when
`BldState.blocking_ui && resumable_active` cases 0x07/0x08 return `BLD_YIELD_DISPATCH` and
stage `BLD_STOCK_WAIT_MENU7`/`BLD_STOCK_WAIT_NUMBER`; `bld_stock_number_key` implements the
same raw-key semantics above, while `loop.c` pauses in `LOOP_BLD_PAUSE_STOCK_MENU`/
`LOOP_BLD_PAUSE_STOCK_NUMBER`, prints the buffer each pass with `text_03f5_len` at the saved
window cursor, and erases the `1F3D:01FB` band with `text_fill_rect_1fb` using live window
geometry (`BldState.num_col_base/num_row_base/num_width/num_rect_*`; FE/FD/F0/03F5 events
mirror `text_x/text_y`/geometry/`draw_col`). F5 0x06 holding values therefore use the live
`text_y`; stock account label draws at live window left X; `BLD_UI_1631_1FDF` refreshes the
left panel C-Bills field; `world_bld_return` syncs credits/holdings/state on exit. SDL maps
Backspace=0x08/Escape=0x1B/numpad digits. Real Xvfb/SDL flow + C group 76 verified.
**Second 0CDE use — REPAIR/Mechit-Lube ammo purchase (2026-12-27k, group 77):** F5 0x2C
(`11B8:1762`) stages `BLD_AMMO_WAIT_MENU17` (party menu 0x17 with printed story-name lines),
then `BLD_AMMO_WAIT_NUMBER` per ammo-using weapon, and `BLD_AMMO_WAIT_KEY` for full-bay,
over-capacity warning, out-of-money residual, no-ammo and damaged messages. Loop pauses
`LOOP_BLD_PAUSE_AMMO_MENU`/`NUMBER`/`KEY`, drives menu17 and the same 0CDE render helper
(`ammo_num_buf`), calls `bld_ammo_continue_menu`/`bld_ammo_number_key`/`bld_ammo_key_dismiss`;
purchases charge per-round price and emit 1FDF per round + final 1FDF. Legacy blocking_ui==0
path unchanged.

#### Price Sources by Case

| Case | Price Source | Unit Price |
|------|-------------|------------|
| 0x05 | `C618[bD314] * 125 + 75` | Variable by item type |
| 0x07 | User-entered value = quantity | 1 credit/unit |
| 0x08 | User-entered value = quantity | 1 credit/unit |
| 0x09 | Table at `ds:0x4F26/0x4F28` | Fixed per index |
| 0x0B | Table at `ds:0x4F44/0x4F46` | Fixed per index |

#### BLD Price Display Encoding

Prices in BLD narrative text use byte range `0xAF-0xBF` to encode numeric digits for display:
- `0xAF-0xB3`: encode values 40-44 (left column of numpad font)
- `0xB4-0xB8`: encode values 105-113 (right column, odd numbers)
- `0xBE`: 125, `0xBF`: 127
- Consecutive markers concatenate their rendered text (e.g., `[40][41]` = "4041")
- These are purely for DISPLAY in dialogue text; the actual purchase price uses formula/table

#### fn1631_1FDF — Repair/Heal Display Function

At segment `1631:1FDF`. Called from cases 0x09 and 0x0B after cost is checked. This is a UI display function only — it shows the repair/heal cost and current credits. The actual cost is pre-computed from tables before this function is called. Internally:
1. Sets up text rendering parameters
2. Renders cost header string
3. Calls `fn0800_28A2` (display helper, sets render mode to 0x0A/0x01)
4. Reads and displays credits (`tD370`/`tD372`)
5. Fills a 10-char buffer with spaces (formatting)
6. Returns

#### fn0FDC_13DE — Hospital/Unit Selection UI

At segment `0FDC:13DE`. Called from case 0x09 after cost is paid. Handles player unit selection for healing/repair:
1. Initializes 8 unit slot indices to 0xFFFF (invalid)
2. Iterates 8 unit slots (stride 0x11) checking `bC614[slot] == 0xFFFF` (non-empty)
3. Collects non-empty unit indices into a selection array
4. If only 1 unit: auto-selects it (writes to `bC621`/`bC622`)
5. If multiple: renders unit selection UI via `fn1E56_03F5`, reads choice from string table
6. Returns selected unit index

#### fn0FDC_15E6 — Garage/Swap Unit Selection UI

At segment `0FDC:15E6`. Called from case 0x0B for mech component purchase and from BLD scripts (GARAGE.BLD, REPAIR.BLD) for mech bay operations:
1. Collects all non-empty unit slots (0-7, stride 0x11)
2. Renders scrollable list of owned units
3. Allows player to select source and destination slots
4. Swaps unit type IDs between slots (effectively reassigning which mech is in which slot)
5. Acts as the mech bay interface — no separate "garage" screen exists

#### §17.11b Hospital people-heal — binary cases `0x17` + `0x18` (closed 2026-11-04, P2)

> Corrects the case table: `0x09` (`1CD3:09C7`) is **armour repair** (restores `C622`
> to the `4DDB` max, price from `w0178`/`w0168` → `fn1631_1FDF` display → `fn0FDC_13DE`
> swap) — not people-healing. People-healing is two dispatches: `0x17` = wounded scan
> (`1CD3:0CF8`, was mislabeled EQUIP_CONSISTENCY), `0x18` = price + heal (`1CD3:0D44`,
> was mislabeled GARAGE_SERVICE).

Flow: `0x17` clears `bD325`, scans 8 slots, sets `bD325=1` if any occupied slot has
`C623 ≠ 10×C615` (the wounded test). `0x18`: if `bD326==0`, free `fn1431:000A(0)`
(self-heal); else price `DS:0x4F6E[D326]` = 0/50/100/150/200/400/600/750 (Trainee…
Neurosurgeon), dword-check vs `D370/D372`, deduct, `fn1431:000A(D326)`; insufficient
funds → message + `D370 += 0x19` (purpose OPEN). Full mechanic (wound source, dice
table `DS:0x2601` at `caliber + 4·tier`, caps, entry paths, flags
`D325/D326/D335/D450/D451`): [`combat-system.md` §23.7/§23.8](../combat-system.md).
Rebuild note (Track 2): `Fn1CD3Dispatcher` maps `0x09`→HOSPITAL_HEAL /
`0x17`→EQUIP_CONSISTENCY / `0x18`→GARAGE_SERVICE — all three need review against the
binary cases above (the `F5`-operand question is solved — raw-byte artifact, see
`formats/bld-bytecode.md` domain note; game-domain cases re-derived by decrypt-scan).

#### §17.11c Mechit-Lube speed-shop mods — REPAIR.BLD (S5, purchase path closed 2026-11-04)

Offer catalog (flavor, per current mech): Locust→rip MGs+ammo, weld 2× Martell medium
lasers; Wasp→drop SRM launcher +1 ML +1 ton armor; Stinger→stack small lasers (up to
"that" total); Commando→drop SRM pack +2 MLs +1 ton armor; engine swap (slower +2
small lasers); Wasp jump-jet→MLs kit; Stinger jump-jet→armor+2 MLs kit; "Blazing
Inferno" (6 tubes→small lasers, ammo bay→ML, crush a  ton Jenner); plus
apprenticeship ("taught by experience", fee + ComStar check), repairs ("What Mech do
you want repaired first"), ammo sales (too-heavy-to-carry gating), tech recruit
(Rex handshake → joins).

**Purchase path (game-domain, via decrypted-`F5` scan):** REPAIR.BLD dispatches
`10,12-20,29,44` — the paid mods are cases **`0x0F`** (500cr, `C61D[D31A]++`,
`C624|=1`) and, from HOSPITAL.BLD, **`0x15`** (500cr, `C61E[D31A]++`, `C624|=2`);
checks `0x10/0x16` read the flag bits back. **No loadout-structure writes exist**
anywhere in `1CD3`/`0FDC` (byte-verified search of all 125-byte-stride writes);
**no cap check** in `0x0F/0x15` (credit check only).
**Reading:** `C61D/C61E`++ = personnel record +9/+10 (Tech/Medical) on the `D31A`
slot — hospital (best-Medical doctor) and salvage (max-Tech actor, P1) consumers
read them as skills, and the apprenticeship/seminar flavor is skill training; the
per-mech offer texts are flavor for an abstract +1 whose payoff is salvage tiers
(P1), heal dice (P2), and the TN skill deduction (`1000:4C9B`). **Alternative**
(dedicated equip counters) requires segment-`0x569E` ≢ record segment or a live
buy-and-dump to decide. **OPEN:** cap=2 source (BLD-side gating? walkthrough
imprecise?); loadout-effect proof — T3 recipe: buy a mod, dump mech bytes +
record bytes before/after; "stack small lasers" vs flavor (walkthrough insists).

#### §17.11d Civilian clothes, uniform & wanted tracking (S2 — closed 2026-11-04)

All game-domain (decrypted) bytes.

**Purchase** (CLOTHES.BLD): menu `F9 29` (Buy/Leave) → `SPEND 35cr` (`EE 2300`)
→ `F4 SET D30C[0x1E]=1` (uniform flag: civilian clothes owned) + dressing-room
text → `F4 SET D30C[0x24]=0x7F`, i.e. **`D330 = 0x7F`** (encounter mask 1/128 =
fewest random Kuritan attacks — the "don't stand out in the crowd" mechanic).
Default/initial `D330` value unconfirmed in statics (traitor assign forces
`0x1F`, resolve restores `0x7F`).

**Recognition branches** (JAIL.BLD, in order): apprehended → `F7 D30C[0x1E]`
(uniform? → *"Because he recognized [your Lyran Special Forces uniform], he knew
you were an enemy agent"*) → `F7 D30C[0x2A]` (=`D336`, *"films of the raid"* →
*"important"*) → *"jailbreak"* → *"wanted"* + `F5` calls + `F4 SET D30C[0x2A]=1`
(jailbreak marker; no code writers — BLD-local) → impound-yard Stinger theft +
escape. `D336` has no code readers/writers (report-only marker). `D30C[0x28]`
(=`D334`, post-dispatch flag) gates the arena/improvised branch (`F7` at `0x701`).
PARTY.BLD also tests `D30C[0x1E]` at `0x169` (Rex-rescue uniform gate).

**Not found in code:** a central NPC talk-refusal gate (uniform is only tested in
JAIL/PARTY; lounge/shop refusals are per-BLD scripted text — the bark directory
exists per H1 but no engine willingness flag); "services closed while an agent
is aboard" (see S1 — `D332` never read); the exact `F9`-menu branch targets
(interpreter `_ip` base question — same tooling class as SX1). BARRACKS'
Marik-uniform swap is a scripted story beat (covered as text).

#### §17.11e Mech repair economy — REPAIR.BLD + `fn11B8_0002` (S6 — closed 2026-11-04)

Entry: `fn1CD3` case `0x12` → `fn11B8_0002` (damage assessment → menu). Byte-verified
price list (all deduct from `D370/D372`, quote via `fn1631_1FDF`):
- **Armor points: 4cr each** (`11B8:0282`–`02D5`; quote `0x1899/0x18BF/0x1902` =
  points + points×4 via SHL 2; Yes/No `0800:1A13`; loop `INC C724+0x11..0x1B`
  per paid point; `D325`-style gate at `0D09` for the flow entry).
- **Structure points: 9cr each** (`[BP-0x3A]=0x1C` loop at `03AC`, `SUB 9` at
  `03B3`–`03C7`).
- **Destroyed weapons: 300cr each** — scan story armament bytes `0x33..0x55` for
  bit-7-set entries (`11B8:00CA`–`0116`; `0x80|0x22` = destroyed heat sink counted
  separately into `[BP-0x30]`; `0x80|0x10..0x20` = destroyed mech weapons counted
  per-id); menu lists them by name (`DS:0x2FD7+id·0x11` = weapon table names);
  on pay, `AND 0x7F` the matching story byte (`11B8:068D`–`06E6`).
- **Actuators: 200cr** — restore `C748/C749` from backups `C78D/C78E`
  (`11B8_07xx`→`18900` region; *"don't have the 200 C-bills"* `DS:0x1CCE`).
- **Heat sinks: 800cr each** (`"special... only 800 C-bills each!"`) — the scan
  counts `0xA2` bytes (`0x80|0x22`, destroyed heat sink); pay writes back `0x22`
  (`11B8:04DD`–`0522`).
- **Ammo bins: per-bin refill at per-type price** (`fn11B8_1762`: `INC C74B+bin`,
  deduct `[BP-0x0E]`; price table read `DS:[type+0x2046]`, default 2cr if type
  `==0x18`; quantity via `1543:0CDE` numeric input; *"too heavy to carry"* is BLD
  flavor — the code gates on credits/quantity and requires owning a mech). C blocking
  interactive path 2026-12-27k (group 77) drives the party menu 0x17 ("Buy ammo for:" +
  candidate names), the 0CDE prompt ("Your <weapon> could use some ammunition. You've
  expended N rounds. Reloads cost P C-bills each. How many do you want to buy?"), and
  all key waits (full bay, carry clamp warning before buying, out-of-money residual,
  no-ammo, damaged) on real keys.
- **Unrepairable (walkthrough's "certain repairs"):** story bytes `+0x75/+0x76/+0x77`
  nonzero → *"Our facility doesn't have the equipment to fix your damaged
  [engine|gyro|sensors]"* (`DS:0x17F7` + far-ptr name table `DS:0x1B3E+idx·4`,
  `11B8:017F`–`01CA`) — no code path restores those three components.
- Personal armor is separate (case `0x09`, 4DDB restore — P2); skill buys are
separate (`0x0F/0x15`, 500cr — S5). OPEN micro-items: exact ammo-price table
segment (`DS:0x2046` read lands in text bytes under the DS-base assumption —
verify at runtime); cap=2 source (no code counter found; BLD-side offer gating
or walkthrough-imprecise); garage parking fees (S7).

#### §17.11f Skill training economy — apprenticeship + seminar (S4 — closed 2026-11-04, game-domain BLD bytes)

- **Apprenticeship** (REPAIR.BLD): *"to the tune of 500 C-bills"* (BLD text markers
  decode to `500`, matching code) → Yes/No (`F6`) → case **`0x0F`**: check
  `tD372/tD370 ≥ 500`, deduct, `C61D[D31A]++` (**+1 Tech**), set `C624` bit 0
  (`1CD3:0C11`–`0C23`; checked by `0x10`).
- **Hospital seminar** (HOSPITAL.BLD): *"astronomical [fee]"* (flavor — code
  charges the same flat **500cr** via case **`0x15`**: `C61E[D31A]++` (**+1 Medical**),
  `C624` bit 1; checks `0x16`). "Trained in first aid" gating is flavor text —
  no skill prerequisite in code.
- **Cap text exists in both flows** (*"already trained you as high as we can…
  tech school"* / *"already know all… medical college"*), but the gate is a BLD
  branch (F7/F6 + `0x10`/`0x16` flag checks around unit-select `0x0D`), not a
  code-side value check — **`0x0F`/`0x15` have no max** (credit check only), so
  repeats are mechanically allowed where the BLD offers them.
- **No schools exist** (verified absence: no BLD/case implements training beyond
  these two purchases; matches the walkthrough's "medical schools don't exist").
- OPEN micro-items (all need the BLD jump-target base resolved — same interpreter
  `_ip` question as SX1-caveat): exact cap-gate branch mapping; which menu options
  re-offer vs one-shot; the `F8 [00 00]` restart targets; `F9` table base.

#### §17.11g Starport garage + jail theft (S7 — mechanics closed 2026-11-05, game-domain BLD)

- **Impound rule** (GARAGE.BLD entry): *"'Mechs are not allowed in the Starport,
  anyone with a 'Mech… must park his 'Mech here."* On-foot entry passes through
  (`F5 17` count + `F7 10→0x03EB` → *"pass through to the rear exit"* +
  `SET 18 01`); entry with mechs gets the park prompt (`F6→0x04B5`).
  Parking: *"take the receipts… expected to pay when you leave"* +
  `F5 28` (case `0x1C` CLEAR_ALL_SLOTS — parked = mech slots cleared, on foot)
  + `SET 18 01`.
- **Fee = 150 C-bills** (`CHKCR 150` + `F5 10` SHOW_CREDITS + `SPEND 150`):
  *"hands you the bill… Will you pay the fee of 150"* → *"You pay the leech
  in full"* + `SET 18 00` + `F5 46` (case `0x2E` restore). `SET 24`
  (`D330` mask) writes: `0` on park-entry path, `1` on exit path.
- **Kurita refusal text**: *"they don't park Kurita 'Mechs here"* (two thugs) —
  present but linearly post-jump (reachability OPEN, see anomaly below).
- **Exclusion = `F7 0x27→0x061A`** (silent `FB FF` block, no text, no entry).
  `D30C[0x27]` is **`D333`, the S1 traitor latch** — no BLD `SET 0x27` exists
  anywhere; the only code writer is the traitor roll (`fn11B8_0D58`, 50%/join);
  cleared on traitor cleanup (`183B:0CA1`: `D333=0, D330=0x7F`; ordinary victory/elude does not write `D330`). So the "theft-flag"
  is the traitor flag: while the traitor is aboard, the garage silently refuses
  entry, covered in-fiction by the *"rampage… stole a 'Mech… not wise to
  reenter"* text (itself linearly post-`F8`, i.e. shown nowhere statically —
  same anomaly). This **confirms the walkthrough's shop-refusal correlation**
  (S1 §25.6.11's "unsupported" is superseded for `D333`; `D332` remains
  write-only). HOSPITAL has the parallel branch `F7 27→0x0414` (`F8→0x04AB`),
  but both paths converge — the *"doctors look at you scornfully… rely on
  your own skills"* text is linearly dead (unreachable FC).
- **Code readers of `D333`** (all `cmp byte …0D333h,0`): pilot-assign tell
  `fn1467_0002` (the `0x279D` unease line, S1), status path `fn0DAB_18E8`
  (arms `w374A=1` when `D331==wArg04-4 && wArg06≠0`, prints `0x1222` — live-verified
  2026-11-06), Inspect Character path `fn0800_378D` (wired M5.3c `4a01e8d`: traitor tell DS:7FF at char screen row 8 sets 374A=1 and skips armor paragraph), AI targeting
  `fn1631_03AB` ×2 (second site writes the combat `0x3800` table — enemies
  spare the traitor's slot, matching *"the Dracos didn't shoot at him"*),
  post-combat gate `fn183B_000A` (S1 resolution; mid-battle sabotage itself
  needs only `w374A≠0`, repeatable, flags unconsumed).
- **Theft (JAIL impound yard → Stinger)**: jailbreak branch *"slip out back to
  the impound yard"* → `E4`-bullets → `F5 40` (case `0x28` FINALIZE) →
  `F7 28→0x10C4` → *"You use the newly-acquired **Stinger**… medium laser…
  group escapes"* → `F5 39` (case `0x27` TRIGGER) → jailkeeper/brother thread
  (`SET 2A=01` jailbreak marker, `E9 4` recruit). **Which mech: Stinger**
  (medium laser). **Requirements OPEN (live)**: menu-31 (`F9m 31` @`0x273`,
  *"Ask about Rex's friend / Leave the jail"*) table entries
  (`0x07DC`/`0x10C4`) don't resolve to the theft block cleanly statically
  (0x07DC lands mid-`F5`), and the execution→Stinger adjacency (`F8→0x01F6`
  before the Stinger `FD`) needs a live trace to sequence; walkthrough gates
  it on mechlessness (*"If you don't have your own Mech, steal one"* — WT3).
- **Structural anomaly (filed, same family as S3/S4 notes)**: both GARAGE
  `F6`-Yes branches land on silent `FB FF` with the effect blocks (pay
  `SPEND`, park `F5 28`) sitting post-`FF`; whether fee/park effects are dead
  or reached via loader re-entry (`fn0FDC_0008` recursion from `1CD3` cases)
  needs a live trace — no behavior claimed beyond the bytes above.

#### §17.11h Video store — Mapper + holodisc player (S8 — closed 2026-11-05, game-domain BLD + code)

FROB.BLD is the electronics/video store (*"rows of electronic items… cheap
monaural radios"*), menu `0x25`-style `F9m 36` (*"Ask about: Holodisk players /
Terrain Mappers"*):

- **Holodisk player = 7000cr** (*"harmonic inversion ratio… signal to vector
  impulse tangent"*, *"nicer than the holoviewer you had back at the
  barracks"*): `F6→0x0695` Yes; No → miffed + `F8→0000` restart;
  `CHKCR 0x1B58` (7000) → laughs-you-out + exit; else sale (*"gladly rings up
  the sale… portable holoviewer… AS-IS. ALL SALES FINAL"*) + `SPEND 7000` +
  **`SET 0x30=01`** (`D33C` = player owned; sole writer in any BLD).
- **Terrain Mapper = 6000cr** (*"tie into orbiting satellites and give you a
  snapshot view of the area you are standing on"* — the walkthrough's
  "larger map area" is a loose paraphrase; the game text says snapshot):
  `F6→0x0ABD` Yes (*"NEW and IMPROVED models that claim to completely obsolete
  your mapper. You don't agree, since your mapper functions perfectly well"*);
  `CHKCR 0x1770` (6000); sale + `SPEND 6000` + **`SET 0x31=01`** (`D33D`).
  Post-purchase funnel: holoviewers *"sold out… six months"* +
  `F7 32→0x0DD4` → *"need to view your father's holodisk… unless your
  holodisk player back at the barracks is still functional."*
- **Mapper effect = fog reveal, NOT `w4FBA`** (hypothesis refuted):
  `fn0800_0000` `0800:0107–01B1` — without mapper, single-bit ORs of the
  cursor tile into seen-arrays `0xCB0C`/`0xCAFC`/`0xCB1C` (per `A44D`
  conditions); with mapper (`D33D≠0`, gated on `D346==0`) it mass-marks
  **`0xCB0C` with 8× `0xFF` row writes** — an area snapshot. `w4FBA` is
  untouched (E2: UI render mode 0–3, separate system). Ownership also shows as
  a **Mapper Yes/No status line** in the `fn0800_378D` roster
  (`2867(0x888…)` vs `2867(0x88C…)` at `(0x14,0x15)`, after the `D450`
  training line). `D346` is written in `fn0800_2DA8` refresh (`=1` iff signed first
  refresh arg v `==0x0E`; C state subset landed `cb0b264`); why the reveal is gated off
  during that refresh remains OPEN.
- **Player gating for viewer use**: `fn0FDC_0008` post-dispatch
  (`0FDC:00DB`): building index `==8` **and** `D33C≠0` **and** `D31A≠0` →
  plays `DS:0x1384` *"When you get outside, you decide to use your new
  holoviewer to watch your father's holodisk."* then reloads `0008(0x12)`.
  Free alternative = **BARRACK2** wreckage: `F5 14` + `F7 0E→0x012B` —
  flag clear → *"all your holodisks were destroyed in the raid… turn to
  leave"*; flag set → *"Rex waits outside so you can view the disk in
  privacy."* **Correction (M4.3a `42e2687`):** `D30C[0x0E]` is written by F5
  case `0x0E` (`1CD3:0AF2`) as the count of occupied unit slots 1..7; there is
  no separate raid-phase writer. BARRACK2's script runs its count step and
  `F7 0E`; the gate therefore reflects party-slot occupancy (0 in the pre-raid
  route / 2 in the post-raid route tested), not a stored raid flag.
  VIEWDISK confirms the damaged-disk fiction (*"tries repeatedly to recover…
  damage too extensive. Without the password"* — the S12 password).
  MAYOR `0x22C`/`JAIL 0x448` player/video lines are flavor (mayor viewer,
  *"message and video to his superiors"*).
- **FROB.BLD ends at payload `0xDD9`** (M4.3c `aa0e07d`); there is no `0xE00+` content. FROB is
  the electronics store: `F9 23` {0x91 browse, 0xDD7 leave}, `F9 24` {0x2BB holodisk, 0x8F1
  mapper}; `F5 0E`; `F7 0E`→sold-out `0xC3D`; holodisk `EF 7000`→`EE 7000` + `F4 30=1`; mapper
  `F7 31`, `EF 6000`→`EE 6000` + `F4 31=1`; sold-out then `F7 32`→`0xDD4`. The face puzzle is
  HUT, not FROB.

#### §17.11i Mayor lockpick entry (S9 — closed 2026-11-05, game-domain BLD; "skill check" refuted)

- **No skill check exists.** MAYOR.BLD entry (`0xD4`): `F5 14` then a
  degenerate `F7 0E→0x00DB` / `F8→0x0106` pair — **both land on `0x0106`**
  (*"Rex agrees that you should go in alone… You slip inside"*), so entry is
  unconditional: no RNG, no skill read, no gate. The walkthrough's "pick the
  lock and enter" is flavor for walking in; the S12 cache maze uses key-card
  color numbers, not lockpick skill (WT3 computer terminals — different
  system, no skill involved either).
- The *"fancy new security system that your meager lockpicking skill can't
  defeat"* text is **linearly dead**: it sits post-`F9m 32`-table with no
  entry targeting it (menu maps `0x0302` newspaper / `0x0797` viewer /
  `0x0A11` chow→sandwich→`0x0CED`; `F9` never falls through). Flavor for a
  gate that isn't implemented (same dead-text family as S7's scorn/rampage).
- Menu-32 mapping resolved: newspaper has **pre/post-raid editions** (`F7 0E`:
  clear → *"Tonight at the Chara…"*, set → `0x0550` *"new Kuritan governor…"*
  via mid-`F8` residue); viewer has **documentary vs father's disk** (`F7 0E`:
  clear → *"Steiner offensive actions…"*, set → `0x094A` *"You open the box
  your father gave you, and take out the holodisk"*); chow → sandwich gag.
  `F5 47` (case `0x2F` DECREMENT) at `0x1384`.
- **All three `F7 0E` key on `D30C[0x0E]`** (0 pre / 2 post in the scripted
  paths — same values the case-`0x01` variant select at `1CD3:0145` branches
  on; BARRACK2 wreckage-viewing keys on it too). **M4.3a `42e2687` resolved
  the writer:** it is **not** a stored raid flag — F5 case `0x0E`
  (`1CD3:0AF2`) writes `D30C[0x0E]` as the count of occupied unit slots 1..7.
  BARRACK2/PARTY/MAYOR/JAIL's "post-raid" gates read that count after the
  script's own `F5 0E` count step (0 occupied unit slots → pre-raid route;
  2 occupied → post-raid route in the tested paths). S11 (hut-appears gating)
  depends on the viewer flow; see M4.3a hub scenario table below.

#### §17.11j Hut quiz grading (S10 — corrected M4.3c 2026-12-24; gauntlet passable)

HUT.BLD (payload len 8499) is two `ED` skill gates plus scripted beats. M4.3c real-payload replay
corrected the earlier raw/payload off-by-two analysis (raw `0xDC0` vs payload `0xDBE`):

- `F7 35`→`0x20DB` revisit exit.
- **Q1** @`0x93E`: `ED idx=5 thresh=4 → 0x946` — any unit with record `+9` (**Tech**) `≥ 4` jumps
  to `0x946` ("Your technician rises to the occasion…") and falls through to Q2. Q1 fail
  `F8→0x1E68` prints the stammer page + machine guns + exit — **not silent**.
- **Q2** @`0xC8E`: `ED idx=6 thresh=4 → 0xDBE` — any unit with record `+10` (**Medical**) `≥ 4`
  jumps to `0xDBE`; payload `0xDBE` is `RENDER_TEXT` of the Medical success page ("Your doctor
  stands boldly forth…") and falls through to **Q3** (Rex/Mallory), **Q4**, Tellhim reveal,
  holodisk repair, cache directions, and win flags `F4 35=1` (`0x1E5F`) / `F4 36=1` (`0x1E62`);
  exit `0x1E67`. Earlier claim that `0xDBE` was `FB FF` (Q3/Q4/win flags statically unreachable)
  was a raw/payload off-by-two error.
- No `F5`/`F9`/`F6`/`EA`/`E9` in HUT. Q1/Q2 pass on **any** unit meeting threshold (first match
  wins; WT2 "every member" is overstated). Flags: `state[0x35]=1`, `state[0x36]=1` (password).
- Cross-confirmation: REPAIR `ED 5,3 → 0x0ED9` (*"Who w…"*) is a genuine Tech≥3 gate (same
  `idx=5`); HOSPITAL `ED 6,1/6,3` genuine (Medical≥1/3); high-threshold `ED`s (thresh 244–253,
  targets OOB) are effectively NOPs / disabled checks (HOSPITAL `ED 4,252`, MAYOR `ED 12,252/253`).

#### §17.11k Arena mechanics (S13 — closed 2026-11-05, game-domain BLD + code)

- **Entry/try**: *"winner gets 500"* → `F6→0x027B` (try); No → `SET 0D=0A` + `F5 12` close + exit.
- **Rental (250 = 50 + 200)**: rent? → `F6→0x03A0` Yes → waiver texts (*"lose it forever. The scraps become Arena property"* — own-mech forfeit) → `CHKCR 250` / *"don't have enough cash… deposit"* + exit, else `SPEND 250` (*"50 for renting… 200 deposit… repairs"*); No → `F5 34` (pop `0FDC:1A26`) + `SET 22=00` (own mech). Then `F5 33` (push `0FDC:1C9B`, party shelved) + `SET 22=01` + **`F5 35` = case `0x23` = the arena bout** (`1CD3:1062` → `fn0FDC_0629(8)` on the training-mission engine — **not** new-game init; mislabel fixed in 4 docs).
- **Win/loss**: post-combat `fn183B_000A` (`183B:13AD`) writes the verdict into `D30C[0x21]` (`D32D`): survivors → *"Congratulations! You have won!"* (`0x39AA`, flag stays 1); empty slot → *"The crowd boos resoundingly. You have lost."* (`0x39CA`, flag cleared) — **boos reachable, byte-verified**. BLD: `F7 21→0x08D2` → **`E5 +500`** (*"hands you five hundred"*) + `SET 01=FC`; loss → *"lost combat… lost your 'Mech"* + deposit-confiscated branch (`0x0E2F` — shown to renters; own-mech losers also fall into it: flavor bug, no state effect). **WT3's "250-credit payoff" is wrong: 250 is the rental cost, 500 the award** (net +250 for renters after deposit forfeit).
- **Western-stands exploit (complete chain)**: destroying arena tiles in combat prints *"Your 'Mech has destroyed part of the Arena!"* (`0x4209`) + *"Some Kurita UrbanMechs have been dispatched to kill you!"* (`0x4235`, `1AE8_12C7` tail: E48E-gated tile loop) → sets **`D32F=1`**; post-fight `F7 23→0x09E9` plays the escape (*"waltz a 1.5M Locust out… outmaneuver pursuing UrbanMechs… own a Locust, free and clear!"* — **UrbanMech confirmed as pursuers**; the obtainable mech is the **Locust**, not an UrbanMech) → group regroups outside Starport → parking-garage fee dodge + *"price on your head"* + `SET 23/37/38/39` (`D32F/D343/D344/D345` = 0/0/1/20: main-loop timer cascade; exact effect OPEN, B10-adjacent) → `F5 27`. **No Starport ban exists** (no `ban` string in the EXE — the `ban` hit is *"bandages"*; exclusion = flavor + the pre-existing uniform/encounter systems).
- Rental pool / UrbanMech chance: no RNG in ARENA.BLD — grant site unmapped (live: rent repeatedly, dump roster). Flee-arena outcome (D32D untouched on *"eluded"* path → possible free-500) needs a live test. Arena-salvage suppression (waiver vs P1 wrap-up) OPEN.
- **Road-to-the-arena-city twists (user question — tracked)**: the walk itself = random encounters (Kuritan density near Starport is WT flavor; rate is flat/global `D330`, S1; suppression on local maps verified live, `world-map.md` §17.2); the *"assassination attempt at the training center"* = JAIL.BLD backstory for the jailkeeper (no mechanic); the citadel raid = visit-counted (S3), not travel-triggered. Same-city twists all covered: uniform (S2), stocks/ComStar, Rex/PARTY, jail theft (S7), hospital recruit, Mechit-Lube (S5), video store (S8), mayor (S9), lounge/Rick, theater (flavor), garage (S7), weapon/armor shops, arena (here).

#### Stock Market (COMSTAR)

Canonical live-verified model: [`economy.md`](../economy.md) — memory map (`D370` credits,
`D374/D378/D37C` holdings = `aD374[0..2]`, `D390` shared 26-byte-row table, `D55D` finance block),
ComStar transaction matrix (all three stocks flat **1 cr/unit**; overbuy/oversell clamps; gates;
stale transaction-screen snapshot), and the economy tick:

- allowance `+15` to `D370` when `bD310==0` and `wealth < threshold` (`D340:D33F`, 50 at init);
- stock-holdings change when `bD310==0` and `wealth >= threshold`: `cx = RNG & mask[i]`
  (`mask = {255,7,1}` at `[0x3858:0x2A2]`); `cx==0 → h*divisor[i]/110`, else `h*100/divisor[i]`
  (`divisor = {96,90,48}` at `[0x3858:0x2A8]`); BakPhar `>>2` when high word != 0 or low > 18000.

F5 `0x2A`/`0x2B` are **not** ComStar stock init/refresh — `0x2A` fires only in THEATER.BLD
(position save + scratch seed), `0x2B` only in TRAINING.BLD (entry-0 refresh). `COMSTAR.BLD`
drives the market through shop cases `0x06/0x07/0x08/0x0C`. Open economy questions:
[`economy.md`](../economy.md) §Open questions.

#### Cadet economy & the day cycle (Pacifica Training Center)

Canonical decoded model: [`economy.md`](../economy.md) (allowance tick, stock-holdings change
tick, saved threshold, pre-entry gate). Summary:

- **Allowance:** every `D323` 256-pass wrap, while `bD310 == 0` (pre-invasion only; sole
  writer is `0FDC:0629` mission grading (r2 0x8ABE) setting `D310=1` when `3772` is armed,
  not `0FDC:1075`/world-map entry — corrected M3.1 `5ff15cd`), `wealth = D370+D374+D378+D37C`; if `wealth <
  threshold` (`D340:D33F`; **50** at new-game init, **3000** in GAME5), `+15` to `D370`.
  New-game init credits = **20** (observed 35 at map entry → 50 cap).
- **Stock change:** same block, when `wealth >= threshold`: holdings update formula in
  `economy.md` §Stock holdings change tick (live GAME5 NasDiv ×100/90, credits untouched).
- No daily reset exists in the tick path: threshold is written at new-game init (progression
  writer 50→3000 unmapped); "reset next day" = spending drops wealth under the cap so allowance
  resumes; sleeping at the barracks is BLD story state, not an economy reset.

Walkthrough corroboration: *"every five minutes or so… fifteen credits"* (≈256 loop passes),
*"you may not even be earning any more allowance"* (cap reached).

To earn more money you must advance the day by **sleeping at the barracks**. Sleeping is **gated**:
you must first **go to the training center and complete that day's mission** (one mission per day).
So the core early-game loop is:

> training-center mission (1/day) → **sleep at the barracks** → new day → allowance/salary accrues again → repeat

- **Live anomalies:** one-time **−6** charge and **+6/+1** micro-ticks inside heavy
  menu-wandering windows (never under isolation); both +1s were misnavigated sells; no
  SUB-6/ADD-6 path found — see `economy.md` §Open questions.

### 17.12 Player Interface System

> **Moved (2026-09-28).** This section described the **engine** viewport / rendering / input system,
> not the story system. It is now in its canonical docs:
>
> - Rendering, `w4FBA`/`w4FBC`, borders, 3-pass pipeline, blitter, main game loop, image pipeline →
>   [`../engine/viewport.md`](../engine/viewport.md)
> - Cursor system + keyboard/menu input →
>   [`../engine/input-navigation.md`](../engine/input-navigation.md)
>
> Story-system interface facts (story-slot-driven menus, building/BLD text flow) remain in §17.10/§17.11.

### 17.13 Known Gaps

1. Exact BLD index translation table at `0x4602` — not fully decoded
2. **MAP1→MAP11 resolved as explicit map argument (M4.4a `ecf56a3`):** `[53D0]:0xFC/+0x64` and
   `[5604]:0xFC` are write-only; no reader exists in the EXE. The raid calls `2DA8(0x0B,4)`
   (`0800:14778`) and MAP11 itself is a different MTP; `2DA8(0x0B)` loads `DESTRUCT.ICN`/
   `w4FBC=1`/latch `3988=1`, non-0x0B restores `BTTLTECH.ICN`. No tile-property writer found.
   `2DA8` graphics/display body, 3×3 map-number block/`[014C]` gate later closed M4.4b1 `743530c`; NPC 24C2 schedules, 051B b9 gate and real MAP1 walk/arrival closed 2026-12-27f (group 74, see `docs/world-map.md` §18); remaining OPEN DS:2E38/4586/E484 consumers, D311 reader, D333 branches.
3. ~~The `0xC0` prefix combined with specific sub-bytes (`c0 e8`, `c0 da`, etc.) — exact semantic at bytecode level needs further investigation~~ **RESOLVED**: `0xC0` is a pure no-op/structural separator. The byte following `0xC0` is the actual opcode (0xE4-0xFF). All `c0 xx` patterns are simply `C0` (skipped) + actual opcode. See docs/formats/bld-bytecode.md for details.
4. Animation tile selection in seg 135D — how individual animation frames map to specific CMP/ICN tiles
5. `tB764 mode 0x03` (VGA mode X) — used in combat/stat screens? Stride 0x0A00 is unusual and only referenced in `fn207F_275C`
6. `w3988` animation guard — what sets this flag and when does animation pause?
7. `w37FE` text mode flag — read in many places but exact semantics not fully traced
8. Combat/stat screen rendering — confirmed to use w4FBA 0+2+3 combos rather than modes 4-6, but exact screen layout for stats/combat UI not mapped

---


#### M4.3a story-hub buildings + post-raid branches — landed 2026-12-24 (`42e2687`, 55 OK)

- **Scope/verification:** 38 real-BLD interactive scenarios plus in-code vectors in new group 55
  `selftest_story_hub_buildings`; every scenario runs twice byte-identically and pins
  text/trace/dispatch/state/credits/callback counts. All prior 54 groups, 26 BLD replay pins
  and fresh world pins unchanged. Scripts were replayed from decrypted `original/bld/*.BLD`
  payloads through the C interpreter with scripted F9/F6/number callbacks; real SDL/CLI
  entry verified via `--map/--enter` for all eight hubs.
- **CITADEL:** `state[1] != 0` renders *"quite successful"*, `state[1] == 0` renders *"a bit of
  a disaster"*; the congrats path increments `state[6]` 1→2 without writing `state[0x16]`
  (only the first-visit path sets `0x16=FF`). Menu/Yes-No branches (Katrina, Hall of Legends,
  combat class, talk, leave) traverse to FF under scripted answers; always-index-0 HARNESS
  answers loop (expected loop detector).
- **BARRACKS:** sleep is blocked by anxiety when `state[0] != 0 && state[1] == 0`; allowed when
  `state[1] != 0`. Journal/cadet/soldier interactions and menu loops covered.
- **BARRACK2:** entry/soldier branches and wreckage-viewing path (`F7 0E`); gate reads occupied
  unit-slot count from the script's `F5 0E` step (see correction above), with pre/post-raid
  routes tested.
- **COMSTAR:** entry hall, talk/news/HPG and shop/stock interactive paths covered through real
  payload dispatch; stock trades use the existing D1/D2/UI cases.
- **LOUNGE:** Rick Atlas device event requires `state[0x2E]` (set by the talk case's
  `0x2D && group7 && sel0 && flags[0]` path), then sets `0x2D=0`, `0x2E=0`, `0x2F=1` (device).
- **PARTY:** uses `0x1C`/`0x1D` gates and `EA(6,1)` in the Rex rescue; `F5 0x1E` draws through
  the existing 104E model; no other hub script draws RNG.
- **MAYOR:** newspaper pre/post-raid branches (`F7 0E`), holodisk viewer, returning-mayor
  escape; chow `F5 0x2F` clamps unit-slot-0 HP `C623` (unit `+0x0F`) 9→5, not a D30C byte.
- **JAIL:** rescue/Stinger and jailkeeper/brother branches; `F5 0x28` sets `D334=state[0x28]=1`
  iff `w014A==0`, so the "newly-acquired Stinger" line is only reachable with `w014A != 0`
  (both routes tested).
- **HARNESS/OPEN:** scripted F9/F6/number answers are host side of `1E56:0B5E`/`0800:1A13`/
  `1543:0CDE`; E9 `11B8:0D58` hireling UI and EA `0800:48B7` presentation are opt-in host
  hooks (`BldRoomHandlerCb`/`BldCondActionCb`; args/counts tested, bodies not modelled);
  `[5462]:3938` identity OPEN; case 0x0C NPC/position runtime tables host-staged.
- **Real play:** default title→prompt Yes→O15→MAP1+world loop; `--map/--enter` entered all
  eight hubs (MAP1:1 CITADEL, MAP1:6 BARRACKS, MAP11:0 BARRACK2, MAP2:2 COMSTAR, MAP2:7
  LOUNGE, MAP2:8 PARTY, MAP4:6 MAYOR, MAP3:5 JAIL); no fatal audio errors (ALSA warnings only);
  screenshot tool/window manager absent in that run so in-building screenshot capture was not
  available (full branch verification is scripted real-payload).

#### M4.3b service/amenity buildings interactive flows — landed 2026-12-24 (`7c1e262`, 56 OK)

- **Scope/verification:** 81 real-BLD scripted scenarios across ARMOR/WEAPON/WEAPON2/CLOTHES/
  REPAIR/GARAGE/HOSPITAL/ARENA/THEATER, every run twice byte-identical (text/trace/dispatch/
  state/credits/items/HP/flags/units), in new group 56 `selftest_service_buildings`; all 55
  prior groups, 26 BLD replay pins and fresh pins unchanged.
- **Price-table correction:** `DS:0x4F44` has **11** entries (`2,10,100,10,20,35,40,80,250,
  1500,1500`): entry 10 = **inferno** (`menu 0x12` sel 2 → idx 10) reads u32 `DS:0x4F6C` =
  `0x05DC` = **1500** (EXE file `0x3F11C`), matching the BLD text "it costs 1500 C-bills";
  entry 11+ overlaps hospital `0x4F6E` and stays OPEN.
- **Branch matrix:** ARMOR 16 (all vest/suit/light/heavy/ablative buys, refuse/poor, brand-new/
  occupied-no-armor/full/partial/refuse/unit-picker/type-5 repair, talk, post-raid); WEAPON 10
  (leave, traitor, 6 bow/blade items, pistol/rifle/SMG/SRM/inferno, category loop, refuse, poor,
  talk); WEAPON2 5 (robbery fight laser rifle, escape, fight with units (heal clamp, 2 RNG
  draws), closed-after-robbery, talk); CLOTHES 5 (buy 100→65 state `0x1E/0x24`, poor, second
  visit, post-raid, leave); REPAIR 12 (apprentice buy/poor/already, speed shop no-mech/mod,
  mech repair none/stored, ammo none/buy, leave/talk); GARAGE 9 (on-foot, park yes/no, exit,
  pay fee 200→50, pay-no, pay-poor, rampage, Kurita); HOSPITAL 15 (rich/poor, nobody wounded,
  doctor yes/no, paid physician, poor, flags treat-3, post-raid scorn, seminar buy/poor/unit,
  records none/agent (EA 06/01 + E9 06), MedKit, Field Surgery); ARENA 6 (post-raid, no-try,
  rent/own win, own lose, rent deposit bill); THEATER 3 (no-stay, poor, full show 9 EA hooks,
  `0x2A` saves staged cursor `0x0A39/0x805D`, one `cursor_y++`).
- **RNG:** only where original draws — hospital 1D6 rejection, arena `48B7/137F/1441`, WEAPON2
  heal clamp.
- **Real play:** Xvfb/SDL default title→prompt Yes→O15→MAP1 screenshots (startup 623 frames,
  music 1/1); `--world MAP2` panel/O15 border/cursor render and keys delivered (map-tile draw
  remains W2/W3 OPEN); all nine entries from real slots: MAP2:6 ARMOR, MAP2:5 WEAPON, MAP5:5
  WEAPON2, MAP2:9 CLOTHES, MAP2:3 REPAIR, MAP2:0 GARAGE, MAP2:4 HOSPITAL, MAP2:1 ARENA,
  MAP6:7 THEATER. ARMOR/WEAPON/WEAPON2/CLOTHES/GARAGE/ARENA/THEATER end `HALT_FF`; REPAIR/
  HOSPITAL hit `ERR_OVERFLOW` only because the headless auto-driver always presses Enter on the
  same option (full branches covered by group 56). No fatal audio (ALSA "cannot find card"
  warnings only).
- **HARNESS/OPEN (unchanged):** delegated UI bodies (`0FDC:13DE/15E6` equip screens,
  `1431:000A` presentation, `11B8:0002/080A/0925`, `207F:104E`, `1543:0C72`, mission host
  `0FDC:0629`); combat-outcome flags (arena steal/confiscated deposit) staged by the host;
  weapon price entry 11+ OPEN.

#### M4.3c cache/endgame buildings + story transitions — landed 2026-12-24 (`c79055b`, 57 OK)

- **Code:** only `main.c` (+534); no `bld.c/.h` change was needed — every opcode/F5 case used by
  these eight scripts was already implemented. `EA` remains the opt-in host hook
  `BldCondActionCb` (`cond` = ANM index; `48B7` builds `"O" + decimal(cond) + ".ANM"`, verified
  `'O'` at `3092:12` and `".ANM"` at `DS:0x0ABF` → WINSCENE O10–O14, raid O9).
- **Payload findings (payload-relative; payload = raw file offset 2):**
  - **HUT** (8499): `F7 35`→0x20DB revisit; `ED 05 04`→0x946 (Q1 Tech +9) @0x93E; `ED 06 04`→
    0xDBE (Q2 Medical +10) @0xC8E; Q2 success page at 0xDBE, Q3/Q4/Tellhim/holodisk repair/cache
    directions/`F4 35=1` 0x1E5F/`F4 36=1` 0x1E62 all replay, exit 0x1E67; Q1 fail F8→0x1E68
    stammer page + machine guns + exit; no F5/F9/F6/EA/E9.
  - **FINDIT** (720): fully linear storeroom/discovery text (3×F2, 2×FB, FF); no branches/flags/
    state writes. Role = cache interior, not a clue search.
  - **FROB** (3546): store flow as above; payload ends 0xDD9 (no 0xE00+).
  - **ENTRANCE** (792): `F7 32`→0x80 (entrance), `F7 36` at 0x237→0x2BA (password accepted).
  - **INSTRUCT** (563): linear note (code key, map room, "Love, Dad"); no state writes.
  - **VIEWDISK** (3542): linear; ends `F4 32 01` at 0xDCE then F2/FB/FF.
  - **ENDMECH** (1020): `F4 3F 01` at 0x5, `F5 2D` at 0xB2; no `1000:6354`/show-pattern present.
  - **WINSCENE** (2993): `EA (0A,01)` 0x5, `(0B,01)` 0xEB, `(0C,01)` 0x354, `(0D,01)` 0x4C0,
    `(0E,01)` 0xB87; `F7 3F`→0x874 (LAM-evidence paragraph) else `F8`→0x999.
  - **TRAINING correction:** `F7 04`→raid 0x171F; `F7 05`→0x1836 skips Jenner text; `EA 09 01` at
    0x1833; `F4 24 3F` at 0x1BDE then F2/FB/FF. `F4 0D 00` + `F5 0C` at 0x1BE6 are the **leave**
    path after `F8` 0x1C63, not the raid path; raid exits at 0x1BE3. Pass route 0xA9B `F7 01`→
    0xFDB `F4 03 00`, F3 pass table 0xFE0, 0x1C66 `F1 00 +=1`.
- **Flags/transitions proven by replay:** `D30C[0x30]` (FROB)→`0FDC:00DB` viewer post-dispatch
  (consumer not modelled, OPEN); `[0x31]` (FROB)→FROB; `[0x32]` (VIEWDISK)→FROB/ENTRANCE;
  `[0x35]` (HUT)→HUT; `[0x36]` (HUT)→ENTRANCE; `[0x3F]` (ENDMECH)→WINSCENE; `D310/D311` from
  M4.1 grading → TRAINING 0xA92/0x1780.
- **Map mutation:** `[53D0]:0x00FC`=1 new game/load, =0x0B when `D310!=0` (`0800:341B`); raid
  calls `2DA8(0x0B,4)` and writes `[5604]:0xFC=0x0B` (`183B:0FC0`); `b0057` increments 0→1→2 via
  property `0x1F` subcode 5 at `1631:1347–135E` (cap 2), read at `1543:00EB`, `183B:2657`,
  `0DAB:3393`, `1AE8:0336`. Loader consumer of `[00FC]` not located at M4.3c → closed M4.4a
  `ecf56a3`: write-only, explicit `2DA8(0x0B,4)`/MAP11 MTP.
- **Tests/pins:** new group 57 `selftest_cache_endgame` — in-code `ED` vectors (no unit, Tech 3,
  Tech 4, signed 0xFF, empty-sentinel skip), `F5 2D` w4fbc+`BLD_UI_1CD3_2D`, EA argument
  sequence, `F7 0x32` gate, NULL guards; 26 real-BLD scenarios (HUT 5, FINDIT 1, FROB 9,
  ENTRANCE 3, INSTRUCT 1, VIEWDISK 1, ENDMECH 1, WINSCENE 2, TRAINING 3), each deterministic
  twice; carried-state chain INSTRUCT→VIEWDISK→FROB×2→HUT→ENTRANCE→FINDIT→ENDMECH→WINSCENE
  asserting each flag/text/state. **57 OK** data/no-data; all 56 prior groups, 26 BLD replay pins
  and fresh pins `DE4150AE/89554320/96CB3402/7DF2D70B` unchanged.
- **Real play:** Xvfb/SDL INFOCOM→Space→first-time prompt (Jason panel, C-Bills 20)→Enter→O15→
  MAP1 (C-Bills 35); `--new-game`, 5×Up→"Will you enter the Citadel?"→Enter→Citadel menu;
  audio only ALSA "cannot find card '0'" warnings (silent-safe). CLI `--bld` all eight HALT_FF
  rc=0; `--map MAP12 --enter 0`→HUT, `--map MAP14 --enter 0`→ENTRANCE, `--map MAP7 --enter 5`→
  FROB, all HALT_FF. Limitation: the eight are not on MAP1 and `--world MAP12` paints blank in
  the HARNESS world path, so SDL walking into them wasn't practical (entered via CLI session);
  `--map MAP1 --enter 1` CITADEL hits ERR_OVERFLOW in CLI always-Enter auto-driver (pre-existing;
  group 55 covers CITADEL).
- **HARNESS/OPEN:** EA stays opt-in host callback (WINSCENE/raid); `0FDC:00DB` viewer post-dispatch
  consumer OPEN; `MAP1→MAP11` loader consumer closed M4.4a `ecf56a3` (write-only byte, explicit
  `2DA8(0x0B,4)`/MAP11 MTP); `FROB`/`WINSCENE` host playback of cursor/
  O-ANM events remains HARNESS as before.

#### M4.4a map transition + story-progress/flag closure — landed 2026-12-24 (`59275a0`, 58 OK)

- **New `story.c/.h` (509 + 198 lines):** `story_prop_11ab()` + `StoryPropHost`/`StoryPropResult`
  (exact `1631:11AB`, crit-band marking, budget loop, flags), `story_crit_band_start/len`
  (`DS:0x318A/3192`), `story_nib_lo/hi_test/clear` (`DS:0x316A/3172/317A/3182`),
  `story_critical_text` (`DS:0x315E`); `StoryMapState` + `story_map_reset/new_game/after_load/
  raid/begin_load/file_name/icon_name` (`[53D0]:0xFC/0x64`, `[5604]:0xFC`, `[53D2]:3988`, `[0150]`,
  `D346`); `story_npc_hi/lo_nibble/pack/timer_tick/remap` (`0800:24C2` record transitions);
  `story_marker_append/clear_tagged/clear_tagged_id` (64-entry `D457/D497/D4D7/D517`). Wiring only:
  `battle.c` marker append, `bld.c` both marker clears, `world_anim.c` NPC countdown/remap call
  helpers; `Makefile`/`CMakeLists.txt` add `story.c`.
- **Map transition:** `[53D0]` has exactly 10 refs (all `mov es,[53D0]` at operands
  `0x5645,0x56B9,0x6785,0x681D,0x6833,0x688F,0x7302,0x75B7,0x849C,0x84BA`; only +0x30/+0x64/
  +0xFC). `+0xFC/+0x64` writers only (`0x6783 +0x64=0`, `0x681B +0xFC=0x0B`, `0x6831 +0x64=0x0C`,
  `0x84B7 +0xFC=AL=1`, `0x849C +0x64=AL=0`); `[5604]` 3 refs (`0x14787`/`0x1478C` write +0xFC=0x0B;
  `0x1602A/0x16056` read +0x30). **No read of offset 0xFC exists** (absolute/register-relative
  ES scan zero) → write-only; only residual caveat is aliasing through another pointer. MAP11 is
  selected by explicit `2DA8(n,cell)` at `0x14778` (`push 0xB; push 4`) + `[5604]:0xFC=0x0B`
  (`0x1478C`); other call sites `0xEA92` (n=0xE), `0x12C62`/`0x16044` (3×3 at `[56C4]+0x30`).
  `0800:2DA8` builds `MAP<n>.MTP` (`DS:0x5A5 "MAP"`/0x5A9 `".MTP"`), sets `[0150]=0x55,D346=0`,
  `n==0x0E`→0x21/1; first `n==0x0B`→`DESTRUCT.ICN` (`DS:0x5AE`), `w4FBC=1`, latch `3988=1`; any
  non-0xB with latch calls `0800:4621` restoring `BTTLTECH.ICN` (`DS:0xA9A`) and clearing 3988;
  MTP read always runs; only trailing `28CC(2)` conditional on n==1||n==0xB||signed n>=0xE (M4.4b1 correction; old skipped claim wrong). MAP11 MTP differs from MAP1 (building 0 `"Barracks"` vs
  `"Training Center"`, slot map `0x13…` vs `0x00…`, X/Y except slot0 zero).
- **Progress events:** full `1631:11AB` budget loop/formula and corrected property semantics (see
  §17.5); `1631:163E` starts `RNG&3` without span modulo and marks first unprotected nonzero byte
  with 0x80.
- **Tile/property:** `[0150]` has one writer pair (`0x8370`/`0x8376`, new-game 0x32/0) and one
  reader pair (`0x5E04/0x5E0C`, allowance); `2DA8` overrides per load. `D311` has one absolute EXE
  ref (`mov byte es:[D311],1` at `0x8ACC`). No post-raid tile-property table update found; `0x7AD`
  property window is already the battle-map mirror in `battle.c`.
- **Marker arrays:** `183B:27C9` append fields (`D497=(wordA|wordB)>>8`, `D4D7=wordA&0x7F`,
  `D517=wordB&0x7F`, counter wrap >0x3F→0); clear tag `(D457&0x7E)==0x7C` clears `D4D7/D497/D457`
  only — **D517 is never cleared**; arena adds `D497==0x8A`. `393C/3954` alias already in
  `battle.c` (`3954[i]==393C[i+12]`).
- **Flag roles (static exhaustive refs):** `D333` 6 readers (`cmp byte es:[D333],0` at
  `0x6D9E,0xA84E,0x1022A,0x11C28,0x12031,0x14050`) + 2 writers (`=1` at `0xDD9C`, `=AL` at
  `0x1447F`; other `33 d3` hits are `xor dx,bx`); `D335` 2 readers (`0x0217,0xC32B`) + 3 writers
  (`dec` `0x021F`, `=0x3F` `0xC5E3`, `=0` `0x14A0D`); `D33F/D340` as above; existing C already owns
  `D334`/`D33A`/`D335`/`D342`/`D343`/`D333/D330`.
- **NPC schedules:** `24C2` record semantics `D399` countdown (slot 0 clamps to 0xFF when
  `D339!=0`), zero stages waypoint `[D398>>4]`, arrival rearms `D399=RNG&0x1F`, clears position,
  remaps `D398=(old<<4)|lookup[old&7]`. Helpers wired into `world_anim_npc_24c2`; initial
  new-game records come from 8 RNG draws `b8=(dir<<4)|tail[dir]`, `b9=1` in 2DA8. 2026-12-27f:
  the real 1631:0006 world path step/blocker is ported, aliases 4024/4056/4014/4046 mirror
  4004/4036, 051B draws NPCs only when `b9==0`, and real MAP1 walk/arrival is verified (group 74).
  2026-12-27i: 051B relX lower bound is sign-extended imm8 `-0x73` (not `+0x8D`); `409A[16..23]`
  aliases `40AA`/`40A6[4..11]` = 0x10 → descriptor `0x10E` (8×8), with 24C2 stream ids (live
  slot4 0x14 → `0x112`); live forced-state render + settled slot4 state `0C5F/C017` pinned in
  `docs/world-map.md` §18 and `fixtures/runtime/world_npc_visible_v1.json`.
- **Tests:** new group 58 `selftest_story_state` (in-code vectors + file-backed checks); **58 OK**
  data/no-data; all 57 prior groups/26 BLD pins/fresh pins unchanged. Replay helper compile lists
  updated to link `story.c` (no behavior change).
- **Real play:** `--world MAP1`, `--new-game` (MAP1 frame, cursor, Jason panel), `--map MAP1
  --enter 0` TRAINING→HALT_FF, interactive SDL title→prompt→Yes→O15→world loop; ALSA warnings only
  (silent-safe); final framebuffer still carries first-time prompt behind window-4 text phase
  (full-screen repaint after O15 presentation OPEN).
- **OPEN:** reader of `[53D0]:0xFC/+0x64` none in EXE (aliasing caveat); full `2DA8` graphics
  body/3×3 map-number block/`[014C]` gate; `DS:2E38` source, `4586`/`E484` consumers, slot>7 OOB;
  per-map NPC schedule rows beyond MAP1 and natural live-original 24C2 walk frame sequence
  (forced render + settled state captured 2026-12-27i; `D398` high nibble =
  waypoint/Talk group, low nibble = cell/tail; new-game records are 8 RNG draws in 2DA8, closed
  2026-12-27f); `D311` reader identity; `D333` reader branches
  (traitor state machine); MAP11 tile-data diff beyond header fields; `D390` row meaning.

### M4.4b1 `0800:2DA8` refresh closure (2026-12-26, `743530c`, 69 OK)

- Full `0800:2DA8` body now decoded/implemented in `bld.c/.h` + parallel exact 1DE9 model in
  `loop.c/.h`; `[53D0]` 10 refs include static caller cell table `2965:0030`/EXE file `0x2B2B0`
  (sparse 256 B: nonzero at `0x28,4B,62,66,7D,8A,A6,B9,C2,CC,D5`). `2DA8` args `[bp+6]`=cell
  index `DS:0x170[arg6]`, `[bp+8]`=signed map-number word; `MAP<decimal>.MTP` filename; MTP
  read always runs, only trailing `28CC(2)` conditional; `28CC` = DOS drive-select INT21h AH=0Eh.
  MTP layout: 5 header, 0x80 NPC names, 0x100 building names, 4×0x20 tables X/Y/altX/altY, 0x10
  slot map, 0x08 tail8, 0x1000 raw tiles at +0x21D; ramp 0x90++ into DS:170[cell] at
  `(header[2]<<3)+header[1]` rows=`height>>3` cols=`width>>3` stride 8.
- GAME5 uses MAP5.MTP (32×32, 0x400 tiles), cursor `0x0215/0xC035` → exact codes
  `98 99 9a 9c 9d 9e 3e 3e 3c` (cells/prop 576/576, shadow centre 64/64, B0B intact); captured
  ev028 codes `9d 9e 9f 3e 3c 26 3f 39 27` = cursor `0x0220/0xC041` (block 2,4), not save
  cursor; fresh MAP1 exact 4DC7 order `104E(CC)→2DA8(4,1) ramp→1DA8/1886→1314` → codes
  `93 94 95 9b 9c 9d a3 a4 a5`; the legacy paint staging was corrected to this order
  2026-12-27 (fresh pins refreshed). Group 69
  `selftest_bld_2da8_full` 69 OK; all 68 prior/26 BLD/fresh/HUD/save/action pins unchanged;
  real SDL fresh/GAME5 overhead/Inspect + natural Allocate refusal without gdb staging (tracked
  saves untouched). HARNESS/OPEN: 32B3 load refresh full 2DA8 runs on mirror so M5.3a save/RNG
  pins preserved (ledger 8 draws; original would advance RNG/rewrite D390); EGA 00D1 counted;
  missing-file retry headless; non-EGA paths OPEN. World page-transition 0800:218F queue drain
  + `world_map_apply_raw` runtime table sync landed 2026-12-27 (71 OK; see viewport/memory-map
  Fresh page-transition sections).


### Fresh-new-game start correction (2026-12-27, 70 OK)

- `0800:051B` party layer uses `409E[i]=409A[4+i]` + `D562[i]=D55E[4+i]`; fresh
  `409A[4]=0x10` + 4DC7 `D55E[4]=0x96` → descriptor `0xA6` (8×8 on-foot) at (208,96).
  `409A[0]/D55E[0]` are story slots; the old "fresh sprite id 0" reading was wrong indexing.
- Exact map staging order `104E(w)→2DA8(4,1) ramp→1886→1314`; cursor block changes use
  `world_refresh_block_window` (104E + static-cell 2DA8 + 1886); `ov_exit` mirrors 2DA8 on
  the paint segment; SDL keeps/installs the `2FE8:0` attribute palette fold in-game.
- Live evidence: 11:55 planes raw chunky `FA1BAA06`/map `3622A872`/left `A50BCF3D` and
  `map_mcp.png` mapped full `3C775705`/map `20C3C435` both match our fresh 4-frame render
  64000/64000. Pins: map-only `DE4150AE`, overlay `89554320`, full `96CB3402`, panel
  `7DF2D70B`. Corrected city passability blocks old straight 23L+89D at prop 0x79; group 70
  `selftest_fresh_start` (70 OK); M3.2a fresh forced encounter places but 28DB no-engage
  (rounds/shots 0); M3.3a/3b real-map battle view pin `CC4C1847`.
