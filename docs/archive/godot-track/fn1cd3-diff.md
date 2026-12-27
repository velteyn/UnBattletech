# Fn1CD3 (cases `0x01–0x2F`) — Reko vs rebuild, verified 2026-12-11

> **ARCHIVED 2026-12-27 — historical Godot 4/C# track (frozen 2026-12-17).**
> This document is kept for provenance only. The active reconstruction is the C99 track:
> [`btech-c/PLAN.md`](../../../btech-c/PLAN.md), [`btech-c/README.md`](../../../btech-c/README.md),
> [`docs/WIP.md`](../../WIP.md). Relative links below were adjusted for the archive path.

Method: bulk-evidence sweep over `reko/segments/UNBTECH_1CD3.c` + `BattleTechCHI/Scripts/BLD/Fn1CD3Dispatcher.cs`
(`tools/analysis/pack_corpus.py` → `corpus/shop-cases.txt`), then tier-2
verification of every load-bearing claim against both sources. Two evidence
grades: **VERIFIED** (both sides read directly) and **REPORTED** (bulk-reader
output consistent with existing docs, spot-check before implementing).

## VERIFIED diffs (implementable as Track-2 work orders)

### Interpreter-level (BldInterpreter.cs vs Reko fn0FDC_01C0)

| Opcode | Reko (verified) | Rebuild | Verdict |
|---|---|---|---|
| ED `UNIT_CHECK_LOOP` | idx + thresh + LE target (4B); `C618[slot*0x11+idx] >= thresh` over 8 slots; match → jump | reads 1 WORD, drops the jump | **BUG: desync class** |
| EF `CHECK_CREDITS` | value word + conditional LE target (4B); 32-bit `tD372:tD370` compare | reads 1 word, logs FAIL, never branches | **BUG: same desync class** |
| F9 `JUMP_INDEXED` | `target = base[sel*2]`, **no clamp at the indexing site** | scan-ahead + clamp to `maxEntries` (fallback 9) | divergence on >scanned menus (needs menuId option counts to settle) |
| F3 | `sbyte` sign-extend of state Val, computed target | same (`(sbyte)StateArray[idx]`) | match (bulk-reported, matches code) |
| EA `COND_STATE_ACTION` | calls `fn0800_48B7(cond, action)` | emits `WorldMapReinitRequested`, drops the call | **dropped call** |
| F6 | Yes/No via `fn0800_1A13(1)` + conditional jump | Yes/No dialog, same control flow | match (prompt differs: blocking call vs event) |
| F7 | idx + conditional LE target (verified `case ~0x08`) | same (`_ip = scJump` / +2) | match |
| F8 | absolute target (verified against usage) | absolute `_ip = word` | match |
| E5/EE | 32-bit `tD370[:tD372]` arithmetic (add uncapped; EE checks high word, zeroes both on underflow) | single-int `Credits` with `Mathf.Max(0, …)` clamp | **32-bit commerce dropped** |
| F5 return | calls `fn1CD3_0004`, ignores word16 return | consumes `GameMode?`, may `SetMode`+`Finish` | divergence (mode change is rebuild-level) |
| F2 | `fn1F3D_086A` delay 0x32 + key/display wait (not text render/flush) | `FlushText()` only | **divergent harness flush; no original text render** |
| FC | `fn1E56_03F5` string render + advance past string | flush + wait, no advance | structurally different (rebuild drives text itself) |

### Case-level (Reko fn1CD3_0004 vs C# Dispatch) — VERIFIED

- **`0x09` armour repair**: price dx:ax from **`[0x4F26]/[0x4F28]`** (indexed by `w0178`, or `w0168` if `bD316≠0`; **no minus 1** — corrected 2026-12-19 against binary/Reko; only 0x0B decrements); 32-bit funds check vs `tD372:tD370`; deduct; `bD317=1`; display via `fn1631_1FDF`; restore via `fn0FDC_13DE(slot, 4DDB[type])`. (Corrects the step-2 note that mis-attributed the `0x4F44/0x4F46` table here — that one is 0x0B's.) C# still runs the old flat-50 hospital heal: **implementing this case is open Track-2 work**.
- **`0x0B` buy-with-unit-select**: index from `w0198` (+`w01A8+6` if `bD318==6`, +`w01B8+9` if `==9`); price dx:ax from **`[0x4F44]/[0x4F46]`**; 32-bit check; deduct; `bD317=1`; `fn1631_1FDF`; equip via `fn0FDC_15E6` (NOT `13DE`). C# does shop price + `0x1A=0`.
- **`0x18` hospital heal**: free `fn1431_000A(0)` when `bD326==0`; else price `0x4F6E[bD326]` (50/100/150/200/400/600/750), 32-bit check, deduct, `fn1431_000A(D326)`; on failure print + `tD370 += 0x19`. C# flat-100 + heal-4.
- **`0x23` arena/room combat setup** (NOT new-game init): `bD55E` config, `fn0800_48B7`, `fn11B8_137F`, `fn0FDC_0629(8)`, clear loop, `w014A`-gated `bD334`, story-slot copy, `wE48E=0`. C# `NewGameInit` (credits=1500 + wipes) is the old mislabel, still live in code — replacing it is a Track-2 behavior change (do NOT flip without a playtest path).
- **`0x29` combat heal**: per occupied slot heal to `min(current, (6|7)*b0001)`; if `bD31A!=0`, `fn0FDC_15E6(0x0D)` or `0x0D-(RNG&1)`. C# sets `UnitStatus[0..3]=1`.
- **`0x2A`**: 8× save `tA44B/tA44D` → `0x4024/0x4056` words + `D390/D392`, `bD399=i`, `bD398=0x77`, then ONE `tA44D++`. C# increments cursorY per iteration (drift +7) and invents stock seeding.
- **`0x2B`**: entry0-only refresh from source tables + `bD398=0x70`, `bD399=0xFF`. C# invents a PRNG fluctuation.
- **`0x0F/0x15` equip**: `tD370-=500`, `aC618[5|6][slot]++`, `bC623[1][slot]|=0x01|0x02`, `bD31A=1` on success (+`fn1631_1FDF` display), `=0` on failure. C# only Credits-=500 + `0x1A` toggle.
- **`0x20` complex equip**: per-unit cost `(max-current)×unit price` from table + `bC620[2][slot]++` + `tD370 -= b4F3E`-style deduction. C# flat 500.
- **`0x1B/0x2E`**: shared 4-entry `bD55E` loop (0x00, 0x92 where `party[i]!=0x4C`) then `fn1467_0002(0)`. C# only zeroes one `StateArray[0x5E]`.
- **`0x28`**: `fn11B8_152F` then `bD334=1` ONLY if `w014A==0`. C# sets `0x34=1` unconditionally.
- **`0x25`**: `w014A=0`, first unit slot `bC614=0xFF`. C# clears all `StorySlots[0]` (wrong slot, and misses the flag).
- **`0x24/0x26/0x27/0x2C/0x2E/0x2F/0x10/0x12-0x14/0x19/0x1A/0x1E/0x1F`**: match or trivially equivalent (reads map to display/events; flag writes match modulo the `TrainingComplete`/`Milestone`/`0x50`/`0x51` aliases, whose equivalence is UNKNOWN — `StateArray` mapping not in corpus).
- **`0x0C`**: single call `fn0FDC_17B9`; C# returns null (no-op). Dropped call.
- **`0x0D`**: recurses `fn1CD3(0x0E)`, builds 8-slot menu, `bD31A` from `fn1E56_0B5E(0x17)`. C# sets `0x1A=0` + raises `StatsScreenRequested`.
- **`0x0E`**: counts `bC614[1..7] != 0xFF` → `bD31A`. C# counts `UnitStatus[0..7] != 0`.
- **`0x11`**: counts 4 story slots (`bC724[i] != 0xFF`). C# counts all `StorySlots` with `StatusByte != 0xFF`.
- **`0x16`**: stores `bC623[1][bD31A] & 0x02` (value 0/2) in `bD31B`. C# stores `(DerivedAttr>>1)&1` (0/1) — off by the low bit.
- **`0x1C`**: saves `bC724→D452[0..3]`, clears 4 slots, `aC664=8`, `bC620=8`. C# sets `StatusByte=0xFF` on all slots.
- **`0x1D`**: counts `D452[i]` in `0x41..0x5A` over 4. C# counts `StatusByte<0x80` over all.
- **`0x21/0x22`**: single calls `fn0FDC_1C9B` / `fn0FDC_1A26` — PARTIAL (C# reimplements internals the corpus can't verify; treat as open).
- **`0x2D`**: full viewport transition (`w4FBC` switch, `fn0800_28CC`, `fn1F3D_*`, `fn207F_1FBE`, `fn0800_4CAC(1)`). C# only returns `GameMode.Combat` (transition visuals unimplemented).
- **`0x2F`**: decrements `bC623` if >5; C# decrements `StateArray[0x23]` — field equivalence UNKNOWN.
- **`0x06`**: renders credits + counts nonzero `aD374` into `wE482`; C# fills `StateArray[0x18..]` + sets `0x14=0` (no Reko counterpart — invented).
- **`0x04`**: Reko draws 3 slots (`fn207F_3BB6`/`fn1F3D_00D5`); C# writes `C618`-indexed `StateArray[0x18+i]` + draws nothing (invented state writes).
- **`0x05/0x07/0x08`**: Reko amount menus (`fn1E56_0B5E(7)`), 32-bit clamp, `aD374`/`dwD370` updates, `bD315=1/0`, `fn0FDC_19E1` drop; C# shop-price path + invented `InventoryQuantities`, no `bD315`.
- **`0x19/0x1A`**: Reko only `bD450=1` / `bD451=1`. C# adds `TrainingComplete`/`Milestone` + `StateArray[0x50]/[0x51]` (alias UNKNOWN).

## Open (needs original-side or live work, NOT safe to implement from this file)

- `0x21/0x22` internals (single-call bodies unverified).
- F9 jump tables longer than the scan-ahead rule (menu option counts unknown).
- 11 table-less F9 sites (truly table-less vs truncated scan).
- F7-operand landing (ARENA `@0x39E→0x0127` bypasses one F5 dispatch — verified mechanism, intent open).
- JAIL F6 backward chain (lands on an F8; chained jumps verified valid, no action needed — recorded to close the question).
- No-MAYOR-ED confirmed (7 sites: HOSPITAL×4, HUT×2, REPAIR×1).
- 0x23 replacement, 0x09/0x18/0x20/0x29/0x2A/0x2B price/heal logic, desync-class opcodes (ED/EF): all Track-2 with the exact original behavior above.
