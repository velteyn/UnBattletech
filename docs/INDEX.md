# Documentation Index

Single map of the docs. **Rule: one canonical doc per topic.** Every other file
should summarise and link here rather than restate.

## Start here

| Doc | Purpose |
|-----|---------|
| [`../README.md`](../README.md) | Project intro, build & run, repo layout |
| [`../AGENTS.md`](../AGENTS.md) | Agent/ops manual: build, run, tool CLIs, gotchas, rules |
| [`WIP.md`](WIP.md) | **Work in progress** — live open gaps + next actions (update each session; older sessions archived in [`archive/WIP-2026-12.md`](archive/WIP-2026-12.md)) |
| [`context.md`](context.md) | Master overview + what's known / unknown |
| [`SOURCES.md`](SOURCES.md) | Sources & evidence policy — what each source (binary, manual, walkthroughs, personal playtesting, sibling games) is authoritative for, and how a claim becomes *verified* |
| [`techniques.md`](techniques.md) | Cross-cutting RE + verification techniques (bytes-over-labels, live traps, BDA injection, implant staging, determinism harness, DiD differentials, anti-tautology, subagent ops) |

## Canonical references

| Topic | Canonical doc |
|-------|---------------|
| **Engine recovery plan (Westwood engine-first strategy)** | [`engine/README.md`](engine/README.md) |
| **Main game loop (canonical: phases, gates, live behavior)** | [`engine/main-loop.md`](engine/main-loop.md) |
| Engine viewport & rendering workflow | [`engine/viewport.md`](engine/viewport.md) |
| Combat encounter flow (runtime-observed) | [`combat-system.md`](combat-system.md) §22 |
| Engine input & navigation (runtime) | [`engine/input-navigation.md`](engine/input-navigation.md) |
| Engine fingerprint vs Mines of Titan (shared-function map) | [`engine/fingerprint-mines-of-titan.md`](engine/fingerprint-mines-of-titan.md) |
| Runtime segments `0x1000`/`0x19EF` (combat/movement) function map | [`engine/segments-19ef-1000.md`](engine/segments-19ef-1000.md) |
| File formats (.CMP/.ICN/.MTP/.BLD/.ANM/save/mech) | [`formats/file-formats.md`](formats/file-formats.md) |
| BLD bytecode, opcodes, cipher, `fn1CD3` cases | [`formats/bld-bytecode.md`](formats/bld-bytecode.md) |
| BLD opcode coverage (which opcodes the 26 scripts use) | [`formats/bld-opcode-coverage.md`](formats/bld-opcode-coverage.md) |
| Map → BLD trigger map (building tiles → BLD) | [`formats/map-bld-triggers.md`](formats/map-bld-triggers.md) |
| Weapon system (multi-shot SRM/LRM, tables) + infantry combat | [`combat-system.md`](combat-system.md) §21, §23 |
| ANM animation format | [`formats/anm-format.md`](formats/anm-format.md) |
| Memory map + address reference | [`formats/memory-map.md`](formats/memory-map.md) |
| Combat system | [`combat-system.md`](combat-system.md) |
| World map & navigation | [`world-map.md`](world-map.md) |
| Story system (state, BLD arc, NPC movement) | [`story/story-system.md`](story/story-system.md) |
| Economy & stock market (ComStar, live-verified) | [`economy.md`](economy.md) |
| Story arc (narrative summary) | [`story/story-arc.md`](story/story-arc.md) |
| Secrets, easter eggs & the authors' own bench (`$VERIFY.EXE`, `DEMOFILE`) | [`secrets-and-easter-eggs.md`](secrets-and-easter-eggs.md) |
| Full extracted narrative text | [`story/STORY_TEXT.txt`](story/STORY_TEXT.txt) |
| **Complete reconstruction plan (all game aspects + unknown-closure register, active)** | [`complete-rebuild-plan.md`](complete-rebuild-plan.md) |
| Rebuild roadmap (Godot track, frozen; active C track: `btech-c/PLAN.md`) | [`rebuild/roadmap.md`](rebuild/roadmap.md) |
| Rebuild progress / status (Godot track, 2026-09-28 baseline; active: `btech-c/README.md` + `docs/WIP.md`) | [`rebuild/progress.md`](rebuild/progress.md) |
| C recreation (C99+SDL2, main-loop-first spiral) | [`../btech-c/README.md`](../btech-c/README.md) |
| C replication plan (rings → slices → visual compares → full loop) | [`../btech-c/PLAN.md`](../btech-c/PLAN.md) |
| Spice86 MCP runtime tools (23 `bt_*`) | [`tools/spice86-mcp.md`](tools/spice86-mcp.md) |
| Analysis tooling (Reko/Spice86/Ghidra/InceptionTools/Python) | [`tools/analysis-tools.md`](tools/analysis-tools.md) |
| Playtest harness (drive the original via MCP) | [`../tools/playtest/bt.py`](../tools/playtest/bt.py) |
| Staging triggers / author bench (DEMOFILE, `$VERIFY.EXE`, startup selectors) | [`tools/staging-triggers.md`](tools/staging-triggers.md) |
| Open theories / unverified discoveries | [`UNVERIFIED_DISCOVERIES.md`](UNVERIFIED_DISCOVERIES.md) |
| Gameplay walkthroughs (reference) | [`walkthrough/`](walkthrough/) |

## Canonical ownership (consolidated 2026-12-17)

- **Mech 125-byte layout** lives once in [`formats/memory-map.md`](formats/memory-map.md#mech-data-format-125-bytes-each-stride-07d);
  `formats/file-formats.md` links to it.
- **Live open items** live in [`WIP.md`](WIP.md); history before 2026-12-17 is verbatim in
  [`archive/WIP-2026-12.md`](archive/WIP-2026-12.md).
- **Status** is owned by [`../btech-c/README.md`](../btech-c/README.md) (ring table) and
  [`../README.md`](../README.md) §2 (summary); `AGENTS.md` owns ops rules only.
- **Combat** stays one canonical document ([`combat-system.md`](combat-system.md)) — external
  section citations are pervasive.
- **Economy** (ComStar transactions, new-game credit init, allowance) is canonical in
  [`economy.md`](economy.md); story docs link there.
- **World-map entrances / deep-water** are canonical in [`world-map.md`](world-map.md) §3 and §7b.

## Consolidation notes (2026-09-28) — misplacement pass

- **Encounter setup** (enemy population, mech/weapon tables, positioning, `fn183B_000A` init, combat
  flow) moved **out of `world-map.md` §17** into **`combat-system.md` §20**. `world-map.md` keeps only
  the encounter **trigger** (`RNG & bD330` + mode guards).
- **Engine viewport/rendering** in `story/story-system.md` §17.12 moved to
  **`engine/viewport.md`** (rendering, `w4FBA`/`w4FBC`, borders, pipeline, blitter, main game loop,
  image pipeline) and **`engine/input-navigation.md`** (cursor + keyboard). §17.12 is now a pointer.
  (2026-12-11: the main loop section has since been extracted to canonical
  **`engine/main-loop.md`**; `viewport.md` keeps a summary + link.)
- **`combat-system.md` §12** no longer calls `w4FBA` a "combat state machine" (it is the global
  UI/render mode — see `engine/viewport.md`).
- **`formats/bld-bytecode.md`** "Memory Map for State Variables" is now a cross-reference; the address
  map is canonical in `formats/memory-map.md`, and the wrong `w4FBA`/`w4FBC` rows were corrected.
- **Start-map building entropy/coordinates** (Citadel, ComStar) live in `world-map.md` §3;
  `engine/input-navigation.md` points there.
- **Stale `NEW_GAME_INIT = 1500 cr`** removed from `tools/spice86-mcp.md`.
- **`formats/memory-map.md` stripped to addresses-only**: the behavioural sections (fire phase, BLD
  opcodes/cipher/content-types/price-encoding, rendering, mech/encounter tables, layered/BLD
  architecture, map-file catalogue, map→BLD index, shop cases) were replaced with pointers to their
  canonical docs; struct/offset/pointer tables remain. Duplicate `### 13.` numbering fixed.
- **`combat-system.md` cleaned**: impact-VFX rendering → `engine/viewport.md`; inventory/equip-slot
  exposition (System A/B) → `story/story-system.md` §17.11; cursor packing → `engine/input-navigation.md`;
  RNG deduplicated (§6.1 and §10 now point to §16); §1 gained a scope note (trigger → `world-map.md`,
  `w4FBC` → `engine/viewport.md`).
- **`engine/combat-flow.md`**, **`context.md`**, **`tools/spice86-mcp.md`** cleaned: combat-data table
  and movement/address sections now point to canonical docs; `context.md` §7/§8/§13 replaced with
  links + an honest summary; the stale WASD/hex-grid movement notes in `spice86-mcp.md` corrected to
  the verified arrow-key / tile-entry model.

*Misplacement pass complete (2026-09-28): memory-map, world-map→combat, combat→story/viewport,
story→engine, context, tooling.*

### BLD opcode coverage audit (2026-09-28)

- Opcode range is **28 slots (0xE4–0xFF)**; **27 present** in the 26 scripts (only `0xE7` unobserved).
  Added [`formats/bld-opcode-coverage.md`](formats/bld-opcode-coverage.md) + `tools/bld/opcode_coverage.py`.
- **`0xEB`/`0xEC` operand corrected** to a 2-byte WORD jump target (Reko + r2 machine code);
  `formats/bld-bytecode.md` previously said "0 bytes".
- **`decode_bld_interp.py` marked stale for opcodes/control-flow** (walks the raw file from offset 8
  without decrypting); its text output remains valid.

### Map→BLD trigger map decoded (2026-09-28) — roadmap B3

- Building position tables (`[0x53CA]:0x4564` X, `[0x53CC]:17814` Y; live segment `0x2A0F`) give each
  local-map building's entrance tile; `[0x5460]:0x4602` (16 bytes) maps the slot to the MTP
  building-name index. MAP1's slots 1/2 reproduce the live Citadel `(34,10)` / ComStar `(51,10)`.
  Added [`formats/map-bld-triggers.md`](formats/map-bld-triggers.md). Confirmed the **start map = MAP1**.

## Consolidation notes (2026-09-27)

The docs were reorganised out of a state with heavy topical duplication:

- `TECHNICAL_ANALYSIS.md` was split into [`combat-system.md`](combat-system.md)
  (combat + ammo), [`story/story-system.md`](story/story-system.md) (§17),
  and the world-map sections folded into [`world-map.md`](world-map.md). Its
  duplicate RNG section (§10) is now a pointer to the fuller §16.
- `WORLD_MAP_FINDINGS.md` became the canonical [`world-map.md`](world-map.md);
  the old `TECHNICAL_ANALYSIS §20` was a subset and is merged there.
- `reference/ADDRESS_REFERENCE.md` was merged into
  [`formats/memory-map.md`](formats/memory-map.md) as an appendix.
- `REBUILD_PLAN.md` (Italian) was translated/merged into
  [`rebuild/roadmap.md`](rebuild/roadmap.md) as a "Detailed Step Checklist".
- `CONTEXT.md` → [`context.md`](context.md): trimmed to overview + pointers;
  its duplicate §7 was removed.
- The MCP reference moved from `AGENTS.md` to
  [`tools/spice86-mcp.md`](tools/spice86-mcp.md).

> Git history preserves the pre-reorganisation files if anything is missing.
