# Map → BLD Trigger Map

> How a **local-map tile** resolves to a **building BLD**, and the decoded tables (2026-09-28).
> Closes roadmap blocker **B3**. Companion: [`bld-bytecode.md`](bld-bytecode.md),
> [`../story/story-system.md`](../story/story-system.md) §17.8.

## The chain

```
local-map tile  ──(building-position tables)──►  building slot (0..11)
     │                                                  │
     │  player stands on the slot's tile               │
     ▼                                                  ▼
Yes/No prompt  "Will you enter the <name>?"      slot ──► table[0x4602] ──► building-name index
   fn0800_1A13(1)                                        ([0x5460] → seg 0x2A0F, 16 bytes)
     │ Yes                                                    │
     ▼                                                        ▼
fn0FDC_0008(building_index) ──► BLD file (MTP building-name list → .BLD)
```

1. **Building positions.** Two word tables hold each building's tile position:
   `[0x53CA]:0x4564` = **X**, and `[0x53CC]:17814 (=0x4596)` = **Y**. The segment
   indirection resolves via the **main DS**: `[0x3858:0x53CA] = 0x2A0F` (live-verified
   2026-12-13; reading under `0x2A0F`/`0x1DE9` as ds gives garbage). Position is the
   packed cursor format — `tile = (word & 0x7F) >> 1` (same as the map cursor `A44B/A44D`).
2. **Trigger compares UNIT positions, not the cursor** (decoded 2026-12-13, reko
   `UNBTECH_0800.c:1833-1838`, live-verified): per step, for unit slots with
   `0x406A≠0`, `0x4004[di]+[bp+6]` vs `0x4564[si]` (±1 X tolerance) **and**
   `0x4036[di]+[bp+8]` vs `0x4596[si]` (Y exact). Gates: `wD55C==0` (set to 1 on
   match). **Units follow the cursor** with formation offsets (walk-tracked:
   **unit0 = cursor+(0,−2 sub-tiles), unit1 = cursor+(0,+4)**). **The check runs
   only on steps INTO walkable tiles** (2026-12-14 correction from ASM
   `0800:201D`: `[bp-4]==0` required; blocked steps set `[bp-12]=8` and skip the
   unit loop — earlier "blocked steps fire" readings were prompt-frozen walkable
   steps, the prompt halting the cursor mid-step). **TABLE-STAGING shortcut**
   (2026-12-14, verified): the comparison is symmetric — write the table entry
   to the unit (`slot := unit0 words`) instead of walking, then step; fires
   identically (Weapons Shop entered this way; restore the table after).
   **UNIT-STAGING variant** (2026-12-14, verified): write the unit instead
   (`unit0 := table words` + `0x406A[di]=1` to arm the slot gate), then step
   IMMEDIATELY — staged unit words evaporate back to `FFFF` within seconds
   when no follow loop maintains them, so verify-then-step in one script.
   Practical recipe: place cursor so formation lands unit0 exactly on the table
   words (verify via live read), take a step into walkability → `wD55C=1` →
   prompt (verified 5x). Cursor teleports + word-PUTs are safe (teleporting onto
   walls boxes movement — stage tables or teleport to verified-walkable tiles);
   `bD310=0` suppresses encounters without blocking entry; `wD55C` stays 1 after
   entry (PUT 0 before each new attempt); unit-follow frozen indoors.
   (Corrects the earlier "standing on a building's tile" note and the "blocked
   steps count" note: standing never fires; only walkable steps evaluate, and
   they test unit — not cursor — coordinates.)
2. **Slot → building index.** When the player is on a building's tile, the game shows the
   `fn0800_1A13(1)` **Yes/No** prompt (the same routine as BLD opcode `0xF6`). On **Yes** it calls
   `fn0FDC_0008(slot)`. That function maps the slot through the table at **`[0x5460]:0x4602`**
   (`fn0FDC_0008`: `if (arg != 0x12 && arg < 22) arg = table[arg]`), yielding the **building index**
   into the map's building-name list.
3. **Building index → BLD.** The MTP header carries the per-map **building-name list**
   (`docs/formats/file-formats.md`, `.MTP`); each name corresponds to a `.BLD` file.

## Live-decoded tables (start map = **MAP1**)

`[0x5460]:0x4602` (16 bytes, loaded map): `00 01 02 03 04 05 06 07 04 02 07 05 06 01 03 00`
→ for MAP1 (8 buildings) slots 0–7 map **identity** to building indices 0–7.

Building positions (`0x2A0F:0x4564` X, `0x2A0F:0x4596` Y) and names (MAP1):

| Slot | Building | X raw | Y raw | Entrance tile `(x,y)` | Verified |
|-----:|----------|-------|-------|-----------------------|----------|
| 0 | Training Center | `0x0C2E` | `0xC072` | `(23, 57)` | table |
| 1 | **Citadel** | `0x0C45` | `0xC014` | **`(34, 10)`** | ✅ walked |
| 2 | **ComStar Station** | `0x0C66` | `0xC014` | **`(51, 10)`** | ✅ walked |
| 3 | Weapons Shop | `0x0C20` | `0xC02C` | `(16, 22)` | table |
| 4 | Armor Shop | `0x0C32` | `0xC07C` | `(25, 62)` | table |
| 5 | Mechit-Lube | `0x0C0F` | `0xC06D` | `(7, 54)` | table |
| 6 | Barracks | `0x0C11` | `0xC00D` | `(8, 6)` | table |
| 7 | Lounge | `0x0C11` | `0xC059` | `(8, 44)` | table |

Slots **1** and **2** reproduce the entrance tiles found by walking the live game exactly
(`Will you enter the Citadel?` at `(34,10)`; `Will you enter the ComStar Station?` at `(51,10)`),
which validates the position tables + ordering.

## Live-decoded tables (second map — GAME5 training-field city, 2026-12-13)

Positions (`0x2A0F:0x4564` X / `0x2A0F:0x4596` Y) on the map GAME5 loads:

| Slot | Table tile | 0x4602 index | Entered? |
|-----:|-----------|--------------|----------|
| 0 | `(22, 4)` | 5 | — |
| 1 | `(15, 7)` | 5 | — |
| 2 | `(11, 7)` | 5 | ✅ **Mechit-Lube** (entered via recipe; static illustrated interior, talk/visit/repair/ammo/leave) |
| 3 | `(20, 27)` | 9 | — |
| 4 | `(17, 27)` | 9 | ✅ **Hospital** (entered 2x via unit-formation recipe) |
| 5 | `(4, 15)` | 15 | — |
| 6 | `(5, 15)` | 15 | — |
| 7 | `(7, 21)` | 4 | ✅ **Armor Shop** (entered via recipe; static illustrated interior, browse/obtain/talk/leave) |

Notes: the slot→index table (`[0x5460]:0x4602` → `0x2A0F`, 16 bytes) is NOT identity
here (`05 05 05 09 09 0F 0F 04 ...`) — unlike the start-map identity table, so the
table is per-map and/or story-progressed. Slot4→index 9 enters fine, so this map has
≥10 named buildings (MAP1 names do NOT apply). Slots 8+ are zero (8 buildings).

## Per-map building-name lists (from the MTP headers)

The building list is per-map; decoded from the `.MTP` headers (repeated prefix characters are a
storage quirk — the meaningful name is the trailing full form):

- **MAP1** (start map, 8): Training Center · Citadel · ComStar Station · Weapons Shop · Armor Shop ·
  Mechit-Lube · Barracks · Lounge
- **MAP2** (main city, 12): Mech Garage · Arena · ComStar Station · Mechit-Lube · Hospital ·
  Weapons Shop · Armor Shop · Lounge · Inaugural Hall · Clothes Shop · Mech Garage · Video Hut
- (MAP11 has the same 8 as MAP1 — the post-attack variant; MAP14 = cave.)

## Verified BLD filename table & MTP layout (2026-12-19 audit)

- **Slot → BLD filename:** after `0FDC:0008` maps the map argument through
  `[0x5460]:0x4602` (unless slot `0x12` or `>=0x16`), `0FDC:1D30` indexes the far-pointer
  table at **`DS:0x4EC2` (EXE file `0x3F072`)**. It has **26 entries**; segment words are
  link-space `0x36DB` (runtime `0x3858`), strings at `DS:0x478A..0x48B2` (EXE file
  **`0x3E93A..0x3EA62`**) in index order:
  `TRAINING, CITADEL, COMSTAR, WEAPON, ARMOR, REPAIR, BARRACKS, LOUNGE, GARAGE, HOSPITAL,
  ARENA, PARTY, CLOTHES, JAIL, MAYOR, WEAPON2, THEATER, FROB, VIEWDISK, BARRACK2, ENTRANCE,
  HUT, ENDMECH, INSTRUCT, FINDIT, WINSCENE` (all `.BLD`). Entry 26+ is garbage; original
  indexes unchecked. MAP1 slots 0..7 map to indices 0..7 (TRAINING..LOUNGE); MAP5 block4
  `05 05 05 09 09 0F 0F 04` matches the documented GAME5 live table
  (Mechit-Lube→REPAIR, Hospital→HOSPITAL, Armor→ARMOR).
- **MTP layout (verified 2026-12-19 against `fn0800_2EF0`, MAP1/MAP2/MAP5 bytes):**
  `0x00` 3 header bytes (semantics OPEN; all zero on shipped maps) · `0x03` width ·
  `0x04` height · `0x05` `0x80` NPC names → `246C:A461` · `0x85` `0x100` building names
  (16-byte fields at `slot*0x10`) → `246C:A561` · `0x185` block0 X → `3092:4564`
  (`[0x53CA]` live building X) · `0x1A5` block1 Y → `3092:4596` (`[0x53CC]` live Y) ·
  `0x1C5`/`0x1E5` blocks 2/3 → `3092:39B4/39D4` (alternate cursor, `11B8:101C` restore) ·
  `0x205` 16-byte slot map → `3092:4602` (`[0x5460]`) · `0x215` 8-byte tail → `3092:3768`
  (`0800:2831` per-slot index) · `0x21D` `w*h` tile bytes (`(raw & 0x7F) >> 1`).
  MAP1: 64×64, X `0x0C2E/0x0C45/0x0C66/0x0C20…`, Y `0xC072/0xC014/0xC014/0xC02C…`,
  slot map identity; MAP2 64×64 slot map `08 0a 02 05 09 03 04 07 0b 0c 08 11 04 02 07 05`;
  MAP5 32×32 slot map `05 05 05 09 09 0F 0F 04 04 05 05 06 06 07 00 01`.
  `MAP15.MTP` is the 768-byte star map (not this format; rejected by parser).
  Earlier audit prose that said blocks 2/3 held the live X/Y tables was wrong — loader
  bytes prove blocks 0/1 do, blocks 2/3 are the alternate cursor tables.
- **F3b world→BLD loader/entry landed (`a34459f` cherry-pick `c0e1faa`, 2026-12-19):**
  new `btech-c/src/world.c/.h` (`world_map_parse/load/free`, `world_tile_at`,
  `world_slot_active`, `world_building_name`, `world_bld_name`, `world_bld_name_index`,
  `world_bld_index_for_slot`, `world_bld_for_slot`, `world_check_building_trigger`,
  `WorldTrigger`/`world_trigger_step/unit/reset`, `WorldUnit`, `world_read_file`,
  `world_set_repo_root`); 26-name table verified entry-by-entry at EXE file `0x3F072`
  (segments link `0x36DB`/runtime `0x3858`, strings file `0x3E93A..0x3EA63`). Slot map:
  `world_bld_index_for_slot` applies `slot_map[slot]` when `slot != 0x12 && slot < 0x16`
  else uses slot directly; original over-reads for slots 16/17/19/20/21 (C returns -1
  guard, OPEN). Trigger: `world_check_building_trigger` scans slots 0..0xB in order (Y
  exact, X exact or ±1 around tentative unit position; first wins; original does not gate
  on active slot; pending move delta / ±1 window detail OPEN); `world_trigger_step`
  applies `[D55C]` latch (`[0x5386]:0xD55C`); `world_trigger_unit` adds `0x406A` gate.
  `loop_enter_bld_slot(map,slot)` / `loop_enter_bld_name(name)` + `LoopBldEnterStatus`/
  `loop_bld_enter_str` resolve/load/decrypt and stage a BLD; CLI `--bld NAME` and
  `--map MAP1 [--enter SLOT]`. Real TRAINING entry through `loop_enter_bld_slot`:
  `HALT_FF`, text FNV `ec9bc5ab`, trace FNV `3a8baee2`, events `8 4 6 2 0 4 2 1 0 0 0 0 0`
  (pinned in new selftest group `selftest_bld_world` → **26 OK groups** at F3b; all 26 BLD
  replay pins unchanged).
- **F4 world/loop integration landed (`089038c` cherry-pick `46d0488`, 2026-12-19):**
  `loop_world_load/unload/map`, `loop_world_set_unit/unit/trigger/reset_trigger`,
  `loop_world_prompt_pending/slot/answer`, `loop_world_step` (`LoopWorldStep`),
  `loop_world_enter_slot/enter_name`, `loop_world_bld_active`, `loop_dispatch_key`;
  CLI `--world MAP1` starts the loop with a map staged (world tile rendering still
  heartbeat/not implemented yet). Verified chain: one staged unit, trigger on tentative
  position (`unit + pending delta`, Y exact, X exact/±1, scan 0..0xB first wins, `[D55C]`
  latch, `0x406A` gate), slot map→26-name BLD table, `0800:1A13` Yes/No prompt via
  `text_yesno_*` with EXE strings DS:0x430 + MTP building name + `?` (call order inferred
  OPEN), prompt halts step, Yes enters via `loop_enter_bld_slot` with interactive ON +
  game RNG link + `bld_dispatch_state` dispatcher + headless number callback; latch stays
  set after entry; BLD terminal restore preserves unit/cursor, clears latch (HARNESS
  re-arm), sets `w014A=1`; BLD-active key routing sends every key to
  `loop_bld_input_push`. HARNESS: one unit instead of 24, 1-word arrow step bounds-only,
  prompt window 0/geometry inferred, latch re-arm/restore sites OPEN. OPEN: exact
  `207F:158C/163B/16E3/17C5` step/scroll/wrap, formation beyond unit0, tile
  passability/deep-water, save loading, original latch-clear/exit restore sites, world
  tile rendering/interior art/ANM wiring. New `selftest_bld_world_loop` → **27 OK groups**
  at F4 (29 OK now after C6a + BLD UI small; data and no-data; 22 skips no-data): Citadel prompt N→Y→CITADEL run pin `HALT_FF` text
  FNV `6E147638` (217 B) trace FNV `D8E087D7` (405 B) events `1 1 1 1 0 0 0 1 0 0 0 0 0`,
  Training Center slot0 pin text FNV `067A63DD` (1031 B) trace FNV `BC4B4FC0` (2289 B)
  events `8 4 6 2 0 4 2 1 0 0 0 0 7`, Y-exact reject/X-exact/MAP5 REPAIR prompt/direct
  slots 0x12/22/unload/key-routing. All 26 BLD replay pins unchanged; gates clean/29 OK now/
  209/ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green.

## Consequences / corrections

- **The start map is MAP1** (Training Center). This matches the live ComStar/Citadel entrances and the
  building-name list, and **confirms the earlier docs' "COMSTAR at `(27,9)` MAP2" was a different
  city** — MAP2 is the *main city* (Arena, Hospital, Inaugural Hall, …).
- The position tables are **data-driven**: the rebuild's `LocationMapper` should consume
  `[0x53CA]:0x4564` / `[0x53CC]:0x4596` + `[0x5460]:0x4602` + the MTP name list rather than a
  hand-maintained table.

## Remaining

- Walk the other six MAP1 tiles to mark them verified.
- Confirm whether the `0x4602` table is per-map (copied from the map buffer at load) or global — check
  after loading MAP2.
- The `+0x7AD` tile-property table (used for passability, `>= t0150` = blocked) is separate; see
  [`../UNVERIFIED_DISCOVERIES.md`](../UNVERIFIED_DISCOVERIES.md) §2.
