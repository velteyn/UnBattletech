# BLD Opcode Coverage

> Audit (2026-09-28; counts regenerated 2026-12-18 from corrected payload loader) of which `.BLD` bytecode opcodes the **26 shipped scripts actually contain**,
> versus what the docs specify and what the Godot interpreter implements.
> Generator: `tools/bld/opcode_coverage.py`.

## Method

1. **Load + decrypt**: raw file bytes 0-1 are LE payload length; bytes 2.. are copied to
   `3092:00A0` by `fn1F3D_063B`, then `fn0FDC_1D30` decrypts `0x2328` bytes at loaded
   segment offset `0xA0` (`((b + 0x29) & 0xFF) ^ 0xE9`). Loaded payload start = raw file
   offset 2; `fn0FDC_01C0` starts at `3092:00A0` (memory base `0xA0`). **Generator
   updated 2026-12-18:** `tools/bld/opcode_coverage.py` now decrypts `raw[2:]` and walks
   from payload start; counts below are the regenerated results (total 1827 slots).
2. **Linear walk** from loaded payload start (raw offset 2): bytes `< 0x80` = ASCII text;
   `0x80–0xE3` = structural marker (skip); `0xE4–0xFF` = opcode (+ operand bytes, table below).
3. Count each opcode slot and the files it appears in.

Because it is a linear walk (no jump/conditional following), counts are a **superset** of what a given
playthrough executes; the *presence* per file is what matters here.

## Opcode table (0xE4–0xFF = 28 slots)

Operand sizes verified against Reko `fn0FDC_01C0` (+ r2 machine code); see
[`bld-bytecode.md`](bld-bytecode.md) for the dispatch table.

| Op | Name | Operand | Seen | #Files | C# `ExecuteOpcode` |
|----|------|---------|-----:|-------:|--------------------|
| `0xE4` | PLAY_SOUND (was WRITE_CHAR) | 1 | 33 | 3 | impl |
| `0xE5` | ADD_CREDITS | 2 | 1 | 1 | impl |
| `0xE6` | SET_CURSOR_XY | 4 | 3 | 1 | impl |
| `0xE7` | CMP_CURSOR_X | 4 | **0** | **0** | impl |
| `0xE8` | RNG_CHECK | 3 | 2 | 2 | impl |
| `0xE9` | CALL_ROOM_HANDLER | 1 | 3 | 3 | impl |
| `0xEA` | COND_STATE_ACTION | 2 | 20 | 8 | impl |
| `0xEB` | CHECK_FLAG_EB | 2 | 1 | 1 | impl |
| `0xEC` | CHECK_FLAG_EC | 2 | 1 | 1 | impl |
| `0xED` | UNIT_CHECK_LOOP | 4 | 6 | 3 | impl |
| `0xEE` | SPEND_CREDITS | 2 | 8 | 5 | impl |
| `0xEF` | CHECK_CREDITS | 4 | 9 | 6 | impl |
| `0xF0` | SET_TEXT_CURSOR (was MARGINS) | 2 | 13 | 5 | impl |
| `0xF1` | ADD_TO_STATE | 2 | 5 | 3 | impl |
| `0xF2` | WAIT_DELAY (was ROOM_DESCRIPTION) | 0 | 200 | 26 | impl (`FlushText`) |
| `0xF3` | SHOP_INTERACTION | 1 | 8 | 4 | impl |
| `0xF4` | SET_STATE_VALUE | 2 | 74 | 20 | impl |
| `0xF5` | SHOP_DISPATCH | 1 | 93 | 20 | impl |
| `0xF6` | CHECK_CONDITION | **2** | 17 | 11 | impl (predicate TODO) |
| `0xF7` | STATE_COND_CHECK | **3** | 88 | 20 | impl |
| `0xF8` | JUMP_FORWARD | 2 | 167 | 17 | impl |
| `0xF9` | JUMP_INDEXED | 1 | 28 | 14 | impl |
| `0xFA` | WINDOW_FRAME (was DRAW_SPRITE) | 1 | 31 | 26 | impl |
| `0xFB` | ADVANCE_INPUT | 0 | 236 | 26 | impl |
| `0xFC` | RENDER_TEXT | variable | 426 | 26 | impl |
| `0xFD` | CLEAR_WINDOW (was SET_FONT2) | 0 | 237 | 26 | **no-op** |
| `0xFE` | SELECT_WINDOW (was SET_FONT) | 1 | 39 | 26 | **no-op** |
| `0xFF` | STOP_INTERPRETER | 0 | 78 | 26 | impl |

**Distinct seen: 27 / 28.** Only `0xE7` (CMP_CURSOR_X) was not observed. It is implemented in the
original (`l0FDC_0504`) and in the C# interpreter, but the shipped scripts do not appear to use it
(menu/cursor dispatch is done via `0xF3`/`0xF9` instead). Treat as "unused in corpus", not "removed".

## Findings

1. **Doc bug fixed — `0xEB`/`0xEC` operand size.** `bld-bytecode.md` said "0 bytes" (skip forward).
   Both take a **2-byte WORD absolute jump target**: Reko `l0FDC_047A`/`l0FDC_0487` →
   `jmp l0FDC_02CB` → on flag==0 `l0FDC_0567` does `add word [bp-0Ah], 2` (skip 2), else reads the
   WORD as the new ip. Confirmed in r2 machine code (skip path `0000:8327: add word [bp-0xa], 2`).
   The C# interpreter and `AGENTS.md` already had this right.

2. **"26 opcodes" is wrong.** The opcode range is `0xE4–0xFF` = **28 slots**; **27 appear** in the
   corpus. Earlier docs conflated "slots" with "opcodes used".

3. **`0xF6`/`0xF7` operand sizes + C# bodies fixed.** Reko `fn0FDC_01C0`:
   - `0xF6` CHECK_CONDITION (`case ~0x09`) takes a **2-byte WORD target only** (no index byte), and is
     really a **Yes/No prompt**: `fn0800_1A13(1)` returns **1=Yes / 0=No** (Y/y → 1, N/n → 0,
     Space/Enter → keeps the default 1). Jump when Yes. `bld-bytecode.md` said "0 bytes"; the C# read a
     phantom index byte (misaligning the stream after every `0xF6`) and never branched. **Fixed**: 2-byte
     operand + Yes/No prompt (reusing the BLD menu path) → jump on Yes, continue on No. The 26 scripts'
     `0xF6` sites are all Yes/No questions ("Will you buy this armor?", "Do you want to try?", …).
   - `0xF7` STATE_COND_CHECK (`case ~0x08`) takes **1 byte (D30C index) + 2-byte WORD target**; jump
     when `D30C[index] != 0`, else skip. `bld-bytecode.md` said "1 byte"; the C# read the index but
     **never consumed the target word** on the true branch (misalignment). Fixed.

4. **`tools/bld/decode_bld_interp.py` is STALE/LEGACY.** It walks the **raw** file
   from **raw offset 8** *without decrypting*, so it treats encrypted payload bytes as
   bytecode and dispatches on **encrypted** opcode bytes. Do not use it for opcodes, jump
   targets or traces; use `opcode_coverage.py` (fixed 2026-12-18 to decrypt `raw[2:]` /
   walk payload offset 0, skipping inline F3/F9 tables) and `bld_json_converter.py`
   (26/26 byte-identical round-trip; `verify_bld_tools.py`).

5. **The Godot interpreter's `default` branch is unreachable** for `0xE4–0xFF` (all 28 are
   `BldOpcode` members), so the README's "unknown opcodes are silently skipped" is imprecise: the
   silent skips are unmapped bytes `< 0xE4` (structural markers, by design). Nothing in the opcode
   range is dropped.

## Recommendations

- Keep `bld-bytecode.md` as the operand/semantics source of truth; it now matches Reko+r2.
- Add a C# unit test that asserts every opcode byte present in the corpus is handled (guards future
  `default` hits) and, ideally, that the interpreter's operand sizes match this table.
- Port the tooling note: deprecate `decode_bld_interp.py`'s trace for control-flow claims.
