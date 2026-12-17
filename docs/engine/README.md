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
| A | **Memory model / startup** | PSP/segment layout; segment roles (`0x3858` UI/viewport, `0x1DE9` render/config, `0x2A0F` game state; selector `DS:0x53A0`); **MS C startup `207F:2D82–2E3B`, alloca `2FDC` (`__chkstk`), heap `38FD/3874/38E2/3A5E/3ACC`, stdio `33D0/3580/366A`/`3BDC` kbhit; no EMS/XMS/INT33**; protection screen; mode selection | `engine-map` audit 2026-12-17; `docs/tools/reko-vs-ghidra.md` |
| B | **Resource system** | `.CMP/.ICN/.MTP/.ANM/.BLD` formats + loader (`1F3D:063B/0814`, `049D` fmt dispatch, `22F8` row-major / `2368` column-major RLE, `23EC` ANM XOR-delta); file I/O = MS C stdio `207F:33D0/3580/366A`; BLD decrypt `0FDC:1D30` | `formats/*`; `viewport.md`; engine-map audit |
| C | **Rendering / viewport** | no viewport struct/push-pop (scattered `1DE9` globals + per-call rect `B78A..B79C`); 4-plane VRAM pages `A000/A400/A800/AC00`; commit `245C/24D7`; `tB764` modes; asset staging `0260`/`0086`; text direct `03F5→00D5→2251` | [`viewport.md`](viewport.md); UNVERIFIED §7 |
| D | **Input** | **keyboard only (no mouse/INT33 code)**; `207F:0B8A` INT16 key read + extended-key negate, `1F3D:0259` ring buffer `[56F4]:39F8`/tick waits/`3BDC` kbhit, `1E56:0D1D` normalize, `0800:218F` cursor dispatch, `1543:0CDE` numeric input; menu/cursor loop | `input-navigation.md`; engine-map audit |
| E | **Text** | font, renderer, word-wrap, markers | `formats/bld-bytecode.md` |
| F | **Sound / music** | **PC-speaker sequencer `1FC5:0002`** (reads table DS:0x5008, bound DS:0x5006), speaker bit-bang helpers `207F:001C/0030/0051/0067/007D/00A9`, `204B` IRQ0/INT8 PWM player, wrapper `0800:19BF` gated `[015C]`; data format WONT_DO | engine-map audit; `memory-map.md` |
| G | **Timing / animation** | retrace wait `1F3D:0006` → `207F:0B40` (in 3DA bit3), status `0B26`, EGA attr write `022A`, palette loader `1F3D:0525`, tile anim `0800:240B`/`w5800`, NPC anim `24C2`, ANM decode `207F:23EC`; game timers main-loop | `main-loop.md`; `viewport.md`; engine-map audit |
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
- **Shared scope (corrected 2026-12-17)**: the 25 shared functions mix the **MS C 5.x
  runtime** (alloca/stdio/heap/32-bit shift/kbhit/retrace) with Westwood planar renderer/text
  code (`0313`, format-02 RLE `2368`, `01D7`/`022A`, `1E56` window/text); full loader/input
  are not shared (Mines of Titan packs resources into `DISK*.DAT`).
- **Window/menu UI engine (pass 8, 2026-12-17):** `1E56` descriptor table
  `[56DE]=0x29D8` (16-byte window/menu records; live table captured), `0281/0388/0004/01E7/
  03F5/07CB/0A3B/0AE5/0B5E/0D1D`, `1543:0CDE` numeric editor; SPACE menu is 7 rows fresh and
  **8 rows with party (Allocate inserted; Load always present)**.
- **Engine-map pass 4 (2026-12-17):** full non-game function map established: MS C startup
  `207F:2D82–2E3B`, argv parser `207F:3000`, stdio `33D0/3580/366A/…`, heap `38FD/3874/38E2/3A5E/3ACC`,
  32-bit math `3EC4`/`3D6C`, retrace `0B40`, key `0B8A`, sound `1FC5:0002`/`204B`; **no EMS/XMS/mouse**;
  `1F3D:0FEE` does not exist (it is `207F:0FEE` DAC palette loader); `1F3D:0525` is a
  per-adapter 16-colour palette loader (EGA `022A` / Tandy `2B45` / MCGA `207F:0FEE`),
  not an animation tick; `135D` has 13 ordinary functions and **no** `DISP/LOAD/INIT/CLEAR`
  dispatch table; `fn1F6F`/segment 1F6F has no code in Reko (real coordinate primitives are
  `207F:0971`, `1314`, `1DF8`). Input layer split: `0B8A` negates extended keys, `0259`
  buffers/ticks, `0800:218F` dispatches.

> Core A–H engine map is now substantially settled (pass 4); object/marker layer
> (`183B:27C9`, `0800:2A93`, `1F3D:070A` descriptors), stats/status View A/B layout
> (U1), window/menu UI engine (`1E56` pass 8), and combat UI/message pipeline
> (`183B:1774/193B/28DB/2B87`, `1465/0FAE` gates, pass 9) are verified. The old
> "12×24 combat fog grids" were a misread of the per-unit path-step array `40B4`.
> Remaining opens: live-only message placements, exact `2B87` colour combine, and the full
> shared-function/Westwood core spec. `32C6` closed 2026-12-17: it is a 24-slot ×0x30
> order/action queue whose entry-0 byte0 is the movement mode (stationary `FF`/Walk0/Run1/
> Jump2) used for attacker TN `+1` and movement heat; `0x2D1A` is the target-movement TN
> table, not terrain. Further content work can rely on the verified model in
> `viewport.md`/`main-loop.md`.
