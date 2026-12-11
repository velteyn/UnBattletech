# BattleTech CHI — C recreation (`btech-c/`)

A from-scratch C99 + SDL2 recreation of BattleTech: The Crescent Hawk's Inception
(1988), built the way the original authors built it: **main loop first, then grow
outward in a spiral**. The original is Microsoft C 5.0 (detected by Reko), so C is
the nearest possible vehicle — decompiled routines transliterate almost directly,
and `stdint.h` reproduces the original's 16-bit arithmetic exactly.

Canonical spec: [`docs/engine/main-loop.md`](../docs/engine/main-loop.md).
Address mapping: runtime `file - 0x1C30` = live linear; resolve by byte signature.

## The spiral (each ring gated by T3 differential vs the emulator)

- [x] **Ring 0 — main loop + video + input (this scaffold).** `main.c` runs the
      6-phase loop with stub phases; SDL2 window shows the live 320×200
      framebuffer; `--dump-fb` writes it as PPM for headless verification.
- [ ] Ring 1 — timer + economy tick (`phase_timer`, `phase_economy` real logic).
- [ ] Ring 2 — tile composition (`18EF` path into an `AC00`-style buffer).
- [ ] Ring 3 — border strip (`06C3` dispatch; adapter-specific per `w4FBA`).
- [ ] Ring 4 — BLD interpreter core (`0FDC_01C0` + `1CD3` dispatch table).
- [ ] Ring 5 — combat (`19EF`/`1000` systems, driven by `corpus/shots-v1.json`).
- [ ] Ring 6 — sound (trivial beeps last, per project policy).

## Build & run

```bash
make            # builds build/btech-c (cc -std=c99 -Wall; needs SDL2 dev)
./build/btech-c # runs; ESC or window-close quits (or --frames N)
./build/btech-c --dump-fb frame.ppm   # headless: run N frames, dump framebuffer
make run        # xvfb-run equivalent for headless hosts (uses SDL dummy if needed)
./build/btech-c --selftest  # no window: executes main-loop phases, checks invariants
```

Key bindings mirror the original scancodes (`docs/engine/input-navigation.md`):
arrows move the cursor, SPACE opens the action menu, ENTER confirms, ESC quits.

## Naming convention (binding for all rings)

C identifiers are **meaningful snake_case names** — never raw decompiler labels.
Every ported function carries a two-line header comment:

```c
/* Synthetic one-line summary of what it does.
 * Original: fnXXXX_YYYY [(SEG:OFF, ...)] [, file 0x... if pinned live]. */
```

- Line 1 (*synthetic*) says what the function does in game terms.
- Line 2 (*provenance*) gives the exact original label(s) so anyone can jump
  from the port back to Reko (`reko/segments/`), r2 (`file - 0x3400`), or the
  live address (`file - 0x1C30`) and verify the transliteration.
- State fields cite original DS offsets; constants cite observed values.
- Harness-only helpers (`render_save_ppm`, `--selftest`, `--dump-fb`) are marked
  `HARNESS` — they exist for verification, not as ported behavior.

## Layout

- `src/main.c` — entry point, arg parsing, the loop driver.
- `src/loop.h`, `src/loop.c` — `fn0800_0000` mirror: 6 phase functions.
- `src/types.h` — `u8/u16/...` aliases, EGA palette, screen dims, key codes.
- `src/state.h` — global game state (`w0152`, cursor, credits, `w4FBA` adapter const, `w4FBC`, `tB764`, `w014A`).
- `src/platform.h`, `src/platform.c` — SDL2 video/input/timer behind a thin interface (the only non-portable code).
- `src/render.h`, `src/render.c` — 320×200 chunky framebuffer + present + PPM dump.
