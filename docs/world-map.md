# World Map & Navigation — Reverse-Engineering Specification

> Canonical world-map reference. Consolidated from `WORLD_MAP_FINDINGS.md` plus the
> world-map/navigation sections of the former `TECHNICAL_ANALYSIS.md`
> (local-map destinations, §17 random encounters, §18 NPC movement).
> The old `TECHNICAL_ANALYSIS.md` §20 was a condensed subset and is merged here.
> See `docs/INDEX.md` for the documentation map.

## Local map destinations (MAP1–MAP14)

## Identified Destination Maps

- **MAP1.MTP**: Training Center (Start location).
- **MAP2.MTP**: Main City (Chameleon training, Arena).
- **MAP3.MTP**: Small outpost/village.
- **MAP4.MTP**: Large industrial complex / city.
- **MAP5.MTP**: Medium settlement.
- **MAP6.MTP**: Medium settlement.
- **MAP7.MTP**: Medium settlement.
- **MAP8.MTP**: Medium settlement.
- **MAP9.MTP**: Outpost.
- **MAP10.MTP**: Medium settlement.
- **MAP11.MTP**: Destroyed Training Center (Post-attack).
- **MAP12.MTP**: Large city/base.
- **MAP13.MTP**: Medium settlement.
- **MAP14.MTP**: Cave / Underground complex.


---


## Summary

The world map tile data has been located and decoded. It is a **64x64 grid of tile IDs** stored in the game's code segment, rendered on-screen as the Pacifica island continent with cities, roads, and varied terrain.

---

## 1. Tile Buffer Location

### Primary Tile Buffer

| Field | Value |
|-------|-------|
| Segment:Offset | `0x246C:0x244B` |
| Linear address | `0x26B0B` (in Spice86 memory dump) |
| Size | 4096 bytes |
| Grid dimensions | 64 x 64 tiles (1 byte per tile) |
| Unique tile IDs | 93 (at runtime) |
| Value range | 0x00 - 0xFF (255) |

### Dynamic Segment Allocation

At runtime, the tile buffer segment is loaded from the pointer at `DS:[0x53C6h]`. In the captured memory dump this resolves to segment `0xF187` (linear `0xF3CBB`) -- which is **empty** (all zeros), because the pointer tables in the dump reflect a non-world-map game state.

However, the tile buffer data at `0x26B0B` (segment `0x246C:0x244B`) **is populated and contains the world map**. Since segment `0x246C` is a sub-segment of physical segment `0x0000`, the tile buffer resides in the main code/data load area and gets overwritten with tile data when the world map is active.

### EXE Pre-initialized Data

The EXE file at file offset `0x29F0B` (header_size + linear `0x26B0B`) contains **76 unique values** -- pre-initialized placeholder/initial state data. At runtime, **only 718/4096 bytes remain unchanged** (17.5%), confirming the game modifies this buffer extensively based on game state, visibility, story progression, and encounter placement.

---

## 2. World Map Structure

### What the Map Shows

The 64x64 grid depicts the **island continent of Pacifica** (where the game begins), surrounded by ocean:

| Terrain Type | Tile Count | Percentage |
|---|---|---|
| Water (tile 0x00) | 727 | 17.7% |
| Land and Ground | 2,027 | 49.5% |
| City/Building | 1,080 | 26.4% |
| Roads | 262 | 6.4% |

### Common Tile ID Reference (Runtime)

| Tile ID | Count | Category | Visual |
|---|---|---|---|
| 0x00 | 727 | Ocean/Water | Water |
| 0x22 (34) | 593 | Dark ground | Land |
| 0x87 (135) | 514 | City building (most common urban tile) | City |
| 0xf7 (247) | 501 | Grass/ground variant | Land |
| 0x77 (119) | 157 | City/building | City |
| 0x88 (136) | 134 | Building | City |
| 0xff (255) | 131 | Ground | Land |
| 0x99 (153) | 111 | Road tile | Road |
| 0x2a (42) | 103 | Medium ground | Land |
| 0xbb (187) | 79 | Building | City |
| 0xa2 (162) | 71 | Wall/barrier | Structure |
| 0xaa (170) | 66 | Road variant | Road |
| 0x07 (7) | 61 | Structure/wall | Structure |
| 0x55 (85) | 60 | Structure | Structure |
| 0xf5 (245) | 53 | Light grass | Land |
| 0x39 (57) | 45 | Transition tile | Land |

---

## 3. Identified City / POI Locations

Cities and points-of-interest form distinct clusters. Detected via connected-component analysis of city-tile tiles `{0x07, 0x55, 0x77, 0x78, 0x85, 0x87, 0x88, 0x89, 0x8a, 0xb0-0xbf}`:

| # | Location | Center (X,Y) | Bounding Box | Likely Identity |
|---|---|---|---|---|
| 1 | Training Center area | (26, 5) | (22,3)-(32,7) | Citadel + Training buildings (MAP1) |
| 2 | Main city hub | (28, 10) | (22,8)-(33,13) | Barracks, shops, ComStar (MAP2) |
| 3 | East-central settlement | (32, 18) | (24,15)-(35,20) | Town cluster (MAP3-4 type) |
| 4 | Northwest settlement | (10, 10) | (8,8)-(13,11) | Small outpost |
| 5 | Southeast island outpost | (55, 8) | (52,7)-(57,10) | Island town |
| 6 | West coast town | (9, 21) | (8,19)-(12,23) | Outpost (MAP5-8 type) |
| 7 | Central village | (42, 25) | (40,23)-(45,28) | Outpost |
| 8-10 | Southern settlements (3x) | (5,49),(5,54),(5,59) | (0,48)-(12,60) | Row of coastal towns |
| 11 | Large southern city | (33, 49) | (24,46)-(44,53) | Major southern settlement |

### Start-map building entrances (local-map coordinates, live-verified 2026-09-28)

The **start map**'s buildings are joined by a road (see
[`engine/input-navigation.md`](engine/input-navigation.md) for how building entry works). Entrances are
trigger tiles; live-verified ones:

| Building | Entrance tile | Approach |
|---|---|---|
| Citadel | ≈ `(34,10)` | north edge of the road |
| ComStar Station | ≈ `(51,10)` | road **east along y=12** to its end, then **north** up the vertical road, into the gap between the two red wings (flanked by blue domes) |

ComStar is also present in **other cities**; the older `(27,9) map 2` note may describe a different one.

### Hut-tile gating (S11 — closed 2026-11-05, static; "flag" refuted)

WT3 claims Tellhim's hut *"won't appear on the map unless you view the
holocard."* No such gate exists in the code or data:

- **No BLD flag gates any map tile.** `F7 0x35` has zero consumers in any BLD;
  `F7 0x36` fires only at ENTRANCE.BLD `0x239` (the **cache door** password,
  not the map). HUT's `SET 0x35/0x36` pair (gauntlet win, itself unreachable
  per S10) is the only writer.
- **No code reads `0x36` at all.** `0x35` (`0D335`) is the **heal cooldown**
  (`fn1431_000A`: nonzero → skip; set `0x3F` post-heal; DEC'd per tick in the
  main loop) — HUT's `SET 35=01` collides with it and decays in ~1 tick.
- **Building tables are static.** The position tables (`0x4564`/`0x4596`)
  are only ever *read* (blit sources in `fn0800_2DA8`); no writers found, and
  no flag-conditional turned up in the sampled building-draw paths.
- Therefore the parenthetical is **knowledge-gating, not a code gate**:
  viewing the disk tells you *where* to go (and WT3/WT2 hand out the sector /
  lat-long outright); the hut tile (MAP14) is always present and enterable.
  **Live recipe to confirm:** walk to the hut sector pre-viewing — if the tile
  + HUT.BLD entry work, closed for good.

---

## 4. Coordinate System

### Tile Buffer Access

```
Tile X = (wA44B & 0x7F) >> 1   -> 0-63
Tile Y = (wA44D & 0x7F) >> 1   -> 0-63
Tile index = Y * 64 + X         -> offset within 4096-byte buffer
```

### Display Viewport

The world map is composed by `fn207F_18EF` as **13 tile rows × 13 full 16×16 tiles + one
half-width side byte** (8-px partial rows by cursor Y parity; 216×200 px map region, cols 13..39); see
[`engine/viewport.md`](engine/viewport.md). `fn0800_2A93` is **not** the base-map renderer: it is
the **64-entry dynamic marker/object overlay** (combat/story markers) drawn from four arrays in
the game-state segment `[0x538Ah] = 0x2A0F` (live):
`D457[64]` marker/tile id, `D4D7[64]` X low 7 bits, `D517[64]` Y low 7 bits, and `D497[64]`
packed high bits (low nibble = X bits 8–11, high nibble = Y bits 12–15); counter `D557` (word,
low byte wraps at `>=0x40` back to 0). Descriptor far pointers for the ids live at
`[0x539E]+0x39FA + id*4` (offset,segment); writer `1F3D:070A` stores to `[0x56FC]+0x39FA`.

### Save Game Coordinates

Save game positions (at offsets `0x0F45` and `0x0F47` in the save buffer) encode the player's world map location. Values like 57582, 45168 appear large because they encode sub-tile or pixel-level positioning:
- Low 7 bits encode sub-tile position (0-127 -> 0-63 after shift)
- High bits may encode map page/region flags

### Visibility Grid

The visibility system uses a **128x128 bit-packed grid** (2048 bytes), saved at save game offset `0x04F9`. Each world map tile (64x64) corresponds to a 2x2 block of visibility bits:

```
world_tile_visible(x, y) = visibility_bit(x*2, y*2) | visibility_bit(x*2+1, y*2) | ... etc.
```

---

## 5. How the Tile Buffer Gets Populated

### Architecture

The world map data flow is:

1. **Data source**: Embedded in the EXE at the tile buffer location (`0x246C:0x244B`). 76 unique initial tile values form a template.

2. **Runtime buffer relocation**: The code uses segment pointers from `DS:[0x53C6h]` -> `0xF187` at runtime. However, the actual world map tile buffer lives in the `0x246C` sub-segment (within physical segment `0x0000`) because the game reuses that address space.

3. **Source copy**: `fn0800_48B7` (at `0x0800:0x48B7`) orchestrates world map initialization:
   - Copies `0x3F00` bytes from segment `0x3092` (save game/game state) to a work area
   - Clears `0x1E78` bytes starting at `0x244B` (the tile buffer area)
   - Calls `fn0800_1AFD` — note: 1AFD is the ANM frame step / CGA frame expansion helper (not a tile-buffer copy; the old attribution here is stale)

4. **Game state overrides**: The tile buffer is then modified based on:
   - **Visibility** (`0xCB0C` bitmask in segment `[0x538Ah]`) -- explored/unexplored areas differ
   - **Story progression** -- buildings change (e.g., Citadel destruction in MAP11)
   - **Encounter placement** -- `fn183B_27C9` writes to the 0xD457/0xD497/0xD4D7/0xD517 arrays

5. **Rendering pipe**: `fn0800_051B` calls `fn0800_2A93` for the 64-entry marker overlay and also paints the unit-slot descriptors; the **base map** is composed by `207F:18EF` into the VRAM composition page (`AC00`/staging) and committed by `1F3D:06C3`.

### Key Functions

| Function | Address | Role |
|---|---|---|
| `fn0800_2A93` | `0800:2A93` | **64-entry marker/object overlay painter** (not base map); culls/relocates D457/D497/D4D7/D517 entries, animates 0x7C–0x7F, calls 0377 (AC00) or 28EB (staging) |
| `fn0800_1AFD` | `0800:1AFD` | ANM frame step / CGA frame expansion helper (`23EC` decode → `0163`→`246C:336B` on w4FBA=0); not a world-map tile copy |
| `fn0800_48B7` | `0800:48B7` | ANM player `play_anm(index, mode)` (`ES=[53FE]` writes `'O'` filename; see combat §28.1a); for staged indices copies `0x3F00` B `3092:12 -> 246C:42C3` + clears `0x1E78` B at `244B` (`49CE`, calls `1AFD`); entry `4900` draws `207F:0BC0` once |
| `fn0800_051B` | `0800:051B` | Main unit processing -- calls tile renderer, initializes unit data |
| `fn183B_27C9` | `183B:27C9` | Writes to tile data arrays (0xD457, 0xD497, 0xD4D7, 0xD517) |
| `fn207F:28EB` | `207F:28EB` | Tile blit to framebuffer |
| `fn207F:23EC` | `207F:23EC` | XOR-delta/ANM frame decoder into ES:DI (returns length; used by 0800:1AFD) |

### Array Layout (segment pointed by `DS:[0x538Ah]`)

| Offset | Size | Content |
|---|---|---|
| `0xD457` | 64 | Marker/tile id (0x7C/0x7E/0x7F/0x80/0x81/dynamic; bit0 toggled for animated 0x7C–0x7F) |
| `0xD497` | 64 | Packed high bits: low nibble = X bits 8–11, high nibble = Y bits 12–15 (written as high byte of wordA\|wordB) |
| `0xD4D7` | 64 | X low 7 bits (`wordA & 0x7F`) |
| `0xD517` | 64 | Y low 7 bits (`wordB & 0x7F`) |
| `0xD557` | 2 | Next-slot counter (word increment; only low byte compared/written; wraps to 0 after 0x3F → 0x40) |
| `0xCB0C` | 2048 | Visibility bitmask (128x128 bit-packed?) |

---

## 6. Is the World Map Procedural?

**Partially.** Our analysis shows:

- The **base terrain** (water vs land, ground types, road network) is **pre-defined** in the EXE's initial data at the tile buffer address. The map is not fully procedurally generated.
- However, **building/city tiles** and **road visibility** are **state-dependent**:
  - The `0xCB0C` visibility grid controls what tiles are "explored"
  - Story progression modifies building tiles (e.g., destroyed Citadel)
  - Encounter placement writes specific tile values into the `0xD457` array for the 8x8 viewport
- The tile differences between EXE (76 unique, 718/4096 matching) and runtime (93 unique) suggest **~17 new tile types appear at runtime** through game state modifications

**Conclusion**: The world map is a **static template modified by dynamic game state**. No separate world map file exists because the data is embedded directly in the executable and modified in-place.

---

## 7. Tile ID Mapping to MAP.ICN

The tile buffer values (0-255, with 93 unique) **directly index into the game's tile graphics**. From the tile property table at `0x246C:0x7AD` (256 entries), we can see that values > 93 appear and have property entries, meaning the game supports many tile types beyond MAP.ICN's 94 apparent tiles.

Likely explanation: **MAP.ICN contains 94 base tiles, but the EGA planar tile system allows tiles to be re-colored or variant-selected through palette manipulation or by loading additional tiles from ANIMATE.ICN, BTTLTECH.ICN, or other ICN files.** The tile IDs in the world map buffer are the actual display indices.

## 7a. Tile properties & passability (B6 — decoded 2026-09-28)

**There are no "water"/"wall" bit flags.** Each tile has a single **property byte** (the `+0x7AD`
table), and passability is a **magnitude threshold against a per-scene gate `t0150`**:

```
tile_prop = ([0x5586]->ptr09ED + tile_index)[0x7AD]      # byte
if (t0150 > tile_prop)  → PASSABLE
else                    → BLOCKED
```

- Reader: **`fn1631_0006`** (LoS tile-step pathfinder; also `fn1631_17B9`) — Reko
  `UNBTECH_1631.c:90` (`if (seg558A->t0150 > …[0x07AD])`) and `:100` (`… >= t0150 → blocked`).
- **`t0150`** is not constant: `fn135D` sets it per scene — `w0150 = 0x8B` (139) or `= 0x21` (33)
  (`UNBTECH_135D.c:648/753`). So the same tile is passable or not depending on the location's gate;
  higher property = harder terrain.
- **Correction:** the earlier "which bit = Water / Wall" premise was wrong — the property is a
  magnitude. `0xFF` = maximally blocking.

Two *different* tables are easy to conflate:
| Table | Access | Used for |
|-------|--------|----------|
| **Passability property** | `[0x5586]->ptr09ED + tile + 0x7AD` (also `[0x5588]`) | movement blocking (`prop < t0150`) |
| **Terrain TN modifier** | `[0x5654]->0x32C6`, stride **0x30** per unit | combat to-hit `+ (value + 1)` (§combat-system §6.2) |

---

## 7b. Water movement and the deep-water block (verified live 2026-12-17)

**Regular water** (tile `0x00`, property `8` from the §7a per-tile table) is passable but slow:
the movement step adds the tile property as a delay (training text: *"your 'Mech moves slower
through forest and water, and it really slows down in heavy forest"*, `STORY_TEXT.txt` line 73).
Water has no cooling effect in combat (§combat-system §26).

**Deep water blocks crossing at 8×8-tile block boundaries.** The EXE string
`The water is too deep that way.` (file `0x3a5c0`, DS offset `0x410`) is printed by the world-map
arrow-key handler static `0x1C12` (file `0x5012`; live DOSBox `0x0824:0x1C12`):

- The check runs only when the cursor's raw coordinate low nibble is on a block edge
  (`tile = (raw & 0x7F) >> 1`; Right/`dx>0` requires `X&0xF == 0xF`; Left/`dx<0` `X&0xF == 0`;
  Down/`dy>0` `Y&0xF == 0xF`; Up/`dy<0` `Y&0xF == 0`).
- The direction maps through `DS:0x4A0` (`00 05 03 00 07 08 06 00 01 02 …`) to a slot in the
  9-byte table at `ES:0x7A4`. That table is the 3×3 neighbourhood of **8×8-tile block codes**
  around the cursor block (NW,N,NE / W,C,E / SW,S,SE; Right = `+5` E, Left = `+3` W,
  Down = `+7` S, Up = `+1` N). It is refreshed after each move from the two 64-byte 8×8 block
  grids at `ES:0x424` and `ES:0x664`, ORed per block.
- If the selected neighbour block code is **`0x0F`**, the routine sets `bD55C=1`, shows the
  dialog, and returns non-zero so the cursor does not move.

**Live proof:** at tile `(39,34)` (cursor words `0x034F`/`0xC044`, block `(4,4)`), pressing Right
hit the check with the east neighbour block `(5,4)` code `0x0F`; the dialog appeared and the
cursor stayed at `0x034F`. The **per-tile property** `0x0F` (`tile ids 0x0F/0x48/0xA2`, e.g.
`(12,34)`) is unrelated — this check reads the 8×8 block grids, not the §7a per-tile table. The
starting region's block grids contain no `0x0F` blocks (`0x3e/0x3c/0x3f/0x90–0x9f`); the
coastal/sea grids do.

**M2.4 C implementation (`1dcc5ba`, 2026-12-23):** `world.c/.h` exposes `world_passable(prop,gate)`
(strict `prop < gate`), `world_tile_prop`, `world_cursor_tile_x/y`, `world_deep_mask/slot/water`
(`WORLD_DEEP_WATER_MESSAGE`), `world_step_prop_index` (exact window-cell identity: `x =
form_dx+dx+0x1A`, `y = form_dy+dy+0x0C`, row `((y&~1)>>1)*0x18` from `DS:0x48C`, col
`sar(x-0xD,1)`, parity `+1/+0x18`, added to `[09ED]` lands the cursor window cell for even
cursor words), `world_step_blocked`, `world_formation_delta` (file `0x3DBC6` party/story
tables, slot0 `(0,0)`), `world_direction_label` (`DS:0x160` → `DS:0x1AA` `"\rNorth"`..`"\rNorthwest"`,
segment `0x36DB`; printed into window4 by 0800:00B3..00E3 landed 2026-12-27c), `world_check_building_trigger_exact` (party loop X/Y exact;
the older `world_check_building_trigger` is the story/NPC ±1 helper). `map_window.c/.h` adds
`map_window_prop`, `map_window_cursor_word_step/step` (exact `207F` wrap/page change/3×3
shift/3-cell rebuild/`1886`/queue; later split into per-axis `map_window_scroll_step` for the
exact 0800:218F drain order). `loop.c` stages exact traversal, `[015A]` repeat
(`loop_world_repeat_key`), deep latch/message and gate/cursor accessors. The `2DA8/1DA8` queue
drain body (`[53D0]+0x30` ramp start) landed later (M4.4b1 + 2026-12-27b runtime table sync);
the 9-byte `ES:7A4` table is refreshed by the scroll rebuild/1314 and mirrored to the exact page.

---

## 8. ASCII Map (64x64)

Full 64x64 ASCII World Map of Pacifica

```
Legend: ~=Water  ░=Light  ▒=Medium  ▓=Dark  █=City  ═=Road  ║=Wall  #=Structure
```

### Left Half (Columns 0-31)

```
 0|~.█═█.█═░.~█═█.█═░..█═~.█═░.#▒.░|
 1|▒░▒#█▒█▒█▒█▒█▒█▒▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓|
 2|█═▒═══░░░█▒║░░░░░║░║░░░░░║░║░░░░|
 3|#▒░══.▓░░═▒░══.▓░#═▒▒═══════════|
 4|═░░█▒▒░═#██#░░░░▒.══▒▒════█═▒▒══|
 5|░═.#░═.▓░▒░═.▓░░░░═.▓░#░═.▓░#░═.▓|
 6|█░░▒█▒█▒█▒█▒█▒█▒▒▒██████████████|
 7|═░▒═║═░▒░░░░░░░░░░░░░░░░░░░░░░░░|
 8|═░.░▓#▓#▓#▓#░▒░▒░▒░▒█░██████████|
 9|█░░░░░░░#██#░░░░█.▒██░▒══▒═▒█░▒═|
10|░░▓▓░░.▓░░═▓░░░▒▓░░▒▓░░═▓░░═▓░░═|
11|██░░█▒█▒█▒█▒█▒█▒▒░▒███~▒█████▒..|
12|═▒.║▒═█░░░▒░▒║░▒░░▒░▒║░▒░░▒░▒║░▒|
13|═.═.═▒═▒═▒═▒░▓░░░#░~█▒▒███████~▒|
14|██░░░║║░#██#░▒░║░█═▒░═▒▒█═══░═▒▒|
15|▓░═.═.═~▓░░▓.░░▓.░░░▒#.▓░═▓.░═▓.|
16|.██░█▒█▒█▒█▒█▒█▒▒░░▒███~▒█████▒.|
17|▒░▒▒═█║░░░░║░░░░░░░░░░░░░░░░░░░░|
18|▓═▓░#░#▒░.▓░#░#▓░▒▓░█▒█░████████|
19|███░░░░║#██#▒░░║░░░.▒▒██▒░══▒▒██|
20|.#▓═▓░#░#▒░.▓░#═░..░#░░.══~░░.░.|
21|█▒█▒█~~~█████▒█▒▒░░░░░░░▒═║░░░░░|
22|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░▒░|
23|░.░.░#═░░#═░..░#═░═▓█▒█▒█▒█▒█▒█▒|
24|═░░░░░░░#██#░░║░░║░░█═▒.══░═█▒█▒|
25|▓░#═▒░.══░═▓.░═▓.░░═▓.░═▓..▒▓#░░|
26|█▒█▒~════.░░█▒█▒▒░░░░░░░░░║║░░░░|
27|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░░.|
28|░░░#▒░.▓░#░#▓░▒▓░#░#█▒█▒█▒█▒█▒█▒|
29|▒░░░░║░░#██#░░░▒░░░║.══░░══██▒█▒|
30|═▓░#═~.═.▓░#▒═▒═▒▓░#═.═.▒▓░#░▓.░|
31|█▒█▒.▒###▒░.█▒█▒▒░█░░░░░░░░░║░░░|
32|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░░.|
33|~~~~~~~~~~~~~~~~.██.█▒█▒█▒█▒█▒█▒|
34|║░░░░░░░#██#░▒░░░░░░═░══▒═▒▒█▒█▒|
35|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
36|█▒█▒.###.░░.█▒█▒▒░~█║░░░░▒░░░░░░|
37|█▒█▒█▒█▒█▒█▒█▒█▒█▒█
### Right Half (Columns 32-63)

```
 0|.═░.▒~.░~═░.~.═~═░...▓▓▓▓▓▓▓▓▓▓▓|
 1|▒░▒#▒░▒░#██#▒░█▒▒.══▒░║▒█═▒═▒░║▒|
 2|░══.▓░▓▓▒░══.░░▓▓░░░═.#░░░══.▓░▒|
 3|═░░██▒█▒█▒█▒█▒█▒▒═══════════════|
 4|══█═█═░░░║▒░░░░░═░║║░░░░═░║║░░░░|
 5|░#░═.▓░#░═.░░#░═.#░═█#██████████|
 6|█░░▒░░░░#██#░░║░▒▒░▒▒░═══░▒═▒░══|
 7|.▓~░#.░~.#░══▓.░═▓.░═▓.░═▓.░═░.░|
 8|█░░░█▒█▒█▒█▒█▒█▒▒░██████████████|
 9|═▒═▒═█▒░░░░░▒▒░░░░░░▒▒░░░░░░▒▒░░|
10|▓░░.▓░░.▓░░▒▓░░▒▓░░═█▒#██████▒..|
11|██░░░║░░#██#▒░░░.═.═▒═▒║═▒.║▒═▒║|
12|═▓░░.▓░░.▓░░▒▓░░▒▓░░═▓░░#░~.═.═.|
13|██░░█▒█▒█▒█▒█▒█▒▒░░███▒..█████~▒|
14|█═════█░░░░░░░▒░░▒▒░░░▒░░▒▒░░░▒░|
15|░═▓.░═▓.░░═░.░═░.#░═█▒█#██████▒.|
16|.██░░░░░#██#░░░░░.═▒══▒═▒░▒▒══▒═|
17|═▓░.░▓▒░.▓░.░▓▓░▒▓░~░░░▒═▓░░══.#|
18|███░█▒█▒█▒█▒█▒█▒▒░░░████████████|
19|▒░══██▒░▒░░░░║░░▒░░░░║░░▒░░░░║░░|
20|═.░░.░~═▒░░.░═▓░░.░═█▒█▒█▒█▒█▒█▒|
21|░░░░░░░║#██#░▒░░░░░░██▒▒═░║═█▒█▒|
22|▓░~..▓░═▒═▒═.▓░.═.═..░▓.░░░▓.░░░|
23|█▒█▒▒.══▒████▒█▒▒░░░░║║║▒░░░░░▒░|
24|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░║░.|
25|═░..░░░#░═#.▓▓▒═#.▒#█▒█▒█▒█▒█▒█▒|
26|░░═░░║║░#██#▒░░░░░░░║▒═░░║══█▒█▒|
27|░▓▒░░░═░.▒▓▓░░▓░░▒░░═░▓░░══.#▓═▓|
28|█▒█▒.═##░▒░~█▒█▒▒░░░░▒░░▒░░░║░░░|
29|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░║█|
30|#░▓.▓═#░░.░#░░#.░░#.█▒█▒█▒█▒█▒█▒|
31|░░▒░░░░░#██#░░░░░░░░.░.═.║═░█▒█▒|
32|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
33|█▒█▒.###.▒░.█▒█▒▒░.░▒░░║░░░░║▒░║|
34|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░░═|
35|~~~~~~~~~~~~~~~~.▒.▒█▒█▒█▒█▒█▒█▒|
36|▒░░▒▒▒░═#██#░░░░░░░░░░▒═══░░█▒█▒|
37|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
38|█▒█▒.░#░▓░░.█▒█▒▒░▒#░▒▒░░░░║░░░░|
39|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░.█═|
40|~~~~~~~~~~~~~~~~~~~~█▒█▒█▒█▒█▒█▒|
41|░░░░░░░░#██#░░░░░▒░░▒▒══█▒░░█▒█▒|
42|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
43|█▒█▒█▒.░▓.░.█▒█▒▒░░█░░░░~~~~~~~~|
44|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░█═█|
45|~~~~~~~~~~~~~~~~~~~~█▒█▒█▒█▒█▒█▒|
46|███████████#░░▒░░░░░.█░▒▒.▒░█▒█▒|
47|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
48|█▒█▒██████░.█▒█▒▒░░█▒▒░░#███████|
49|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░║█▒║|
50|~~~~~~~~~~~~~~~~~~~~█▒█▒█▒█▒█▒█▒|
51|███████████#░░░░░░░░▒░.█░▒░░█▒█▒|
52|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
53|█▒█▒█░░░░░░██▒█▒▒░░░░░▒░#███████|
54|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░.══░|
55|~~~~~~~~~~~~~~~~~~~~█▒█▒█▒█▒█▒█▒|
56|~~~~~~~~~~~#░▒░░░░║░▒▒▒░█░.║█▒█▒|
57|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
58|█▒█▒█░.....░█▒█▒▒░░░░║░░#██#████|
59|█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒█▒▒░░░█═▒░|
60|~~~~~~~~~~~~~~~~~~~~█▒█▒█▒█▒█▒█▒|
61|█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░░░░░║░█▒█▒|
62|~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~|
63|█▒█▒█▒█▒█▒█▒█▒█▒▒░░░░░░░#██#█▒█▒|
```

---

## 9. Key Findings for Godot Reconstruction

1. **World map tile data is at `0x246C:0x244B`** as a 64x64 byte array with 93 unique tile IDs
2. **No separate world map file exists** - the data is embedded in the EXE and modified at runtime
3. **The map is a hand-crafted template** (not purely procedural), with terrain, cities, roads, and water pre-placed
4. **Game state modifies the map** - visibility, story events, and encounters write to specific tiles
5. **MAP.ICN provides the tile graphics** - tile IDs 0-93 correspond to MAP.ICN tiles, extended beyond 93 through additional graphics files
6. **The 14 local maps (MAP1-14) overlay the world map** - each is a separate 64x64 or 32x32 tile grid inside an MTP file, loaded when entering that location
7. **Visibility is 128x128 bit-packed** - 2x2 visibility bits per world map tile, persisted in save files
8. **Coordinates use 16-bit world-space values** - cursor formula `(wA44B & 0x7F) >> 1` extracts 0-63 tile coordinates
9. **Four parallel arrays** at `(DS:[0x538Ah]):0xD457/D497/D4D7/D517` govern the 64-entry **dynamic marker/object overlay** (combat/story markers), not the base map
10. **fn0800_2A93 renders that marker overlay**; the base map is composed by `207F:18EF` into four VRAM planes (see `engine/viewport.md`)

For reconstruction in Godot: replicate the 64x64 tile grid as a `TileMap` (or 2D array), load MAP.ICN tiles as atlas/subresources, implement the same cursor-to-tile coordinate mapping, and add the visibility 2D bit-grid as a Fog of War layer.


---

## Random encounter system (formerly TECHNICAL_ANALYSIS §17)

### 17. WORLD MAP RANDOM ENCOUNTER SYSTEM

**RESOLVED:** Full encounter mechanics documented below.

The random encounter system is triggered by **walking on the world map** (not by entering buildings or the action menu). It is checked **every frame** in the main game loop at segment `0800`.

#### 17.1 Core Check

**File:** `UNBTECH.reko/UNBTECH_0800.c:192-201` (segment `0800`)
**Spice86:** generated code (segment `0170:0287`) — the old `spice86/GeneratedCode*.cs` tree was removed as stale (regenerate with a current Spice86).

```c
int16 ax_540 = fn207F_0BC0();          // RNG → random byte (0-255)
selector es_547 = ...;
ax_540 = fn207F_0BC0();                // draw is UNCONDITIONAL (M3.1)
if ((ax_540 & (s16)es_547->bD330) == 0x00   // Probability mask check (cbw)
    && es_547->bD310 != 0x00           // invasion flag D30C[4] (not world-map-active)
    && es_547->bD346 == 0x00)          // NOT on star map / alternate view
{
    fn183B_000A(..., 0, ...);          // Initiate encounter → combat setup
}
```

#### 17.2 Probability Mask (`bD330` at segment offset `0xD330`)

The check is: **`RNG_byte & bD330 == 0`**. Since RNG returns 0-255 uniformly, the mask determines probability:

| Value | Binary | Match Condition | Probability | Context |
|-------|--------|----------------|-------------|---------|
| `0x1F` | `00011111` | 8/256 values match (0x00, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0xE0) | **1/32 ≈ 3.125% per frame** | World map walking (set at `UNBTECH_11B8.c:1120`) |
| `0x7F` | `01111111` | 2/256 values match (0x00, 0x80) | **1/128 ≈ 0.78% per frame** | After encounter/combat (set at `UNBTECH_183B.c:804`) |
| `0x00` | `00000000` | 256/256 match (`RNG & 0 == 0` always) | **every frame** | Zeroed mask = MAXIMUM rate, not suppression — live 2026-12-15: encounter fired on the immediate next step after zeroing. Never use 0 to suppress; the suppression gate is `bD310` (=`D30C[4]` invasion flag; pristine game 0 → no random encounters until invasion). |

**There is NO terrain/tile modifier**: the probability is flat regardless of which tile the player is on. No encounter rate table per tile type exists.

#### Live trigger confirmation (2026-10-14)
- **City suppression verified:** ~80 arrow-steps inside the Pacifica Training Center
  first city produced zero encounters with `bD310 = 0` (local map) — the roll is gated
  off, not just unlucky.
- **Slot-5 route works:** original `GAME5` file (restored from `GAME5.disabled`) loads onto
  the training field (`bD310 = 1`, party Jason/Rex/Russ, 57 C-Bills, TrainingComplete set);
  ~10 steps south → `Attacking force: 2 Mechs and 6 humans.` (units 2→10).
  (Our live economy state was preserved to `/tmp/opencode/GAME5.city-rescue` before restoring.)

#### 17.3 Encounter population & enemy generation → `combat-system.md`

What happens **after** the trigger — enemy slot population, mech templates, weapon tables, unit
positioning and combat-array init — is **combat setup**, not world-map behaviour. Moved to
[`combat-system.md`](combat-system.md) §20 "Encounter Setup & Enemy Generation".
The world-map side is only the **trigger** (§17.1–§17.2, §17.5).

#### 17.4 Encounter positioning → `combat-system.md`

Enemy placement on the encounter map (`fn183B_28DB`) is combat setup; moved to
[`combat-system.md`](combat-system.md) §20.

#### 17.5 Mode Guards

**Exact gate (M3.1 `5ff15cd`, `0800:0287..02B5`):** the `207F:0BC0` draw is **unconditional**,
then the roll accepts iff `(RNG & (s16)D330) == 0 && D310 != 0 && D346 == 0` (mask `cbw`;
`D310`/`D346` are zero/nonzero byte tests). **D335 is decremented at `0800:0224` but never
tested**; `D33D`, `w014A`, `b0057`, `D30C[0]` are **not** encounter gates.

**`bD310`** (at `0xD310`; byte alias `D30C[4]`) — **invasion flag, NOT "world-map active"**:
- The only EXE writer is mission grading `0FDC:0629` (`r2 0x8ABE`): sets `D310=1` when
  `[3772]` is armed (and `D311=1` when `C724!=0xFF`), then clears `3772`.
- Must be non-zero for the encounter roll — therefore a pristine new game has **no random
  encounters until the invasion** (old "world-map active flag / writer 0FDC:1075" claim was
  wrong; corrected M3.1 `5ff15cd`).

**`bD346`** (at `0xD346`) — **Star map / alternate view flag**:
- Set to `0x01` by `fn0800_2DA8` when `wArg06 == 0x0E` (`UNBTECH_0800.c:2913-2917`)
- Must be zero for encounters (player must not be on the star map or in combat view)

#### 17.6 Encounter initiation (`fn183B_000A`) → `combat-system.md`

Called with `wArg04 = 0` when the trigger fires. The combat-array initialisation, unit positioning,
BLD `0x33FC` narration and the transition into combat are documented in
[`combat-system.md`](combat-system.md) §1 (Overall Combat Flow) and §20. Only the trigger condition
lives on the world map. Ordinary encounter entry/victory does **not** write `bD330`; only traitor cleanup `183B:0CA1` sets `bD330=0x7F` (with `D333=0`) when its traitor gate (`014A!=0 && D333!=0 && 374A!=0`) fires.

#### 17.7 World Map Movement System (How Walking Happens)

**File:** `UNBTECH.reko/UNBTECH_207F.c:1920-2074`

| Function | Description |
|----------|-------------|
| `fn207F_158C` | Move cursor **up** (decrement Y, with scroll wrap) |
| `fn207F_163B` | Move cursor **down** (increment Y, with scroll wrap) |
| `fn207F_16E3` | Move cursor **left** (decrement X, with scroll wrap) |
| `fn207F_17C5` | Move cursor **right** (increment X, with scroll wrap) |

High-level movement dispatch at `fn0800_17BB`/`fn0800_186F`/`fn0800_191B` in `UNBTECH_0800.c:1142-1219`. Keyboard input handled by `fn0800_231D` at `UNBTECH_0800.c:2004-2078`.

All direction functions handle screen scrolling by copying video memory when cursor crosses tile boundaries (wrapping at 0x00/0xF0 for coordinate high byte).

#### 17.8 World Map Coordinate System

From `UNBTECH_0FDC.c:868-869`:
```c
tile_x = (A44B & 0x7F) >> 1;   // 0-63 range
tile_y = (A44D & 0x7F) >> 1;   // 0-63 range
```

- Low byte: sub-tile position within a 16×16 grid (step size 2 pixels)
- High byte: tile column/row index
- Star map (MAP15) tiles accessed as `tile[y * 32 + x]` where x=0..31, y=0..23 (768 bytes, linear format)

#### 17.9 Relationship to Segment 0D27 (Action Menu)

Segment `0D27:0044` is **NOT** the random encounter handler. It is the **action menu handler** triggered by pressing SPACE at a location. It presents options 1-4 (actions like enter building, leave city, etc.) and processes the player's choice. (`w4FBA` cannot transition here — it is boot-constant adapter index (verified: only 3 writers, all in the `0D27` boot chain); the combat path is taken via other flags, with `w4FBA==2` merely being the EGA adapter value observed at the time, not a transition.)

#### 17.10 Encounter Flow Summary

World-map side of the loop only (the combat-setup branch is in `combat-system.md` §20):

```
Main Game Loop (fn0800_0000)
  │
  ├─ Read keyboard → fn0800_231D (key dispatch)
  │   └─ Arrow keys → movement functions (update A44B/A44D)
  │
  ├─ Space bar → fn0800_2C50 (action menu at 0D27)
  │
  ├─ ENCOUNTER CHECK (0800:192-201 every frame):
  │   RNG & bD330 == 0  AND  bD310 != 0  AND  bD346 == 0
  │   └─ True → fn183B_000A  → combat setup & transition (combat-system.md §1, §20)
  │
  ├─ Decrement timers (bD320-bD323)
  │
  └─ fn0800_240B/fn0800_24C2 (refresh cycle)
```

---


---

## NPC world-map movement (formerly TECHNICAL_ANALYSIS §18)

## 18. NPC World-Map Movement Engine

### 18.1 Overview

The game drives autonomous NPC movement through `fn0800_24C2` (segment `0800:24C2`), called every 3rd frame from the main game loop (`fn0800_0000`). It handles **8 story character slots** (indices 0-7) — named NPCs like Rick Atlas, Rex Pearce, and other plot-relevant characters that walk around the game world. These 24C2 records are the visible walking/enter-building NPC units drawn by `0800:051B`; the old note that background walkers are `fn0800_240B` tile-animation sprites is unsupported (no shipped map composes a `240B` animated tile, group 50 exhaustive scan; 240B only rewrites 10 A400 tile slots). The `docs/walkthrough/bt-walkthrough-1.md` §intro and `bt-walkthrough-2.md` §advice independently describe this same 24C2 cycle from play: hang around outside a building, watch somebody enter it, follow them inside immediately and try to talk.

### 18.2 Data Structures

| Address | Size | Field | Description |
|---------|------|-------|-------------|
| `D390 + slot*0x1A` (`pos_rec`) | record × 8 | NPC record | `D390/D392` staged record x/y, `D394/D396` destination w4/w6, `D398` b8 group/waypoint byte, `D399` b9 countdown/activity byte. Record tails are opaque and overlap other globals (row7 tail reaches `D450`). |
| `D398[slot]` (b8) | 1 byte × 8 | Group / waypoint index | High nibble = waypoint-table index (`(b8>>4)&7`, also the Talk group); low nibble = map-local cell/tail lookup index. 2DA8 new-game writes `b8=(dir<<4)|tail[dir]` from one RNG draw per slot; arrival remaps `b8=story_npc_remap(old, pos_cell_lookup)` = `(old<<4)|lookup[old&7]` (8-bit wrap). |
| `D399[slot]` (b9) | 1 byte × 8 | Movement timer / activity | Nonzero counts down once per 24C2 call (slot 0 clamps to `0xFF` when `D339!=0`); reaching 0 stages the waypoint `pos_x_table[b8>>4]`/`pos_y_table[b8>>4]` into all position aliases. While b9!=0 the NPC has no current map position; arrival rearms `b9=RNG&0x1F` and clears position. 051B draws an NPC sprite only while `b9==0` and it passes the viewport cull below. |
| `0x4004[(slot+0x10)*2]` | word × 8 | Current X | NPC's current map X (unified 24-word array entries `0x10..0x17`). |
| `0x4036[(slot+0x10)*2]` | word × 8 | Current Y | NPC's current map Y. |
| `0x409A[slot]` (slot `0x10..0x17`) | byte × 8 | NPC sprite id | `409A[16..23]` aliases `40AA[0..7]` and `40A6[4..11]` in the 24-byte `409A..40B1` region; fresh 4DC7/2DA8 set it `0x10`; 24C2 advances the 1732 stream into it (live slot4 settles at `0x14`). 051B descriptor = `409A[16+slot] + D55E[16+slot]` with `D55E[16..23]=0xFE` → fresh `0x10E` (8×8), settled slot4 `0x14+0xFE=0x112` (8×8). |
| `0x4024` / `0x4056` | word × 8 | Same as `4004/4036[0x10..0x17]` | Saved-position aliases; `4024=4004+0x20`, `4056=4036+0x20` (also `4014+0x10`/`4046+0x10`). C carries separate views and mirrors every writer. |
| `0x4014` / `0x4046` | word × 8 | Same as `4004/4036[8..15]` | Party/alternate view used by 104E/combat staging; every writer keeps the unified alias arrays in step. |
| `[53CA]:0x4564` (`pos_x_table`) | word × 256 | MTP building/waypoint X | Runtime block-0 X copied from the map's MTP (`0x185`); waypoint entries `0..7` are `0C2E,0C45,0C66,0C20,0C32,0C0F,0C11,0C11` on MAP1. |
| `[53CC]:0x4596` (`pos_y_table`) | word × 256 | MTP building/waypoint Y | Runtime block-1 Y (`0x1A5`); MAP1 entries `0..7` = `C072,C014,C014,C02C,C07C,C06D,C00D,C059`. |
| `[53DA]:0x3768` (`pos_cell_lookup`) | byte × 8 | Arrival low-nibble lookup | MAP1 `04 02 07 05 06 01 03 00`; selects the next waypoint index from `old & 7` at arrival. |

### 18.3 Movement Algorithm (`fn0800_24C2` + `1631:0006`, verified 2026-12-27f; visibility 2026-12-27i)

`0800:24C2` runs every third active render spin (`0800:0455` counter `57FE`: increment; when prior value == 2 reset 0 and call). One active render spin = 11 no-key vertical retraces after the main-loop idle counter expires (~157 ms min; key press can trigger an extra spin immediately; see `docs/engine/main-loop.md` 2026-12-27g), so idle `24C2` calls are ~33 retraces (~471 ms min) apart. The C loop rebuilds the 1DE9 property window with `map_window_rebuild_1314(cursor_x,cursor_y)` and syncs the exact segment before the call, matching the original's previous render pass. **All 24C2 position stores keep the unified aliases in step:** `pos_4004[0x10+slot]`, `pos_4036[0x10+slot]`, `pos_4014[8+slot]`, `pos_4046[8+slot]`, `pos_save_x[slot]`, `pos_save_y[slot]`.

```
For each NPC slot 0..7:
  1. If b9 != 0:
       decrement timer (slot0 clamps 0xFF when D339!=0);
       if it just reached 0:
         waypoint = (b8 >> 4) & 7
         store pos_x_table[waypoint]/pos_y_table[waypoint] to all aliases
       continue
  2. Compute cursor window bounds from saved cursor (A44B/A44D):
       xlo = step((saved_x & 0x0F70), -16); skip if ex <= xlo
       xhi = step((saved_x | 0x000F), +16); skip if ex >= xhi
       ylo = (saved_y & 0xF070);            skip if ey <= ylo
       yhi = step((saved_y | 0x000F), +16); skip if ey >= yhi
     (as unsigned words; off-window NPCs freeze until the cursor approaches)
  3. Inside window: relative dx = ex - saved_x, dy = ey - saved_y normalized
       as signed16: dx < -128 (0xFF80) -> +0x80; dx > +128 -> -0x80; then +0x1A
                   dy < -3968 (0xF080) -> +0xF80; dy > +3968 (0xF80) -> -0xF80; then +0x0C
     Call 1631:0006 world step with these relative deltas, the record destination
     w4/w6 (D394/D396), and flag=1.
  4. 1631:0006 (ported loop_world_move_0006/loop_world_blocker_16ab):
       facing state in 3920[unit]; stall timer DS:0x315A/0x315C (init 0x0064/0,
       decremented while flag!=0; reload 0x1E and toggle parity bit 8 on expiry);
       dir8 to destination, turn toward it by one of 8 directions; try candidate
       directions in the verified turn table order; candidate crossing bit7 adds
       x/y carry (0x80 / 0xF80); property lookup from the live 1DE9 window + base
       map_window_base_calc(cursor); reject prop >= gate (w0150) and for mech
       slots also the side property; reject occupied candidate (paired 4..0xB /
       16..23 exact matches; mech pairs 0..3 / 12..15 same Y and X ±1 packed step).
       Success updates facing, current position and step timer state.
  5. Update 4-plane overlay stream/facing animation for the unit.
  6. If current x/y now equals record w4/w6 (D394/D396):
       b9 = RNG & 0x1F
       clear current position in all aliases (0/0)
       old = b8; nd = pos_cell_lookup[old & 7]
       b8 = (old << 4) | nd   (story_npc_remap, 8-bit wrap)
       w4 = pos_x_table[nd]; w6 = pos_y_table[nd]
       (x/y record words are not rewritten by arrival; the row's old values stay
        until the next staged write)
Restore saved cursor.
```

Verified MAP1 walk (group 74): slot4 `b8=0x12`, initial `b9=1`; third render expires to `(0C45,C014)`; 16 Right keys move cursor to `(0C55,C019)` and expose it; subsequent 24C2 calls walk it to destination `(0C66,C014)` at t=104, where arrival yields `b8=0x27`, `b9=0x17`, destination `(0C11,C059)` and all position aliases cleared. The C path step now uses the same verified `1631:0006` tables/blocker as combat (`battle_step_0006`); the old host callback NULL/stall behavior is gone on the world path.

**Visible NPC drawing and viewport cull (`0800:051B` layer 2, verified 2026-12-27i).** An NPC is drawn only when its `pos_rec[slot].b9 == 0`; the 051B layer reads `xw=4004[16+slot]`, `yw=4036[16+slot]`, then computes `relX=xw−cursor_x+0x1A`, `relY=yw−cursor_y+0x0C`. Same-page guards reject if `(xw&0xFF00)==(cursor_x&0xFF00)` and `relX<0x0D || relX>0x27`, or if `(yw&0xFF00)==(cursor_y&0xFF00)` and `relY<0 || relY>0x18`. The shared signed cull (`0800:0848`; same bounds at `2A93`) rejects if `relX < -0x73` (the instruction is `83 7E E8 8D` — imm8 `8Dh` sign-extends to `0xFF8D`, **not** `+0x8D`), `relX > +0xA7`, `relY < -0xF80` (`0xF080`), `relY > +0xF98` (`0x0F98`), or the two borrow flags sum nonzero. Passing coords are masked `&0x7F` and drawn at `(relX<<3, relY<<3)` (same-page visible window = `relX 0x0D..0x27` → screen x 104..312). The descriptor is `409A[16+slot] + D55E[16+slot]`; `D55E[16..23]=0xFE`, and `409A[16..23]` aliases `40AA[0..7]`/`40A6[4..11]` (fresh 0x10 → descriptor `0x10E` 8×8; 24C2 stream advance changes it, live slot4 0x14 → `0x112`). Thus an NPC is visible only while `b9==0`, inside the current viewport, and its waypoint is nearby; off-window NPCs freeze (24C2 only steps units inside its cursor window). When the player moves the cursor toward a frozen NPC it re-enters the window and walks again. Live Spice86 forced-state render confirmed descriptor `0x10E` at `(104,96)` for `relX=-0x73`; on fresh MAP1 C draws the first walking NPC (slot4) at `(208,56)` from step4 until it leaves the same-page window at x=`0C53` (step52), and its settled state at step88 is `4004[20]=0C5F`, `4036[20]=C017`, `409A[20]=0x14`, matching the live memory read. Fixture `fixtures/runtime/world_npc_visible_v1.json` (anchor `WORLD_NPC_CULL_0800_0848`) records the details; group 50 verifies steps 4/88 and group 72 pre-rolls 90 spins to the settled state before comparing the 9 live phases.

### 18.4 Talk to others / building NPC selection (`1CD3:0006` case 0x0C → `0FDC:17B9`)

`1CD3:0004` case 0x0C calls `0FDC:17B9` (file 0xC979). In real interactive loop mode (`wait_hold`, `BldState.blocking_ui` + resumable) the dispatcher returns a wait and stages nested waits instead of letting synchronous no-ops fall through; the legacy/headless synchronous path is preserved for BLD pins.

1. Find `i = first 0..7 with map4602[i] == state[0x0D]` (else 8 = no group).
2. CLEAR; for each active slot with `b9 != 0` and `((b8>>4)&7) == i`, set flag and count; `last_g = group of the last active slot` (even when not matching).
3. If count == 0: PRINT `DS:0x16DE` "Nobody here seems interested in talking to you." → `FB` key wait (interactive: blocks until a key; original frame FNV `AAAB7A7E`).
4. Else PRINT `DS:0x170E` "You look around and see:", each flagged `npc_name[j]` + newline, `DS:0x1728` "Done"; `menu14_rows = count+1`; menu 0x14 with row wrap against rows (selected row retained/reported in `menu_sel[0x14]`).
5. On selection: `sel == count` (Done) returns without CLEAR/D33A write → script resumes to Citadel menu 8 with row 3 still selected. Special `state[0x2D] != 0 && last_g == 7 && sel == 0 && flags[0]` sets `state[0x2E]=1` and `pos_rec[0].b9=0`, return. Otherwise `state[0x2E]=0`, CLEAR:
   - if `state[4] (D310) != 0`: one raw RNG draw `&7`, PRINT `4E5E[(rng&7)*4]` bump text, then FB/key wait.
   - else PRINT `172D` + `4E32[(s16)(s8)state[0x0D]]` activity + `1761` + selected `bldg_name[b8&7]` + `178F`, then FB/key wait.
6. Interactive blocking evidence: original live EGA frames Nobody + key (`396769e5…`), after-key main menu row3 (`1eeb55ea…`), NPC list with slot1 `b8=0x12,b9=5` (`46abddb0…`), selected Marcos Lyton dialogue + key (`b1966850…`). C selftest group 74 matches all four full 320x200 frames byte-identical 64000/64000; nested key waits/menu14 preserve IP and resume correctly.

**Why the walkthrough advice works (matches existing game docs):** the visible NPC is walking only while `b9 == 0` (`051B` draws it when in the viewport, `24C2` steps it). On arrival `24C2` clears its position, sets `b9 = RNG & 0x1F` and remaps `b8` so the high nibble is the new Talk group. During that nonzero-`b9` countdown the NPC is absent from the map but **is listed by Talk in the matching building group**; once `b9` ticks down to 0, `24C2` stages its next waypoint and it reappears outside, no longer in the building. "Follow them inside and immediately try to talk" is therefore the designed countdown window (up to ~31 24C2 calls, not a separate hidden NPC system). Walkthrough line 269 "NPCs may refuse conversation" is per-BLD/agent scripted text, not a separate engine gate (`docs/story/story-system.md` §17.11).

### 18.5 Key Observations

- **No follow-player AI**: NPCs wander between fixed waypoints using the shared 1631:0006 step; they do not track the player.
- **No global A* pathfinding**: 1631:0006 tries the 8 turn-table directions against the immediate 1DE9 property window, gate, and unit occupancy. Off-window NPCs are not stepped by 24C2 until the cursor approaches.
- **Rendering gate:** `0800:051B` layer 2 (story/NPC slots `0x10..0x17`) reads the same record flag: it draws an NPC sprite only when `D399`/`b9 == 0` and skips it while `b9 != 0`. (`D1F9 + index*0x1A` aliases that b9 byte; the earlier C model had the gate inverted.) It also requires `relX` in `-0x73..+0xA7` and `relY` in `-0xF80..+0xF98` with the same-page window `relX 0x0D..0x27`/`relY 0..0x18`; the old C `+0x8D` lower bound was a sign-extension error and culled every nearby NPC (fixed 2026-12-27i, fixture `world_npc_visible_v1.json`).
- **Sprite ids / aliases:** `D55E[16..23]=0xFE`; `409A[16..23]` aliases `40AA[0..7]`/`40A6[4..11]`, fresh `0x10` → descriptor `0x10E`, and 24C2's 1732 stream id (live 0x14) → descriptor `0x112`. The C model syncs these aliases via `bld_pos_409a_aliases()`.
- **Building selection:** Talk uses `D398` high nibble as the building/group and `D399` as the activity/timer byte; arrival clears position until the NPC is re-staged at a destination.
- **Coordinates:** positions carry high-nibble map-window flags (`0xC0xx` for MAP1 Y; `0x0Cxx` X) and are stepped via packed 191B coordinate arithmetic, not simple tile counters.

### 18.6 Known Gaps

1. Live original 24C2 forced-state render and settled walk state were captured (`world_npc_visible_v1.json`); a natural full 24C2 walk frame sequence from boot (including the transient step4 `(208,56)` sprite) is not yet captured frame-by-frame (C verifies the state/sprite-alias mapping and the settled live frame).
2. Per-map waypoint tables beyond MAP1 (0x4564/0x4596 entries 0..7) and `pos_cell_lookup` across all 14 MTPs are staged from the map file but only MAP1's values are pinned in docs/tests.
3. Full visual animation streams for every NPC facing/phase (only the sprite step/arrival and the four Talk frames are pinned).
4. Interaction between NPC schedules and mission state beyond the 2DA8 new-game staging and slot-0 D339 slot clamp.


---


### M3.1 natural encounters + spawner integration — landed 2026-12-24 (`b74b749` / `5ff15cd`, 59 OK)

- **Code/APIs:** `loop.c/.h`: `loop_encounter_gate(gs, draw)` / `loop_encounter_roll(gs, &draw)`
  (pure `0800:0287..02B5` gate + one-draw roller), `LoopCombatSource`
  (`STAGED` default / `NATURAL`) + `loop_set_combat_source`/`loop_combat_source`,
  `LoopNaturalResult` + `loop_natural_result`/`loop_arena_result`, `loop_stage_natural_bld`/
  `loop_natural_bld`, `loop_combat_arena(arg, rng)`; internal `combat_stage_map`,
  `combat_bld_story`, `combat_stage_from_bld`, `combat_run_ai`, `combat_apply_outcome`,
  `combat_restore_141a`, `combat_bld_return`, `combat_run_from_bld`, `combat_sync_shared`,
  `loop_encounter_suspended`. `phase_timer` skips the whole `0800` body while a BLD/quiz/world
  prompt/mission owns flow; `new_game_session_in/out` sync `D310/D330/D335/D346`; `loop_run`
  selects `NATURAL`. `battle.c/.h`: `battle_setup_scan_28db`, `battle_marker_27c9`. CLI
  `--encounter MASK` stages `D310=1`, `D330=MASK` for HARNESS/real-play acceptance.
- **Exact gate (corrected):** draw is unconditional, then `RNG & (s16)D330 == 0 && D310 != 0 &&
  D346 == 0`; `D335` decremented but untested; `D33D/w014A/b0057/D30C[0]` not gates. `D310`
  is `D30C[4]` invasion flag; only EXE writer `0FDC:0629` mission grading (`r2 0x8ABE`), set
  when `3772` armed (`D311=1` if `C724!=0xFF`); pristine game has no random encounters until
  invasion.
- **`183B:28DB` decoded:** center slot `C620==8 ? 4 : (s8)C620` via `17BB` seek + `1314` +
  `1DF8`, `[5614/5616]` step cursor, first active slot 12..23, budget `0x1E`, origin `(26,12)`,
  `1631:0006` with `[458E/4590]` advances, restore via `2AA3` (`17BB`+`1314`); quirk: immediate
  match at loop top returns **0**, only in-loop reach sets 1. `183B:000A` arg0 saves
  4024/4056→D390/D392, clears arrays, places story 0..3 (3A26/2A) and records 0..7 `C620>=8`
  (3A16/1E), calls spawner only for arg0, sets `37FE=0x0F`, active scan 12..23, 28DB result
  replaces flag, then 141A.
- **RNG sequences:** exactly 1 raw draw per `0800` iteration (0 while suspended). Natural pin
  seed `04 03 02`: spawner **92 draws / 6 rejection re-rolls**, end `DB D6 35`, records
  10/13/15, story 7 WASP selector 1, active `{15,18,21,23}` (matches C1a reference). GAME5 +
  captured live battle map seed `04 03 02`: 91 draws/6 rej/`B6 EB 1A`/rec `A4`/story 0/active
  `A40000`/28DB 0 → abort; seed `10 03 02`: 43 draws/3 rej/`C0 40 50`/rec `04`/story `01`/
  active `00041000`/28DB 1 → 3 rounds/3 shots/final `B9 D9 6B`, credits 57→60, D335=0. Arena
  HARNESS 0 spawner draws/21 rounds/271 shots/RNG `B3 07 B1`. Traitor `D330 0xFB→0x7F`,
  `C614[2] byte0=FF`. Real play first battle 9 rounds/49 shots/RNG `27AD85` (fresh party wipe),
  cursor `0C45/C019` preserved.
- **Tests:** new group 59 `selftest_encounter_spawn` (gate truth table masks `00/1F/7F/80/FB`,
  D310/D346/NULL, cadence, 28DB reach/budget/no-target/NULL/immediate quirk, natural spawner
  pin `D55E[15]=0x92`, 409A mirror, 141A restore, twin determinism, blocked-map no-engagement,
  traitor cleanup, arena runner, GAME5/captured-map abort+battle pins, BLD suspension); **59 OK**
  data/no-data; 58 prior groups/26 BLD pins/fresh pins unchanged.
- **HARNESS/OPEN:** 183B presentation (menus/messages/animation/27C9 call sites) replaced by
  AI executor; 28DB scroll/anim presentation not modeled; arena `183B(arg1/2)` staging HARNESS
  (`loop_combat_arena` + `pos_4014/4046` mirrors; not auto-wired into mission scene setup; U-C12
  arena setup/render OPEN). **Closed/revised M3.2a `cd21f72`:** live-world prop `0x0F` was the
  `--world` HARNESS origin cursor `(0,2)` reading `0xB0B-0x11` dither tail; real cursor
  `0C45/C019` gives 576/576 passable and natural encounters place/run; unified 24-slot record
  views + `409A` 24; `40A2` writers only/no reader in exported Reko; party-wipe death prompt/
  restart still OPEN.

### M3.2a combat integration closure — landed 2026-12-24 (`cd21f72`, 60 OK)

- **Live-world prop-`0x0F` root cause:** not a staging bug — the `--world` HARNESS origin cursor
  `(0,2)` makes `((x|y)>>8)==0`, so `207F:104E` reads tile types at `0xB0B-0x11` (dither tail),
  yielding `0x0F` everywhere. With the real new-game cursor `0C45/C019` the same live MAP1
  segment gives a fully passable window (**576/576**) and natural encounters place and run.
  Dither tested and not the cause. `207F:1314` over all 4096 MAP1 cursors produced identical
  `0x7AD` windows with the 64K segment vs the `0x3000` battle copy, so `BATTLE_MAP_RAW_MAX` is
  sufficient for MAP1.
- **24-slot unified views:** `1CD3:283` states `[5484]:400C = 4004+8`; `183B` uses one segment
  for `4004/400C`, `4036/403E`, `406A/4072`, and `0800:0C06`/`11B8:11C6` agree. Record slots
  0..7, story 0..3, extended units 16..23. `bld.h` now exposes `BLD_REC_X/Y/ACTIVE`
  (`400C = 4004+8`, `403E = 4036+8`, `4072 = 406A+8`); `pos_409a` widened 12→24; removed the
  separate `pos_4072`/`arena_y_403e` fields; snapshot/`104E`/arena escape updated to unified
  views; `loop.c` combat staging applies `183B:01F8/025E` writes and mirrors 24-slot
  `409A/D55E/40A2` both ways.
- **183B args:** arg 0 saves `4024/4056→D390/D392`; arg≠0 skips the save and spawner/`28DB`,
  forcing engagement (`047C`); arg 2 runs the `1314/1DF8` map state (presentation
  `18EF/0E4B/06C3` remains HARNESS); `[5474]:3772` drives the pre-loop prompt latch.
  `LoopNaturalResult` adds `saved_positions`, `forced_engaged`, `render_map`, `invasion_prompt`.
- **`40A2`:** only writers exist (`0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`); no reader in the
  exported Reko segments → consumer OPEN.

### M3.2a landing continued / OPEN

- **Tests/pins:** group 60 `selftest_combat_integration` — 24-slot stage/mirror + twin
  determinism, arena args 1/2 (`forced_engaged`, `render_map`, `invasion_prompt`, no spawner
  draws), NULL rng, data-backed live MAP1 natural encounter: active `00A40000`, 91 spawner
  draws, 6 rejects, **0 rounds/0 shots on corrected city map** (old 12/39 inverted-map),
  cursor `0C45/C019` preserved, world `1DE9` image
  retained; **60 OK** data/no-data (data 1 skip, no-data 103 skips); all 59 prior groups/26 BLD
  replay pins/fresh pins unchanged.
- **Real play:** Xvfb :97 SDL default title→prompt Yes→O15→MAP1 (startup 638 frames, phase
  DONE); `--encounter 0x1F` from fresh live MAP1 state: first natural encounter placed (active
  `00EF0000`, 193 draws/16 rejects), 9 rounds/49 shots, party wipe, RNG `27AD85`, cursor
  preserved; further encounters staged and returned without abort; `--dump-fb` 320×200 P6
  screenshot.
- **OPEN (M3.2b; closed/revised by M3.2b `0a531c5` below):** `183B` presentation menus/
  messages/animation/27C9; `0629(8)` arena auto-wire (`scene_setup(2)`/`loop_combat_arena`);
  `3992` host `14C3`/`40A2` consumer/`4014/4024` overlap; `D55E` live-capture staging; remaining
  U-C11; party wipe death prompt/restart (closed M3.3a `4964d7b`). **Closed M3.2b:** arena synchronous auto-wire +
  D32D verdict, 3992 shared word/writers/readers, 4014/4024 view sync, 40A2 write-only/no
  consumer, `[569A]:0x65B` URBANMECH, marker 0x7C unpack/toggle.

### M3.2b combat residual closure — landed 2026-12-25 (`0a531c5`, 61 OK)

- **Arena auto-wire:** `1CD3:1082` (file `0x191B2`) `push 8; lcall 0FDC:0629`; `0FDC:07F7` =
  `0D49(0x81,0)` → `183B:000A(2)` → `jmp 0745`; `0FDC:0894` forces `[bp-10]=1` for arg 8 so
  inner world loop never runs and epilogue `0D1D` is in the same far call (synchronous).
  `bld.c` arena case 0x23 routes `0629(8)` through `BldLink.mission`; `loop_mission_start`,
  `scene_setup(2)` runs `loop_combat_arena(2, rng)`; `combat_arena_verdict` (D32D):
  `[014A]==0`/no write, `3772!=0` elude, `[bp-0C]!=0` no write ([bp-0C] set at 183B:0D09 iff
  `D32F!=0 && 406A[0]!=0 && 0x900<4004[0]<0xA07`), else `D32D=1` cleared if `C724[0]==FF`;
  ARENA.BLD `F7 21` pays +500/loss. `3992` shared word `BldState.ui_3992` (writers 183B:056B,
  183B:06D1 flee arg>0, 1631:06EC attacker<0xC; readers 183B:07D0..0812, 0FDC:0C88); loop
  mirrors 3992+credits; `4014/4024` overlap resolved (4024=4014+0x10, 4056=4046+0x10,
  `bld_pos_4024_sync`, synced at 0D49/141A; sites 0FDC:0D70, 183B:0067/141A, 0800:2517/31C8/
  6006…, 11B8:1725, 1CD3:2242/2267).
- **`[569A]:0x65B` resolved:** DS:0x569A file 0x3F84A = 0x27E8 = DS:0x54F2/DS:0x2DF8 far ptrs;
  runtime 0x2965; `0x65B = 0x2F0+7*0x7D` = URBANMECH (EXE file 0x2B8DB, FNV-1a32 0824F0ED);
  battle default `room_story_src` URBANMECH. **Marker 0x7C resolved:** 27C9 packs
  D497=(x|y)>>8/D4D7=x&0x7F/D517=y&0x7F; 2A93 unpacks; 2AF7/2B0C toggles bit0 when
  `(id&0x7E)==0x7C` → two-frame impact animation (`story_marker_unpack/anim_toggle`).
  **40A2 write-only:** whole-EXE `A2 40` scan finds exactly 4 hits, all writer stores
  (0DAB:1925/2230, 0FDC:2086, 11B8:1818) → no consumer in shipped image.
- **Tests/real play:** group 61 `selftest_combat_residual` — 4024↔4014 sync, marker vectors,
  URBANMECH FNV, flee 3992, full arena BLD run (`F5 23`→`0629(8)`→combat→D32D→F7 21/E5) win/
  loss, credits, D390 alias save/restore, twin determinism; **61 OK** data/no-data; 60 prior/
  26 BLD pins/fresh pins unchanged. Real SDL: `--new-game` MAP1 rendered (`--dump-fb` P6 192015 B);
  title→MUSIC_WAIT without keys (key-injection limitation); gdb -O0 natural encounter 183B arg0
  spawn=1/9 rounds/49 shots/193 draws/active 00EF0000/cursor preserved; ALSA non-fatal.
- **Still OPEN:** D55E clip identity 1AE8:1623/1639 live capture, C620 band/writer unification,
  dummy-flag live writer, 16AB presentation/manual redraw, tail scratch-gate attribution,
  unbounded no-target/193B originals (C guards kept), AI f88978, movement/0006 parity/full
  12-pass turn order, 183B presentation, party-wipe death prompt/restart (closed M3.3a `4964d7b`),
  32AE/3750/D346 live checks.

### M3.3a combat presentation bridge — landed 2026-12-25 (`4964d7b`, 62 OK; HUD corrected M3.3b)

- `loop_battle_view_draw` renders battle map + units `(rel&0x7F)<<3` + messages; natural
  encounter presents live battle, party wipe prompts death (`--death-answer no` exits / `yes`
  restarts full 4DC7 state+8 inline draws+2DA8(4,1) 8 draws/map stage+051B back at MAP1 cursor
  (M3.3c `23dd7e4` correction: `4DC7` DOES call `2DA8(4,1)` at `0800:4FF8` and `051B` at
  `0800:5094`; earlier "no 2DA8" claim wrong). M3.3a panel/bars were HARNESS (bars audit-only;
  `PARTY WIPED` was a HARNESS string absent from `UNBTECH.exe`); M3.3a pins `0x1200A640`/
  `0x04B9A7F9` refreshed in M3.3b. Full details in `combat-system.md` M3.3a/M3.3b/M3.3c.

### M3.3b combat HUD/effects — landed 2026-12-25 (`771aa10`, 63 OK)

- Exact HUD windows 4/3: 88×88 at `(8,8)` and `(8,104)` (descriptor table EXE `0x2B9B0`);
  rendered via text-window engine with exact force/engage strings, 10/8-item command menu
  (`0B5E` XOR bar record 3 colour `0x0E`), shot/crit messages and fire-FX sprite from
  DS:0x41D8 `7C 7D 7C FF`. `battle_setup_engage` exact `183B:048A..04BE` (Yes 0 draws, No 1
  raw draw `(draw&3)!=0` evaded); battle text/weapon/armor/party/name APIs; `battle_walk_draw_pass`
  Tandy-only 4th-pass gate (`w4FBA==1`; EGA every pass); marker toggle `(id&0x7E)==0x7C` only
  0x7C/0x7D; path glyph DS:0x3B06 width 3 slots 0-3/12-15. Pins `S62/S63_PANEL_FNV 0x19FE7E9E`,
  `S62/S63_REAL_FNV 0xCC4C1847` (2026-12-27 corrected-map refresh; old 55A6723B superseded);
  corrected fresh pins/prior groups; real SDL exact windows +
  command menu + `Killed him!`, party wipe frame 37, death-answer no/yes restart; reruns
  byte-identical. Remaining HARNESS/OPEN in `combat-system.md` M3.3b.

### M3.3c full 4DC7 restart correction — landed 2026-12-25 (`23dd7e4`, 64 OK)

- `0800:4DC7` (`0800:4DC7..5135`) calls `2DA8(4,1)` at `0800:4FF8` (8 raw stock draws + map
  staging) and `051B` at `0800:5094` (unit projection); `loop_restart_new_game_full` +
  `loop_death_prompt` Yes now run the full sequence; `loop_restart_new_game` is the pre-2DA8
  helper; startup 273-draw pin unchanged. New group 64 `selftest_restart_4dc7` -> 64 OK
  data/no-data; 63 prior/26 BLD/fresh pins & HUD pins unchanged. Real SDL death-Yes returns
  MAP1 world at `C45/C019` after 200 frames; death-No exits frame 37. Details/Open in
  `combat-system.md` M3.3c.


### Fresh start map/visual correction (2026-12-27, 70 OK)

- Fresh new game renders the exact city/palace MAP1 frame: `104E(w)→2DA8(4,1) ramp→1886→1314`,
  party descriptor `409E[0]+D562[0]=0x10+0x96=0xA6` (8×8 on-foot) at (208,96), palette fold
  `2FE8:0`; live 11:55 planes raw `FA1BAA06`/map `3622A872`/left `A50BCF3D` and `map_mcp.png`
  mapped `3C775705`/map `20C3C435` match 64000/64000. Pins `DE4150AE/89554320/96CB3402`,
  panel `7DF2D70B`. Straight 23L+89D now blocks at tile prop 0x79; Training route is the
  verified detour (group 70/51). Direction label consumer (0800:00B3..00E3 → window4) and
  normalized 8-way movement (including PgUp/PgDn/Home/End diagonals/0D1D aliases) landed
  2026-12-27c (71 OK; `walk1` `AF82112F` matched; real SDL Right paints window4 label).
  Page-transition follow-up (group 71, 71 OK): exact 0800:218F
  order (vertical scroll→drain→horizontal→drain→1314/1DF8 via `map_window_scroll_step`) runs
  full 2DA8 + shared RNG and `world_map_apply_raw` updates runtime WorldMap trigger/name/tile
  tables (C4→C3 loads MAP5; diagonal 0B7F/607F→0C00/7000 drains MAP2 then MAP3; GAME5 refresh
  promotes MAP5). Exact 1DE9 page codes mirror after every moved step. Only direct harness
  paint-only jumps remain render-only.
