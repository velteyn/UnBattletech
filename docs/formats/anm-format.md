# ANM Animation File Format

## Overview

22 files: O0.ANM through O21.ANM in `original/anm/`. 88×88 pixel EGA animations
using XOR-delta RLE compression. O0–O15 are the table-driven clips, O16 is the combat
firing clip, and O17–O21 are BLD entry scene-table clips (`DS:0x141A[bld_index]`, see below). O15 has a fixed call site:
`0800:0023` in `0800:0000` entry calls `0800:48B7(0x0F)` (the title/new-game door-opening
animation in window 4 at pixel (8,8); 6 frames shown; corrected 2026-12-22). **Frame counts
corrected 2026-12-22:** header 0x00–0x1F bytes are the per-frame delay-code bytes; the
player (`0800:4A4F`) decodes frame 0 and frame k≥1 only while `hdr[k] != 0`, and the
complete stream frames equal that leading nonzero run (old table was run+1 because the
trailing partial/attempted frame was counted). All counts below are complete frames =
shown frames.

## Header Structure (0x00-0x32 = 51 bytes)

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| 0x00   | 1    | Type  | ASCII identifier byte (0x41='A' most common, also 0x42-0x47) |
| 0x01-0x1F | 31 | Padding | Zeros for O17-O20, ASCII alphabet sequence for active files |
| 0x20-0x31 | 18 | Filler | 0x01 bytes |
| 0x32   | 1    | Flag  | **nonzero** = real clip (observed `0x07` O0, `0x0A` O5/O9, `0x08` O15/O16), **0x00** = placeholder flag value on O17–O21 (still real 1-frame clips; not a reject gate, see below). (Byte `0x20` is `0x01` in all files — possibly the real "active" flag, unconfirmed.) |

Data always starts at offset 0x33 regardless of type.

## File Status by Index

Frame counts below are from the **verified decoder** (2026-09-29) — decode the stream in `0xF20`-byte
frames until exhausted. (Earlier counts in `AGENTS.md` were unverified guesses.)

| Index | File | Frames | Status |
|-------|------|--------|--------|
| 0 | O0.ANM | 18 | Active (empty-cockpit view) |
| 1 | O1.ANM | 14 | Active |
| 2 | O2.ANM | 29 | Active (pilot portrait) |
| 3 | O3.ANM | 12 | Active |
| 4 | O4.ANM | 13 | Active |
| 5 | O5.ANM | 8 | Active (pilot portrait + walking figure) |
| 6 | O6.ANM | 31 | Active |
| 7 | O7.ANM | 6 | Active (infantry rifleman) |
| 8 | O8.ANM | 3 | Active (tower/mast) |
| 9 | O9.ANM | 12 | Active (**mech stomping a downed pilot/wreck**) |
| 10 | O10.ANM | 5 | Active |
| 11 | O11.ANM | 6 | Active (spacecraft / starfield) |
| 12 | O12.ANM | 11 | Active (blonde-woman portrait) |
| 13 | O13.ANM | 3 | Active (blue-haired pilot portrait) |
| 14 | O14.ANM | 9 | Active (spacecraft / starfield) |
| 15 | O15.ANM | 6 | Door opens to fist/lance emblem — played by `0800:0000` entry (`0800:0023` → `0800:48B7(0x0F)`) AFTER the first-time/load prompt; 6 frames 0..5 shown (header stops at first 0 byte), 88×88 at (8,8) window 4, ~146 retraces, not key-skippable; consumes 1 RNG draw |
| 16 | O16.ANM | 7 | **Combat firing clip** (mech firing twin beams; post-fire `play_anm(0x10)`) |
| 17-20 | O17-O20.ANM | 1 each | **BLD entry scene clips** via `DS:0x141A[bld_index]` (26-byte byte-per-BLD-index table at file `0x3B5CA`; `0FDC:008E..00AC` calls `0800:48B7(scene,1)` before the BLD script; see table/list below) |
| 21 | O21.ANM | 1 | **BLD entry scene clip** for BLD indices 3/4/15 (WEAPON/ARMOR/WEAPON2), file `0x3B5CA` byte 21. Genuine 3328-byte 1988 file (md5 `ec8f73f3…`, restored 2026-10-13 — the old "corrupted" note described a bad 259-byte copy) |

**Verified scene mapping (2026-12-27e):** `DS:0x141A` is indexed by **BLD file index** in
`world_bld_name` order (0..25), not by an abstract scene id:
`0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0`
(anchor `DS_141A_bld_scene_anm`, file `0x3B5CA`, len 26, sha256 `710b0d54…`). Nonzero entries
play before the BLD script: CITADEL(1)→O17, REPAIR(5)/GARAGE(8)→O18, PARTY(11)→O19,
ARENA(10)→O20, WEAPON(3)/ARMOR(4)/WEAPON2(15)→O21. Every nonzero entry is a single-frame
static scene clip (frame 0, delay byte `B`/0), drawn at window 4 pixel `(8,8)` over the
retained world panel. `0800:48B7(scene,1)` always consumes one raw `207F:0BC0` RNG draw; its
gate is forced true for index `>7`, so every table scene plays regardless of `D35B` mask.
Zero entries (TRAINING and the remaining buildings) make no `48B7` call and consume no RNG.
Citadel → Request Katrina original-frame parity: full 320×200 EGA-index frames
`citadel_entry` FNV `F7B1CBB7` / `request_katrina` FNV `93D5B540`, O17 crop FNV `AF24C68A`
(fixture `fixtures/runtime/citadel_scene_visual_v1.json`, C selftest group 73); see
[`../engine/viewport.md`](../engine/viewport.md) "Building entry — scene clip, prompt and
BLD window text".

> **Rebuild bug (recorded 2026-10-13, not fixed):** `RleDecompressor.DecompressAnimation` uses a
> **little-endian** extended count and refuses flag-`0x00` files — the original is **big-endian**
> (byte-swapped word; Ghidra `FUN_287f_23ec` confirms) and plays flag-`0x00` clips (O17–O21 pass
> the `>0x10` viewport-probe gate instead). Little-endian decodes O0 as 82 garbage frames vs the
> correct 19. Fix the decoder + drop the flag gate before any ANM parity work.

## Compression: XOR-Delta RLE

### Command Format

| Condition | Encoding | Meaning |
|-----------|----------|---------|
| `byte > 0` | `count` then N distinct bytes | Copy `count` literal bytes |
| `byte < 0` | `-count` then 1 repeated byte | Repeat byte `count` times |
| `byte == 0` | `0x00` then `WORD` (**big-endian**) then 1 byte | Repeat byte `WORD` times |

> ⚠️ **Corrected 2026-09-29 (verified against the binary).** The extended count is **big-endian**
> (`mov ax,[si]; xchg al,ah`), *not* little-endian as previously written. Getting this wrong blows up
> run lengths (e.g. `05 FE` → 65029 instead of 1534) and desyncs the whole animation.

### Decompression

Buffer size: `0x0F20` (3872 bytes) = 88×88 pixels / 2 nibbles per byte.

Each decompressed byte is **XORed** against the running decoded buffer
(`buffer[i] ^= byte`). This is a delta encoding — frame N+1 stores only the
difference from frame N.

**Verifier:** the decoder is the routine at **`1000:AC12`** (file offset-derived phys `0x1AC12`;
Reko/Spice86 label `1000:C312`, aliased `19EF:245C`). One call decodes exactly **one frame** of
`0xF20` bytes into `ES:DI`, reading from the source pointer and returning the number of input bytes
consumed in `AX = SI+1 - [0xB78A]` — the caller advances the source pointer by that and loops for the
next frame. The exact loop (`r2` @ `0x1AC12`):

```
mov dx,0xF20                    ; AC12  output bytes per frame
AC15: xor bx,bx                 ; bx=0 → literal mode
      xor ax,ax ; mov al,[si]   ; control byte
      or al,al
      je  AC09                  ; 0x00 → extended
      jns AC24                  ; positive → literal
      neg al ; dec bx           ; negative → repeat (bx=0xFFFF)
AC24: mov cx,ax                 ; run count
AC26: inc si ; mov al,[si]      ; literal: next data byte each iter
AC29: xor es:[di],al            ; XOR delta; di++; dx--
      ... je AC3E (frame full)  ; or bx≠0 → loop AC29 (repeat same byte)
      ... loop AC26/AC29 ; inc si ; jmp AC15
AC3E: ret (AX = consumed)
AC09: inc si ; mov ax,[si] ; xchg al,ah ; inc si ; jmp AC23   ; extended: BIG-ENDIAN count
```

A frame ends the instant `DX` reaches 0 (runs are frame-aligned). Verified decoder output matches the
binary: **O0 = 18 complete frames** (the trailing bytes after the last complete frame are
not a playable frame; the old run+1 count was corrected 2026-12-22).

### Pixel Conversion (Write2Mode)

Each byte of decompressed data → 2 pixels:
- High nibble = pixel at position `i*2`
- Low nibble = pixel at position `i*2+1`

Result: 3872 bytes → 7744 pixels = 88×88 pixels.

## EGA Palette

Standard 16-color EGA palette (see `EGA.cs` or `Palette.cs`).

## Game Binary References

| Location | Content | Description |
|----------|---------|-------------|
| `3EDB:0AC0` | `"ANM\0" 03 00 0F 00 3F 00 "BDC\0"` | File type table — ANM max index = 15 |
| `3EDB:1E90` | `03 03 "O0.ANM\0"` | Weapon shop ammo buy UI |
| `0000:48B7` (r2 phys `0x48B7`) | `mov es,[0x53FE]; mov byte es:[0x12],'O'` | **ANM player** `play_anm(index, mode)` — builds `"O<index>.ANM"`, loads it, loops decode+blit |
| `1000:AC12` (r2 phys `0x1AC12`) | `mov dx,0xF20` … `xor es:[di],al` | per-frame decoder (see above) |

> **Triggers** (who calls `play_anm`): combat post-fire calls **`O16` (0x10)** and **`O5` (0x5)**;
> building/room interiors call it via the room push/pop path (`0FDC:1C9B`/`1A26`); intro/platform
> init calls it with other indices. See [`../combat-system.md`](../combat-system.md) §28.1a.
