# UnBattletech

Reverse engineering of **BattleTech: The Crescent Hawk's Inception** (1988, MS-DOS; published by
Infocom, engine by **Westwood Associates**) — and a verification-gated **C99 recreation** of it.

> **Read this first.**
> - **(1) The documented reverse engineering** (`docs/`, `reko/`, `tools/`) is the specification.
> - **(2) The active recreation is [`btech-c/`](btech-c/README.md)** — a from-scratch C99 + SDL2
>   port grown outward from the main loop in rings, each gated by differential tests against the
>   original.
> - The older **Godot 4 / C# rebuild** (`BattleTechCHI/`) is **frozen** until the C loop is green;
>   its status notes are historical.
>
> Status labels below mean *verified*, *inferred*, or *unknown*. "Code written" is not "done".
> There is not yet a complete, end-to-end validated playable port.

---

## 1. Deliverables

**(1) The documented reverse engineering.** `reko/` decompilation, `docs/` specifications,
the Spice86 emulator hooks with BattleTech MCP tools, DOSBox-X live-analysis tooling, the
Unicorn benches, and the scripted-battle replay corpus. This is both a deliverable in its own
right and the specification for (2).

**(2) The C99 recreation (`btech-c/`).** It reads original data files (`.BLD`, `.MTP`, `CMP`/`ICN`
assets, `GAME*` saves) and re-implements engine behaviour as verified against the original. The
smaller historical Godot prototype in `BattleTechCHI/` was a parallel attempt; the C track is now
the active reconstruction because it mirrors the original Microsoft C 5.0 structure closely and
each slice can be diffed directly against original execution.

Dependency direction is fixed: **(2) can only be as faithful as (1) is complete and verified.**

---

## 2. Current state (2026-12-27)

### C99 recreation — [`btech-c/`](btech-c/README.md)

| Area / ring | State | Verification |
|---|---|---|
| Rings 0–3: main loop, timer/economy tick, tile decoders, EGA border/planar blit dispatch | ✅ done | `--selftest`; live vectors; world frame parity |
| Ring 4: BLD loader/decrypt + interpreter (28 opcode bodies) + all 47 F5 dispatch cases | ✅ done, wired into loop | 26-script replay pins; real-BLD building/service/cache scenarios; world entry F3b/F4 |
| Ring 5 / 5a / 5b: combat core + main-loop wiring + AI/full-loop integration | ✅ done | `combat_diff.py` 209/209; `ai_diff.py` 0 known-open; `full_loop_diff.py` strict 0/10; `round_ledger.py` 0/4; `live_shots_diff.py` 141/141 |
| Ring 5c: combat model v3 (target-class dispatch, armor→structure transfer + `0x1122` chain, crit hooks, Path A infantry records, kick tonnage/5) | ✅ accepted 2026-12-16 | corpus + selftests green |
| Ring 6: sound/music | 🟡 rudimentary SDL2 square-wave | original `WWOODBT.SIF` / `DS:0x5008` cue parser + `E4`/`19BF` hooks; title PC timing decoded exact (13.728 ms/event, 59.744 s); cue/Tandy timing approximate; `--mute` safe |

Current gates: clean `make` and CMake builds (0 warnings), `--selftest` **77 OK groups**
(data + no-data), ASan/UBSan/LSan clean, `combat_diff.py` 209/209, `ai_diff.py` 0 known-open,
`full_loop_diff.py` strict 0/10, `round_ledger.py` 0/4, `live_shots_diff.py` 141/141 (4
documented paper notes), `verify_fixture.py` and `verify_bld_tools.py` green. `replay_corpus.py
check` needs the Unicorn venv.

**Working today:** builds and runs the SDL2 320×200 shell; verified startup
(INFOCOM → title/music → prompts → O15 → MAP1), world rendering/panel/sprites/animation with
fresh-start/Right/PgDn and Citadel/Talk original-frame parity; interactive BLD scripts, world
entry, building services, missions, combat, action menus, settings, save/load menus, and
GAME1–6 save parsing/writing; ported real world NPC walk/arrival and blocking “Talk to others”
flow (`docs/world-map.md` §18), live-verified viewport visibility (`-0x73` cull bound +
`409A`/`40AA` alias descriptors `0x10E`/`0x112`), and the full blocking ComStar stock flow
(three-stock picker, typed quantity editor with Backspace/ESC, clamps/messages, live left-panel
credits and exit sync; `docs/economy.md`) and REPAIR/Mechit-Lube ammo purchase (party menu,
typed round quantity, carry/money/full/no-ammo/damaged waits; `docs/story/story-system.md`);
`--selftest` reports **77 OK groups** (data + no-data).
Fresh new game shows Jason on foot in the correct city/palace MAP1 frame with the live
`2FE8:0` palette fold (see [`btech-c/README.md`](btech-c/README.md) Latest correction and
[`docs/engine/viewport.md`](docs/engine/viewport.md) Fresh-start visual correction).

**Open items** are tracked in [`btech-c/README.md`](btech-c/README.md) (ring status + gates) and
[`docs/WIP.md`](docs/WIP.md) (live ledger with canonical links). Remaining headline areas:
full campaign end-to-end validation, residual delegated BLD/UI sub-bodies and endgame `135D:0004`
graphics/identities, non-EGA CGA/Tandy rendering paths, live-original captures beyond the current
world/Citadel/Talk matrix (including a natural full 24C2 walk frame sequence and per-map NPC schedule rows),
remaining save/other-map matrices, and exact sound timing/cue coverage.

### Frozen Godot prototype (`BattleTechCHI/`)

A Godot 4 / C# partial reimplementation exists but is frozen until the C loop is green. It was
never validated end-to-end against the original and still has documented gaps (e.g. approximated
combat/viewport logic, pre-converted assets). Use it as historical context only; do not treat its
behaviour as the spec.

---

## 3. What is genuinely RE'd (and where)

| Area | State | Canonical doc |
|---|---|---|
| BLD format, cipher, opcodes | 🟢 solid | [`docs/formats/bld-bytecode.md`](docs/formats/bld-bytecode.md) |
| Story text (all 26 BLD) | 🟢 extracted | [`docs/story/STORY_TEXT.txt`](docs/story/STORY_TEXT.txt) |
| Memory map (addresses, segments) | 🟢 solid | [`docs/formats/memory-map.md`](docs/formats/memory-map.md) |
| World map / local maps, water + deep-water block rule, NPC 24C2 walk/Talk + visibility | 🟢 solid (verified live/frames) | [`docs/world-map.md`](docs/world-map.md) |
| Combat model (to-hit, damage transfer, crits, Path A infantry, kick) | 🟢 corpus-backed core + loop integration; residual items in WIP | [`docs/combat-system.md`](docs/combat-system.md) |
| Economy / shops / stock / repair UIs | 🟡 mapped + implemented/tested; long-run questions open | [`docs/economy.md`](docs/economy.md), [`docs/story/story-system.md`](docs/story/story-system.md) |
| ANM animation format | 🟢 documented | [`docs/formats/anm-format.md`](docs/formats/anm-format.md) |
| Viewport / composition pipeline | 🟢 EGA core verified with full-frame parity; CGA/Tandy/residual micros open | [`docs/engine/viewport.md`](docs/engine/viewport.md) |
| Sound / music | 🟡 rudimentary SDL2 square-wave; title SIF PC timing exact (204B PIT0 0x0FFF, 4 ticks/byte = 13.728 ms/event, 59.744 s); cue/Tandy timing approximate | [`btech-c/PLAN.md`](btech-c/PLAN.md), [`docs/engine/main-loop.md`](docs/engine/main-loop.md) |
| Save container + Load/Save menus | 🟢 GAME1–6 byte-exact parse/write + unknown-byte preservation; wider live matrix open | [`docs/formats/file-formats.md`](docs/formats/file-formats.md), [`docs/WIP.md`](docs/WIP.md) |
| Map→BLD trigger mapping | 🟢 decoded | [`docs/formats/map-bld-triggers.md`](docs/formats/map-bld-triggers.md) |

---

## 4. Known unknowns / remaining work

1. **Complete the loop/engine closure.** BLD is wired and all 47 dispatch cases implemented; remaining
   work is the tracked WIP list: delegated UI sub-bodies, endgame `135D:0004` graphics/D118/3248
   identities, non-EGA/CGA-Tandy rendering paths, and other per-area residuals.
2. **End-to-end differential validation.** Combat/AI/full-loop/ledger/live-shot gates and BLD
   building scenarios are green; full campaign playthrough plus live captures for remaining areas
   (e.g. a natural full original 24C2 walk frame sequence, per-map NPC schedule rows, more selectors/combat UI) remain.
3. **Viewport model.** EGA core verified (4-plane pages A000/A400/A800/AC00; 245C/24D7 commit; 18EF
   composition; left panel 104 px / map 216 px; window/menu UI, scene clips, Talk frames and fresh
   visual parity green). Remaining: CGA/Tandy paths and listed micro-identities — see
   [`docs/engine/viewport.md`](docs/engine/viewport.md).
4. **Save format.** GAME1–6 byte-exact parse/write, unknown-byte preservation, and Load/Save menu
   wiring are implemented and tested; wider live save matrices / other-map cases remain per WIP.
5. **Sound/music.** SIF parsing, title PC timing (`204B` PIT0 0x0FFF / 4 ticks/byte = 13.728 ms/event,
   59.744 s), cue sequencer, `E4`/`19BF` hooks and SDL2 square-wave playback are implemented;
   Tandy SN76489 output, cue PIT timing and full cue coverage remain approximate/open.
6. **Stock market UI / economy.** Stock display/trading, number editor, shops, repair and hospital
   flows are implemented and real-BLD tested; remaining long-run economy questions are in
   [`docs/economy.md`](docs/economy.md).

---

## 5. Method & evidence rules

- **Golden rule — fixture-first evidence:** run `python3 tools/verify_fixture.py`.
  [`fixtures/unbtech_exe.json`](fixtures/unbtech_exe.json) pins `UNBTECH.exe`'s hash/size and
  byte slices/data tables (`UNBTECH.exe` is a locally unpacked working copy derived from the
  project's packaged `BTECH.EXE` — which carries the known one-byte quiz-bypass patch at
  `0x104DE` — not an original artifact; pristine 1988 original packed `BTECH.EXE` SHA-256
  `615c7535…`); file offset + bytes is primary truth, labels are derived aliases.
  Documents/wiki/memory are caches, not evidence — mark inferred/open until a fixture or live
  witness exists; never fit, decode or measure.
- For **behaviour**, the binary/emulator wins; documents are authoritative only for **intent**.
  Claims taken from documents or memory are re-verified against the binary before entering the
  recreation. Full policy: [`docs/SOURCES.md`](docs/SOURCES.md).
- Every ported slice is gated by a **verification artifact**: Unicorn original-byte benches,
  a scripted replay corpus, a byte/pixel diff, or a green differential run. A slice is accepted
  only with clean build warnings, green gates, and an independent perturbation check.
- Combat corpus: `tools/playtest/corpus/shots-v1.json` — 209 records (68 rule-level + 141 live
  shots). Divergence classes D1 (draw order/count), D2 (value), D3 (outcome with draws aligned)
  are surfaced, never fitted.
- Live analysis uses **Spice86** (primary: BattleTech MCP tools, scripted battles, `combat_diff`
  staging) and **DOSBox-X** (fast pristine-EXE oracle for targeted live probes, memory pokes, and
  breakpoints). Tooling lives in `tools/playtest/`, `tools/unicorn/`, `tools/dosbox/`.

---

## 6. Running & verifying

### C recreation (`btech-c/`)

```bash
cd btech-c
make                    # builds build/btech-c (strict C99 + SDL2, -Wall -Wextra)
./build/btech-c         # SDL2 window; ESC or window-close quits (or --frames N)
./build/btech-c --selftest                  # headless invariant/physics checks
./build/btech-c --dump-fb frame.ppm         # headless framebuffer dump
./build/btech-c --shot '<flat args>'        # combat rule shot (used by the corpus gate)
./build/btech-c --workdir /path/to/repo --selftest  # resolve original data files explicitly
```

Without original game files, file-dependent checks print `selftest: SKIP ...` and still exit 0;
in-code vectors still gate. Windows builds are supported via `CMakeLists.txt` (MSVC/vcpkg or
MinGW); see [`btech-c/README.md`](btech-c/README.md).

### Differential gates

```bash
# from repo root (stdlib)
python3 tools/playtest/combat_diff.py                 # 209/209 expected

# replay corpus check needs the Unicorn Python package (e.g. inside a venv)
python3 tools/playtest/replay_corpus.py check         # 209/209 expected
```

### Emulator + live tooling (Spice86)

```bash
fuser -k 20000/tcp 8086/tcp 2>/dev/null
: > /tmp/emu.log
dotnet build UNBATTLETECH.csproj
dotnet exec bin/Debug/net10.0/UNBATTLETECH.dll \
  --Exe "/path/to/UNBTECH.exe" --CDrive "/path/to/game/" \
  --HeadlessMode Minimal --McpHttpPort 8086 --NoGui
```

BattleTech MCP tools are served on port 8086. Story extraction / BLD tools live in `tools/bld/`;
asset extraction and comparison tools live in `tools/assets/` and `tools/analysis/`.

---

## 7. Repository layout

```
README.md              this overview
AGENTS.md              working instructions + current priorities
btech-c/               active C99 + SDL2 recreation (PLAN.md, README.md, src/)
docs/                  canonical RE documentation (index: docs/INDEX.md, ledger: docs/WIP.md)
  engine/              main loop, viewport, input/navigation, segments
  formats/             file formats, memory map, bytecode
  story/               story text + story system
  archive/godot-track/ archived historical Godot rebuild notes (docs/rebuild is a pointer)
reko/                  Reko decompiler output (C + asm) and gencode
tools/
  analysis/            binary/memory analysis helpers
  assets/              asset extractors/renderers
  bld/                 BLD decode/JSON round-trip/story extraction
  dosbox/              DOSBox-X MCP bridge/snap helpers
  playtest/            emulator replay, combat_diff, corpus, render capture/diff
  unicorn/             original-byte execution benches
  pack/                original EXE pack/unpack helpers
BattleTechCHI/         frozen Godot 4/C# prototype
BattleTechMcpTools/    Spice86 override supplier + BattleTech MCP tools
original/              original game files (gitignored, required to run loaders)
```

---

## 8. Disclaimer

This repository contains **no original game assets** (EXE, BLD, CMP, ICN, MTP, ANM, saves). Only
reverse-engineering analysis, documentation, tooling, and original source for a clean-room
reconstruction are included. The converted PNGs under `BattleTechCHI/Assets/` are development
renders; original assets stay in `original/` (gitignored) and are required to run the loaders
with real data.
