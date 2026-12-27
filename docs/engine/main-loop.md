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
        [bp-0x12] = 0                                         // activity flag each iteration
        if (fn1F3D_002F() == 0):                              // no key and [3938]==0
            fn1F3D_0006(1)                                    // one vertical retrace (207F:0B40)
            if (--[bp-0x1A] >= 0) continue                    // JNS 020A: skip phases 2-6
            [bp-0x12] = 1                                     // idle counter expired -> active spin
        else:
            [bp-0x12] = 1                                     // key/[3938] forces active spin
            fn1F3D_0259()                                     // read scancode → wLoc28
        // PHASE 2: KEY DISPATCH
        fn0800_2A2B(); fn1E56_0D1D(scancode); fn1E56_0281(4)
        for (i=0; i<0x015A; i++):
            if (key != 0x20): fn0800_218F(key)   // arrows/char → scroll + cursor
            fn0800_051B()                        // unit/map processing, tile render
            if (wD55C != 0) break
        fn0800_231D(key)
        if (key == 0x20): fn0800_2C50()          // Space → action menu
        // visibility/order update (bD33D/bD346 guarded; 40B4 is path steps, not fog)
        // ENCOUNTER ROLL (0800:0287..02B5, M3.1 b74b749/5ff15cd): one unconditional RNG draw
        // (207F:0BC0); accept iff (RNG & (s16)D330)==0 && D310!=0 && D346==0 -> 183B:000A
        // (D310 = D30C[4] invasion flag, only writer 0FDC:0629 mission grading when 3772 armed;
        //  pristine D310=0 -> no random encounters until invasion; D335 decremented but untested)
        // PHASE 3: TIMER
        Decrement bD335, bD343/44/45, bD329, bD320/21/22, bD323 (economy, 3-day cycle)
        // PHASE 4: ECONOMY  (when bD323 wraps 0→0xFF)
        if (bD310 == 0): fn0800_29F5(); fn1631_1FDF()   // +15 credits display
        //   + format 3 stock tickers (owned → actual value, else default 110)
        // PHASE 5: ANIMATION + RENDER + BORDER (only on active spins)
        [bp-0x1A] = 0x0A                         // l0800_044A reload idle counter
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

**Building entry scene clip and prompt windows (verified 2026-12-27e):** the world
trigger prompt `0800:1C12:1E02` calls `1CD3:17C6` (select window 7 `(14,10,25x5)`, clear,
9-patch frame 0), prints `DS:0x430` + building name + `DS:0x444`, then `0800:1A13(1)`; it
never clears the left panel or world map. On Yes, `0FDC:0008` loads the BLD and, when
`DS:0x141A[bld_index] != 0`, calls `0800:48B7(scene,1)` (one raw RNG draw; CITADEL index 1 →
O17 `O17.ANM` frame 0 at window 4 `(8,8)`) **before** `0FDC:01C0`; the script's window-6
clear repaints only the right side. Outer epilogue `0FDC:015D` clears window 4 after FF.
`135D:0004` is only the ENTRANCE arg `0x14`/D342 endgame room reveal, not ordinary interiors.
See [`viewport.md`](viewport.md) "Building entry — scene clip, prompt and BLD window text".
**C startup platform policy (decided 2026-12-22, binding for the C port):** skip the 1988
boot hardware/disk questions — no adapter prompt (fix EGA/VGA 320×200 16-color, `w4FBA=2`),
no floppy/HDD/disk-drive prompt or disk-swap messages; read assets directly from the
project/data directory. Preserve the original title/presentation sequence (below). **The
real original order differs from the remembered “key → door animation → first-time
prompt”:** the door animation `O15.ANM` is played by `0800:0000` entry (`0800:0023` →
`0800:48B7(0x0F)`) *after* the first-time/load prompt answers resolve, not before it.

**Boot/title → prompt → door sequence (2026-12-22 boot/title audit, byte-verified):**
after the skipped adapter/drive prompts, `0D27` runs:
1. `INFOCOM.CMP` static screen (`0D27:0144`): load `DS:0CA2` → `063B`/`049D` → `207F:0260`
   → `0086` full-screen; timed **700 retraces (~10 s)**, key-skippable (`1F3D:002F`); **no
   music**.
2. `BTTITLE.CMP` (`0D27:0211`/`0800:46A7`) full-screen, no wait; then `BTBORDER.CMP`
   (`0D27:0278`, 8×8 cells), `TINYLAND.CMP` (`0D27:02FA`, 0x42 cells), `MECHSHAP.CMP`
   (`0D27:0334`, 27 static sprite descriptors), then `0800:50C8` → `0800:320B` loads
   `ANIMATE.ICN` (map-tile animation source) and `0800:4621` loads `BTTLTECH.ICN` as the
   A400 atlas; `50D8` fills the 256-byte dither with 256 raw RNG draws from the EXE seed
   `04 03 02`.
3. `0800:476D`: open `DS:0AB3` = **`WWOODBT.SIF`** (4352 B PC-speaker music sequence; not a
   title animation), install `204B:0048`, start PC/Tandy player `204B:0306/02E4`; wait for
   **key or music end** (`1F3D:002F` or `204B:033C`), then stop (`02E4/0306(0)` + `204B:0091`).
   **PC music timing decoded 2026-12-27h (fixed 13.728 ms/event, 59.744 s total):**
   `204B:0048` (file base `0x1B8B0`) hooks `INT8` to `204B:0020` and reprograms PIT
   channel 0 to divisor `0x0FFF` (1193182/4095 = **291.375 Hz**, **3432 µs/tick**).
   `204B:0020` calls far `[cs:0016]` every timer tick (the old BIOS handler is chained
   only on the separate `[cs:000E]`/`[cs:0010]=0x10` counter). `204B:0306(1, off=244B,
   seg=246C, reload=4)` calls `204B:0233` (stores stream `246C:244B`, `[cs:020A]=4`,
   `[cs:0209]=1`) and sets `[cs:0016]=0x0298`. `204B:0298` decrements `[cs:0209]`; on
   zero it reloads `4` and reads one byte: a zero byte escapes and reads the next byte
   (`00 00` = end), bit7 set = **rest** (programs PIT ch2 divisor `0x000E`, ~85 kHz
   inaudible), bit7 clear = **note** (`octave=byte/12`, `semitone=byte%12`; base word
   table `204B:0121` = `{4186,4435,4699,4978,5274,5588,5920,6272,6645,7040,7459,7902}`;
   `204B:0139` computes PIT divisor `(1193182/base) << (8-octave)` and `204B:00B2`
   writes it to `0x42`). One byte therefore lasts `4 * 4095/1193182 =
   **13.727998 ms**` (~72.845 events/s) → **4352 bytes = 59.744 s**, not the old
   219.7 ms/956 s misread (which used default 18.2 Hz PIT0). Speaker gate `0x61` bits
   0/1 are enabled in `204B:00BD`; stream end calls `204B:0179` (speaker off, pointer
   `0x0186` no-op retf), which `204B:033C` reports as music end; `204B:0091` restores
   INT8 and PIT0 divisor `0xFFFF`. Tandy path `204B:02E4/024F` reads 4 bytes per event
   with reload `0x14` (20 ticks): 1088 events × 20 ticks ≈ 74.67 s (SN76489 port `0xC0`
   output not ported; HARNESS). **Audio policy (decided 2026-12-22):** C
   plays it through a rudimentary SDL2 square-wave player parsing the original
   `WWOODBT.SIF` stream (`204B:0298` PC tick path; title PC tone timing exact in C
   `StartupTone.us=13728`; Tandy SN76489 path + cue PIT timing HARNESS; silent fallback
   when no audio device/headless);
   same player handles the decoded `DS:0x5008` cue table/`E4` effects (cue parser/E4 hook
   landed M6.2a `da51c2b`, group 47; M4.2b `54bbcbc` completed `E4`/`0800:19BF` hook wiring,
   `[015C]` guard/options toggle, bridge+direct play and combat hit cue 4; simplified ops/
   durations/leaf/PIT timing HARNESS; other 19BF presentation sites OPEN).
4. Key poll (`0800:5126` sets `[5384]:3938=0`, checks `1F3D:002F`; no key → attract
   `0800:51F9`): drain `2A2B` → **`0800:4DC7`** new-game reset → if `[5402]:458C==0`
   window 6 `1E56:0281(6)` + `0388` + frame 0, print copyright (`DS:0B0E/0B4C/0B90/0BE2`)
   + **`Is this your first time playing BattleTech?`** (`DS:0C0D`, `1A13(1)` default Yes;
   Y/Enter/Space/Left=Yes, N/Right=No). Yes → `51E0`; No → `DS:0C39` =
   `\r\rYou can load a previously saved game, or start a new game.  Do you want to load an
   old game?` (95 bytes incl NUL; `1A13(1)` default Yes) → Yes → `0800:32B3` load menu
   (window 3 `(1,0x0D,0x0B,0x0B)`, **no frame draw**, `Load Game:` + One..Six + Cancel,
   `1E56:0B5E(0x28)`, reads `Game1..Game6`), No → `51E0`.
5. `0800:51E0`: clear `458C`, call `0800:0000(0)` (MAP1 `2DA8(4,1)` staged/`18EF` composed
   before the prompt, no `06C3` commit). Entry calls **`0800:48B7(0x0F)`** → `O15.ANM`
   (6 frames 0..5 shown; header stops at first 0 byte; 88×88 in window 4 at pixel (8,8);
   ~146 retraces total; keys not polled) → main loop; consumes **1 raw RNG draw** (`43`
   from state `54 C0 A8` → `AA 81 50`).
Attract/demo path (`51F9`, music ended without key): `28CC(2)`; `1F3D:0814` `DEMOFILE`
(0x3FF bytes); `39F8=0x2710`; RNG reseed `25 13 90`; `3988=0xFFFF`; `3938=1` (scripted
input); `4DC7`; `0000(1)` → O15 → demo replay. **Normal new-game seed is the EXE default
`04 03 02`; `25 13 90` belongs to the attract/demo path only.**

**C implementation status (2026-12-22):** slices 1A/1B initially jumped to step 5; **M1.2/
M1.3 landed (`1d3178c`, palette/clear fix `c8f183d`, 44 OK)** implement steps 1–4 + O15 →
MAP1 in default no-arg SDL startup via new `startup.c/.h` (`startup_init/key/tick/present`,
`startup_phase`, `startup_set_load_cb`, `startup_set_music_cb`, palette helpers). Verified
assets: `INFOCOM.CMP` format 0x02 exact `2368` column-major (nibble FNV `c19e71d3`, chunky
FNV `251046ce`); `BTTITLE.CMP` chunky FNV `38464be9`; `BTBORDER` cells `014f3f93`;
`TINYLAND` 0x42 cells `b0e2bb09`; `ANIMATE.ICN` `e5423b21`; `BTTLTECH.ICN` nibble
`c3537ad1`; MECHSHAP header byte is `0x00` so `1F3D:049D` routes it to `2368` (strict
`render_icn_load` rejects; separate decode path used); 17 descriptor ranges = 376 ids
(metadata only; pixel extraction OPEN). Title path stages `w4FBC=1` (50C8: `[4FBC]=0`
then 1); `--new-game` keeps the direct slice-1A path. Exact RNG order from seed `04 03
02`: dither 256 → 4DC7 8 (`2A D1 C0`) → 2DA8 8 (`54 C0 A8`) → O15 entry 1 (`AA 81 50`) =
273 draws; full GameState/BldState/Runtime matches `loop_new_game_state`. Audio: SIF
parsed to 4352 PC-speaker events (FNV `bf4a0e9f`, **59.744 s** at 4 PIT0 ticks of
divisor `0x0FFF` = 13.728 ms/event, corrected 2026-12-27h from old 956.1 s/4 default-IRQ
model); SDL2 square-wave backend plays title music using exact microsecond tone lengths
(`StartupTone.us`/`PlatTone.us`; `startup_note_hz(0x4C)=1319`), silent-safe on no
device/`--mute`/dummy; Tandy SN76489 path + cue PIT timing + DAC RGB HARNESS/OPEN.
Fixture `fixtures/runtime/title_music_timing_v1.json`; group 44 checks 4351 events at
4187 retraces and 4352/ATTRACT at 4188. Load-menu slot callback (`StartupLoadCb`) is a
stub: no callback leaves menu open (no fake load); `Cancel` row6 → `35AD` → new game;
**live save loading is M1.4**. The `2FE8:0` EGA attribute palette map (1→0, 5→9, 9→1, …)
stays resident in-game; SDL presents through that fold (fixed 2026-12-27; direct `--new-game`/
`--world` install it too). Attract `DEMOFILE` replay (`51F9`) currently redraws title/
restarts music (HARNESS/OPEN). MAP1 left-panel/world background at prompt is retained (prompt now uses window 7 via 1CD3:17C6; corrected 2026-12-27e; old "cleared black until M2" note stale)
placeholder until M2; real Xvfb/SDL play verified INFOCOM (key skip) → BTTITLE title →
key → window6 exact prompt (`Yes` yellow default) → No → load question (2 scrolls) → load
menu (One..Six/Cancel) → Cancel → O15 frames → MAP1; corrected-map Training route from
title-started game reaches the Training Center prompt (old straight 23L+89D blocks at prop 0x79).

**Startup prompt / load-menu exact layout (2026-12-22 audit):**
- **Window 6:** descriptor `0x2BA10` = `x14,y1,w25,h23,fg15,bg0`; clear rect x112..311,
  y8..191; frame shape 0 draws corners/edges around cells `(13,0),(39,0),(13,24),(39,24)`
  (right x=39 cell, bottom y=24 row).
- **Strings** (`DS+0x3A1B0`, NUL included): `0B0E` 62 B, `0B4C` 68 B (CR 45,46), `0B90`
  82 B (CR 38,39,79,80), `0BE2` 43 B (CR 40,41), `0C0D` 44 B. Exact `03F5`/`07CB`
  wrapping at width 25 yields 18 rows:
  `0 '"BattleTech" is a ' / 1 'registered trademark of ' / 2 'FASA corporation,  ' +
  '(C) ' / 3 '1988 and is used under ' / 4 'exclusive license.' / 5 '' /
  6 'Board game, design, ' (then overflow `''` at 6 → 7) / 7 'characters and universe ' /
  8 '(C) 1988 FASA.' / 9 '' / 10 'Computer program (C) 1988' / 11 'Infocom, Inc.' /
  12 '' / 13 'Computer program by ' / 14 'Westwood Associates.' / 15 '' /
  16 'Is this your first time ' / 17 'playing BattleTech?'`; cursor after `0C0D` =
  col19,row17. `1A13(1)` prompt `DS:03EE` starts with CR → row18 (screen row19): `Yes`
  fg0/bg0x0E, ` No` fg15/bg0 (selected `No` uses `DS:03FE`). Begin prints before loop;
  every key `dec cur_y` then reprints (CR cancels decrement). Confirm restores fg 0x0F.
- **No branch layout:** `DS:0C39` starts `\r\r`; from cursor (6,18) → rows 19–20 blank,
  then `You can load a previously / saved game, or start a / new game.  Do you want to /
  load an old game?` at rows 20..23; row23 >= h23 → **scrolls up 1** (drawn row22,
  cursor col17,row22). Second `1A13(1)` CR → row23 triggers a **second scroll**, prompt
  renders at relative row22 (screen row23, col6). Window 6 is not cleared/cursor reset
  between the two prompts (copyright top lines scrolled off on No path).
- **Load menu `0800:32B3`:** `0281(3)·0388·03F5(DS:05C7)·0B5E(0x28)` — **no `0004(0)`**.
  Window 3 `(1,0x0D,0x0B,0x0B)` at pixel (8,104); `DS:05C7` 46 B:
  `Load Game:\rOne\rTwo\rThree\rFour\rFive\rSix\rCancel` → rows 13..20 (One y112,
  Two 120, Three 128, Four 136, Five 144, Six 152, Cancel 160); cursor (6,7). Menu `0x28`
  record `0x2BCC0`: `y_off=1, width=11, rows=7, sel=0, colour=0x0E` (covers rows 1..7 =
  One..Cancel; header not selectable). Highlight XOR bar x8..95, y
  `(13+1+sel)*8..+7` (sel0 y112..119 over One, sel6 y160..167 over Cancel); Up/Down
  wrap, Enter/Space confirm + write record+8; other keys incl ESC ignored. Returns 0..6;
  row6 Cancel → `35AD`; rows0..5 patch `DS:0158` `Game1..Game6`.
- **Palette (`2FE8:0`):** real file offset **`0x2B280`** (Reko `2FE8` is link `0x27E8`
  +0x800): `00 00 02 03 04 09 06 07 08 01 0A 0B 0C 0D 0E 0F` (nonzero). `1F3D:0525`
  adapter2 writes EGA attribute palette registers 0..15 via `207F:022A`, adding 8 when a
  value >7: `0:00 1:00 2:02 3:03 4:04 5:11 6:06 7:07 8:10 9:01 A:0A B:0B C:0C D:0D
  E:0E F:0F`; DAC RGB never written (BIOS/default; exact RGB OPEN, only live capture
  settles). Call sites: `0D27:01BB` (INFOCOM) and title `0800:46A7/46C8` both pass source
  `2FE8:0` on adapter 2 (0x10 only adapter 3). **Correction (2026-12-22):** the
  `207F:00D1(0x130/0x170/0x190/0x210/0x230, 2FE8)` calls are 32-byte 2bpp→4bpp mapping
  table loads (no-op on EGA `tB764!=0`), **not palette loads**; using `2FE8:0x130/0x230`
  as palettes turned prompt text cyan/hid the selected Yes. Correct palette map (0525
  attrs folded to standard EGA colors) is `0→0,1→0,2→2,3→3,4→4,5→9,6→6,7→7,8→8,9→1,
  10..15→10..15`.

**`48B7(0x0F)` at 0000 entry (2026-12-22 audit):** plays `O15.ANM` and consumes exactly
one raw RNG draw (`43` from map-load state `54 C0 A8` → `AA 81 50`); presentation HARNESS.
`O15` fixed caller is `0800:0023` in `0000` entry (not an orphan). Normal new-game seed is
image default `04 03 02` (attract demo reseeds `25 13 90`).

**Death prompt/restart C subset (L-AI-3b1 `41e85fc`):** `loop_death_prompt` (gate
`w014A==0 || menu_sel[0x11]!=0`, callback HARNESS UI, Yes->restart, No->w0152=1) and
`loop_restart_new_game` (`0800:4DC7` pre-2DA8 vector + 8 raw RNG draws) in loop.c/.h;
**wired M3.3a `4964d7b`**: natural/arena party wipe clears w014A/latches 0800:0496, `loop_run`
runs prompt (live Yes/No, default Yes; Yes→4DC7 restart+render invalidation, No→[0152]=1).
**M3.3c `23dd7e4` correction:** `0800:4DC7` DOES call `2DA8(4,1)` at `0800:4FF8` and `051B` at
`0800:5094`; new `loop_restart_new_game_full` runs pre-vector + 2DA8 tail (8 draws/map stage) +
051B projection and `loop_death_prompt` Yes uses it; missing map/runtime guard keeps pre-only.
Slice-1A `loop_new_game()` startup path composes it with 50C8 dither, `2DA8(4,1)` MAP1 runtime
and `48B7(0x0F)`, 273 draws total (see combat-system.md §20.3f/M3.3c).
Default no-arg SDL startup starts this new game; `phase_render` remains heartbeat (map not
yet drawn; suppressed while a world prompt/quiz/BLD owns `g_fb` so it cannot corrupt UI).
**Slice 1B (`737b084`)** adds the Training written quiz (`1467:08A8`) + TRAINING.BLD
opening through `F5 01`, persistent new-game `BldState` carried into staged BLD sessions
and synced back. **Retrace pacing (`cecc79e`, corrected 2026-12-27g):** the SDL loop
waits one vertical retrace (`plat_wait_retrace`, 14 ms ≈ 70 Hz) per no-key loop iteration
like `1F3D:0006(1)`; the original also gates timer/economy/render behind the 11-retrace
idle counter above, so `D320=0xFF` is 255 active spins ≈ 40 s idle (not 3.6 s). The
per-active-spin encounter RNG roll and timers now follow the original cadence. With W2/W3 world rendering OPEN,
the world screen is cleared to black (map placeholder) on prompt answers/quiz-fail/BLD
return so stale UI does not overlap. Verified through real Xvfb/SDL user play: walk/prompt
→ quiz intro (50-retrace delay) → 3 questions/silhouettes → pristine fail/abort/D320
cooldown and `We haven't prepared...` re-entry branch, `--quiz-cracked` pass → greeting
Yes/No → briefing (`F2` 50 retraces + `FB`) → mech menu → Wasp `F5 01` → mission fail text
→ back to map; No branch decline text.

**Idle retrace gating / map-animation cadence (verified 2026-12-27g):**
`fn0800_0000` does not run animation/render on every loop iteration. `[bp-0x1A]`
starts at 0 (`0800:000E`); `l0800_044A` reloads `0x0A` after each active spin. With no
key (and `[3938]==0`) the loop calls `fn1F3D_0006(1)` → `207F:0B40([56EE]:32AC)` for one
vertical retrace, then `DEC [bp-0x1A]` and `JNS 0800:020A` skips phases 2-6 while the
decremented value is non-negative. The 11th no-key retrace makes it `-1` and releases the
spin; any key press or `[3938]` input forces an active spin immediately without waiting.
So idle `240B`/`24C2`/map render run every **11 vertical retraces** (~157 ms minimum at
70.086 Hz, ~6.37 spins/s), and `24C2` every 3rd active spin (~33 retraces, ~471 ms min).
Live Spice86 fresh-MAP1 capture (`fixtures/runtime/world_anim_timing_v1.json`): 26 `w5800`
transitions over 5 s, mean interval `0.1938 s` (min `0.1806`, max `0.2068`; includes
emulator render time and HTTP poll pause overhead), consistent with the static loop rule.
C `loop_run` now mirrors this: normal world mode uses `loop_idle_spin_step` with
`LOOP_MAINLOOP_IDLE_RELOAD 0x0A`, skipping timer/encounter/economy/animation/render on the
10 idle retraces (and the releasing/active spin gates them together), while modal
synchronous callees (BLD/quiz/prompt/menu/mission) retain per-retrace C service cadence;
group 75 `selftest_world_timing` checks the helper (initial 0 renders on first retrace,
reload 10 => 10 skips + 11th active, key immediate). **Related correction:** `D320`
decrements on active spins, not raw retraces, so `D320=0xFF` is 255 spins ≈ 40 s idle
(`11` retraces each), not 3.6 s.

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
