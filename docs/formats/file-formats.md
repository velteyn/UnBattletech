# File Formats — BattleTech: CHI

Single authoritative reference for all game file formats.

## Contents

- [RLE Compression](#rle-compression)
- [.CMP (Compressed Images)](#cmp-compressed-images)
- [.ICN (Icon/Tile Files)](#icn-icon-tile-files)
- [.MTP (Map Files)](#mtp-map-files)
- [.BLD (Building Data / Scripts)](#bld-building-data--scripts)
- [.ANM (Animation Files)](#anm-animation-files)
- [Save Files](#save-files)
- [Mech Data Format](#mech-data-format)

---

## RLE Compression

Two formats used across CMP, ICN, and ANM files.

**Format 0x01** (row-major, `207F:22F8`; verified vs ASM 2026-12-18):
- `0x01..0x7F` = literal run: copy that many distinct bytes (advance source each byte);
- `0x80..0xFF` = signed-negative count: `neg al` = `count` repeats of the next byte;
- `0x00` = extended run: LE u16 count follows, repeat the next byte count times.
Used for full-screen images (BTTITLE, INFOCOM, ENDMECH, BTBORDER, MAP.ICN).

**Format 0x02** (column-major, `207F:2368`): Same RLE scheme but column-oriented (`di += 0xA0`, 200 column countdown, wrap `-0x7CFF` = -31999); 16-bit loop count 0 runs 0x10000 times. **Exact C decoder:** `decode_col_major_2368` (`assets.c/.h`, landed `ffc9157`); legacy `decode_col_major` treats negative counts as literals and is NOT exact (kept for old parity pins; BTTITLE.CMP exact FNV `0x5e04241e` vs legacy pin `0x0ab25950`). Used for sprite sheets (MECHSHAP) and some title assets. **Format 0x01** exact decoder `decode_row_major_22f8` (already exact); `render_icn_load` (`ffc9157`) implements `1F3D:063B` prefix + `049D` fmt routing + `22F8`/`2368`; `render_expand_0260` implements `207F:0260` (250×32 B tiles, tail 0x1F40..0x1FFF stale). Shipped BTTLTECH/MAP/STARLEAG decode FNV-1a: `0xc3537ad1`/`0x8c561185`/`0xb83e5cdc`.

> **Correction 2026-12-18:** `BTBORDER.CMP` carries format byte `0x01` (`1d 01 01 f9…`) and is decoded by the original row-major `207F:22F8` path. The old Python-derived "row-major" decoder treated `0x80..0xFF` counts as literal lengths and therefore produced stripes; the true signed-repeat rule decodes BTBORDER to a 32000-byte image with only the top-left 64×8 px (8 cells) populated (FNV-1a `0x06efbe26`). The legacy decoder is kept only for old parity vectors; C added `decode_row_major_22f8`. Header format byte does distinguish row/column paths.

RLE output = 32000 bytes (320x200, 4-bit nibbles) → converted to 1 byte/pixel.

**ANM format**: XOR-based delta decompression with accumulative frames.

---

## .CMP (Compressed Images)

- **Header**: 3 bytes (2-byte little-endian size + 1-byte format)
- **Output**: EGA planar, 4 bit-planes (B/G/R/I), scanline-interleaved or full-plane modes; BTBORDER format 0x01 is row-major signed-repeat (see RLE correction above)

Files: BTTITLE, INFOCOM, ENDMECH, BTSTATS, MECHSHAP, BTBORDER.

---

## .ICN (Icon/Tile Files)

- Same header structure as .CMP but 16-pixel-wide strips
- Contains 16x16 pixel tiles for maps
- Tilesets: MAP.ICN (~94 tiles), BTTLTECH.ICN, ANIMATE.ICN, STARLEAG.ICN, DESTRUCT.ICN
  - **World-map A400 atlas source (verified 2026-12-19):** `BTTLTECH.ICN` via `0800:4621`
    (`063B` raw[2:] → `049D` format 1 `22F8` → 32000 B nibble → `207F:0260` 250×32 B
    tiles/plane; live match except animated tiles 105/111/113). `MAP.ICN` is the overhead/star
    map atlas; `MAP*.MTP` never reaches A400. See `docs/engine/viewport.md` deep audit.
- Load sites (verified 2026-10-13 via `MOV AX,imm` + r2 alignment, extended 2026-11-04):
  DEMOFILE (DS `0x0C98`, opened via `173D:0814` by `0800:51F9` attract path when title
  music ends without a key — demo-record/playback script); TINYLAND.CMP (DS `0x0CBB`,
  boot title decoration: 0x42 cells via `1E56:0AE5` from `0D27:02FA`, not endgame);
  WWOODBT.SIF (DS `0x0AB3`, 4352-byte **PC-speaker music sequence** started/stopped by
  `0800:476D`/`204B` after BTTITLE, not a title animation; PC path `204B:0048` sets PIT0
  divisor `0x0FFF`/291.375 Hz and `204B:0298` consumes one byte per 4 ticks = 13.728 ms,
  59.744 s total; Tandy path 4 bytes/20 ticks ≈74.67 s); ENDMECH.CMP (DS `0x4DBF`,
  `1000:6354` show-pattern — endgame image, already in story-system); INFOCOM.CMP ×3
  (boot static screen `0D27:0144` 700 retraces/key-skippable, save disk check, demo).
- **Pinned 2026-11-04 (E3/E4):** the ICN loader is `fn1F3D_063B` (dst `246C:244B` +
  `1F3D:049D` blit of `3092:4614`): **DESTRUCT.ICN** (DS `0x5AE`) ← `fn0800_2DA8`
  (overview/SPACE path; `w4FBC` transition flag; exact menu trigger OPEN);
  **ANIMATE.ICN** (DS `0x5BB`) ← `fn0800_320B` (boot `0800:50C8` chain): decoded/expanded
  to `3092:D582` as the **map-tile animation source** (animated water/terrain tiles; not a
  title animation), then `fn0800_4621` loads BTTLTECH.ICN (DS `0x0A9A`) as the A400 world
  atlas. **MAP15.MTP** (DS `0x235D`, star
  map) ← `fn135D_055A` via `fn1F3D_0814` (size `0x300` = 768 = 32×24) — the star-map
  view.

---

## .MTP (Map Files)

### MAP1-MAP14 (Standard)
- **Header**: 3 bytes header + MapSizeX/Y + 0x80 bytes NPC names + 0x100 bytes building names + variable blocks (**verified layout:** `0x21D` bytes before tile data: + 4×`0x20` + `0x10` + `0x08`; tile decode `(raw & 0x7F) >> 1` — see [`map-bld-triggers.md`](map-bld-triggers.md) §MTP layout)
- **BlockFormat** (maps 1-2): 8x8 block-encoded tile data
- **LinearFormat** (maps 3-10): Linear block-encoded tile data

### MAP15 (STARMAP)
- Special 32x24 map, linear format

### Identified Maps
| File | Location | Format |
|------|----------|--------|
| MAP1.MTP | Training Center / Citadel | BlockFormat |
| MAP2.MTP | Main City / Arena | BlockFormat |
| MAP3-10.MTP | Various settlements | LinearFormat |
| MAP11.MTP | Destroyed Training Center | BlockFormat |
| MAP14.MTP | Cave / Underground | BlockFormat |
| MAP15.MTP | Star Map | LinearFormat |

---

## .BLD (Building Data / Scripts)

For the complete BLD bytecode opcode reference, see [bld-bytecode.md](bld-bytecode.md).

### File List
26 files at `../../../*.BLD`: TRAINING, CITADEL, BARRACKS, BARRACK2, COMSTAR, FINDIT, FROB, GARAGE, HOSPITAL, HUT, INSTRUCT, JAIL, LOUNGE, MAYOR, PARTY, REPAIR, THEATER, VIEWDISK, WEAPON, WEAPON2, WINSCENE, CLOTHES, ARMOR, ENTRANCE, ARENA, ENDMECH.

### File Layout (corrected 2026-12-18)
```
0x00-0x01: LE u16 payload length (== filesize - 2 for all 26 files)
0x02..   : encrypted payload -> loaded at 3092:00A0, decrypted 0x2328 bytes
           from loaded payload start (raw file offset 2)
```
There is **no plaintext 8-byte header/signature/content-type field.** Raw bytes
2-5 `ee c6 eb ea` are ciphertext of decrypted `FE 06 FD FA` (window 6 load /
clear / frame 0); raw `c0 ec` / `c0 f5` at 6-7 decrypt to `00 FC` / `00 F7`
(render-text vs state-check scripts). The loader chain is `fn1F3D_063B`
(reads the 2-byte length, then `length` bytes from raw offset 2 to
`3092:00A0`) + `fn0FDC_1D30` (decrypts `0x2328` bytes at loaded segment offset
`0xA0` with `((b+0x29)&0xFF)^0xE9`); `fn0FDC_0008` calls the interpreter at
`3092:00A0`, so `_ip=0` is raw file offset 2. The previous "file offset 0xA0"
reading conflated segment offset 0xA0 with raw file offset 0xA0 (raw offset
0xA0 is payload offset 0x9E, mid-stream). See [`bld-bytecode.md`](bld-bytecode.md).

### Text decoding (two domains — read this first, corrected 2026-12-18)

BLD bytes live in **two domains**. Raw file bytes 0-1 are the payload length;
raw bytes from offset 2 onward are **encrypted**. At load `fn0FDC_1D30` decrypts
the loaded payload from `3092:00A0` (raw file offset 2) with
`dec(b) = ((b + 0x29) & 0xFF) ^ 0xE9` (0x2328 bytes, clamped in C to payload
length). Everything below describes the **decrypted (game-domain)** payload
bytes unless marked RAW.

**Decrypted-domain rule (proven against screenshots + byte proofs): text
bytes are literal ASCII.** No substitution table applies after decrypt:

- Bytes `< 0x80` are literal characters: `0x6B` is `'k'` (19× word-internal
  in COMSTAR: Talk, stock, market), `0x59` is `'Y'` (Youngblood),
  `0x65`/`0x75` are `'e'`/`'u'` (equipment, while, your).
  Byte-proofs: raw `94 5f 5c 59` → dec `54 61 6c 6b` = "Talk";
  raw `7e 5f 71 58 71 5f 5e` → dec `4e 61 73 68 61 6e` = "Nashsan".
- `0xA0` = space, `0x00` = string terminator/skip, `0x0D` = CR and the other
  `< 0x20` controls are formatting.
- Bytes `0x80–0xE3` are **structural** (interpreter no-ops: narrative modes
  `0x9E/0x9C/0x9B/0x9F/0xA5`, separators `0xC0/0xBA/0xBB`, price codes
  `0xAF–0xBF`, sentence/para markers). They are skipped by `fn0FDC_01C0`,
  never rendered as letters.
- The `0x81–0x87 / 0x90–0x96` letter-mapping some code carries (C→B→E…)
  is **dead in the decrypted domain**: every occurrence in the decrypted
  payload of the 26-file corpus is an opcode operand or jump-table byte (e.g. COMSTAR
  `0x37e/0x3e4` are F9-table words, HOSPITAL `0x262` is an ED target), never
  a text character. Do not apply it.

**RAW-domain table (pre-decrypt only).** The table below maps RAW bytes to
the character they decrypt to — i.e. it is the decrypt function tabulated,
which is why applying it *after* decrypt garbles text (`equipment` →
`gswipmgnt`, `while` → `Ixilg`, `Talk` → `Tclk`, `Youngblood` →
`kownyblood`). It is correct ONLY for raw bytes (e.g. raw `0x81` decrypts
to `'C'`, raw `0x5F` to `'a'`); it must never touch decrypted bytes:

| Range | Bytes | Maps To |
|-------|-------|---------|
| 0x57-0x5F | 57 58 59 5A 5B 5C 5D 5E 5F | i h k j m l o n a |
| 0x60 | 60 | q |
| 0x61-0x76 | 61 62 63 64 65 66 67 68 69 6A 6C 6D 6E 6F 70 71 72 73 74 75 76 | c b e d g f y x i z l m n o p s r u t w v |
| 0x77-0x7F | 77 78 79 7A 7B 7C 7D 7E 7F | I H K J M L O N A |
| 0x80-0x96 | 81 82 83 84 85 86 87 90 91 92 93 94 95 96 | C B E D G F Y P S R U T W V |

**Corrections to old claims:** `0x6B` is NOT a control byte / terminator —
decrypted `0x6B` is plain `'k'`. The game spells `equipment`, `quite`,
`request`, `question` **correctly** (decrypted bytes verified in
ARMOR/COMSTAR/HUT/JAIL/PARTY/WEAPON); the old `eouipment`/`ouite`/`reouest`
spellings in `docs/story/STORY_TEXT.txt` and JSON `decoded` fields were tool
double-map garble, **fixed 2026-12-18** when tools switched to payload offset 2
and literal ASCII (`verify_bld_tools.py` checks clean openings/spellings and
26/26 byte-identical round-trip), not 1988 typos. Two REAL 1988 typos survive byte-verification (literal
decrypted bytes, the game displays them as-is): `craftmanship` (ARMOR @02C5,
missing s) and `proprieter` ×7 (WEAPON @027D/@0A4C/@0B60/@0CDF/@0F35/@1019,
CLOTHES @016B, for "proprietor"). Everything else a 2026-12-15 survey
flagged rejoins cleanly once split-runs are rejoined (`CWSE symbol:`,
`assets/liabilities`, `Buy MedKit`, `Hack surgeon`, `DropShip`,
`miraculously untouched`, `storeroom, stocked`). VIEWDISK @088E–@08D7 —
VERDICT 2026-12-15: **intentional diegetic corruption** (best-supported
reading, not a decode bug): the window decrypts literally to
`uxxedsd .d.dke 32fffrhntg t` inside an unconditionally rendered story page
(no branch within @07E0–@09A0 — one `RENDER_TEXT` covers the whole passage),
degrading exactly at the payload (`When you get to the cache, …`), and the
very next page frames it (`player tries repeatedly to recover… damage too
extensive. Without the password`) — matching the file's documented
damaged-disk fiction (HUT repair + S12 password). Pixel-proof still pending:
VIEWDISK plays at the cache interior (MAP14) / BARRACK2 wreckage path, both
endgame-gated, and a screenshot would show identical pixels either way — the
discrimination is literary, and it lands on intentional. Round-trip byte
identity of the JSON converter is
unaffected (`bytes` fields are raw), but **do not cite any `decoded` text**.
The same double-map lives in `BattleTechCHI` (`BldLoader` decrypts, then
`CipherDecoder` re-maps per byte) — known bug, fix queued behind the C port.

### Narrative Mode Markers
- `0x9E` = ThirdPerson
- `0x9C` = CharacterSpeech
- `0x9B` = PlayerThought
- `0x9F` = PlayerAction
- `0xA5` = Continuation

### Decryption
```
loaded[0xA0 + bx] = ((raw[2 + bx] + 41) & 0xFF) ^ 233
  (bx = 0..min(payload_len, 0x2328)-1; loaded payload start 3092:00A0 = raw[2])
```

### Interpreter Architecture
```
Layer 1: fn0FDC_0008  — Loads BLD data by index, prepares buffer
Layer 2: fn0FDC_01C0  — Bytecode interpreter (opcodes 0xE4-0xFF)
Layer 3: fn1CD3_0004  — Room/building interaction dispatcher (47 cases)
Layer 4: fn1E56_03F5  — Text renderer with word-wrapping
```

---

## .ANM (Animation Files)

- 22 files: O0.ANM - O21.ANM
- Fixed width: 88 pixels
- Start position at 0x33
- Size from first 2 bytes
- XOR-based delta decompression (accumulative frames)

---

## Save Files (No Extension)

**Verified container (2026-12-19; canonical detail in
[`memory-map.md`](memory-map.md#save-game-layout-verified-2026-12-19)):** 3913 B = `0x0F49`,
no checksum/compression/overlay:

- `0x0000` 1 byte version **`0x0C`** (checked on load; `0800:32B3` load / `0800:35D3` save)
- `0x0001..0x0F44` `0xF44` bytes raw memory image `[0x2A0F]:0xC614..0xD557`
  (runtime game-state segment 0x2A0F = selector static 0x2892 + load +0x17D; `0x3092`
  is a separate staging segment / old Reko pseudo-label, corrected 2026-12-22)
  (16×`0x11` unit/pilot records, 8×`0x7D` story slots, 2048-byte visibility, 256-byte
  D30C BLD block, flags/timers/holdings/markers — anchors in memory-map.md)
- `0x0F45..0x0F46` cursor X (`[0x246C]:A44B`, little-endian)
- `0x0F47..0x0F48` cursor Y (`[0x246C]:A44D`, little-endian)

**C implementation:** `btech-c/src/savegame.c/.h` (C6a `8216daa`) parses/writes this container,
exposes typed anchors, and round-trips `original/saves/GAME1..6` byte-identically (group 28);
remaining OPEN fields are listed in `docs/formats/memory-map.md` + WIP.

---

## Mech Data Format

The 125-byte ('Mech, stride `0x7D`) record layout is canonical in
[`formats/memory-map.md`](memory-map.md#mech-data-format-125-bytes-each-stride-07d) — do not duplicate
its offset table here.
