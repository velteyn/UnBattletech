# Engine: Main Game Loop (`fn0800_0000`)

> Canonical reference for the loop itself. Subsystem details live in their own
> docs: rendering → [`viewport.md`](viewport.md), BLD/scripts → story + `bld-bytecode.md`,
> combat → [`combat-system.md`](../combat-system.md), economy → `economy.md`,
> input → `input-navigation.md`. This page describes the loop's *shape* — what runs
> when, and what each phase is verified to do live.

## The loop

The core loop runs continuously while `w0152` (offset `0x0152`) is zero. Phase order:
**Input → Key Dispatch → Timer → Economy → Animation+Render+Border → BLD**.

```
fn0800_0000(wArg04):
    fn207F_2FDC(0x30)         // alloca/stack probe (__chkstk); reserves frame
    fn0800_48B7(0x0F, 0)      // play_anm(15, 0): ANM player + scene staging (entry draws 207F:0BC0)
    while (w0152 == 0):
        // PHASE 1: INPUT
        if (fn1F3D_002F() == 0): fn1F3D_0006(1); continue;   // timer decrement, no key
        else: fn1F3D_0259()                                   // read scancode → wLoc28
        // PHASE 2: KEY DISPATCH
        fn0800_2A2B(); fn1E56_0D1D(scancode); fn1E56_0281(4)
        for (i=0; i<0x015A; i++):
            if (key != 0x20): fn0800_218F(key)   // arrows/char → scroll + cursor
            fn0800_051B()                        // unit/map processing, tile render
            if (wD55C != 0) break
        fn0800_231D(key)
        if (key == 0x20): fn0800_2C50()          // Space → action menu
        // visibility/order update (bD33D/bD346 guarded; 40B4 is path steps, not fog)
        // PHASE 3: TIMER
        Decrement bD335, bD343/44/45, bD329, bD320/21/22, bD323 (economy, 3-day cycle)
        // PHASE 4: ECONOMY  (when bD323 wraps 0→0xFF)
        if (bD310 == 0): fn0800_29F5(); fn1631_1FDF()   // +15 credits display
        //   + format 3 stock tickers (owned → actual value, else default 110)
        // PHASE 5: ANIMATION + RENDER + BORDER
        fn0800_240B()                            // tile animation page swap (w5800 0→1→2)
        if (0x57FE wraps): fn0800_24C2()         // NPC animation frame (8 slots)
        if (w014A != 0):
            fn207F_1314(tA44D, tA44B); fn207F_18EF()   // 13 rows × 13 tiles + half-width side byte
            fn1F3D_06C3()                              // border (adapter dispatch)
        // PHASE 6: BLD/BUILDING
        if (w014A == 0 || w01A8 != 0):
            fn1CD3_17C6(); fn1E56_03F5(text_id, ds); fn1F3D_0259(); fn1E56_0388()
            fn0800_1A13(1); if (continue) fn0800_4DC7(); else w0152 = 1
```

**C startup platform policy (decided 2026-12-22, binding for the C port):** skip the 1988
boot hardware/disk questions — no adapter prompt (fix EGA/VGA 320×200 16-color, `w4FBA=2`),
no floppy/HDD/disk-drive prompt or disk-swap messages; read assets directly from the
project/data directory. Preserve the original sequence from the title screen onward:
(1) title/copyright screen with PC-speaker music; (2) key press → top-left viewport
animation (door opening to the fist/lance emblem); (3) `Is this your first time playing
BattleTech?`; (4) No → `Do you want to load an old game?` → Load menu / New Game;
(5) New Game → exact MAP1 start at Training Center phase `0x0C45/0x0C019`. The current
slice-1A startup jumps straight to step 5; the title/presentation + first-time/load slice
will restore steps 1–4 ahead of it.

**`48B7(0x0F)` at 0000 entry (2026-12-22 audit):** plays `O15.ANM` and consumes exactly
one raw RNG draw (`43` from map-load state `54 C0 A8` → `AA 81 50`); presentation HARNESS.
Normal new-game seed is image default `04 03 02` (attract demo reseeds `25 13 90`).

**Death prompt/restart C subset (L-AI-3b1 `41e85fc`):** `loop_death_prompt` (gate
`w014A==0 || menu_sel[0x11]!=0`, callback HARNESS UI, Yes->restart, No->w0152=1) and
`loop_restart_new_game` (`0800:4DC7` vector + 8 raw RNG draws) in loop.c/.h; not wired into
`loop_run` yet, but the slice-1A `loop_new_game()` startup path calls it (with 50C8 dither,
`2DA8(4,1)` MAP1 runtime and `48B7(0x0F)`, 273 draws total; see combat-system.md §20.3f).
Default no-arg SDL startup starts this new game; `phase_render` remains heartbeat (map not
yet drawn).

## What each phase is verified to do (live, 2026-12)

- **Input/dispatch:** arrows reach `fn0800_218F` (cursor move + scroll repaint via `18EF` tile path; cursor label appends to the left panel per press). Space opens the action menu (`0800:2C50`); Enter closes it and repaints. Scancodes: Up `0x48`, Down `0x50`, Left `0x4B`, Right `0x4D`, Space `0x20`, Enter `0x0D`.
- **Render (Phase 5):** on EGA/VGA (`w4FBA==2`, constant boot adapter index — NOT a
  screen mode) the per-frame `06C3` call takes the `245C` commit branch every frame
  (`245C(0,AC00,0,A000,0x0D,0,0x1B,200)` → `24D7` copies the 27-byte right strip,
  cols 13..39, from the 4-plane `AC00` composition page to visible `A000`). Tile grid
  work (`18EF→1AA8/1ACE/1AF4` → `1C83/1BDF/1B71`) composes 16×16 tiles from atlas
  `A400` into all four planes of `AC00` on cursor/scroll; `1CB8` border writes go to
  `B800` and are invisible in EGA mode. Live plane-select dump (2026-12-17)
  reconstructs the 320×200 screenshot exactly (64000/64000). Per-frame status of
  `18EF` itself (vs event-driven on cursor/scroll) is open; `28EB`/`1E37`/`1DA8`/`0377`
  stay silent on arrows in adapter-2 mode.
- **Render gate (`w014A`, UI segment `0x3858`):** Phase 5 world-map render runs
  when `w014A != 0` (verified live 2026-12-17 on the world map: `w014A=1` while
  `18EF`/`06C3`→`245C`→`24D7` commit runs; AC00 cols 13..39 == A000 cols 13..39 for
  all 4 planes, 21600/21600 bytes identical). Phase 6 BLD/text runs when
  `w014A == 0 || w01A8 != 0`. `0800:5094` writes `w014A=1` at new-game/map init;
  indoor/removal paths clear it to 0 (`1CD3:139A`, `1AE8:1BD7`, `1631:1A9F`). All
  main-loop tests are zero/nonzero — no branch on value 2 exists in `0800`. The
  earlier note "`w014A=1` suspends refresh / `w014A=2` suspends all" is contradicted
  by live map state and code; frozen frames are typically the BIOS key-wait
  (`tools/spice86-mcp.md` §).
- **w4FBA is constant** (boot adapter index 0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA; only
  boot-chain writes). Dynamic screen changes use `w4FBC` (read only in `1F3D:049D`'s
  CGA decode tail; meaning open), `tB764` render mode, and direct painter/commit calls;
  there is no general viewport struct or push/pop.

## Subsystem map (who hangs where)

| Loop point | Subsystem | Canonical doc |
|------------|-----------|---------------|
| Key dispatch, arrows, SPACE menu | input | `input-navigation.md` |
| Timer/economy tick, stock tickers | economy | `economy.md` |
| Ph5 tile grid, borders, blitters, strip/sheet assets | rendering/viewport | `viewport.md` |
| Ph6 BLD text/opcodes/dispatch | scripts/buildings | `bld-bytecode.md`, story docs |
| Combat entry (`0x2D`), phases, damage | combat | `combat-system.md` |
| ANM playback, left-panel graphics | animation | `viewport.md` (135D), `anm-format.md` |

## Open (loop-level)

- `18EF` runs without input (exec-bp trip, zero input, <8 s — per-spin or timer-driven, not key-gated).
- `1AA8`-family painters and `1C83` run per spin too (zero-input trips; `ES=0xAC00` consistent); per-tile `1C83` call count unknown (no trip counter). **Resolved 2026-12-17:** `18EF` programs `GC[5]=0x02` + `GC[8]=0x00`, painters read the 4-plane tile atlas `A400` and copy via latches into all four AC00 planes (live plane-select dump confirms all planes populated).
- Composer `2A93` table population (combat suspected — E4 staging).
- Color planes beyond the committed strip; stacked cursor labels (original or missing-clear bug?).
- Closed: `2A93` runs per spin into an empty 64-slot table on peaceful maps; commit = `24D7` row loop, per-frame via `06C3→245C`, 4-plane latch copy `AC00→A000` cols 13–39 (earlier 5400/5400 compared only the selected read plane; full-plane dump 2026-12-17 confirms 4 planes).

See `viewport.md` "Minimal world-map render slice plan (audit 2026-12-19; corrected anchors)" and the appended deep audit (A400=BTTLTECH.ICN, block grids, capture plan) for C world-render gaps and W0-W3 slices; the block-grid derivation audit (dither table 1DE9:9FB..AFA RNG-filled by 0800:50C8, capture-first W3a required) is appended there.
