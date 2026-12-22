# Unverified Discoveries & Working Theories

## 1. World Map Data Location
- **Hypothesis**: Map data (125x125 tiles) should be in Segment `2A02`.
- **Status (UPDATED 2026-12-17)**: The `2A02:C724` address was originally hypothesized as "Fog of War data" but has been **corrected** — `C724` is a per-story-slot data array (stride `0x7D`) located `0x20` bytes before the `aC744[]` story state array at `0xC744`. `DS:[0x55D8]→0x40B4..0x42F3` is **not** a combat fog grid either: it is one 24-slot × 24-byte per-unit **path-step array** (row stride 0x18, twelve signed dx,dy pairs, `0x02` empty sentinel; `0x41D4` is slots 12–23). No combat fog-of-war grid exists. World map visibility (2048 bytes, bit-packed 128×128) is persisted in save files at segment `0x3092`.
- **Investigation Needed**: 
  - Trace `19EF:0BC0` deeper to see if other bits of `384B:4FC0` relate to map tiles.
  - Locate where `TRAINING.BLD` or `MAP.DAT` is loaded into memory.
  - Tile data may be loaded dynamically into `384B` (Heap) or exist in `2A02`.

## 2. Tile Attributes & Terrain Collision — RESOLVED (2026-09-28, roadmap B6)
- **No bit flags.** Each tile has one **property byte** (the `+0x7AD` table, via `[0x5586]->ptr09ED`).
  Passability is a magnitude test against a **per-scene gate `t0150`**: `prop < t0150` → passable,
  else blocked. Reader: **`fn1631_0006`** (Reko `UNBTECH_1631.c:90/100`). `t0150` is set per scene by
  `fn135D` (`0x8B`=139 or `0x21`=33). `0xFF` = maximally blocking. See
  [`world-map.md`](world-map.md) §7a. *(The "which bit = Water/Wall" question was based on a wrong premise.)*
- **Correction 2026-12-17:** `[0x5654]:0x32C6` is NOT a terrain to-hit table — it is the per-slot
  **order/action queue** (24 slots ×0x30 = 12 ×4-byte `{mode, packed coords}` entries, init 0xFF;
  `3506` = row 12 base). Entry0 byte0 is the movement mode (`FF` stationary/no-move → `+0`, `00`
  Walk → `+1`, `01` Run → `+2`, `02` Jump → `+3`) used by attacker TN (`sign_extend(byte)+1`) and
  as the movement-heat base in `wLoc06`; `0x2D1A` is the target-movement table indexed by target
  accepted-step count (`00 00 00 01 01 02 02 03 03 03 04 04 04`), not terrain. Terrain/LoS
  blocking is only `+0x7AD` vs `t0150`.
- **Also resolved:** the **map→BLD building-trigger** uses the building-position tables +
  `[0x5460]:0x4602` (not `0x32C6`) — [`formats/map-bld-triggers.md`](formats/map-bld-triggers.md).

## 3. .BLD File Internals (Scripting)
- **Hypothesis**: `.BLD` files contain bytecode/triggers for room interactions.
- **Status (RESOLVED)**: Fully documented — 26 BLD files, substitution cipher text encoding, **28 opcode slots (0xE4-0xFF; 27 present in the corpus)**, 4-layer interpreter. Full round-trip JSON conversion verified byte-identical. Story complete extracted. See `formats/bld-bytecode.md`, `formats/bld-opcode-coverage.md`, `bld_json_converter.py`.

## 4. "Palace" Dialogue
- **Hypothesis**: The "Palace" mentioned by the user is the "Citadel".
- **Status (RESOLVED 2026-12-22)**: No literal "Palace" text exists in any BLD; the
  remembered palace is the **House Steiner Citadel** (`CITADEL.BLD`: *"You are standing in
  the House Steiner citadel…"*; menu `Request to see Katrina` / `Visit Hall of Legends` /
  `Enroll in combat class` / `Talk to others` / `Leave the citadel`). New game starts on
  MAP1 at `A44B=0x0C45/A44D=0xC019` = tile `(34,12)`, directly in front of (one tile
  south of) the Citadel entrance slot 1 `(34,10)`; 5 Up word-steps trigger *"Will you
  enter the Citadel?"*. The **Training Center** is a separate building (slot 0 at
  `(23,57)`, `TRAINING.BLD`); the older note calling the Citadel "the training center"
  conflated the two. C slice 1A/1B starts at the exact Citadel-front position and verifies
  the Citadel prompt; map tiles/palace art are not rendered yet (W2/W3 OPEN).

## 5. Story State Byte at C79B / Eq_57354::aC744[].b0057 — RESOLVED (2026-09-28, roadmap B4)

`fn1631_11AB(slot, prop)` decoded (Reko `UNBTECH_1631.c:1022-1317`). The story-flag fields are now
pinned to the code:

| Field | Struct off | Set by | Behaviour |
|-------|-----------|--------|-----------|
| `b0057` | `0x57` | prop **`0x1F`**, d6 ∈ {2,5} | `++` capped at **2** — the story/citadel-attack progression counter |
| `b0058` | `0x58` | prop **`0x1F`**, d6 ∈ {1,6} | one-shot latch: `0 → 0xFF` |
| `b0056` | `0x56` | prop **`0x20`** (two d6 ≤ 3) | `++` capped at **2** |
| `b0055` | `0x55` | prop **`0x20`** (first d6 ≤ 3, second > 3) | `++` capped at **3** |
| `b0000` | `0x00` | when b0055/b0056 cap | cleared to 0; then `wE484 = 1` (action complete) |

Property IDs `0x1C–0x23` are **nibble-packed skill/inventory flags** (offsets `0x24`/`0x25`); the
`0x1C/0x1E/0x21/0x23` variants clear a `0xF0`/`0x0F` nibble via a 2D6-gated path, and `0x1D/0x22` use
bases `0x3A`/`0x48`. See [`story/story-system.md`](story/story-system.md) §17.5 for the full map.
(The earlier "inferred" caveats are now code-verified; the *narrative* meaning of b0057 0/1/2 remains
the story interpretation, but the field's mechanics are confirmed.)

### (old) Story State Byte at C79B / Eq_57354::aC744[].b0057
- **Hypothesis (now mostly confirmed)**:
  - The byte previously observed at `ES:[BX+0C79B]` in the `INC` instruction is field `b0057` inside struct `Eq_107947`, which is an element of the `aC744` array inside `Eq_57354`.
  - `Eq_107947` has size `0x7D` bytes, and the per-entry index is `wArg04`, matching the `wArg04 *s 0x7D` addressing seen in the disassembly.
- **Current Evidence**:
  - `UNBTECH_1631.dis` shows:
    - Addressing pattern `es:[wArg04 *s 0x7D + 0xC79B]` for comparisons and increments of this byte.
  - `UNBTECH_1631.c` (`fn1631_11AB`) accesses:
    - `es_357->aC744[0].b0057[wArg04]` with an upper bound check `< 2`, then increments it.
  - `Eq_57354` definition in `UNBTECH.h` contains:
    - `Eq_107947 aC744[]; // C744`
  - `Eq_107947` definition shows:
    - A byte at offset `0x57` (`b0057`) inside a 0x7D-sized struct, lining up with `0xC744 + 0x57 = 0xC79B`.
- **Unverified / To Clarify**:
  - Exact semantic meaning of `b0057` (we treat it as the "Citadel attack" story state flag, with values 0,1,2 based on behaviour around the plot twist, but this is still inferred).
  - Whether other values (beyond 0–2) are ever possible or meaningful.
  - Precise meaning of the neighbouring fields `b0055`, `b0056`, and `b0058`, which are also manipulated in `fn1631_11AB` under different `wArg06` cases.
- **Investigation Needed**:
  - Trace all cases of `fn1631_11AB` (especially property IDs `0x1C–0x23`) during live gameplay to map each property ID to a narrative concept.
  - Correlate changes in `b0057` with visible in-game events across multiple playthroughs to fully confirm the 0/1/2 meanings.
  - Analyse other functions that read from `0xC79B` / `aC744[].b0057` to see if there are additional branches or side effects beyond the initial plot twist.

## 6. Game-state segment: ES (0x2A0F) vs DS (0x1DE9) — RESOLVED

**Status (2026-09-28): RESOLVED.** BattleTech switches data segments at runtime; the
`bt_*` tools had read everything from a single fixed segment (`0x1DE9`). Corrected mapping:

| Segment | Role | Structures |
|---------|------|------------|
| `0x1DE9` | world-map / render data | cursor `0xA44B/0xA44D`, tile buffer `0x0F00` |
| `0x2A0F` | **game state** | state array `0xD30C`, credits `0xD370`, story slots `0xC724`, unit slots `0xC614`, flags `0xD450` |
| `0x3858` | UI/viewport struct (+ stack) | `w4FBA 0x4FBA`, `w4FBC 0x4FBC`, `a4FC4/a4FCC/a4FD4` |

Evidence: on the world map, `0x2A0F:0xD370` = 20 (matched the on-screen C-Bills) and
`0x2A0F` story/unit slots were populated, while `0x1DE9` held zeros there; the cursor
matched at `0x1DE9:0xA44B`.

**Fix applied**: `BattleTechMcpTools` now uses `GameStateSegment = 0x2A0F` for state/credits/
story/units/flags and `MapDataSegment = 0x1DE9` for the cursor. Verified live (`bt_read_credits`
→ 20, `bt_read_unit_slot` → populated). Constants assume the standard Spice86 load base `0x17D`.

Combat arrays/units (`0x40B4/0x4004/…`) are **verified** to live in `0x2A0F`: the documented
pointer `DS:[0x55D8]→0x40B4` resolves to `[0x3858:0x55D8] = 0x2A0F` (live 2026-12-17; `0x40B4` is
the per-unit path-step array, not fog). The tools were updated
accordingly, but a **live in-combat capture is still pending** — the current game state (degraded
"continue", state array all zero) does not spawn random encounters, so reach combat first (proper
NEW_GAME training mission, or the arena).

**UPDATE 2026-09-28 — LIVE-CONFIRMED.** Found a **save pack** already in the game folder
(`GAME1`–`GAME6`, dated 2002–2004; GAME5/6 are late-game with 3 mechs). Loading slot **Five** in
game (SPACE menu → **Load Game** → Five) puts you on the **map with your party** (Jason/Rex/Russ, red
mech sprites) — **not** in combat. Combat is a **random encounter triggered by walking**: move a few
tiles and the prompt `Attacking force: <N>. / Engage in combat? Yes No` appears; confirming it makes
`0x2A0F` hold the unit arrays `0x4004/0x4036/0x406A` and the per-unit path-step array
`0x40B4/0x41D4` (24 slots ×24 bytes, init `0x02` empty sentinel), which the `bt_*` tools return.
Combat segment **confirmed at `0x2A0F`**.

> **Correction:** an earlier note said loading slot 5 lands you *directly in a combat encounter*.
> That is **wrong** (verified 2026-09-28) — you land on the map; the encounter is triggered by walking.

## 7. Westwood engine viewport abstraction — how complete is our coverage?

The game was written by **Westwood Associates** (in-game copyright: "Computer program by
Westwood Associates"). Westwood's engine is viewport-centric: later titles (Eye of the
Beholder, Kyrandia, Lands of Lore) use an explicit viewport/page system (set-viewport,
clipped blit, page flip). It is **unclear whether BattleTech (1988) uses the same primitive
and whether we have fully mapped its workflow**.

**What is now verified (2026-12-17; canonical details in [`engine/viewport.md`](engine/viewport.md)):**
- EGA/VGA VRAM = 4 bit-planes sharing every aperture offset (selected via VGA GC
  read-map-select / sequencer map mask). Four 8KB-per-plane pages: `A000` visible,
  `A400` 256×16×16 tile atlas, `A800` staged image page (`0260`→`0086`), `AC00` map
  composition page (`18EF`→`06C3`/`245C` commit). Live plane-select dump reproduces
  the 320×200 screenshot 64000/64000.
- Screen geometry: 320×200, 40 B/row; map region cols 13..39 (27 B = 216 px),
  left panel cols 0..12 = 104 px (not 80 px; `0x50` is the CGA `0163` decode width).
- `w4FBA` = boot adapter index at `0x3858:0x4FBA` (written only in the `0D27` boot
  chain); `tB764` = render-mode word in render seg `0x1DE9` (Reko `246C`), set only by
  `2CE1`; `w4FBC` is read only in `1F3D:049D`'s CGA decode tail (not a global panel
  switch). `fn207F_1B80` does **not** exist.
- No canonical viewport struct (`x,y,w,h,buffer,page`) or push/pop primitive: `246C`
  is scattered renderer globals; only a per-call blitter rect context `B78A..B79C`
  passed by `245C`/`28EB`/`275C`.
- Commit blit `24D7` mode 2 uses GC `0x0105` = **write mode 1** (4-plane latch copy),
  not write mode 2; `18EF` composition sets GC `0x0205` write mode 2 + bit mask 0.
- Pipeline: `18EF` → AC00 (4 planes from atlas A400); `06C3`→`245C` commits cols
  13..39 to A000; text `1E56:03F5`→`1F3D:00D5`→`2251` writes direct to A000
  (bypasses AC00). Asset images: `049D` decode → `1DE9:244B` → `0260` → A800 →
  `0086`→`245C`→ A000.

**Still open (updated 2026-12-17 after passes 1–9)**:
- Combat UI mostly mapped (stats/status U1 closed; window/menu UI engine closed; combat
  panel/route/message gates verified 2026-12-17; `w4FBC` CGA-only decode tail; descriptor
  table boot-populated `0x00–0x177` from MECHSHAP.CMP). Remaining: live-only message
  placements and exact `2B87` colour-combine semantics. (32C6 closed 2026-12-17 as the
  per-slot order queue / movement-mode byte, not terrain.)
- Tandy adapter (key 2) requests BIOS mode 0x09; Spice86 aborts (not runnable here).
  Keys 1/3/4 verified `w4FBA=tB764=0/2/3` with modes 0x04/0x0D/0x13.
- Data tables closed 2026-12-17 (exact bytes in `docs/engine/viewport.md`): `0A38/0A46/0A54/0A62`,
  `0A70`, `0A8A/A92`, `DS:0170` descriptor pointers, `1DE9:424/664` runtime scratch, `1306`/
  `131C`/`1332` bars, `1348`/`1358` palettes, `1378`/`137C` animation values, `3B06` glyphs,
  `3B12` masks and `7AD` tile-property path cost. Remaining: live-only message placements;
  exact `2B87` colour combine.
- Relationship to later Westwood viewport models (shared core fingerprint; note 25
  TITAN-shared functions mix MS C runtime and Westwood planar/text code).

## 8. New-game start state & reaching combat (open, 2026-09-28)

Attempts to reach combat for a **live** confirmation of the combat segment (see §6) revealed:

- **No separate main menu is observed.** Boot goes title → copyright + "Is this your first time
  playing BattleTech? Yes/No" → gameplay. The game starts (or continues) automatically.
- **A fresh boot (all `GAME*` saves removed) starts in the Pacifica Training School city** with
  character `Jason` and a **starting balance of 20 cr** (`tD370 = 0x14` in new-game init
  `fn0800_4DC7`, Reko `UNBTECH_0800.c:5427`) that ticks up by +15 while wealth stays under 50,
  settling at the 50 cap (live chain 2026-12-14: 35 at map entry = 20 + first tick → 50) — the
  walkthrough confirms this: *"Every five minutes or so your account is boosted by fifteen credits as
  your parents send you more allowance."* So the docs' **`NEW_GAME_INIT` = 1500 cr is WRONG**; the real
  new-game start is **20 cr** + allowance ticks (+15) while wealth stays under the **50 cr cap**
  (observed 35 at map entry after the first tick → 50). (Docs corrected.)

> The live-verified economy model is canonical in [`economy.md`](economy.md).
- **Combat was not reachable this session**: random encounters did not fire (state array all zero →
  encounter mask unset), and entering the training building was not achieved (world-map `(26,5)` is a
  *local-map* coordinate; the world-map building tile for the training center wasn't located).

**Update (2026-09-28)**: a **save pack already exists in the game folder** (`GAME1`–`GAME6`; GAME5/6
are late-game with 3 mechs). Loading slot 5 in-game (SPACE menu → **Load Game** → Five) puts you on
the **map with your party**; to reach combat, **walk** until a random encounter fires (`Attacking
force: … / Engage in combat?`) and confirm — this resolved the §6 verification (see above). Using
these saves is the fast way to reach late-game states (cities, COMSTAR, combat) without a full
playthrough: enable a slot (`GAME5.disabled` → `GAME5`), then SPACE → **Load Game** → pick the slot.

## 9. COMSTAR (stock market) location (from walkthrough)

Per `docs/walkthrough/bt-walkthrough-1.md`: at the start you are in the **Pacifica Training School**,
*"opposite the Citadel"*, with **Comstar next door** (the stock market) and the **barracks to your far
left**; southeast of the barracks is the Mech training center. Other buildings: Weapons, Armor, Lounge,
Mechit-Lube. The stock market is also active in the other cities.
`fn1CD3` shop cases run the COMSTAR market with a stock strategy (not a ComStar-specific case):
`0x06` display, **0x07** bulk buy at 1 cr/unit (INVEST strings at `DS:0x4B3B`, shown via `1CD3:0734+`),
`0x08` bulk sell, `0x0C` close; `fn0800_35D3` is the **Save Game** handler (shows `"Save Game:\rOne..."` at `DS:0x673`), and `fn0800_32B3` is **Load Game** (shows `"Load Game:\rOne..."` at `DS:0x5C7`). Corrected 2026-11-05 (was: case 0x05 = stock via 35D3); shop-case framing corrected 2026-12-14 (was: "case 0x07 is the COMSTAR handler").

**Reaching it live (VERIFIED 2026-09-28)**: COMSTAR is entered on the **start map** (a city/local map,
not the world map). The buildings are joined by a road: walk **east along y=12** to the road's east end
(x≈51), then **north** up the vertical road — the entrance is at ≈ `(51,10)`, the gap between the
building's two red wings (flanked by blue domes) → *"Will you enter the ComStar Station? Yes/No"*.
Inside: *"You are standing in the entry hall of an official ComStar hyperpulse generator station…
Will you: Inspect your accounts / Talk to others / Leave."*

> COMSTAR is present in **multiple cities**, so the earlier `(27,9) map 2` note may describe a *different*
> city. On the **start map** it is far east along the road at ≈ `(51,10)` (the `(27,9)` tile there gives no
> popup). Stock UI still to be walked through in detail.
