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

**Format 0x01** (row-major): Non-zero byte = literal run length; zero byte = extended run (next 2 bytes = 16-bit run length + 1 data byte). Used for full-screen images (BTTITLE, INFOCOM, ENDMECH).

**Format 0x02** (column-major): Same RLE scheme but column-oriented. Used for sprite sheets (MECHSHAP) and tile sets (BTBORDER).

> **Exception observed 2026-12-11:** `BTBORDER.CMP` carries format byte `0x01` (`1d 01 01 f9…`) yet decodes correctly only with the column-major walk (row-major yields vertical-stripe garbage). So the header format byte does **not** reliably distinguish row- vs column-major — verify visually per file.

RLE output = 32000 bytes (320x200, 4-bit nibbles) → converted to 1 byte/pixel.

**ANM format**: XOR-based delta decompression with accumulative frames.

---

## .CMP (Compressed Images)

- **Header**: 3 bytes (2-byte little-endian size + 1-byte format)
- **Output**: EGA planar, 4 bit-planes (B/G/R/I), scanline-interleaved or full-plane modes

Files: BTTITLE, INFOCOM, ENDMECH, BTSTATS, MECHSHAP, BTBORDER.

---

## .ICN (Icon/Tile Files)

- Same header structure as .CMP but 16-pixel-wide strips
- Contains 16x16 pixel tiles for maps
- Tilesets: MAP.ICN (~94 tiles), BTTLTECH.ICN, ANIMATE.ICN, STARLEAG.ICN, DESTRUCT.ICN
- Load sites (verified 2026-10-13 via `MOV AX,imm` + r2 alignment, extended 2026-11-04):
  DEMOFILE (DS `0x0C98`, opened via `173D:0814` — demo-record/playback or title-demo
  loader, caller ~vaddr `0x51E0`); TINYLAND.CMP (DS `0x0CBB`, full-screen show via
  `173D:063B` + `173D:049D` blit, w4FBA==2 branch, caller ~vaddr `0x5500` —
  endgame/WINSCENE path?); WWOODBT.SIF (DS `0x0AB3`, opened+read via
  `187F:33D0/3356`, boot/title cluster with BTTITLE.CMP — Westwood title-sequence
  asset, caller ~vaddr `0x4770`); ENDMECH.CMP (DS `0x4DBF`, `1000:6354` show-pattern
  — endgame image, already in story-system); INFOCOM.CMP ×3 (title-protection
  display, save, demo).
- **Pinned 2026-11-04 (E3/E4):** the ICN loader is `fn1F3D_063B` (dst `246C:244B` +
  `1F3D:049D` blit of `3092:4614`): **DESTRUCT.ICN** (DS `0x5AE`) ← `fn0800_2DA8`
  (overview/SPACE path, narrow-panel `w4FBC=1`; exact menu trigger OPEN);
  **ANIMATE.ICN** (DS `0x5BB`) ← `fn0800_320B` → falls into **`fn0800_4621`, which
  loads BTTLTECH.ICN** (DS `0x0A9A`) — the `0800:50C8` boot chain, i.e. the animated
  title screen (ANIMATE frames + BTTLTECH tiles). **MAP15.MTP** (DS `0x235D`, star
  map) ← `fn135D_055A` via `fn1F3D_0814` (size `0x300` = 768 = 32×24) — the star-map
  view.

---

## .MTP (Map Files)

### MAP1-MAP14 (Standard)
- **Header**: 3 bytes header + MapSizeX/Y + 0x80 bytes NPC names + 0x100 bytes building names + variable blocks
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

### File Layout
```
0x00-0x07: Header (8 bytes)
  [0] file_type  [1] paragraph_count  [2-5] signature (ee c6 eb ea)  [6-7] content_type
0x08-0x9F: Raw (unencrypted) metadata / cipher text — NOT bytecode
0xA0+:     Encrypted data — decrypted via ((b+41)&0xFF)^233, then processed as bytecode + cipher text
```

### Content Types
- `c0 ec` = dialogue/story
- `c0 f5` = shop/service
- `c0 f4` = special
- `c0 da` = endgame

### Text decoding (two domains — read this first, corrected 2026-12-15)

BLD bytes live in **two domains**. On disk past offset `0xA0` they are
**encrypted**; at load `fn0FDC_1D30` decrypts in place with
`dec(b) = ((b + 0x29) & 0xFF) ^ 0xE9` (decrypts `0x2328` bytes from `0xA0`).
Everything below describes the **decrypted (game-domain)** bytes unless
marked RAW.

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
  is **dead in the decrypted domain**: every post-`0xA0` occurrence in the
  26-file corpus is an opcode operand or jump-table byte (e.g. COMSTAR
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
ARMOR/COMSTAR/HUT/JAIL/PARTY/WEAPON); the `eouipment`/`ouite`/`reouest`
spellings in `docs/story/STORY_TEXT.txt` and the JSON `decoded` fields are
**stale tool garble** from the double-map bug (table applied post-decrypt),
not 1988 typos. Two REAL 1988 typos survive byte-verification (literal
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
decrypted[0xA0 + bx] = ((raw[0xA0 + bx] + 41) & 0xFF) ^ 233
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

Binary save format structure:
- 8 player infantry characters + 8 enemy infantry (17 bytes each)
- 4 lance mech slots + 4 enemy mech slots (125 bytes each)
- Map visibility (2048 bytes, bit-packed 128x128)
- Mission flags (CitadelMission, CitadelKatrinaVisit)
- Finance: C-Bills + stock values (DasHas, Nasdiv, BakPhar)
- Position: map X/Y coordinates

---

## Mech Data Format

125 bytes per 'Mech, stride 0x7D:

> **Offset correction (live-verified 2026-12-17):** `MaxArmour` = **`+0x56..+0x60`** and
> `MaxStructure` = **`+0x61..+0x68`** (wrap-up `0728:013E`/`020A` reads max at record `0x45+loc`);
> rows below showing `+0x58`/`+0x63` and the critical-slot range are stale. Remaining field
> offsets are under audit — treat ammo/heat/walk/jump/actuator rows as unverified.

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| +0x00 | 16 | Name | ASCIIZ, null-padded |
| +0x10 | 1 | Tonnage | uint8 |
| +0x11 | 11 | CurrentArmour[11] | Per location |
| +0x1C | 8 | CurrentStructure[8] | Per location |
| +0x24 | 4 | CurrentActuators[4] | Per location |
| +0x28 | 1 | EngineHeatSinks | Count (offset unverified) |
| +0x29 | 10 | CurrentAmmo[10] | Ammo bins (offset unverified) |
| +0x33 | 1 | WalkMove | Walk MP (offset unverified) |
| +0x34 | 1 | JumpMove | Jump MP (offset unverified) |
| +0x35-0x55 | - | Criticals / equipment slot data (layout not re-audited) | Slot damage tracking |
| +0x56 | 11 | MaxArmour[11] | Template maximums (**live-verified `+0x56..+0x60`**) |
| +0x61 | 8 | MaxStructure[8] | Template maximums (**live-verified `+0x61..+0x68`**) |
| +0x6B | 4 | MaxActuators[4] | Template maximums (offset unverified) |
| +0x6F | 10 | MaxAmmo[10] | Template maximums (offset unverified) |
| +0x79 | 4 | Unknown[4] | Padding |
