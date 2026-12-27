# CONTEXT: BattleTech - The Crescent Hawk's Inception (1988) Reverse Engineering Project

> Master overview / status. Deep technical detail lives in the canonical
> docs listed in `docs/INDEX.md`; sections below link out instead of duplicating.

## Project Overview

This is an extensive reverse engineering effort targeting **BattleTech: The Crescent Hawk's Inception**, a 1988 MS-DOS 16-bit real-mode game by Infocom. The shipped original executable is `BTECH.EXE` (EXEPACK-packed). `UNBTECH.EXE` is a **locally created unpacked working copy** made by the project author with `exepack.exe -d` for manual analysis (Ghidra/r2/Reko) because the packed version gave strange tool results at the time — it is **not an original shipped artifact** (the unpack is deterministic: `exepack.exe -d BTECH.EXE out.exe` reproduces `UNBTECH.EXE` byte-for-byte). The project aims to fully understand the game's internals — code, data formats, game logic — to produce comprehensive documentation enabling a full rewrite with modern technologies.

**Current status:** see [`../README.md`](../README.md) §2 for the authoritative (honest) status matrix
and [`../btech-c/PLAN.md`](../btech-c/PLAN.md) for the active plan (the old Godot roadmap is archived at [`archive/godot-track/roadmap.md`](archive/godot-track/roadmap.md)). In short: the **RE record** is broad
(formats, story text, memory map, combat core, economy) is broad; the **active C99 recreation**
(`btech-c/`) is differential-gated (`--selftest`, `combat_diff.py` 209/209) with Ring 5c detail
items still open; the older **Godot prototype** (`BattleTechCHI/`) is frozen and unverified end-to-end.

---

## 1. EXECUTABLE & COMPILER

| Property | Value |
|----------|-------|
| **Original shipped binary (pristine 1988 floppy)** | `BTECH.EXE` (EXEPACK-packed; 152429 B, SHA-256 `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103`; Archive.org `battletech-the-crescent-hawks-inception-1988-infocom-ms-dos`) |
| **Project packaged copy** | `BTECH.EXE` (`original/exe/BTECH.EXE`; 152429 B, SHA-256 `15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a`) — same build plus the known one-byte training-quiz-bypass crack at packed `0xD2DE` (`0xEB` vs pristine `0x74`; unpacked `0x104DE`) |
| **Local unpacked working copy** | `UNBTECH.EXE` (created by the project author with `exepack.exe -d` from the project's packaged copy for analysis; **not an original artifact**; 260528 B, SHA-256 `e2900776…ed5306`; pristine-original unpack is 260528 B SHA-256 `54448408…8853e4`, differing only at `0x104DE`) |
| **Platform** | MS-DOS 16-bit Real Mode (MZ executable) |
| **Compiler** | Microsoft C 5.0 (identified by Reko decompiler) |
| **Entry point** | `19EF:2D82` (linear 0x1CC72) |
| **Code segments** | `0800`, `0D27`, `0DAB`, `0FDC`, `11B8`, `135D`, `1431`, `1467`, `1543`, `1631`, `183B`, `1AE8`, `1CD3`, `1E56`, `1F3D`, `1FC5`, `204B`, `207F`, `246C`, `2FE8`, `3056`, `3058`, `305B`, `3092`, `3EDB` |

---

## 2. DECOMPILATION & ANALYSIS TOOLS

See [`docs/tools/analysis-tools.md`](tools/analysis-tools.md) for the tool inventory
(Reko, Spice86, Ghidra, InceptionTools, Python scripts).

## 3. MEMORY MAP & DATA SEGMENTS

See [`docs/formats/memory-map.md`](formats/memory-map.md) for the full memory map.
Story-slot layout and the progression mechanism (`fn1631_11AB`) are in
[`docs/story/story-system.md`](story/story-system.md).

## 4. FILE FORMATS

See the canonical format specs: [`formats/file-formats.md`](formats/file-formats.md),
[`formats/bld-bytecode.md`](formats/bld-bytecode.md),
[`formats/anm-format.md`](formats/anm-format.md).

## 5. COMBAT SYSTEM

See [`docs/combat-system.md`](combat-system.md).

## 6. WORLD MAP SYSTEM

See [`docs/world-map.md`](world-map.md).

## 7. RENDERING & GRAPHICS PIPELINE

See [`engine/viewport.md`](engine/viewport.md) (viewport model, `w4FBA`/`w4FBC`/`tB764`, borders,
3-pass pipeline, blitter, image pipeline) and [`formats/file-formats.md`](formats/file-formats.md)
(CMP/ICN RLE, ANM XOR-delta frames). Extracted assets are listed there and under
[`tools/analysis-tools.md`](tools/analysis-tools.md).

---

## 8. GAME SYSTEMS (Identified from Strings & Code)

- **Story / characters / economy** (Jason Youngblood; Katrina; Jeremiah; Rex Pearce; Dr. Tellhim;
  Rick Atlas; …; C-Bills; stocks DefHes/NasDiv/BakPhar) → [`story/story-arc.md`](story/story-arc.md),
  [`story/story-system.md`](story/story-system.md) §17.11.
- **Combat units / weapons / armour / critical locations** (33 weapons; body locations) →
  [`combat-system.md`](combat-system.md) §20.
- **RPG stats & skills** (Body/Dexterity/Charisma; Bows&Blades, Pistol, Rifle, Gunnery, Piloting,
  Tech, Medical) → [`story/story-system.md`](story/story-system.md) §17.7.
- **Equipment shops / garage / repair / tech** → [`story/story-system.md`](story/story-system.md) §17.11.

---

## 9. RECREATION TRACKS

**Active:** C99 recreation — [`btech-c/README.md`](../btech-c/README.md) (rings, gates, open items)
and [`btech-c/PLAN.md`](../btech-c/PLAN.md).
**Archived historical:** Godot 4 / C# prototype — [`docs/archive/godot-track/progress.md`](archive/godot-track/progress.md) and
[`docs/archive/godot-track/roadmap.md`](archive/godot-track/roadmap.md).

## 10. .NET ASSET EXTRACTION TOOLKIT (InceptionTools)

See [`docs/tools/analysis-tools.md`](tools/analysis-tools.md).

## 11. PYTHON ANALYSIS SCRIPTS

See [`docs/tools/analysis-tools.md`](tools/analysis-tools.md).

## 12. STORY SUMMARY

See [`docs/story/story-arc.md`](story/story-arc.md) (narrative) and
[`docs/story/story-system.md`](story/story-system.md) (internals).
## 13. WHAT'S KNOWN VS UNKNOWN

> Canonical per-topic status lives in the topic docs (and `README.md` §2). This is a pointer summary,
> not a restatement.

**Solid / verified:** executable structure & compiler (MS C 5.0, entry `19EF:2D82`); BLD format +
cipher + story text (round-trip byte-identical); segment/memory map; `.MTP`/save/mech/weapon formats;
world-map & local-map structure (incl. deep-water block rule); combat core (to-hit/heat `wLoc06`/
equipment crit handler `0FAE:11AB`/damage/Path A), 209-record `combat_diff` in C99; live-verified
ComStar/economy model; viewport/rendering model (`engine/viewport.md`) — Godot pages historical.

**Partial / inferred:** Ring 5c detail items (AI C2, sequencing micro-items, `round_count`
semantics, crit presentation, ammo/heat-sink/walk struct offsets; A6 kill cleanup + A7 wrap-up +
12-pass sequencing engine ported 2026-12-17); story-state
semantics (`b0057` et al.); viewport struct push/pop; save round-trip.

**Open:** sound/music format (*out of scope for the recreation* — replace with modern audio); ~1400
unlabelled Reko functions; EGA animation edge cases.

See: [`combat-system.md`](combat-system.md) §15, [`world-map.md`](world-map.md) §18.6,
[`story/story-system.md`](story/story-system.md) §17.13, [`engine/viewport.md`](engine/viewport.md),
[`UNVERIFIED_DISCOVERIES.md`](UNVERIFIED_DISCOVERIES.md), [`SOURCES.md`](SOURCES.md).

## 14. NEXT STEPS & RECOMMENDATIONS

See [`btech-c/PLAN.md`](../btech-c/PLAN.md) (active) and [`docs/WIP.md`](WIP.md) (live open items).
