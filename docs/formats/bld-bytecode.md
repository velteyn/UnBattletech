# .BLD Bytecode Specification

## File Layout (corrected 2026-12-18)

All 26 shipped `.BLD` files have the same real layout:

```
raw file offset 0..1 : LE u16 payload length (== filesize - 2 for all 26 files)
raw file offset 2..  : encrypted payload; decrypts byte-for-byte to the
                       bytecode stream + inline text
```

There is **no plaintext header/signature/content-type field.** What older notes
called an 8-byte header (`ee c6 eb ea` at raw 2-5, `c0 ec`/`c0 f5` at raw 6-7)
is simply ciphertext: decrypting from raw offset 2 yields the common prologue
`FE 06 FD FA 00` (window-6 load `1E56:0281(6)`, window clear `0388`, frame
`0004(0)`), followed by `FC` (render text) or `F7` etc. `EE C6 EB EA` decrypts
to `FE 06 FD FA`; `C0 EC`/`C0 F5` decrypt to `00 FC`/`00 F7`.

**Loader chain (verified against Reko + raw bytes):**

1. `fn1F3D_063B` (`1F3D:063B`, `reko/segments/UNBTECH_1F3D.asm:1071-1119`) opens
   the file, reads 2 bytes into a local length word, then reads that many bytes
   from raw offset 2 into destination `3092:00A0` (`fn0FDC_1D30` passes dest
   offset `0xA0`, segment `3092`).
2. `fn0FDC_1D30` (`0FDC:1D30`, `reko/segments/UNBTECH_0FDC.asm:3246-3335`)
   decrypts `0x2328` (9000) bytes starting at **loaded segment offset 0xA0**
   (`es=[54B4]; mov al,es:[bx+0xA0]`) with
   `dec(b) = ((b + 0x29) & 0xFF) ^ 0xE9`. Because the loaded payload starts at
   3092:00A0, this decrypts the payload from **raw file offset 2**, not raw file
   offset 0xA0. All 26 payloads are <= 8499 bytes; the original's loop also
   reads 0x2328 bytes past short files (stale segment memory).
3. `fn0FDC_0008` (`0FDC:0008`) calls the interpreter `fn0FDC_01C0` with pointer
   `3092:00A0` (`mov ax,0A0h; mov dx,3092h`). `_ip = 0` is therefore payload
   start = **raw file offset 2**.

**Critical correction:** older notes conflated memory/segment offset `0xA0` with
raw file offset `0xA0`. Raw `file[0xA0]` is payload offset `0x9E` (mid-stream:
BARRACKS raw[0xA0:] decrypts mid-sentence "don't really feel like sleeping…",
whereas payload[0] is `FE 06 FD FA 00 FC "You are in the cadet barracks…"`). The
old C harness had the same off-by-0x9E error and skipped the first 0x9E payload
bytes; `btech-c` now stages payload at `BLD_BASE=0xA0` faithfully (see
`bld_load_raw`), with all 26 replay pins regenerated. The JSON/coverage/story
tools were also fixed 2026-12-18 (`tools/bld/bld_json_converter.py`,
`opcode_coverage.py`, `extract_story.py`; verify with
`python3 tools/bld/verify_bld_tools.py`): they decrypt payload from raw offset 2,
parse from payload offset 0 (no `rawmeta`), use truthful container metadata
(`raw_size`/`payload_len`/`prefix_hex`, `has_plaintext_header:false`), and
round-trip all 26 files byte-identically. F3/F9 inline table lengths still use
the scan-ahead heuristic (`LE word < payload length`); exact runtime table
length depends on menu/state and is not statically proven.

## Core Architecture

> **Byte domains (updated 2026-12-18).** On disk, raw bytes from offset 2 onward
> are **encrypted**; bytes 0-1 are the LE payload length. At load the payload is
> copied to `3092:00A0` and `fn0FDC_1D30` decrypts `0x2328` bytes in place from
> the payload start with `b = ((b + 0x29) & 0xFF) ^ 0xE9`. The interpreter
> (`fn0FDC_01C0`, jump table at `0FDC:0x5B1` = file `0xB771`) and every table
> below operate on **decrypted (game-domain)** payload bytes, with `_ip` offset
> from payload start (raw file offset 2). **Text decoding rule (2026-12-15):**
> decrypted bytes `<0x80` are literal ASCII (see `file-formats.md` § Text
> decoding); the old post-decrypt substitution table was the decrypt function
> tabulated and is dead. The converter, coverage, and story extractor were fixed
> 2026-12-18 to decrypt raw[2:] and read literal ASCII; `STORY_TEXT.txt` now has
> clean openings and correct spellings (`equipment`, `quite`, `request`,
> `question`; no `gswipmgnt`/`ouite`/`reouest`). Old converter artifacts from
> the raw-0xA0 tooling (unscanned inline F3/F9 table bytes, half double-mapped
> runs, dropped first 0x9E payload bytes) are retired. Gaps at F5 `0x24`/`0x26`
> sites (`It seems that … was a Kuritan…`, JAIL) are runtime name insertions, and
> MAYOR's newspaper reads interleaved only because two printed columns
> linearize — all complete in-game. F9 jump tables decode to explicit `jumptable`
> blocks (scan-ahead heuristic; see caveat above). Historical converter note:
> before the decrypt fix the converter walked raw bytes, so raw `F3`→game `F5`
> (SHOP_DISPATCH), raw `E7`→game `F9` (JUMP_INDEXED), raw `E9`→game `FB`
> (wait-key), raw `F5`→game `F7` (STATE_COND_CHECK), raw `F7..FF`→game markers
> `C9..C1`. Decrypt first (`dec(b) = ((b+0x29)&0xFF)^0xE9`, from raw offset 2),
> then read literal ASCII. Game-domain `F5` cases re-derived by decrypt-scan
> (all ≤ 47): ARMOR 9,10,12-14,31,32; HOSPITAL 10,12-14,21-26 (incl. heal
> `0x17`+`0x18`); REPAIR 10,12-20,29,44 (incl. mod buys `0x0F`); ARENA
> 12,14,17,27,29,33-35; COMSTAR 6,7,8,12; TRAINING 1,2,3,12,43; THEATER 42
> (`0x2A` position save — theater-only ✓; TRAINING 43=`0x2B` restore — training-only); ENDMECH 45; WEAPON2 14,41; WEAPON 10-12;
> CITADEL 4,5,12; JAIL 36-40; MAYOR 14,47; PARTY 30; LOUNGE 12; BARRACKS 12;
> BARRACK2 14; CLOTHES 10; GARAGE 10,17,28,46. Game-domain `E9`
> (recruit) sites: ARENA(9), CLOTHES(2), HOSPITAL(6), JAIL(4), REPAIR(5).

The .BLD file is processed by a **three-layer interpreter system**:

```
Layer 1: fn0FDC_0008 (0FDC:0008)
  Entry point. Loads BLD data, calls fn0FDC_1D30 to prepare data buffer,
  then calls fn0FDC_01C0 and fn1CD3_0004.

Layer 2: fn0FDC_01C0 (0FDC:01C0)
  Game-logic bytecode interpreter. Handles opcodes 0xE4-0xFF.
  Bytes 0x00-0x7F are NOT opcodes (literal text bytes, skipped by the
  interpreter loop — rendered later by fn1E56_03F5 on opcode 0xFC).
  Bytes 0x80-0xC3 enter switch but match no cases (no-ops: includes
  narrative markers 0x9E/0x9C/0x9B/0xBB/0xAA and prefix 0xC0).

Layer 3: fn1CD3_0004 (1CD3:0004)
  Room/building interaction dispatcher. 47-case switch (cases 0x01-0x2F).
  Handles building entry/exit, shop buy/sell, inventory, combat,
  healing, story flags, party management.

Layer 4: fn1E56_03F5 (1E56:03F5)
  Text renderer. Formats text with word-wrapping, line breaks, margins.
  Handles control codes: 0x0D=newline/flush; 0x02 flush then next byte→background;
  0x06 flush then next byte→foreground; 0x09 flush then next byte→cursor X; 0x13 pad
  to column operand; 0x20 word-wrap/space; 0x00 end; bit7 masks to 7-bit char and sets
  stop-after-this-character (not inversion). See viewport.md "Window/menu UI engine".
```

### Execution Flow

```
1. fn0FDC_0008 is called with a BLD file index
2. fn0FDC_1D30 prepares a bytecode buffer from the BLD data
3. fn0FDC_01C0 reads through the buffer byte-by-byte - the loop at
   0FDC:01D1 reads one byte at a time, checking each byte:
   a. If byte < 0x80: not an opcode — literal text byte, skipped by the
      interpreter loop (rendered later by fn1E56_03F5 on opcode 0xFC)
   b. If byte >= 0x80: enters switch statement
      - 0x80-0xC3: no matching case, falls through (no-op, bytes like
        0x9E/0x9C/0xBB/0xAA/0xC0 are STRUCTURAL MARKERS at this layer)
      - 0xE4-0xFF: actual opcodes with handlers
   c. When opcode 0xFC is hit, calls fn1E56_03F5 to render text
   d. When opcode 0xFF is hit, exits the interpreter loop
4. After fn0FDC_01C0 returns, fn1CD3_0004 is called with a dispatch
   value (usually bD30C, the room/building type index) to handle
   higher-level room interaction logic
```

## The `c0` Prefix is a Structural No-Op

`0xC0` enters the switch at `fn0FDC_01C0` but matches NO case. It is
a **pass-through structural marker** that separates narrative text from
control bytecodes. The actual control opcode is the byte AFTER `c0`
(e.g., `e8`, `f3`, `e7`, `f2`), which IS handled by the interpreter.

So in the BLD data, a sequence like:
```
9c [text] c0 e8 2f bf ec [more text]
```
Works as:
1. `9c` = narrative mode marker (no-op at this layer, handled higher up)
2. `[text]` = literal text bytes (decrypted ASCII, skipped by the interpreter loop)
3. `c0` = structural marker (no-op at this layer)
4. `e8` = conditional check opcode (HANDLED by interpreter)
5. `2f bf` = operand (state ID to check)
6. `ec` = block terminator (checks flag bD450)
7. `[more text]` = conditional text (displayed if condition matches)

## Game-Logic Bytecode: `fn0FDC_01C0` Opcodes (0xE4-0xFF)

### Opcode Dispatch Table

| Byte | Signed | Reko Case | Name | Operand | Description |
|------|--------|-----------|------|---------|-------------|
| `e4` | -28 | `~0x1B` | PLAY_SOUND | 1 byte | Read byte operand (`cbw`), call `0800:19BF(id)` → `1FC5:0002(id)` iff `[015C]!=0` (sound sequencer), not a text character (`0FDC:0599`). Current C harness still labels E4 WRITE_CHAR and appends operand to legacy text (pins); verified path emits `BLD_EV_SOUND` via event sink (loop bridge records no-op, sound driver not ported). |
| `e5` | -27 | `~0x1A` | ADD_CREDITS | 2 bytes (LE) | Add signed value to `tD370` (C-Bill credit counter). Uses `fn0FDC_19F6` for sign-extension. Calls `fn1631_1FDF` (state update). |
| `e6` | -26 | `~0x19` | SET_CURSOR_XY | 2×2 bytes (LE) | Set cursor X (`tA44B`) and Y (`tA44D`). Each is a 2-byte signed value from buffer. Uses `fn0FDC_19F6` for sign-extension. |
| `e7` | -25 | `65511` | CMP_CURSOR_X | 4 bytes (2×LE) | Read 2-byte comparison value from buffer, compare with `tA44B` (cursor X = menu selection). If equal: read next 2 bytes as LE jump target (absolute offset in BLD data buffer) and jump. If NOT equal: skip 2 bytes (advance past jump target). Used in shop menu option dispatching. Typically preceded by `c0` structural byte. |
| `e8` | -24 | `~0x17` | RNG_CHECK | 3 bytes (mask + LE target) | Call `fn207F_0BC0` (RNG). Mask result with operand byte; if `(draw & mask) != 0`, jump to the 2-byte LE target (C checks target <= end), else advance 4 bytes total (`0FDC:04E2`). |
| `e9` | -23 | `~0x16` | CALL_ROOM_HANDLER | 1 byte | Read 1-byte operand, call `fn11B8_0D58` with it (`0FDC:04CC`). M4.3a `42e2687`: opt-in `BldRoomHandlerCb` host hook receives the handler byte; default keeps legacy trace/record-only; operand always consumed. |
| `ea` | -22 | `~0x15` | COND_STATE_ACTION | 2 bytes (cond+action) | Read cond+action bytes (both consumed always); `0FDC:0494` calls `0800:48B7(cond,action)` iff `[5462]:3938 == 0`. M4.3a `42e2687`: `BldCondActionCb` hook receives `(cond,action)` only when `BldState.cond_block==0`; legacy trace/record-only preserved. |
| `eb` | -21 | `65515` | CHECK_FLAG_EB | 2 bytes (LE target) | Check `bD451`. If set, jump to the 2-byte WORD target; if 0, skip the 2 bytes. |
| `ec` | -20 | `65516` | CHECK_FLAG_EC | 2 bytes (LE target) | Check `bD450`. If set, jump to the 2-byte WORD target; if 0, skip the 2 bytes. |
| `ed` | -19 | `~0x12` | UNIT_CHECK_LOOP | 4 bytes (idx, thresh, LE target) | Loop 8 unit slots (`aC614`, stride `0x11`): skip empties (`C614==0xFF`); compare **signed** `C618[slot·0x11+idx]` (record byte `+4+idx`) against signed `thresh` (`0FDC:041A..0473`, bytes: `mov al,es:[bx+0C618h]; cbw; cmp ax,[bp-4h]; jl` at file `0xb61a`). **Match → jump to LE target; no-match → continue past target** (target is not validated on no-match). Verified sites HUT/HOSPITAL/REPAIR: HOSPITAL `[6,1],[6,3],[4,244],[6,3]`, HUT `[5,4],[6,4]`, REPAIR `[5,3]`; thresholds ≥244 act as disabled checks. C `btech-c` implements 8-slot staging (`bld_units_clear/set/load`, `bld_unit_record`) and signed predicate; `BldInterpreter` rebuild gap (reads only WORD, drops branch) remains a Godot Track-2 note. |
| `ee` | -18 | `~0x11` | SPEND_CREDITS | 2 bytes (LE) | Read 2-byte signed value. Deduct from `tD370`. If `tD372` (credit high word) < 0 or (=0 and value > tD370), set all to 0. Calls `fn1631_1FDF`. |
| `ef` | -17 | `~0x10` | CHECK_CREDITS | 2 bytes value + 2-byte LE target (verified vs Reko `case ~0x10`: value word, then 32-bit `tD372:tD370` compare via helper; affordable → jump to target, else +2 skip) | Read 2-byte signed value. Compare 32-bit `tD372:tD370`: `tD372 < 0`, or (`tD372 == 0` and value > `tD370`) → skip the 2-byte target (insufficient funds); else jump to LE target. Rebuild gap (2026-12-11): `BldInterpreter` reads only the value word and never branches (logs FAIL) — same desync class as ED. |
| `f0` | -16 | `~0x0F` | SET_TEXT_CURSOR | 2 bytes (`cbw` each) | Read two signed bytes; set text cursor X (`2A0F:3748`) and Y (`2A0F:374E`) (`[5468]/[546A]=2A0F`; `0FDC:0367`). **Not text margins.** |
| `f1` | -15 | `~0x0E` | ADD_TO_STATE | 2 bytes | Read 2 bytes: byte1=index into state array at `D30C`, byte2=value to add. `state[index] += value`. State array is indexed by byte from `DS:0x545C->bD30C` offset. |
| `f2` | -14 | `~0x0D` | WAIT_DELAY | 0 bytes | Call `1F3D:086A`: `1F3D:0006(0x32)` = 50 vertical-retrace frames (1 tick = 1 display frame via `207F:0B40`), then `0800:2A2B` drains all pending keys (`1F3D:002F`/`0259` while kbhit/`[3938]`). **No text render/flush** (`0FDC:0337`); C harness flush/yield is legacy. Opt-in `BldLink` (a4b4f57) counts 50 retraces and drains keys (`bld_link_drain`, `0800:2A2B` / `1F3D:002F`+`0259`), default NULL keeps pins. |
| `f3` | -13 | `~0x0C` | SHOP_INTERACTION | 1 byte | Read 1 byte as index into state table `bD30C[index]`; sign-extend (`cbw`), `<<1`, table WORD at `base + ip + 2 + state*2` (`0FDC:0311`; after index byte `bp-0Ah` is op+2 — C fixed from `ip+1` 2026-12-18, exposed by corrected payload loader; CITADEL/TRAINING previously hit bogus targets). |
| `f4` | -12 | `~0x0B` | SET_STATE_VALUE | 2 bytes | Read 2 bytes: byte1=index into `D30C` state array, byte2=value to set. `state[index] = value`. |
| `f5` | -11 | `~0x0A` | SHOP_DISPATCH | 1 byte | Read case byte, call `1CD3:0004(case)` synchronously (`0FDC:02D3`), ignore return, continue; no text flush. C `BldDispatchCb` + `bld_dispatch_state` implement pure-state slice A (`0E,10,11,16,19,1A,1C,1D,1F,25,2F`; `BLD_YIELD_DISPATCH` for wait return) and text/display slice B (`02,04,0A,24,26`; events PRINT/WINDOW_FG/DRAW_TEXT) plus slice C state/UI (`03,0F,15,17,1B,2A,2B,2E` state writes; `12,13,14,27,28,2C` BLD_EV_UI requests) plus slice D1 shop/training (`05,06,09,0B,0D`; PRINT/UI/DRAW_TEXT, menu_sel staging) plus slice D2 (`07,08` stock trading via number_cb/menu 7, `20` armour repair via yes/no + nested 0x0A; draw_col staging) plus room push/pop `21/22` (story/unit backup+LOCUST template+1467:0B98 party menu) plus hospital `18`/1431:000A plus heavy `01` (static templates, UI 48B7/1732/0629, 24 passes), `29` (equip swap/HP clamp + 0FDC:15E6), `0C` building-talk/activity/bump flow (map4602/npc_name/bldg_name staging, menu 0x14, one conditional RNG), `1E`/`2D` UI delegation (11B8:104E / 1CD3:2D transition with w4fbc 0→1), and `23` arena setup (prefix + D32F normal/escape state split + story matrix + 0FDC:1B41/UI delegation; models 48B7 and 137F single raw RNGs); public `bld_room_restore` = 0FDC:1B41; NULL callback keeps legacy harness/pins. All 47 cases 0x01..0x2F have implemented bodies; delegated UI sub-bodies/RNG remain OPEN. |
| `f6` | -10 | `~0x09` | CHECK_CONDITION | 2 bytes (LE target) | **Yes/No prompt** (`fn0800_1A13(0x01)`: 1=Yes, 0=No). Jump to the 2-byte WORD target on Yes; skip it on No. |
| `f7` | -9 | `~0x08` | STATE_COND_CHECK | 1 byte + 2 bytes (LE target) | Read 1 byte as index into `D30C`. If `state[index] != 0`, jump to the 2-byte WORD target; if 0, skip the 2 bytes. |
| `f8` | -8 | `~0x07` | JUMP_FORWARD | 2 bytes LE | Read 2-byte WORD → absolute jump target (new IP = word value). Confirmed absolute (not relative) from Reko: `ip = fn0FDC_05F7(segment:(base+ip))`. |
| `f9` | -7 | `~0x06` | JUMP_INDEXED | 1 byte | Read 1 byte menuId, call `fn1E56_0B5E(menuId)` → selection index. Read WORD at `base + ip + 2 + index*2` (`0FDC:0268..028C`, file `0xb428..0xb457`: call `0B5E` at `0xb436`, word read via `05F7` at `0xb44f`) → new IP (absolute). **Original performs no table-length scan, no `maxEntries` clamp, no bounds check**; scan-ahead is only a rebuild/converter rule. C `btech-c` keeps explicit image bounds only: entry must fit in `[ip+2,end)` else `BLD_ERR_TRUNC` (overflow-safe huge-index guard), target `<= end` else `BLD_ERR_OOB`, and resumable `BLD_YIELD_INPUT` defers callback/table checks. Table-less sites (HOSPITAL@632, WEAPON etc) are not scan-ahead truncation in the original. |
| `fa` | -6 | `~0x05` | WINDOW_FRAME | 1 byte | Read frame id, call `1E56:0004(id)` = 9-patch window frame (far-pointer table DS:4FA4, shapes at DS:0x29D8 + 0x320/0x338/0x350, 12 words each, sentinel `0x00FF`; ids 0..4). Not a sprite (`0FDC:0252`). |
| `fb` | -5 | `~0x04` | WAIT_KEY | 0 bytes | Call `1F3D:0259`: read key (`0259` loops on `0x48`, tick wait 0x1E if `0x48` else 1 frame; kbhit discards key + sets `[0152]=1`, `0x50` sets `[0152]=1`); no text flush (`0FDC:024A`). C opt-in `BldLink` implements the verified key/tick path (0x48→30 retraces + next byte, kbhit discard→`[0152]=1`, `0x50`→`[0152]=1`, interactive `key_read` <0 timeout no-hang); default legacy pause/auto-ack unchanged. |
| `fc` | -4 | `~0x03` | RENDER_INLINE_TEXT | NUL-terminated string | `ptr=base+ip` (byte after opcode); call `1E56:03F5(ptr)` directly; then `207F:3B9E(ptr)` (bounded strlen) and `ip += strlen+1` (`0FDC:021D`). Inline string bytes are literal ASCII/03F5 controls; original has no stream text accumulator (C harness currently models `<0xE4` bytes as accumulated text and FC as flush). |
| `fd` | -3 | `~0x02` | CLEAR_WINDOW | 0 bytes | Call `1E56:0388`: fill current window rect with bg and reset text cursor (0,0) (`0FDC:0215`). Not font2/no-op. |
| `fe` | -1 | `~0x01` | SELECT_WINDOW | 1 byte | Read signed window id (`cbw`), call `1E56:0281(id)`: load 16-byte descriptor from `[56DE]` table (static EXE file `0x2B9B0`), saving live fg/bg/cursorX/Y back to previous descriptor if `[4FA2]!=0` (`0FDC:01FF`). Not font select. |
| `ff` | 0 | `~0x00` | EXIT | 0 bytes | Set `[bp-8]=1` and leave interpreter loop; outer `0FDC:0008` then calls `1CD3:0004(0x0E)` (`bD31A` = occupied units 1..7; `0FDC:01F7`/`00B4-00C7`). C loop bridge runs post-FF 0x0E once via dispatcher (or `bld_dispatch_state`); outer 0008 cleanup landed `7234fbc` (window4 select/clear + window3 select + `0800:4CAC(1)`, conditional slot 0x14/D342 `135D:0004` state tail; `135D:0004` is the **endgame ENTRANCE Star League cache room reveal only**, body tail/0AB6/D118/3248 identities partially OPEN). Ordinary BLD entry scene clips landed 2026-12-27e below. |

> **BLD entry scene clip (verified 2026-12-27e).** `0FDC:008E..00AC` resolves the BLD index
> (`[bp+6]`), checks the 26-byte table `DS:0x141A[bld_index]` (file `0x3B5CA`, fixture
> `DS_141A_bld_scene_anm`), and on a nonzero byte calls `0800:48B7(byte, 1)` **before**
> running `0FDC:01C0`. Values: `0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0`
> → CITADEL O17.ANM, REPAIR/GARAGE O18, PARTY O19, ARENA O20, WEAPON/ARMOR/WEAPON2 O21,
> all single-frame clip frame 0 at window 4 `(8,8)` over the retained world panel; 0 makes no
> call/draw. `0800:48B7` consumes one raw `207F:0BC0` draw and its gate is forced true for
> index `>7` (all table values). The outer epilogue clears window 4 after FF, erasing the
> clip. C: `loop.c` `s_bld_scene_anm[26]`/`world_entry_scene`/`world_prompt_begin` window7
> prompt; group 73 original-frame parity fixture `citadel_scene_visual_v1` (see
> `docs/engine/viewport.md` "Building entry — scene clip, prompt and BLD window text").

> **Original vs C harness render stream (verified 2026-12-18).** Original `0FDC:01C0` has no
> text accumulator and no text flush at F2/FB/F5/FF; only `FC` renders inline NUL-terminated
> text via `1E56:03F5` and advances past it. `FE`/`FD`/`FA`/`F0` are window select/clear/frame/
> text-cursor ops, `F5` is a synchronous `1CD3:0004` call. `btech-c`'s `bld_run`/`bld_run_yield`
> text/trace/FNV/yield stream is a legacy **harness model** (kept for existing pins/equivalence);
> the verified render path is implemented as a synchronous event sink (`BldEvent`/`BldEventSink`
> in `bld.h`: TEXT/WINDOW/CLEAR/FRAME/CURSOR/WAIT/DISPATCH/HALT/SOUND) bridged in `loop.c` to
> the embedded static `TextWindowTable` + `TextWindow` (`text_window_select/clear/03f5`).
> `FRAME` draws 9-patch pixels (`text_frame_draw`) and records the id; F9 menu/F6 Yes-No
> run the interactive key engines (`198262e`), default OFF keeps legacy callbacks; WAIT/DISPATCH/
> SOUND/HALT are audit counters unless a dispatcher/link is installed (link F2/FB wait/count
> semantics in `bld.c`). Do not treat harness `BLD_YIELD_TEXT`
> slices as original `03F5` call boundaries (e.g. BARRACKS emits `FE 06 FD FA 00 FC "You are..."`; original renders
> that inline string before the F9 input).
>
> **Window descriptor table:** static EXE table at file `0x2B9B0` (= runtime linear `0x29D80`,
> segment `0x29D8` via static `[56DE]` word `0x285B` + relocation `0x17D`), length `0x368`:
> windows id0..8 at `+id*16`, menus at `0x90+id*16`, shape arrays at `0x320..0x367`. Static
> values differ from live snapshot `live_descriptors.bin` (which has runtime mutations/scratch).
> See `docs/engine/viewport.md` Window/menu UI engine and fixture anchor `TABLE_WINDOW_DESCRIPTORS`.

> **F5/FF dispatch (2026-12-19):** slice A implements `BldDispatchCb` + `bld_dispatch_state`
> for pure-state `1CD3:0004` cases (`0E,10,11,16,19,1A,1C,1D,1F,25,2F`) and post-FF outer
> `0x0E`; slice B (`df69133`) adds text/display cases `02,04,0A,24,26` with
> `BldEvent.arg2/arg3`, `BldPrintSource`, `bld_format_num16/32` (207F:3BB6/3BD2 signed
> decimal), `font_draw_00d5` (1F3D:00D5) and loop bridge PRINT/WINDOW_FG/DRAW_TEXT wiring
> (`BldState.adapter` synced from `w4FBA`, default 2; `unit_id_counter` default 1); slice C
> (`9fdb216`) adds state cases `03,0F,15,17,1B,2A,2B,2E` (marker arrays D457/D497/D4D7[64],
> d55e[4], BldPosRec/pos_save_x/y/pos_src staging, single cursorY++ on 2A) and UI/mode
> request cases `12,13,14,27,28,2C` (`BLD_EV_UI`, `BldUiId`: 11B8:0002/080A/0925/1762/152F,
> 1467:0002 arg 0/1, 1631:1FDF; helper bodies OPEN, no RNG drawn; 0x28 D334=1 iff w014a==0; later M4.2a landed 1467:0002/152F/1762/0x0C contract/183B tail);
> loop_bld_last_ui_id/arg; slice D1 (`4eba3c9`) adds `05/06/09/0B/0D`: verified
> training/stock strings (BldPrintSource appended), `menu_sel[0x29]`/menu17_top/rows/text_x/y/
> stock_count state, UI 0FDC:13DE/15E6 append-only ids (arg1/arg2 pushed words), case 0x05
> training purchase (level/skill text, unsigned price check, credits/units/V315), 0x06 stock
> draws/holdings/E482/None, 0x09 armour buy (price 4F26[idx*4], no dec — doc corrected),
> 0x0B weapon buy (menu 10/11/12 selection, sel-1, price 4F44[idx*4]), 0x0D unit-slot menu
> (0x0E count, pilot+CR prints, menu_cb(0x17), D31A=list[sel]); slice D2 (`32fb18a`) adds
> 0x07/0x08 stock trading (menu_cb(7), number_cb 1543:0CDE, u32 holdings state[0x68+4i],
> credits +/- qty, draw_col/text_y draws, 35 appended verified PRINT sources) and 0x20 armour
> repair (type=C621(+0xD)-1, max 4DDC/type-1, cost 4F3E/type-1 signed diff, nested case 0x0A,
> yesno_cb 0800:1A13(1), per-point repair loop, key wait via BldLink); room push/pop
> (`a6cb2f2`) adds `21/22` (0FDC:1C9B/1A26: story[0] backup + static LOCUST template
> file 0x2B570, all 8 unit +0xC=3, unit_backup[1..7] byte0=FF/slot0 untouched,
> room_active; 0x22 saved_primary/secondary[4], clear+prompt DS:17A5, 1467:0B98 party
> menu candidates/menu17/CUR_STORY, story load + stored[cur] byte0, C79D=0/C79E=FF,
> room_active=0; BldRoomState fields story_backup/saved_*/unit_backup/cur_story/room_active;
> BLD_PRINT_ROOM_PROMPT/ROOM_MECH appended); hospital (`b5ddf57`) implements 0x18 +
> 1431:000A (fees DS:4F6E signed word/cwd; 25cr fail quirk; D335 cooldown; doctor max scan
> C61E+0xA slots0..7; nested 0x17; loc8/treatment tables; 2601 dice + 1D6 rejection via
> bld_rng_draw; C623 cap 10*C615; tail delay/"\rPress a key."/UI 0800:4CAC/D335=0x3F;
> BLD_STATE_325/326/335 + BLD_UI_0800_4CAC + BLD_PRINT_HOSP_* appended); heavy cases
> (`6a18183`): `0x01` enter-building (static 2965 templates 0x2B570 LOCUST/0x2B5ED
> WASP/0x2B764 CHAMELEON, D55E/C620/C79D, gated 48B7 1 RNG + BLD_UI_0800_48B7,
> cursor/stream staging, 24 render passes + 1732/0629 requests), `0x29` equip/HP clamp
> (D31A branch 15E6 swap with menu_cb(4), D31A==0 prompt 4D8A/weapon/4DA4/yesno, heal
> loop one raw RNG/downward 8-bit clamp), and public `bld_room_restore` (0FDC:1B41);
> 22 OK selftest groups; heavy2 (`d9b48da`) adds `0C` building-talk/menu 0x14/activity/bump
> (map4602/npc_name/bldg_name/menu14_rows staging, 8 bump + 16 activity strings, one
> conditional raw RNG draw), `1E` originally UI request `BLD_UI_11B8_104E` (COMMANDO body
> was OPEN; prefix+generation landed `1b08411` with tail `BLD_UI_183B_000A` OPEN), `2D`
> `w4fbc` 0→1 + `BLD_UI_1CD3_2D` renderer transition request; 23 OK selftest
> groups. Case table `1CD3:1762` file `0x19892` (47 entries). Arena `0x23` (`8da6daf`):
> P1 prefix (D55E by story[0][0x7B], C620[0]/C79D[0], 48B7 1 raw RNG + UI, cursor
> 0A2B/8057, stream 0x2A0/0x27E8, UI 1732, 11B8:137F 1 raw RNG stored &3 at
> arena_render_10, UI 0629(8), marker clear), D334 gate, D32F==0 normal (UI 11B8:1441
> draws 0/5/10/7 via `bld_rng_draw` landed `cb0b264`, bld_room_restore, cursor A39/805D),
> D32F!=0 escape (cursor 970 + arena_y_4036/403E via
> arena_sel_406a, unit_backup[1..7] restore, story matrix verified: first empty stored i
> copies stored[1..3] to story[1..3][0], story[i]=backup, story[i][0]=stored[0], no-empty
> branch story0=backup + story[i][0]=stored[i]; UI 207F:104E(0x89), 3x3 arena_grid→2DA8
> requests, UI 207F:1DA8, UI 1543:0C72(0), clear stored/79/7A, C620=8), E48E=0; new fields
> arena_render_10/y_4036/y_403e/sel_406a/grid[3][3] + UI ids 11B8_137F/1441, 207F_104E,
> 0800_2DA8, 207F_1DA8, 1543_0C72; 24 OK selftest groups. BLD runtime F1 (`c5e6c77`):
> `loop_bld_state_mut` (mutable staged state), `loop_bld_set_number_cb` (1543:0CDE host
> callback), synchronous nested interactive menu/YesNo completion from staged key queue
> (uses text_menu/text_yesno engines; pause path/legacy OFF unchanged), w4FBC mirror,
> scripted FB double-handling skip; real WEAPON.BLD replay pins (Enter/Enter: menus 1E/0F,
> trace 00E0->00E8 and 026B->16D5, FE1 FC4 FD2 FA1 PRINT2 WINDOW_FG1 DISPATCH1 HALT1 UI0
> WAIT0 [menu 0F target 0x16D5 is EXIT so F2/FB not executed], post-FF 1, state[0x0E]=0;
> legacy pin 0x18ff79ad/0xf860e723 preserved) → 25 OK selftest groups. BLD runtime F2 (`7c51815`):
> B10 length-bounded PRINT bridge (`BLD_EV_TEXT`/`PRINT` render via `text_03f5_len` with exact
> `str_len`, no 32KB textbuf; embedded NUL inside range still stops as original); menu 0x17 row
> sync (`text_menu_set_rows` writes menu record +6; `menu17_rows` seeded from static record 7 on
> stage and synced into shared TextWindowTable before every `0B5E` pause/nested; confirmed row
> written back to `BldState.menu_sel[id]` for 0x09/0x0B/0x0D; reverse sync menu_sel→table landed `cb0b264` via `text_menu_set_selection` (record +2 top sync OPEN));
> `loop_bld_feed_event` event-level test hook; real replay pins: THEATER F6 reply N
> (`fa67682e`/`1b5fc80b`, FE1 FD1 FC1 FA1 HALT1, yesno answer 0), ENDMECH 0x2D through loop
> (`4ddd81bd`/`fec9cf7c`, FE2 FD3 FC5 FA2 WAIT10 F5 1 HALT1 UI1, `g.w4FBC` 0→1), ARMOR
> (`c8e233e9`/`73e68ea3`, credits 100→50 D317=1), COMSTAR (`f9085a7d`/`79082925`, credits
> 1000→995 holdings[0]=5), FROB (`80f72c3a`/`ae5e72c5`, credits 10000→3000 D30C[0x30]=1);
> 25 OK groups (same count) and all legacy pins incl WEAPON `0x18ff79ad`/`0xf860e723` unchanged.
> OPEN at F2 (since narrowed): delegated UI bodies and variable RNG (0629(8) 12/13+183B:000A,
> 1441 0/5/10/7, 2DA8 per sprite); all 47 cases now have implemented bodies. `cb0b264` later
> landed 1441 ledger, 2DA8 state subset and menu reverse sync; 0629(8)/D49 + 104E tail
> remain OPEN (`docs/WIP.md` 2026-12-19 notes). Outer cleanup landed later `7234fbc`
> (135D endgame-room presentation rest/0AB6/D118/3248 identities OPEN; ordinary entry scene clip landed 2026-12-27e).
>
> **Shared RNG / new-game seed (implemented a4b4f57):** original BLD E8 calls global
> `207F:0BC0` (`3858:4FC0`) exactly once, same as battle/map/economy. The **attract/demo
> branch** (`0800:522C`, triggered from `50C8` when no key is pending) writes `25 13 90`
> (`0x1325`/`0x0090`) before its `4DC7` replay; normal title/new-game uses the EXE image
> default `04 03 02` and does not take that branch (corrected 2026-12-22). C opt-in `BldLink` (`BldState.link`,
> `rng_next` callback + counters, `loop_bld_set_link`/`loop_bld_link_game_rng`/`loop_bld_wait_ticks`,
> legacy-named `bld_rng_seed_new_game` helper (attract/demo seed; first draw 0xB5, state
> 92 27 20)); default NULL link keeps
> private `BldState.rng` and all 26 pins unchanged; 25 OK selftest groups (all 47 F5 cases have bodies + runtime F1/F2). Remaining OPEN:
> `[56F2]:458C` demo key-recorder branch of FB and `0x48` mapping (later M4.2b correction: `'h'(0x68)→'H'(0x48)`, not F10); wait_frames models
> full frames only (`[32AC]` phase omitted; later resolved M4.2b `54bbcbc`: wait phase APIs +
> `BldLink.wait_phase`, recorder `458C`, `'h'→'H'` (not F10) mapping — see M4.2b landing).

### Operand Encoding

All multi-byte operands are little-endian. Signed values use `fn0FDC_19F6` for sign extension.

### Conditional Skip Pattern

Many opcodes (E7, E8, EB, EC, EF, F6, F7) use a "skip on false" pattern:
- If condition passes: execution continues to next opcode/byte
- If condition fails: skip ahead (usually by 2 bytes, which skips a `f8` JUMP_FORWARD instruction)

This implements if-else branching:
```
e8 mask       ; if (RNG() & mask) {
  ...          ;   ...true branch...
f8             ;   goto end; (skip past else)
  ...          ; } else branch (the skipped-over text/opcodes)
               ; end:
```

### Shop Item Data Blocks (`c0 e7`)

In shop/service scripts (raw bytes 6-7 `c0 f5` = decrypted `00 F7`, the old misnamed "shop/service content type"), each menu item uses a `c0 e7` block for selection dispatch:

```
aa bb          menu option start marker
[item name]    literal decrypted text (menu option display name)
bb             separator / next option marker
...
c0             structural prefix (separator between items)
e7 [val] [jmp]  CMP_CURSOR_X: if A44B == val, jump to jmp (item handler)
               else skip jmp bytes, fall through to next item
```

**Binary layout** (5 bytes after `c0`):
| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| `+0` | 1 | `c0` | Structural separator (no-op at opcode layer) |
| `+1` | 1 | `e7` | `CMP_CURSOR_X` opcode = 0xE7 |
| `+2` | 2 | `val` | 16-bit LE comparison value (menu option ID) |
| `+4` | 2 | `jmp` | 16-bit LE jump target (absolute offset in BLD data buffer) |

**Semantics**: At `fn0FDC_01C0`, `0xE7` reads the 2-byte value and compares with `tA44B` (cursor X, which encodes the menu selection). If equal, it reads the next 2 bytes as a jump target and branches there. If not equal, it skips those 2 bytes and continues linearly to the next option.

**24 occurrences** across BLD files: WEAPON (4), ARMOR (2), COMSTAR (4), HOSPITAL (4), FROB (2), plus WEAPON2, REPAIR, BARRACKS, CITADEL, JAIL, LOUNGE, MAYOR, TRAINING (1 each).

## High-Level Dispatcher: `fn1CD3_0004` Cases

Called from `fn0FDC_01C0` (via opcode 0xF5) and other functions.
The argument `wArg04` selects the interaction type.

| Case | Name | Description |
|------|------|-------------|
| `0x01` | ENTER_BUILDING | 1CD3:0027: D55E[0]=0/0x92 by D30E; static template 2965:02F0/036D/04E4 (file 0x2B570 LOCUST / 0x2B5ED WASP / 0x2B764 CHAMELEON; D30E 0→LOCUST,1→WASP,2→CHAMELEON,>=3→WASP) copied 0x7D to story[0]; C620[0]=0,C79D[0]=0; if BldLink.scripted==0 UI 0800:48B7(0,0) with 1 raw RNG (BLD_UI_0800_48B7); cursor_y=0xC04F,cursor_x=0xC3C; stream_01f6=0x280/stream_01f8=0x27E8; while cursor_x<0xC40: UI 1732(0)+6 inner render passes (if (s16)render_3ff4>8 wait 3 frames), cursor_x++ (4×6=24); final UI 1732 + UI 0FDC:0629((s8)D30C[0]). C heavy1. |
| `0x02` | SHOW_GREETING | 1CD3:0187: read `2A0F:C724` = story slot 0 byte 0. `'L'` → `03F5` `DS:48B3` "Locust, the results are hardly surprising. "; `'W'` → `DS:48DF` "Wasp" then `DS:48EE` ", the results are all the more impressive. "; else (incl. 0xFF) → `DS:48E4` "Chameleon" then `DS:48EE`. Reads only; C emits PRINT event(s) (slice B). |
| `0x03` | EXIT_BUILDING | 1CD3:01C2: story slot0 byte0=0xFF; `C620`=8; cursor_x (`A44B`)=0x0C2E; cursor_y (`A44D`)=0xC076; if `state[4]` (`D310`)==0 loop i<0x40: if `(D457[i]&0x7E)==0x7C` clear D4D7/D497/D457[i]. C slice C (marker arrays D457/D497/D4D7). |
| `0x04` | SHOW_SHOP_ITEMS | 1CD3:0231: loop i=0..2, reads contiguous `C614+4+i` (`aC618[i]`) signed byte; value `(s16)((s8)b*0x7D+0x4B)`; `207F:3BB6` signed decimal then `1F3D:00D5(str, col=0x27-strlen, row=i+5, fg=0x0A, bg=0)`. Reads only; C emits 3 DRAW_TEXT events (slice B). |
| `0x05` | BUY_ITEM_SINGLE (training) | 1CD3:02A5: D314=state[0x08] signed; level=C618[D314] signed (4+D314 flat); print DS:491A intro, DS:4EA2[level] level text, DS:4EB6[D314] skill text; level==4 → DS:4948, D315=0. Else price=(s16)(level*0x7D+0x4B) sign-extended, unsigned compare vs credits; success: D315=1, C618[D314]++, credits-=price, UI 1631:1FDF; fail: DS:4999+DS:4F7E, D315=0. C slice D1. |
| `0x06` | SHOW_PLAYER_ITEMS (stock) | 1CD3:037A: fg=adapter0?1:2; DRAW_TEXT credits at col 0x27-len,row1; E482=0; for i<3 if u32 D374+4i (state[0x68+4i])!=0: window fg=0F, print stock name 4E7E[i] (with CR), DRAW_TEXT holding at col 0x27-len,row=text_y; E482++; if none print 49D3 "\rNone". C slice D1. |
| `0x07` | BUY_ITEM_BULK (stock) | 1CD3:0725: credits==0→PRINT 4AF5; CLEAR; PRINT 4B3B + stock names 4E7E[0..2]; menu7 (0B5E wrap rows=3, shared menu_sel[7]); PRINT 4B52; draw 4B67 at draw_col/row17 fg0F + credits draw at 0x27-len row17 fg adapter?1:2; qty=1543:0CDE; clamp qty to credits (u32; print 4B77 if clamped); qty==0→PRINT 4C0B+1791; else PRINT 4BB8, qty, 4BD8, stock name, 4BDF; holding state[0x68+4sel]+=qty, credits-=qty; draw holding, 4C07; UI 1631:1FDF. **Blocking loop mode (2026-12-27j):** dispatcher returns wait and stages `BLD_STOCK_WAIT_MENU7` (shared menu7 picker) then `BLD_STOCK_WAIT_NUMBER` (1543:0CDE raw-key editor rendered each pass at saved cursor with live window geometry); legacy sync path (`menu_cb`/`number_cb`) unchanged when `blocking_ui==0`. C slice D2 + group 76. |
| `0x08` | SELL_ITEM_BULK (stock) | 1CD3:04AD/shared 04BF: E482(stock_count)==0→PRINT 49D9; CLEAR; PRINT 49F6 + stock names; menu7; holding==0→PRINT 4ACB; PRINT 4A09; draw 4A1C+holding; qty=0CDE; clamp to holding (print 4A2B); qty==0→PRINT 4AC0+1791; else PRINT 4A6A,qty,4A86,name,4A8D; holding-=qty, credits+=qty; draw holding,4ABC; UI 1FDF. **Blocking loop mode** same handoff as 0x07; sell picker inherits shared menu7 row 1 default and wrong-stock guard stages no numeric wait. C slice D2 + group 76. |
| `0x09` | REPAIR_ARMOR (armour buy) | 1CD3:09C7: idx=menu_sel[0x0E] (word 0178) or menu_sel[0x0D] (0168) if D316!=0 (NO decrement); D317=0; price=u32 4F26[idx*4] (entry0 far-pointer 0x36DB48A6 OPEN); if credits>=price: credits-=price, D317=1, UI 1631:1FDF, UI 0FDC:13DE(idx, (s8)4DDB[idx]); else silent. C slice D1 (13DE body OPEN). |
| `0x0A` | SHOW_CREDITS | 1CD3:096F: `207F:3BD2` signed 32-bit decimal of `tD372:tD370` (credits); writes window fg word `2A0F:37FE` = 2, or 1 when `DS:4FBA` adapter == 0; prints digits via `03F5`, then `DS:4C18` bytes `06 0F 2E` (fg=0x0F then '.'). No game-state write; C emits WINDOW_FG + 2 PRINT events (slice B). |
| `0x0B` | BUY_QUANTITY (weapon buy) | 1CD3:0A4B: sel=menu_sel[0x10] (0198); if D318==6 sel=menu_sel[0x11]+6 (01A8); if D318==9 sel=menu_sel[0x12]+9 (01B8); idx=sel-1; D317=0; price=u32 4F44[idx*4] (11 entries: 2,10,100,10,20,35,40,80,250,1500,1500; entry10 inferno DS:0x4F6C=0x05DC file 0x3F11C; entry11+ overlaps 0x4F6E OPEN); if credits>=price: credits-=price, D317=1, UI 1631:1FDF, UI 0FDC:15E6(idx+1); else silent. C slice D1. |
| `0x0C` | CLOSE_ACTION (building talk) | 1CD3:0AEA→0FDC:17B9 file 0xC979: i=first 0..7 map4602[i]==D319 (i=8 none); CLEAR; flags/count over D399[j]!=0 & group=(D398>>4)&7==i (last_g=group of last active slot); count==0→PRINT 16DE+FB keywait; PRINT 170E + flagged npc_name[j]+newline + 1728; menu14_rows=count+1, wrap initial selection, menu 0x14, menu_sel[0x14]=sel; sel==count→return (no clear/D33A write; returns to caller menu with selection retained); special D339 && last_g==7 && sel==0 && flags[0]→D33A=1,D399[0]=0,return; D33A=0; CLEAR; D310!=0→one raw RNG draw &7 + PRINT bump[4E5E[(draw&7)*4]]+FB keywait; else PRINT 172D+activity[4E32[(s16)(s8)D319]]+1761 + selected bldg_name[D398[j]&7]+178F+FB keywait. **Interactive blocking (2026-12-27f):** in real loop wait-hold mode (`BldState.blocking_ui` + resumable), the dispatcher returns wait and stages `BLD_TALK_WAIT_KEY`/`BLD_TALK_WAIT_MENU14`; loop renders/drives real nested key/menu waits and calls `bld_talk_continue` to advance stages. Legacy/headless synchronous path unchanged (26 BLD pins). C heavy2. |
| `0x0D` | EQUIPMENT_MENU (unit picker) | 1CD3:0B26: call case 0x0E (D31A=count occupied 1..7); zero 8-byte list; menu17_top=text_y (374E), menu17_rows=D31A+1, menu_sel[0x17]=0; for slots 0..7 occupied print pilot name (DS:1CA) + newline 4FA0, list[n++]=slot; sel=menu_cb(0x17); D31A=list[sel] (zero-filled unused rows→0; sel out of 0..7 OPEN). C slice D1. |
| `0x0E` | COUNT_INVENTORY | `1CD3:0AF2`: count occupied unit slots 1..7, write count into `D30C[0x0E]` (`state[0x0E]`) and `bD31A`. (M4.3a: this is the writer the BARRACK2/PARTY/MAYOR/JAIL `F7 0E` gates read; not a stored raid-phase flag.) |
| `0x0F` | EQUIP_SLOT5 | 1CD3:0BFC: if credits >= 500 (unsigned 32-bit `D372!=0 || D370>=0x1F4`): credits-=500; signed `slot=(s8)bD31A*0x11`; unit +9 (`C61D`)++; unit +0x10 (`C624`) OR= 1; `bD31A=1`; UI 1631:1FDF. Else `bD31A=0`, no UI. C slice C. |
| `0x10` | CHECK_EQUIP_SLOT5 | Test bit 0x01 of `bC623[1][bD31A]`. Store in `bD31B`. |
| `0x11` | COUNT_PARTY | Count active party members in `bC724[0..3]`. |
| `0x12` | DRAW_INTERIOR | 1CD3:0CD8: emit UI request `11B8:0002`; no RNG/state writes in case body. C slice C. |
| `0x13` | DRAW_INTERIOR2 | 1CD3:0CE8: emit UI request `11B8:080A`; no RNG/state writes. C slice C. |
| `0x14` | DRAW_INTERIOR3 | 1CD3:0CF0: emit UI request `11B8:0925`; no RNG/state writes. C slice C. |
| `0x15` | EQUIP_SLOT6 | 1CD3:0C5C: same guard/deduct as 0x0F; unit +0xA (`C61E`)++; unit +0x10 (`C624`) OR= 2; `bD31A=1`; UI 1631:1FDF. Else `bD31A=0`. C slice C. |
| `0x16` | CHECK_EQUIP_SLOT6 | Test bit 0x02 of `bC623[1][bD31A]`. |
| `0x17` | HOSPITAL_SCAN (was CHECK_UNEQUIPPED) | Binary `1CD3:0CF8`: `D325` (`state[0x19]`)=0; loop 8 slots; skip `C614==0xFF`; if `(s16)C623` (+0xF signed byte) != `(s16)(10*(s8)C615)` (+1 signed byte) set `D325=1`. Entry half of hospital heal (`0x18`). C slice C. |
| `0x18` | HOSPITAL_HEAL | 1CD3:0D44: level=(s8)state[0x1A] D326; level==0 → 1431:000A(0) free (no 1FDF); else price=(s32)(s16)4F6E[level] (0,50,100,150,200,400,600,750; cwd sign-extended), unsigned credits compare; fail → newline 4FA0+4F7E+50-frame delay/drain+keywait+credits+=0x19 (+carry)+UI 1FDF; success → credits-=price, 1431:000A(level), UI 1FDF. 1431:000A: D335!=0 cooldown→window7 reset+25A4/25CF+delay+keywait (no 17 call/D325 write); doctor signed max C61E(+0xA) slots0..7; nested 0x17; no-wounded paid silent/free window7+2591+drain+keywait; window1/frame1/clear, loc8 1+(D450?1:0), force3 if doctor>=3&&D451, paid loc8=2/4 if level>2 & doctor text; level/treatment text tables 25DE/25DA/25EE quirks; fg 0A/1; per occupied cur!=cap newline+pilot+2587, dice=2601[4*skill+treat] high-nibble mult/low-nibble rolls, 1D6 0800:19F3 rejection, C623=min(cur+mult*sum,10*C615); tail fg0F+delay+drain+Press key+keywait+UI 0800:4CAC(0)+D335=0x3F. C hospital 0x18/1431. |
| `0x19` | FLAG_D450 | Set `bD450 = 1`. Story progression: training complete marker. |
| `0x1A` | FLAG_D451 | Set `bD451 = 1`. Story progression: milestone marker. |
| `0x1B` | RESET_BUILDING | 1CD3:0E54: for i<4: `d55e[i]=0`; if story slot i byte0 != 'L' (0x4C) `d55e[i]=0x92`; emit UI `1467:0002(0)`. C slice C (d55e[4] field). |
| `0x1C` | STORE_PARTY | Save `bC724[i]` to backup slots. Clear active slots. Set animation states. |
| `0x1D` | COUNT_STORED | Count saved party members (char codes 0x41-0x5A). |
| `0x1E` | DRAW_INTERIOR4 | 1CD3:0ED2→11B8:104E (file 0xDFCE): emits UI request BLD_UI_11B8_104E (arg 0). Verified prefix (2026-12-19): cursor A44B=0x0A69/A44D=0x805E; C625=D456++; record1 attrs ([0xB]=7,[0xC]=8,[0x10]=0x78,[1]=0xC,[2]=9,[3]=8,[0xD]=[0xE]=0,[0xF]=0x78; C630=7,C631=8; D563=0); rec1 bytes4..9=DS:1E7A/file0x3C02A (01 03 02 04 04 01); first D452==FF slot 0..3 else uses story slot 4 (C918/D452[4]); copy 0x7D COMMANDO template 2965:0x467 (file 0x2B6E7); story[slot][0]=FF,[0x79]=1; D452[slot]=0x43; D55E[slot]=0x92; save positions; clear story4..7/unit8..15/24 slots; 4074=4072=1; 3999/3998=0; RNG xbase=(draw&1)+0xA72, ybase=(draw&1)+0x805D, bound=(draw&3)+0xA, generated count=(draw&3)+2 (2..5) slots 8..bound−1; per unit 6 raw + 19DD 2D6 + 1 raw%8 (9 base draws/unit); tail 183B:000A(0xFFFF) variable live-only. RNG base 3+9*count + rejection + tail. Roster audit 2026-12-19: storage capacities unit 16 / story 8 / D55E >=21 (24 one-segment reading; D566=D55E+8 at i=8..12 -> indices 16..20; combat up to 23) vs active BLD bounds 8/4/4; D452[4]=D456 and D452[5..7]=D457[0..2] aliases; W1 capacity/active split landed `2722d41` (cap 16/8/24, active 8/4/4); **prefix+generation implemented `1b08411`**: `bld_disp_104e`, BldState `BLD_SPAWN_N 24` arrays `pos_4036/406a/393c/4004/407a/4014/4046`, `stream_0216[24][2]`, `pos_40a2/3928/3974/4074/4072/3999/3998` (BldSnap extended), append-only `BLD_UI_183B_000A` arg 0xFFFF emitted for tail `push 0xFFFF; lcall 183B:000A` with no tail RNG/state; `BLD_UI_11B8_104E` retained but no longer emitted. Tail 183B:000A(0xFFFF) live-only OPEN. C heavy2. |
| `0x1F` | GET_ITEM_PROP | Read `bC620[1][bD31A]`. Store in `bD32B`. |
| `0x20` | COMPLEX_EQUIP (armour repair) | 1CD3:0EF3: sel=D31A signed, type=C621(+0xD)-1 (idx=type-1), cur=C622(+0xE) signed, max=(s8)4DDC[idx] (=4DDB[type]); max==cur→PRINT 4C1C+keywait; print 4C60, diff=max-cur (cur==0→"all" 4C75 else signed diff+` points` 4C79), 4C81, cost=(s8)4F3E[idx]*diff signed, 4CAE, nested case 0x0A, 4CD3, yesno_cb(1) (No→return); while diff!=0 and credits>=cost/point (u32): diff--, credits-=c, C622++, UI 1FDF; tail 4CEE+(done?4D14:4D4F) or 4D67 + keywait. C slice D2. |
| `0x21` | GAME_ACTION_1 (room push) | 1CD3:1052→0FDC:1C9B: for i<0x7D story_backup[3780]=story[0], story[0]=static LOCUST template (2965:02F0 file 0x2B570); slot1..7 set units[slot]+0xC=3 and units[slot-1]+0xC=3 (all 8 slots), unit_backup[3FE9+slot]=unit[slot].byte0, byte0=0xFF (slot0 byte0 untouched); room_active(E48E)=1. No args/UI/RNG. C room push. |
| `0x22` | GAME_ACTION_2 (room pop) | 1CD3:105A→0FDC:1A26: save story[i][0x79]/[0x7A]→saved_primary/secondary[4]; CLEAR; PRINT DS:17A5 prompt "Which 'Mech will you take into combat?\r"; 1467:0B98 party menu (candidates stored[i]!=FF if state[0x18] D324!=0 else story[i][0]!=FF; cur_story=list[0]; per candidate: 03F5 pilot DS:0x1CA[story[+0x79]] + 03F5 DS:0x2900 "'s " + 03F5 mech name; D324==0 prints story[slot] from offset 0, D324!=0 reconstructs buffer[0]=D452[slot] + strcpy(buffer+1, story[slot]+1) via 207F:3B68; then 1CD3:181E newline; menu17 top/rows/sel; menu_cb(0x17); cur_story=list[sel]; top=1); backup story[0]→3780, story[0]=story[cur_story], story[0][0]=stored[cur_story]; same unit tail; C79D=0, C79E=FF; room_active=0. C room pop; full 0B98 pilot/"'s "/stored-mech formatter implemented 2026-12-27l. |
| 0x23 | ARENA/ROOM combat setup (was mislabeled NEW_GAME_INIT) | Binary `1CD3:1062`: clears `C620`/`C79D`, sets cursor + stream ptrs, `1732(0)`, `11B8_137F`, **`fn0FDC_0629(8)` (arena bout on the mission engine)**, `0x40`-entry clear loop, `D334=1` if not in combat; tail gated on `D32F` (stands-destroyed → escape-lance grant at `116E`, else normal resolution `114B`). No F5 case performs new-game init (that lives in `fn0800_4DC7`, direct code calls) — the 1500cr attribution is unhomed (micro-item). |
| `0x24` | READ_UNIT_SLOT (pilot name) | 1CD3:13B2: signed `D331` (`state[0x25]`) × 0x11 → unit slot; byte0 of C614 record = pilot id; `cbw` index into far-pointer table `DS:0x1CA` (52 entries; ids 0..10 = Jason, Rex, Edward, Russ, Rick, Zeke, Possum, Marco, Rusty, Hunter, Hawk) printed via `03F5`. Ids 11..51 are non-text command data and out-of-range slots/ids read unmodelled memory (OPEN; C emits NULL PRINT). |
| `0x25` | CLEAR_INVENTORY | Set `w014A=0`, `bC614=-1`. |
| `0x26` | READ_D456 (pilot name) | 1CD3:13C6: read `D456` (`BldState.unit_id_counter`, outside the 256-byte D30C window; 0800:9354 init 1), shared tail 13CE `cbw` index into `DS:0x1CA` pilot-name table, print via `03F5`. Ids 0..10 verified; 11..51/out-of-range OPEN. |
| `0x27` | TRIGGER_ACTION | 1CD3:13E6: UI request `1467:0002(1)`; M4.2a exact body: arg1 resets `C620=8`, story `+0x79/+0x7A=FF`; arg0 rebuilds `C620` from fields; both stage menu 0x17 top=`text_y`, rows=occupied units+1, then `text_y=0x0A`. |
| `0x28` | FINALIZE_TRANSACTION | 1CD3:13EC: emit UI `11B8:152F` (body has transitive RNG: OPEN); if staged `w014A==0` set `D334` (`state[0x28]`)=1. C slice C. |
| `0x29` | COMBAT_HEAL (equip/HP clamp) | 1CD3:140D: D31A (byte zero-test then cbw) !=0 → loop i=0..n call 0FDC:15E6(arg 0x0D, or 0x0D-(RNG&1) for i>0; draws=n), 15E6 ≤1 occupied sets C61F else interactive chain swap via menu_cb(4) duplicate DS:16C2+delay+keywait; D31A==0 → CLEAR+PRINT 4D8A+weapon name 2ED8+0x11*C61F+4DA4+yesno(1) (Yes→C61F=0x0D LaserRifle); heal loop occupied slots: one raw RNG draw, cap=(s16)(s8)C615*((draw&1)+6), hp=(s16)(s8)C623, if hp>cap C623=(u8)cap (signed compare, downward clamp/truncating). C heavy1. |
| `0x2A` | SAVE_POSITIONS | 1CD3:1515: for i<8: cursor_x -> pos_save_x[i] (4024) + pos_rec[i].x (D390); cursor_y -> pos_save_y[i] (4056) + pos_rec[i].y (D392); `pos_rec[i].b9=i` (D399), `b8=0x77` (D398). After loop exactly ONE `cursor_y++`. C slice C (pos staging). |
| `0x2B` | RESTORE_POSITIONS | 1CD3:157E: entry 0 only: source words x [56CA]:4572 -> pos_save_x[0] + pos_rec[0].x; y [56CC]:45A4 -> pos_save_y[0] + pos_rec[0].y; w4=[56CA]:4564 (D394), w6=[56CC]:4596 (D396); b9=0xFF (D399), b8=0x70 (D398); no cursor increment/RNG. Source table identities OPEN (staging). C slice C. |
| `0x2C` | DRAW_INTERIOR5 | 1CD3:0CE0→`11B8:1762` **ammo-purchase screen** (M4.2a): party menu `1467:0B98` (menu 0x17, candidate story name lines printed), scan story `+0x33..+0x55` for ids `0x10..0x20`, process `0x18` and `>=0x1A`, capacity `(u8)C78F-(u8)C74B`, quantity `1543:0CDE`, per-round price `DS:0x2046+id` (effective `DS:0x2060` `0A 0F 19 1E 1E 3C 50`; `0x18` constant 2 skips table read), full/carry/money/no-ammo/damaged key waits, 1FDF per round, no RNG. **Blocking loop mode (2026-12-27k, group 77):** stages menu17/number/key waits; legacy sync path unchanged. |
| `0x2D` | COMBAT_ENCOUNTER (renderer transition) | 1CD3:15DD: renderer/sound/wait only; writes w4fbc (4FBC) 0 then 1 around emitted UI request BLD_UI_1CD3_2D (arg 0); loads ENDMECH.CMP/STARLEAG.ICN, palette/blit/0086/086A/0259/1FBE/0800:4CAC(1)/1E56:0388 body OPEN/delegated; 0 RNG; no story/unit writes. C heavy2. |
| `0x2E` | RESET_ROOM | 1CD3:0E2C: for i<4 story slot i byte0 = D452 stored[i]; then 0x1B tail (d55e reset/0x92 + UI `1467:0002(0)`). C slice C. |
| `0x2F` | DECREMENT_COUNTER | If `bC623 > 0x05`, subtract 0x04. Timer/counter decrement. |

## Text Encoding

Decrypted text bytes are **literal ASCII** — no substitution applies after
decrypt (canonical: `file-formats.md` § Text decoding). The old
"substitution cipher" table is the RAW-domain decrypt tabulated: applying it
post-decrypt garbles text. Concretely: `0x6B` is literal `'k'`
(Talk/stock/market), `0x59` is `'Y'` (Youngblood), `0x65`/`0x75` are
`'e'`/`'u'` — never remap them.
- `0xA0` = space separator
- `0x00` = string terminator / skip (NOT `0x6B`)
- `0xAF-0xBF` = numeric price-display encoding (canonical: `../story/story-system.md` §17.11)

## State Variables Used by BLD Opcodes

> The canonical **address map** is [`memory-map.md`](memory-map.md); this is a cross-reference of the
> variables the BLD opcodes read/write. Report address-format issues there.

| Address | Name | Type | Description |
|---------|------|------|-------------|
| `DS:0x3748` | `w3748` | word | Text cursor X (`2A0F:3748`; set by opcode F0, updated by 03F5/07CB) |
| `DS:0x374E` | `w374E` | word | Text cursor Y (`2A0F:374E`; set by opcode F0, updated by 03F5/07CB) |
| `DS:0x3938` | `w3938` | word | General state flag |
| `DS:0x4024` | `a4024` | 8 words | Unit X position saves (case 0x2A) |
| `DS:0x4056` | `a4056` | 8 words | Unit Y position saves (case 0x2A) |
| `DS:0x4584` | `t4584` | word | BLD file index/selector |
| `DS:0x545C` | main state | struct | Main game state structure |
| `DS:0x545C->bD30C` | `bD30C` | byte | Room/building type index |
| `DS:0x545C->bD30E` | `bD30E` | byte | Story state variant (0=normal, 2=post-attack) |
| `DS:0x545C->bD310` | `bD310` | byte | Invasion flag (`D30C[4]`); set by `0FDC:0629` mission grading when `3772` armed; gates world encounter roll + allowance/economy (M3.1 `5ff15cd`) |
| `DS:0x545C->bD314` | `bD314` | byte | Selected item index |
| `DS:0x545C->bD315` | `bD315` | byte | Item purchase in progress |
| `DS:0x545C->bD316` | `bD316` | byte | Hospital healing tier |
| `DS:0x545C->bD317` | `bD317` | byte | Healing applied flag |
| `DS:0x545C->bD318` | `bD318` | byte | Bulk purchase modifier |
| `DS:0x545C->bD31A` | `bD31A` | byte | Selected inventory slot |
| `DS:0x545C->bD31B` | `bD31B` | byte | Equip status result |
| `DS:0x545C->bD31C` | `bD31C` | byte | Party member count |
| `DS:0x545C->bD325` | `bD325` | byte | Unequipped items flag |
| `DS:0x545C->bD326` | `bD326` | byte | Repair target index |
| `DS:0x545C->bD32B` | `bD32B` | byte | Item property byte |
| `DS:0x545C->bD32F` | `bD32F` | byte | New game vs loaded flag |
| `DS:0x545C->bD334` | `bD334` | byte | Post-service flag |
| `DS:0x545C->bD33C` | `bD33C` | byte | Building state flag |
| `DS:0x545C->bD33E` | `bD33E` | byte | Building exit flag |
| `DS:0x545C->bD342` | `bD342` | byte | Special action flag |
| `DS:0x545C->bD450` | `bD450` | byte | Story flag 1 (training complete) |
| `DS:0x545C->bD451` | `bD451` | byte | Story flag 2 |
| `DS:0x545C->bD452` | `bD452` | byte | Party member assignment |
| `DS:0x545C->bD456` | `bD456` | byte | Item display index |
| `DS:0x545C->bD55E` | `bD55E` | byte | Building active flag |
| `DS:0x545C->tD370` | `tD370` | dword | C-Bill credits (low word) |
| `DS:0x545C->wD372` | `wD372` | word | C-Bill credits (high word, signed) |
| `DS:0x545C->wD390` | `wD390` | 8 words | Unit X save array |
| `DS:0x545C->wD392` | `wD392` | 8 words | Unit Y save array |
| `DS:0x545C->aD374` | `aD374` | array | Shop inventory item IDs |
| `DS:0x545C->aD376` | `aD376` | array | Shop inventory quantities |
| `DS:0x545C->wD394` | `wD394` | word | Saved position backup |
| `DS:0x545C->wD396` | `wD396` | word | Saved position backup |
| `DS:0x545C->bD398` | `bD398` | byte | Unit status byte (0x77=active, 0x70=stored) |
| `DS:0x545C->bD399` | `bD399` | byte | Unit ID assignment |
| `DS:0x545C->aC60F` | `aC60F` | 8 bytes | Character type/skill array |
| `DS:0x545C->aC614` | `aC614` | 8×17 bytes | Inventory slots (17 bytes each) |
| `DS:0x545C->aC618` | `aC618` | array | Shop item price/stock array |
| `DS:0x545C->bC61F` | `bC61F` | byte | Item recruit flag |
| `DS:0x545C->bC620` | `bC620` | 8 bytes | Item state array |
| `DS:0x545C->bC623` | `bC623` | array | Item equip status bytes |
| `DS:0x545C->bC664` | `bC664` | 4 bytes | NPC animation state |
| `DS:0x545C->bC724` | `bC724` | 4 bytes | Active party member IDs |
| `DS:0x545C->bC79D` | `bC79D` | byte | Building init flag |
| `DS:0x545C->bC79F` | `bC79F` | byte | Building variant flag |
| `DS:0x5460` | `_5460` | word | BLD file type table base |
| `DS:0x5464` | `_5464` | word | State flag |
| `DS:0x5466` | `_5466` | byte | Sub-action flag |
| `DS:0x5468` | selector | word | `2A0F` segment selector (same as `[546A]`; F0 writes text cursor `3748/374E`) |
| `DS:0xA44B` | `tA44B` | word | Cursor/unit X coordinate |
| `DS:0xA44D` | `tA44D` | word | Cursor/unit Y coordinate |
| `GS:0xD30C` | `bD30C[]` | byte[] | State array base (game-state segment `0x2A0F`; indexed by opcodes F1, F4, F7) |
| `GS:0xD370` | `tD370` | dword | Credit counter (game-state segment `0x2A0F`; also at 545C->tD370) |
| `DS:0xE482` | `wE482` | word | Shop item count |
| `DS:0xE484` | `wE484` | word | Story progression flag |
| `DS:0xE48E` | `wE48E` | word | New game init flag |
| `0x3858:0x4FBA` | `w4FBA` | word | **Boot adapter index** (0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA), set only at startup — *not* a combat flag; see [`../engine/viewport.md`](../engine/viewport.md) |
| `0x3858:0x4FBC` | `w4FBC` | word | Transition flag 0/1; read only in `1F3D:049D` (`w4FBA==0` CGA decode width `0x50` vs `0x04`); meaning open — see [`../engine/viewport.md`](../engine/viewport.md) |

## Narrative Opcodes

These opcodes are NOT handled by `fn0FDC_01C0` (they enter the switch but
match no cases). They are processed at the higher level in callers
(`fn0FDC_0008`, `fn1CD3_0004`, etc.) as narrative mode switches.

| Byte | Count | Description |
|------|-------|-------------|
| `9e` | 924 | Narrative/description (third-person). Mode switch for text display. |
| `9c` | 741 | Character speech continuation. Appends dialogue text. |
| `9b` | 128 | Player internal thought. |
| `9f` | 97 | Player-directed thought ("you feel/think"). |
| `a5` | 386 | Sentence continuation. Lowercase append. |
| `bb` | 424 | Menu option separator. |
| `aa` | 63 | Menu option marker. |

## File-by-File Summary

| File | Bytes | Para | Type | Description |
|------|-------|------|------|-------------|
| TRAINING.BLD | 7282 | 28 | dialogue | Main training + Citadel attack story |
| HUT.BLD | 8501 | 33 | dialogue | Tellhim's holographic puzzle gauntlet |
| WEAPON.BLD | 5850 | 22 | shop | Weapon shop with multiple categories |
| MAYOR.BLD | 5896 | - | dialogue | Mayor's house: newspaper, holodisk, escape |
| PARTY.BLD | 6207 | - | dialogue | Kuritan party, Rex rescue |
| JAIL.BLD | 4297 | - | dialogue | Internment center, Stinger rescue |
| CITADEL.BLD | 4330 | 16 | dialogue | Citadel attack + menu interactions |
| HOSPITAL.BLD | 4581 | - | shop | Medical services, MedKits, surgery |
| REPAIR.BLD | 4983 | - | shop | Mech repair, tech recruitment |
| ARMOR.BLD | 3388 | - | shop | Armor shop: vests, suits |
| FROB.BLD | 3548 | - | dialogue | Holographic face puzzle |
| VIEWDISK.BLD | 3544 | 13 | dialogue | Jeremiah's holodisk (damaged) |
| ARENA.BLD | 3957 | - | shop | Mech combat arena |
| WINSCENE.BLD | 2995 | 11 | endgame | Hyperpulse generator, ending |
| BARRACKS.BLD | 2990 | - | dialogue | Cadet barracks |
| LOUNGE.BLD | 1827 | - | dialogue | Rick Atlas conversation |
| WEAPON2.BLD | 1738 | 6 | shop | Weapon shop robbery |
| GARAGE.BLD | 1686 | - | shop | Mech parking |
| THEATER.BLD | 1132 | - | dialogue | Theater entertainment |
| ENDMECH.BLD | 1022 | - | dialogue | End game mech sequence |
| CLOTHES.BLD | 915 | - | shop | Clothes shop |
| ENTRANCE.BLD | 794 | 3 | shop | Star League cache entrance |
| FINDIT.BLD | 722 | 2 | dialogue | World map clue search |
| INSTRUCT.BLD | 565 | 2 | dialogue | Jeremiah's cache instruction note |
| BARRACK2.BLD | 362 | 1 | dialogue | Destroyed barracks, holodisk player |


## BLD file-name table & runtime hardening audit (2026-12-19)

**Verified static finding (F3 audit):** `DS:0x4EC2` (EXE file **`0x3F072`**) is the
26-entry far-pointer table used by `0FDC:0008`/`0FDC:1D30` to select a BLD after the
map slot→index mapping (`[0x5460]:0x4602`). Segment words are link-space `0x36DB`
(runtime `0x3858` under the load bias); filename strings live at `DS:0x478A..0x48B2`
(EXE file **`0x3E93A..0x3EA62`**), in index order:
`TRAINING, CITADEL, COMSTAR, WEAPON, ARMOR, REPAIR, BARRACKS, LOUNGE, GARAGE, HOSPITAL,
ARENA, PARTY, CLOTHES, JAIL, MAYOR, WEAPON2, THEATER, FROB, VIEWDISK, BARRACK2, ENTRANCE,
HUT, ENDMECH, INSTRUCT, FINDIT, WINSCENE` (all `.BLD`). Entry 26+ is garbage; the original
indexes unchecked. MAP1 slots 0..7 resolve to indices 0..7; MAP5 block4
`05 05 05 09 09 0f 0f 04` matches the documented GAME5 live table. See
[`map-bld-triggers.md`](map-bld-triggers.md) for the MTP layout + F3b loader slice.

**F3a runtime hardening landed (`5f1cad7` cherry-pick `fc5e45a`, 2026-12-19):**
- **B5 snapshot bug fixed:** the flat 408-byte encoding that wrote only 407 bytes
  (uninitialized-byte UB in `memcmp`) is replaced by a `BldSnap` struct of only `u8`
  arrays (alignment 1, no padding, defensive `memset`, `sizeof(BldSnap)` is the exact
  compared size; no `BLD_SNAP_N` macro remains). Snapshot now includes `room.story/stored/
  cur_story/room_active`, `menu_sel[41]`, `menu17_top/rows`, `menu14_rows`, `text_x/y`,
  `stock_count`, `draw_col`, `pos_rec`, `pos_save_x/y`, `pos_src`, `d457/d497/d4d7/d55e`,
  `arena_*`, `map4602/npc_name/bldg_name`, `adapter/w4fbc/w014a`, `unit_id_counter`.
  `loop_seen` now bypasses HALT also when `menu_cb || yesno_cb || number_cb` (host answers
  are produced after the snapshot, so a repeat cannot be proven; step cap guards).
  All 26 replay pins unchanged. Selftests: snapshot determinism under stack residue,
  stable-dispatch HALT vs mutating `room.story`, 10 alternating staged menu answers no false
  HALT.
- **B7 interactive lifetime:** `loop_stage_bld` starts a fresh session with interactive OFF
  (any pre-stage arming discarded); callers re-enable after staging. Unstage unchanged.
- **B8 host event hook:** `LoopBldEventHook(void *ctx, const BldEvent *ev)` +
  `loop_bld_set_event_hook(hook, ctx)` called synchronously at end of `bld_event_bridge`
  (bridge remains sink; hook is read-only observer; borrowed `ev`/`ev->str`, no reentry or
  mutation; reset on stage/unstage). WEAPON replay pin: 14-event order, first TEXT string
  213 bytes, per-kind counts, ctx identity, NULL clear, reset on stage.
- **B9:** `BLD_YIELD_DISPATCH` auto-resume documented as faithful to original F5 ignoring AX
  (`0FDC:01C0` 0x355-0x363); `loop_bld_post_ff_result()` records outer 0x0E AX (audit only;
  original discards; reset on stage/unstage; selftest default 0 and custom 7 still terminal/
  dispatched once). M4.2b `54bbcbc` implemented the opt-in strict-pause API (`loop_bld_set_dispatch_wait`,
  `loop_bld_dispatch_pending/case/is_outer/result`, `loop_bld_complete_dispatch`); default OFF keeps
  faithful auto-resume and all pins. Strict wait is a HARNESS extension (no original counterpart).
- **B11 waits / phase gate:** M4.2b `54bbcbc` added `BldLink.wait_phase` + `frames_phase0/1`
  and `loop_bld_set_wait_phase`/`loop_bld_wait_phases`; `1F3D:0006` reads `[32AC]` (set 0 at
  0DAB:0B95, 1 at 0DAB:0C7E; F2 `1F3D:086A` does not set it); phase 0 waits retrace-active→
  inactive, phase 1 inactive→active; F2=50 frames, FB marker=30, buffer=1. `phase_bld` keeps
  its verified no-`w014A` gate comment (models synchronous `0FDC:01C0`; case 0x25 clears
  `w014A` inside script; `w01A8` deferred outer UI phase). Hardware retrace `207F:0B40` is
  host-only; boot phase calibration/source OPEN.
- Gates: clean make 0 warnings; selftest 25 OK with data and 25 OK + 15 skips without data;
  ASan+UBSan selftest clean 25 OK (at F3a; F3b adds group 26, see below); combat_diff 209/209; ai_diff OK; full_loop strict
  0 known-open/10 controls; round_ledger 0 known-open/4 controls; live_shots 141/141
  4 notes/7 controls; verify_fixture OK; verify_bld_tools ALL CHECKS PASSED.
- **F3b world→BLD entry landed (`a34459f` cherry-pick `c0e1faa`):** new `world.c/.h`
  (MTP parser verified offsets 0x00 header/0x03 w/0x04 h/0x05 NPC 0x80/0x85 names 0x100/
  0x185 X/0x1A5 Y/0x1C5+0x1E5 alt cursor/0x205 slot map/0x215 tail/0x21D tiles
  `(raw&0x7F)>>1`; 26-name BLD table EXE file 0x3F072 strings 0x3E93A..0x3EA63; slot
  resolve 0x12/>=0x16 bypass; building trigger Y exact (M2.4 split: party X exact, story/NPC
  X±1, scan 0..0xB); D55C latch;
  WorldUnit gate; loop_enter_bld_slot/name + LoopBldEnterStatus; CLI --bld/--map --enter).
  TRAINING via loader pin HALT_FF text FNV `ec9bc5ab` trace FNV `3a8baee2` events
  `8 4 6 2 0 4 2 1 0 0 0 0 0`; `selftest_bld_world` → **26 OK groups** (data and no-data
  green; 21 skips without data). All 26 BLD replay pins unchanged.
- **F4 world/loop integration landed (`089038c` cherry-pick `46d0488`):** loop-owned
  world session APIs (`loop_world_load/unload/map/set_unit/unit/trigger/reset_trigger/
  prompt_pending/prompt_slot/prompt_answer/step/enter_slot/enter_name/bld_active`,
  `LoopWorldStep`, `loop_dispatch_key`); `phase_dispatch` routes arrows to HARNESS
  one-unit step (F4 bounds only; exact traversal/passability/deep-water/formation/scroll
  landed M2.4 `1dcc5ba`), runs trigger + D55C latch, `0800:1A13` Yes/No prompt (text_yesno; verified strings + MTP
  name + '?', order inferred), Yes enters BLD configured interactive ON/game RNG link/
  bld_dispatch_state/headless number callback; BLD-active keys go to
  `loop_bld_input_push`; terminal restores world (unit/cursor preserved, latch cleared
  HARNESS, w014A=1). CLI `--world MAP1`. OPEN: exact step/scroll/wrap
  `207F:158C/163B/16E3/17C5`, formation beyond unit0, passability/deep-water, save
  loading, original latch-clear/exit restore, world tile rendering + ordinary building entry scene clip (2026-12-27e); endgame 135D room art.
  `selftest_bld_world_loop` → 27 OK groups at F4 (29 after C6a save + UI small slice) (Citadel
  text/trace FNV `6E147638`/`D8E087D7`, Training `067A63DD`/`BC4B4FC0`; 26 replay pins unchanged).
- **G+ C6a save container landed (`8216daa`):** new `savegame.c/.h` parses/writes the verified
  3913-byte container (`0x0C` version + `0xF44` body `[0x2A0F]:C614..D557` + LE cursor X/Y;
  runtime game-state segment 0x2A0F = selector static 0x2892 + 0x17D, old 0x3092 label corrected)
  and exposes anchors/accessors; `selftest_savegame` round-trips synthetic + all six
  `original/saves/GAME1..6` byte-identically and checks GAME5 anchors (credits 57, holdings
  {0,13326,0}, cursor 0x0215/0xC035, story0 CHAMELEON) → **28 OK groups** at C6a (29 after
  UI small). OPEN full body map D40C..D44F/D50x..D557, in-game load→save identity, `[0x2A0F]`
  relocation, D390 row layout.
- **BLD UI small slice landed (`5daac0e` cherry-pick `cb0b264`):** `text_menu_set_selection(t,
  menu_id, sel)` writes menu record +8 (`tw_menu_store_sel` delegates); `bld_menu_cells_in`
  syncs menu 0x17 rows+selection before `0B5E` (record +2 top sync later landed M4.2a
  `2a8b323`: `text_menu_set_top`). `11B8:1441` `bld_disp_arena_1441` draws **0/5/10/7**
  raw RNG via `bld_rng_draw` for `arena_render_10` 0/1/2/3 (value 2 4+6; value 3 bx=4..0x34
  step 8 = 7 draws, corrected M4.2a) before `BLD_UI_11B8_1441`; `[54EC]` writes recorded
  (identity OPEN).
  `0800:2DA8` `bld_disp_0800_2da8(v,cell)` state subset: `w0150=0x55` (`0x21` when signed
  first arg v==0x0E — **not cell**), `state[0x3A]` D346 0/1; when `w014c==0` 8 draws set
  `pos_rec[i]` b9=1, b8=(d&7)<<4|cell_lookup[d&7], x/y/w4/w6 from host tables, pos_save_x/y,
  `pos_397c=0xFF`, `pos_40aa=0x10`; signed v>0x0A clears b9/pos_save (D390/D392 kept);
  v=0x80 signed negative keeps; graphics body/tables OPEN. New BldState fields `w014c[2]`,
  `w0150`, `pos_397c[8]`, `pos_40aa[8]`, `pos_cell_lookup[8]`, `pos_x_table[256]`,
  `pos_y_table[256]` (`BLD_POS_TABLE_N`, snapshot extended); `w014c` default 0 (only 1 inside
  `0800:3D40` at `0800:7306`, cleared `0800:7559`). `1543:0CDE` internal `bld_number_edit`
  fallback in cases 07/08 when `number_cb==NULL` (`BldNumberCb` remains override): "0" buffer,
  Enter accept, digits len<7 leading-zero left shift, ESC reset, Backspace truncate, others
  ignored, u32 multiply-add; keys via `BldLink` `key_read`/scripted `key_buffer_read` (same
  `1F3D:0259` model), dry/no source returns 0 without blocking (256-key guard), emits
  `BLD_EV_WINDOW_FG` 2 (adapter 0 -> 1) then 0x0F; buffer print/erase geometry later implemented for blocking stock mode 2026-12-27j (see ComStar section). New
  `selftest_bld_ui_small` → **29 OK groups** (29 data; no-data green 22 skips): menu sync +
  no-sync negative, 1441 ledger totals 2+{0,5,10,5}, 2DA8 8 draws/gate/mode/clear/negative-v,
  0CDE vectors 42/5/1234567/0/7/5 + fg/adapter0/dry/no-source/scripted; arena value 3 draw pin
  2→7 (prefix 2 + 5); 26 BLD replay pins unchanged; ASan/UBSan clean; gates green.
- **BLD outer `0FDC:0008` cleanup landed (`645efcf` cherry-pick `7234fbc`):** verified
  epilogue `0FDC:015D..01BB` (file `0xB31D`): unconditional `1E56:0281(4)`/`0388`/`0281(3)` +
  `0800:4CAC(1)` request; conditional slot==0x14 && D342 (`state[0x36]`) !=0 → `D118[i][0]=0`
  i<8 + `135D:0004` state subset (story i<4 save to `story_saved_3248`/`[54FC]:3248` then
  `story[i][0]=FF`; units i<8 `+0xC=0`; cursor 0xC06/0xC07E). APIs `bld_set_entry_index`,
  `bld_outer_cleanup`, BldState fields `d118[8][0x10]`, `story_saved_3248[4]`, `entry_index`,
  `outer_ui_id/arg`, `outer_135d_calls` (BldSnap extended); loop `LoopBldOuterKind/Step`,
  `loop_bld_outer_ledger/runs`, `loop_bld_set_entry_index/entry_index`. HARNESS: epilogue
  deferred to first `phase_bld` after terminal FF (preserves `text: barracks final id6
  window` pin); window steps direct to bridge table/window without synthetic BLD_EV counters;
  `0800:4CAC(1)` later landed M4.2a (`world_panel_draw(clear=arg)` via outer epilogue; recorded in `outer_ui_id/arg`); slot from
  `loop_enter_bld_slot/name` resolved name index, `loop_stage_bld` leaves unset. New
  `selftest_bld_outer` → **31 OK groups** (30 prior + 26 BLD pins unchanged; data/no-data
  green). M4.2a `2a8b323`: `135D:0004` tail `[4FBC]=1,[3988]=2,C620=8` and `0800:4CAC(1)` body landed; `135D` is the endgame ENTRANCE room reveal (conditional arg0x14&D342), its graphics chain/recursive `0FDC:0008(0x17)` INSTRUCT/`0AB6` and D118/3248 identities remain OPEN; ordinary BLD entry scene clips landed 2026-12-27e.
- **11B8:104E prefix+party generation landed (`62dfee8` cherry-pick `1b08411`):** `bld_disp_104e`
  replaces case 0x1E delegation: cursor `0x0A69/0x805E`; record 1 (`C625=old D456`, then
  `D456++`) `[1]=0C,[2]=09,[3]=08,[4..9]=DS:1E7A[0..5]` (01 03 02 04 04 01, file 0x3C02A),
  `[B]=07,[C]=08,[D..E]=0,[F]=0x78,[10]=0` (+0xA untouched); `D563=D55E+5=0`; slot first
  `i<4 D452==FF` else 4; COMMANDO template `2965:0x467` file `0x2B6E7` 0x7D bytes (raw FNV
  `0x4e9cf173`, after `story[0]=FF`/`[0x79]=1` `0x5248ffee`) into `story[slot]`;
  `D452[slot]=0x43` (slot4 alias `D456=0x43`), `D55E[slot]=0x92`; `D390[0..7]=4024/4056`;
  clear story[4..7][0]=FF / units[8..15][0]=FF and 24-slot `393C/406A/4036/4004`; `4074=4072=1`,
  `3999=3998=0`. RNG via `bld_rng_draw`: 3 base draws (`xbase=(d&1)+0xA72`,
  `ybase=(d&1)+0x805D`, `bound=(d&3)+0xA`), per unit 8..bound-1: staging + 6 `&1` record
  draws + `bld_disp_d6` 2D6 (`0800:19DD` = two 19F3 1D6 rejection) -> `C615/C623=10*C615`
  + 1 `%8` -> `C61F`; generated unit fields `byte0=0,+0xC=8,D55E[8+i]=FE,40A2=1C,stream
  2E0/2FE8,3928/3974=6,407A=1,4014/4046=DS:1E7A/1E82[i]+base`. Tail `push 0xFFFF; lcall
  183B:000A` file 0xE2ED remains delegated as append-only `BLD_UI_183B_000A` arg 0xFFFF with
  zero tail RNG/state; `BLD_UI_11B8_104E` retained in enum, no longer emitted. New group
  **34** `selftest_bld_104e` (33 prior groups + 26 pins unchanged; data/no-data green):
  23-draw staged sequence incl rejections, max bound 0xD -> 48 draws/5 units, record1,
  template FNV, slot0/1/4 branches + D456 alias, position copy, 24 clears, generated fields,
  16 snapshot fields; heavy2 1E updated to tail UI + 21 draws/slot4.
- **Delegated UI/body audit (read-only, 2026-12-19; items 1-4 implemented `cb0b264`):**
  - **`menu_sel→TextWindowTable` reverse sync:** original writes menu record `+8` directly
    (`1CD3:0B46-0B5C`: top=`374E`, rows=`D31A+1`, selection=0 before `1E56:0B5E(0x17)`);
    C `bld_menu_cells_in` now syncs rows + selection (`text_menu_set_selection`, `cb0b264`);
    record +2 top sync OPEN.
  - **`11B8:1441` draw ledger (M4.2a corrected):** reads `[54EA]:0010`; draws **0/5/10/7**
    for values 0/1/2/3 — value 3 loops `bx=4..0x34` step 8 (`add [bp-2],8; cmp [bp-2],0x3C;
    jl` file `0xE3C2`), i.e. **7 draws**; the earlier `0/5/10/5` audit was wrong. `11B8:137F`
    writes value1 7B/value2 12B/value3 9B (`1AD9`, 7 cells, `1CD9`); `1441` writes
    `(draw&3)+0x40` cells plus constant headers/trailers (same counts). Implemented
    `cb0b264`; M4.2a `2a8b323` records exact `[54EC]` staging writes (`arena_stage_n/off/val`,
    cap 24) and stores `(draw&3)|0x40`; `[54EC]` graphics-buffer identity remains OPEN.
  - **`0800:2DA8` state subset:** sets passability gate `[0150]=0x55` (`0x21` when signed first
    arg **v==0x0E** — not cell), `D346`, formats v, DOS drive-select `28CC(2)` (INT21h AH=0Eh, not sound), optional location graphics
    for cell 0x0B; if `[014C]==0` loops i=0..7 **8 RNG draws** writing `pos_rec[i]` x/y/w4/w6/b8/b9,
    `pos_save_x/y`, `397C[i]=0xFF`, `40AA[i]=0x10` (file 0x61A8). Implemented `cb0b264`
    (`w014c`, `w0150`, pos arrays, host tables); graphics/presentation + host table identities OPEN.
  - **`1543:0CDE` numeric editor:** fully decoded (see `engine/viewport.md` + `story-system.md`);
    implemented `cb0b264` as internal `bld_number_edit` fallback with `BldLink`/staged keys
    (`BldNumberCb` remains override); buffer print/erase geometry closed by blocking stock mode 2026-12-27j.
  - **`0FDC:0008` outer cleanup (landed `7234fbc`):** unconditionally `1E56:0281(4)`, `0388`,
    `0281(3)`, `0800:4CAC(1)` after interpreter return; when slot `0x14` and `D342 != 0`
    also `D118[i][0]=0` for i<8 + `135D:0004` state subset: story i<4 saves `story[i][0]` to
    `[54FC]:3248[i]` then sets story[i][0]=FF; units i<8 stride 0x11 `+0xC=0`; cursor
    0xC06/0xC07E. Implemented via `bld_outer_cleanup` + deferred loop epilogue; rest of
    `135D:0004` endgame tail + `0800:4CAC(1)` body landed M4.2a; endgame graphics chain/recursive `0FDC:0008(0x17)` INSTRUCT/`0AB6` and D118/3248 identities OPEN (ordinary BLD entry scene clips landed 2026-12-27e).
  - **`11B8:104E` roster audit (read-only 2026-12-19):** storage capacities = unit 16 (`104E`
    clears slots 8..15; savegame 16), story 8 (`104E` clears story[4..7]; savegame 8), D55E
    >=21/24 (`D566=D55E+8` at i=8..bound-1<=12 -> 16..20; combat up to 23); active BLD bounds
    remain 8 units / 4 story / 4 D55E (ED 0FDC:0539; 1CD3:1529). `D452[4]=D456` and
    `D452[5..7]=D457[0..2]` are aliases; saved_primary/secondary 4, unit_backup 8,
    story_saved_3248 4, BLD_POS_RECS 8 unaffected. **W1 landed `2722d41`:** capacities
    `BLD_UNIT_CAP 16`/`BLD_STORY_CAP 8`/`BLD_D55E_CAP 24`, active `BLD_ACTIVE_UNITS 8`/
    `BLD_ACTIVE_STORY 4`/`BLD_ACTIVE_D55E 4`; capacity accessors vs active loops split;
    stored/saved/unit_backup/3248 kept active-only; BldSnap test field-wise; new group 33
    `selftest_bld_roster_w1`; 32 prior groups/26 replay pins unchanged. Prefix+generation
    landed `1b08411` (see above; tail 183B:000A(0xFFFF) later implemented M4.2a `2a8b323` (`BldCombatSetupCb`, conditional RNG/state rules; full battle driver HARNESS).
    Owner decisions: D452 alias vs stored widening, public story API 8 vs 4 active, D55E
    capacity 24, 24-slot staging arrays for 393C/406A/4036/4004.
  - **Arena ids:** `0FDC:0629(8)`→`0FDC:07F7`: `0D49(0x81,0)` (8 RNG sites, several
    conditional) + `183B:000A(2)` (variable) + force render; **live-only** for exact RNG.
    `11B8:137F` one draw &3 + constant render-block writes; `207F:104E`/`207F:1DA8`/`1543:0C72`
    no RNG (graphics/window-state copies); `0800:2DA8` above. `11B8:104E` prefix decoded;
    tail `183B:000A(0xFFFF)` later implemented M4.2a `2a8b323` (0x183B calls 0490/0660/0818/0EC2: 0490 skipped arg!=0; 0660 only 14C3 result neither 0 nor 2; 0818 only no 14C3 result and all 4 story slots occupied; 0EC2 only 374C!=0 storing draw&1; full battle driver HARNESS). Roster
    widening needed for faithful 104E: capacities 16 unit/8 story/D55E>=21 vs active bounds
    8/4/4; W1 landed `2722d41`; prefix+generation landed `1b08411` (tail `BLD_UI_183B_000A`
    live-only OPEN); see roster audit.
  - **T3 non-kick hitloc capture:** 111 records lack row inputs; required fields:
    target_slot, weapon_map_396c `[0x563C]:[target+0x396C]`, link45b6 fallback
    `[0x5666]:[target+0x45B6]`, dir `[BP-0x60]`, ax_hitloc_roll after 0971 19DD
    (return trap link_phys 0x137F6 +0x17D0 = runtime 0x14FC6; hitloc call 1465:0971 file
    0x16BF1), hitloc, weapon_idx `[BP-0x72]`; capture via Spice86/DOSBox breakpoint or frame
    decode; row=`[2D11][link−dir]`, hitloc table DS:2E40 file 0x3CFF0; do not derive link/dir
    from hitloc (not unique).
  - **Order status:** menu reverse sync, `11B8:1441` ledger, `2DA8` state subset, `0CDE`
    editor landed `cb0b264`; outer `0FDC:0008` cleanup landed `7234fbc`; remaining:
    `11B8:104E` tail `183B:000A(0xFFFF)` (prefix landed `1b08411`) → `0FDC:0629`/`0D49` only
    with live capture.
- Remaining OPEN (after F4 + C6a + UI small; strict dispatch pause later landed M4.2b `54bbcbc`): full world movement
  step/scroll/wrap/formation/passability/deep-water/save loading (container exists, loop load
  not wired)/tile rendering/interior art, MTP header byte semantics, slot over-read, 0x4602
  copy mechanism, remaining delegated UI bodies/variable RNG (landed M4.2a `2a8b323`: 104E tail/137F/152F/1762/1467:0002/17B9/0CDE geometry/135D tail/4CAC(1); `2DA8`/`1441` state done, 2DA8 graphics later closed M4.4b1 `743530c`;
  outer cleanup landed `7234fbc`, its endgame 135D room graphics rest/D118/3248 identities OPEN; 4CAC body later landed M4.2a; ordinary entry scene clip landed 2026-12-27e), save full body map,
  D55E/combat opens (see combat-system).

- **M4.2a BLD helpers/tails/contract bodies landed (`2a8b323` cherry-pick `c782910`, 2026-12-24, 53 OK):**
  `bld.c/.h`: `bld_disp_arena_137f`/`bld_disp_arena_1441` record exact `[54EC]` staging writes
  (`arena_stage_n/off/val`, cap 24) and 1441 stores `(draw&3)|0x40`; `bld_disp_152f` (11B8:152F:
  full save/clear/restore, cursor `0xD10/0x7024`→`0xD00/0x7014`, `C620[0]=8`, nested
  `0FDC:0629(9)`; `[014A]!=0` fills only first empty story slot from STINGER template `2965:0x3EA`
  file `0x2B66A` FNV `CAC424B6`, `i=5→6` quirk; `[54F2]==0x2965` inferred from verified template
  array `0x2F0/36D/3EA/467/4E4`); STINGER `s_mech_stinger`; `bld_disp_1467_0002` (arg1 resets
  `C620=8`, story `+0x79/+0x7A=FF`; arg0 rebuilds `C620`; both stage menu 0x17 top=`text_y`,
  rows=occupied+1, then `text_y=0x0A`); `bld_disp_1762` ammo-purchase screen (party menu
  `1467:0B98`, story `+0x33..+0x55` ids `0x10..0x20`, process `0x18`/`>=0x1A`, capacity
  `(u8)C78F-(u8)C74B`, quantity `1543:0CDE`, per-round price `DS:0x2046+id` effective `DS:0x2060`
  `0A 0F 19 1E 1E 3C 50` for LRM5..SRM6, `0x18` constant 2 skips table read, no RNG); `bld_party_menu_model`;
  `bld_number_edit` prints buffer each pass + records `1F3D:01FB` erase geometry (`num_rect_*`,
  `num_col_base/num_row_base/num_width`: `x1=(39A0+3748)<<3`, `y1=(39A4+374E)<<3`,
  `x2=((39A0+3990)<<3)-1`, `y2=y1+7`, colour 0), public `bld_number_input`;
  `BldLink.combat_setup` (`BldCombatSetupCb`) for `183B:000A`; `BldState.mission_pending`,
  `battle_setup_arg/calls/rng/stage/window`, `party_cur_story`, `party_points`, `pos_3988`;
  `BLD_PRINT_AMMO_TEXT`/`BldAmmoText`, `BLD_PRINT_NUM_EDIT_BUF`. `font.c/.h`: `text_menu_set_top`
  (menu record `+2`). `loop.c`: `bld_menu_cells_in` syncs top/rows/selection; outer epilogue runs
  `world_panel_draw(clear=arg)` for `0800:4CAC(1)`.
  **ASM findings/corrections:** 1441 value 3 is **7 draws** (`bx=4..0x34` step 8, `cmp bx,0x3C`
  file `0xE3C2`), ledger **0/5/10/7** (old 0/5/10/5 wrong; arena value-3 total 9 draws = 48B7 1 +
  137F 1 + 1441 7); 137F writes 7/12/9 bytes values 1/2/3 (`1AD9`, 7 cells, `1CD9`); 1441 writes
  `(draw&3)+0x40` cells plus constant headers/trailers; 1762 is ammo purchase, not position/state;
  135D:0004 endgame tail `[4FBC]=1,[3988]=2,C620=8`, nested `0FDC:0008(0x17)` INSTRUCT/`0AB6` graphics OPEN,
  D118/3248 no readers in exported Reko (identity OPEN); 183B:000A arg FFFF `[bp-6]=1` skips 0490,
  0660 only when 14C3 result neither 0 nor2, 0818 only no 14C3 result + all four story slots
  occupied, 0EC2 only `[374C]!=0` storing `draw&1`, 0490 RNG one draw &3 skip if zero; 0FDC:17B9
  re-verified end-to-end + 0B5E initial selection wrap.
  **Tests/pins:** new group 53 `selftest_bld_helpers` (**53 OK** data/no-data; no-data 90 loud
  skips per group? report count 90; data 1 skip): 137F/1441 vectors + EXE byte cross-check,
  1467 both modes, 152F STINGER, 1762 purchase/capacity-clamp/price-table, 0CDE geometry+buffer,
  135D tail, 183B host call/yield/legacy request, 0C nobody/special/bump/cancel; all 52 prior
  groups/26 BLD pins and corrected fresh pins `DE4150AE`/`89554320`/`96CB3402`/`7DF2D70B`.
  **Real play:** Xvfb/SDL title INFOCOM→copyright/Yes→O15→MAP1+panel+mech sprite intact;
  corrected-map Training route→mission text/mech/actuator stats→MAP1; no corruption; 0x0C
  exercise headless `--map MAP2 --enter 7` LOUNGE.BLD 197 dispatches text FNV `CF0F5249` trace
  `B411282D` (SDL navigation to chosen building not achieved); M4.1 arg0 not re-run SDL.
  **HARNESS/OPEN:** full 183B:000A battle driver host callback only; `[54EC]` graphics-buffer
  identity; 1762 party-menu pilot/mech formatter (closed 2026-12-27l) + damaged-weapon OOB (closed 2026-12-28b: bit-7 0x90..0xA0 skip + explicit <=0x20 guard); 1467 interactive
  assignment loop/nested `0FDC:0008(0x17)`; endgame endgame 135D room graphics chain/nested 0008(0x17)/0AB6;
  D118/3248 identities; 0x0C runtime `4602/A461/A561` buffers, `D319>15`, menu-0x14 host window;
  0CDE source-table identities `39A0/39A4/3990`/host rendering; strict dispatch pause (later landed
  M4.2b `54bbcbc`). Gates:
  make/CMake 0 warnings, ASan/UBSan/LSan clean, combat_diff 209/209, ai_diff OK, full-loop strict
  0/10, ledger 0/4, live shots 141/141 (4 notes/7 controls), fixture/BLD tools green.

- **M4.2b BLD runtime hardening + sound hooks landed (`54bbcbc` cherry-pick `9b1b407`, 2026-12-24, 54 OK):**
  `loop.c/.h`: strict dispatch pause HARNESS API `loop_bld_set_dispatch_wait(int)`,
  `loop_bld_dispatch_wait/pending/case/is_outer/result`, `loop_bld_complete_dispatch(int result)`;
  default OFF preserves faithful auto-resume and 26 pins; `BldState.yield_dispatch_case`.
  Wait phase APIs `loop_bld_set_wait_phase`/`loop_bld_wait_phases` + `BldLink.wait_phase`,
  `frames_phase0/1` (F2 50, FB marker 30, FB buffer 1; per phase). Demo recorder:
  `BldLink.demo_recorder` (`[56F2]:458C`), `key_record(ctx,key)`, counters
  `demo_keys_recorded`/`demo_h_remaps`. `audio.c/.h`: `audio_set_cue_cb`, `audio_set_enabled`/
  `audio_enabled` (`[015C]`), `audio_last_cue`; `battle.c/.h`: `BattleSoundCb`/`battle_set_sound_cb`.
  **Corrections:** `0x48↔F10` was wrong — `1F3D:0287` compares AX to `0x68` ASCII `'h'` and
  rewrites to `0x48` ASCII `'H'`; `207F:0B8A` already negates extended keys (`AL=0 → AL=−AH`),
  so F10 is `0xFFBC`, not `0x68`. `1F3D:0259`: `[3938]!=0` → scripted buffer `[39F8]`/`[0A0]`;
  `0x48` → `1F3D:0006(0x1E)` then next byte; `207F:3BDC` ready → `[0152]=1` + consume real key;
  one retrace; `0x50`→`[0152]=1`; `[3938]==0` → `207F:0B8A`; if `[458C]!=0` store at `[39F8]++`,
  repeat while stored byte `0x48`. `[458C]` only ever written 0 (`0800:51E0`); `1E56:0B5E`
  forces menu cursor 0 when `[3938]|[458C]` (host menu HARNESS). `[32AC]` read only by
  `1F3D:0006` (pushed into `207F:0B40`), set 0 at `0DAB:0B95` and 1 at `0DAB:0C7E`; phase 0
  waits retrace-active→inactive, phase 1 inactive→active; F2 `1F3D:086A` = `0006(0x32)` +
  `0800:2A2B` and does not set it; FB marker `0006(0x1E)`, FB buffer `0006(1)`. E4 `0FDC:0599`
  → `0800:19BF` guards `[015C]` (image initial word 1 at DS:0x15C/file 0x3A30C) then calls
  `1000:7C52` (`1FC5:0002`), 0 RNG; `[015C]` toggled by options menu (`xor byte [015C],1`,
  `0800:3CE4`); 19BF sites audited: `0800:4A7A`=0C, E4=operand, `11B8:1739`=0E,
  `135D`=0F/10/11/0A, `1631:1A13`=12, `1AE8`=0D/03/05/06/0B/01/09-or-02/04/08/07. E4 event
  bridge plays cue when sink installed; without sink (legacy/one-shot/scripted) interpreter calls
  `audio_play_cue` directly so E4 never drops; hit cue 4 (`1AE8:1A14`) wired via
  `battle_set_sound_cb`. Strict pause defers F5 dispatch and post-FF outer 0x0E; complete supplies
  recorded value -> `loop_bld_post_ff_result`; cancel restores faithful path once; mission dispatch
  keeps own wait; reset on stage/unstage. **Tests/real play:** group 54
  `selftest_bld_runtime_m42b` (**54 OK** data/no-data; 53 prior/26 BLD pins unchanged; pins
  `DE4150AE`/`89554320`/`96CB3402`/`7DF2D70B`): strict enable/disable/complete/resume/
  global return/reset/NULL/invalid, default auto-resume, 458C on/off/0x48/NULL-store/timeout/
  scripted-skip, `[0152]` discard+0x50, phase 0/1 + FB counts, E4/19BF valid/invalid/guard/
  no-device/bridge/no-double/0-RNG, deterministic twice; data shipped cue table 18 entries and
  THEATER `fa67682e/1b5fc80b` / FROB `80f72c3a/ae5e72c5` pins unchanged. Real SDL default title
  → prompt Yes→O15→MAP1+loop_run; `--new-game` MAP1 terrain/panel/sprite; `--world MAP1` Right/Down
  movement/prompt/enter BLD; `--bld TRAINING` pin `EC9BC5AB/3A8BAEE2` events unchanged; no audio
  device safe. **HARNESS/OPEN:** strict pause is a HARNESS extension (no original counterpart);
  `207F:0B40` hardware retrace host-only, phase defaults 0 (boot calibration not modeled);
  `1E56:0B5E` cursor reset in host menu; other 19BF combat/presentation sites not run by this C
  model (range cues, 19FE, 1C7A, 1CA3, 48B7(0,0), 11B8/135D/1631 UI) OPEN; cue leaf/PIT timing
  HARNESS; SDL options-menu toggle of `[015C]` not wired (`audio_set_enabled` hook). Gates: make/
  CMake 0 warnings, ASan/UBSan/LSan clean, combat_diff 209/209, ai_diff OK, full-loop strict 0/10,
  ledger 0/4, live shots 141/141 (4 notes/7 controls), fixture/BLD tools green.

- **M4.3a story-hub buildings + post-raid branches landed (`42e2687`, 2026-12-24, 55 OK):**
  `bld.h/.c`: `BldRoomHandlerCb` (E9) + `BldCondActionCb` (EA), `BldState.room_handler_cb/ctx`,
  `cond_action_cb/ctx`, `cond_block`. E9 calls hook with handler byte (`0FDC:04CC` →
  `11B8:0D58(idx)`); EA reads both bytes and calls hook with `(cond,action)` only when
  `cond_block==0` (`0FDC:0494`, `[5462]:3938==0`); operands consumed either way; legacy
  `HOOK E9/EA` trace/default record-only/lock-detection guard/pins unchanged. **Correction:**
  `D30C[0x0E]` is not a stored raid flag — F5 case `0x0E` (`1CD3:0AF2`) writes it as count of
  occupied unit slots 1..7; BARRACK2/PARTY/MAYOR/JAIL post-raid gates read that count after
  their own count step. Branch findings: CITADEL `state[1]!=0` renders "quite successful",
  `state[1]==0` "a bit of a disaster"; congrats path increments `state[6]` 1→2 (no `0x16`
  write); only first-visit path sets `0x16=FF`. BARRACKS sleep blocked by anxiety when
  `state[0]!=0 && state[1]==0`, allowed when `state[1]!=0`. JAIL `F5 0x28` sets
  `D334=state[0x28]=1` iff `w014A==0`, so the "newly-acquired Stinger" line is only reachable
  with `w014A!=0` (both tested). MAYOR chow `F5 0x2F` clamps unit-slot-0 HP `C623` (unit
  `+0x0F`) 9→5, not a D30C byte. LOUNGE Rick event requires `state[0x2E]` (set by talk case's
  `0x2D && group7 && sel0 && flags[0]` path), then sets `0x2D=0,0x2E=0,0x2F=1` (device);
  PARTY uses `0x1C/0x1D` gates and `EA(6,1)` in Rex rescue; PARTY `F5 0x1E` draws through
  existing 104E model; no RNG in other hub scripts. **Tests/real play:** new group 55
  `selftest_story_hub_buildings` (**55 OK** data/no-data; 38 real-BLD scenarios + in-code
  vectors; every scenario twice byte-identical text/trace/dispatch/state/credits/callbacks);
  all 54 prior groups/26 BLD pins unchanged; fresh pins unchanged. Real SDL default title→prompt
  Yes→O15→MAP1+world loop; CLI `--map/--enter` entered all eight hubs (MAP1:1 CITADEL,
  MAP1:6 BARRACKS, MAP11:0 BARRACK2, MAP2:2 COMSTAR, MAP2:7 LOUNGE, MAP2:8 PARTY, MAP4:6 MAYOR,
  MAP3:5 JAIL); 5 end HALT_FF, CITADEL/COMSTAR/LOUNGE/MAYOR loop under always-index-0 harness
  answers (scripted tests traverse real branches to FF); no fatal audio errors (ALSA warnings
  only). **HARNESS/OPEN:** scripted F9/F6/number answers are host side of
  `1E56:0B5E`/`0800:1A13`/`1543:0CDE`; E9 `11B8:0D58` hireling UI and EA `0800:48B7`
  presentation host hooks (args/counts tested, bodies not modelled); `[5462]:3938` identity
  OPEN; case 0x0C NPC/position runtime tables host-staged. Gates: make/CMake 0 warnings,
  ASan/UBSan/LSan clean, combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4,
  live shots 141/141 (4 notes/7 controls), fixture/BLD tools green.

- **M4.3b service/amenity buildings landed (`7c1e262` cherry-pick `5a927da`, 2026-12-24, 56 OK):**
  `bld.c/.h`: weapon price table extended to **11 entries** (`2,10,100,10,20,35,40,80,250,1500,
  1500`): entry 10 (inferno, menu `0x12` sel 2 → idx 10) reads u32 `DS:0x4F6C = 0x05DC` = **1500**
  (EXE file `0x3F11C`), matching payload text "it costs 1500 C-bills"; previously guarded OPEN;
  entry 11+ stays OPEN (overlaps hospital table `0x4F6E`). In-code D1 test updated for entry 10
  + true out-of-table case. `main.c`: group-55 replay harness extended (scripted RNG via
  `BldLink`, host menu mirrors `1E56:0B9B` into `menu_sel`, staging stored/story/cursor/flags,
  assertions menu_sel/d55e/stored/story[0]/pos_rec[0]/pos_save[0]/RNG draws/credits/state/units,
  debug trace via `BTECH_HUB_DEBUG`) and new group 56 `selftest_service_buildings`. **Coverage:**
  81 data scenarios across all nine buildings, every run twice required byte-identical:
  ARMOR 16 (leave, all vest/suit/light/heavy/ablative buys, refuse/poor, repair brand-new/
  occupied-no-armor/full/partial/refuse/unit-picker/type-5, talk, post-raid); WEAPON 10 (leave,
  traitor, all 6 bow/blade items, pistol/rifle/SMG/SRM/inferno, category loop, refuse, poor,
  talk); WEAPON2 5 (robbery fight laser rifle, escape, fight with units (heal clamp, 2 RNG
  draws), closed-after-robbery, talk); CLOTHES 5 (buy 100→65 state 0x1E/0x24, poor, second
  visit, post-raid, leave); REPAIR 12 (apprentice buy/poor/already, speed shop no-mech/mod,
  mech repair none/stored, ammo none/buy, leave/talk); GARAGE 9 (on-foot, park yes/no, exit,
  pay fee 200→50, pay-no, pay-poor, rampage, Kurita); HOSPITAL 15 (rich/poor, nobody wounded,
  doctor yes/no, paid physician, poor, flags treat-3, post-raid scorn, seminar buy/poor/unit,
  records none/agent (EA 06/01 + E9 06), MedKit, Field Surgery); ARENA 6 (post-raid, no-try,
  rent/own win, own lose, rent deposit bill); THEATER 3 (no-stay, poor, full show 9 EA hooks,
  0x2A saves staged cursor 0x0A39/0x805D, one cursor_y++). RNG only where original draws:
  hospital 1D6 rejection, arena 48B7/137F/1441, weapon2 heal clamp. All 55 prior groups/26 BLD
  pins/fresh pins unchanged; `--selftest` **56 OK** data/no-data. Real SDL: title→prompt Yes→
  O15→MAP1 screenshots (startup 623 frames, music 1/1); `--world MAP2` panel/O15 border/cursor
  render + keys delivered (map-tile draw W2/W3 OPEN); all nine entered from real slots:
  MAP2:6 ARMOR, MAP2:5 WEAPON, MAP5:5 WEAPON2, MAP2:9 CLOTHES, MAP2:3 REPAIR, MAP2:0 GARAGE,
  MAP2:4 HOSPITAL, MAP2:1 ARENA, MAP6:7 THEATER; ARMOR/WEAPON/WEAPON2/CLOTHES/GARAGE/ARENA/
  THEATER HALT_FF; REPAIR/HOSPITAL ERR_OVERFLOW only from headless always-Enter auto-driver
  (branches covered by group 56); no fatal audio (ALSA warnings). **HARNESS/OPEN unchanged:**
  delegated UI bodies `0FDC:13DE/15E6`, `1431:000A` presentation, `11B8:0002/080A/0925`,
  `207F:104E`, `1543:0C72`, mission host `0FDC:0629`; combat-outcome flags (arena steal/
  confiscated deposit) host-staged; price entry11+ OPEN. Gates green.

- **M4.3c cache/endgame buildings + story transitions landed (`c79055b` cherry-pick `aa0e07d`, 2026-12-24, 57 OK):**
  only `main.c` (+534); all opcodes/F5 cases used by the eight scripts were already implemented
  (`EA` remains opt-in `BldCondActionCb`; `cond` is ANM index → `48B7` builds `"O"+decimal(cond)+
  ".ANM"`, verified `'O'` at `3092:12` / `".ANM"` at `DS:0x0ABF` → WINSCENE O10–O14, raid O9).
  Payload corrections: HUT `ED 05 04`→0x946 (Q1 Tech +9) / `ED 06 04`→0xDBE (Q2 Medical +10; 0xDBE
  is RENDER_TEXT success page, so Q3/Q4/Tellhim/holodisk repair/cache directions/`F4 35=1`@0x1E5F
  /`F4 36=1`@0x1E62 replay, exit 0x1E67; Q1 fail F8→0x1E68 prints stammer page + machine guns +
  exit); FROB ends at payload 0xDD9 (no 0xE00+; face puzzle is HUT); ENTRANCE `F7 32`→0x80,
  `F7 36`@0x237→0x2BA; INSTRUCT/VIEWDISK linear (`VIEWDISK` ends F4 32 01 @0xDCE); ENDMECH
  `F4 3F 01`@0x5 + `F5 2D`@0xB2 (no 1000:6354/show-pattern); WINSCENE EA pairs `(0A,01)..(0E,01)`
  at 0x5/0xEB/0x354/0x4C0/0xB87 and `F7 3F`→0x874 else F8→0x999; FINDIT linear 720B. TRAINING
  correction: `F4 0D 00` + `F5 0C` at 0x1BE6 are the leave path after F8 0x1C63, not the raid
  path (raid exits 0x1BE3); raid `0x171F`/EA 09 01/`F4 24 3F` at 0x1BDE; pass route 0xA9B F7 01→
  0xFDB F4 03 00, pass table 0xFE0, 0x1C66 F1 00 +=1. Flags: `D30C[0x30]`(FROB)→0FDC:00DB viewer
  (consumer not modelled OPEN), `[0x31]`(FROB)→FROB, `[0x32]`(VIEWDISK)→FROB/ENTRANCE,
  `[0x35]`(HUT)→HUT, `[0x36]`(HUT)→ENTRANCE, `[0x3F]`(ENDMECH)→WINSCENE, D310/D311→TRAINING.
  Map mutation: `[53D0]:0x00FC`=1 new game/load, 0x0B when D310!=0 (`0800:341B`); raid calls
  `2DA8(0x0B,4)` and writes `[5604]:0xFC=0x0B` (`183B:0FC0`); `b0057` 0→1→2 via property 0x1F
  subcode 5 (`1631:1347–135E`, cap 2), read at 1543:00EB/183B:2657/0DAB:3393/1AE8:0336; loader
  consumer of `[00FC]` not located at M4.3c → closed M4.4a `ecf56a3`: write-only, explicit `2DA8(0x0B,4)`/MAP11 MTP. Group 57
  `selftest_cache_endgame`: in-code ED/F5 2D/EA/F7 32/NULL vectors + 26 real-BLD scenarios
  (HUT 5, FINDIT 1, FROB 9, ENTRANCE 3, INSTRUCT 1, VIEWDISK 1, ENDMECH 1, WINSCENE 2, TRAINING
  3) deterministic twice + carried-state chain INSTRUCT→VIEWDISK→FROB×2→HUT→ENTRANCE→FINDIT→
  ENDMECH→WINSCENE; 57 OK data/no-data; 56 prior groups/26 BLD pins/fresh pins unchanged. Real
  play: Xvfb/SDL title→prompt→O15→MAP1; 5U Citadel prompt→Enter Citadel menu; audio ALSA
  warnings only; CLI `--bld` all 8 HALT_FF; `--map MAP12 --enter 0` HUT, MAP14:0 ENTRANCE,
  MAP7:5 FROB HALT_FF; SDL walking into cache maps impractical (blank world HARNESS map). Gates
  green.

- **M4.4a map transition + story-progress/flag closure landed (`59275a0` cherry-pick `ecf56a3`, 2026-12-24, 58 OK):**
  new `story.c/.h`: `story_prop_11ab` + `StoryPropHost`/`StoryPropResult`, crit tables
  (`story_crit_band_start/len` DS:318A/3192, `story_nib_lo/hi_test/clear` DS:316A/3172/317A/3182,
  `story_critical_text` DS:315E); `StoryMapState` + `story_map_reset/new_game/after_load/raid/
  begin_load/file_name/icon_name` (`[53D0]:0xFC/0x64`, `[5604]:0xFC`, `[53D2]:3988`, `[0150]`,
  D346); `story_npc_hi/lo_nibble/pack/timer_tick/remap`; `story_marker_append/clear_tagged/
  clear_tagged_id`. Wiring only: `battle.c` marker append, `bld.c` marker clears, `world_anim.c`
  NPC countdown/remap call helpers. **Map transition:** `[53D0]` exactly 10 refs (only
  +0x30/+0x64/+0xFC); `+0xFC/+0x64` and `[5604]:0xFC` write-only — **no reader exists** (full
  absolute/ES-relative scan); MAP11 selected by explicit `2DA8(0x0B,4)` (0x14778) + MTP differs
  (building 0 Barracks vs Training Center, slot map 0x13… vs 0x00…, X/Y except slot0 zero);
  `2DA8` sets `[0150]=0x55,D346=0`, `n==0x0E`→0x21/1; first n==0x0B loads `DESTRUCT.ICN` (DS:0x5AE),
  w4FBC=1, latch 3988=1; any non-0xB with latch calls 0800:4621 restoring `BTTLTECH.ICN` (DS:0xA9A)
  clearing 3988; **M4.4b1 correction:** MTP read ALWAYS runs for every map number (old "skipped n=1/0xB/≥0xE" wrong); only trailing `28CC(2)` is conditional on n==1||n==0xB||signed n>=0xE. No runtime tile-property writer found; [0150] one
  writer pair 0x8370/0x8376 (new-game 0x32/0) and one reader pair 0x5E04/0x5E0C; D311 one absolute
  writer at 0x8ACC. Marker append fields/clear behavior confirmed (D517 never cleared; arena
  adds D497==0x8A). Flag refs D333 (6 readers/2 writers), D335 (2 readers/3 writers) decoded;
  owned roles unchanged. NPC `24C2`: D399 countdown (slot0 clamps FF when D339!=0), zero→waypoint
  D398>>4, arrival D399=RNG&0x1F/clear/remap `(old<<4)|lookup[old&7]`; initial new-game records
  are 8 RNG draws `b8=(dir<<4)|tail[dir]`, `b9=1` in 2DA8 (high nibble = waypoint/Talk group,
  low nibble = cell/tail); 2026-12-27f closes 051B b9==0 gate, unified position aliases and
  real MAP1 24C2/1631:0006 walk/arrival (group 74). Group 58 `selftest_story_state` in-code+file-backed, **58 OK** data/no-data;
  57 prior groups/26 BLD pins/fresh pins unchanged. Replay helper compile lists updated to link
  `story.c`. Real SDL/CLI regression: `--world MAP1`, `--new-game` MAP1 frame, `--map MAP1 --enter 0`
  TRAINING HALT_FF, title→prompt→O15→world loop; ALSA warnings only; post-O15 framebuffer repaint
  presentation OPEN. CLOSED M4.4b1 `743530c`: full `2DA8` graphics/3×3 map block/`[014C]`, cell table static
  2965:0030/EXE 0x2B2B0. OPEN: `[53D0]:0xFC` aliasing caveat,
  DS:2E38 source/4586/E484 consumers/slot>7 OOB, per-map NPC schedules/live original 24C2 walk
  capture, D311 reader, D333 reader branches, MAP11 tile-data diff, D390 row meaning. Gates green.

- **M3.1 natural encounters + spawner integration landed (`b74b749` cherry-pick `5ff15cd`, 2026-12-24, 59 OK):**
  `loop.c/.h`: `loop_encounter_gate`/`loop_encounter_roll` (pure `0800:0287..02B5` gate,
  1 unconditional `207F:0BC0` draw then `(RNG & (s16)D330)==0 && D310!=0 && D346==0`; D335
  decremented but untested; D33D/w014A/b0057/D30C[0] not gates); `LoopCombatSource`
  STAGED/NATURAL + `loop_set_combat_source`, `LoopNaturalResult`/`loop_natural_result`/
  `loop_arena_result`, `loop_stage_natural_bld`/`loop_natural_bld`, `loop_combat_arena`;
  internal stage/AI/outcome/restore/141a/bld-return/sync routines; `phase_timer` skips 0800 body
  while BLD/quiz/prompt/mission owns flow; `new_game_session_in/out` sync D310/D330/D335/D346;
  `loop_run` selects NATURAL; `battle.c/.h` `battle_setup_scan_28db`/`battle_marker_27c9`; CLI
  `--encounter MASK`. **D310 correction:** D310 is `D30C[4]` invasion flag, only writer
  `0FDC:0629` mission grading (r2 0x8ABE) when `3772` armed (`D311=1` if C724!=FF); pristine
  game has no random encounters until invasion; old "world-map active flag/writer 0FDC:1075"
  wrong. **28DB decoded:** center slot C620==8?4:(s8)C620 via 17BB+1314+1DF8, [5614/5616]
  step cursor, first active slot 12..23, budget 0x1E, origin (26,12), 1631:0006 with [458E/4590]
  advances, restore 2AA3; immediate loop-top match returns 0, only in-loop reach returns 1.
  **183B:000A arg0:** saves 4024/4056→D390/D392 stride 0x1A, clears arrays, places story 0..3
  (3A26/2A) and records 0..7 C620>=8 (3A16/1E), spawner only arg0, 37FE=0x0F, active scan 12..23,
  28DB replaces flag, 141A. RNG: natural pin seed 04 03 02 spawner 92 draws/6 rejection/end
  DB D6 35 records 10/13/15 story7 WASP/active {15,18,21,23}; GAME5+captured battle map seed
  04 03 02 91 draws/6 rej/B6 EB 1A/rec A4/story0/active A40000/28DB0 abort; seed 10 03 02 43
  draws/3 rej/C0 40 50/rec04/story01/active 00041000/28DB1 → 3 rounds/3 shots/final B9 D9 6B,
  credits 57→60, D335=0; arena HARNESS 0 spawner draws/21 rounds/271 shots/RNG B3 07 B1;
  traitor D330 0xFB→0x7F/C614[2] byte0=FF; real play 9 rounds/49 shots/RNG 27AD85 party wipe,
  cursor 0C45/C019 preserved. Group 59 `selftest_encounter_spawn` **59 OK** data/no-data; 58
  prior groups/26 BLD pins/fresh pins unchanged. Real SDL: title→prompt Yes→O15→MAP1 startup
  425 frames phase DONE; `--encounter 0x1F` fired natural encounter, returned to world cursor
  0C45/C019; `--new-game --encounter 0x1F --frames N`; `--dump-fb FILE.ppm` 320×200 P6 192015 B
  screenshot; M4.1 training/M4.3 buildings headless groups remain. HARNESS/OPEN: 183B presentation
  replaced by AI executor, 28DB scroll/anim not modeled, arena 183B(arg1/2) HARNESS not auto-wired
  into mission scene setup (U-C12 arena setup/render OPEN). **M3.2a `cd21f72`:** live-world prop
  0x0F was the `--world` HARNESS origin cursor (0,2) reading dither tail; real cursor `0C45/C019`
  gives 576/576 passable and natural encounters place/run; unified 24-slot record views
  (`400C=4004+8`, `403E=4036+8`, `4072=406A+8`) + `pos_409a` 24; `40A2` writers only/no reader in
  exported Reko; party wipe death prompt/restart OPEN. Gates green.

- **M3.2a combat integration closure landed (`cd21f72` cherry-pick `fdc9029`, 2026-12-24, 60 OK):**
  `bld.h` unified `BLD_REC_X/Y/ACTIVE` (`400C=4004+8`, `403E=4036+8`, `4072=406A+8`), `pos_409a`
  12→24, removed separate `pos_4072`/`arena_y_403e`; `bld.c` snapshot/`104E`/arena escape updated;
  `loop.c/.h` staging applies `183B:01F8/025E` writes and mirrors 24-slot `409A/D55E/40A2` both
  ways; `world_overlay/world_anim/saveload/mission` use unified views/24-slot `409A`;
  `LoopNaturalResult` adds `saved_positions`, `forced_engaged`, `render_map`, `invasion_prompt`;
  `main.c` group 60 `selftest_combat_integration`. **Root cause:** live-world prop `0x0F` is not
  staging — `--world` HARNESS origin cursor (0,2) makes `(x|y)>>8==0`, so `207F:104E` reads
  `0xB0B-0x11` dither tail (`0x0F`); real new-game cursor `0C45/C019` gives 576/576 passable and
  natural encounters place/run; dither ruled out. `207F:1314` over all 4096 MAP1 cursors gives
  identical `0x7AD` windows for 64K segment vs `0x3000` battle copy. **24-slot identity:**
  `1CD3:283` `[5484]:400C=4004+8`; `183B` one segment for 4004/400C, 4036/403E, 406A/4072; 0800:0C06
  /11B8:11C6 agree; record 0..7, story 0..3, extended 16..23. **183B args:** arg0 saves
  4024/4056→D390/D392; arg≠0 skips save and spawner/28DB forcing engagement (047C); arg2 runs
  1314/1DF8 map state (presentation 18EF/0E4B/06C3 HARNESS); [5474]:3772 drives pre-loop prompt
  latch. `40A2` writers `0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`; no reader → OPEN.
  Group 60: 24-slot stage/mirror/twins, arena args 1/2 (forced_engaged/render_map/invasion_prompt,
  0 spawner draws), NULL rng, data-backed live MAP1 natural encounter active `00A40000`/91
  spawner draws/6 rejects/0 rounds/0 shots on corrected city map (old 12/39 inverted-map)/
  cursor `0C45/C019`/world 1DE9 retained; **60 OK**
  data/no-data; 59 prior groups/26 BLD pins/fresh pins unchanged. Real SDL :97 title→prompt→
  O15→MAP1 (638 frames DONE); `--encounter 0x1F` live MAP1 active 00EF0000/193 draws/16 rejects/
  9 rounds/49 shots/party wipe/RNG 27AD85/cursor preserved; further encounters staged/returned.
  OPEN M3.2b (closed/revised M3.2b `0a531c5` below): 183B presentation, arena 0629(8) auto-wire,
  3992 host 14C3, 40A2 consumer, 4014/4024 overlap, D55E live capture, remaining U-C11, party
  wipe death prompt/restart (closed M3.3a `4964d7b`). Gates green.

- **M3.2b combat residual closure landed (`0a531c5` cherry-pick `3a23991`, 2026-12-25, 61 OK):**
  `bld.h/.c`: `BldState.ui_3992` ([547C]/[55F8]/[559E] shared word, in BldSnap);
  `BLD_POS_4024_X/Y` + `BLD_POS_4056_Y` macros; `bld_pos_4024_sync(st, to_4014)`; arena case
  0x23 routes `0629(8)` through `BldLink.mission` when present (legacy `BLD_UI_0FDC_0629`).
  `loop.h/.c` `loop_mission_start(st,arg)`, arg8 driven synchronously, `scene_setup(2)` runs
  `loop_combat_arena(2,rng)`, `combat_arena_verdict` D32D, `setup_arg`/3992 staging in
  `combat_stage_from_bld`. `battle.h/.c` `BattleState.setup_arg`, URBANMECH default
  `room_story_src`, ORDER_FLEE 3992 write. `story.h/.c` `story_marker_unpack`,
  `story_marker_anim_toggle`. **Arena chain:** 1CD3:1082 (file 0x191B2) push8 lcall 0FDC:0629;
  0FDC:07F7=0D49(0x81,0)→183B:000A(2)→jmp0745; 0FDC:0894 forces [bp-10]=1 for arg8 so world
  inner loop never runs and epilogue 0D1D is same far call (synchronous). **D32D (183B:136D):**
  [014A]==0 no write; 3772!=0 elude; [bp-0C]!=0 no write ([bp-0C] set 183B:0D09 iff D32F!=0 &&
  406A[0]!=0 && 0x900<4004[0]<0xA07); else D32D=1 cleared if C724[0]==FF; ARENA.BLD F7 21 pays
  +500/loss. **3992:** writers 183B:056B clear/183B:06D1 flee&&arg>0/1631:06EC attacker<0xC;
  readers 183B:07D0..0812, 0FDC:0C88 (mission args2-7 gate); loop mirrors 3992+credits.
  **4014/4024:** 4024=4014+0x10, 4056=4046+0x10; sites 0FDC:0D70, 183B:0067/141A, 0800:2517/
  31C8/6006…, 11B8:1725, 1CD3:2242/2267; synced at arena boundary (0D49 read, 141A restore).
  **[569A]:0x65B resolved:** DS:0x569A file 0x3F84A=0x27E8 = DS:0x54F2/DS:0x2DF8 far ptrs;
  runtime 0x2965; 0x65B=0x2F0+7*0x7D=URBANMECH (EXE file 0x2B8DB, FNV-1a32 0824F0ED).
  **Marker 0x7C:** 27C9 packs D497=(x|y)>>8/D4D7=x&0x7F/D517=y&0x7F; 2A93 unpacks;
  2AF7/2B0C toggles bit0 when (id&0x7E)==0x7C → two-frame impact animation. **40A2 write-only:**
  whole-EXE `A2 40` scan exactly 4 hits all writer stores (0DAB:1925/2230, 0FDC:2086,
  11B8:1818) → no consumer in shipped image. Group 61 `selftest_combat_residual`: 4024↔4014 view
  sync/NULL, marker pack/unpack/toggle/ring wrap, URBANMECH identity+FNV, flee 3992 arg2 vs
  arg0, full arena BLD run F5 23→mission0629(8)→combat→D32D→F7 21/E5 win/loss, credits, D390
  alias save/restore, twin determinism; 61 OK data/no-data; 60 prior/26 BLD/fresh pins
  unchanged. Real SDL `--new-game` MAP1 (`--dump-fb` P6 192015B); title→MUSIC_WAIT without keys;
  gdb -O0 natural encounter 183B arg0 spawn=1/9 rounds/49 shots/193 draws/active 00EF0000/cursor
  preserved; ALSA non-fatal. OPEN: D55E clip identity 1AE8:1623/1639 live capture, C620 band/
  writer unification, dummy-flag live writer, 16AB presentation/manual redraw, tail scratch-gate
  attribution, unbounded no-target/193B originals (C guards kept), AI f88978, movement/0006
  parity/full 12-pass turn order, 183B presentation, party-wipe death prompt/restart (closed
  M3.3a `4964d7b`), 32AE/3750/D346 live checks. Gates green.

- **M3.3a combat loop wiring + battle presentation bridge landed (`4964d7b` cherry-pick `3a48985`, 2026-12-25, 62 OK):** `loop.h/.c` `LoopBattleMessage` SETUP/ROUND/HIT/MISS/KILL/VICTORY/ELUDE/WIPE, `LoopBattlePresentFn`/`loop_set_battle_present_cb`, `loop_battle_view_draw`+`LoopBattleViewAudit` (frames/units_drawn/last_fnv/panel_fnv/last_message/panel_unit/bar values)/reset, `loop_set_battle_shot_path`, `loop_stage_combat_salvage_cb`/`swap_cb`, `loop_combat_death_pending`/`loop_combat_aftermath_reset`/`LoopCombatDeathAudit`/`loop_combat_death_restart`/`loop_set_death_prompt_cb`; LoopCombatResult salvage/loot swap fields; battle `BATTLE_MSG_*`/`last_shot_msg`. Victory epilogue order: 04F9 salvage gate/body before wrap-up/scrap/1251 tail (094B cash→swap tail→D335=0→heal sum/1431:000A(0)); salvage grant consumes wreck marker so scrap sees none. Death/restart: [014A] party-wipe finish; battle clears on party death (1631:1A9F/1AE8:1BD7/1CD3:139A); natural/arena drivers clear w014A/w014a/latch 0800:0496; loop_run prompt after sync stack returns, Yes→4DC7+world render invalidation, No→[0152]=1; 0800:4DC7 does not call 2DA8(4,1) (callers 0501/50C8), restart exact vector+8 draws+051B no map re-stage. Unit placement `(rel&0x7F)<<3`, 0E4B windows, C620 fallback, messages; M3.3a panel bars were audit-only HARNESS and `PARTY WIPED` was a HARNESS string absent from UNBTECH.exe; M3.3a pins 0x1200A640/0x04B9A7F9 refreshed M3.3b to 0x19FE7E9E/0xCC4C1847; exact HUD closed M3.3b below. M3.3a `4DC7` "no 2DA8" claim corrected M3.3c below. Group 62 selftest_combat_presentation 62 OK data/no-data; 61 prior/26 BLD/fresh pins unchanged. Real SDL --encounter 0x1F battle present/party wipe frame37; --death-answer no exits/yes restarts 200 frames MAP1 4DC7 cursor; deterministic. Gates green.

- **M3.3b combat presentation HUD/effects landed (`771aa10`, 2026-12-25, 63 OK):** exact HUD windows 4/3 88×88 at (8,8)/(8,104) from descriptor table 0x2B9B0, confirmed vs live capture (two stacked boxes; top Jason's/CHAMELEON, bottom command menu); 183B:000A fills window4 force text/window3 engage prompt, 183B:14C3 fills window4 via 0DAB:18E8/window3 menu; loop_battle_view_draw draws exact windows via text-window engine (clear+1E56:03F5+frame), exact 10/8-item menu with 0B5E XOR bar (record3 col0x0E), shot/crit messages, fire-FX sprite from exact stream; audit adds hud_fnv/window rects/hud_windows/hud_menu_items/hud_menu_sel/fx_sprite; bars audit-only. New battle APIs: battle_setup_force_text (Attacking force/mechs/humans strings, quirks 0800:2A69/2A7E DS:0x51B/0x51D), battle_setup_text (BATTLE_TEXT_* DS 0x3428/0x343A/0x3452/0x050D/0x3936/0x3497/0x34B8), battle_setup_engage (183B:048A..04BE; Yes 0 draws; No 1 raw draw (draw&3)!=0 evaded else fight+did-not-evade; ref 0x88/0x7E), battle_shot_text/battle_critical_text (\rMissed!/\r\x06\rHit /\rKilled him!/\rCritical!; crit shown while 0x4586 set), battle_weapon_name (DS:0x2ED8 33×0x11 incl Kick), battle_armor_type_name/max/hud_armor_text (DS:0x4DDB/0x4E8A/Ruined 0x1257), battle_hud_party_text (DS:0x121E), battle_fire_stream (DS:0x41D8 7C 7D 7C FF re-arm 1F6[0x18] 1000:5FBB), battle_unit_blit_id (stream+0x68 acting 5E8F/0xFA target 601E), battle_walk_draw_pass (Tandy-only w4FBA==1; EGA every pass), battle_marker_frame ((id&0x7E)==0x7C XOR bit0), battle_path_glyph/_run/_marker_width (DS:0x3B06; 183B:1774 width3 slots0-3/12-15 else1). No engine RNG/state changed; S62/S63_PANEL_FNV 0x19FE7E9E, S62/S63_REAL_FNV 0xCC4C1847; fresh pins and prior groups unchanged. Group 63 selftest_combat_hud 63 OK data/no-data; real SDL exact windows/menu/Killed him!, party wipe frame37, death no/yes restart, reruns byte-identical. HARNESS/OPEN: background outside windows/frame shape id0/menu default selection/pilot-mech name source/force count mapping/FX art+placement/path glyph screen placement/walk stream runtime; interactive turns, ammo/heat text, LoS, ANM clips, 24F0/2556 enum, room dummy FX, arena death prompt, swap menu/C6EB, 183B:0660 raw RNG draw + invasion-edge. Gates green.

- **M3.3c full 0800:4DC7 restart correction landed (`23dd7e4`, 2026-12-25, 64 OK):** `fn0800_4DC7` spans `0800:4DC7..5135`; calls `2DA8(4,1)` at `0800:4FF8` (8 raw NPC stock draws + map state: `[0150]=0x55`, `D346=0`, block-grid ramp, names/tables) and `051B` at `0800:5094` (unit projection) before flags 5094. M3.3a claim "does not call 2DA8(4,1)/no map re-stage" was wrong; pipeline A/B test (Muse Ember) flagged the doc-vs-Reko contradiction. `loop_restart_new_game` kept as pre-2DA8 helper; new `loop_restart_new_game_full(gs,bs)` runs pre-vector + 2DA8 tail + 051B via `loop_new_game_map` against loaded map/runtime (missing map/NULL bs guard); `loop_death_prompt` Yes calls full; `loop_world_runtime()` returns mutable pointer; startup `loop_new_game_state` 273-draw pin preserved. Group 64 `selftest_restart_4dc7` (NULL/missing-map/MAP1 16 restart draws/state `2A D1 C0`->`54 C0 A8`/w0150/D346/block grid/pos_rec/pos_save/pos_397c/pos_40aa/051B unit0/twins/startup pins/death-Yes) 64 OK data/no-data; 63 prior/26 BLD/fresh pins & HUD pins unchanged. Real SDL death-Yes returns MAP1 world C45/C019 after 200 frames; death-No exits frame37. Gates green.

- **M4.4b1 full `0800:2DA8` refresh + block-grid/codes landed (`743530c`, 2026-12-26, 69 OK):**
  `bld.h/.c` adds `Bld2da8Host` (`read_mtp`, `icn_load`, `grid_ramp`, `drive_select`),
  `BldLink.host_2da8/host_2da8_ctx`, `BldState` runtime `alt_x_table[16]`/`alt_y_table[16]`,
  `map2da8_calls/attempts/loads/failures/grid_calls/rng_draws`, `drive_select_calls/count[4]/
  other/last`, `icn_destruct_loads/icn_restore_loads/icn_load_failures`, `d1_2da8_calls`,
  `map2da8_last_found/map/cell/width/height/header[3]`, `map2da8_file[24]`; public
  `bld_invoke_0800_2da8_host()` and `bld_invoke_0800_4621()`; full `fn0800_2DA8` body: MAP
  filename, 28CC sequence, n==0x0B DESTRUCT/latch, 0800:4621 restore, MTP reads/tables, DS:170
  cell ramp host call, `[014C]` draw gate, signed-argument handling, missing/truncated MTP
  headless break, audit/ledger; legacy `bld_invoke_0800_2da8()` uses attached host or staged
  state subset. `loop.c/.h` adds parallel exact 1DE9 model (0x3000) with
  `loop_world_exact_prepare/reset/segment_mut`, `loop_world_invoke_2da8`,
  `loop_world_refresh_after_load`; loop host callbacks for MAP<n>.MTP read, DESTRUCT/BTTLTECH ICN
  decode/expand into A400, DS:170 cell ramp/raw tiles, drive-select; installed in
  `loop_bld_link_game_rng`; `loop_world_block_codes()` now returns exact `1DE9:7A4..7AC`, setter
  updates both; 32B3 3×3 cell refresh wired into `menu_after_load`; 3D40 exit exact refresh;
  4DC7/new-game build exact model without extra draws; legacy paint/deep-water page untouched;
  `startup_load_slot_cb` promotes startup dither + runs 32B3 refresh after real startup GAME5
  load. **Decode corrections:** `[bp+6]`=cell index `DS:0x170[arg6]` (world 4; 3×3 grid
  `3*row+col`), `[bp+8]`=map-number word sign-extended by callers; filename always signed
  decimal `MAP<decimal>.MTP` (0x80→`MAP-128.MTP`); MTP read NOT skipped for n=1/0xB/≥0xE, only
  trailing `28CC(2)` conditional on n==1||n==0x0B||signed n>=0x0E; `0800:28CC` is DOS
  drive-select (`INT 21h AH=0Eh`), not sound (map7 `2,1`; map1/0xB/0x0E `2,1,2`; restore adds
  `2,2,1,...`). MTP offsets: 5 header bytes; 0x80 NPC names; 0x100 building names; four
  0x20-byte tables X/Y/altX/altY; 0x10 slot map; 0x08 tail8; 0x1000 raw tiles at +0x21D; ramp
  `0x90++` into `DS:0x170[cell]` at `(header[2]<<3)+header[1]`, rows=`height>>3`,
  cols=`width>>3`, stride 8. Static caller cell table `2965:0030`/EXE file `0x2B2B0` sparse
  256 B nonzero at `0x28,4B,62,66,7D,8A,A6,B9,C2,CC,D5` (old OPEN closed). GAME5 uses
  `MAP5.MTP` (32×32, 0x400 tiles); captured base_map tiles match MAP5; with fresh 050C8 dither
  GAME5 cursor `0x0215/0xC035` → exact codes `98 99 9a 9c 9d 9e 3e 3e 3c`, cells/prop 576/576 vs
  tracked json, shadow centre 64/64, B0B intact. Captured ev028 codes `9d 9e 9f 3e 3c 26 3f 39
  27` correspond to cursor `0x0220/0xC041` (block 2,4), not save cursor; reproduced. Exact 4DC7
  order `104E(0xCC) → 2DA8(4,1) ramp 8×8 → 1DA8/1886 → 1314` gives fresh MAP1 codes
  `93 94 95 9b 9c 9d a3 a4 a5`; pinned paint page uses older inverted staging, so prior fresh
  pins stay unchanged. Group 69 `selftest_bld_2da8_full` 69 OK data/no-data; all 68 prior/26
  BLD/fresh/HUD/save/action pins unchanged. Real SDL: fresh overhead/exit/inspect; GAME5 load
  menu/startup → 8 rows 57cr; Allocate natural refusal without gdb/setter; GAME5 overhead; saves
  untouched. HARNESS/OPEN: 32B3 load refresh runs full 2DA8 on a mirror so M5.3a save-body/RNG
  pins stay (ledger 8 draws, but g RNG/BldState.rng/saved D390/state preserved; original would
  advance RNG/rewrite D390); legacy paint page/pins retain inverted staging; GAME5 s_world_map
  paint still stages MAP1 not MAP5; 207F:00D1 EGA path only counted; 0800:2913 missing-file
  UI/retry headless break; non-EGA graphics paths OPEN.


### Fresh-new-game start correction (2026-12-27, 70 OK)

- `0800:051B:068F` party layer reads `409E[i]=409A[4+i]` + `D562[i]=D55E[4+i]`, so fresh
  party slot0 = `0x10+0x96=0xA6` (8×8 on-foot), not `409A[0]+D55E[0]=0` Locust. Exact map
  staging `104E(w)→2DA8(4,1) ramp→1886→1314` + `world_refresh_block_window` (32B3/3D40) and
  SDL `2FE8:0` palette fold restore the live city/palace frame. Corrected fresh pins:
  map-only `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B`; HUD real-map
  `CC4C1847`; live 11:55 planes raw `FA1BAA06`/map `3622A872`/left `A50BCF3D` and
  `map_mcp.png` mapped `3C775705`/map `20C3C435` match 64000/64000. Straight 23L+89D now
  blocks at prop 0x79; Training route is the verified BFS detour + Right. Page-transition
  queue drain + `world_map_apply_raw` runtime tables landed same day (group 71, 71 OK). See
  `docs/engine/viewport.md` Fresh-start visual correction / page-transition section.


### Citadel Talk to others blocking flow + world NPC walk (2026-12-27f, 74 OK)

- `1CD3:0004` case 0x0C now has an interactive blocking continuation: `BldState.blocking_ui`
  is set by the loop's wait-hold switch and by `loop_stage_bld`; `bld_disp_talk` returns a wait
  (BLD_YIELD_DISPATCH) and stages `talk_wait = KEY` (Nobody bump/dialogue) or `MENU14`
  (`menu14_rows=count+1`, wrapped initial selection). The loop's BLD pause bridge renders and
  drives the nested key/menu waits and calls `bld_talk_continue(result)` before resuming the
  interpreter past F5. Nobody message, after-key menu8 row3, NPC list and NPC dialogue are
  pinned to four original EGA 320x200 frames (FNV `AAAB7A7E`, `AB41F65B`, `4DB27C0B`,
  `A02EA051`; C matches 64000/64000 each). Legacy synchronous callbacks/pins unchanged.
- `0800:24C2` world NPC movement now uses the real ported `1631:0006` step/blocker
  (`loop_world_move_0006`/`loop_world_blocker_16ab`) with the live 1DE9 window rebuilt by
  `map_window_rebuild_1314` before each call; signed dx/dy thresholds fixed to `0xFF80` (X lower) and
  `0xF080`/`0x0F80` (Y lower/upper), and `4024/4056`/`4014/4046` aliases of `4004/4036[8..23]` kept in step across
  new-game/`2DA8`/`104E`/combat-`141A`/24C2 writes. 051B NPC gate reads the unified `b9` (`D399`)
  byte: draw only when `b9==0` (old D1F9 presence model removed). Groups 49/50/60/61/74 updated
  or added; group 74 `selftest_citadel_talk` also proves real MAP1 slot4 expiry/arrival
  (`0C45/C014` → `0C66/C014`, `b8=0x27`, `b9=0x17`, dest `0C11/C059`). Fixture
  `fixtures/runtime/citadel_talk_visual_v1.json`.


### ComStar blocking stock picker + 0CDE numeric editor (2026-12-27j, 76 OK)

- **Root causes corrected:** the interactive F5 0x07/0x08 path used synchronous `menu_cb(7)`/
  `number_cb` inside `bld_dispatch_state`; in real play `menu_cb(7)` returned the current fixed
  row and `bld_number_headless` returned 0, so stock choice/quantity could not be entered.
  Cases 0x07/0x08 now return a `BLD_YIELD_DISPATCH` wait when `BldState.blocking_ui &&
  BldState.resumable_active`:
  - `BldState.stock_wait` = `BLD_STOCK_WAIT_MENU7` or `BLD_STOCK_WAIT_NUMBER`; fields
    `stock_buy`, `stock_sel`, `stock_num_len`, `stock_num_buf[8]`.
  - Public `bld_stock_wait_kind`, `bld_stock_continue_menu(st, sel)`, `bld_stock_number_key(st,
    key)`; the stock-menu confirm path shares the menu7 record selection with COMSTAR's
    Buy/Sell/Cancel and prospectus menus (Buy defaults DefHes row0, Sell defaults NasDiv row1,
    last confirmed pick persists; row wrap 3).
  - `bld_stock_number_key` matches the verified raw-key 1543:0CDE semantics: Enter accepts;
    digits append while length<7 with leading-zero collapse; ESC resets `"0"`; Backspace
    truncates (including to empty); all other keys ignored. Enter computes u32 via ×10+digit,
    ends with `BLD_EV_WINDOW_FG 0x0F`, then `bld_stock_finish` applies clamp/zero messages,
    holdings/credits movement and `BLD_UI_1631_1FDF`.
- **Loop bridge:** `loop.h` adds `LOOP_BLD_PAUSE_STOCK_MENU` and
  `LOOP_BLD_PAUSE_STOCK_NUMBER`. `loop.c` enters them from `bld_bridge_after_status`, drives
  menu7 with the normal `text_menu_begin`/`text_menu_step` engine (audit
  counters/last_menu_id/selection), and renders the numeric editor each pass: restore saved
  window cursor (`s_bld_window.cur_x/cur_y`), `text_03f5_len` prints the buffer in current
  fg (2 / adapter0 1), new `text_fill_rect_1fb` erases inclusive `1F3D:01FB` band per live
  window geometry (`BldState.num_col_base/num_row_base/num_width/num_rect_*`). After
  FE/FD/F0/03F5 events `bld_bridge_sync_window_state()` mirrors live window
  `left_x/top_y/width/cursor` into `BldState.text_x/text_y/num_*` and `draw_col`, so F5 0x06
  holding rows use live `text_y` and the stock account label draws at window6 left col 14.
  `BLD_EV_UI 1631:1FDF` redraws the left panel C-Bills field with live session credits;
  `world_bld_return`/`new_game_session_out` syncs credits/holdings/state on exit.
  `platform.c` maps SDL Backspace→`0x08`, Escape→`0x1B` (no global quit), KP0-9→digits.
- **Tests/real play:** group 76 `selftest_comstar_interactive` enters COMSTAR through
  `loop_world_enter_name` with `wait_hold=1` and drives real keys through menu 0x0A, Talk to
  others F5 0x0C key wait, Inspect accounts F5 0x06/holdings row (text_y=5), shared menu7
  defaults/wrap, buys 45 DefHes / 25 NasDiv / 3 BakPhar, sells 10 NasDiv, overbuy 9999→credits
  clamp, broke-buy gate, wrong-stock sell, zero-quantity sell, prospectus, `BLD_UI_1631_1FDF`
  panel refresh, and Leave ComStar exit sync. Legacy 26 BLD replay pins and groups 1-75
  unchanged. Real Xvfb/SDL play on fresh MAP1 via xdotool verified the same screen flow with
  digits/Backspace/Escape and live panel credit changes (35→25→21→24). Gates: make/CMake 0
  warnings, 76 OK data+no-data, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop
  strict 0/10, round_ledger 0/4, live_shots 141/141, verify_fixture/bld_tools, diff-check.


### REPAIR/Mechit-Lube ammo purchase blocking F5 0x2C (2026-12-27k, 77 OK)

- **Second 1543:0CDE caller:** the only other numeric editor caller besides ComStar
  stock is `11B8:1762` (F5 case 0x2C, used by `REPAIR.BLD` menu option 3 "Buy 'Mech
  ammunition"). It prints "Buy ammo for:", runs `1467:0B98` party-mech menu 0x17
  (candidate story-name lines + newline, menu17 rows/top texture), scans
  story[cur][0x33..0x55] for up to ten weapon ids 0x10..0x20, and for each ammo-using
  entry (raw 0x18 or signed raw >= 0x1A) clears the window, prints "Your <weapon>",
  checks max capacity; if full prints " has maximum ammunition right now." + wait-key,
  else prints " could use some ammunition. You've expended <diff> rounds.\r\rReloads
  cost <price> C-bills each.  How many do you want to buy? " and reads 1543:0CDE.
  qty 0 skips to next; qty > signed capacity prints carry warning + wait-key then buys
  capacity; buy loop deducts per-round price (DS:0x2046+id effective DS:0x2060 table
  `0A 0F 19 1E 1E 3C 50`, raw 0x18 constant 2), increments story[+0x27+i] and emits
  1631:1FDF per round; leftover prints out-of-money + wait-key; final 1FDF; after all
  weapons a bit-7-damaged entry prints the damaged warning + wait-key; no ammo-using
  entries print the no-ammo line and (unless damaged) wait-key. No RNG.
- **Blocking implementation (bld.c/.h, loop.c/.h):** `bld_disp_1762_blocking` replaces
  the synchronous path when `blocking_ui && resumable_active`. New
  `BldState.ammo_wait/stage/i/raw/damaged/found[10]/diff/price/num_len/num_buf[8]`;
  APIs `bld_ammo_wait_kind`, `bld_ammo_continue_menu`, `bld_ammo_number_key`,
  `bld_ammo_key_dismiss`. Stages `BLD_AMMO_WAIT_MENU17`, `..._NUMBER`, `..._KEY` are
  driven by loop pause kinds `LOOP_BLD_PAUSE_AMMO_MENU`/`NUMBER`/`KEY`; menu 0x17 uses
  text_menu_begin/step and calls continue_menu on confirm; numeric entry reuses the
  blocking 0CDE render band (`ammo_num_buf`, text_03f5_len + text_fill_rect_1fb);
  key waits block until real keys (WAIT_KEY_AUTO only when wait_hold off) and call
  key_dismiss to advance the current weapon stage. Legacy `bld_disp_1762` synchronous
  path, 26 BLD pins and groups 1-76 unchanged.
- **Tests:** new group 77 `selftest_repair_ammo_interactive` enters shipped REPAIR.BLD
  via `loop_world_enter_name` with wait_hold=1, stages two mechs (LOCUST/WASP) with
  D324 stored candidates and credits, navigates menu 0x15 row3 "Buy 'Mech
  ammunition", and exercises: party menu 0x17 with two candidate lines and row1
  selection; LRM10 prompt (diff 8, price 15); digits "12" over-capacity carry warning
  blocks before buying then buys 8 rounds=120cr with per-round/final 1FDF; second
  visit LRM5 (price 10) with 25cr asking 5 buys 2 rounds and blocks on out-of-money
  residual 3; third visit full magazine max message block; fourth/fifth no-ammo and
  damaged-only messages; Leave menu row5 FF world return credit sync (5cr). **77 OK
  data+no-data** (no-data 123 skips); make/CMake 0 warnings, ASan/UBSan/LSan,
  combat_diff 209/209, ai_diff OK, full_loop strict 0/10, ledger 0/4, live_shots
  141/141, verify_fixture/bld_tools, diff-check all green. Real SDL/C render uses the
  same loop paths; UI hook capture verifies the exact prompt/message text. OPEN: this
  path's frame pixels are not yet original-emulator FNV pinned; party-menu
  pilot + "'s " + mech formatter with D324 stored-char reconstruction was completed
  2026-12-27l (below); damaged-weapon read bound closed 2026-12-28b.


### 1467:0B98 party-menu pilot/mech formatter (2026-12-27l, 77 OK)

The last open 1467:0B98 print subset is now implemented in all three callers
(F5 0x22 room pop, F5 0x2C legacy synchronous ammo, and F5 0x2C blocking ammo).
Per candidate the original does:
1. `pilot = DS:0x1CA[story[slot][0x79]]` (`mov bl` zero-extended; 03F5).
2. `03F5(DS:0x2900)` = `"'s "` (3 bytes, file 0x3CAB0).
3. If D324 (`state[0x18]`) is zero: `03F5(story[slot])` from offset 0.
   If D324 != 0: write `D452[slot]` (stored byte) at scratch `3092:0012`, then
   `207F:3B68` strcpy `3092:0013` from `story[slot]+1` and print `3092:0012` —
   reconstructing the mech name whose first byte was saved into stored[].
4. `1CD3:181E` newline (`\\r`).
C helper `bld_party_print_candidate()` bounds both strings at the 0x7D story
stride (OPEN OOB guard), emits new append-only print source
`BLD_PRINT_ROOM_PILOT_SUFFIX`, and is used by `bld_disp_party_menu`,
`bld_party_menu_model`, and `bld_disp_1762_blocking`. Group 77 now checks
"Jason's LOCUST" / "Rex's WASP"; room pop tests check pilot names, suffix, normal
name printing and D324 stored-char reconstruction plus the 0x7D unterminated
guard. All 77 groups (data+no-data) remain green; legacy/headless and 26 BLD pins
unchanged. The 1762 damaged-weapon out-of-range read was closed 2026-12-28b: signed `jl` skips damaged bit-7 raws 0x90..0xA0 before name/price lookup; C adds `bld_ammo_weapon_ok`/`bld_ammo_price_for` bounds guards and sweeps 0x90..0xA0 in group 53. Remaining OPEN: screen FNV pins, 0CDE selector identities, and the distinct `183B:24F0` messages prompt.
