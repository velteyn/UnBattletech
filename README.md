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
| Rings 0–3: main loop, timer/economy tick, tile decoders, EGA border/planar blit dispatch | ✅ done | `--selftest` green incl. live vectors |
| Ring 4: BLD loader/decrypt + interpreter (28 opcode bodies) | ✅ done (library only) | 26-script replay + `--selftest` |
| Ring 5 / 5a / 5b: combat core + main-loop wiring | ✅ done | `combat_diff.py` 209/209 |
| Ring 5c: combat model v3 (target-class dispatch, armor→structure transfer + `0x1122` chain, crit hooks, Path A infantry records, kick tonnage/5) | ✅ accepted 2026-12-16 | `--selftest` 10 OK; `combat_diff` 209/209; `replay_corpus` 209/209 |
| Ring 6: sound | ⬜ open | — |

Acceptance gates recorded for Ring 5c (2026-12-16): clean `make clean && make` (0 warnings),
`./build/btech-c --selftest` (10 OK), `python3 tools/playtest/combat_diff.py` 209/209, and
`replay_corpus.py check` 209/209 (Unicorn venv). Re-checked 2026-12-17: build, `--selftest`, and
`combat_diff` are green; `replay_corpus.py check` needs the Unicorn venv.

**Working today:** builds and runs the SDL2 320×200 shell; runs the verified startup
(INFOCOM → title/music → prompts → O15 → MAP1) and main-loop phases; replays the verified
209-record combat corpus; implements the BLD interpreter library; `--selftest` now reports
**74 OK groups** (data + no-data). **Fresh-start fix + page-transition tables + direction-label consumer + emulated visual parity (2026-12-27):** fresh new game shows
Jason on foot in the correct city/palace MAP1 frame with the live 2FE8:0 palette fold
(see [`btech-c/README.md`](btech-c/README.md) Latest correction and
[`docs/engine/viewport.md`](docs/engine/viewport.md) Fresh-start visual correction).
  **Citadel Talk to others (2026-12-27f, 74 OK):** interactive blocking Nobody/NPC-list/
  dialogue flow matches four live EGA original frames byte-identical 64000/64000 and the
  real world NPC walk uses the ported `1631:0006` pathfinding (`docs/world-map.md` §18,
  `fixtures/runtime/citadel_talk_visual_v1.json`).

**Open items** are tracked in [`btech-c/README.md`](btech-c/README.md) (ring status + gates) and
[`docs/WIP.md`](docs/WIP.md) (live ledger with canonical links). Headline blockers: the Ring 4 BLD
library is not yet wired into the interactive loop, the Ring 5c detail items (AI plan producer
ported as Ring 5d-a; autonomous executor wiring, sequencing micro-items, `round_count` semantics,
crit presentation, unverified struct offsets), end-to-end validation, and Ring 6 sound.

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
| World map / local maps, water + deep-water block rule | 🟢 solid (verified live) | [`docs/world-map.md`](docs/world-map.md) |
| Combat model (to-hit, damage transfer, crits, Path A infantry, kick) | 🟡 ~90%, corpus-backed | [`docs/combat-system.md`](docs/combat-system.md) |
| Economy / shops / stock | 🟡 partially mapped; stock UI open | [`docs/economy.md`](docs/economy.md), [`docs/story/story-system.md`](docs/story/story-system.md) |
| ANM animation format | 🟢 documented | [`docs/formats/anm-format.md`](docs/formats/anm-format.md) |
| Viewport / composition pipeline | 🔴 incomplete | [`docs/engine/viewport.md`](docs/engine/viewport.md) |
| Sound / music | 🔴 0% | — |
| Map→BLD trigger mapping | 🟢 decoded | [`docs/formats/map-bld-triggers.md`](docs/formats/map-bld-triggers.md) |

---

## 4. Known unknowns / remaining work

1. **Finish the C loop.** Wire the verified BLD interpreter into the full loop, then close the
   Ring 5c open items listed above (AI executor wiring, sequencing micro-items, crit presentation
   side effects, pass-counter semantics).
2. **End-to-end differential validation.** Scripted scenarios across loop + BLD + combat +
   economy/shops + saves are the remaining keystone before claiming a faithful port.
3. **Viewport model.** Core verified 2026-12-17 (no viewport struct/push-pop; 4-plane pages A000/A400/A800/AC00; 245C/24D7 commit; 18EF composition; text direct A000; left panel 104 px / map 216 px; window/menu UI and stats View A/B closed). Remaining: object-layer paint micros, live-only combat message placements, exact `2B87` colour combine — see [`docs/engine/viewport.md`](docs/engine/viewport.md).
4. **Save format round-trip.** Load→save→byte-compare against real `GAME*` saves is still open.
5. **Sound/music format.** Undecoded; Ring 6 is last in priority.
6. **Stock market UI** and remaining shop/finance details (`docs/economy.md`).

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
  rebuild/             historical Godot rebuild notes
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
