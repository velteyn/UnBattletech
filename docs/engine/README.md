# Westwood Engine Recovery Plan

> Strategy: recover the **shared Westwood engine** as a coherent, subsystem-ordered
> specification *first*, then treat BattleTech as data + game logic on top. This replaces
> the ad-hoc "clue-scattering" approach with an organic plan.

## Premise

BattleTech: The Crescent Hawk's Inception (1988) is a **Westwood Associates** game built on
the same in-house engine as **Mars Saga** (1988) and **Mines of Titan** (1989), and related
to the later Westwood titles (Eye of the Beholder, Kyrandia, Lands of Lore). Same-era
programmers: Louis Castle, Barry Green, Michael Goldberg.

Because the engine is shared, its subsystems (resource loader, renderer/viewport, input,
text, sound, timing) can be recovered once and cross-checked against sibling binaries — far
more reliable than reverse-engineering each game's quirks in isolation.

## Method

1. **Acquire sibling binaries** for cross-reference (DOS **Mars Saga**, **Mines of Titan**).
   Keep them local (not committed; same as `original/`).
2. **Fingerprint the engine**: match shared code by byte signatures, magic constants, table
   layouts, and call patterns (RLE/format routines, viewport/blit, text renderer, loader,
   input, sound driver). Produce a "shared vs game-specific" function map.
3. **Reverse in dependency order** (see subsystems below), validating each against Spice86
   execution traces + the MCP harness.
4. **Write an engine spec** under `docs/engine/`, with function maps, data structures and
   call graphs.
5. **Then** map BattleTech-specific content (story, combat, economy, maps) as a layer on the
   engine.

## Subsystems (dependency order)

| # | Subsystem | Key questions | Existing clues |
|---|-----------|---------------|----------------|
| A | **Memory model / startup** | PSP/segment layout; segment roles (resolved: UI/viewport `0x3858`, render/config `0x1DE9`, game state `0x2A0F`; selector table `DS:0x53A0`); protection screen; mode selection | `context.md` §1/§3; UNVERIFIED §6; `viewport.md` verified model |
| B | **Resource system** | `.CMP/.ICN/.MTP/.ANM/.BLD` formats + loader; the Westwood RLE; where files are opened/read | `formats/*` |
| C | **Rendering / viewport** | no viewport struct/push-pop (scattered `1DE9` globals + per-call rect `B78A..B79C`); 4-plane VRAM pages `A000/A400/A800/AC00`; commit `245C/24D7`; `tB764` modes; asset staging `0260`/`0086`; text direct `03F5→00D5→2251` | [`viewport.md`](viewport.md); UNVERIFIED §7 |
| D | **Input** | keyboard/mouse, menu/cursor loop, action dispatch | `tools/spice86-mcp.md` |
| E | **Text** | font, renderer, word-wrap, markers | `formats/bld-bytecode.md` |
| F | **Sound / music** | driver + format | WONT_DO (modern replacement) |
| G | **Timing / animation** | frame counter, ANM page swap, economy tick | `context.md` §7 |
| H | **Script / event system** | BLD bytecode + `fn1CD3` dispatch (game-specific layer on engine hooks) | `formats/bld-bytecode.md`, `story/story-system.md` |

## Deliverables

- `docs/engine/README.md` — this plan + architecture overview.
- `docs/engine/viewport.md` — viewport & rendering workflow (subsystem C).
- Combat encounter flow (runtime-observed) → [`../combat-system.md`](../combat-system.md) §22.
- `docs/engine/input-navigation.md` — movement keys, building entry, trigger-spot quirk.
- `docs/engine/fingerprint-mines-of-titan.md` — cross-binary fingerprint + shared-function map.
- `docs/engine/memory-model.md` — segment layout, DS/ES roles, startup/protection flow.
- `docs/engine/resources.md` — file formats + loader (shared engine routines).
- `docs/engine/viewport.md` — **the viewport workflow** (priority).
- `docs/engine/renderer.md`, `input.md`, `text.md`, `sound.md`.
- A **function-map index** (`segment:offset` → engine role → shared/game-specific).
- Cross-game fingerprint notes (which functions are shared with Mars Saga / Mines of Titan).

## Immediate first steps

1. **Resolve the memory model (subsystem A)** — the ES-vs-DS game-state segment
   (UNVERIFIED §6). Every subsystem depends on knowing where the engine keeps state, and it
   currently blocks state-driven playtesting.
2. **Recover the viewport workflow (subsystem C)** — trace `fn207F_24D7` callers and the
   seg-`0x246C` rendering-config struct; determine whether a canonical viewport
   struct/set-clip exists.
3. Acquire Mars Saga / Mines of Titan and begin fingerprinting.

**Progress (2026-09-27)**:
- Mines of Titan (`TITAN.EXE`, authentic DOS) acquired and stashed under `original/siblings/`
  (gitignored). Fingerprint + shared-function map in
  [`fingerprint-mines-of-titan.md`](fingerprint-mines-of-titan.md): **25 shared engine functions**,
  concentrated in the graphics/text core (segments `207F`, `1E56`, `1F3D`).

**Progress (2026-12-17 — viewport / inner-engine uncover pass 1):**
- Runtime segment map pinned live (`0x3858` UI/viewport, `0x1DE9` render/config,
  `0x2A0F` game state; selector table `DS:0x53A0` = `3858/1DE9/2A0F/2A0F/3858`,
  boot `5408=3858`, `540A/540C=2A0F`). `w4FBA` is `0x3858:0x4FBA`, not
  `0x569E:0x00FD`; `w4FBC` is read only in `1F3D:049D`'s CGA decode tail.
- VRAM model proven by live plane-select dump (4 planes at every aperture
  offset; recombination matches 320×200 screenshot 64000/64000): pages `A000`
  visible, `A400` 256×16×16 4-bpp tile atlas, `A800` staged image, `AC00`
  4-plane map composition; `B800` CGA-only. Left panel = 13 bytes (104 px),
  map region cols 13..39 (27 bytes, 216 px); `0x50` is only the CGA decode width.
- Renderer state = scattered `1DE9` (Reko `246C`) globals: `B764` mode (live 2),
  `B78A..B79C` blitter rect context, staging `244B`, font `A661`; **no**
  canonical viewport struct / push-pop / `fn207F_1B80`. `24D7` mode 2 uses
  GC `0x0105` = write mode 1 (4-plane latch copy); `18EF` sets GC `0x0205`
  write mode 2 + bit mask 0; text `1E56:03F5→1F3D:00D5→2251` writes direct to
  `A000`. Full detail: [`viewport.md`](viewport.md).
- FASA is only a trademark string; shared Westwood core = planar graphics/text
  primitives in `207F`/`1E56`/`1F3D` (fingerprint doc updated: not mode-13h-only,
  runtime mapping `file - 0x1C30`).
- Live world-map proof: `w014A=1`, AC00 cols 13..39 == A000 cols 13..39 across all
  4 planes (21600/21600 bytes); `w014A` is the main-loop world-render gate (nonzero
  renders map, zero runs BLD/text), not a suspend flag. Adapter matrix keys 1/3/4 →
  `w4FBA=tB764=0/2/3` with BIOS modes 0x04/0x0D/0x13; key 2 (Tandy) MCP dropped.
- **Mars Saga (1988) DOS is not available**: the archive.org `msdos_Mars_Saga_1988` item is
  mislabeled (contains Mines of Titan), and the `MarsSaga_449` ISO is a DOSBox bundle that also
  only ships Mines of Titan. Genuine Mars Saga is **C64 / Apple II** (6502) — not byte-fingerprintable
  against x86. So Mines of Titan is our only x86 sibling.
- **Shared scope**: loader / RLE / input are **not** shared (Mines of Titan packs resources into
  `DISK*.DAT`). The reusable engine surface is rendering + text + drawing primitives.

> Until A and C are settled, further content-level spelunking (story/combat tuning) risks
> building on an unverified foundation.
