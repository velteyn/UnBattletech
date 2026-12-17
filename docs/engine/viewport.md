# Engine: Viewport & Rendering Workflow

> Subsystem C of the [engine recovery plan](README.md). Consolidated from the Reko
> decompilation (`fn1F3D_*`, `fn207F_*`) plus the existing notes in
> [`../story/story-system.md`](../story/story-system.md). The renderer primitives are
> **shared with Mines of Titan** (see [`fingerprint-mines-of-titan.md`](fingerprint-mines-of-titan.md)).

## Model

The engine draws through a **mode-selected viewport**. The global word `w4FBA` (0–3)
is the **boot-time graphics-adapter index**, answered at the adapter prompt
(keys `1`–`4`): `0` = CGA/64K EGA, `1` = Tandy 1000, `2` = 256K EGA/VGA, `3` = MCGA.
It is written **only in the `0D27` boot chain** (3 sites, verified by exhaustive
write-grep over all segments): raw ASCII stored with a `0x31`–`0x34` range check
(`0D27:0067`), normalized in place via `-= 0x31` (`0D27:0152`), then set `1` and back
to `0` around the title display (`0D27:0355/038B` with `207F:2CE1` mode-set calls).
**It never changes during gameplay** — observed constant `2` across a full live
session (EGA answer). All dynamic viewport changes (combat, building entry, menus)
use `w4FBC`/`tB764`/`w014A` plus direct painter calls instead.

| `w4FBA` (adapter) | Per-frame `06C3` branch | Paint target |
|-------------------|------------------------|--------------|
| 0 (CGA/64K EGA) | `1CB8` planar branch (`tB764==0` CGA sub-branch) | `B800` text/GRA VRAM (visible on CGA) |
| 1 (Tandy) | `1CB8` | `B800` |
| 2 (EGA/VGA) | `245C` text strip | render-seg `0xAC00` area (composition buffer) |
| 3 (MCGA) | `1D3A` narrow border | left strip |

`w4FBC` is the dynamic left-panel *narrow* flag.

## Period advertisement reference

`advert-1988-viewport-modes.png` (a contemporary magazine ad, released as
public advertising at the time — kept as a layout reference with no
reproducibility concerns given its age and purpose) shows all five screen regions in one composite,
matching the layout decoded above:

- Left column: portrait/dialogue panel over cockpit view = the 80 px
  left-panel region (ANM/portrait area + special screens, modes 0/1).
- Center: large tactical map (green field, buildings, units) = the
  world/local-tiles viewport (modes 0/1, 240×192 + borders).
- Right column: bank interior (ComStar-style, columns + NPCs) over a
  mech/pilot wreck scene = building interiors and cinematic screens
  (ENDME fractured-mech discovery style).

It corroborates the fixed left-panel + central-viewport split (narrowed only
via `w4FBC`) rather than a free-floating window system.

## Per-mode parameter tables

`fn1F3D_03EB` adapts span fills to each mode's pixel packing via three lookup tables
indexed by `w4FBA`:

- `a4FC4[w4FBA]` — Y clip mask (`wArg06 & a4FC4[mode]`)
- `a4FCC[w4FBA]` — X clip mask (`a4FCC[mode] & wArg08`)
- `a4FD4[w4FBA]` — shift amount (`ax >> a4FD4[mode]`, skipped when mode==3)

(The Reko `ds` offsets are `0x4FC4`/`0x4FCC`/`0x4FD4`, adjacent to `w4FBA` at `0x4FBA`.)

## Drawing primitives

| Function | Role |
|----------|------|
| `fn1F3D_031C(x1,y1,x2,y2,color)` | **Clipped filled rectangle** — sorts corners, clamps to `0..319`/`0..199`, then fills |
| `fn207F_05D0(x1,y1,x2,y2)` | Box fill (writes seg-`246C` config `t0220`/`t0234`) |
| `fn1F3D_03EB` | Vertical/span variant using the per-mode masks/shift |
| `fn207F_0780` | Span fill (used when `y1 < y2`) |
| `fn207F_24D7` | Low-level EGA/VGA framebuffer blitter, 4 cases by `tB764` |
| `fn207F_0313` | VGA **write-mode-2** blitter (`GC 0x3CE ← 0x0205`), shared engine routine |

## Border / panel dispatch

`fn1F3D_06C3` (called from 16+ sites) switches on `w4FBA`:

- **0 / 1** → `fn207F_1CB8` — full decorative border (two sub-variants by `tB764`)
- **2** → `fn207F_245C(0, 0xAC00, 0, 0xA000, 0x0D, 0, 0x1B, 200)` — text strip
- **3** → `fn207F_1D3A` — narrow left border (27-col text, `SEQ(al,al)&0x0FF0` expansion)

`w4FBC` (DS:0x4FBC) narrows the left panel `80px → 4px` for combat / building / menus
(see `story/story-system.md` §w4FBC for the set/clear sites).

## Rendering pipeline (3 passes)

1. **Right panel tiles** — `fn207F_18EF` (13×12 grid centered on cursor)
2. **Left panel border** — `fn1F3D_06C3`
3. **Text overlay** — `fn1E56_03F5`

## Shared with Mines of Titan

The renderer primitives (`fn207F_0313` write-mode-2 blitter, the `fn207F_33xx` text/char
cluster, `fn1F3D_031C`) are **shared engine code** — confirming this subsystem is the
reusable Westwood core, not BattleTech-specific.

## Resolved: runtime segment & table values (2026-09-28)

Captured live by setting a `CPU_EXECUTION_ADDRESS` breakpoint on `fn1F3D_031C`
(runtime linear **`0x18EBC`**; NB: Reko loads the image at segment `0x800`, the game
loads at `0x17D`, so **runtime linear = reko_linear − 0x6830**).

**The game switches `DS`**: `0x1DE9` = map/render data, **`0x3858` = the UI/viewport
struct**. At the breakpoint, `DS = 0x3858` (not `0x1DE9`), which is why earlier reads at
`0x1DE9:0x4FBA` looked wrong.

Values read at `0x3858`:

| Symbol | Offset | Value |
|--------|--------|-------|
| `w4FBA` | `0x4FBA` | `3` (MCGA adapter — that session answered `4` at the adapter prompt) |
| `w4FBC` | `0x4FBC` | `1` |
| `a4FC4` (Y mask) | `0x4FC4` | `[0x0003, 0x0001, 0x0007, 0x0000]` (modes 0–3) |
| `a4FCC` (X mask) | `0x4FCC` | `[0x01FC, 0x01FE, 0x01F8, 0x01FF]` |
| `a4FD4` (shift) | `0x4FD4` | `[0x0002, 0x0001, 0x0003]` (3 words only; mode 3 skips the shift) — live 2026-12-17 + static EXE bytes (`02 00 01 00 03 00` before `Alloc too big!`) agree; old `[2,0,1,0]` value was wrong |

So the per-mode pixel-packing parameters are now known; the viewport system is fully
located at runtime.

## Remaining / notes

- The adapter index (`w4FBA`) is set at startup from the adapter prompt (keys 1–4);
  the `0↔1` write pair around the title display is the *boot* sequence (`0D27`), not
  the render pass; the `3` captured is that session's adapter answer.
- `w4FBC = 1` at capture (left panel narrowed), consistent with during-combat/building.
- Runtime-segment mapping for future work: **`runtime_linear = reko_linear − 0x6830`**
  (Reko base `0x800`, runtime base `0x17D`).

---

## Detailed rendering notes (moved from `story/story-system.md` §17.12, 2026-09-28)

### Screen Layout

The game renders at **320×200 EGA** (VGA compatible mode 0x0E, 16 colors). The screen is divided vertically into two panels:

| Panel | Width | Description |
|-------|-------|-------------|
| Left panel | **80px** (`0x50`) | Location graphic + action menu |
| Right area | **240px** (320-80) | Main viewport (world map, local tiles, or text) |

The 80px left panel width is a hardcoded constant (`0x50`) used across 7+ source files for viewport clipping (`fn207F_24D7`), text layout (`fn1E56_0388`), sprite rendering (`fn1F3D_0086`), and screen buffer addressing (`fn207F_245C`/`fn207F_24D7`).

The EGA framebuffer uses a planar layout:
- **4 bit-planes** (Blue=0, Green=1, Red=2, Intensity=3)
- **40 bytes per plane per scanline** (320px / 8)
- **Odd/even row interleaving**: even scanlines in bank 0, odd scanlines in bank 1, offset by `0x2000` (8192 bytes)
- **Row-pair stride**: 80 bytes (0x50) per plane for two interleaved rows
- **Total framebuffer**: ~32768 bytes (0x8000) for 4 planes, used via VGA ports `0x3C4`/`0x3CE` for plane selection

### `w4FBA` (at segment `0x569E` offset `0x00FD`, via selector at `0x53A0`)

**Boot-time graphics-adapter index, not a screen mode.** Checked by 60+ code paths
across 8 code segments, always as a *read* — adapters 4-6 **do not exist**, only 0-3.

| Value | Adapter (prompt key) | Per-frame `06C3` branch | Framebuffer |
|-------|---------------------|------------------------|-------------|
| `0` | CGA / 64K EGA (`1`) | Full border (`fn207F_1CB8`, CGA sub-branch) | `0xB800` (visible on CGA) |
| `1` | Tandy 1000 (`2`) | Full border (`fn207F_1CB8`) | `0xB800` |
| `2` | 256K EGA / VGA (`3`) | Text strip (`fn207F_245C`) | `0xAC00` area (composition buffer) |
| `3` | MCGA (`4`) | Narrow border (`fn207F_1D3A`) | `0xA000` |

**Set once at boot, never during gameplay**: raw ASCII keycode stored with a
`0x31`–`0x34` range check (`0D27:0067`), normalized in place via `-= 0x31`
(`0D27:0152`), then written `1` and back to `0` around the *title display only*
(`0D27:0355/038B` + `207F:2CE1` mode-set calls — the old "render-in-progress
toggle" story mistook this boot sequence for the main loop; exhaustive write-grep
over all segments finds no other writer). **No BLD opcode or game function changes
w4FBA after boot.** All dynamic viewport changes (combat mode, building entry,
action menus) are handled by `w4FBC` and `tB764` plus direct painter calls instead.
Live-verified constant `2` across a full session (EGA answer `3`).

**Adapter-specific rendering parameters** (from `fn1F3D_03EB` lookup tables at `a4FC4[][w4FBA]`, `a4FCC[][w4FBA]`, `a4FD4[][w4FBA]`):
- Adapter 0: left panel width = 80px, row stride = 0x0140 (320 bytes), line advance by 320
- Adapter 1: left panel width = 80px, double pixel width
- Adapter 2: composition buffer at 0xAC00, row stride = 40 text columns
- Adapter 3: overlay with 0x0A00 stride (2560 = character row * 320 * 8), 8× pixel font

**Font glyph table (live-verified 2026-12-13):** 256 entries × 8 B, MSB-first, `(char & 0x7F) * 8`, at render-segment offset **`0xA661`** (read by all four `207F:21A8/2209/2251/22A5` blitters via `fn1F3D_00D5` dispatch). This boot render seg = `0x1DE9` (phys `0x1DE90+0xA661 = 0x284F1`; same seg the capture harness dumps staging/AC00 from — stable across two boots; Reko's `seg246C` is link-time). EXE file has zeros there (file `0x32121`) → **runtime-populated** (771/2048 nonzero live; classic IBM 8x8 shapes verified for A/B/0/space/M/e/J/R/C/:/H/S/p/7/$//-). Dump: `/mnt/data/opencode/font_table_live.bin` (vendored in `btech-c/testdata/`). Note: AC00 1bpp plane visualised live holds tile stripes, NOT text pixels — EGA text goes direct-to-VRAM via the 2251-style read-modify-write path (reko `UNBTECH_207F.c` `fn207F_2251` + `fn1F3D_00D5` dispatch; see `btech-c/src/font.h`).

**Text path closed end-to-end (live CPU trap 2026-12-14, `00D5` entry linear `0x18C75`, found by live RAM search + disassembly-confirmed):** string far pointer arrives as 00D5 stack args `[BP+6]`=offset, `[BP+8]`=segment (`les BX,[BP-4]; inc; mov AL,ES:[BX]` advances per char; instance: `0x3858:0x5F34` = "Return to game"; also `3858:007E` "East", `3858:32DA` "C-Bills:" via the 03F5 probe). Position words `[BP+10]/[BP+0E]/[BP+0C]/[BP+0A]` (`[BP-10] = 0x140*[BP+0C]` row math, adapter-3 `0xA00` variant). w4FBA=2 live → 2251 blitter. Screenshot-measured colors: panel/menu text fg 15 white on bg 0; highlighted menu row fg 11 bright-yellow on bg 7 gray. Text BYPASSES the A000 chunky shadow (exhaustive per-(fg,bg) full-glyph search: zero matches) — direct-to-VRAM confirmed.

### `w4FBC` — Secondary Viewport Flag (Combat/Building Panel Narrowing)

**Location**: Selector `0x53E8` (adjacent to `0x53A0` which holds w4FBA), offset `0x4FBC`. Stored as `uint16` but used as boolean (only values 0x00 and 0x01).

**Purpose**: Controls left-panel width narrowing. When `w4FBC != 0`, the left panel narrows from 80px (`0x50`) to 4px (`0x04`) in rendering functions like `fn1F3D_049D` (line 568). This is the MECHANISM used for combat mode, building interiors, and interactive menus — NOT a w4FBA change.

**Set to 1 (`w4FBC = 0x01`)**: combat encounter start (`fn183B_000A`), combat flow (`fn0800`), combat dispatch (`fn1CD3`), building entry (`fn135D`), action menu (`fn1CD3`).

**Cleared to 0 (`w4FBC = 0x00`)**: combat cleanup/end (`fn0800`), action menu exit (`fn0DAB`), building exit (`fn135D`), game mode transitions (`fn0800`, `fn1CD3`).

**Key insight**: The original TECHNICAL_ANALYSIS.md incorrectly attributed combat/text transitions to w4FBA changes. Those were actually w4FBC toggles. When combat starts, w4FBC=1 narrows the left panel to 4px (hiding the animation graphic), and the combat HUD text is drawn there alongside the expanded right-panel viewport.

### Border Drawing System

Dispatched by `fn1F3D_06C3()` (segment `1F3D:06C3`), called from 16+ locations across all major rendering paths. Border graphics come from **`BTBORDER.CMP`** (DS filename at `DS:0x0CAE`, verified live at `0x3922:0x000E`): the boot/title loader (`fn0D27`, ~`0D27:0211`) loads it via the standard CMP path `fn1F3D_063B` into `3092:4614`, then `fn1F3D_049D` blits it to the render segment (link `246C`, offset `0x244B`; observed runtime `0x1DE9:0x244B` in the 2026-12-11 live session). `fn207F_1CB8` then copies the tiles to VRAM (`B800`). There is no `.TIL` file on disk and no `0x1A58` reference anywhere in the decompilation — the old "BTBORDER.TIL / 1A58 tile cache" claim was unsourced and is retired.

1. **Full border** (`fn207F_1CB8`, adapters 0/1 — CGA/Tandy; also the `else` default): decorative frame around the entire 320×200 screen. Two sub-variants by `tB764`:
   - `tB764 == 0`: standard frame, 0x1A offset, 54-byte tiles, 100-row loop
   - `tB764 != 0`: wide frame, 0x34 offset, 108-byte tiles, 50-row loop, 4 side-panel sections
2. **Narrow border** (`fn207F_1D3A`, adapter 3 — MCGA): left side border only, 200 rows × 27 words via `SEQ(al, al) & 0x0FF0` nibble expansion (~27 character columns).
3. **Text overlay border** (`fn207F_245C`, adapter 2 — EGA/VGA): args `(0x00, 0xAC00, 0x00, 0xA000, 0x0D, 0x00, 0x1B, 200)` — 13-column text strip in the left panel (building-name display).

> **r2 triple-verified 2026-12-11** (Reko ASM + r2 `agf`/`pdc` + Ghidra `pdg` all agree byte-for-byte).
> File offsets: dispatch entry `0x1AE93` (r2 `0x17a93`, `fcn.00017a93`, 71 bytes);
> `1CB8` entry file `0x1D8A8` (r2 `0x1a4a8`, `fcn.0001a4a8`, 129 bytes, 7 blocks).
> Ghidra decompile of the dispatch:
> `2FDC(); if (*0x4FBA==2) func_245C(0,0xAC00,0,0xA000,0xD,0,0x1B,200);`
> `else if (*0x4FBA==3) func_1D3A(); else func_1CB8();`
> Single call site each for `1CB8` (`9A B8 1C 7F 18` @ file `0x1AED4`) and `1D3A`
> (`9A 3A 1D 7F 18` @ file `0x1AECD`); `245C` has 4 sites (1 in dispatch @ `0x1AEBC`).
> `1CB8` CFG: entry prologue (`DS=render-seg`, `ES=0xB800`, `SI=0x244B`) →
> `cmp [0xB764],0` → `je` CGA branch (`DI=0x1A`, `DL=100`, `BX=0x1B`, 2×`rep movsw`
> per row, `DI+=0x1FCA` / `DI−=0x1FE6`, net +80 B/row = one CGA text row) else planar
> branch (`DI=0x34`, `DX=50`, `BX=0x36`, 4×`rep movsw` = 4 EGA planes at
> `DI/+8084/+16276/+24468`, `SI+=0x34`, `DI+=0x1F94`, row `DI−=0x5FCC`) → common
> `retf`. Live session: `tB764=0x0002` took the planar branch; `1CB8` entry live
> `0x1BC78`, tile bytes live at render-seg `0x1DE9:0x244B`.
> Engine consequence: narrow panel is **4 px** (`fn1F3D_049D`: `0x50`=80 vs `0x04`=4),
> so the rebuild's 16 px narrow strip is wrong — fixed to 4/316 in `ViewportManager`.

### Border tile strip — reference pixels (2026-12-11; attribution corrected 2026-12-11)

`border-strip-live.png` (44×176 EGA border art, content table below) is a
**screen-derived reference, NOT an `0163`/loader product**: refuted 2026-12-11 —
zero of its rows occur (byte- or nibble-phase) in BTBORDER's `22F8` output, its
`2368` output, any `0163` simulation (both tables, widths 80/4, both decoders),
any live `0163` output (7 CGA-boot captures searched), any live `0x244B` dump
(3 states), or any other game CMP's decode. It fuzzy-matches live screen pixels
at 33–43/44 px per row (exact EGA values, differences = per-screen frame
variants), consistent with a screen/framebuffer crop from the earlier forced-CGA
(`w4FBA=0`) session — not `0x1DE9:0x244B` staging. Keep it as the target for the
*screen-pipeline* work (1CB8/245C/compositor), not the loader. The retired claims
("176 rows of 44 from marker 0x2471", "`0163` must produce the unpacked 44 B
strip") are struck; the proven `0163` model (above) outputs `width`-wide windows
(`0x50` = 80, never 44). Fidelity footnote (Reko C `UNBTECH_207F.c:150-168`,
matches ASM): window-boundary bytes skip the `CX` decrement (`jz` path `goto`s
past `--cx`), so the original emits ~200 bytes past `CX` (16200 for the canonical
call) — the port contract is exactly `count` bytes (identical prefix; no known
consumer of the tail; recorded here so the quirk is not lost).

| Rows | Content | Screen match |
|------|---------|--------------|
| 0–14 | gray straight edge `F777…881` ×15 | top/bottom horizontal runs (screen-verified: rows match the top band's straight section pixel-for-pixel in EGA values 15/7/8/0) |
| 15–22 | white→blue diagonal miter | corner diagonal |
| 23–31 | blue vertical edge ×9 | inner-frame side edge |
| 32–52 | large gray/blue corner ornament (21 rows) | corner flourish |
| 53–59 | blue vertical edge ×7 | inner-frame side edge |
| 60–68 | white/gray corner ornament (9 rows, `EEE` blocks) | corner style matching the top-left screen corner |
| 69–75 | gray diagonal out | corner exit |
| 76–86 | gray straight edge ×11 | horizontal runs |
| 87–102 | white vertical edge ×15 | outer-frame side edge |
| 103–174 | large multicolor ornament (red/green/blue/cyan) | lower flourish band, exact screen placement unverified |
| 177–199 | dithered fill pattern | NOT border — next asset in the segment |

Screen-verified anchors (320×200 screenshot, true RGB): top band rows 0–1 = white
(255,255,255); corner ornament cols 0–7 = EGA 15/7/8 on black; straight runs =
`F 7×10 8 8 1` + black. All values match the strip.

#### Loader chain file → strip (mapped 2026-12-11; 0163 model proven 2026-12-11, census attribution corrected)

`fn1F3D_049D` (`UNBTECH_1F3D.asm:831`): reads the format byte at `es:[src]` —
`==1` → `fn207F_22F8`, else `fn207F_2368` (the `22F8`/`2368` pair = format dispatch).
`fn1F3D_063B` loads files raw (`file[2:]` → buffer; length prefix `file[0:2]` LE):
BTBORDER.CMP has no `0D/0A/1A` bytes so the `3580` text-mode read is identity, and
the live EGA-boot capture shows the load buffer head `01 F9 FF 02…` == file bytes.
**`fn207F_0163` runs ONLY when `w4FBA==0` (CGA):** `049D` tail is `cmp [4FBA],0;
jnz 0521` — on EGA (`w4FBA=2`) the tail is decode-only and 0163 never executes
(verified: zero `0163`-entry trips across a full EGA boot with the bp armed).
Width is `w4FBC ? 0x04 : 0x50`; `01D7` (4 px strip) runs iff `w4FBC != 0`.
`fn207F_22F8` (`UNBTECH_207F.asm:5746`, Reko C `UNBTECH_207F.c:3100`) is the exact
RLE core both ports implement: nonzero = N distinct literal bytes (`jns`),
negative = repeat `-N` (`neg`), zero = LE-word count + 1 repeated byte,
`DX=0x7D00` countdown with `retf` at zero, **linear `stosb` write, NO transpose**
— verified three ways (ASM walk, Reko C control flow, Python/C FNV gates on
MAP.ICN `0x7ac22cac`). Its sibling `fn207F_2368` (ASM:5840, Reko C:3158) is the
column-major twin — same skeleton plus `di += 0xA0`, `bl` column countdown
(`--bl; if 0 {bl=200; di-=31999}`), i.e. exactly the Python
`decompress_format_02_robust` walk (BTBORDER.CMP `0xb255aaa9`, BTTITLE.CMP
`0x0ab25950`). The C# `RleDecompressor.DecompressFormat01` misreads nonzero as a
*repeat* count (vs literal) — do not use it as reference. `fn207F_0163`
(`UNBTECH_207F.asm:280`) is the XLAT expander. **Model proven byte-exact 2026-12-11
(CGA boot, 4/4 live input→output captures reproduce):** args
`(SI=srcOff, srcSeg, DI=dstOff, dstSeg, DL=width, CX=count)`; for `049D` loads it
is in-place (`SI=DI=decode buf`, e.g. `246C:244B` live `1DE9:244B`, `DL=0x50`,
`CX=0x3E80=16000` — trapped live). Per output byte it consumes 2 input bytes:
`out = (T(in[i])<<4) | T(in[i+1])`, `SI+=2`, linear `stosb` (no stride) — `count`
windows of `width` bytes, even windows use table0 (`BX=0`), odd windows table1
(`BX=0x100`, `dh` toggle). **The two 256 B XLAT tables at render-seg
`0x0000`/`0x0100` are PER-LOAD state, not fixed:** captured tables differ on every
`049D` call (the earlier `x&3` / `x>>2` dump was one load's tables, not canonical).
Narrow path also trapped live (`dst=file-seg 0x4614`, `DL=0x04`, `CX=0x3E80`).
A second, non-`049D` caller invokes `0163` during map entry with
(`0x244B→0x336B`, `DL=0x16`, `CX=0x790`, ×6 calls, evolving `77`-run input) —
probable border-strip assembler; caller TBD (ret addr not logged — re-trap with
stack read if needed). This closes Ring-3b's mechanism; the strip-extraction
consumer is the C-code port, not further RE.

> **Open (walk mechanics):** `fn207F_1CB8` reads with `SI+=0x34` (52) and copies
> `0x6C` (108) bytes per step, while strip rows are 44 px — so the copy windows
> overlap and the plane distribution (`DI/+8084/+16276/+24468`, net `DI−0x80`/iter)
> **WALK CLOSED (2026-12-11, live trap + corruption test):** forced `w4FBA=0`,
> trapped `1CB8` at entry (`0x19FC:0x1CB8` = linear `0x1BC78`) AND at loop exit
> (`0x1BCF4`, +0x7C): finals `SI 0x247F→0xA17F` (+0x7D00 = 200 copies × (`0x6C`
> auto-inc + `0x34`)), `DI 0x34→0x1F74` (net +0xA0/iter = 4×`0x6C` + 3×`0x1F94` −
> `0x5FCC`), `DX 50→0`, `CX=0` — the static walk predicts these exactly (the early
> mismatch was forgetting `rep movsw` auto-increment). Destinations land `0x2000`
> apart = 4 EGA planes @ `B800`. Strip grid: base `0x244B` (= `049D` dest), 44-byte
> rows, edge feature at row+38. **Corruption test:** wrote 64× `0x0C` (bright red)
> into the strip's gray-edge rows, held `w4FBA=0` for 4 s of frames (mode verified
> held) → **zero changed pixels** in the border (469 diffs all map-area starfield
> twinkle, border rows/cols all clean). So in EGA mode `0x0D`, `1CB8`'s `B800`
> writes never reach the display — it is the CGA-compat painter (`tB764==0` branch
> targets real CGA VRAM); the visible frame is committed once by the `A000` path
> (`049D` tail `0163` at load/map-entry) and persists. Bytes + mode flag restored
> after (leave-no-trace verified). Remaining (cosmetic): per-plane→screen pixel
> assignment inside the `B800` buffer.

### Viewport content (Pass 1) — tile pipeline, composition buffer found (2026-12-11)

`fn207F_18EF` (live entry `0x19FC:0x1B8AF`) paints the 13×12 tile grid. Per-tile
`fn207F_1AA8/1ACE/1AF4` take `DH=[BX]` (property); on this machine (`tB764==2`)
they take the VGA painters (`1C83`/`1BDF`/`1B71`). Live trap at `1AA8` entry
(`0x1BA68`): `DH=0xAC`, `BX=0x867`, `DI=0x167`.

**The composition buffer is segment `0xAC00`: a 1-bpp plane, 40 B/row × 200 rows**
(`ac00-composition-plane0.png` — top band, buildings, roads, separator all legible
as 1-bit pixels; planes 1–3 at `+0x2000` read all-zero). Dumping `0xAC00` 8 KB
before/after an arrow-scroll shows ~3.8 KB change; the change map
(`ac00-scroll-diff.png`) covers exactly the scrolled region — i.e. **arrows
recompose the tile grid into `AC00` plane 0 via the `18EF→1AA8→1C83` path**
(`SI=(DH×32)` into the `0xA400` device-resident tile table, 16 stride-2 rows,
`DI+=0x28`/row). VGA painter `1C83` flags: `+0x10`/`+1` by `[0A451]/[0A450]`;
table seg `0xA400` (MCP writes rejected as read-only/device memory — plausibly EMS).
Two tables, same split as borders: `0x2A0F` = CGA/low-path source (tile 0 = grass,
tile 172 = white/blue building), `0xA400` = EGA/VGA path source.

Corruption tests: red into `0x2A0F` tiles → no visible effect; red into live
property byte `0x867` → **overwritten back within ~3 s** — the property buffer is
recomposed from map data every frame. Next: per-painter dest segments (which
painter writes which plane/seg), the `AC00→A000` commit blit identity, `0xA400`
runtime mapping, `1C83` plane/bit format.

### Map composer (`fn0800_2A93`, driven by `fn0800_051B`) — static map + live gating

`2A93` loops 64 map entries (`[bp-0Ah]` 0→`0x40`). Per entry it reads tile index +
coords from the map table at seg `[0x538A]` + `0xD457`/`0xD497`/`0xD4D7`/`0xD517`,
looks up tile paint words in the table at seg `[0x539E]` + `0x39FA` (index `*4`),
viewport-culls with bounds tests (`0x0D/0x27`, `0x8D/0xA7`, `0xF080/0xF98`, `0x18`,
cursor-relative `+0x1A/+0x0C`), then paints:
- `w4FBA==2` → `207F:0377` (text-mode tile painter, AC00-style args) and loops;
- else → `207F:28EB(x*8, y*8, propA, propB, dst 246C:244B)` (full painter with
  `tB78E`–`tB79C` blitter context; skips on CGA `tB764==0` via the `2A1E` early path).
Entry animation flip: `and al,7Eh; cmp al,7Ch` + `xor [tile],1` toggles the property
LSB for animated tiles before painting.

Live (adapter 2 = EGA): `2A93` entry (`0x17D:0x2A93`, file `0x5E93`) trapped —
**runs per main-loop spin** (trips within 1 s with zero input, repeatedly; inter-trip
timing consistent with spin, not frames). But on the peaceful start map **all four
64-byte arrays (index/X/Y/W at seg `[0x538A]=0x2A0F` + `0xD457/D497/D4D7/D517`)
read all-zero**, so every entry culls out and neither painter fires — which is why
`0377` (entry `0x1A337`, bytes-verified), `28EB` (file `0x1BCC1` → live `0x1A091`),
`1E37` (one caller: map-entry math, not per-frame) and `1DA8` all stay silent on
arrows in both modes, while `1AA8` (the `18EF` path) trips on arrows. Net: `2A93`
is an object/entity painter (units/markers/animated tiles), NOT the base map —
base map = `18EF` path. The `0377` args (dst seg `0xAC00`) and the `28EB` 9-site
call census stand statically decoded. Open: what populates the table (combat the
prime suspect — E4 staging), `28EB` under a non-2 adapter (reboot with answer
1/2/4), full-pass `0377` arg decode.

**Per-painter destinations (2026-12-11): all three inherit ONE ES per pass.**
Live prologue bytes at `18EF` entry (`0x1B8AF`, trip-verified) prove the order:
`DS=render` forced → `mov ax,ds` → `cmp [B764],2` → `mov es,ax` (= render seg, or
`0xAC00` on the `==2` branch). ES is set **once**; no painter changes it (`1C83`
sets only `DS=0xA400` for the table). So `1AA8/1ACE/1AF4` differ by POSITION
(single/row/edge tile runs), not by destination segment — on this machine
(`tB764==2`) everything composes into `AC00:DI`. Verified live entries:
`1AA8=0x1BA68` (trip), `1AF4=0x1BAB4` (prologue bytes), `1ACE=0x1BA8E`
(file-map + shared prologue shape; r2 `fcn.0001a2be/0001a2e4`).
**Anomaly CLOSED as non-reproducing single sample (2026-12-11):** one `1AA8`
trip showed `ES=0x3858, BX=0x1` — impossible via the deterministic prologue above
(live-byte verified: `DS=render` forced before `mov es,ax`, so ES ∈ {render, AC00}).
Exhausted: no fall-through into `1AA8` (`retf` precedes all three entries), zero
far callers, zero near jumps into it, all 6 near-callers verified inside `18EF`'s
body (r2 call-graph), single `18EF` prologue in file. Re-trip campaign (8
arrow-triggered trips incl. the original Down trigger, full context each time):
ALL show the normal path (`ES=0xAC00`, BX prop-like `0x867–0x96D`, DH=tile prop).
Verdict: stale/racy single observation; indirect computed-`call` hypothesis noted
but unproven and not pursued — no action unless it recurs. Normal path stands 8:1.
Next: `1C83` call multiplicity per tile — runs per main-loop spin (zero-input
trip confirms; ES=0xAC00 consistent across trips, DX=tile prop varies), but
per-tile call count unknown (no trip counter available; manual re-trip is
1/insn-stream). Lead: `1C83` programs `out 0x3CE,0x0105` itself (r2 pdc) —
decode that GC programming to see which plane(s) each call writes; planes 1–3
still homeless (`AC00+0x2000` zero, render seg noise, `B800` invisible in EGA).
`0xA400` runtime mapping; composer table population (combat/E4 staging).

### The commit blit — CLOSED 2026-12-11: `fn207F_24D7` row loop, caught live

The visible commit is `24D7`'s `rep movsb` row loop (`mov cx,bx; rep movsb;
ax=0x28-bx; SI+=ax; DI+=ax; DX--; jne`), file `0x1E147` (Reko label `l207F_2557`,
r2 `fcn.0001ad47` fragment). r2 `pdc` confirms the shape: entry clamps
(`[0B792]` vs `0x28`, `[0B794]` vs `0xC8`=200), setup (`DI=[0B78E]+…`,
`ES=[0B790]`, `SI=[0B78A]+…`, `DS=[0B78C]`, `out 0x3CE,0x0105`), loop, shared
epilogue. Caught twice via flat-A000 MEMORY_WRITE bps (mechanism works):
- Trip 1 (arrow): `ES=0xA000, DS=0xAC00, AX=0x0D, BX=0x1B, SI=DI=0x35, DX=0xC7`
- Trip 2 (zero input, 8 s idle): same loop, `SI=DI=0xC8D, DX=0x78` — **runs per frame**
- Args match `06C3`'s pushes exactly (`0xD/0x1B/200`, seg AC00→A000): chain is
  `06C3 → 245C` (ctx setup) `→ 24D7` (blit). Two independent traps + register match
  = conclusive.
Geometry: 27 B/row at +0x28 stride, 200 rows from col 13 (flat A000 diffs on arrow:
exactly `0xD–0x1F3F`, row pattern = cols 13–39 set). `245C` tails into `24D7`
unconditionally, so on EGA every frame recomposes nothing but re-commits the
27-wide viewport strip — which is why border/panel pixels persist without a full
repaint. **Byte-proof:** simultaneous paused dumps show `AC00[0:8K]` cols 13–39
== `A000[0:8K]` cols 13–39 at **5400/5400 identical** (cols 0–12 differ: the
left-panel strip is separate/static) — the commit is a literal 1:1 copy of the
composed strip into visible VRAM. Still open: where planes 1–3 / color come from
(`AC00+0x2000` and render seg read noise-only; `B800` writes proven but invisible
in EGA; GC set/reset programming present in the loop setup — likely multi-pass
plane writes or set/reset expansion; the rebuild draws true color so EGA plane
exactness is not rebuild-blocking).

### Main Game Loop — canonical: [`main-loop.md`](main-loop.md)

The core loop runs while `w0152 == 0`: **Input → Key Dispatch → Timer → Economy →
Animation+Render+Border → BLD** (`fn0800_0000`; full pseudocode + per-phase live
notes in `main-loop.md`). Render gate: Phase 5 (`18EF` tile grid + `06C3` border)
runs when `w014A != 0`; Phase 6 (BLD/text) when `w014A == 0 || w01A8 != 0`.
Key facts: `w4FBA` is the constant boot adapter index (NOT a screen mode);
per-frame `06C3` takes the adapter branch (`245C` on EGA); arrows repaint tiles
via `18EF`, SPACE opens the action menu (`0800:2C50`).

### Screen Composition Pipeline (3 passes)

1. **Pass 1 — Right panel content** (`fn207F_18EF`): world-map tiles (64 centered on cursor), local tiles, or text. Reads tile property from seg `246C +0x7AD[tile_index]`; renders a 13×12 grid (`fn207F_1AA8`/`1ACE`/`1AF4`); world-map fog at `0xCB0C`/`0xCAFC`/`0xCB1C`.
2. **Pass 2 — Left panel border + graphic** (`fn1F3D_06C3`): full border `fn207F_1CB8` (0x32 rows × 0x6C bytes; `tB764==0` 100×54, else 50×108 with 4 side-panel sections), narrow border `fn207F_1D3A`, or text overlay `fn207F_245C`; location graphic via segment 135D.
3. **Pass 3 — Text/menu overlay** (`fn1E56_03F5`): action menu + dialogue on top; VGA write mode 2 (`out 0x03CE/0x03C4`); adapter-dependent char widths (1×/2×/8×); positioned on the left panel's 10-column grid.

### Viewport Clipping (`fn207F_24D7`)

Core EGA framebuffer blitter, 4 cases by `tB764` (seg 246C rendering-config struct). No standalone viewport-dimension-config function exists (`fn207F_1B80` does **not** exist — earlier references were wrong).

| `tB764` | Mode | Width | Framebuffer | Stride | Details |
|---------|------|-------|-------------|--------|---------|
| `0x00` | CGA/Herc | 0x50 (80) | `0xB800` | 0x28 (40) | 2-bit pixels, odd/even 0x2000 plane shift, parity interleave |
| `0x02` | VGA text | 0x28 (40) | `0xAC00`→`0xA000` | 0x28 (40) | Linear, `out 0x03CE, 0x0105` write mode 2, no planar |
| `0x01` | EGA planar | 0xA0 (160) | `0xA000` | 0x28 (40) | 4-bit planar interleave (`bx = row & 0x03`) |
| default | Full frame | 0x140 (320) | `0xA000` | 0x0140 | Linear full-width copy |

**VGA Pixel Writer (`fn207F_275C`)** — 4 sub-modes by `tB764`: `0x00` CGA `0xB800` 2-byte stride; `0x02` VGA planar `0xA000` (plane sequencing via `0x03C4`); `0x03` VGA mode X `0xA000` stride `0x0A00` (nibble-replicated); default `0xB800` text (2-pass, 4 attribute bytes/cell).

**`fn207F_245C` (text-overlay wrapper)** sets blitter context (`tB78A-B79C`) with format-dependent scaling (`tB764`: 0x02 ×1 / 0x00 ×2 / 0x01 ×4 / 0x03 ×8) then calls `fn207F_24D7(0x246C)`.

### Animation System (segment 135D)

4-function dispatch for left-panel location graphics: `DISP` (`fn135D_0004+0x0000`), `LOAD` (`+0x0010`), `INIT` (`+0x0020`), `CLEAR` (`+0x0030`). Called from BLD building entry (`fn0FDC_0008`) to render the location portrait in the 80px clip region at the top of the left panel.

### Building-interior render

1. `fn0FDC_0008` loads BLD data by index from segment `3000:CC30` filename list
2. `fn0FDC_01C0` bytecode interpreter runs (room description)
3. Tile map renders into the right 240px panel via `fn0800_13F4()` / segment 0FDC
4. Left panel shows building image (segment 135D) + action menu

### World-map render

1. `fn1431_0091()` renders map tiles into the right panel
2. Scroll/viewport ops compensate `-0x50` to align pixel X=80 with tile offset 0
3. `fn207F_1DF8()` derives cursor tile from `tA44B`/`tA44D`: `tileX = (tA44B >> 1 & 0x07) + 2`, `tileY = (tA44D >> 1 & 0x07) + 2`, `index = tileX + tileY * 24`
4. 3 tiles beneath the cursor rendered per frame via the arrow-key handler

### Image Rendering Pipeline

**1. Nibble-packed (internal working buffer)**: each byte = 2 pixels (4-bit EGA index 0–15); 320×200 = 32000 bytes.
**2. EGA planar (VGA framebuffer)**: even scanline at `A000:0000 + (Y/2)*40 + plane*0x2000`, odd at `A000:2000 + …`; 4 planes × 40 bytes/scanline; plane stride `0x2000`.

**Conversion**: nibble-packed (32KB) → VGA write mode 2 → EGA planar
(`fn207F_24D7` case 0x00 → 80px left panel; case 0x02 → 40-column text, linear).

**Asset pipeline**: `CMP/ICN` (2-byte LE size + 1-byte format) → RLE decompress (Format01 row-major / Format02 column-major) → nibble-packed → `fn207F_28A8` (128-byte tile memcpy) → `fn207F_24D7` viewport blit → `fn207F_275C` pixel writer.

### Known gaps (rendering)

- `tB764 == 0x03` (VGA mode X, stride 0x0A00) — used in combat/stat screens? Only referenced in `fn207F_275C`.
- `w3988` animation guard (what sets it / when animation pauses).
- `w37FE` text-mode flag semantics.
- Exact stats/combat screen layout (adapter-indexed 0+2+3 painter paths observed, no adapters 4+).

### Stats / status screen — two views, not one (`fn0800_3D40` + `fn0DAB_1467`/`1AFE`)

> **Correction (2026-10-13, U1):** earlier docs described a single `fn0800_3D40` screen drawing
> "`BTSTATS.CMP` + 5 columns × 48 rows of 3×3 subtiles". Byte-verified, that conflates **two
> separate views**: `0800:3FAE` never references `BTSTATS.CMP` — it draws map-tile strips, unit
> cells via `fn0800_2DA8` in a **3-column** layout, and a 24×40 fog-gated tile pass. The `3×3`
> is the exit-path refresh in `fn0800_3D40` (`[bp-0x10]<3 × [bp-0x0C]<3` calls to `2DA8`); the
> 5-wide / `0x30`-step loops are map-tile strips (`[bp-0x2A]<5`, `[bp-0x2E]=0,0x10,0x20` via
> `207F:1F04`/`17C5`). `BTSTATS.CMP` is loaded and drawn only by the **detail view**
> `fn0DAB_1AFE` (load sites below). Combat **Scan Unit** reaches the detail view via
> `fn183B_2591` → `fn0DAB_1467` — never via `fn0800_3D40`.

The **unit status page** (your mechs/party, and — see below — other units) is a **full-screen modal
overlay**, exactly like the protection screen, *not* a `ViewportLayout`:

| Aspect | Detail | Source |
|--------|--------|--------|
| Entry (world map) | SPACE menu option 7 ("Show Overhead Map") → `fn0800_3D40` (sole Reko caller: `0800:2C50` table entry `0800:2D8B`; was mislabeled "stats/inventory") | `formats/memory-map.md` (`0800:3D40`), `reko/segments/UNBTECH_0800.asm` |
| Entry (combat) | Combat menu Scan Unit → `fn183B_2591` → `fn0DAB_1467` (its only Reko caller, `183B:2704`) → `fn0DAB_1AFE` detail | `reko/segments/UNBTECH_183B.asm:4118`, `:4286`, `UNBTECH_0DAB.asm:2345,3067` |
| Mode | sets `w014A = 1` to **suspend normal refresh**; renders directly | (cf. `w014A` semantics) |
| Background | `BTSTATS.CMP` 320×200, loaded + drawn by the **detail view only** (load sites below) | `formats/file-formats.md` (BTSTATS listed) |
| Data | world-map overview: 3-column unit cells via `fn0800_2DA8`; detail view: field table below | this section |
| Portrait | anim tick in detail view tail (`w4FBA`→`ds:0x1348/0x1358`, frames `0x1378/0x137C`) | `fn0DAB_1AFE` tail |
| Input | its own loop: **arrow keys** cycle the selected unit, **SPACE** exits; on exit `w014A = 0` and viewport+cursor redraw | AGENTS |
| Rebuild | `BattleTechCHI/Scripts/UI/StatsScreen.cs` (full-screen `Control`) | `rebuild/progress.md` |

> **Coverage:** the *screen* is described at a high level (above + AGENTS.md) but the
> **field-level/layout decode is still incomplete** (U1). What *is* now decoded:
>
> **`fn0800_3D40` control flow** (`reko/segments/UNBTECH_0800.asm:7300`): sets `w014A=1` (suspend
> rendering), saves the cursor (`0x538C:0xA44B` / `0x538E:0xA44D`), optionally calls the location
> graphics `135D:0327`, then runs an input loop via `1E56:0D1D` — **arrows** adjust the saved
> cursor, **SPACE (0x20)** exits. Drawing is done by `0800:3FAE` (map strips + `2DA8` unit cells
> + 24×40 fog pass — **no BTSTATS load**; View A below). Its **only caller** is the world-map
> SPACE menu (`0800:2C50` jump table entry `0800:2D8B`).
>
> **Closed (U1, 2026-10-13):** the `0800:3FAE` structure (View A), both BTSTATS.CMP load sites,
> the `fn0DAB_1AFE` field layout (View B), and the **combat "Scan Unit"** path
> (`fn183B_14C3` dispatch → `fn183B_2591` submenu/guards → `call far 0DAB:1467` at `183B:2704`,
> the browser's only Reko caller). The combat menu is
> `Walk / Run / Jump / Use Weapons / Kick / Computer / Scan Unit / Next Unit / Flee / Begin Fight`
> (`combat-system.md` §22); the 8-item variant is
> `Move / Clear Moves / Use Weapon / Computer / Scan Unit / Next Unit / Flee / Begin Fight`.
> Tracked as **U1** in [`../WIP.md`](../WIP.md).
>
#### View A — world-map overview (`fn0800_3D40` → `0800:3FAE`)

`0800:3FAE` draws (no CMP load anywhere in it):

1. **Cursor-derived tile window**: X nibble clamped `0..0x0B` (12), Y clamped `0..0xD0`;
   fog index `[bp-0x32] = Y*8+X`.
2. **Combat branch** (`D346!=0`, at `3FAE+0x129`): copies `0x1080` bytes `53FA:0x101D` →
   `53C6:0x644B`, fills `0x3C0` bytes at `53C6:0x244B` with (`D34E-0x30`), blits `0x150`.
3. **Map branch**: 3 bands (`[bp-0x2E]=0,0x10,0x20`) × 5 tiles (`[bp-0x2A]<5`) via
   `207F:104E` lookup + `207F:1F04`/`17C5` blits.
4. **Unit cells**: `[bp-0x04]=0..2` (**3 columns**); rows walk unit bytes `53D0:[si+0x30]`
   (`si=[bp-0x0A]+[bp-0x3A]`, `si<0x100`); per unit, footprint/stride come from the
   `DS:0x0A38/0x0A46/0x0A54/0x0A62` tables indexed by (unit_id−1), cell drawn by the shared
   `fn0800_2DA8(unit_id, 3*col+row)`. ⚠️ Role correction (2026-10-13, Ghidra `FUN_1000_2da8`
   + Reko `fn0800_2DA8` agree): **2DA8 is encounter-unit refresh/setup, not a cell-pixel
   routine** — it redraws the unit-table texts (`207F:3B68/3BB6/3B22`), applies the
   `param_2` mode (`0xB` = one-shot gfx init via `w3988` + `w4FBC=1`; `0xE` = combat flag
   `D346=1`), and — only when `[0x14C]==0` — (re)spawns all 8 unit slots (`0x1A` bytes each:
   RNG type via `287F:0BC0&7`, coords from the `0x4564/0x4596` tables mirrored to combat
   X/Y `0x4024/0x4056`, status `0xFF`, `0x10`). The 3-column dims above are read by `3FAE`
   itself. Called from 4 sites (`0800:4185/4240/6347/7514`), incl. the arrow-key handler
   `0800:218F` (unit refresh on cursor move) and `3FAE`.
5. **24×40 fog-gated tile pass** (`[bp-0x04]<0x18 × [bp-0x3A]<0x28`): tile `< 0x90` and fog
   bit (`es:[0xCB0C]`, shifting mask `[bp-0x1A]`) required, blit via `207F:275C`.
6. Restores cursor, waits for a key (`1F3D:0259` + `0800:2A2B`), returns the scancode in `AX`.

#### `BTSTATS.CMP` load sites (both: `1F3D:063B` file→`3092:00A0`, then `w4FBC=0`, `207F:00D1(3056:0)`, `1F3D:049D` blit to `246C:244B`)

| Site | Filename ptr | Caller | Guard |
|------|--------------|--------|-------|
| `fn0DAB_1AFE` (`0DAB:1B58`) | `ds:0x1272` (in the status string table, file `0x3B422`) | detail view itself | `es:[4594]` load-once flag |
| `fn1467_08A8` | `ds:0x27E6` (file `0x3C996`; sits inside training narrative text but is NUL-terminated, so valid as a filename) | `fn0FDC_0008` (BLD building-entry loader, `0FDC:0077`) | same `es:[4594]` flag |

(`1F3D:063B` = asset file loader: also used e.g. in `fn0800_4621` with `ds:0x0A9A` → `246C:244B`.)

#### View B — detail browser (`fn0DAB_1467` → `fn0DAB_1AFE`): field layout

`fn0DAB_1467` (`0DAB:1467`): header `ds:0x1174` (`Scan.../Next Unit`) via the `183B:1774`
unit-title call; mech-range units (`4..0xF`) additionally get `ds:0x1189` (`Detail Scan/Done` +
`0x1C..0x23` jump table); menu `1E56:0B5E(3)` on `ds:0x1195`; selection 1 on a mech →
`fn0DAB_1AFE(unit)` + `1631:032F(1)`, unit−− (Next Unit cycling).

`fn0DAB_1AFE` (`0DAB:1AFE`, unit mod 8 → `[bp-0x2E]`, story slot `0x7D`-stride base `0xC724`):

| Screen row/area | Content | Code |
|-----------------|---------|------|
| Header block | `ds:0x127E` = `Type :/Tons :/Pilot:/Rider:` + `Armament   Loc` | `1F3D:00D5(0,0x0F,0,0,ds:0x127E)` at `1C0D` |
| Unit name | formatted from story slot `3092:(0xC724+unit*0x7D)` | `207F:3B68` at `1C34`, drawn from `3092:0x12` |
| Tons | byte `[C734]` (= slot `+0x10`, tonnage — cf. Kick `tonnage÷5` from `+0x10`) | `207F:3BB6` value arg at `1C4D` |
| Pilot (unit<4) | roster name via `[C79D]*0x11+0xC614` → far ptr `[1CA/1CC]` | `1CCD` |
| Rider (unit<4) | roster name via `[C79E]`; `0xFF` → `ds:0x12AA` (`None`) | `1D2B`/`1D5D` |
| Pilot/Rider (unit≥4) | `ds:0x12AF` (`Unknown`) | `1D71` |
| 3 skill bars | `fn0DAB_1858(0x25,row,width,value)` — widths 3/2/2, values negated from `[C799]/[C79A]/[C79B]` (`-(v-3)`, `-(v-2)`, `-(v-2)`) | `1D85`… (Ghidra-confirmed 2026-10-13) |
| Armament count | `[C74A]` + count of props `0x33..0x55` equal `0x22`, via `1858` at (0x0A,6,0x22) | `1E28`–`1E4B` |
| Armament rows (from row 6) | props `0x33..0x55`, `val&0x7F` in `0x10..0x20` only (same encoding as AI targeting §3); bit 7 set → dim colour; weapon name from seg `0x3EDB:0x2EC7+val*0x11` | `1E6B`–`1F83` |
| Loc column | prop-index bands → `ds:0x12BF` LA (`0x33..0x39`), `0x12C2` LT (`0x3A..0x40`), `0x12C5` RA (`0x41..0x47`), `0x12C8` RT (`0x48..0x4E`), `0x12CB` LL (`0x4F..0x50`), `0x12CE` RL (`0x51..0x52`), `0x12D1` CT (`0x53..0x54`), `0x12D4` H (`0x55`) — chosen by `>0x39/>0x40/>0x47/>0x4E/>0x50/>0x52/>0x54` tests on the prop index, **not** read from story slots (bar values live at `+0x11..+0x1B`, aux at `+0x1C..+0x23`, next row) | Ghidra `1AFE` + strings file `0x3BC6F`… (corrected 2026-10-13) |
| Actuator block | header `ds:0x12D6` (`Actuators`), labels `ds:0x12E0` (`Left Leg/Right Leg/Left Arm/Right Arm`, rows `0x14..0x17`); per row: low nibble of `[C748]/[C749]` vs `0xF`/`0`, high nibble vs `[C78D]/[C78E]` (Ghidra-confirmed structure). Outcome mapping (resolved 2026-10-13, `UNBTECH_0DAB.asm:3085` + rows `1F86–21AA` — the "enum" was position args + far-string pointers set at entry: `[bp-0x0C/0x0A]=ds:0x1265`, `[bp-0x32/0x30]=ds:0x1269`, `[bp-8/0x-6]=ds:0x126D`): nibble `0xF`/at-max → `ds:0x1265` **" OK"** (`0x0F`); `0` → `ds:0x126D` **"Gone"** (dim); else → `ds:0x1269` **"Hit"** (`0x0F`). Same bytes feed the §3.1 Kick rule | `1F86`–`21AA` (closed 2026-10-13) |
| 11 location bars | `fn0DAB_174C(x, y, vb, va)` ×11 (`local_26`=0..0x0A): `vb` = story `+0x11+i` (CURRENT armour — **all 11 mapped amount-exact**, isolated rounds, buffed base 15: `+0x11`=Left Arm, `+0x12`=Left Torso, `+0x13`=Left Leg, `+0x14`=Head, `+0x15`=Center Torso, `+0x16`=Right Arm, `+0x17`=Right Torso, `+0x18`=Right Leg, `+0x19`=Left Rear Torso, `+0x1A`=Rear Center Torso, `+0x1B`=Right Rear Torso; cross-mech consistent (Jason + Rex), `12C7` CX = damage (`0005` MedLaser / `0002` MG / `0000` clean miss; `19FE` seen once on a miss), SI varies per weapon instance), `va` = story `+0x1C+i` (`i<8`; `SI=0` → `va=0` for bars 8–10, offsets table `ds:0x1306` = words `1C..23,0,0,0`); positions `ds:0x131C`/`0x1332` (11 words each). Fill height = `vb−1` px absolute (not a fraction); second rect iff `va≠0`. Probe-verified live 2026-11-07 (`PROBE 174C` args == story bytes twice, fresh GAME5). Story slots base **`0xC724`** (names/units verified: `2A0F:C724` = unit-name print source; `+0x10` = tonnage 50/25/20t) — the `aC744` Reko symbol is the ARRAY NAME, not the base; WIP "C744-rel" offsets are `+0x20` high (their `+0x36` = `+0x56` here) | Ghidra `1AFE` loop (resolved 2026-10-13); arg semantics + base + full 11-location order closed live 2026-11-07 |
| Heat bar | `es:[unit+0x6E]` signed-clamped `0..0x1E`, via `174C(0x100,0xB7,0x1E−heat,heat)` | Ghidra-confirmed 2026-10-13 |
| Anim tick | `w4FBA==3 ? ds:0x1358 : ds:0x1348` (MCGA adapter vs others) via `1F3D:0525`, frames cycle `0x1378/0x137C` → `[0x134C]/[0x1360]` | `2281`–`22BD` |

> **Note (corrected 2026-11-07 — base was `0xC724`, bar args resolved live):** the
> 11-bar loop reads CURRENT armour at story `+0x11..+0x1B` (fill `vb−1` px) plus an
> aux byte at `+0x1C..+0x23` (`va`, second rect iff nonzero; battle-updated,
> semantics open — fresh `[0,0,0,1,1,0,0,0]`, mid-battle `[2,3,0,0,0,0,1,1]`).
> `0x1306` holds the aux offsets (`0x1C..0x23`, `0` for bars 8–10 → `va=0`, tiny
> fills observed). Location abbrevs are
> `LA LT RA RT LL RL CT H` (8, `H` = Head, single char — file `0x3B422` block). Condition
> words `None/ OK/Hit/Gone` exist in the same string run (just before `BTSTATS.CMP` at
> file `0x3B422` — byte-verified); the actuator rows print `ds:0x1265/0x1269/0x126D` per the
> mapping above (closed 2026-10-13).

#### Combat Scan Unit path (closed)

Combat menu dispatch `fn183B_14C3` (`183B:14C3`, called from combat setup `fn183B_000A`):

- Header `ds:0x3A42` (`The computer is currently moving this unit.`, enemy/auto units) + unit
  panel via `183B:1774` / `1631:03AB`.
- Player unit (`<4`): menu `ds:0x3A6F` (10 items `Walk/Run/Jump/Use Weapons/Kick/Computer/Scan
  Unit/Next Unit/Flee/Begin Fight`), `es:[00C6]=0x0A`. Enemy/other (`≥4`): menu `ds:0x3ABC`
  (8 items `Move/Clear Moves/Use Weapon/Computer/Scan Unit/Next Unit/Flee/Begin Fight`),
  `es:[00C6]=8`. Selection via `1E56:0B5E(3)` → `[bp-0x0C]`.
  `0B5E` convention (verified 2026-10-13, Ghidra `FUN_2656_0b5e` at REA `0x270CA`, file
  `0x1A4CA`): `u16 menu(id)` — `id*0x10` descriptor (fields `+0x92/+0x94/+0x96/+0x98/+0x9C`
  via ES); ↑/↓ arrive as **−scan** (`−0x48`/`−0x50`), adjust highlight ±1 with 0-based
  wraparound and redraw; **Enter (`0x0D`)/Space (`0x20`) confirm** (records selection at
  `[menu+0x98]`, returns index); **ESC (`0x1B`) cancels** (no record). Handler-map pairing
  below is by position = the returned 0-based index.
- Handler map: player `{0,1,2}→fn183B_1C1F` (Walk/Run/Jump move), `3→fn1543_0004` (Use Weapons),
  `4→fn183B_2231` (Kick), `5→fn1631_03AB(1,unit)` if `es:[0090]==0` (Computer),
  **`6→fn183B_2591` (Scan Unit)**; enemy `{0}→1C1F` (Move), `1→clear 0x30 bytes at 0x32C6`
  (Clear Moves), `2→1543_0004`, `3→1631:03AB`, **`4→2591` (Scan Unit)**; Next/Flee/Begin Fight
  via the `[bp-6]/[bp-2]` end-of-menu counters against `es:[00C6]−2`.
- `fn183B_2591` (`183B:2591`): submenu `ds:0x3D73` (`\x06\x0f Scan.../Friends/Enemies/Cancel`)
  via `0B5E(3)`; mech-detail branch validates: story `[C79B]==2` → `ds:0x3DCD` (`Because your
  sensors are destroyed you can't scan enemy mechs.`), no enemy slots `0x10..0x18` alive
  (`0x406A`/`0x4004`) → `ds:0x3E19` (`There are no enemy humans in this battle.`; the
  humans-only note is `ds:0x3D94`); then **`call far 0DAB:1467`** (`183B:2704`) — the same
  detail browser as the world-map view. So combat has no separate status renderer.

> **Art (documented in the toolkit):** `BTSTATS.CMP` is a **FullScreen** 320×200 image; its
> extraction/purpose is in [`../../InceptionTools/AssetExtractor.cs`](../../InceptionTools/AssetExtractor.cs)
> and [`../../InceptionTools/Enums/ImagePurpose.cs`](../../InceptionTools/Enums/ImagePurpose.cs).

### Impact VFX (moved from `combat-system.md` §7.10)

**Function:** `unknown_19EF_18EF_1B7DF` (segment:offset `19EF:18EF`, linear `0x1B7DF`). Called
**after** damage is applied, to render the weapon impact effect:

```
DS = 0x1DDC
DI = 0x34 + 0x244B = 0x247F   ← screen buffer offset
[0xA452] = 8                   ← drawing width
[0xA454] = 0x994               ← Y coordinate parameter
[0xA456] = 0x494               ← X coordinate parameter

// VGA hardware acceleration (mode X, when tB764 == 2):
DX = 0x3CE                     ← VGA Graphics Controller port
AX = 0x205                     ← Set/Reset register: set bit 0 (plane 0)
OUT DX, AX
AX = 0x8                       ← Bit Mask register
OUT DX, AX

// 13-iteration loop (CX = 0xD): draws the impact sprite frame at the cursor position
// Cleanup: restore VGA registers
```

**Purpose:** draws the weapon-impact animation at the cursor/target position using the VGA
Set/Reset + Bit Mask registers (`0x3CE`); the 13 iterations are the splash/explosion frame sequence.

### Recovered detail (from the 2026-09-28 doc reorganisation)

Small items that were condensed during the move; kept here so nothing is lost:

- **VGA plane sequencing** (`fn207F_275C`, 4-plane planar write): the four plane-select writes to
  port `0x03C4` are `0x0102 / 0x0202 / 0x0402 / 0x0802`.
- **Blitter context registers** (`tB78A`–`tB79C`, set by `fn207F_245C`): `tB78E`/`tB790` = destination
  base address, `tB792`/`tB794` = source X/Y, `tB79A`/`tB79C` = clip width/height. (NB: the function
  name `fn207F_1B80` that older docs attached to this does **not** exist.)
- **Tile buffer base**: offset `0xD582` (the `54658` seen in the animation page-swap
  `(w5800 << 7) + 54658`).
- **Stock-owned flag** (economy phase): `segment[D30C + 0x2A2][i]` per ticker.
- **Arrow handler disabled check**: nested `fn0800_1C12` inside `fn0800_218F`.
- **Startup keycode alias**: the raw key `1`–`4` is temporarily stored at `t4FBA` before the `-= 0x31`
  normalisation to `w4FBA`.
- **Adapter-2 (EGA) text render**: 8-wide character grid to `0xAC00` via `fn207F_0377`.
